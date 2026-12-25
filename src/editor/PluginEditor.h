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

namespace euryale
{
    class PluginProcessor;

    /** The one screen. For now it says which plugin this is. */
    class PluginEditor final : public juce::AudioProcessorEditor
    {
    public:
        explicit PluginEditor (PluginProcessor& processorToEdit);

        void paint (juce::Graphics& g) override;

    private:
        const juce::String title;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
    };
}
