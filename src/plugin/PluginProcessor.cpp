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

#include "PluginProcessor.h"

#include <editor/PluginEditor.h>

namespace euryale
{
    juce::AudioProcessor::BusesProperties PluginProcessor::busesFor (Variant variantToUse)
    {
        if (variantToUse == Variant::wide)
            return BusesProperties().withOutput ("Slots", juce::AudioChannelSet::discreteChannels (outputChannels), true);

        BusesProperties buses;

        for (int slot = 1; slot <= outputChannels; ++slot)
            buses.addBus (false, "Slot " + juce::String (slot), juce::AudioChannelSet::mono(), true);

        return buses;
    }

    PluginProcessor::PluginProcessor (Variant variantToUse, SynthRack::Factory factory)
        : juce::AudioProcessor (busesFor (variantToUse)),
          kind (variantToUse),
          values (*this, nullptr, "Settings", createParameters()),
          reader (values),
          synths (engine, std::move (factory))
    {
        for (auto& pitch : pitches)
            pitch.store (-1);

        coordinator->setObserver (this);

        // Every slot starts empty.
        for (int slot = 0; slot < outputChannels; ++slot)
            coordinator->setAvailable (slot, false, engine);

        synths.addListener (this);
        synths.run();
    }

    PluginProcessor::~PluginProcessor()
    {
        synths.removeListener (this);
    }

    const juce::String PluginProcessor::getName() const
    {
        return kind == Variant::wide ? "Euryale Wide" : "Euryale Multi-out";
    }

    SynthList& PluginProcessor::list()
    {
        if (known == nullptr)
            known = std::make_unique<SynthList>();

        return *known;
    }

    void PluginProcessor::setSlotCount (int count)
    {
        synths.setSlotCount (count);
        slotCount.store (synths.slotCount());
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }

    //==============================================================================
    bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
    {
        if (! layouts.inputBuses.isEmpty())
            return false;

        /*  Discrete channels only. A 16-channel arrangement with speakers in it (9.1.6,
            third-order Ambisonics) would have JUCE put the channels in the speakers' order,
            and channel 5 would no longer be slot 5. */
        if (kind == Variant::wide)
            return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::discreteChannels (outputChannels);

        // The first bus is the host's main one and stays; any other may be switched off.
        if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono())
            return false;

        for (const auto& bus : layouts.outputBuses)
            if (! bus.isDisabled() && bus != juce::AudioChannelSet::mono())
                return false;

