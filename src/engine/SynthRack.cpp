/*
    This file is part of Euryale — https://github.com/pob31/Euryale

    Copyright (C) 2026 Pierre-Olivier Boulant

    Euryale is free software: you can redistribute it and/or modify it under the
    terms of the GNU General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later
    version. Euryale is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
    or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
    (LICENSE, at the repository root) for more details.

    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "SynthRack.h"

#include "Memory.h"

#include <cmath>

namespace euryale
{
    namespace
    {
        /** The host calls at least this often when it calls at all. */
        constexpr juce::uint32 hostIsIdleAfter = 200;

        /** A copy goes back to work after this long even if its state never looked right. */
        constexpr juce::uint32 settledAtLatest = 4000;

        /** How long a synth is quiet before its new preset is taken to be complete. */
        constexpr juce::uint32 presetIsCompleteAfter = 500;

        constexpr float silence = 1.0e-4f;

        juce::MemoryBlock stateOf (juce::AudioProcessor& synth)
        {
            juce::MemoryBlock state;
            synth.getStateInformation (state);
            return state;
        }

        /** Within a hundredth: some synths write a date or a counter into theirs. */
        bool alike (std::size_t a, std::size_t b)
        {
            return b > 0 && std::abs (static_cast<double> (a) / static_cast<double> (b) - 1.0) < 0.01;
        }
    }

    SynthRack::SynthRack (HostedEngine& engineToFill, Factory factory)
        : engine (engineToFill), make (std::move (factory))
    {
        if (make == nullptr)
        {
            formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
            make = [this] (const auto& description, auto rate, auto block, auto& problem) { return loadVst3 (formats, description, rate, block, problem); };
        }
    }

    SynthRack::~SynthRack()
    {
        stopTimer();
        listeners.call (&Listener::masterAboutToGo);
        setMaster (nullptr);

        for (int slot = 0; slot < HostedEngine::capacity; ++slot)
        {
            engine.takeOver (slot);
            engine.exchange (slot, nullptr);
        }
    }

    std::unique_ptr<juce::AudioProcessor> SynthRack::loadVst3 (juce::AudioPluginFormatManager& manager, const juce::PluginDescription& description,
                                                               double rate, int block, juce::String& problem)
    {
        auto synth = manager.createPluginInstance (description, rate, block, problem);

        if (synth != nullptr)
        {
            // The main output in stereo and every other bus off. One that refuses keeps its own.
            auto layout = synth->getBusesLayout();
            for (auto& bus : layout.inputBuses) bus = juce::AudioChannelSet::disabled();
            for (int i = 0; i < layout.outputBuses.size(); ++i)
                layout.outputBuses.getReference (i) = i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
            synth->setBusesLayout (layout);
        }

        return synth;
    }

    void SynthRack::prepareSynth (juce::AudioProcessor& synth) const
    {
        synth.setRateAndBufferSizeDetails (engine.sampleRate(), engine.maximumBlock());
        synth.prepareToPlay (engine.sampleRate(), engine.maximumBlock());
    }

    //==============================================================================
    void SynthRack::load (Synth synth)
    {
        JUCE_ASSERT_MESSAGE_THREAD
        ++loads;
        given = synth.state;
        wanted = std::move (synth);
        perCopy = 0.0;
        masterHasState = false;
        turnedSince.clear();
        error.clear();

        for (int slot = 0; slot < HostedEngine::capacity; ++slot)
            begin (slot, slot < wantedSlots ? Job::load : Job::empty);

        changed();
    }

    void SynthRack::retry()
    {
        if (wanted.has_value() && hasFailed())
            load ({ wanted->description, wanted->state });
    }

    bool SynthRack::waitUntilReady (int atMostMs)
    {
        const auto onMessageThread = juce::MessageManager::getInstance()->isThisTheMessageThread();
        const auto end = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (atMostMs);

        while ((busy.load() || toPrepare.load() > 0) && juce::Time::getMillisecondCounter() < end)
        {
            // Some hosts render on the message thread: then nobody else will do the work.
            if (onMessageThread) tick();
            juce::Thread::sleep (5);
        }

        return ! busy.load() && toPrepare.load() == 0;
    }

    void SynthRack::unload()
    {
        JUCE_ASSERT_MESSAGE_THREAD
        ++loads;
        wanted.reset();
        given.reset();
        error.clear();

        for (int slot = 0; slot < HostedEngine::capacity; ++slot)
            begin (slot, Job::empty);

        changed();
    }

    void SynthRack::setSlotCount (int count)
    {
        JUCE_ASSERT_MESSAGE_THREAD
        const auto before = wantedSlots;
        wantedSlots = juce::jlimit (1, HostedEngine::capacity, count);

        if (wantedSlots == before)
            return;

        // The new copies take the master as it is now.
        if (wanted.has_value() && wantedSlots > before && masterHasState && master() != nullptr)
        {
            given = stateOf (*master());
            turnedSince.clear();
        }

        for (int slot = before; slot < wantedSlots; ++slot)
            if (wanted.has_value()) begin (slot, Job::load);

        for (int slot = wantedSlots; slot < before; ++slot)
            begin (slot, Job::empty);

        changed();
    }

    void SynthRack::syncAll()
    {
        JUCE_ASSERT_MESSAGE_THREAD

        if (master() == nullptr || ! masterHasState)
            return;

        given = stateOf (*master());
        turnedSince.clear();
        untold = false;

        for (int slot = 1; slot < wantedSlots; ++slot)
            if (const auto job = work[static_cast<std::size_t> (slot)].job; job != Job::load && job != Job::empty)
                begin (slot, Job::giveState);

        changed();
    }

    void SynthRack::setEditing (bool isOpen)
    {
        JUCE_ASSERT_MESSAGE_THREAD

        if (isOpen)
        {
            if (! editing)
            {
                ear.turned.clear();
                ear.preset = ear.other = false;
            }

            editing = true;
            closing = false;
        }
        else if (editing)
        {
            // What was turned just before the window closed still counts, and so does a preset
            // that is not complete yet: that one is followed to its end.
            follow (juce::Time::getMillisecondCounter());
            closing = ear.preset.load();
            editing = closing;
        }
    }

    void SynthRack::Ear::audioProcessorParameterChanged (juce::AudioProcessor*, int index, float value)
    {
        // Nothing but this test on the audio thread.
        if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        {
            turned[index] = value;
            last = juce::Time::getMillisecondCounter();
        }
    }

    void SynthRack::Ear::audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details)
    {
        if (details.programChanged)             preset = true;
        if (details.nonParameterStateChanged)   other = true;
        if (details.latencyChanged)             latency = true;
        last = juce::Time::getMillisecondCounter();
    }

    void SynthRack::setMaster (juce::AudioProcessor* synth)
    {
        if (listenedTo != nullptr)
            listenedTo->removeListener (&ear);

        listenedTo = synth;
        ear.turned.clear();
        ear.preset = ear.other = false;
        untold = false;

        if (synth != nullptr)
            synth->addListener (&ear);
    }

    /*  Parameters are the one thing the message thread sets in a copy that is playing: hosted
        synths and ours take them through atomics, as they do from any host's window. */
    void SynthRack::turn (int slot, const std::map<int, float>& parameters)
    {
        auto* synth = engine.synth (slot);
        const auto* first = engine.synth (0);

        if (synth == nullptr || first == nullptr || synth->getParameters().size() != first->getParameters().size())
            return;

        for (const auto& [index, value] : parameters)
            if (auto* parameter = synth->getParameters()[index])
                parameter->setValue (value);
    }

    void SynthRack::follow (juce::uint32 now)
    {
        if (ear.latency.exchange (false))
            changed();

        if (! editing || master() == nullptr || ! masterHasState)
        {
            ear.turned.clear();
            return;
        }

        if (! ear.turned.empty())
        {
            for (int slot = 1; slot < wantedSlots; ++slot)
                if (work[static_cast<std::size_t> (slot)].job == Job::none)
                    turn (slot, ear.turned);

            for (const auto& [index, value] : ear.turned)
                turnedSince[index] = value;

            ear.turned.clear();
        }

        if (now - ear.last.load() < presetIsCompleteAfter)
            return;

        if (closing)
            editing = closing = false;

        const auto said = ear.other.exchange (false);

        if (ear.preset.exchange (false))
            syncAll();
        else if (said && ! untold)
        {
            untold = true;
            changed();
        }
    }

    void SynthRack::prepare (double rate, int block)
    {
        const juce::ScopedLock lock (preparing);
        const auto isNew = std::abs (rate - engine.sampleRate()) > 0.0 || block != engine.maximumBlock();

        if (! isNew)
            return;

        for (int slot = 0; slot < HostedEngine::capacity; ++slot)
            engine.takeOver (slot);

        engine.prepare (rate, block);

        const auto again = [this]
        {
            for (int slot = 0; slot < HostedEngine::capacity; ++slot)
                if (auto* synth = engine.synth (slot))
                {
                    engine.takeOver (slot);     // again: this may run later, with the host calling

                    synth->releaseResources();
                    prepareSynth (*synth);

                    // What was ready plays on at once: a bounce often starts with this, and must
                    // not lose its first notes. What had a job goes on with it.
                    if (const auto job = work[static_cast<std::size_t> (slot)].job; job == Job::none)
                        engine.resume (slot, engine.isMpe());
                    else if (job == Job::settle)
                        begin (slot, Job::settle);
                }
        };

        // Synths are prepared on the message thread only. Some hosts call from another.
        if (juce::MessageManager::getInstance()->isThisTheMessageThread())
            again();
        else
        {
            ++toPrepare;
            juce::MessageManager::callAsync ([safe = juce::WeakReference<SynthRack> (this), again]
            {
                if (safe == nullptr) return;
                again();
                --safe->toPrepare;
            });
        }
    }

    //==============================================================================
    void SynthRack::begin (int slot, Job job)
    {
        work[static_cast<std::size_t> (slot)] = { job, juce::Time::getMillisecondCounter(), 0, 0, false };
        busy = true;

        if (job == Job::empty || job == Job::load || job == Job::giveState)
        {
            if (slot == 0 && engine.synth (0) != nullptr)
                listeners.call (&Listener::masterAboutToGo);

            engine.fadeOut (slot);
        }
    }

    /** Whether the slot is ours. A host that has stopped calling will never say so. */
    bool SynthRack::isDetached (int slot)
    {
        if (engine.state (slot) == HostedEngine::State::detached)
            return true;

        if (juce::Time::getMillisecondCounter() - lastBlockTime < hostIsIdleAfter)
            return false;

        engine.takeOver (slot);
        return true;
    }

    void SynthRack::loadInto (int slot)
    {
        juce::String problem;
        const auto before = processMemoryMB();
        const auto number = loads;
        const auto description = wanted->description;
        auto synth = make (description, engine.sampleRate(), engine.maximumBlock(), problem);

        if (number != loads)
            return;         // another was chosen while this one loaded: its own jobs are waiting

        if (synth == nullptr)
        {
            // One failure is enough: the other copies would fail the same way.
            error = wanted->description.name + " could not be loaded"
                      + (problem.isNotEmpty() ? ": " + problem : juce::String())
                      + (given.isEmpty() ? juce::String() : juce::String (". Its sound is kept"));
            for (auto& w : work)
                if (w.job == Job::load) w.job = Job::none;
            return;
        }

        prepareSynth (*synth);

        if (! given.isEmpty())
            synth->setStateInformation (given.getData(), static_cast<int> (given.getSize()));

        if (slot == 1) perCopy = std::max (0.0, processMemoryMB() - before);
        if (slot == 0) setMaster (synth.get());
        engine.exchange (slot, std::move (synth));
        begin (slot, Job::settle);
    }

    /*  Runs a copy that is ours, unheard, until it has taken its state and is quiet. Here and not
        on the audio thread, because a host may open a session and bounce it without ever having
        played: the copies must be ready by then. */
    bool SynthRack::hasSettled (int slot, Work& w, juce::uint32 now)
    {
        auto* synth = engine.synth (slot);

        if (synth == nullptr)
            return true;

        const auto samples = engine.maximumBlock();
        const auto perBlock = samples / engine.sampleRate();
        juce::AudioBuffer<float> audio (std::max ({ 2, synth->getTotalNumInputChannels(), synth->getTotalNumOutputChannels() }), samples);

        // A twentieth of a second a tick, and three blocks at least for the message below.
        for (int i = 0, count = std::max (3, static_cast<int> (0.05 / perBlock)); i < count; ++i)
        {
            juce::MidiBuffer midi;

            // MPE's configuration message, one part a block (see HostedEngine::slowly).
            if (w.ran == 0) w.toldMpe = engine.isMpe();
            if (w.toldMpe && w.ran < 3)
                midi.addEvent (juce::MidiMessage::controllerEvent (1, w.ran == 0 ? 101 : w.ran == 1 ? 100 : 6, w.ran == 0 ? 0 : w.ran == 1 ? 6 : 15), 0);

            audio.clear();
            synth->processBlock (audio, midi);
            w.quiet = audio.getMagnitude (0, samples) < silence ? w.quiet + 1 : 0;
            ++w.ran;
        }

        if (now - w.since > settledAtLatest)
            return true;

        return w.ran * perBlock >= 0.25 && w.quiet * perBlock >= 0.05
                && (given.isEmpty() || alike (stateOf (*synth).getSize(), given.getSize()));
    }

    void SynthRack::tick()
    {
        const juce::ScopedLock lock (preparing);

        if (ticking)
            return;

        const juce::ScopedValueSetter<bool> inside (ticking, true);
        const auto now = juce::Time::getMillisecondCounter();

        if (const auto seen = engine.blocksSeen(); seen != lastBlocks || lastBlockTime == 0)
        {
            lastBlocks = seen;
            lastBlockTime = now;
        }

        bool somethingHappened = false;
        follow (now);

        for (int slot = 0; slot < HostedEngine::capacity; ++slot)
        {
            auto& w = work[static_cast<std::size_t> (slot)];

            if (w.job == Job::none)
                continue;

            if (! isDetached (slot))
                continue;

            if (w.job == Job::empty || w.job == Job::load)
            {
                if (slot == 0) setMaster (nullptr);
                engine.exchange (slot, nullptr);        // the old one first: it may be large
            }

            if (w.job == Job::empty)
            {
                w.job = Job::none;
                somethingHappened = true;
            }
            else if (w.job == Job::load)
            {
                loadInto (slot);
                changed();
                return;                                 // one a tick: loading takes a while
            }
            else if (w.job == Job::giveState)
            {
                if (auto* synth = engine.synth (slot))
                {
                    synth->setStateInformation (given.getData(), static_cast<int> (given.getSize()));
                    begin (slot, Job::settle);
                }
                else
                    w.job = Job::none;
            }
            else if (hasSettled (slot, w, now))
            {
                if (engine.synth (slot) != nullptr)
                {
                    // What was turned while it was away.
                    if (slot > 0) turn (slot, turnedSince);
                    engine.resume (slot, w.toldMpe);
                }

                w.job = Job::none;
                if (slot == 0) masterHasState = true;
                somethingHappened = true;
            }
        }

        busy = isBusy();

        if (somethingHappened)
            changed();
    }

    //==============================================================================
    juce::AudioProcessor* SynthRack::master() const noexcept
    {
        // Its window and its state may be used while it plays; it is replaced on this thread only.
        const auto job = work[0].job;
        return job == Job::load || job == Job::empty ? nullptr : engine.synth (0);
    }

    bool SynthRack::isBusy() const noexcept
    {
        for (const auto& w : work)
            if (w.job != Job::none) return true;
        return false;
    }

    juce::String SynthRack::status() const
    {
        if (! wanted.has_value())   return "No synth yet";
        if (error.isNotEmpty())     return error;

        int toLoad = 0, toSettle = 0;
        for (const auto& w : work)
        {
            toLoad += w.job == Job::load ? 1 : 0;
            toSettle += w.job == Job::settle || w.job == Job::giveState ? 1 : 0;
        }

        if (toLoad > 0)     return "Loading, " + juce::String (wantedSlots - toLoad) + " of " + juce::String (wantedSlots);
        if (toSettle > 0)   return "Getting ready, " + juce::String (wantedSlots - toSettle) + " of " + juce::String (wantedSlots);
        if (untold)         return "The synth has changed in a way it does not explain: Sync all passes it on";
        return juce::String (wantedSlots) + " copies ready"
                 + (perCopy > 100.0 ? ", about " + juce::String (perCopy * wantedSlots / 1024.0, 1) + " GB of memory" : juce::String());
    }

    std::optional<SynthRack::Synth> SynthRack::current() const
    {
        if (! wanted.has_value())
            return {};

        Synth synth { wanted->description, wanted->state };

        if (masterHasState && master() != nullptr)
            synth.state = stateOf (*master());

        return synth;
    }

    int SynthRack::latency() const
    {
        const auto* synth = master();
        return synth != nullptr ? synth->getLatencySamples() : 0;
    }
}
