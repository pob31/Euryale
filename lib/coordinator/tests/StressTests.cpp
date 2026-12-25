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

#include "Allocations.h"
#include "FakeEngine.h"

#include <algorithm>

using namespace euryale;

namespace
{
    struct Timed { Time time; MidiEvent event; };

    /** Chords, overlaps, pedal, and in MPE a channel and gestures for each note. */
    std::vector<Timed> clip (std::uint64_t seed, int length, bool mpe)
    {
        Random random { seed };
        std::vector<Timed> events;
        int channel = 0;

        const auto add = [&events] (Time time, int status, int a, int b)
        { events.push_back ({ time, { 0, static_cast<std::uint8_t> (status), static_cast<std::uint8_t> (a), static_cast<std::uint8_t> (b) } }); };

        for (Time time = 0; time < length; time += random.below (9000))
            for (int i = 0, notes = 1 + random.below (5); i < notes; ++i)
            {
                const auto c = mpe ? 1 + channel++ % 15 : 0;
                const auto pitch = 30 + random.below (60);
                const auto start = time + random.below (300);
                const auto end = start + 200 + random.below (40000);

                if (mpe) { add (start, 0xe0 | c, 0, 64); add (start, 0xd0 | c, 0, 0); }
                add (start, 0x90 | c, pitch, 1 + random.below (127));
                if (mpe)
                    for (auto t = start + 100; t < end + 3000; t += 1000 + random.below (3000))
                        add (t, 0xe0 | c, random.below (128), random.below (128));
                add (end, 0x80 | c, pitch, 64);
                if (random.below (12) == 0) { add (end - 50, 0xb0, 64, 127); add (end + random.below (30000), 0xb0, 64, 0); }
            }

        std::stable_sort (events.begin(), events.end(), [] (const Timed& a, const Timed& b) { return a.time < b.time; });
        return events;
    }

    /** Plays a clip in blocks whose sizes come from `sizes`. */
    void play (Rig& rig, const std::vector<Timed>& events, int length, const std::function<int()>& sizes)
    {
        std::size_t next = 0;

        for (Time at = 0; at < length;)
        {
            const auto samples = static_cast<int> (std::min<Time> (sizes(), length - at));
            std::vector<MidiEvent> here;

            for (; next < events.size() && events[next].time < at + samples; ++next)
            {
                auto event = events[next].event;
                event.offset = static_cast<int> (events[next].time - at);
                here.push_back (event);
            }

            rig.block (samples, here);
            at += samples;
        }
    }

    struct Where { int slot, place, pitch; Time time; bool operator== (const Where&) const = default; };

    std::vector<Where> summary (const Rig& rig)
    {
        std::vector<Where> list;
        for (const auto& p : rig.listener.placements) list.push_back ({ p.slot, p.place, p.pitch, p.time });
        return list;
    }

    constexpr LayoutKind everyKind[] { LayoutKind::pitchLinear, LayoutKind::pitchClass, LayoutKind::sequence,
                                       LayoutKind::shuffle, LayoutKind::random, LayoutKind::chordSpread };
}

TEST_CASE ("replay: with fixed tails the slots are the same whatever the block size")
{
    constexpr int length = 480000;

    for (const auto mpe : { false, true })
        for (const auto kind : everyKind)
        {
            const auto events = clip (static_cast<std::uint64_t> (kind) + 10, length - 60000, mpe);
            auto settings = fixedTail (8, 150);
            settings.layout.kind = kind;
            settings.mpe = mpe ? MpeMode::on : MpeMode::off;

            Rig reference { settings };
            play (reference, events, length, [] { return 512; });
            const auto expected = summary (reference);
            REQUIRE (expected.size() > 80);

            for (const auto size : { 1, 64, 4096 })
            {
                Rig rig { settings };
                play (rig, events, length, [size] { return size; });
                CHECK ((summary (rig) == expected));
                CHECK ((rig.engine.calls == reference.engine.calls));
            }

            // FL Studio's way: another size each time.
            Random sizes { 99 };
            Rig rig { settings };
            play (rig, events, length, [&sizes] { return 1 + sizes.below (1500); });
            CHECK ((summary (rig) == expected));
            CHECK ((rig.engine.calls == reference.engine.calls));
        }
}

