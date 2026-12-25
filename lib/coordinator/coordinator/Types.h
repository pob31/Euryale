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
        source with a hosted synth and several with the built-in one. */

    /** The coordinator's own limit. The plugins show fewer (outputChannels, src/plugin). */
    inline constexpr int maxSlots = 64;

    /** One note, from its note-on until its tail is silent. Never reused while it lives. */
    using NoteId = std::uint32_t;
}
