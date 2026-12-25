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

#include <doctest/doctest.h>

#include <coordinator/Layout.h>

#include <algorithm>
#include <cstdlib>
#include <set>
#include <vector>

using namespace euryale;

namespace
{
    Layout make (LayoutSettings settings, int places)
    {
        Layout layout;
        layout.configure (settings, places, 48000.0);
        return layout;
    }

    std::vector<int> draw (Layout& layout, int count, int pitch = 60)
    {
        std::vector<int> places;
        for (int i = 0; i < count; ++i) places.push_back (layout.next (pitch, i * 48000));
        return places;
    }

    using List = std::vector<int>;
}

TEST_CASE ("layout: pitch runs from low to high, and back when reversed")
{
    LayoutSettings settings { .kind = LayoutKind::pitchLinear, .lowNote = 40, .highNote = 55 };
    auto layout = make (settings, 8);

    CHECK (layout.next (40, 0) == 0);
    CHECK (layout.next (41, 0) == 0);
    CHECK (layout.next (42, 0) == 1);
    CHECK (layout.next (55, 0) == 7);
    CHECK (layout.next (0, 0) == 0);        // beyond the ends, the ends
    CHECK (layout.next (127, 0) == 7);

    settings.reverse = true;
    layout = make (settings, 8);
    CHECK (layout.next (40, 0) == 7);
    CHECK (layout.next (55, 0) == 0);
}

TEST_CASE ("layout: octaves share a place")
{
    auto layout = make ({ .kind = LayoutKind::pitchClass, .rootNote = 2 }, 12);
    CHECK (layout.next (62, 0) == 0);       // D
    CHECK (layout.next (74, 0) == 0);
    CHECK (layout.next (2, 0) == 0);
    CHECK (layout.next (61, 0) == 11);      // C sharp, just under it
}

TEST_CASE ("layout: a sequence goes forward, backward and there and back")
{
    auto layout = make ({ .kind = LayoutKind::sequence }, 4);
    CHECK (draw (layout, 6) == List { 0, 1, 2, 3, 0, 1 });

    layout = make ({ .kind = LayoutKind::sequence, .direction = Direction::backward }, 4);
    CHECK (draw (layout, 6) == List { 3, 2, 1, 0, 3, 2 });

    layout = make ({ .kind = LayoutKind::sequence, .direction = Direction::pingPong }, 4);
    CHECK (draw (layout, 8) == List { 0, 1, 2, 3, 2, 1, 0, 1 });

    layout = make ({ .kind = LayoutKind::sequence, .step = 3 }, 8);
    CHECK (draw (layout, 5) == List { 0, 3, 6, 1, 4 });
}

TEST_CASE ("layout: a shuffle plays every place once before any again")
{
    for (std::uint64_t seed = 1; seed <= 50; ++seed)
    {
        auto layout = make ({ .kind = LayoutKind::shuffle, .seed = seed }, 8);
        const auto places = draw (layout, 80);

        for (std::size_t round = 0; round < 10; ++round)
            REQUIRE (std::set<int> (places.begin() + static_cast<std::ptrdiff_t> (round * 8), places.begin() + static_cast<std::ptrdiff_t> (round * 8 + 8)).size() == 8);

        for (std::size_t i = 1; i < places.size(); ++i)
            REQUIRE (places[i] != places[i - 1]);
    }
}

TEST_CASE ("layout: random keeps its distance from the last note")
{
    auto layout = make ({ .kind = LayoutKind::random, .seed = 7, .minimumDistance = 3 }, 8);
    const auto places = draw (layout, 2000);

    for (std::size_t i = 1; i < places.size(); ++i)
        REQUIRE (std::abs (places[i] - places[i - 1]) >= 3);

    CHECK (std::set<int> (places.begin(), places.end()).size() == 8);

    // A distance no place can keep gives way instead of hanging.
    layout = make ({ .kind = LayoutKind::random, .minimumDistance = 100 }, 4);
    for (const auto place : draw (layout, 100)) { CHECK (place >= 0); CHECK (place < 4); }
}

TEST_CASE ("layout: a chord fans out around its centre, and the next one starts there again")
{
    auto layout = make ({ .kind = LayoutKind::chordSpread, .centre = 4, .width = 5, .chordWindowMs = 30 }, 8);

    CHECK (layout.next (60, 0) == 4);
    CHECK (layout.next (64, 100) == 5);
    CHECK (layout.next (67, 200) == 3);
    CHECK (layout.next (71, 1440) == 6);    // thirty milliseconds, still in
    CHECK (layout.next (74, 1441) == 4);    // one sample later, a new chord
}

TEST_CASE ("layout: a seed gives the same places on every platform")
{
    // Saved sessions depend on these. If they change, put the generator or the layout back.
    auto shuffle = make ({ .kind = LayoutKind::shuffle, .seed = 2026 }, 8);
    CHECK (draw (shuffle, 16) == List { 0, 5, 2, 7, 1, 4, 3, 6, 4, 7, 0, 3, 1, 6, 5, 2 });

    auto random = make ({ .kind = LayoutKind::random, .seed = 2026, .minimumDistance = 2 }, 16);
    CHECK (draw (random, 16) == List { 13, 6, 11, 5, 13, 9, 15, 11, 4, 2, 7, 14, 4, 6, 11, 2 });
}

TEST_CASE ("layout: looking ahead uses nothing up, with more places than slots")
{
    for (const auto kind : { LayoutKind::sequence, LayoutKind::shuffle, LayoutKind::random, LayoutKind::chordSpread })
    {
        auto layout = make ({ .kind = kind, .seed = 5 }, 200);
        std::set<int> seen;

        for (int i = 0; i < 1000; ++i)
        {
            const auto ahead = layout.peek (60, i * 100);
            REQUIRE (layout.peek (60, i * 100) == ahead);
            const auto place = layout.next (60, i * 100);
            REQUIRE (place == ahead);
            REQUIRE (place >= 0);
            REQUIRE (place < 200);
            seen.insert (place);
        }

        if (kind != LayoutKind::chordSpread)
            CHECK (seen.size() > 150);
    }
}

TEST_CASE ("layout: starting over gives the same places again")
{
    auto layout = make ({ .kind = LayoutKind::shuffle, .seed = 9 }, 16);
    const auto first = draw (layout, 40);
    layout.reset();
    CHECK (draw (layout, 40) == first);
}
