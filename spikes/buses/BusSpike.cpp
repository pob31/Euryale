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

/*  Spike 1.2, throwaway. 16 channels as one wide bus, 16 mono buses or 8 stereo buses.

    Two signals: "All together" plays another note on every slot, so a recording or a meter
    tells the channels apart; "One by one" is spatcore's speaker identification, a burst that
    steps through the slots, for ears. Both start with a half-second ramp.

    The window shows what the host made of the buses, the block sizes it used and the MIDI and
    note expression it sent. "Copy report" puts all of it on the clipboard. With
    EURYALE_SPIKE_REPORT set to a path, the report is also written there when the host stops
    the plugin: that is for scripted hosts. */

#include "NoteExpression.h"

#include <spatcore/io/TestSignalGenerator.h>

#include <array>
#include <atomic>
#include <cmath>
#include <map>

namespace euryale::spike
{
    enum class Buses { wide, mono, stereo };

    constexpr int slots = 16;

    /** The note slot n plays: minor thirds from C3, 130.8 Hz to 1760 Hz. */
    static double frequencyOf (int slot) { return 440.0 * std::exp2 ((48 + 3 * slot - 69) / 12.0); }

    class Processor final : public juce::AudioProcessor
    {
    public:
        explicit Processor (Buses kindToUse)
            : AudioProcessor (busesFor (kindToUse)),
              kind (kindToUse),
              mode (*new juce::AudioParameterChoice ({ "mode", 1 }, "Signal", { "Off", "All together", "One by one" }, 1))
        {
            addParameter (&mode);
        }

        static BusesProperties busesFor (Buses kind)
        {
            if (kind == Buses::wide)
                return BusesProperties().withOutput ("Slots", juce::AudioChannelSet::discreteChannels (slots), true);

            BusesProperties buses;

            if (kind == Buses::mono)
                for (int slot = 1; slot <= slots; ++slot)
                    buses.addBus (false, "Slot " + juce::String (slot), juce::AudioChannelSet::mono(), true);
            else
                for (int slot = 1; slot <= slots; slot += 2)
                    buses.addBus (false, "Slots " + juce::String (slot) + "-" + juce::String (slot + 1), juce::AudioChannelSet::stereo(), true);

            return buses;
        }

        const juce::String getName() const override
        {
            return kind == Buses::wide ? "Euryale Spike Wide" : kind == Buses::mono ? "Euryale Spike Mono" : "Euryale Spike Stereo";
        }

        /*  Remembers what the host tried: a refusal is as telling as an acceptance. */
        bool isBusesLayoutSupported (const BusesLayout& layouts) const override
        {
            const auto accepted = accepts (layouts);
            const juce::ScopedLock lock (askedLock);

            if (accepted)                 asked.addIfNotAlreadyThere (describe (layouts));
            else if (refused.size() < 6)  refused.addIfNotAlreadyThere (describe (layouts));

            return accepted;
        }

        bool accepts (const BusesLayout& layouts) const
        {
            if (kind == Buses::wide)
                return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::discreteChannels (slots);

            const auto wanted = kind == Buses::mono ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();

            if (layouts.getMainOutputChannelSet() != wanted)
                return false;

            for (const auto& bus : layouts.outputBuses)
                if (! bus.isDisabled() && bus != wanted)
                    return false;

            return true;
        }

        static juce::String describe (const BusesLayout& layouts)
        {
            juce::StringArray sizes;
            for (const auto& bus : layouts.outputBuses)
                sizes.add (juce::String (bus.size()) + (bus.isDiscreteLayout() || bus.size() < 3 ? "" : " (" + bus.getDescription() + ")"));
            return juce::String (layouts.outputBuses.size()) + " out: " + sizes.joinIntoString (" ");
        }

        void prepareToPlay (double newRate, int newBlock) override
        {
            rate = newRate;
            announcedBlock = newBlock;
            phases.fill (0.0);
            ramp = 0.0f;
            identifier.prepare (newRate, newBlock);
            identifier.setLevel (-18.0f);
            identifier.setSignalType (spatcore::io::TestSignalGenerator::SignalType::SpeakerId);
            identifier.setOutputChannel (0);
        }

        void releaseResources() override
        {
            const auto path = juce::SystemStats::getEnvironmentVariable ("EURYALE_SPIKE_REPORT", {});
            if (path.isNotEmpty())
                juce::File (path).replaceWithText (report());
        }

        void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
        {
            const auto samples = audio.getNumSamples();
            audio.clear();

            smallest = std::min (smallest.load(), samples);
            largest  = std::max (largest.load(), samples);
            if (samples != lastBlock) { ++blockChanges; lastBlock = samples; }

            for (const auto metadata : midi)
                logMidi (metadata.getMessage());
            midi.clear();

            drainNoteExpressions ([] (void* self, const NoteExpressionEvent& event)
                                  { static_cast<Processor*> (self)->logExpression (event); }, this);

            if (mode.getIndex() == 1)
                playAll (audio);
            else if (mode.getIndex() == 2)
                identifier.renderNextBlock (audio, 0, samples);
        }

