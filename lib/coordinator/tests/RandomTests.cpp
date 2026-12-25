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

#include <coordinator/Random.h>
#include <coordinator/Types.h>

#include <array>
#include <cstdint>

TEST_CASE ("random: the generator gives SplitMix64's published values")
{
    // Seed 1234567, the reference sequence used by other implementations' tests.
    euryale::Random random { 1234567 };

    CHECK (random.next() == 6457827717110365317ULL);
    CHECK (random.next() == 3203168211198807973ULL);
    CHECK (random.next() == 9817491932198370423ULL);
    CHECK (random.next() == 4593380528125082431ULL);
    CHECK (random.next() == 16408922859458223821ULL);
}

TEST_CASE ("random: a seed gives the same slots on every platform")
{
    /*  Saved sessions depend on these numbers. If this fails, the generator changed: put it
        back rather than changing the numbers. */
    euryale::Random random { 1234567 };
    const std::array<int, 5> expected { 5, 2, 8, 3, 14 };

    for (const auto slot : expected)
        CHECK (random.below (16) == slot);
}

TEST_CASE ("random: every value is in range and every slot is reached")
{
    euryale::Random random { 1 };

    for (const int bound : { 2, 8, 16, euryale::maxSlots })
    {
        std::array<int, euryale::maxSlots> hits {};

        for (int i = 0; i < 1000 * bound; ++i)
        {
            const auto value = random.below (bound);
            REQUIRE (value >= 0);
            REQUIRE (value < bound);
            ++hits[static_cast<std::size_t> (value)];
        }

        // About a thousand each. The margin is wide; the seed is fixed, so this never flickers.
        for (int slot = 0; slot < bound; ++slot)
        {
            CHECK (hits[static_cast<std::size_t> (slot)] > 800);
            CHECK (hits[static_cast<std::size_t> (slot)] < 1200);
        }
    }
}

TEST_CASE ("random: a draw uses one step whatever its bound")
{
    euryale::Random a { 42 }, b { 42 };

    a.below (1);
    a.below (0);
    b.below (16);
    b.below (3);

    CHECK (a.next() == b.next());
}
