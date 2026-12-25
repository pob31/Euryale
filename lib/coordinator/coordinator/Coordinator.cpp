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

#include "Coordinator.h"

#include <algorithm>
#include <cstdlib>

namespace euryale
{
    namespace
    {
        constexpr std::uint64_t bit (int slot) noexcept { return std::uint64_t { 1 } << slot; }
        constexpr float unit (int value) noexcept { return static_cast<float> (value) / 127.0f; }
    }

    Coordinator::Coordinator() noexcept
    {
        prepare (48000.0);
    }

    void Coordinator::prepare (double sampleRate, Time newDelay) noexcept
    {
        rate = sampleRate;
        delay = std::max<Time> (0, newDelay);
        blockStart = 0;
        tail = static_cast<Time> (std::max (0, current.fixedTailMs) * rate / 1000.0);
        patience = static_cast<Time> (0.010 * rate);

        notes = {};
        owner.fill (-1);
        channels = {};
        head = queued = slowHead = slowQueued = 0;
        pedalDown = wasPlaying = false;
        dropped = 0;

        if (current.mpe == MpeMode::on)   zone = { 1, 15, false };
        if (current.mpe == MpeMode::off)  zone = {};

        layout.configure (current.layout, current.slotCount, rate);
        placeOfPitch.fill (-1);
    }

    void Coordinator::resetLayout() noexcept
    {
        layout.reset();
        placeOfPitch.fill (-1);
    }

    //==============================================================================
    void Coordinator::apply (const Settings& wanted, NoteEngine& engine) noexcept
    {
        auto next = wanted;
        next.slotCount = std::clamp (next.slotCount, 1, maxSlots);

        if (next == current)
            return;

        target = &engine;
        deliveringFrom = blockStart;
        deliveringSamples = 0;

        const auto before = current;
        current = next;
        tail = static_cast<Time> (std::max (0, current.fixedTailMs) * rate / 1000.0);

        for (int slot = current.slotCount; slot < before.slotCount; ++slot)
            vacate (slot, blockStart);

        if (current.mpe != before.mpe && current.mpe != MpeMode::automatic)
            setZone (current.mpe == MpeMode::on ? Zone { 1, 15, false } : Zone {}, blockStart);

        if (current.layout != before.layout || current.slotCount != before.slotCount)
        {
            layout.configure (current.layout, current.slotCount, rate);
            placeOfPitch.fill (-1);
        }

        deliver (blockStart);
        target = nullptr;
    }

    void Coordinator::setAvailable (int slot, bool isNowAvailable, NoteEngine& engine) noexcept
    {
        if (slot < 0 || slot >= maxSlots)
            return;

        if (isNowAvailable)
        {
            available |= bit (slot);
            return;
        }

        target = &engine;
        deliveringFrom = blockStart;
        deliveringSamples = 0;
        vacate (slot, blockStart);
        available &= ~bit (slot);
        deliver (blockStart);
        target = nullptr;
    }

    void Coordinator::releaseAll (NoteEngine& engine) noexcept
    {
        target = &engine;
        deliveringFrom = blockStart;
        deliveringSamples = 0;
        releaseAllAt (blockStart);
        deliver (blockStart);
        target = nullptr;
    }

    //==============================================================================
    void Coordinator::process (const Block& block, std::span<const MidiEvent> events, NoteEngine& engine) noexcept
    {
        target = &engine;
        deliveringFrom = blockStart;
        deliveringSamples = block.samples;
        const auto blockEnd = blockStart + block.samples;

        if (current.tailMode == TailMode::measured)
            freeSilentSlots (engine);

        if (block.playing != wasPlaying)
        {
            wasPlaying = block.playing;

            if (! block.playing)
                releaseAllAt (blockStart);
            else if (current.resetOnTransportStart)
                resetLayout();
        }

        if (slowQueued > 0)
        {
            Command command {};
            command.kind = Command::Kind::global;
            command.time = blockStart;
            command.message = slow[slowHead];
            slowHead = (slowHead + 1) % slow.size();
            --slowQueued;
            send (command);
        }

        for (const auto& event : events)
        {
            const auto time = blockStart + std::clamp (event.offset, 0, std::max (0, block.samples - 1));
            passOnWaiting (time);
            freeEndedTails (time);
            handle (event, time);
        }

        passOnWaiting (blockEnd - 1);
        freeEndedTails (blockEnd - 1);
        deliver (blockEnd - 1);
        blockStart = blockEnd;
        target = nullptr;
    }

