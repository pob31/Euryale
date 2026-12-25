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

#include "Types.h"

namespace euryale
{
    enum class LayoutKind { pitchLinear, pitchClass, sequence, shuffle, random, chordSpread };
    enum class Direction  { forward, backward, pingPong };

    /** Every layout's options at once, so that changing the layout and coming back keeps them.
        Places are counted from 0. */
    struct LayoutSettings
    {
        LayoutKind kind = LayoutKind::sequence;
        std::uint64_t seed = 1;                 ///< shuffle, random

        int lowNote = 36, highNote = 84;        ///< pitch, linear
        bool reverse = false;
        int rootNote = 0;                       ///< pitch class, 0 is C
        Direction direction = Direction::forward;   ///< sequence
        int step = 1;
        bool noRepeat = true;                   ///< shuffle: never the same place across a reshuffle
        int minimumDistance = 1;                ///< random: from the last note's place
        int centre = 4, width = 8;              ///< chord spread, in places
        int chordWindowMs = 30;

        bool operator== (const LayoutSettings&) const = default;
    };

    enum class WhenBusy { nearestFree, stealWanted };

    /*  WHAT EACH PROMISES. The wanted places are the same on every run with both. The final
        slots are the same with `fixedTime` alone: `measured` listens to the synth, and a synth
        does not decay twice the same way. */
    enum class TailMode { measured, fixedTime };

    enum class MpeMode { automatic, off, on };  ///< automatic: when the MPE configuration message says so

    struct Settings
    {
        int slotCount = 8;
        LayoutSettings layout;
        WhenBusy whenBusy = WhenBusy::nearestFree;
        bool sameNoteSamePlace = false;
        TailMode tailMode = TailMode::measured;
        int fixedTailMs = 1000;
        MpeMode mpe = MpeMode::automatic;
        bool resetOnTransportStart = true;
        int resetController = -1;               ///< a controller number that resets the layout, or -1

        bool operator== (const Settings&) const = default;
    };
}
