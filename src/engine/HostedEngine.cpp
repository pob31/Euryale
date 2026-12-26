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

#include "HostedEngine.h"

#include <algorithm>
#include <cmath>

namespace euryale
{
    namespace
    {
        constexpr float silence = 1.0e-4f;      // -80 dBFS, the PRD's

        /** Selects or carries a parameter number, whose order matters. */
        bool isParameterNumber (int controller) noexcept
        {
            return controller == 6 || controller == 38 || (controller >= 96 && controller <= 101);
        }

        int to7Bits (float value) noexcept   { return juce::jlimit (0, 127, static_cast<int> (std::lround (value * 127.0f))); }
        int to14Bits (float value) noexcept  { return juce::jlimit (0, 16383, 8192 + static_cast<int> (std::lround (value * 8192.0f))); }
    }

    HostedEngine::HostedEngine()
    {
        controllers.fill (-1);
        prepare (rate, blockSize);
    }

    HostedEngine::~HostedEngine() = default;

    //==============================================================================
    void HostedEngine::prepare (double sampleRate, int maximumBlockSize)
    {
        rate = sampleRate;
        blockSize = std::max (1, maximumBlockSize);
        fade = std::max (1, static_cast<int> (0.010 * rate));
        hold = static_cast<int> (0.200 * rate);
        pool.start (RenderPool::sensibleWorkerCount(), 1000.0 * blockSize / rate);

        for (auto& slot : slots)
        {
            slot.midi.ensureSize (32768);
            slot.audio.setSize (std::max (2, slot.audio.getNumChannels()), blockSize);
        }
    }

    void HostedEngine::fadeOut (int slot) noexcept
    {
        for (const auto from : { State::live, State::fadingIn })
        {
            auto expected = from;
            if (at (slot).state.compare_exchange_strong (expected, State::fadingOut))
                return;
        }

        // It may have gone from fading in to live between the two tries.
        auto expected = State::live;
        at (slot).state.compare_exchange_strong (expected, State::fadingOut);
    }

    void HostedEngine::takeOver (int slot) noexcept
    {
        at (slot).state.store (State::detached);

        while (inside.load())
            juce::Thread::sleep (1);
    }

    juce::AudioProcessor* HostedEngine::synth (int slot) const noexcept
    {
        return at (slot).synth.get();
    }

    std::unique_ptr<juce::AudioProcessor> HostedEngine::exchange (int slot, std::unique_ptr<juce::AudioProcessor> next)
    {
        jassert (state (slot) == State::detached);
        auto& s = at (slot);

        if (next != nullptr)
            s.audio.setSize (std::max ({ 2, next->getTotalNumInputChannels(), next->getTotalNumOutputChannels() }), blockSize);

        std::swap (s.synth, next);
        return next;
    }

    void HostedEngine::resume (int slot, bool toldMpe) noexcept
    {
        jassert (state (slot) == State::detached && at (slot).synth != nullptr);
        at (slot).toldMpe.store (toldMpe);
        at (slot).visits.fetch_add (1);
        at (slot).state.store (State::fadingIn);
    }

    //==============================================================================
    void HostedEngine::beginBlock (int samples, bool mpe) noexcept
    {
        inside.store (true);
        juce::ignoreUnused (samples);

        const auto mpeChanged = mpe != mpeNow;
        mpeNow = mpe;
        mpeSeen.store (mpe);

        for (auto& slot : slots)
        {
            slot.now = slot.state.load();
            slot.midi.clear();

            if (slot.now == State::detached)
                continue;

            // By the count and not by having seen it detached: with the host stopped, a copy can go
            // and come back between two blocks.
            if (const auto visit = slot.visits.load(); visit != slot.visit)
            {
                slot.visit = visit;
                slot.gain = 0.0f;
                slot.quiet = 0;
                slot.note = 0;
                slot.keyDown = slot.pedalComesBack = false;
                slot.slowCount = 0;
                tellEverything (slot);
                if (mpe != slot.toldMpe.load()) announceMpe (slot);
            }
            else if (mpeChanged)
                announceMpe (slot);

            if (slot.pedalComesBack)
            {
                slot.pedalComesBack = false;
                if (pedal) add (slot, 0, 0xb0, 64, 127);
            }

            if (slot.slowCount > 0)
            {
                const auto& m = slot.slow[static_cast<std::size_t> (slot.slowHead)];
                add (slot, 0, m[0], m[1], m[2]);
                slot.slowHead = (slot.slowHead + 1) % static_cast<int> (slot.slow.size());
                --slot.slowCount;
            }
        }
    }

    bool HostedEngine::isUsable (int slot) const noexcept
    {
        const auto now = at (slot).now;
        return now == State::live || now == State::fadingIn;
    }