    void Coordinator::handle (const MidiEvent& event, Time time) noexcept
    {
        const auto channel = (event.status & 0x0f) + 1;
        const auto kind = event.status & 0xf0;
        const auto member = isMember (channel);

        // Outside the zone, an MPE stream has nothing for us.
        if (isMpe() && ! member && channel != zone.master)
        {
            // Another zone may still announce itself.
            if (kind == 0xb0) parameterNumber (channel, event.data1, event.data2, time);
            return;
        }

        const auto toAll = [&]
        {
            Command command {};
            command.kind = Command::Kind::global;
            command.time = time;
            command.message = { static_cast<std::uint8_t> (kind), event.data1, event.data2, false };
            send (command);
        };

        switch (kind)
        {
            case 0x90:
                if (event.data2 > 0) { noteOn (channel, event.data1, event.data2, time); break; }
                [[fallthrough]];

            case 0x80:
                noteOff (channel, event.data1, kind == 0x90 ? 64 : event.data2, time);
                break;

            case 0xa0:      // pressure for one key
                for (auto& note : notes)
                    if (note.slots != 0 && note.keyDown && note.channel == channel && note.pitch == event.data1)
                    {
                        Command command {};
                        command.kind = Command::Kind::expression;
                        command.time = time;
                        command.note = note.id;
                        command.number = static_cast<int> (Dimension::pressure);
                        command.value = unit (event.data2);
                        send (command);
                    }
                break;

            case 0xb0:
                if (member && event.data1 == 74) expressionFor (channel, Dimension::slide, unit (event.data2), time);
                else                             controller (channel, event.data1, event.data2, time);
                break;

            case 0xd0:
                if (member) expressionFor (channel, Dimension::pressure, unit (event.data1), time);
                else        toAll();
                break;

            case 0xe0:
                if (member) expressionFor (channel, Dimension::bend, static_cast<float> ((event.data1 | event.data2 << 7) - 8192) / 8192.0f, time);
                else        toAll();
                break;

            case 0xc0:
                toAll();
                break;

            default:
                break;
        }
    }

    //==============================================================================
    void Coordinator::noteOn (int channel, int pitch, int velocity, Time time) noexcept
    {
        // Drawn for every note, used or not: what is wanted next must not depend on this one.
        const auto drawn = layout.next (pitch, time);
        auto& remembered = placeOfPitch[static_cast<std::size_t> (pitch)];
        const auto place = current.sameNoteSamePlace && remembered >= 0 ? remembered : drawn;
        remembered = place;

        const auto sources = std::clamp (target->sourcesPerNote(), 1, std::min (maxSourcesPerNote, current.slotCount));

        Command command {};
        command.kind = Command::Kind::noteOn;
        command.time = time;
        std::uint64_t taken = 0;

        for (int source = 0; source < sources; ++source)
        {
            const auto slot = choose (place, source == 0, pitch, taken);

            if (slot < 0)
                break;

            command.slots[static_cast<std::size_t> (command.slotCount++)] = slot;
            taken |= bit (slot);
        }

        if (command.slotCount == 0)
        {
            ++dropped;
            return;
        }

        for (int i = 0; i < command.slotCount; ++i)
            vacate (command.slots[static_cast<std::size_t> (i)], time);

        // Every entry has a slot, and this note's have just been vacated: there is room.
        const auto entry = static_cast<int> (std::find_if (notes.begin(), notes.end(), [] (const Note& n) { return n.slots == 0; }) - notes.begin());
        auto& note = notes[static_cast<std::size_t> (entry)];
        note = {};
        note.id = ++lastId;
        note.slots = taken;
        note.pitch = pitch;
        note.channel = channel;
        note.started = time;
        note.keyDown = note.sounding = true;

        command.note = note.id;
        command.number = pitch;
        command.value = unit (velocity);

        if (isMember (channel))
        {
            // What came just ahead of the note was meant for it, and not for the tail of the
            // note before it on this channel.
            auto& state = channels[static_cast<std::size_t> (channel)];
            state.waiting = {};
            state.latest = entry;
            state.latestId = note.id;
            command.start = state.expression;
        }

        send (command);

        for (int i = 0; i < command.slotCount; ++i)
        {
            const auto slot = command.slots[static_cast<std::size_t> (i)];
            owner[static_cast<std::size_t> (slot)] = entry;

            if (observer != nullptr)
                observer->placed ({ note.id, slot, place, pitch, time });
        }
    }

