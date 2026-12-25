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

#include <doctest/doctest.h>

#include <coordinator/Coordinator.h>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

/*  An engine with no sound, which knows what a synth would be doing and objects to what no
    synth should be asked. Tails are programmable: `tailOf` gives each note's, in samples. */
struct FakeEngine final : euryale::NoteEngine
{
    using NoteId = euryale::NoteId;
    using Time = euryale::Time;

    struct Voice { NoteId note = 0; int pitch = 0; bool key = false; bool sounding = false; Time silentAt = 0; };
    struct Call
    {
        std::string what;
        Time time;
        NoteId note;
        double value;

        bool operator== (const Call& other) const       // the same to the bit, said so that no compiler objects
        {
            return what == other.what && time == other.time && note == other.note && ! (value < other.value) && ! (other.value < value);
        }
    };

    int sources = 1;
    std::function<Time (NoteId)> tailOf = [] (NoteId) { return Time { 4800 }; };

    std::array<Voice, euryale::maxSlots> slots {};
    std::map<NoteId, euryale::NoteExpression> expressions;
    std::vector<Call> calls;
    bool recording = true;
    bool pedal = false;
    Time start = 0;
    int lastOffset = 0, blockSize = 0;
    int reusedTooSoon = 0, backwards = 0, outside = 0;

    int sourcesPerNote() const noexcept override { return sources; }

    void begin (int samples) { lastOffset = 0; blockSize = samples; }
    void end() { start += blockSize; lastOffset = 0; }

    void noteOn (int offset, NoteId note, std::span<const int> given, int pitch, float velocity, const euryale::NoteExpression& first) noexcept override
    {
        log (offset, "on", note, velocity);
        expressions[note] = first;

        for (const auto slot : given)
        {
            auto& voice = slots[static_cast<std::size_t> (slot)];
            if (voice.note != 0 && (voice.sounding || voice.silentAt > start + offset)) ++reusedTooSoon;
            voice = { note, pitch, true, true, 0 };
        }
    }

    void noteOff (int offset, NoteId note, float) noexcept override
    {
        log (offset, "off", note, 0);
        for (auto& voice : slots)
            if (voice.note == note)
            {
                voice.key = false;
                if (! pedal) quieten (voice, offset);
            }
    }

    void cut (int offset, NoteId note, int slot) noexcept override
    {
        log (offset, "cut", note, slot);
        auto& voice = slots[static_cast<std::size_t> (slot)];
        CHECK (voice.note == note);
        voice = {};
    }

    void expression (int offset, NoteId note, euryale::Dimension dimension, float value) noexcept override
    {
        log (offset, dimension == euryale::Dimension::bend ? "bend" : dimension == euryale::Dimension::slide ? "slide" : "pressure", note, static_cast<double> (value));
        auto& e = expressions[note];
        (dimension == euryale::Dimension::bend ? e.bend : dimension == euryale::Dimension::slide ? e.slide : e.pressure) = value;
    }

    void global (int offset, const euryale::GlobalMessage& m) noexcept override
    {
        log (offset, m.toNoteChannels ? "global to notes" : "global", static_cast<NoteId> (m.status << 8 | m.data1), m.data2);

        if (m.status == 0xb0 && (m.data1 == 64 || m.data1 == 121))
        {
            pedal = m.data1 == 64 && m.data2 >= 64;
            if (! pedal)
                for (auto& voice : slots)
                    if (voice.sounding && ! voice.key) quieten (voice, offset);
        }
    }

    bool isSilent (int slot) const noexcept override
    {
        const auto& voice = slots[static_cast<std::size_t> (slot)];
        return ! voice.sounding && voice.silentAt <= start;
    }

    int sounding() const
    {
        int count = 0;
        for (const auto& voice : slots) count += voice.sounding ? 1 : 0;
        return count;
    }

    std::vector<Call> callsNamed (const std::string& name) const
    {
        std::vector<Call> found;
        for (const auto& call : calls) if (call.what == name) found.push_back (call);
        return found;
    }

private:
    void quieten (Voice& voice, int offset) { voice.sounding = false; voice.silentAt = start + offset + tailOf (voice.note); }

    void log (int offset, const char* what, NoteId note, double value)
    {
        if (offset < lastOffset) ++backwards;
        if (offset < 0 || (blockSize > 0 && offset >= blockSize)) ++outside;
        lastOffset = offset;
        if (recording) calls.push_back ({ what, start + offset, note, value });
    }
};

//==============================================================================
/** Rebuilds who is where from the published events alone, as phase 2's sender will. */
struct Listener final : euryale::Coordinator::Observer
{
    std::vector<euryale::Coordinator::Placement> placements;
    std::map<int, euryale::NoteId> now;
    int contradictions = 0;

    void placed (const euryale::Coordinator::Placement& p) noexcept override
    {
        if (now.count (p.slot) != 0) ++contradictions;
        now[p.slot] = p.note;
        placements.push_back (p);
    }

    void freed (euryale::NoteId note, int slot, euryale::Time) noexcept override
    {
        const auto found = now.find (slot);
        if (found == now.end() || found->second != note) ++contradictions;
        else now.erase (found);
    }

    std::vector<int> slots() const  { std::vector<int> v; for (const auto& p : placements) v.push_back (p.slot); return v; }
    std::vector<int> places() const { std::vector<int> v; for (const auto& p : placements) v.push_back (p.place); return v; }
};

//==============================================================================
/** A coordinator, an engine and a listener, fed by hand. Times are in samples from the start. */
struct Rig
{
    std::unique_ptr<euryale::Coordinator> coordinator = std::make_unique<euryale::Coordinator>();
    FakeEngine engine;
    Listener listener;
    bool playing = false;
    std::vector<euryale::MidiEvent> pending;

    explicit Rig (euryale::Settings settings = {}, euryale::Time delay = 0)
    {
        coordinator->setObserver (&listener);
        coordinator->apply (settings, engine);
        coordinator->prepare (48000.0, delay);
    }

    /** One block, with these messages in it. */
    void block (int samples, std::vector<euryale::MidiEvent> events = {})
    {
        engine.begin (samples);
        coordinator->process ({ samples, playing }, events, engine);
        engine.end();
    }

    void run (int samples) { while (samples > 0) { block (std::min (samples, 480)); samples -= 480; } }

    void on (int pitch, int channel = 1, int velocity = 100)  { block (48, { { 0, byte (0x90 | (channel - 1)), byte (pitch), byte (velocity) } }); }
    void off (int pitch, int channel = 1)                     { block (48, { { 0, byte (0x80 | (channel - 1)), byte (pitch), 64 } }); }
    void control (int number, int value, int channel = 1)     { block (48, { { 0, byte (0xb0 | (channel - 1)), byte (number), byte (value) } }); }

    static std::uint8_t byte (int value) { return static_cast<std::uint8_t> (value); }
};

inline euryale::Settings fixedTail (int slots = 8, int tailMs = 100)
{
    euryale::Settings settings;
    settings.slotCount = slots;
    settings.tailMode = euryale::TailMode::fixedTime;
    settings.fixedTailMs = tailMs;
    return settings;
}
