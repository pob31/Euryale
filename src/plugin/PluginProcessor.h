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

#include "Parameters.h"

#include <engine/HostedEngine.h>
#include <engine/SynthList.h>
#include <engine/SynthRack.h>

#include <coordinator/Coordinator.h>

#include <spatcore/io/TestSignalGenerator.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>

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
    inline constexpr int outputChannels = HostedEngine::capacity;

    /*  THE PLUGIN: MIDI to the coordinator, its commands to the hosted engine, one channel a slot
        to the host. It decides nothing itself.

        Multi-out has 16 mono buses because Live and Reaper carry them one by one, each in the
        centre (docs/spikes/1.2-buses.md). */
    class PluginProcessor final : public juce::AudioProcessor,
                                  private Coordinator::Observer,
                                  private SynthRack::Listener
    {
    public:
        /** The factory is the tests': see SynthRack. */
        explicit PluginProcessor (Variant variantToUse, SynthRack::Factory factory = {});
        ~PluginProcessor() override;

        Variant variant() const noexcept                        { return kind; }

        //==============================================================================
        // For the editor, on the message thread.

        SynthRack& rack() noexcept                              { return synths; }
        SynthList& list();
        juce::AudioProcessorValueTreeState& parameters() noexcept { return values; }

        void setSlotCount (int count);

        /** The pitch sounding in a slot, or -1. */
        int pitchIn (int slot) const noexcept                   { return pitches[static_cast<std::size_t> (slot)].load(); }
        float takeLevel (int slot) noexcept                     { return engine.takeLevel (slot); }
        HostedEngine::State slotState (int slot) const noexcept { return engine.state (slot); }
        bool isMpe() const noexcept                             { return mpeSeen.load(); }

        /** Pink noise in one slot's output instead of what it plays, to find it in a venue; -1 for
            none. It rises over half a second, for ears and loudspeakers. */
        void setTestTone (int slot) noexcept                    { toneSlot.store (slot); }
        int testTone() const noexcept                           { return toneSlot.load(); }

        /** The share of the time there is that the last blocks took, smoothed; 1 is all of it. */
        float load() const noexcept                             { return loadSeen.load(); }

        /** The tests': several cores for every block, needed or not. */
        void forceSeveralCores (bool force) noexcept            { coresForced.store (force); }

        /** What this session needs and this version does not know, or nothing. */
        juce::String unknownEngine() const;

        //==============================================================================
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

        void placed (const Coordinator::Placement& placement) noexcept override;
        void freed (NoteId note, int slot, Time time) noexcept override;
        void rackChanged() override;

        void processPart (const std::array<float*, outputChannels>& outputs, int samples, std::size_t eventCount, bool playing) noexcept;

        const Variant kind;
        juce::AudioProcessorValueTreeState values;
        const ParameterReader reader;

        HostedEngine engine;
        const std::unique_ptr<Coordinator> coordinator = std::make_unique<Coordinator>();
        SynthRack synths;
        std::unique_ptr<SynthList> known;
        std::unique_ptr<juce::XmlElement> foreign;      // an engine of a later version, kept as it was

        // The audio thread's own.
        std::array<MidiEvent, 2048> events {};
        std::array<bool, outputChannels> usable {};
        bool reseeding = false;
        spatcore::io::TestSignalGenerator tone;
        int toneNow = -1;
        float loadNow = 0.0f;

        std::atomic<int> slotCount { 8 };
        std::array<std::atomic<int>, outputChannels> pitches;
        std::atomic<bool> mpeSeen { false };
        std::atomic<int> toneSlot { -1 };
        std::atomic<bool> coresForced { false };
        std::atomic<float> loadSeen { 0.0f };

        JUCE_DECLARE_WEAK_REFERENCEABLE (PluginProcessor)
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
    };
}