    void Coordinator::noteOff (int channel, int pitch, int velocity, Time time) noexcept
    {
        // Every one of them: a key struck twice and let go once leaves nothing hanging.
        for (auto& note : notes)
            if (note.slots != 0 && note.keyDown && note.channel == channel && note.pitch == pitch)
                release (note, time, unit (velocity));
    }

    void Coordinator::release (Note& note, Time time, float velocity) noexcept
    {
        note.keyDown = false;

        Command command {};
        command.kind = Command::Kind::noteOff;
        command.time = time;
        command.note = note.id;
        command.value = velocity;
        send (command);

        if (! pedalDown)
        {
            note.sounding = false;
            note.released = time;
        }
    }

    void Coordinator::releaseAllAt (Time time) noexcept
    {
        if (pedalDown)
        {
            Command command {};
            command.kind = Command::Kind::global;
            command.time = time;
            command.message = { 0xb0, 64, 0, false };
            send (command);
            pedal (false, time);
        }

        for (auto& note : notes)
            if (note.slots != 0 && note.keyDown)
                release (note, time, 0.5f);
    }

    void Coordinator::pedal (bool down, Time time) noexcept
    {
        pedalDown = down;

        if (! down)
            for (auto& note : notes)
                if (note.slots != 0 && note.sounding && ! note.keyDown)
                {
                    note.sounding = false;
                    note.released = time;
                }
    }

    //==============================================================================
    void Coordinator::controller (int channel, int number, int value, Time time) noexcept
    {
        if (number == current.resetController)
        {
            if (value >= 64) resetLayout();
            return;
        }

        if (number == 6 || number == 38 || number == 96 || number == 97 || (number >= 98 && number <= 101))
        {
            parameterNumber (channel, number, value, time);
            return;
        }

        Command command {};
        command.kind = Command::Kind::global;
        command.time = time;
        command.message = { 0xb0, static_cast<std::uint8_t> (number), static_cast<std::uint8_t> (value), false };

        // The engine hears the pedal before what it changes, and "all notes off" after the notes.
        if (number == 64)
        {
            send (command);
            pedal (value >= 64, time);
            return;
        }

        if (number == 120 || number >= 123)
        {
            if (isMember (channel))
            {
                for (auto& note : notes)
                    if (note.slots != 0 && note.keyDown && note.channel == channel)
                        release (note, time, 0.5f);

                return;
            }

            releaseAllAt (time);
        }

        send (command);

        // "Reset all controllers" lifts the pedal in the synth, so here too.
        if (number == 121)
            pedal (false, time);
    }

    /*  Parameter numbers are gathered here and passed on whole, or used up if they are the MPE
        configuration message. */
    void Coordinator::parameterNumber (int channel, int number, int value, Time time) noexcept
    {
        auto& state = channels[static_cast<std::size_t> (channel)];
        const auto byte = static_cast<std::uint8_t> (value);

        if (number >= 98 && number <= 101)
        {
            const auto registered = number >= 100;
            if (registered != state.registered) state.rpnMsb = state.rpnLsb = 127;
            state.registered = registered;
            (number % 2 == 1 ? state.rpnMsb : state.rpnLsb) = byte;
            return;
        }

        if (number != 6 && number != 38 && number != 96 && number != 97)
            return;

        if (state.rpnMsb == 127 && state.rpnLsb == 127)
            return;

        if (state.registered && state.rpnMsb == 0 && state.rpnLsb == 6)
        {
            if (number == 6 && current.mpe == MpeMode::automatic && (channel == 1 || channel == 16))
            {
                const auto members = std::min (value, 15);

                if (members > 0)                                    setZone ({ channel, members, channel == 16 }, time);
                else if (zone.members > 0 && zone.master == channel) setZone ({}, time);
            }

            return;
        }

        const auto queueSlowly = [this] (int controllerNumber, std::uint8_t v, bool toNotes)
        {
            if (slowQueued < slow.size())
                slow[(slowHead + slowQueued++) % slow.size()] = { 0xb0, static_cast<std::uint8_t> (controllerNumber), v, toNotes };
        };

        // A member channel's setting is every note's: once is enough, from the first member.
        const auto member = isMember (channel);
        if (member && channel != (zone.upper ? zone.master - 1 : zone.master + 1))
            return;

        if (slowQueued + 3 > slow.size())
            return;

        queueSlowly (state.registered ? 101 : 99, state.rpnMsb, member);
        queueSlowly (state.registered ? 100 : 98, state.rpnLsb, member);
        queueSlowly (number, byte, member);
    }

