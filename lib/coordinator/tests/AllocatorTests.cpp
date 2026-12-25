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

using namespace euryale;
using List = std::vector<int>;

TEST_CASE ("slots: each note gets its own, in the layout's order")
{
    Rig rig { fixedTail (4) };
    for (const auto pitch : { 60, 64, 67, 71 }) rig.on (pitch);

    CHECK (rig.listener.slots() == List { 0, 1, 2, 3 });
    CHECK (rig.engine.sounding() == 4);
}

TEST_CASE ("slots: a busy one sends the note to the nearest free one")
{
    auto settings = fixedTail (8);
    settings.layout = { .kind = LayoutKind::pitchLinear, .lowNote = 60, .highNote = 67 };
    Rig rig { settings };

    rig.on (64);            // slot 4
    rig.on (64, 2);         // wants 4 too: 5, the higher of the two as near
    rig.on (64, 3);         // 3
    CHECK (rig.listener.slots() == List { 4, 5, 3 });
    CHECK (rig.listener.places() == List { 4, 4, 4 });
}

TEST_CASE ("slots: or takes it, if that is the setting")
{
    auto settings = fixedTail (8);
    settings.layout = { .kind = LayoutKind::pitchLinear, .lowNote = 60, .highNote = 67 };
    settings.whenBusy = WhenBusy::stealWanted;
    Rig rig { settings };

    rig.on (64);
    rig.on (64, 2);
    CHECK (rig.listener.slots() == List { 4, 4 });
    CHECK (rig.engine.callsNamed ("cut").size() == 1);
    CHECK (rig.engine.sounding() == 1);
}

TEST_CASE ("slots: when all are busy, the oldest released note goes first, then the oldest held")
{
    Rig rig { fixedTail (3, 10000) };
    rig.on (60); rig.on (61); rig.on (62);      // slots 0 1 2
    rig.off (62);
    rig.off (61);                               // released after 62

    rig.on (70);                                // takes 62's
    rig.on (71);                                // takes 61's
    rig.on (72);                                // nothing released is left: 60, the oldest held
    CHECK (rig.listener.slots() == List { 0, 1, 2, 2, 1, 0 });

    // The key of a note that has lost its slot does nothing any more.
    const auto before = rig.engine.calls.size();
    rig.off (60);
    CHECK (rig.engine.calls.size() == before);
}

TEST_CASE ("slots: a fixed tail frees its slot to the sample")
{
    auto settings = fixedTail (1, 100);       // 4800 samples
    Rig rig { settings };

    rig.block (100, { { 10, 0x90, 60, 100 } });
    rig.block (100, { { 50, 0x80, 60, 0 } });   // released at 150, free at 4950
    rig.run (4800);                             // to 5000
    CHECK (rig.listener.now.empty());

    Rig early { settings };
    early.block (100, { { 0, 0x90, 60, 100 } });
    early.block (100, { { 0, 0x80, 60, 0 } });  // released at 100, free at 4900
    early.block (4799, { { 4699, 0x90, 62, 100 } });    // at 4899
    CHECK (early.engine.callsNamed ("cut").size() == 1);

    Rig late { settings };
    late.engine.tailOf = [] (NoteId) { return Time { 4800 }; };
    late.block (100, { { 0, 0x90, 60, 100 } });
    late.block (100, { { 0, 0x80, 60, 0 } });
    late.block (4801, { { 4700, 0x90, 62, 100 } });     // at 4900
    CHECK (late.engine.callsNamed ("cut").empty());
    CHECK (late.engine.reusedTooSoon == 0);
}

TEST_CASE ("slots: a measured tail frees its slot when the engine says so")
{
    Settings settings;
    settings.slotCount = 1;
    Rig rig { settings };
    rig.engine.tailOf = [] (NoteId) { return Time { 20000 }; };

    rig.on (60);
    rig.off (60);
    rig.run (19000);
    CHECK (rig.listener.now.size() == 1);
    rig.run (2000);
    CHECK (rig.listener.now.empty());
}

TEST_CASE ("slots: the pedal holds them, and lifting it starts the tail")
{
    Rig rig { fixedTail (2, 10) };
    rig.on (60);
    rig.control (64, 127);
    rig.off (60);
    rig.run (48000);
    CHECK (rig.listener.now.size() == 1);
    CHECK (rig.engine.sounding() == 1);

    rig.control (64, 0);
    CHECK (rig.engine.sounding() == 0);
    rig.run (960);
    CHECK (rig.listener.now.empty());
}

