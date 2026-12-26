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

namespace euryale
{
    namespace
    {
        const juce::Colour background { 0xff1c1f24 }, panel { 0xff272b32 }, quietText { 0xff9aa3b0 }, accent { 0xff4fc3b5 };
        constexpr int margin = 12, rowHeight = 28;
    }

    //==============================================================================
    /** One slot: its number, the note in it, its level, and a word when it is not playing. */
    class PluginEditor::SlotView final : public juce::Component,
                                         public juce::SettableTooltipClient
    {
    public:
        SlotView (PluginProcessor& p, int s) : processor (p), slot (s)
        {
            setTitle ("Slot " + juce::String (slot + 1));
            setTooltip ("Click for a test tone in this output alone, and again to stop it");
        }

        void mouseUp (const juce::MouseEvent& event) override
        {
            if (event.mouseWasClicked())
                processor.setTestTone (processor.testTone() == slot ? -1 : slot);
        }

        void update()
        {
            const auto newPitch = processor.pitchIn (slot);
            const auto newState = processor.slotState (slot);
            const auto newLevel = std::max (processor.takeLevel (slot), level * 0.8f);
            const auto newUsed = slot < processor.rack().slotCount();
            const auto newTone = processor.testTone() == slot;

            if (newPitch != pitch || newState != state || std::abs (newLevel - level) > 0.0005f || newUsed != used || newTone != tone)
            {
                pitch = newPitch;
                state = newState;
                level = newLevel;
                used = newUsed;
                tone = newTone;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            auto area = getLocalBounds().toFloat().reduced (2.0f);
            const auto live = state == HostedEngine::State::live || state == HostedEngine::State::fadingIn;

            g.setColour (used ? panel : panel.withAlpha (0.4f));
            g.fillRoundedRectangle (area, 4.0f);

            // The level, over sixty decibels, from the bottom.
            if (level > 0.001f)
            {
                const auto height = area.getHeight() * juce::jlimit (0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels (level) / 60.0f);
                g.setColour (accent.withAlpha (0.45f));
                g.fillRoundedRectangle (area.withTop (area.getBottom() - height), 4.0f);
            }

            if (pitch >= 0 || tone)
            {
                g.setColour (tone ? juce::Colours::orange : accent);
                g.drawRoundedRectangle (area, 4.0f, 2.0f);
            }

            g.setColour (used || tone ? juce::Colours::white : quietText.withAlpha (0.5f));
            g.setFont (juce::FontOptions (13.0f));
            g.drawText (juce::String (slot + 1), area.removeFromTop (20.0f), juce::Justification::centred);
            g.setFont (juce::FontOptions (pitch >= 0 && ! tone ? 17.0f : 11.0f));
            g.drawText (tone ? juce::String ("tone") : pitch >= 0 ? juce::MidiMessage::getMidiNoteName (pitch, true, true, 3)
                                   : ! used ? juce::String ("off") : live ? juce::String ("ready") : state == HostedEngine::State::detached ? juce::String ("empty") : juce::String ("wait"),
                        area, juce::Justification::centred);
        }

    private:
        PluginProcessor& processor;
        const int slot;
        int pitch = -1;
        HostedEngine::State state = HostedEngine::State::detached;
        float level = 0.0f;
        bool used = true, tone = false;
    };

    //==============================================================================
    /** The master's own window. */
    class PluginEditor::SynthWindow final : public juce::DocumentWindow
    {
    public:
        SynthWindow (juce::AudioProcessor& synth, const juce::String& name, std::function<void()> whenClosed)
            : DocumentWindow (name + " (Euryale)", background, closeButton), closed (std::move (whenClosed))
        {
            setUsingNativeTitleBar (true);

            if (auto* view = synth.createEditorAndMakeActive())
            {
                setResizable (view->isResizable(), false);
                setContentOwned (view, true);
            }

            centreWithSize (getWidth(), getHeight());
            setAlwaysOnTop (true);          // or the host's window hides it at the first click
            setVisible (true);
        }

        void closeButtonPressed() override { closed(); }

    private:
        const std::function<void()> closed;
    };

    //==============================================================================
    /** One setting: its name and the control that fits it. */
    struct PluginEditor::Option
    {
        juce::Label name;
        std::unique_ptr<juce::Component> control;
        std::unique_ptr<juce::ComboBoxParameterAttachment> combo;
        std::unique_ptr<juce::ButtonParameterAttachment> button;
        std::unique_ptr<juce::SliderParameterAttachment> slider;
        std::vector<int> layouts;           ///< those that use it; none: all of them
        bool general = false;
    };

    void PluginEditor::addOption (const char* identifier, std::vector<int> layouts, bool general)
    {
        auto* parameter = euryale.parameters().getParameter (identifier);
        jassert (parameter != nullptr);
        auto option = std::make_unique<Option>();
        option->layouts = std::move (layouts);
        option->general = general;

        if (const auto* choice = dynamic_cast<juce::AudioParameterChoice*> (parameter))
        {
            auto box = std::make_unique<juce::ComboBox>();
            box->addItemList (choice->choices, 1);
            option->combo = std::make_unique<juce::ComboBoxParameterAttachment> (*parameter, *box);
            option->control = std::move (box);
        }
        else if (dynamic_cast<juce::AudioParameterBool*> (parameter) != nullptr)
        {
            auto box = std::make_unique<juce::ToggleButton>();
            option->button = std::make_unique<juce::ButtonParameterAttachment> (*parameter, *box);
            option->control = std::move (box);
        }
        else
        {
            auto bar = std::make_unique<juce::Slider> (juce::Slider::LinearBar, juce::Slider::TextBoxLeft);
            if (const auto unit = parameter->getLabel(); unit.isNotEmpty()) bar->setTextValueSuffix (" " + unit);
            option->slider = std::make_unique<juce::SliderParameterAttachment> (*parameter, *bar);
            option->control = std::move (bar);
        }

        option->name.setText (parameter->getName (64), juce::dontSendNotification);
        option->name.setColour (juce::Label::textColourId, quietText);
        option->name.setFont (juce::FontOptions (13.0f));
        option->control->setTitle (parameter->getName (64));       // for screen readers
        if (juce::String (identifier) == id::tailTime) tailTime = option->control.get();
        addAndMakeVisible (option->name);
        addAndMakeVisible (*option->control);
        options.push_back (std::move (option));
    }

    //==============================================================================
    PluginEditor::PluginEditor (PluginProcessor& processorToEdit)
        : juce::AudioProcessorEditor (processorToEdit), euryale (processorToEdit)
    {
        for (int slot = 0; slot < outputChannels; ++slot)
        {
            slots.push_back (std::make_unique<SlotView> (euryale, slot));
            addAndMakeVisible (*slots.back());
        }

        slotCount.addItem ("8 copies", 8);
        slotCount.addItem ("16 copies", 16);
        slotCount.onChange = [this] { if (slotCount.getSelectedId() > 0) euryale.setSlotCount (slotCount.getSelectedId()); };

        choose.onClick = [this] { chooseSynth(); };
        edit.onClick = [this] { showSynthWindow(); };
        sync.onClick = [this] { euryale.rack().syncAll(); };
        sync.setTooltip ("Gives every copy the sound of the one you edit. They follow it by themselves; this is for what a synth does not tell");
        status.setColour (juce::Label::textColourId, quietText);

        for (auto* child : std::initializer_list<juce::Component*> { &choose, &edit, &sync, &slotCount, &status, &restart })
            addAndMakeVisible (child);

        // The numbers are the layouts', in the parameter's order.
        addOption (id::layout, {}, false);
        addOption (id::lowNote, { 0 }, false);
        addOption (id::highNote, { 0 }, false);
        addOption (id::reverse, { 0 }, false);
        addOption (id::rootNote, { 1 }, false);
        addOption (id::direction, { 2 }, false);
        addOption (id::step, { 2 }, false);
        addOption (id::seed, { 3, 4 }, false);
        addOption (id::noRepeat, { 3 }, false);
        addOption (id::distance, { 4 }, false);
        addOption (id::centre, { 5 }, false);
        addOption (id::width, { 5 }, false);
        addOption (id::chordWindow, { 5 }, false);

        for (const auto* identifier : { id::whenBusy, id::samePlace, id::tailMode, id::tailTime, id::mpe, id::monoRead, id::resetOnStart, id::resetController, id::cores })
            addOption (identifier, {}, true);

        euryale.rack().addListener (this);
        euryale.list().addChangeListener (this);
        updateWords();
        restart.onClick = [this]
        {
            // As the host's automation would: down, and up again.
            auto* parameter = euryale.parameters().getParameter (id::reseed);
            parameter->setValueNotifyingHost (1.0f);
            juce::Timer::callAfterDelay (100, [safe = juce::Component::SafePointer<PluginEditor> (this), parameter] { if (safe != nullptr) parameter->setValueNotifyingHost (0.0f); });
        };
        restart.setTooltip ("The layout starts again from its first place, or from the seed");

        startTimerHz (24);
        setSize (760, 460);
    }

    PluginEditor::~PluginEditor()
    {
        euryale.setTestTone (-1);
        closeSynthWindow();
        euryale.list().removeChangeListener (this);
        euryale.rack().removeListener (this);
    }

    //==============================================================================
    void PluginEditor::rackChanged()                                    { message.clear(); updateWords(); }
    void PluginEditor::changeListenerCallback (juce::ChangeBroadcaster*) { updateWords(); }
    void PluginEditor::masterAboutToGo()                                { closeSynthWindow(); }

    void PluginEditor::closeSynthWindow()
    {
        if (window == nullptr)
            return;

        window.reset();
        euryale.rack().setEditing (false);
    }

    void PluginEditor::updateWords()
    {
        auto& rack = euryale.rack();
        choose.setButtonText (rack.name().isEmpty() ? juce::String ("Choose a synth...") : rack.name());
        edit.setEnabled (rack.master() != nullptr);
        sync.setEnabled (rack.master() != nullptr && ! rack.isBusy());

        // What sixteen would take, before they are asked for.
        const auto more = rack.memoryPerCopy() * 8.0 / 1024.0;
        slotCount.changeItemText (16, "16 copies" + (more > 1.0 && rack.slotCount() == 8 ? " (+" + juce::String (more, 1) + " GB)" : juce::String()));
        slotCount.setSelectedId (rack.slotCount(), juce::dontSendNotification);

        const auto scanning = euryale.list().progress();
        const auto unknown = euryale.unknownEngine();
        status.setText (unknown.isNotEmpty() ? "This session was made with a later Euryale (" + unknown + "). Its sound is kept as it was"
                          : message.isNotEmpty() ? message : scanning.isNotEmpty() ? scanning : rack.status(), juce::dontSendNotification);
    }

    void PluginEditor::timerCallback()
    {
        for (auto& slot : slots)
            slot->update();

        if (const auto load = juce::roundToInt (100.0f * euryale.load()); load != shownLoad || euryale.isMpe() != shownMpe)
        {
            shownLoad = load;
            shownMpe = euryale.isMpe();
            repaint (getLocalBounds().removeFromBottom (40));
        }

        // Measured tails have no time of their own to set.
        if (tailTime != nullptr)
            tailTime->setEnabled (euryale.parameters().getRawParameterValue (id::tailMode)->load() > 0.5f);

        if (const auto layout = juce::roundToInt (euryale.parameters().getRawParameterValue (id::layout)->load()); layout != shownLayout)
        {
            shownLayout = layout;
            resized();
        }
    }

    void PluginEditor::chooseSynth()
    {
        const auto synths = euryale.list().synths();
        juce::PopupMenu menu;

        for (int i = 0; i < synths.size(); ++i)
            menu.addItem (100 + i, synths[i].name + "  (" + synths[i].manufacturerName + ")");

        if (synths.isEmpty())
            menu.addItem (99, "No synth in the list yet", false);

        menu.addSeparator();
        menu.addItem (1, "Look for synths on this computer", ! euryale.list().isScanning());
        menu.addItem (2, "Open a file...");
        if (euryale.rack().hasFailed())
            menu.addItem (4, "Try " + euryale.rack().name() + " again");
        if (euryale.rack().name().isNotEmpty())
            menu.addItem (3, "Remove the synth");

        if (const auto unreadable = euryale.list().unreadable(); ! unreadable.isEmpty())
        {
            juce::PopupMenu names;
            for (const auto& name : unreadable) names.addItem (-1, name, false);
            menu.addSubMenu ("Could not be read", names);
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (choose), [safe = juce::Component::SafePointer<PluginEditor> (this), synths] (int result)
        {
            if (safe == nullptr) return;
            if (result == 1)        { safe->message.clear(); safe->euryale.list().scan(); }
            else if (result == 2)   safe->openFile();
            else if (result == 3)   safe->euryale.rack().unload();
            else if (result == 4)   safe->euryale.rack().retry();
            else if (result >= 100) safe->euryale.rack().load ({ synths[result - 100], {} });
        });
    }

    void PluginEditor::openFile()
    {
        const juce::VST3PluginFormat format;
        const auto folders = const_cast<juce::VST3PluginFormat&> (format).getDefaultLocationsToSearch();
        chooser = std::make_unique<juce::FileChooser> ("Choose a VST3 synth", folders.getNumPaths() > 0 ? folders[0] : juce::File(), "*.vst3");

        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories,
                              [safe = juce::Component::SafePointer<PluginEditor> (this)] (const juce::FileChooser& chosen)
        {
            if (safe == nullptr || chosen.getResult() == juce::File())
                return;

            safe->euryale.list().inspect (chosen.getResult(), [safe] (std::optional<juce::PluginDescription> synth, const juce::String& problem)
            {
                if (safe == nullptr) return;

                if (synth.has_value())
                    safe->euryale.rack().load ({ *synth, {} });
                else
                {
                    safe->message = problem;
                    safe->updateWords();
                }
            });
        });
    }

