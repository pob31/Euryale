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
    /** How the 16 channels leave the plugin. One processor serves both plugins. */
    enum class Variant
    {
        wide,       ///< one bus of discrete channels
        multiOut    ///< separate buses
    };

    /** What the host always sees. The slot count decides how many copies of the synth load,
        never how many channels there are, so changing it asks nothing of the host. */
    inline constexpr int outputChannels = 16;

    /*  STAGE 1.0: AN EMPTY PLUGIN. It loads, shows its 16 channels and is silent. The bus
        arrangement of the Multi-out version is provisional until the bus spike (stage 1.2)
        has seen what Live, Reaper and Logic make of mono buses. */
    class PluginProcessor final : public juce::AudioProcessor
    {
    public:
        explicit PluginProcessor (Variant variantToUse);

        Variant variant() const noexcept { return kind; }

        const juce::String getName() const override;

        bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
        void prepareToPlay (double sampleRate, int maximumBlockSize) override;
        void releaseResources() override;

        void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override;
        using juce::AudioProcessor::processBlock;

        bool hasEditor() const override;
        juce::AudioProcessorEditor* createEditor() override;

        bool acceptsMidi() const override;
        bool producesMidi() const override;
        bool supportsMPE() const override;
        double getTailLengthSeconds() const override;

        int getNumPrograms() override;
        int getCurrentProgram() override;
        void setCurrentProgram (int index) override;
        const juce::String getProgramName (int index) override;
        void changeProgramName (int index, const juce::String& name) override;

        void getStateInformation (juce::MemoryBlock& destination) override;
        void setStateInformation (const void* data, int sizeInBytes) override;

    private:
        static BusesProperties busesFor (Variant variantToUse);

        const Variant kind;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
    };
}
