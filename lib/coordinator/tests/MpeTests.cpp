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

#include "FakeEngine.h"

#include <algorithm>

using namespace euryale;

namespace
{
    Settings mpe (int slots = 8, int tailMs = 1000)
    {
        auto settings = fixedTail (slots, tailMs);
        settings.mpe = MpeMode::on;
        return settings;
    }

    constexpr std::uint8_t on = 0x90, off = 0x80, control = 0xb0, pressure = 0xd0, bend = 0xe0;

    MidiEvent event (int offset, std::uint8_t kind, int channel, int a, int b = 0)
    {
        return { offset, static_cast<std::uint8_t> (kind | (channel - 1)), static_cast<std::uint8_t> (a), static_cast<std::uint8_t> (b) };
    }
}

TEST_CASE ("mpe: a note's gestures stay with the note")
{
    Rig rig { mpe() };
    rig.block (480, { event (0, on, 2, 60, 100), event (0, on, 3, 64, 100),
                      event (100, bend, 2, 0, 96), event (200, control, 3, 74, 127), event (300, pressure, 2, 127) });

    CHECK (rig.engine.expressions[1].bend == 0.5f);
    CHECK (rig.engine.expressions[1].pressure == 1.0f);
    CHECK (rig.engine.expressions[1].slide == 0.5f);
    CHECK (rig.engine.expressions[2].bend == 0.0f);
    CHECK (rig.engine.expressions[2].slide == 1.0f);
    CHECK (rig.engine.callsNamed ("global").empty());
}

TEST_CASE ("mpe: what comes just before a note belongs to it")
{
    Rig rig { mpe() };
    rig.block (480, { event (10, bend, 2, 0, 96), event (10, pressure, 2, 64), event (10, control, 2, 74, 0), event (10, on, 2, 60, 100) });

    const auto start = rig.engine.expressions[1];
    CHECK (start.bend == 0.5f);
    CHECK (start.slide == 0.0f);
    CHECK (start.pressure == doctest::Approx (64.0 / 127.0));
    CHECK (rig.engine.callsNamed ("bend").empty());         // it came with the note, not after
}

/*  From the author's Live 12 on 2026-12-26 (docs/spikes/1.2-buses.md): for each note Live
    puts the channel's bend, pressure and slide back to rest, and then plays. */
TEST_CASE ("mpe: Live's reset before a note leaves the tail of the last one alone")
{
    Rig rig { mpe() };
    rig.block (480, { event (0, on, 2, 48, 100), event (0, on, 3, 52, 100) });
    rig.block (480, { event (5, bend, 2, 0, 80) });                             // the player bends the first
    rig.block (480, { event (0, off, 2, 48, 64) });

    rig.block (480, { event (7, bend, 2, 0, 64), event (7, pressure, 2, 0), event (7, control, 2, 74, 0), event (7, on, 2, 48, 100) });
    rig.run (4800);

    CHECK (rig.engine.expressions[1].bend == 0.25f);        // the tail keeps its pitch
    CHECK (rig.engine.expressions[3].bend == 0.0f);         // the new note starts straight
    CHECK (rig.engine.expressions[3].slide == 0.0f);
}

TEST_CASE ("mpe: the reset may come a little earlier, or in the block before")
{
    Rig rig { mpe() };
    rig.block (480, { event (0, on, 2, 48, 100), event (5, bend, 2, 0, 80), event (400, off, 2, 48, 64) });
    rig.block (128, { event (120, bend, 2, 0, 64) });
    rig.block (128, { event (100, on, 2, 50, 100) });       // 108 samples later
    rig.run (4800);
    CHECK (rig.engine.expressions[1].bend == 0.25f);
}

