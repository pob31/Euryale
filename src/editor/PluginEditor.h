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

#include <plugin/PluginProcessor.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <vector>

namespace euryale
{
    /*  THE ONE SCREEN, plain for now (stage 1.8 finishes it): the synth and its window, a row of
        slots, the layout with the options it uses, and what happens when slots run out.

        Colour never says something alone: each slot also says its state in a word. */
    class PluginEditor final : public juce::AudioProcessorEditor,
                               private SynthRack::Listener,
                               private juce::ChangeListener,
                               private juce::Timer
    {
    public:
        explicit PluginEditor (PluginProcessor& processorToEdit);
        ~PluginEditor() override;

        void paint (juce::Graphics& g) override;
        void resized() override;

    private:
        class SlotView;
        class SynthWindow;
        struct Option;

        void rackChanged() override;
        void masterAboutToGo() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;

        void chooseSynth();
        void openFile();
        void showSynthWindow();
        void closeSynthWindow();
        void updateWords();
        void addOption (const char* identifier, std::vector<int> layouts, bool general);

        PluginProcessor& euryale;
        juce::String message;                   // what went wrong, until the next change

        juce::TextButton choose, edit { "Edit" }, sync { "Sync all" }, restart { "Start over" };
        juce::ComboBox slotCount;
        juce::Label status;
        std::vector<std::unique_ptr<SlotView>> slots;
        std::vector<std::unique_ptr<Option>> options;
        juce::Component* tailTime = nullptr;    // one of the options
        int shownLayout = -1, shownLoad = -1;
        bool shownMpe = false;
        juce::TooltipWindow tooltips { this };

        std::unique_ptr<juce::FileChooser> chooser;
        std::unique_ptr<SynthWindow> window;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
    };
}
