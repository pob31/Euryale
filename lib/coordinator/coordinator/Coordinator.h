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

#include "Layout.h"
#include "NoteEngine.h"
#include "Settings.h"

#include <array>
#include <span>

namespace euryale
{
    /*  DECIDES WHICH SLOT A NOTE USES, AND WHERE IT BELONGS.

        One call a block, on the audio thread, before the engine's audio. Nothing in here
        allocates, locks or throws. Every decision is made at a sample time, never at a block's
        edge, so the size of the blocks changes nothing (in the measured tail mode the engine's
        silences are learnt once a block, and there it can).

        DECIDING AND PLAYING ARE APART. A decision is taken when the message arrives; the engine
        is told `delay` samples later. Phase 1 has no delay. Phase 2's lookahead is this number.

        IT IS LARGE (a third of a megabyte of queue): keep it on the heap.

        PLACEMENTS ARE PUBLISHED to an Observer: the interface shows them, and phase 2's sender
        of positions listens there. */
    class Coordinator
    {
    public:
        struct Placement
        {
            NoteId note;
            int slot;
            int place;          ///< where the layout wanted it; the slot may be another
            int pitch;
            Time time;
        };

        /** Called from process(), on the audio thread. */
        class Observer
        {
        public:
            virtual ~Observer() = default;
            virtual void placed (const Placement&) noexcept = 0;

            /** The slot is free, or taken by another note, whose placed() follows. */
            virtual void freed (NoteId note, int slot, Time time) noexcept = 0;
        };

        struct Block
        {
            int samples = 0;
            bool playing = false;       ///< the host's transport
        };

        Coordinator() noexcept;

        /** Forgets every note. Not while process() runs. */
        void prepare (double sampleRate, Time delay = 0) noexcept;

        void setObserver (Observer* newObserver) noexcept { observer = newObserver; }

        /** From the audio thread, between blocks. Held notes go on under the old settings'
            slots, except those in slots that are no more. A changed layout starts over. */
        void apply (const Settings& newSettings, NoteEngine& engine) noexcept;
        const Settings& settings() const noexcept { return current; }

        /** Between blocks. A slot whose copy is detached gets no notes; what it played is cut. */
        void setAvailable (int slot, bool isAvailable, NoteEngine& engine) noexcept;

        /** Between blocks: the layout starts over, as at transport start. */
        void resetLayout() noexcept;

        /** `events` in time order. */
        void process (const Block& block, std::span<const MidiEvent> events, NoteEngine& engine) noexcept;

        /** Between blocks: every note is released, the pedal is up. */
        void releaseAll (NoteEngine& engine) noexcept;

        //==============================================================================
        bool isMpe() const noexcept             { return zone.members > 0; }
        int notesDropped() const noexcept       { return dropped; }     ///< for want of any slot
        Time now() const noexcept               { return blockStart; }

    private:
        static constexpr int maxNotes = maxSlots;       // each has a slot at least

        struct Note
        {
            NoteId id = 0;
            std::uint64_t slots = 0;                    // one bit each; none: this entry is unused
            int pitch = 0, channel = 0;
            Time started = 0, released = 0;
            bool keyDown = false, sounding = false;     // sounding: not released, the pedal counted
        };

        struct Channel
        {
            NoteExpression expression;
            // Not yet passed on to a released note: see `expressionFor`.
            std::array<bool, 3> waiting {};
            Time waitingSince = 0;
            int latest = -1;                            // the last note on this channel, if it still has a slot
            NoteId latestId = 0;
            // The parameter number being sent.
            std::uint8_t rpnMsb = 127, rpnLsb = 127;
            bool registered = true;
        };

        struct Zone { int master = 0, members = 0; bool upper = false; };

        struct Command
        {
            enum class Kind : std::uint8_t { noteOn, noteOff, cut, expression, global };
            Kind kind;
            Time time;
            NoteId note;
            int number;                                 // the pitch, the slot or the dimension
            float value;
            int slotCount;
            std::array<int, maxSourcesPerNote> slots;
            NoteExpression start;
            GlobalMessage message;
        };

        void handle (const MidiEvent& event, Time time) noexcept;
        void noteOn (int channel, int pitch, int velocity, Time time) noexcept;
        void noteOff (int channel, int pitch, int velocity, Time time) noexcept;
        void release (Note& note, Time time, float velocity) noexcept;
        void releaseAllAt (Time time) noexcept;
        void pedal (bool down, Time time) noexcept;
        void controller (int channel, int number, int value, Time time) noexcept;
        void parameterNumber (int channel, int number, int value, Time time) noexcept;
        void setZone (Zone newZone, Time time) noexcept;
        void expressionFor (int channel, Dimension dimension, float value, Time time) noexcept;
        void passOnWaiting (Time until) noexcept;
        void passOnWaiting (Channel& channel, Time time) noexcept;

        int choose (int wanted, bool first, int pitch, std::uint64_t taken) const noexcept;
        int slotToSteal (int wanted, std::uint64_t taken) const noexcept;
        void freeEndedTails (Time until) noexcept;
        void freeSilentSlots (const NoteEngine& engine) noexcept;
        void vacate (int slot, Time time) noexcept;

        bool isMember (int channel) const noexcept;
        bool isAvailable (int slot) const noexcept      { return slot >= 0 && slot < current.slotCount && (available >> slot & 1) != 0; }

        void send (const Command& command) noexcept;
        void deliver (Time until) noexcept;
        void deliver (const Command& command, int offset) noexcept;

        Settings current;
        double rate = 48000.0;
        Time delay = 0, blockStart = 0, tail = 0, patience = 0;

        Layout layout;
        std::array<int, 128> placeOfPitch {};           // same note, same place; -1 when unknown

        std::array<Note, maxNotes> notes {};
        std::array<int, maxSlots> owner {};             // an entry of `notes`, or -1
        std::uint64_t available = ~std::uint64_t { 0 };
        NoteId lastId = 0;
        int dropped = 0;

        std::array<Channel, 17> channels {};            // 1 to 16
        Zone zone;
        bool pedalDown = false, wasPlaying = false;

        // Commands on their way to the engine. Full, the oldest goes early: none is ever lost.
        std::array<Command, 4096> queue;
        std::size_t head = 0, queued = 0;

        /*  Parameter numbers and their values, one message a block: a VST3 host turns
            controllers into parameter changes, and those lose their order within a block. */
        std::array<GlobalMessage, 128> slow {};
        std::size_t slowHead = 0, slowQueued = 0;

        NoteEngine* target = nullptr;                   // during a call only
        Time deliveringFrom = 0;
        int deliveringSamples = 0;
        Observer* observer = nullptr;
    };
}
