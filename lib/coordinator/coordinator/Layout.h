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

#include "Random.h"
#include "Settings.h"

#include <array>

namespace euryale
{
    /*  THE RULE THAT TURNS NOTES INTO PLACES. It never learns what is busy: that is what makes
        the wanted places the same on every run. It has more or fewer places than there are
        slots without noticing, which phase 2 needs.

        A value, copied freely: no allocation. */
    class Layout
    {
    public:
        /** Starts again from the seed. */
        void configure (const LayoutSettings& newSettings, int newPlaceCount, double sampleRate) noexcept;

        void reset() noexcept;

        /** The place of the next note. */
        int next (int pitch, Time time) noexcept;

        /** What next() would say, without using it up: phase 2 parks a slot there early. */
        int peek (int pitch, Time time) const noexcept
        {
            auto copy = *this;
            return copy.next (pitch, time);
        }

        int placeCount() const noexcept { return places; }

    private:
        int nextInSequence() noexcept;
        int nextInShuffle() noexcept;
        int nextAtRandom() noexcept;
        int nextInChord (Time time) noexcept;

        LayoutSettings settings;
        int places = 1;
        Time chordWindow = 0;

        Random random;
        std::int64_t count = 0;         // notes since the reset
        int last = -1;                  // the last place, or -1

        std::array<std::int16_t, maxPlaces> order {};
        int dealt = 0;                  // how much of `order` is used up

        Time chordStart = 0;
        int chordNotes = 0;
    };
}
