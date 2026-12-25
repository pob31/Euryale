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

#include <span>

namespace euryale
{
    /*  What the coordinator asks of an engine, on the audio thread. The coordinator knows
        nothing else about the synth: this is what lets a hosted synth and the built-in one
        stand in the same place. Loading, audio and state are the plugin's business with the
        engine, not the coordinator's.

        Offsets are samples within the block about to be processed. Within a block they never
        go backwards. */
    class NoteEngine
    {
    public:
        virtual ~NoteEngine() = default;

        /** How many slots a note needs: one for a hosted synth. */
        virtual int sourcesPerNote() const noexcept = 0;

        /** A slot not freed since it was last used has been cut first, at the same offset. */
        virtual void noteOn (int offset, NoteId note, std::span<const int> slots, int pitch, float velocity, const NoteExpression& start) noexcept = 0;

        /** The key is up. With the pedal down the note goes on: the engine was told of the pedal. */
        virtual void noteOff (int offset, NoteId note, float velocity) noexcept = 0;

        /** Another note takes this slot: whatever sounds there must fade, pedal or not. The note
            has lost the slot and may go on in others. */
        virtual void cut (int offset, NoteId note, int slot) noexcept = 0;

        /** Held notes, and released ones until their channel is used again. */
        virtual void expression (int offset, NoteId note, Dimension dimension, float value) noexcept = 0;

        virtual void global (int offset, const GlobalMessage& message) noexcept = 0;

        /** Whether the slot's tail has ended, as of the last block processed. Asked only in the
            measured tail mode. */
        virtual bool isSilent (int slot) const noexcept = 0;
    };
}