TEST_CASE ("replay: with measured tails the wanted places are the same, whatever the synth does")
{
    constexpr int length = 480000;

    for (const auto kind : everyKind)
    {
        const auto events = clip (3, length, false);
        Settings settings;
        settings.layout.kind = kind;
        settings.sameNoteSamePlace = kind == LayoutKind::random;
        std::vector<std::vector<int>> runs;
        std::vector<std::vector<int>> slots;

        for (std::uint64_t run = 0; run < 4; ++run)
        {
            Rig rig { settings };
            rig.engine.tailOf = [run] (NoteId note) { Random r { run * 1000 + note }; return static_cast<Time> (500 + r.below (40000)); };
            play (rig, events, length, [] { return 256; });
            runs.push_back (rig.listener.places());
            slots.push_back (rig.listener.slots());
        }

        for (const auto& run : runs) CHECK ((run == runs[0]));
        CHECK ((slots[0] != slots[1]));       // or this proved nothing
    }
}

TEST_CASE ("stress: no slot is used before its tail ends unless it was cut first")
{
    for (std::uint64_t seed = 0; seed < 30; ++seed)
    {
        auto settings = fixedTail (8, 100);
        settings.tailMode = seed % 2 == 0 ? TailMode::measured : TailMode::fixedTime;
        settings.layout.kind = everyKind[seed % 6];
        settings.whenBusy = seed % 3 == 0 ? WhenBusy::stealWanted : WhenBusy::nearestFree;
        settings.sameNoteSamePlace = seed % 5 == 0;
        Rig rig { settings };
        rig.engine.recording = false;
        if (seed % 2 == 0) rig.engine.tailOf = [] (NoteId note) { return static_cast<Time> (note * 7919 % 30000); };

        play (rig, clip (seed, 960000, false), 960000, [] { return 256; });
        CHECK (rig.engine.reusedTooSoon == 0);
        CHECK (rig.engine.backwards == 0);
        CHECK (rig.engine.outside == 0);
        CHECK (rig.listener.contradictions == 0);
    }
}

/*  Everything at once, at random: notes, pedal, controllers, gestures, transport, new settings,
    slots coming and going. Then every key is let go, and nothing may be left. */
TEST_CASE ("stress: no note is ever stuck")
{
    int notes = 0;

    for (std::uint64_t seed = 1; seed <= 3000; ++seed)
    {
        Random random { seed };
        Rig rig { fixedTail (1 + random.below (16), 20) };
        rig.engine.recording = false;
        rig.engine.sources = 1 + random.below (3);

        for (int step = 0; step < 60; ++step)
        {
            std::vector<MidiEvent> events;
            for (int i = 0, count = random.below (8); i < count; ++i)
            {
                const std::uint8_t kinds[] { 0x90, 0x90, 0x90, 0x80, 0x80, 0xb0, 0xe0, 0xd0, 0xa0 };
                const auto kind = kinds[random.below (9)];
                const int controllers[] { 64, 64, 74, 1, 123, 120, 121, 101, 100, 6 };
                const auto a = kind == 0xb0 ? controllers[random.below (10)] : 55 + random.below (12);
                const int values[] { 0, 6, 15, 127 };
                events.push_back ({ 0, static_cast<std::uint8_t> (kind | random.below (4)), static_cast<std::uint8_t> (a),
                                    static_cast<std::uint8_t> (kind == 0xb0 ? values[random.below (4)] : random.below (128)) });
            }

            const auto samples = 1 + random.below (700);
            for (auto& event : events) event.offset = random.below (samples);
            std::stable_sort (events.begin(), events.end(), [] (const MidiEvent& a, const MidiEvent& b) { return a.offset < b.offset; });

            if (random.below (10) == 0) rig.playing = ! rig.playing;
            rig.engine.begin (samples);
            rig.coordinator->process ({ samples, rig.playing }, events, rig.engine);
            rig.engine.end();

            if (random.below (12) == 0)
            {
                auto next = fixedTail (1 + random.below (16), 1 + random.below (50));
                next.layout.kind = everyKind[random.below (6)];
                next.mpe = static_cast<MpeMode> (random.below (3));
                next.whenBusy = static_cast<WhenBusy> (random.below (2));
                next.tailMode = static_cast<TailMode> (random.below (2));
                next.sameNoteSamePlace = random.below (2) == 0;
                rig.coordinator->apply (next, rig.engine);
            }

            if (random.below (12) == 0) rig.coordinator->setAvailable (random.below (16), random.below (2) == 0, rig.engine);
        }

        notes += static_cast<int> (rig.listener.placements.size());

        // Hands off, by ordinary messages only: every key on every channel, and the pedal.
        std::vector<MidiEvent> letGo;
        for (std::uint8_t channel = 0; channel < 16; ++channel)
        {
            for (std::uint8_t pitch = 50; pitch < 70; ++pitch)
                letGo.push_back ({ 0, static_cast<std::uint8_t> (0x80 | channel), pitch, 0 });
            letGo.push_back ({ 0, static_cast<std::uint8_t> (0xb0 | channel), 64, 0 });
        }

        rig.block (64, letGo);
        rig.run (9600);

        INFO ("seed " << seed);
        REQUIRE (rig.engine.sounding() == 0);
        REQUIRE (rig.listener.now.empty());
        REQUIRE (rig.listener.contradictions == 0);
        REQUIRE (rig.engine.backwards == 0);
    }

    CHECK (notes > 100000);
}

