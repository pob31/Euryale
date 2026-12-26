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

/*  THE TEST SYNTH (the PRD's Tests section). When a real synth misbehaves as a hosted copy,
    this one says whether the fault is ours: everything it does is known.

      sound      two harmonics per voice, starting at phase nought, so two copies in the same
                 state give the same samples. Stereo, both sides alike
      voices     two, so a reused slot can fade its old tail
      tail       a linear release of `tail` milliseconds, then exact silence
      latency    `latency` samples, reported and applied
      state      every parameter, and a transpose THAT IS NO PARAMETER
      CC 118     turns Brightness and tells the host, from the audio thread, as synths do that map
                 MIDI to their parameters
      CC 119     sets that transpose, in semitones above 64: an edit the parameters hide.
                 `announce` chooses whether the host is told that something changed
      MPE        bend is per channel, forty-eight semitones on channels 2 to 16 and two on
                 channel 1. JUCE's wrapper maps it to hidden parameters, as many synths do

    Two bad habits of real synths, to be switched on by the tests that build it in:
      lazy       takes a state only while it processes, as Surge XT does
      noisy      makes a loud noise for a twentieth of a second after taking a state
    And a witness: `overlaps` counts the times somebody gave it a state, prepared it,
    destroyed it or ran it while it was processing. */

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace euryaletest
{
    class TestSynth final : public juce::AudioProcessor,
                            private juce::AsyncUpdater
    {
    public:
        TestSynth()
            : AudioProcessor (BusesProperties().withOutput ("Out", juce::AudioChannelSet::stereo(), true)),
              level      (*new juce::AudioParameterFloat ({ "level", 1 }, "Level", 0.0f, 1.0f, 0.5f)),
              brightness (*new juce::AudioParameterFloat ({ "brightness", 1 }, "Brightness", 0.0f, 1.0f, 0.3f)),
              tail       (*new juce::AudioParameterInt ({ "tail", 1 }, "Tail (ms)", 0, 5000, 200)),
              latency    (*new juce::AudioParameterInt ({ "latency", 1 }, "Latency (samples)", 0, 4096, 0)),
              announce   (*new juce::AudioParameterBool ({ "announce", 1 }, "Announce hidden edits", false))
        {
            for (auto* parameter : std::initializer_list<juce::AudioProcessorParameter*> { &level, &brightness, &tail, &latency, &announce })
                addParameter (parameter);
        }

        ~TestSynth() override
        {
            witness();
            cancelPendingUpdate();
        }

        inline static std::atomic<int> overlaps { 0 };
        inline static std::atomic<bool> lazy { false }, noisy { false };

        /** The edit the parameters hide, for tests that hold the synth in their hands. */
        void setTranspose (int semitones) noexcept      { transpose = semitones; }
        int getTranspose() const noexcept               { return transpose.load(); }

        /** A knob turned in its window. */
        void turnBrightness (float value)               { brightness.setValueNotifyingHost (value); }
        void turnLatency (int samples)                  { latency.setValueNotifyingHost (latency.convertTo0to1 (static_cast<float> (samples))); }

        /** A preset loaded in its window: no parameter tells of it, as with Surge XT. */
        void loadPreset (int semitones)
        {
            transpose = semitones;
            updateHostDisplay (ChangeDetails().withProgramChanged (true).withParameterInfoChanged (true));
        }

        void sayOtherState()                            { updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }
        const std::vector<juce::MidiMessage>& heard() const noexcept { return messages; }
        void listen()                                   { messages.reserve (4096); listening = true; }

        const juce::String getName() const override                         { return "Euryale Test Synth"; }
        bool acceptsMidi() const override                                   { return true; }
        bool producesMidi() const override                                  { return false; }
        bool supportsMPE() const override                                   { return true; }
        double getTailLengthSeconds() const override                        { return tail.get() / 1000.0; }
        int getNumPrograms() override                                       { return 1; }
        int getCurrentProgram() override                                    { return 0; }
        void setCurrentProgram (int) override                               {}
        const juce::String getProgramName (int) override                    { return {}; }
        void changeProgramName (int, const juce::String&) override          {}
        bool hasEditor() const override                                     { return true; }
        juce::AudioProcessorEditor* createEditor() override                 { return new juce::GenericAudioProcessorEditor (*this); }

        bool isBusesLayoutSupported (const BusesLayout& layouts) const override
        {
            return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
        }

        void prepareToPlay (double newRate, int) override
        {
            witness();
            rate = newRate;
            voices = {};
            bends.fill (0.0f);
            delay.assign (8192, 0.0f);
            delayPosition = 0;
            setLatencySamples (latency.get());
        }

        void releaseResources() override {}

        void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
        {
            const Busy busy { processing };
            takeWaitingState();
            audio.clear();
            const auto samples = audio.getNumSamples();
            int position = 0;

            for (const auto metadata : midi)
            {
                render (audio, position, metadata.samplePosition);
                position = metadata.samplePosition;
                handle (metadata.getMessage());
            }

            render (audio, position, samples);

            for (int i = 0; i < samples && noise > 0; ++i, --noise)
                for (int side = 0; side < audio.getNumChannels(); ++side)
                    audio.setSample (side, i, i % 2 == 0 ? 0.9f : -0.9f);

            if (getLatencySamples() != latency.get())
                triggerAsyncUpdate();
        }

        using juce::AudioProcessor::processBlock;

        void getStateInformation (juce::MemoryBlock& destination) override
        {
            juce::XmlElement state ("TestSynth");
            state.setAttribute ("level", level.get());
            state.setAttribute ("brightness", brightness.get());
            state.setAttribute ("tail", tail.get());
            state.setAttribute ("latency", latency.get());
            state.setAttribute ("announce", announce.get());
            state.setAttribute ("transpose", transpose.load());
            copyXmlToBinary (state, destination);
        }

        void setStateInformation (const void* data, int size) override
        {
            witness();
            waiting = getXmlFromBinary (data, size);
            if (! lazy) takeWaitingState();
        }

    private:
        struct Busy
        {
            explicit Busy (std::atomic<bool>& f) : flag (f) { if (flag.exchange (true)) ++overlaps; }
            ~Busy() { flag = false; }
            std::atomic<bool>& flag;
        };

        void witness() { if (processing) ++overlaps; }

        void takeWaitingState()
        {
            if (waiting == nullptr)
                return;

            const auto state = std::move (waiting);

            if (! state->hasTagName ("TestSynth"))
                return;

            level      = static_cast<float> (state->getDoubleAttribute ("level", 0.5));
            brightness = static_cast<float> (state->getDoubleAttribute ("brightness", 0.3));
            tail       = state->getIntAttribute ("tail", 200);
            latency    = state->getIntAttribute ("latency", 0);
            announce   = state->getBoolAttribute ("announce", false);
            transpose  = state->getIntAttribute ("transpose", 0);
            noise      = noisy ? static_cast<int> (0.05 * rate) : 0;
        }

        struct Voice
        {
            bool held = false;
            int note = -1, channel = 1;
            float velocity = 0.0f, envelope = 0.0f;
            double phase = 0.0;
        };

        void handleAsyncUpdate() override
        {
            setLatencySamples (latency.get());

            if (hiddenEdit.exchange (false) && announce.get())
                updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        }

        void handle (const juce::MidiMessage& message)
        {
            const auto channel = message.getChannel();
            if (listening) messages.push_back (message);

            if (message.isNoteOn())
            {
                auto& voice = voices[0].envelope <= voices[1].envelope ? voices[0] : voices[1];
                voice = { true, message.getNoteNumber(), channel, message.getFloatVelocity(), 1.0f, 0.0 };
            }
            else if (message.isNoteOff())
            {
                for (auto& voice : voices)
                    if (voice.held && voice.note == message.getNoteNumber() && voice.channel == channel)
                        voice.held = false;
            }
            else if (message.isPitchWheel())
            {
                bends[static_cast<std::size_t> (channel)] = static_cast<float> (message.getPitchWheelValue() - 8192) / 8192.0f;
            }
            else if (message.isAllNotesOff() || message.isAllSoundOff())
            {
                for (auto& voice : voices)
                    voice.held = false;
            }
            else if (message.isControllerOfType (118))
            {
                brightness.setValueNotifyingHost (static_cast<float> (message.getControllerValue()) / 127.0f);
            }
            else if (message.isControllerOfType (119))
            {
                transpose = message.getControllerValue() - 64;
                hiddenEdit = true;
                triggerAsyncUpdate();       // a test synth may; a real one should not from here
            }
        }

        void render (juce::AudioBuffer<float>& audio, int from, int to)
        {
            const auto release = static_cast<float> (1.0 / std::max (1.0, tail.get() * rate / 1000.0));
            const auto delaySamples = static_cast<std::size_t> (latency.get());

            for (int i = from; i < to; ++i)
            {
                float sum = 0.0f;

                for (auto& voice : voices)
                {
                    if (! voice.held)
                        voice.envelope = std::max (0.0f, voice.envelope - release);

                    if (voice.envelope <= 0.0f)
                        continue;

                    const auto range = voice.channel == 1 ? 2.0f : 48.0f;
                    const auto pitch = static_cast<float> (voice.note + transpose.load()) + range * bends[static_cast<std::size_t> (voice.channel)];
                    voice.phase += 440.0 * std::exp2 ((static_cast<double> (pitch) - 69.0) / 12.0) / rate;
                    voice.phase -= std::floor (voice.phase);

                    const auto angle = juce::MathConstants<double>::twoPi * voice.phase;
                    sum += voice.envelope * voice.velocity
                             * static_cast<float> (std::sin (angle) + static_cast<double> (brightness.get()) * std::sin (3.0 * angle));
                }

                delay[delayPosition] = sum * level.get() * 0.5f;
                const auto out = delay[(delayPosition + delay.size() - delaySamples) % delay.size()];
                delayPosition = (delayPosition + 1) % delay.size();

                for (int side = 0; side < audio.getNumChannels(); ++side)
                    audio.setSample (side, i, out);
            }
        }

        juce::AudioParameterFloat& level;
        juce::AudioParameterFloat& brightness;
        juce::AudioParameterInt& tail;
        juce::AudioParameterInt& latency;
        juce::AudioParameterBool& announce;

        std::atomic<int> transpose { 0 };
        std::atomic<bool> processing { false };
        std::unique_ptr<juce::XmlElement> waiting;
        int noise = 0;
        bool listening = false;
        std::vector<juce::MidiMessage> messages;
        std::atomic<bool> hiddenEdit { false };

        double rate = 48000.0;
        std::array<Voice, 2> voices;
        std::array<float, 17> bends {};
        std::vector<float> delay = std::vector<float> (8192, 0.0f);
        std::size_t delayPosition = 0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TestSynth)
    };
}
