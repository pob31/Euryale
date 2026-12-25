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

#include "Layout.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace euryale
{
    void Layout::configure (const LayoutSettings& newSettings, int newPlaceCount, double sampleRate) noexcept
    {
        settings = newSettings;
        places = std::clamp (newPlaceCount, 1, maxPlaces);
        chordWindow = static_cast<Time> (std::max (0, settings.chordWindowMs) * sampleRate / 1000.0);
        reset();
    }

    void Layout::reset() noexcept
    {
        random = Random (settings.seed);
        count = 0;
        last = -1;
        dealt = places;                 // so that the first shuffle deals
        chordNotes = 0;

        for (int i = 0; i < places; ++i)
            order[static_cast<std::size_t> (i)] = static_cast<std::int16_t> (i);
    }

    int Layout::next (int pitch, Time time) noexcept
    {
        int place = 0;

        switch (settings.kind)
        {
            case LayoutKind::pitchLinear:
            {
                const auto low = std::min (settings.lowNote, settings.highNote);
                const auto high = std::max (settings.lowNote, settings.highNote);
                place = (std::clamp (pitch, low, high) - low) * places / (high - low + 1);
                if (settings.reverse) place = places - 1 - place;
                break;
            }

            case LayoutKind::pitchClass:
                place = (((pitch - settings.rootNote) % 12 + 12) % 12) * places / 12;
                break;

            case LayoutKind::sequence:    place = nextInSequence();    break;
            case LayoutKind::shuffle:     place = nextInShuffle();     break;
            case LayoutKind::random:      place = nextAtRandom();      break;
            case LayoutKind::chordSpread: place = nextInChord (time);  break;
        }

        last = place;
        ++count;
        return place;
    }

    int Layout::nextInSequence() noexcept
    {
        const auto travelled = count * std::max (1, settings.step);

        if (settings.direction == Direction::pingPong && places > 1)
        {
            // There and back, without playing the ends twice.
            const auto period = 2 * (static_cast<std::int64_t> (places) - 1);
            const auto position = travelled % period;
            return static_cast<int> (position < places ? position : period - position);
        }

        const auto position = static_cast<int> (travelled % places);
        return settings.direction == Direction::backward ? places - 1 - position : position;
    }

    int Layout::nextInShuffle() noexcept
    {
        if (dealt >= places)
        {
            for (int i = places - 1; i > 0; --i)
                std::swap (order[static_cast<std::size_t> (i)], order[static_cast<std::size_t> (random.below (i + 1))]);

            // Drawn whether it is needed or not, so that the option does not shift what follows.
            const auto other = 1 + random.below (places - 1);

            if (settings.noRepeat && places > 1 && order[0] == last)
                std::swap (order[0], order[static_cast<std::size_t> (other)]);

            dealt = 0;
        }

        return order[static_cast<std::size_t> (dealt++)];
    }

    int Layout::nextAtRandom() noexcept
    {
        // One draw a note, whatever the distance asks. The places on offer are those far enough
        // from the last one; the distance gives way when none is.
        for (auto distance = last < 0 ? 0 : std::max (0, settings.minimumDistance);; --distance)
        {
            const auto below = last < 0 ? 0 : std::max (0, last - distance + 1);
            const auto above = last < 0 ? places : distance == 0 ? places - below : std::max (0, places - (last + distance));

            if (below + above > 0)
            {
                const auto drawn = random.below (below + above);
                return drawn < below ? drawn : places - above + (drawn - below);
            }
        }
    }

    int Layout::nextInChord (Time time) noexcept
    {
        if (chordNotes == 0 || time - chordStart > chordWindow)
        {
            chordStart = time;
            chordNotes = 0;
        }

        // The first note cannot know how many follow: it takes the centre, and the others go
        // to one side and the other of it by turns, starting over when the width is used up.
        const auto width = std::clamp (settings.width, 1, places);
        const auto turn = chordNotes++ % width;
        const auto offset = turn % 2 == 1 ? (turn + 1) / 2 : -turn / 2;
        return std::clamp (settings.centre + offset, 0, places - 1);
    }
}
