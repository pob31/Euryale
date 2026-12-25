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

#include "PluginProcessor.h"

#include <editor/PluginEditor.h>

namespace euryale
{
    juce::AudioProcessor::BusesProperties PluginProcessor::busesFor (Variant variantToUse)
    {
        if (variantToUse == Variant::wide)
            return BusesProperties().withOutput ("Slots", juce::AudioChannelSet::discreteChannels (outputChannels), true);

        BusesProperties buses;

        for (int slot = 1; slot <= outputChannels; ++slot)
            buses.addBus (false, "Slot " + juce::String (slot), juce::AudioChannelSet::mono(), true);

        return buses;
    }

    PluginProcessor::PluginProcessor (Variant variantToUse)
        : juce::AudioProcessor (busesFor (variantToUse)),
          kind (variantToUse)
    {
    }

    const juce::String PluginProcessor::getName() const
    {
        return kind == Variant::wide ? "Euryale Wide" : "Euryale Multi-out";
    }

    //==============================================================================
    bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
    {
        if (! layouts.inputBuses.isEmpty())
            return false;

        /*  Discrete channels only. A 16-channel arrangement with speakers in it (9.1.6,
            third-order Ambisonics) would have JUCE put the channels in the speakers' order,
            and channel 5 would no longer be slot 5. */
        if (kind == Variant::wide)
            return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::discreteChannels (outputChannels);

        // The first bus is the host's main one and stays; any other may be switched off.
        if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono())
            return false;

        for (const auto& bus : layouts.outputBuses)
            if (! bus.isDisabled() && bus != juce::AudioChannelSet::mono())
                return false;

        return true;
    }

    void PluginProcessor::prepareToPlay (double, int) {}
    void PluginProcessor::releaseResources() {}

    void PluginProcessor::processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi)
    {
        audio.clear();
        midi.clear();
    }

    //==============================================================================
    bool PluginProcessor::hasEditor() const                         { return true; }
    juce::AudioProcessorEditor* PluginProcessor::createEditor()     { return new PluginEditor (*this); }

    bool PluginProcessor::acceptsMidi() const                       { return true; }
    bool PluginProcessor::producesMidi() const                      { return false; }
    bool PluginProcessor::supportsMPE() const                       { return true; }
    double PluginProcessor::getTailLengthSeconds() const            { return 0.0; }

    // One program, because some hosts are unhappy with none.
    int PluginProcessor::getNumPrograms()                           { return 1; }
    int PluginProcessor::getCurrentProgram()                        { return 0; }
    void PluginProcessor::setCurrentProgram (int)                   {}
    const juce::String PluginProcessor::getProgramName (int)        { return {}; }
    void PluginProcessor::changeProgramName (int, const juce::String&) {}

    // Nothing to save yet: the versioned state is stage 1.6's.
    void PluginProcessor::getStateInformation (juce::MemoryBlock&)  {}
    void PluginProcessor::setStateInformation (const void*, int)    {}
}