    void HostedEngine::render (const std::array<float*, capacity>& outputs, int samples, MonoRead read, juce::AudioPlayHead* playHead, Cores cores) noexcept
    {
        int count = 0;
        float cost = 0.0f;

        for (int index = 0; index < capacity; ++index)
        {
            const auto& slot = at (index);

            if (auto* out = outputs[static_cast<std::size_t> (index)])
                juce::FloatVectorOperations::clear (out, samples);

            if (slot.now == State::detached || slot.synth == nullptr)
                continue;

            // The dearest first, so that no long one is begun at the end.
            auto place = count++;
            for (; place > 0 && at (part.order[static_cast<std::size_t> (place - 1)]).cost < slot.cost; --place)
                part.order[static_cast<std::size_t> (place)] = part.order[static_cast<std::size_t> (place - 1)];
            part.order[static_cast<std::size_t> (place)] = index;
            cost += slot.cost;
        }

        part.outputs = &outputs;
        part.samples = samples;
        part.read = read;
        part.playHead = playHead;

        // Waking the others has its price, and light synths do not need them.
        if (cores == Cores::always || (cores == Cores::automatic && cost > 0.2f))
            pool.run (count, [] (void* self, int job)
            {
                auto& engine = *static_cast<HostedEngine*> (self);
                engine.renderSlot (engine.part.order[static_cast<std::size_t> (job)]);
            }, this);
        else
            for (int job = 0; job < count; ++job)
                renderSlot (part.order[static_cast<std::size_t> (job)]);

        blocks.fetch_add (1);
        inside.store (false);
    }