        using juce::AudioProcessor::processBlock;

        //==============================================================================
        /** Everything the window shows, as text. Message thread. */
        juce::String report()
        {
            collect();
            juce::StringArray lines;
            lines.add (getName() + ", " + juce::String (juce::PluginHostType().getHostDescription()) + ", " + getWrapperTypeDescription (wrapperType)
                         + ", " + juce::SystemStats::getOperatingSystemName());
            lines.add ("rate " + juce::String (rate) + ", announced block " + juce::String (announcedBlock)
                         + ", blocks seen " + juce::String (largest.load() == 0 ? 0 : smallest.load()) + " to " + juce::String (largest.load())
                         + ", size changed " + juce::String (juce::jmax (0, blockChanges.load() - 1)) + " times");
            lines.add ("buses now: " + describe (getBusesLayout()));

            {
                const juce::ScopedLock lock (askedLock);
                lines.add ("layouts accepted: " + juce::String (asked.size()) + ", the last " + (asked.isEmpty() ? juce::String ("none") : asked[asked.size() - 1]));
                lines.add ("first layouts refused:");
                for (const auto& layout : refused)
                    lines.add ("  " + layout.substring (0, 90));
            }

            lines.add ("notes by channel: " + counts (notes));
            lines.add ("bend by channel: " + counts (bend));
            lines.add ("CC 74 by channel: " + counts (slide));
            lines.add ("channel pressure by channel: " + counts (pressure));
            lines.add ("poly pressure: " + juce::String (polyPressure.load()) + ", other controllers: " + juce::String (otherControllers.load()));
            lines.add ("VST3 note expression, tuning / brightness / expression / other: "
                         + juce::String (expressions[0].load()) + " / " + juce::String (expressions[1].load()) + " / "
                         + juce::String (expressions[2].load()) + " / " + juce::String (expressions[3].load()));
            lines.add ("last events:");
            lines.addArray (recent);
            return lines.joinIntoString ("\n");
        }

        //==============================================================================
        juce::VST3ClientExtensions* getVST3ClientExtensions() override      { return extensions.get(); }

        bool acceptsMidi() const override                                   { return true; }
        bool producesMidi() const override                                  { return false; }
        bool supportsMPE() const override                                   { return true; }
        double getTailLengthSeconds() const override                        { return 0.0; }
        int getNumPrograms() override                                       { return 1; }
        int getCurrentProgram() override                                    { return 0; }
        void setCurrentProgram (int) override                               {}
        const juce::String getProgramName (int) override                    { return {}; }
        void changeProgramName (int, const juce::String&) override          {}
        bool hasEditor() const override                                     { return true; }
        juce::AudioProcessorEditor* createEditor() override;

        void getStateInformation (juce::MemoryBlock& destination) override  { destination.append (&savedMode(), 1); }
        void setStateInformation (const void* data, int size) override
        {
            if (size == 1)
                mode = juce::jlimit (0, 2, static_cast<int> (*static_cast<const char*> (data)));
        }

        juce::AudioParameterChoice& signalMode() { return mode; }

    private:
        struct Logged { int kind, channel, a; double b; };   // kind 0 MIDI (status, data), 1 expression

        const char& savedMode() { modeByte = static_cast<char> (mode.getIndex()); return modeByte; }

        /*  A slot by its bus and channel, never by its place in the buffer: a host that
            switches a bus off moves every channel after it. */
        void playAll (juce::AudioBuffer<float>& audio)
        {
            const auto samples = audio.getNumSamples();
            const auto step = static_cast<float> (1.0 / (0.5 * rate));
            const auto start = ramp;
            int slot = 0;

            for (int bus = 0; bus < getBusCount (false); ++bus)
            {
                const auto width = kind == Buses::wide ? slots : kind == Buses::mono ? 1 : 2;
                const auto here = getChannelCountOfBus (false, bus);

                for (int channel = 0; channel < width; ++channel, ++slot)
                {
                    if (channel >= here)
                        continue;

                    const auto index = getChannelIndexInProcessBlockBuffer (false, bus, channel);
                    if (index < 0 || index >= audio.getNumChannels())
                        continue;

                    auto* out = audio.getWritePointer (index);
                    auto& phase = phases[static_cast<std::size_t> (slot)];
                    const auto increment = frequencyOf (slot) / rate;
                    auto gain = start;

                    for (int i = 0; i < samples; ++i)
                    {
                        out[i] = 0.1f * gain * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * phase));
                        phase += increment;
                        phase -= std::floor (phase);
                        gain = std::min (1.0f, gain + step);
                    }
                }
            }