    void PluginEditor::showSynthWindow()
    {
        if (window != nullptr)
        {
            window->toFront (true);
            return;
        }

        if (auto* master = euryale.rack().master())
        {
            if (master->hasEditor())
            {
                euryale.rack().setEditing (true);
                window = std::make_unique<SynthWindow> (*master, euryale.rack().name(), [this] { closeSynthWindow(); });
            }
            else
            {
                message = euryale.rack().name() + " has no window";
                updateWords();
            }
        }
    }

    //==============================================================================
    void PluginEditor::paint (juce::Graphics& g)
    {
        g.fillAll (background);
        g.setColour (quietText);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("CPU peak " + juce::String (std::max (0, shownLoad)) + " %" + (shownMpe ? "    MPE" : "") + "    " + euryale.getName() + " " + EURYALE_VERSION_STRING,
                    getLocalBounds().reduced (margin).removeFromBottom (16), juce::Justification::bottomRight);
    }

    void PluginEditor::resized()
    {
        auto area = getLocalBounds().reduced (margin);

        auto top = area.removeFromTop (32);
        choose.setBounds (top.removeFromLeft (260));
        top.removeFromLeft (8);
        edit.setBounds (top.removeFromLeft (70));
        top.removeFromLeft (8);
        sync.setBounds (top.removeFromLeft (90));
        slotCount.setBounds (top.removeFromRight (170));
        status.setBounds (area.removeFromTop (26));

        auto row = area.removeFromTop (92);
        const auto width = row.getWidth() / outputChannels;
        for (auto& slot : slots)
            slot->setBounds (row.removeFromLeft (width));

        area.removeFromTop (margin);
        auto left = area.removeFromLeft (area.getWidth() / 2).withTrimmedRight (margin / 2);
        auto right = area.withTrimmedLeft (margin / 2);
        restart.setBounds (left.withTop (left.getBottom() - 28).withWidth (110));

        for (auto& option : options)
        {
            const auto shown = option->layouts.empty() || std::find (option->layouts.begin(), option->layouts.end(), shownLayout) != option->layouts.end();
            option->name.setVisible (shown);
            option->control->setVisible (shown);
            if (! shown) continue;

            auto line = (option->general ? right : left).removeFromTop (rowHeight).reduced (0, 2);
            option->name.setBounds (line.removeFromLeft (170));
            option->control->setBounds (line);
        }
    }
}