TEST_CASE ("lookahead: decisions stay where they are, and the engine hears them fifty milliseconds on")
{
    constexpr int length = 480000, delay = 2400;
    const auto events = clip (21, length - 100000, true);
    auto settings = fixedTail (8, 150);
    settings.layout.kind = LayoutKind::shuffle;
    settings.mpe = MpeMode::on;

    Rig now { settings }, later { settings, delay };
    play (now, events, length, [] { return 512; });
    play (later, events, length, [] { return 300; });

    CHECK ((summary (later) == summary (now)));
    REQUIRE (later.engine.calls.size() == now.engine.calls.size());

    for (auto& call : now.engine.calls) call.time += delay;
    CHECK ((later.engine.calls == now.engine.calls));
}

TEST_CASE ("real time: a dense performance asks for no memory")
{
    struct Quiet final : NoteEngine
    {
        int sourcesPerNote() const noexcept override { return 2; }
        void noteOn (int, NoteId, std::span<const int>, int, float, const NoteExpression&) noexcept override { ++calls; }
        void noteOff (int, NoteId, float) noexcept override { ++calls; }
        void cut (int, NoteId, int) noexcept override { ++calls; }
        void expression (int, NoteId, Dimension, float) noexcept override { ++calls; }
        void global (int, const GlobalMessage&) noexcept override { ++calls; }
        bool isSilent (int) const noexcept override { return true; }
        int calls = 0;
    } engine;

    const auto events = clip (77, 960000, true);
    const auto coordinator = std::make_unique<Coordinator>();
    coordinator->prepare (48000.0, 2400);
    std::array<MidiEvent, 512> here {};
    std::size_t next = 0;
    const auto before = allocationsSoFar();

    for (int b = 0; b < 7500; ++b)
    {
        std::size_t count = 0;
        const Time start = b * 128;
        for (; next < events.size() && events[next].time < start + 128 && count < here.size(); ++next)
        {
            here[count] = events[next].event;
            here[count++].offset = static_cast<int> (events[next].time - start);
        }

        if (b % 500 == 0)
        {
            Settings settings;
            settings.layout.kind = everyKind[b / 500 % 6];
            settings.mpe = b % 1000 == 0 ? MpeMode::on : MpeMode::automatic;
            coordinator->apply (settings, engine);
        }

        coordinator->process ({ 128, true }, { here.data(), count }, engine);
    }

    CHECK (allocationsSoFar() == before);
    CHECK (engine.calls > 1000);
}