            ramp = std::min (1.0f, start + step * static_cast<float> (samples));
        }

        void push (const Logged& event)
        {
            int start1, size1, start2, size2;
            fifo.prepareToWrite (1, start1, size1, start2, size2);
            if (size1 > 0) { queue[static_cast<std::size_t> (start1)] = event; fifo.finishedWrite (1); }
        }

        void logMidi (const juce::MidiMessage& message)
        {
            const auto channel = static_cast<std::size_t> (message.getChannel());
            const auto* data = message.getRawData();

            if (message.isNoteOn())                     ++notes[channel];
            else if (message.isPitchWheel())            ++bend[channel];
            else if (message.isControllerOfType (74))   ++slide[channel];
            else if (message.isChannelPressure())       ++pressure[channel];
            else if (message.isAftertouch())            ++polyPressure;
            else if (message.isController())            ++otherControllers;

            const auto size = message.getRawDataSize();
            push ({ 0, static_cast<int> (channel), size > 0 ? data[0] : 0, size > 2 ? data[1] * 1000.0 + data[2] : size > 1 ? data[1] * 1000.0 : 0.0 });
        }

        void logExpression (const NoteExpressionEvent& event)
        {
            const auto index = event.type == 2 ? 0 : event.type == 5 ? 1 : event.type == 4 ? 2 : 3;
            ++expressions[static_cast<std::size_t> (index)];
            push ({ 1, event.type, event.noteId, event.value });
        }

        void collect()
        {
            int start1, size1, start2, size2;
            fifo.prepareToRead (fifo.getNumReady(), start1, size1, start2, size2);

            for (int part = 0; part < 2; ++part)
                for (int i = 0; i < (part == 0 ? size1 : size2); ++i)
                {
                    const auto& e = queue[static_cast<std::size_t> ((part == 0 ? start1 : start2) + i)];
                    const auto high = static_cast<int> (e.b / 1000.0);
                    recent.add (e.kind == 0
                                  ? "  ch " + juce::String (e.channel) + "  " + juce::MidiMessage (e.a, high, static_cast<int> (e.b) - high * 1000).getDescription()
                                  : "  note expression type " + juce::String (e.channel) + ", note id " + juce::String (e.a) + ", value " + juce::String (e.b, 4));
                }

            fifo.finishedRead (size1 + size2);
            if (recent.size() > 40)
                recent.removeRange (0, recent.size() - 40);
        }

        static juce::String counts (const std::array<std::atomic<int>, 17>& values)
        {
            juce::StringArray parts;
            for (std::size_t channel = 1; channel < values.size(); ++channel)
                if (values[channel].load() > 0)
                    parts.add ("ch" + juce::String (channel) + "=" + juce::String (values[channel].load()));
            return parts.isEmpty() ? "none" : parts.joinIntoString (" ");
        }

        const Buses kind;
        juce::AudioParameterChoice& mode;
        char modeByte = 0;

        double rate = 0.0;
        int announcedBlock = 0, lastBlock = -1;
        std::atomic<int> smallest { 1 << 30 }, largest { 0 }, blockChanges { 0 };
        std::array<double, slots> phases {};
        float ramp = 0.0f;
        spatcore::io::TestSignalGenerator identifier;

        std::array<std::atomic<int>, 17> notes {}, bend {}, slide {}, pressure {};
        std::array<std::atomic<int>, 4> expressions {};
        std::atomic<int> polyPressure { 0 }, otherControllers { 0 };

        juce::AbstractFifo fifo { 2048 };
        std::array<Logged, 2048> queue {};
        juce::StringArray recent;

        juce::CriticalSection askedLock;
        mutable juce::StringArray asked, refused;

        std::unique_ptr<juce::VST3ClientExtensions> extensions { createNoteExpressionExtensions() };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
    };

    //==============================================================================
    class Editor final : public juce::AudioProcessorEditor,
                         private juce::Timer
    {
    public:
        explicit Editor (Processor& p)
            : AudioProcessorEditor (p), spike (p), attachment (p.signalMode(), signal)
        {
            signal.addItemList (p.signalMode().choices, 1);
            attachment.sendInitialUpdate();
            copy.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (spike.report()); };

            text.setMultiLine (true);
            text.setReadOnly (true);
            text.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain));

            for (auto* child : std::initializer_list<juce::Component*> { &signal, &copy, &text })
                addAndMakeVisible (child);

            setResizable (true, false);
            setSize (760, 560);
            startTimerHz (4);
        }

        void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff1c1f24)); }

        void resized() override
        {
            auto area = getLocalBounds().reduced (8);
            auto top = area.removeFromTop (28);
            signal.setBounds (top.removeFromLeft (200));
            copy.setBounds (top.removeFromRight (140));
            area.removeFromTop (8);
            text.setBounds (area);
        }

    private:
        void timerCallback() override
        {
            if (const auto now = spike.report(); now != shown && ! text.getHighlightedRegion().getLength())
            {
                shown = now;
                text.setText (shown, false);
            }
        }

        Processor& spike;
        juce::ComboBox signal;
        juce::ComboBoxParameterAttachment attachment;
        juce::TextButton copy { "Copy report" };
        juce::TextEditor text;
        juce::String shown;
    };

    juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new euryale::spike::Processor (euryale::spike::Buses::EURYALE_SPIKE_BUSES);
}