        return true;
    }

    void PluginProcessor::prepareToPlay (double sampleRate, int maximumBlockSize)
    {
        coordinator->prepare (sampleRate);
        synths.prepare (sampleRate, maximumBlockSize);
        tone.prepare (sampleRate, maximumBlockSize);
        tone.setSignalType (spatcore::io::TestSignalGenerator::SignalType::PinkNoise);
        tone.setLevel (-20.0f);
        toneNow = -1;

        for (auto& pitch : pitches)
            pitch.store (-1);
    }

    void PluginProcessor::releaseResources() {}

    void PluginProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
    {
        const juce::ScopedNoDenormals noDenormals;
        const auto began = juce::Time::getHighResolutionTicks();
        const auto total = audio.getNumSamples();

        // A slot by its bus: a host that switches one off moves every channel after it.
        std::array<float*, outputChannels> outputs {};

        for (int slot = 0; slot < outputChannels; ++slot)
        {
            const auto index = kind == Variant::wide ? slot
                             : getChannelCountOfBus (false, slot) > 0 ? getChannelIndexInProcessBlockBuffer (false, slot, 0) : -1;

            if (index >= 0 && index < audio.getNumChannels())
                outputs[static_cast<std::size_t> (slot)] = audio.getWritePointer (index);
        }

        const auto playing = [this]
        {
            if (auto* head = getPlayHead())
                if (const auto position = head->getPosition())
                    return position->getIsPlaying();
            return false;
        }();

        // A render that is not in real time can wait for synths that are still loading: a session
        // opened and bounced at once must not start in silence.
        if (isNonRealtime())
            synths.waitUntilReady (60000);

        // In parts no longer than was announced, and with no more events than there is room for.
        auto next = midi.cbegin();

        for (int start = 0; start < total;)
        {
            auto samples = std::min (total - start, engine.maximumBlock());
            std::size_t count = 0;

            for (; next != midi.cend() && (*next).samplePosition < start + samples; ++next)
            {
                const auto message = *next;

                if (message.numBytes < 1 || message.numBytes > 3 || message.data[0] < 0x80 || message.data[0] >= 0xf0)
                    continue;

                if (count == events.size())
                {
                    if (message.samplePosition > start)
                    {
                        samples = message.samplePosition - start;
                        break;
                    }

                    continue;       // two thousand messages at one sample: nobody plays that
                }

                events[count++] = { std::max (0, message.samplePosition - start), message.data[0],
                                    static_cast<std::uint8_t> (message.numBytes > 1 ? message.data[1] : 0),
                                    static_cast<std::uint8_t> (message.numBytes > 2 ? message.data[2] : 0) };
            }

            // Those at the sample where this part now ends belong to the next one.
            while (count > 0 && events[count - 1].offset >= samples)
                --count;

            processPart (outputs, samples, count, playing);

            for (auto& output : outputs)
                if (output != nullptr) output += samples;

            start += samples;
        }

        midi.clear();

        if (total > 0 && ! isNonRealtime())
        {
            const auto took = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - began);
            const auto share = static_cast<float> (took * engine.sampleRate() / total);
            loadNow = share > loadNow ? share : loadNow + 0.02f * (share - loadNow);     // a peak is seen, then falls
            loadSeen.store (loadNow);
        }
    }

    void PluginProcessor::processPart (const std::array<float*, outputChannels>& outputs, int samples, std::size_t eventCount, bool playing) noexcept
    {
        engine.beginBlock (samples, coordinator->isMpe());

        for (int slot = 0; slot < outputChannels; ++slot)
            if (auto& known_ = usable[static_cast<std::size_t> (slot)]; known_ != engine.isUsable (slot))
            {
                known_ = ! known_;
                coordinator->setAvailable (slot, known_, engine);
            }

        coordinator->apply (reader.settings (slotCount.load()), engine);
        if (const auto down = reader.reseed(); down != reseeding)
        {
            reseeding = down;
            if (down) coordinator->resetLayout();
        }

        coordinator->process ({ samples, playing }, { events.data(), eventCount }, engine);
        engine.render (outputs, samples, reader.monoRead(), getPlayHead(), coresForced.load() ? Cores::always : reader.cores());
        mpeSeen.store (coordinator->isMpe());

        // The generator's own channel is always its first: each slot is a buffer of one here.
        if (const auto wanted = toneSlot.load(); wanted != toneNow)
        {
            toneNow = wanted;
            tone.setOutputChannel (-1);         // so that it rises again
            tone.setOutputChannel (toneNow >= 0 ? 0 : -1);
        }

        if (toneNow >= 0 && toneNow < outputChannels)
            if (auto* output = outputs[static_cast<std::size_t> (toneNow)])
            {
                juce::AudioBuffer<float> slot (&output, 1, samples);
                tone.renderNextBlock (slot, 0, samples);
            }
    }

    //==============================================================================
    void PluginProcessor::placed (const Coordinator::Placement& placement) noexcept
    {
        if (placement.slot < outputChannels)
            pitches[static_cast<std::size_t> (placement.slot)].store (placement.pitch);
    }

    void PluginProcessor::freed (NoteId, int slot, Time) noexcept
    {
        if (slot < outputChannels)
            pitches[static_cast<std::size_t> (slot)].store (-1);
    }

    void PluginProcessor::rackChanged()
    {
        if (const auto latency = synths.latency(); latency != getLatencySamples())
            setLatencySamples (latency);
    }

    //==============================================================================
    bool PluginProcessor::hasEditor() const                         { return true; }
    juce::AudioProcessorEditor* PluginProcessor::createEditor()     { return new PluginEditor (*this); }

    bool PluginProcessor::acceptsMidi() const                       { return true; }
    bool PluginProcessor::producesMidi() const                      { return false; }
    bool PluginProcessor::supportsMPE() const                       { return true; }
    double PluginProcessor::getTailLengthSeconds() const            { return 0.0; }

    // One program, because some hosts are unhappy with none.
    int PluginProcessor::getNumPrograms()                           { return 1; }
    int PluginProcessor::getCurrentProgram()                        { return 0; }
    void PluginProcessor::setCurrentProgram (int)                   {}
    const juce::String PluginProcessor::getProgramName (int)        { return {}; }
    void PluginProcessor::changeProgramName (int, const juce::String&) {}

    //==============================================================================
    /*  THE SAVED STATE, version 1:

            <Euryale version="1" slots="8">
              <Settings> every parameter </Settings>
              <Engine type="hosted">
                <PLUGIN .../>       the synth, as JUCE describes it
                <State>...</State>  what the master would save, once: the copies have the same
              </Engine>
            </Euryale>

        The Wide and the Multi-out plugins read each other's. A later version may add to it, and
        an engine of a type unknown here is kept word for word and written back. */
    void PluginProcessor::getStateInformation (juce::MemoryBlock& destination)
    {
        juce::XmlElement state ("Euryale");
        state.setAttribute ("version", 1);
        state.setAttribute ("slots", synths.slotCount());

        if (auto settings = values.copyState().createXml())
            state.addChildElement (settings.release());

        if (const auto synth = synths.current())
        {
            auto* engineXml = state.createNewChildElement ("Engine");
            engineXml->setAttribute ("type", "hosted");
            engineXml->addChildElement (synth->description.createXml().release());
            engineXml->createNewChildElement ("State")->addTextElement (synth->state.toBase64Encoding());
        }
        else if (foreign != nullptr)
            state.addChildElement (new juce::XmlElement (*foreign));

        copyXmlToBinary (state, destination);
    }

    juce::String PluginProcessor::unknownEngine() const
    {
        return foreign != nullptr && ! synths.current().has_value() ? foreign->getStringAttribute ("type", "unknown") : juce::String();
    }

    void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
    {
        const std::shared_ptr<juce::XmlElement> state { getXmlFromBinary (data, sizeInBytes) };

        if (state == nullptr || ! state->hasTagName ("Euryale"))
            return;

        if (const auto* settings = state->getChildByName (values.state.getType()))
            values.replaceState (juce::ValueTree::fromXml (*settings));

        const auto loadSynth = [this, state]
        {
            synths.setSlotCount (state->getIntAttribute ("slots", 8));
            slotCount.store (synths.slotCount());

            const auto* xml = state->getChildByName ("Engine");
            foreign.reset();

            if (xml == nullptr)
            {
                synths.unload();
                return;
            }

            SynthRack::Synth synth;

            if (xml->getStringAttribute ("type") != "hosted" || xml->getFirstChildElement() == nullptr
                 || ! synth.description.loadFromXml (*xml->getFirstChildElement()))
            {
                foreign = std::make_unique<juce::XmlElement> (*xml);
                synths.unload();
                return;
            }

            if (const auto* saved = xml->getChildByName ("State"))
                synth.state.fromBase64Encoding (saved->getAllSubText());

            // The tests' synths are in no folder.
            if (synth.description.fileOrIdentifier.isNotEmpty())
                synth.description = list().locate (synth.description);

            synths.load (std::move (synth));
        };

        if (juce::MessageManager::getInstance()->isThisTheMessageThread())
            loadSynth();
        else
            juce::MessageManager::callAsync ([safe = juce::WeakReference<PluginProcessor> (this), loadSynth] { if (safe != nullptr) loadSynth(); });
    }
}
