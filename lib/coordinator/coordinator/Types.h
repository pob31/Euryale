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
    /*  The words of the PRD's Terms table, as types. A SLOT is one output channel and carries
        one SOURCE at a time. Slots are given to sources, never to notes: a note owns one
        source with a hosted synth and several with the built-in one. A PLACE is where a layout
        wants a note. In phase 1 place n is slot n; phase 2 gives a place a position in space
        and any free slot. */

    /** The coordinator's own limit. The plugins show fewer (outputChannels, src/plugin). */
    inline constexpr int maxSlots = 64;

    /** Places are not tied to the number of slots. */
    inline constexpr int maxPlaces = 256;

    inline constexpr int maxSourcesPerNote = 8;

    /** One note, from its note-on until its tail is silent. Never reused while it lives. */
    using NoteId = std::uint32_t;

    /** Samples since the coordinator was prepared. */
    using Time = std::int64_t;

    /** A short MIDI message as it came, with its place in the block. */
    struct MidiEvent
    {
        int offset = 0;
        std::uint8_t status = 0, data1 = 0, data2 = 0;
    };

    enum class Dimension : std::uint8_t { bend, slide, pressure };

    /** Per-note control: bend from -1 to 1 of whatever range is set, the others from 0 to 1. */
    struct NoteExpression
    {
        float bend = 0.0f, slide = 0.5f, pressure = 0.0f;
    };

    /** A message for every note: a controller, bend, channel pressure or program change. The
        engine puts it on the channel it uses; `status` has no channel in it. */
    struct GlobalMessage
    {
        std::uint8_t status = 0, data1 = 0, data2 = 0;

        /** Meant for the channels the notes are on rather than the MPE master channel: a bend
            range sent on a member channel. */
        bool toNoteChannels = false;
    };
}