TEST_CASE ("mpe: a released note still follows its finger")
{
    Rig rig { mpe() };
    rig.block (480, { event (0, on, 2, 48, 100), event (100, off, 2, 48, 64), event (200, bend, 2, 0, 96) });
    CHECK (rig.engine.expressions[1].bend == 0.0f);         // not known yet whose it is
    rig.block (480);
    CHECK (rig.engine.expressions[1].bend == 0.5f);
    REQUIRE (rig.engine.callsNamed ("bend").size() == 1);
    CHECK (rig.engine.callsNamed ("bend")[0].time == 680);  // ten milliseconds, to the sample
}

TEST_CASE ("mpe: the master channel speaks to every note")
{
    Rig rig { mpe() };
    rig.block (480, { event (0, on, 2, 60, 100), event (1, bend, 1, 0, 96), event (2, control, 1, 64, 127), event (3, off, 2, 60, 0) });
    CHECK (rig.engine.callsNamed ("global").size() == 2);
    CHECK (rig.engine.expressions[1].bend == 0.0f);
    CHECK (rig.engine.sounding() == 1);                     // the master's pedal holds it
}

TEST_CASE ("mpe: the configuration message switches it on and off")
{
    Rig rig { fixedTail() };
    CHECK_FALSE (rig.coordinator->isMpe());

    // As Live sends it.
    rig.block (128, { event (0, control, 1, 121, 0), event (0, control, 1, 100, 6), event (0, control, 1, 101, 0), event (0, control, 1, 6, 15) });
    CHECK (rig.coordinator->isMpe());
    rig.run (4800);
    CHECK (rig.engine.callsNamed ("global").size() == 1);   // "reset controllers"; the rest was for us

    rig.block (128, { event (0, on, 16, 60, 100), event (1, bend, 16, 0, 96) });
    CHECK (rig.engine.expressions[1].bend == 0.5f);

    rig.block (128, { event (0, control, 1, 101, 0), event (0, control, 1, 100, 6), event (0, control, 1, 6, 0) });
    CHECK_FALSE (rig.coordinator->isMpe());
    CHECK (rig.engine.sounding() == 0);                     // nobody could have let go of it

    auto fixed = fixedTail();
    fixed.mpe = MpeMode::off;
    Rig never { fixed };
    never.block (128, { event (0, control, 1, 101, 0), event (0, control, 1, 100, 6), event (0, control, 1, 6, 15) });
    CHECK_FALSE (never.coordinator->isMpe());
}

TEST_CASE ("mpe: the upper zone, with its master on channel 16")
{
    Rig rig { fixedTail() };
    rig.block (128, { event (0, control, 16, 101, 0), event (0, control, 16, 100, 6), event (0, control, 16, 6, 5) });
    rig.block (128, { event (0, on, 15, 60, 100), event (1, bend, 15, 0, 96), event (2, bend, 16, 0, 80), event (3, on, 3, 70, 100) });
    CHECK (rig.engine.expressions[1].bend == 0.5f);
    CHECK (rig.engine.callsNamed ("global").size() == 1);
    CHECK (rig.engine.sounding() == 1);                     // channel 3 is outside the zone
}

TEST_CASE ("parameter numbers go out one message a block")
{
    Rig rig { mpe() };

    // A bend range of 24 on every member channel, as a controller sends it: once is enough.
    std::vector<MidiEvent> events;
    for (int channel = 2; channel <= 16; ++channel)
        for (const auto& [number, value] : { std::pair { 101, 0 }, { 100, 0 }, { 6, 24 } })
            events.push_back (event (0, control, channel, number, value));

    rig.block (128, events);
    CHECK (rig.engine.callsNamed ("global to notes").empty());

    for (int i = 1; i <= 5; ++i)
    {
        rig.block (128);
        CHECK (rig.engine.callsNamed ("global to notes").size() == static_cast<std::size_t> (std::min (i, 3)));
    }

    const auto sent = rig.engine.callsNamed ("global to notes");
    CHECK (sent[0].note == 0xb065); CHECK (sent[1].note == 0xb064); CHECK (sent[2].note == 0xb006);
    CHECK (sent[2].value == 24.0);
}
