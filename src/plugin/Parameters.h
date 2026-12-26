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

#include <engine/HostedEngine.h>

#include <coordinator/Settings.h>

#include <juce_audio_processors/juce_audio_processors.h>

namespace euryale
{
    /*  Every setting a host can automate. The IDs are part of saved sessions: never change one.
        Places are counted from 1 here, as people count them, and from 0 in the coordinator. */
    namespace id
    {
        inline constexpr auto layout = "layout", seed = "seed", lowNote = "lowNote", highNote = "highNote", reverse = "reverse",
                              rootNote = "rootNote", direction = "direction", step = "step", noRepeat = "noRepeat", distance = "distance",
                              centre = "centre", width = "width", chordWindow = "chordWindow",
                              whenBusy = "whenBusy", samePlace = "samePlace", tailMode = "tailMode", tailTime = "tailTime",
                              mpe = "mpe", resetOnStart = "resetOnStart", monoRead = "monoRead",
                              resetController = "resetController", reseed = "reseed", cores = "cores";
    }

    juce::AudioProcessorValueTreeState::ParameterLayout createParameters();

    /** Reads them on the audio thread. */
    class ParameterReader
    {
    public:
        explicit ParameterReader (const juce::AudioProcessorValueTreeState& state);

        Settings settings (int slotCount) const noexcept;
        MonoRead monoRead() const noexcept;
        Cores cores() const noexcept;

        /** Held down or not: the layout starts over each time it goes down. */
        bool reseed() const noexcept;

    private:
        using Value = const std::atomic<float>*;
        Value layout, seed, lowNote, highNote, reverse, rootNote, direction, step, noRepeat, distance, centre, width, chordWindow,
              whenBusy, samePlace, tailMode, tailTime, mpe, resetOnStart, mono, resetController, reseedNow, coresToUse;
    };
}
