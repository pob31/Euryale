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

#pragma once

#include "RenderPool.h"

#include <coordinator/NoteEngine.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>

namespace euryale
{
    /** How a copy's stereo output becomes its slot's one channel. */
    enum class MonoRead { sum, left, right };

    /** Whether the copies may be spread over several cores: when the block needs it, or not. */
    enum class Cores { automatic, one, always };      // always: for the tests

    /*  SEVERAL COPIES OF ONE SYNTH, ONE A SLOT, on the audio thread. What loads them and copies
        their state is SynthRack, on the message thread. Between the two stands the detach rule
        (the development plan, "The detach rule"):

            live -> fading out -> detached -> fading in -> live

        The message thread touches a synth in `detached` alone. It asks for a fade, waits for
        the audio thread to say `detached`, works, and hands the copy back. While it has the
        copy it runs it too, unheard: some synths take a new state only while processing, and
        the host may not be calling.

        WHEN THE HOST HAS STOPPED CALLING, nobody would ever say `detached`. takeOver() is for
        that: it says so itself, then waits for a block that may have begun meanwhile. The two
        flags are read and written in one order everywhere (seq_cst): either the audio thread
        sees `detached`, or takeOver() sees the block and waits for its end. */
    class HostedEngine final : public NoteEngine
    {
    public:
        static constexpr int capacity = 16;

        enum class State { detached, fadingIn, live, fadingOut };

        HostedEngine();
        ~HostedEngine() override;

        //==============================================================================
        // The message thread's side.

        /** While no block runs: from the plugin's prepareToPlay. */
        void prepare (double sampleRate, int maximumBlockSize);

        double sampleRate() const noexcept      { return rate; }
        int maximumBlock() const noexcept       { return blockSize; }

        State state (int slot) const noexcept   { return at (slot).state.load(); }

        /** Asks for the slot. It is `detached` some blocks later, if blocks there are. */
        void fadeOut (int slot) noexcept;

        /** Detached at once, with a click if it was sounding. For a host that has stopped. */
        void takeOver (int slot) noexcept;

        /** The slot's synth, to work on. Detached only. */
        juce::AudioProcessor* synth (int slot) const noexcept;

        /** Puts a synth in the slot, or none, and gives back the one that was there. Detached only. */
        std::unique_ptr<juce::AudioProcessor> exchange (int slot, std::unique_ptr<juce::AudioProcessor> next);

        /** Detached to fading in, and live after that: it takes notes from the next block on.
            `toldMpe`: whether the synth has been told that MPE is on. */
        void resume (int slot, bool toldMpe) noexcept;

        /** Whether the notes are MPE's, as of the last block. */
        bool isMpe() const noexcept             { return mpeSeen.load(); }

        /** Counts up with every block: tells whether the host is calling. */
        std::uint32_t blocksSeen() const noexcept { return blocks.load(); }

        /** The highest level since it was last asked, for the meters. */
        float takeLevel (int slot) noexcept     { return at (slot).level.exchange (0.0f); }

        //==============================================================================
        // The audio thread's side: beginBlock, then the coordinator's calls, then render.

        void beginBlock (int samples, bool mpe) noexcept;

        /** Whether the slot can take notes in this block. */
        bool isUsable (int slot) const noexcept;

        /** A null output is one the host has switched off. */
        void render (const std::array<float*, capacity>& outputs, int samples, MonoRead read, juce::AudioPlayHead* playHead, Cores cores) noexcept;

        int sourcesPerNote() const noexcept override { return 1; }
        void noteOn (int offset, NoteId note, std::span<const int> slots, int pitch, float velocity, const NoteExpression& start) noexcept override;
        void noteOff (int offset, NoteId note, float velocity) noexcept override;
        void cut (int offset, NoteId note, int slot) noexcept override;
        void expression (int offset, NoteId note, Dimension dimension, float value) noexcept override;
        void global (int offset, const GlobalMessage& message) noexcept override;
        bool isSilent (int slot) const noexcept override;

    private:
        struct Slot
        {
            std::unique_ptr<juce::AudioProcessor> synth;
            std::atomic<State> state { State::detached };
            std::atomic<bool> toldMpe { false };
            std::atomic<std::uint32_t> visits { 0 };    // how many times it was handed back
            std::atomic<float> level { 0.0f };

            // The audio thread's own.
            State now = State::detached;            // for the length of a block
            std::uint32_t visit = 0;
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> audio;
            float gain = 0.0f;
            int quiet = 0;                          // samples
            NoteId note = 0;
            int pitch = 0, channel = 1;
            bool keyDown = false, pedalComesBack = false;

            float cost = 0.0f;                      // the share of a block it takes, smoothed

            // Parameter numbers, one message a block: see `slowly`.
            std::array<std::array<std::uint8_t, 3>, 64> slow {};
            int slowHead = 0, slowCount = 0;
        };

        Slot& at (int slot) noexcept                { return slots[static_cast<std::size_t> (slot)]; }
        const Slot& at (int slot) const noexcept    { return slots[static_cast<std::size_t> (slot)]; }
        Slot* withNote (NoteId note) noexcept;

        static void add (Slot& slot, int offset, int status, int data1, int data2) noexcept;
        void letGo (Slot& slot, int offset, float velocity) noexcept;
        void express (Slot& slot, int offset, Dimension dimension, float value) noexcept;
        static void slowly (Slot& slot, int status, int data1, int data2) noexcept;
        void tellEverything (Slot& slot) noexcept;
        void announceMpe (Slot& slot) const noexcept;

        void renderSlot (int slot) noexcept;

        std::array<Slot, capacity> slots;
        RenderPool pool;

        // For the length of render(), for the workers.
        struct
        {
            const std::array<float*, capacity>* outputs = nullptr;
            int samples = 0;
            MonoRead read = MonoRead::sum;
            juce::AudioPlayHead* playHead = nullptr;
            std::array<int, capacity> order {};
        } part;

        std::atomic<bool> inside { false }, mpeSeen { false };
        std::atomic<std::uint32_t> blocks { 0 };

        double rate = 48000.0;
        int blockSize = 512, fade = 480, hold = 9600;

        // What every note has been told, for copies that were away.
        std::array<std::int16_t, 128> controllers {};
        int bendValue = -1, pressureValue = -1;
        bool pedal = false, mpeNow = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HostedEngine)
    };
}
