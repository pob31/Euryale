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

/*  euryale_scan <plugin.vst3> <output.xml>

    Writes what the plugin declares, in JUCE's own form. To a file rather than to the standard
    output, where some plugins write too. SynthList runs it and stops it when it takes too long. */

#include <juce_audio_processors/juce_audio_processors.h>

int main (int argc, char** argv)
{
    if (argc != 3)
        return 2;

    const juce::ScopedJuceInitialiser_GUI juce;
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile (found, juce::String::fromUTF8 (argv[1]));

    juce::XmlElement list ("Plugins");
    for (const auto* description : found)
        list.addChildElement (description->createXml().release());

    return list.writeTo (juce::File (juce::String::fromUTF8 (argv[2]))) ? 0 : 1;
}
