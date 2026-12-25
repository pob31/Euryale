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

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

namespace euryale::spike
{
    struct NoteExpressionEvent { int type, noteId; double value; int offset; };

    /** Calls back for each note expression the wrapper met since the last call on this thread.
        Audio thread, from processBlock: the wrapper reads its events just before. */
    void drainNoteExpressions (void (*callback) (void*, const NoteExpressionEvent&), void* context);

    /** Tells a VST3 host that the plugin takes note expression: tuning, brightness and
        pressure, tied to the MPE dimensions. */
    std::unique_ptr<juce::VST3ClientExtensions> createNoteExpressionExtensions();
}
