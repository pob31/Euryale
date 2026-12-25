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

#include "PluginEditor.h"

#include <plugin/PluginProcessor.h>

namespace euryale
{
    PluginEditor::PluginEditor (PluginProcessor& processorToEdit)
        : juce::AudioProcessorEditor (processorToEdit),
          title (processorToEdit.getName() + " " + EURYALE_VERSION_STRING)
    {
        setSize (480, 200);
    }

    void PluginEditor::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colour (0xff1c1f24));
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (22.0f));
        g.drawText (title, getLocalBounds(), juce::Justification::centred);
    }
}
