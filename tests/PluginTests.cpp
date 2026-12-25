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

#include <doctest/doctest.h>

#include <plugin/PluginProcessor.h>

#include <memory>

using euryale::PluginProcessor;
using euryale::Variant;
using Layout = juce::AudioProcessor::BusesLayout;
using Set = juce::AudioChannelSet;

TEST_CASE ("plugin: both versions always show 16 channels and no input")
{
    PluginProcessor wide { Variant::wide }, multiOut { Variant::multiOut };

    CHECK (wide.getBusCount (false) == 1);
    CHECK (multiOut.getBusCount (false) == 16);

    for (auto* processor : { &wide, &multiOut })
    {
        CHECK (processor->getTotalNumOutputChannels() == 16);
        CHECK (processor->getTotalNumInputChannels() == 0);
        CHECK (processor->getBusCount (true) == 0);
    }
}

TEST_CASE ("plugin: the wide bus refuses 16-channel layouts that have speakers")
{
    // JUCE orders those by speaker, and channel 5 would no longer be slot 5.
    PluginProcessor wide { Variant::wide };
    Layout layout;

    layout.outputBuses = { Set::discreteChannels (16) };
    CHECK (wide.checkBusesLayoutSupported (layout));

    for (const auto& set : { Set::ambisonic (3), Set::create9point1point6(), Set::stereo(), Set::discreteChannels (8) })
    {
        layout.outputBuses = { set };
        INFO (set.getDescription().toStdString());
        CHECK_FALSE (wide.checkBusesLayoutSupported (layout));
    }
}

TEST_CASE ("plugin: a separate output can be switched off, the first one cannot")
{
    PluginProcessor multiOut { Variant::multiOut };
    auto layout = multiOut.getBusesLayout();

    layout.outputBuses.getReference (15) = Set::disabled();
    CHECK (multiOut.checkBusesLayoutSupported (layout));

    layout.outputBuses.getReference (0) = Set::disabled();
    CHECK_FALSE (multiOut.checkBusesLayoutSupported (layout));
}

TEST_CASE ("plugin: it clears what the host left in the buffer")
{
    for (const auto variant : { Variant::wide, Variant::multiOut })
    {
        PluginProcessor processor { variant };
        processor.prepareToPlay (48000.0, 128);

        juce::AudioBuffer<float> audio { 16, 128 };
        for (int channel = 0; channel < 16; ++channel)
            juce::FloatVectorOperations::fill (audio.getWritePointer (channel), 1.0f, 128);

        juce::MidiBuffer midi { juce::MidiMessage::noteOn (1, 60, 1.0f) };
        processor.processBlock (audio, midi);

        CHECK (audio.getMagnitude (0, 128) == 0.0f);
        processor.releaseResources();
    }
}

TEST_CASE ("plugin: the editor opens and closes")
{
    PluginProcessor processor { Variant::wide };
    const std::unique_ptr<juce::AudioProcessorEditor> editor { processor.createEditorAndMakeActive() };

    REQUIRE (editor != nullptr);
    CHECK (editor->getWidth() > 0);
}
