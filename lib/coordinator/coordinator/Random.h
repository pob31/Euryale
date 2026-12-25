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

#include <cstdint>

namespace euryale
{
    /*  THE LAYOUTS' RANDOM GENERATOR, ours because a seed is saved in sessions and cues: the
        same seed must give the same places on Windows, macOS and Linux, for ever. The
        standard library fixes its engines' output but not what std::shuffle or
        std::uniform_int_distribution make of it, and those differ between compilers.

        SplitMix64 (Steele, Lea and Flood, 2014; the constants are the public domain
        reference's). Nothing here allocates, locks or throws. Changing any result breaks
        saved sessions: the reference values in tests/RandomTests.cpp say so. */
    class Random
    {
    public:
        constexpr explicit Random (std::uint64_t seed = 0) noexcept : state (seed) {}

        constexpr std::uint64_t next() noexcept
        {
            state += 0x9e3779b97f4a7c15ULL;
            auto z = state;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
            return z ^ (z >> 31);
        }

        /** A whole number from 0 up to, not including, `bound`. Nought for a bound below two.

            One call always uses exactly one step of the generator, so what is drawn later
            never depends on the bound. The high 32 bits are scaled rather than taken modulo;
            for bounds as small as ours the bias is below one in sixty million. */
        constexpr int below (int bound) noexcept
        {
            const auto high = next() >> 32;
            return bound < 2 ? 0 : static_cast<int> ((high * static_cast<std::uint64_t> (bound)) >> 32);
        }

    private:
        std::uint64_t state;
    };
}