    void Coordinator::setZone (Zone wanted, Time time) noexcept
    {
        if (wanted.master == zone.master && wanted.members == zone.members)
            return;

        // Under the new zone nobody would find these notes by their channel again.
        releaseAllAt (time);
        zone = wanted;

        for (auto& channel : channels)
        {
            channel.expression = {};
            channel.waiting = {};
            channel.latest = -1;
        }
    }

    bool Coordinator::isMember (int channel) const noexcept
    {
        if (zone.members == 0)
            return false;

        return zone.upper ? channel < zone.master && channel >= zone.master - zone.members
                          : channel > zone.master && channel <= zone.master + zone.members;
    }

    //==============================================================================
    /*  Bend, slide and pressure of an MPE channel.

        They go to the held notes of the channel at once. With none held they are either the
        released note's last gesture or the start of the next note: Live, for one, resets a
        channel just before the note that uses it again. Only time tells, so they wait for ten
        milliseconds. A note that starts within it takes them; otherwise the released note gets
        them. Without the wait, each new note would jerk the pitch of the tail before it. */
    void Coordinator::expressionFor (int channel, Dimension dimension, float value, Time time) noexcept
    {
        auto& state = channels[static_cast<std::size_t> (channel)];
        (dimension == Dimension::bend ? state.expression.bend : dimension == Dimension::slide ? state.expression.slide : state.expression.pressure) = value;

        bool held = false;

        for (const auto& note : notes)
            if (note.slots != 0 && note.keyDown && note.channel == channel)
            {
                held = true;
                Command command {};
                command.kind = Command::Kind::expression;
                command.time = time;
                command.note = note.id;
                command.number = static_cast<int> (dimension);
                command.value = value;
                send (command);
            }

        if (! held)
        {
            if (state.waiting == std::array<bool, 3> {})
                state.waitingSince = time;

            state.waiting[static_cast<std::size_t> (dimension)] = true;
        }
    }

    void Coordinator::passOnWaiting (Time until) noexcept
    {
        if (zone.members == 0)
            return;

        // In time order, for the engine's offsets: the earliest first.
        for (;;)
        {
            Channel* first = nullptr;

            for (auto& channel : channels)
                if (channel.waiting != std::array<bool, 3> {} && channel.waitingSince + patience <= until
                    && (first == nullptr || channel.waitingSince < first->waitingSince))
                    first = &channel;

            if (first == nullptr)
                return;

            passOnWaiting (*first, first->waitingSince + patience);
        }
    }

    void Coordinator::passOnWaiting (Channel& channel, Time time) noexcept
    {
        const auto waiting = channel.waiting;
        channel.waiting = {};

        if (channel.latest < 0)
            return;

        const auto& note = notes[static_cast<std::size_t> (channel.latest)];

        if (note.slots == 0 || note.id != channel.latestId)
            return;

        // Its tail may have ended while this waited; whether its slot has been given back yet
        // depends on the size of the block.
        if (current.tailMode == TailMode::fixedTime && ! note.sounding && note.released + tail <= time)
            return;

        for (std::size_t i = 0; i < waiting.size(); ++i)
            if (waiting[i])
            {
                Command command {};
                command.kind = Command::Kind::expression;
                command.time = time;
                command.note = note.id;
                command.number = static_cast<int> (i);
                command.value = i == 0 ? channel.expression.bend : i == 1 ? channel.expression.slide : channel.expression.pressure;
                send (command);
            }
    }

    //==============================================================================
    /** The slot for one source of a note, or -1 when none may be used at all. */
    int Coordinator::choose (int wanted, bool first, int pitch, std::uint64_t taken) const noexcept
    {
        if (first && isAvailable (wanted))
        {
            const auto entry = owner[static_cast<std::size_t> (wanted)];

            if (entry < 0 || current.whenBusy == WhenBusy::stealWanted)
                return wanted;

            // Its own tail does not send a repeated note elsewhere.
            const auto& there = notes[static_cast<std::size_t> (entry)];
            if (current.sameNoteSamePlace && ! there.sounding && there.pitch == pitch)
                return wanted;
        }

        // The nearest free one; of two as near, the higher.
        for (int distance = 0; distance < maxSlots; ++distance)
            for (const auto slot : { wanted + distance, wanted - distance })
                if (slot >= 0 && slot < maxSlots && isAvailable (slot) && (taken & bit (slot)) == 0 && owner[static_cast<std::size_t> (slot)] < 0)
                    return slot;

        return slotToSteal (wanted, taken);
    }