    /** One copy's block, on whichever thread took it. It touches nothing but its slot. */
    void HostedEngine::renderSlot (int index) noexcept
    {
        auto& slot = at (index);
        auto* out = (*part.outputs)[static_cast<std::size_t> (index)];
        const auto samples = part.samples;
        const auto read = part.read;

        const auto began = juce::Time::getHighResolutionTicks();
        juce::AudioBuffer<float> audio (slot.audio.getArrayOfWritePointers(), slot.audio.getNumChannels(), samples);
        audio.clear();
        slot.synth->setPlayHead (part.playHead);
        slot.synth->processBlock (audio, slot.midi);
        slot.synth->setPlayHead (nullptr);

        const auto* left = audio.getReadPointer (0);
        const auto* right = audio.getReadPointer (slot.synth->getMainBusNumOutputChannels() > 1 ? 1 : 0);
        const auto a = read == MonoRead::right ? 0.0f : read == MonoRead::left ? 1.0f : 0.5f;
        const auto b = read == MonoRead::left ? 0.0f : read == MonoRead::right ? 1.0f : 0.5f;
        const auto step = (slot.now == State::fadingOut ? -1.0f : 1.0f) / static_cast<float> (fade);
        float heard = 0.0f;
        int loudAt = -1;

        for (int i = 0; i < samples; ++i)
        {
            const auto value = a * left[i] + b * right[i];
            const auto size = std::abs (value);
            if (size > silence) loudAt = i;
            slot.gain = juce::jlimit (0.0f, 1.0f, slot.gain + step);
            heard = std::max (heard, size * slot.gain);
            if (out != nullptr) out[i] = value * slot.gain;
        }

        slot.quiet = loudAt < 0 ? std::min (slot.quiet + samples, 1 << 30) : samples - 1 - loudAt;

        if (heard > slot.level.load (std::memory_order_relaxed))
            slot.level.store (heard, std::memory_order_relaxed);

        // By exchange, so as not to undo what the message thread has asked meanwhile.
        if (slot.now == State::fadingIn && slot.gain >= 1.0f)
        {
            auto expected = State::fadingIn;
            slot.state.compare_exchange_strong (expected, State::live);
        }
        else if (slot.now == State::fadingOut && slot.gain <= 0.0f)
        {
            auto expected = State::fadingOut;
            slot.state.compare_exchange_strong (expected, State::detached);
        }

        const auto took = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - began);
        const auto share = static_cast<float> (took * rate / samples);
        slot.cost = share > slot.cost ? share : slot.cost + 0.05f * (share - slot.cost);
    }

    //==============================================================================
    void HostedEngine::add (Slot& slot, int offset, int status, int data1, int data2) noexcept
    {
        const std::uint8_t bytes[] { static_cast<std::uint8_t> (status), static_cast<std::uint8_t> (data1), static_cast<std::uint8_t> (data2) };
        const auto kind = status & 0xf0;

        // The buffer was given its room beforehand; past it a message is lost rather than
        // memory asked for on this thread. A note-off always finds room.
        if (slot.midi.data.size() < (kind == 0x80 ? 32000 : 30000))
            slot.midi.addEvent (bytes, kind == 0xc0 || kind == 0xd0 ? 2 : 3, offset);
    }

    HostedEngine::Slot* HostedEngine::withNote (NoteId note) noexcept
    {
        for (auto& slot : slots)
            if (slot.note == note && note != 0 && slot.now != State::detached)
                return &slot;

        return nullptr;
    }

    void HostedEngine::noteOn (int offset, NoteId note, std::span<const int> given, int pitch, float velocity, const NoteExpression& start) noexcept
    {
        for (const auto index : given)
        {
            if (index >= capacity) continue;
            auto& slot = at (index);

            slot.note = note;
            slot.pitch = pitch;
            slot.keyDown = true;
            slot.quiet = 0;

            if (mpeNow)
            {
                // Two member channels by turns: the tail of the last note keeps its own bend.
                slot.channel = slot.channel == 2 ? 3 : 2;
                express (slot, offset, Dimension::bend, start.bend);
                express (slot, offset, Dimension::slide, start.slide);
                express (slot, offset, Dimension::pressure, start.pressure);
            }
            else
                slot.channel = 1;

            add (slot, offset, 0x90 | (slot.channel - 1), pitch, std::max (1, to7Bits (velocity)));
        }
    }

    void HostedEngine::letGo (Slot& slot, int offset, float velocity) noexcept
    {
        if (! slot.keyDown)
            return;

        slot.keyDown = false;
        add (slot, offset, 0x80 | (slot.channel - 1), slot.pitch, to7Bits (velocity));
    }

    void HostedEngine::noteOff (int offset, NoteId note, float velocity) noexcept
    {
        if (auto* slot = withNote (note))
            letGo (*slot, offset, velocity);
    }

    void HostedEngine::cut (int offset, NoteId note, int index) noexcept
    {
        if (index >= capacity || at (index).note != note)
            return;

        auto& slot = at (index);
        letGo (slot, offset, 0.5f);
        slot.note = 0;

        // The pedal would hold the old note under the new one. It comes back a block later: the
        // new note has its key down until then.
        if (pedal && ! slot.pedalComesBack)
        {
            add (slot, offset, 0xb0, 64, 0);
            slot.pedalComesBack = true;
        }
    }

    void HostedEngine::express (Slot& slot, int offset, Dimension dimension, float value) noexcept
    {
        const auto channel = slot.channel - 1;

        if (dimension == Dimension::bend)
        {
            const auto bits = to14Bits (value);
            add (slot, offset, 0xe0 | channel, bits & 127, bits >> 7);
        }
        else if (dimension == Dimension::slide)
            add (slot, offset, 0xb0 | channel, 74, to7Bits (value));
        else if (mpeNow)
            add (slot, offset, 0xd0 | channel, to7Bits (value), 0);
        else
            add (slot, offset, 0xa0 | channel, slot.pitch, to7Bits (value));
    }

    void HostedEngine::expression (int offset, NoteId note, Dimension dimension, float value) noexcept
    {
        if (auto* slot = withNote (note))
            express (*slot, offset, dimension, value);
    }

    void HostedEngine::global (int offset, const GlobalMessage& message) noexcept
    {
        const auto isController = message.status == 0xb0;

        if (isController && ! message.toNoteChannels && ! isParameterNumber (message.data1))
        {
            controllers[message.data1] = static_cast<std::int16_t> (message.data2);
            if (message.data1 == 64) pedal = message.data2 >= 64;

            if (message.data1 == 121)
            {
                controllers.fill (-1);
                bendValue = pressureValue = -1;
                pedal = false;
            }
        }
        else if (message.status == 0xe0) bendValue = message.data1 | message.data2 << 7;
        else if (message.status == 0xd0) pressureValue = message.data1;

        for (auto& slot : slots)
        {
            if (slot.now == State::detached)
                continue;

            if (isController && message.data1 == 64)
                slot.pedalComesBack = false;

            if (isController && isParameterNumber (message.data1))
            {
                // To both of the channels its notes take by turns, whole for one and then the other.
                if (message.toNoteChannels) { slowly (slot, 0xb1, message.data1, message.data2); slowly (slot, 0xb2, message.data1, message.data2); }
                else                        slowly (slot, 0xb0, message.data1, message.data2);
            }
            else
                add (slot, offset, message.status, message.data1, message.data2);
        }
    }

    bool HostedEngine::isSilent (int slot) const noexcept
    {
        if (slot >= capacity || at (slot).synth == nullptr)
            return true;

        return at (slot).quiet >= hold + at (slot).synth->getLatencySamples();
    }

    //==============================================================================
    /*  A VST3 host turns controllers into parameter changes, which lose their order within a
        block. The messages of a parameter number only make sense in order: one a block. */
    void HostedEngine::slowly (Slot& slot, int status, int data1, int data2) noexcept
    {
        const auto size = static_cast<int> (slot.slow.size());

        if (slot.slowCount < size)
            slot.slow[static_cast<std::size_t> ((slot.slowHead + slot.slowCount++) % size)]
                = { static_cast<std::uint8_t> (status), static_cast<std::uint8_t> (data1), static_cast<std::uint8_t> (data2) };
    }

    void HostedEngine::announceMpe (Slot& slot) const noexcept
    {
        slowly (slot, 0xb0, 101, 0);
        slowly (slot, 0xb0, 100, 6);
        slowly (slot, 0xb0, 6, mpeNow ? 15 : 0);
    }

    /** What every note has been told while this copy was away. */
    void HostedEngine::tellEverything (Slot& slot) noexcept
    {
        for (int number = 0; number < 120; ++number)
            if (const auto value = controllers[static_cast<std::size_t> (number)]; value >= 0)
                add (slot, 0, 0xb0, number, value);

        if (bendValue >= 0)      add (slot, 0, 0xe0, bendValue & 127, bendValue >> 7);
        if (pressureValue >= 0)  add (slot, 0, 0xd0, pressureValue, 0);
    }
}