TEST_CASE ("slots: same note, same place")
{
    auto settings = fixedTail (8, 10000);
    settings.layout = { .kind = LayoutKind::sequence };
    settings.sameNoteSamePlace = true;
    Rig rig { settings };

    rig.on (60); rig.off (60);      // 0
    rig.on (62); rig.off (62);      // 1
    rig.on (60); rig.off (60);      // 0 again, over its own tail
    rig.on (64);                    // 3: the repeated note used up a draw
    CHECK (rig.listener.slots() == List { 0, 1, 0, 3 });
}

TEST_CASE ("slots: with none available a note is dropped, and said to be")
{
    Rig rig { fixedTail (2) };
    rig.on (60);
    rig.coordinator->setAvailable (0, false, rig.engine);
    rig.coordinator->setAvailable (1, false, rig.engine);
    CHECK (rig.engine.sounding() == 0);
    CHECK (rig.listener.now.empty());

    rig.on (61);
    CHECK (rig.coordinator->notesDropped() == 1);

    rig.coordinator->setAvailable (1, true, rig.engine);
    rig.on (62);
    CHECK (rig.listener.now.at (1) != 0);
}

TEST_CASE ("slots: fewer of them cuts what played in the others and leaves the rest")
{
    Rig rig { fixedTail (8) };
    for (int i = 0; i < 8; ++i) rig.on (60 + i);

    rig.coordinator->apply (fixedTail (4), rig.engine);
    CHECK (rig.engine.sounding() == 4);
    CHECK (rig.listener.now.size() == 4);

    rig.on (80);
    CHECK (rig.listener.placements.back().slot < 4);
}

TEST_CASE ("engine: three sources a note, and nothing else changes")
{
    auto settings = fixedTail (8);
    settings.layout = { .kind = LayoutKind::sequence, .step = 3 };
    Rig rig { settings };
    rig.engine.sources = 3;

    rig.on (60);                    // wants 0: 0, 1, 2
    rig.on (64);                    // wants 3: 3, 4, 5
    CHECK (rig.listener.slots() == List { 0, 1, 2, 3, 4, 5 });
    CHECK (rig.engine.sounding() == 6);

    rig.on (67);                    // wants 6: 6, 7, and one of the oldest note's
    CHECK (rig.engine.sounding() == 8);
    CHECK (rig.engine.callsNamed ("cut").size() == 1);

    for (const auto pitch : { 60, 64, 67 }) rig.off (pitch);
    CHECK (rig.engine.sounding() == 0);
    rig.run (9600);
    CHECK (rig.listener.now.empty());
    CHECK (rig.listener.contradictions == 0);
}

TEST_CASE ("layout reset: at transport start, by a controller, or never")
{
    auto settings = fixedTail (8);
    settings.resetController = 20;
    Rig rig { settings };

    rig.on (60); rig.on (61);
    rig.playing = true;
    rig.on (62);
    rig.control (20, 127);
    rig.on (63);
    CHECK (rig.listener.places() == List { 0, 1, 0, 0 });
    CHECK (rig.engine.callsNamed ("global").empty());      // the controller is ours

    settings.resetOnTransportStart = false;
    Rig other { settings };
    other.on (60);
    other.playing = true;
    other.on (61);
    CHECK (other.listener.places() == List { 0, 1 });
}

TEST_CASE ("transport stop: every note is released, the pedal with it")
{
    Rig rig { fixedTail (8, 10) };
    rig.playing = true;
    rig.on (60); rig.on (61);
    rig.control (64, 127);
    rig.off (60);
    CHECK (rig.engine.sounding() == 2);

    rig.playing = false;
    rig.run (4800);
    CHECK (rig.engine.sounding() == 0);
    CHECK (rig.listener.now.empty());
}

TEST_CASE ("globals: controllers, bend and pressure go to every note, unchanged")
{
    Rig rig { fixedTail() };
    rig.block (64, { { 1, 0xb0, 1, 33 }, { 2, 0xe0, 5, 70 }, { 3, 0xd0, 44, 0 }, { 4, 0xc0, 12, 0 } });
    const auto sent = rig.engine.callsNamed ("global");
    REQUIRE (sent.size() == 4);
    CHECK (sent[0].note == 0xb001); CHECK (sent[0].value == 33.0); CHECK (sent[0].time == 1);
    CHECK (sent[1].note == 0xe005); CHECK (sent[1].value == 70.0);
    CHECK (sent[2].note == 0xd02c);
    CHECK (sent[3].note == 0xc00c);
}