    /** The oldest released note first, then the oldest held one. Of its slots, the nearest. */
    int Coordinator::slotToSteal (int wanted, std::uint64_t taken) const noexcept
    {
        const Note* victim = nullptr;
        std::uint64_t usable = 0;

        for (int slot = 0; slot < current.slotCount; ++slot)
            if (isAvailable (slot) && (taken & bit (slot)) == 0)
                usable |= bit (slot);

        for (const auto& note : notes)
        {
            if ((note.slots & usable) == 0)
                continue;

            const auto better = [&note, victim]
            {
                if (note.sounding != victim->sounding) return ! note.sounding;
                const auto a = note.sounding ? note.started : note.released, b = victim->sounding ? victim->started : victim->released;
                return a != b ? a < b : note.id < victim->id;
            };

            if (victim == nullptr || better())
                victim = &note;
        }

        if (victim == nullptr)
            return -1;

        int nearest = -1;
        for (int slot = 0; slot < maxSlots; ++slot)
            if ((victim->slots & usable & bit (slot)) != 0 && (nearest < 0 || std::abs (slot - wanted) < std::abs (nearest - wanted)))
                nearest = slot;

        return nearest;
    }

    /** Takes the slot from the note in it, if any. */
    void Coordinator::vacate (int slot, Time time) noexcept
    {
        auto& entry = owner[static_cast<std::size_t> (slot)];

        if (entry < 0)
            return;

        auto& note = notes[static_cast<std::size_t> (entry)];
        entry = -1;
        note.slots &= ~bit (slot);

        Command command {};
        command.kind = Command::Kind::cut;
        command.time = time;
        command.note = note.id;
        command.number = slot;
        send (command);

        if (observer != nullptr)
            observer->freed (note.id, slot, time);
    }

    void Coordinator::freeEndedTails (Time until) noexcept
    {
        if (current.tailMode != TailMode::fixedTime)
            return;

        for (auto& note : notes)
            if (note.slots != 0 && ! note.sounding && note.released + tail <= until)
                for (int slot = 0; slot < maxSlots; ++slot)
                    if ((note.slots & bit (slot)) != 0)
                    {
                        note.slots &= ~bit (slot);
                        owner[static_cast<std::size_t> (slot)] = -1;

                        if (observer != nullptr)
                            observer->freed (note.id, slot, note.released + tail);
                    }
    }

    void Coordinator::freeSilentSlots (const NoteEngine& engine) noexcept
    {
        for (auto& note : notes)
        {
            // The engine must have heard the release, in a block it has played since.
            if (note.slots == 0 || note.sounding || note.released + delay >= blockStart)
                continue;

            for (int slot = 0; slot < maxSlots; ++slot)
                if ((note.slots & bit (slot)) != 0 && engine.isSilent (slot))
                {
                    note.slots &= ~bit (slot);
                    owner[static_cast<std::size_t> (slot)] = -1;

                    if (observer != nullptr)
                        observer->freed (note.id, slot, blockStart);
                }
        }
    }

    //==============================================================================
    void Coordinator::send (const Command& command) noexcept
    {
        if (queued == queue.size())
        {
            deliver (queue[head], static_cast<int> (std::clamp<Time> (queue[head].time + delay - deliveringFrom, 0, std::max (0, deliveringSamples - 1))));
            head = (head + 1) % queue.size();
            --queued;
        }

        queue[(head + queued) % queue.size()] = command;
        ++queued;
    }

    /** Hands the engine everything due by `until`. */
    void Coordinator::deliver (Time until) noexcept
    {
        while (queued > 0 && queue[head].time + delay <= until)
        {
            deliver (queue[head], static_cast<int> (std::max<Time> (0, queue[head].time + delay - deliveringFrom)));
            head = (head + 1) % queue.size();
            --queued;
        }
    }

    void Coordinator::deliver (const Command& command, int offset) noexcept
    {
        switch (command.kind)
        {
            case Command::Kind::noteOn:
                target->noteOn (offset, command.note, { command.slots.data(), static_cast<std::size_t> (command.slotCount) }, command.number, command.value, command.start);
                break;
            case Command::Kind::noteOff:    target->noteOff (offset, command.note, command.value); break;
            case Command::Kind::cut:        target->cut (offset, command.note, command.number); break;
            case Command::Kind::expression: target->expression (offset, command.note, static_cast<Dimension> (command.number), command.value); break;
            case Command::Kind::global:     target->global (offset, command.message); break;
        }
    }
}
