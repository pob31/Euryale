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

/*  The hosted engine, the rack and the plugin around them, with the test synth built in instead
    of loaded: each copy can be held in the hand. The host is this file: it calls processBlock
    and the rack's tick() by turns, or from two threads. */

#include <doctest/doctest.h>

#include "TestSupport.h"
#include "synth/TestSynth.h"

#include <engine/RenderPool.h>
#include <plugin/PluginProcessor.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <thread>
#include <vector>

using namespace euryale;
using euryaletest::TestSynth;

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 128;

    SynthRack::Factory testSynths()
    {
        return [] (const juce::PluginDescription&, double, int, juce::String&) -> std::unique_ptr<juce::AudioProcessor> { return std::make_unique<TestSynth>(); };
    }

    SynthRack::Synth testSynth()
    {
        SynthRack::Synth synth;
        synth.description.name = "Test synth";
        return synth;
    }

    struct Host
    {
        PluginProcessor plugin;
        juce::AudioBuffer<float> recorded { 16, 0 };

        explicit Host (Variant variant = Variant::wide, SynthRack::Factory factory = testSynths())
            : plugin (variant, std::move (factory))
        {
            TestSynth::lazy = TestSynth::noisy = false;
            TestSynth::overlaps = 0;
            plugin.prepareToPlay (rate, block);
        }

        /** Blocks of audio, kept; the messages go in the first. The rack ticks between blocks. */
        void run (double seconds, const std::vector<juce::MidiMessage>& messages = {})
        {
            const auto blocks = std::max (1, static_cast<int> (seconds * rate / block));
            recorded.setSize (16, blocks * block, false, true);
            juce::MidiBuffer midi;
            for (const auto& message : messages) midi.addEvent (message, 0);

            for (int b = 0; b < blocks; ++b)
            {
                juce::AudioBuffer<float> audio (plugin.getTotalNumOutputChannels(), block);
                plugin.processBlock (audio, midi);
                midi.clear();
                for (int channel = 0; channel < std::min (16, audio.getNumChannels()); ++channel)
                    recorded.copyFrom (channel, b * block, audio, channel, 0, block);
                plugin.rack().tick();
            }
        }

        void untilReady()
        {
            for (int i = 0; i < 200 && plugin.rack().isBusy(); ++i) run (0.05);
            REQUIRE_FALSE (plugin.rack().isBusy());
        }

        void load() { plugin.rack().load (testSynth()); untilReady(); }

        void set (const char* identifier, float value)
        {
            auto* parameter = plugin.parameters().getParameter (identifier);
            REQUIRE (parameter != nullptr);
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
        }

        TestSynth& master() { return *dynamic_cast<TestSynth*> (plugin.rack().master()); }

        float peak (int channel) const { return recorded.getMagnitude (channel, 0, recorded.getNumSamples()); }

        /** How much of one pitch there is in a channel. */
        double amount (int channel, double pitch) const
        {
            const auto frequency = 440.0 * std::exp2 ((pitch - 69.0) / 12.0);
            const auto* samples = recorded.getReadPointer (channel);
            const auto count = recorded.getNumSamples();
            double re = 0.0, im = 0.0;

            for (int i = 0; i < count; ++i)
            {
                const auto window = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / count);
                const auto angle = juce::MathConstants<double>::twoPi * frequency * i / rate;
                re += window * static_cast<double> (samples[i]) * std::cos (angle);
                im += window * static_cast<double> (samples[i]) * std::sin (angle);
            }

            return 4.0 * std::hypot (re, im) / count;
        }

        bool plays (int channel, double pitch) const { return amount (channel, pitch) > 0.05 && amount (channel, pitch + 1.0) < 0.02 && amount (channel, pitch - 1.0) < 0.02; }
    };

    juce::MidiMessage on (int pitch, int channel = 1)   { return juce::MidiMessage::noteOn (channel, pitch, 0.8f); }
    juce::MidiMessage off (int pitch, int channel = 1)  { return juce::MidiMessage::noteOff (channel, pitch); }
}

TEST_CASE ("engine: a chord comes out one note a channel")
{
    Host host;
    host.load();
    host.run (0.05, { on (60), on (64), on (67) });
    host.run (0.3);

    CHECK (host.plays (0, 60));
    CHECK (host.plays (1, 64));
    CHECK (host.plays (2, 67));
    for (int channel = 3; channel < 16; ++channel) CHECK (host.peak (channel) == 0.0f);

    CHECK (host.plugin.pitchIn (0) == 60);
    CHECK (host.plugin.pitchIn (3) == -1);
}

TEST_CASE ("engine: before a synth is there, notes are dropped in silence")
{
    Host host;
    host.run (0.2, { on (60) });
    for (int channel = 0; channel < 16; ++channel) CHECK (host.peak (channel) == 0.0f);
}

TEST_CASE ("engine: separate outputs keep their slots when one is switched off")
{
    Host host { Variant::multiOut };
    auto layout = host.plugin.getBusesLayout();
    layout.outputBuses.getReference (1) = juce::AudioChannelSet::disabled();
    REQUIRE (host.plugin.setBusesLayout (layout));
    host.plugin.prepareToPlay (rate, block);
    host.load();

    host.run (0.05, { on (60), on (64), on (67) });
    host.run (0.3);
    CHECK (host.plays (0, 60));
    CHECK (host.plays (1, 67));         // slot 3, now the host's second channel
}

TEST_CASE ("engine: a slot is free again when its tail has ended")
{
    Host host;
    host.load();
    host.run (0.1, { on (60) });
    host.run (0.1, { off (60) });
    CHECK (host.plugin.pitchIn (0) == 60);
    host.run (0.5);                     // two tenths of tail, two of silence
    CHECK (host.plugin.pitchIn (0) == -1);
}

TEST_CASE ("engine: one side of a copy, or both, become its channel")
{
    Host host;
    host.load();
    host.run (0.05, { on (60) });
    host.run (0.2);
    const auto both = host.peak (0);
    host.set (id::monoRead, 1.0f);
    host.run (0.2);
    CHECK (host.peak (0) == doctest::Approx (both).epsilon (0.02));     // the test synth's sides are alike
}

TEST_CASE ("engine: a test tone is in its own output alone, rises slowly, and needs no synth")
{
    for (const auto variant : { Variant::wide, Variant::multiOut })
    {
        Host host { variant };
        host.plugin.setTestTone (4);
        host.run (0.01);
        CHECK (host.peak (4) < 0.02f);          // it does not jump at anyone
        host.run (1.0);
        for (int channel = 0; channel < 16; ++channel)
        {
            if (channel == 4) CHECK (host.peak (channel) > 0.05f);
            else              CHECK (host.peak (channel) == 0.0f);
        }

        host.plugin.setTestTone (-1);
        host.run (0.1);
        CHECK (host.peak (4) == 0.0f);
    }
}

TEST_CASE ("engine: blocks longer than announced, and note times within them")
{
    Host host;
    host.load();
    juce::AudioBuffer<float> audio (16, 1000);
    juce::MidiBuffer midi;
    midi.addEvent (on (60), 700);
    host.plugin.processBlock (audio, midi);
    CHECK (audio.getMagnitude (0, 0, 700) == 0.0f);
    CHECK (audio.getMagnitude (0, 700, 300) > 0.1f);
}

TEST_CASE ("sync: an edit the parameters hide reaches every copy, and only then")
{
    for (const auto lazy : { false, true })
    {
        Host host;
        host.load();
        TestSynth::lazy = lazy;
        host.master().setTranspose (5);

        host.run (0.05, { on (60), on (60, 2) });
        host.run (0.3);
        CHECK (host.plays (0, 65));
        CHECK (host.plays (1, 60));
        host.run (1.0, { off (60), off (60, 2) });

        host.plugin.rack().syncAll();
        host.untilReady();

        host.set (id::layout, 0.0f);            // from low to high: 36 to 84 over eight
        host.run (0.05, { on (60), on (84) });
        host.run (0.3);
        CHECK (host.plays (3, 65));
        CHECK (host.plays (7, 89));
        CHECK (TestSynth::overlaps == 0);
    }
}

TEST_CASE ("sync: nothing of it is heard, and held notes fade rather than click")
{
    Host host;
    host.load();
    TestSynth::noisy = true;
    host.run (0.3, { on (48), on (52), on (55) });
    const auto loud = host.peak (1);

    host.plugin.rack().syncAll();
    host.run (1.0);
    CHECK_FALSE (host.plugin.rack().isBusy());
    CHECK (host.plays (0, 48));                 // the master plays on

    for (int channel = 1; channel < 8; ++channel)
    {
        CHECK (host.peak (channel) <= loud * 1.01f);        // the noise is five times as loud

        // No step larger than the tone itself makes.
        const auto* samples = host.recorded.getReadPointer (channel);
        float step = 0.0f;
        for (int i = 1; i < host.recorded.getNumSamples(); ++i) step = std::max (step, std::abs (samples[i] - samples[i - 1]));
        CHECK (step < 0.05f);
    }
}

TEST_CASE ("sync: a copy that was away learns the pedal and the controllers")
{
    Host host;
    host.load();
    host.run (0.1, { juce::MidiMessage::controllerEvent (1, 1, 77), juce::MidiMessage::controllerEvent (1, 64, 127), juce::MidiMessage::pitchWheel (1, 9000) });

    std::map<int, TestSynth*> copies;
    host.plugin.rack().syncAll();
    host.untilReady();

    // The bend is what can be heard: a tenth of two semitones up, on a copy that was not there.
    host.run (0.05, { on (60), on (60, 2) });
    host.run (0.5);
    const auto bent = 60.0 + 2.0 * (9000 - 8192) / 8192.0;
    CHECK (host.amount (0, bent) > host.amount (0, 60) + 0.01);
    CHECK (host.amount (1, bent) > host.amount (1, 60) + 0.01);

    // And the pedal holds.
    host.run (0.5, { off (60), off (60, 2) });
    CHECK (host.plugin.pitchIn (1) == 60);
}

namespace
{
    /** The third harmonic, which Brightness brings, against the fundamental. */
    double brightnessOf (const Host& host, int channel, double pitch)
    {
        return host.amount (channel, pitch + 12.0 * std::log2 (3.0)) / host.amount (channel, pitch);
    }

    void wait (Host& host, int ms) { for (int i = 0; i < ms / 10; ++i) { host.run (0.01); juce::Thread::sleep (10); } }
}

TEST_CASE ("following: a knob turned by hand changes every note that sounds")
{
    Host host;
    host.load();
    host.plugin.rack().setEditing (true);
    host.run (0.3, { on (48), on (52), on (55) });
    CHECK (brightnessOf (host, 1, 52) == doctest::Approx (0.3).epsilon (0.05));

    host.master().turnBrightness (0.9f);
    host.run (0.05);
    host.run (0.3);
    for (const auto& [channel, pitch] : { std::pair { 0, 48 }, { 1, 52 }, { 2, 55 } })
    {
        CHECK (brightnessOf (host, channel, pitch) == doctest::Approx (0.9).epsilon (0.05));
        CHECK (host.plugin.pitchIn (channel) == pitch);
    }
    CHECK_FALSE (host.plugin.rack().isBusy());          // no copying for that
}

TEST_CASE ("following: what MIDI does to one copy's parameters stays there")
{
    Host host;
    host.load();
    host.plugin.rack().setEditing (true);
    host.run (0.1, { on (48), on (52) });

    // From the audio thread, to the master alone, as its own note's slide would.
    std::thread ([&host]
    {
        juce::AudioBuffer<float> audio (2, block);
        juce::MidiBuffer midi { juce::MidiMessage::controllerEvent (1, 118, 127) };
        host.master().processBlock (audio, midi);
    }).join();

    host.run (0.3);
    CHECK (brightnessOf (host, 0, 48) == doctest::Approx (1.0).epsilon (0.05));
    CHECK (brightnessOf (host, 1, 52) == doctest::Approx (0.3).epsilon (0.05));
}

TEST_CASE ("following: a preset is copied whole, once the synth is quiet")
{
    Host host;
    host.load();
    host.plugin.rack().setEditing (true);
    host.master().loadPreset (5);
    host.run (0.05);
    CHECK_FALSE (host.plugin.rack().isBusy());          // it may have more to say
    host.master().turnBrightness (0.6f);

    wait (host, 700);
    host.untilReady();
    host.run (0.3, { on (48), on (52), on (55) });
    CHECK (host.plays (1, 57));
    CHECK (host.plays (2, 60));
    CHECK (brightnessOf (host, 2, 60) == doctest::Approx (0.6).epsilon (0.05));
}

TEST_CASE ("following: a preset chosen just before the window closes still reaches them")
{
    Host host;
    host.load();
    host.plugin.rack().setEditing (true);
    host.master().loadPreset (5);
    host.plugin.rack().setEditing (false);
    wait (host, 700);
    host.untilReady();
    host.run (0.3, { on (48), on (52) });
    CHECK (host.plays (1, 57));

    // And then it is closed for good.
    host.master().loadPreset (0);
    wait (host, 700);
    CHECK_FALSE (host.plugin.rack().isBusy());
}

TEST_CASE ("following: a knob turned while the copies are away reaches them when they are back")
{
    Host host;
    host.load();
    host.plugin.rack().setEditing (true);
    host.plugin.rack().syncAll();
    host.run (0.02);
    CHECK (host.plugin.rack().isBusy());
    host.master().turnBrightness (0.8f);
    host.untilReady();
    host.run (0.3, { on (48), on (52) });
    CHECK (brightnessOf (host, 1, 52) == doctest::Approx (0.8).epsilon (0.05));
}

TEST_CASE ("following: only with the window open, and a synth's other news is said, not acted on")
{
    Host host;
    host.load();
    host.master().loadPreset (5);
    host.master().turnBrightness (0.9f);
    wait (host, 700);
    CHECK_FALSE (host.plugin.rack().isBusy());
    host.run (0.3, { on (48), on (52) });
    CHECK (host.plays (1, 52));

    host.plugin.rack().setEditing (true);
    host.master().sayOtherState();
    wait (host, 700);
    CHECK (host.plugin.pitchIn (1) == 52);              // the notes play on
    CHECK (host.plugin.rack().hasUntoldEdit());
    CHECK (host.plugin.rack().status().contains ("Sync all"));

    host.plugin.rack().syncAll();
    host.untilReady();
    CHECK_FALSE (host.plugin.rack().hasUntoldEdit());
}

TEST_CASE ("following: a latency that changes is told to the host")
{
    Host host;
    host.load();
    CHECK (host.plugin.getLatencySamples() == 0);
    host.master().setLatencySamples (256);
    host.run (0.05);
    CHECK (host.plugin.getLatencySamples() == 256);
}

TEST_CASE ("rack: a synth that runs the message loop while it loads upsets nothing")
{
    // Each load ticks the rack from inside, as the timer would, and once another synth is chosen
    // there: the second one, transposed by its state, must be in every slot.
    static SynthRack* rack;
    static int made;
    rack = nullptr;
    made = 0;

    Host host { Variant::wide, [] (const juce::PluginDescription& description, double, int, juce::String&) -> std::unique_ptr<juce::AudioProcessor>
    {
        ++made;
        if (rack != nullptr)
        {
            for (int i = 0; i < 5; ++i) rack->tick();
            if (made == 3) { auto other = testSynth(); other.description.name = "Other"; rack->load (std::move (other)); }
        }

        auto synth = std::make_unique<TestSynth>();
        if (description.name == "Other") synth->setTranspose (5);
        return synth;
    } };

    rack = &host.plugin.rack();
    host.load();
    CHECK (made == 3 + 8);
    CHECK (host.plugin.rack().name() == "Other");

    std::vector<juce::MidiMessage> notes;
    for (int i = 0; i < 8; ++i) notes.push_back (on (48 + 3 * i));
    host.run (0.3, notes);
    for (int slot = 0; slot < 8; ++slot) CHECK (host.plays (slot, 48 + 3 * slot + 5));
}

TEST_CASE ("rack: with the host stopped, the work is done all the same")
{
    Host host;
    host.load();
    host.master().setTranspose (7);
    host.plugin.rack().syncAll();

    for (int i = 0; i < 40; ++i) { juce::Thread::sleep (10); host.plugin.rack().tick(); }
    CHECK_FALSE (host.plugin.rack().isBusy());

    host.run (0.05, { on (60), on (62) });
    host.run (0.3);
    CHECK (host.plays (1, 69));
}

/*  A session opened and bounced without having been played: REAPER does not call at all while it
    is not the active application. Found in tests/reaper on 2026-12-26, one time in fourteen. */
TEST_CASE ("rack: loaded without a single block, the copies play from the first one")
{
    for (const auto lazy : { false, true })
    {
        juce::MemoryBlock saved;
        {
            Host host;
            host.load();
            host.master().setTranspose (2);
            host.plugin.getStateInformation (saved);
        }

        Host host;
        TestSynth::lazy = lazy;
        host.plugin.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
        for (int i = 0; i < 100 && host.plugin.rack().isBusy(); ++i) { juce::Thread::sleep (10); host.plugin.rack().tick(); }
        REQUIRE_FALSE (host.plugin.rack().isBusy());

        host.run (0.3, { on (60), on (64) });
        CHECK (host.plays (0, 62));
        CHECK (host.plays (1, 66));
        CHECK (host.recorded.getMagnitude (0, 0, 480) > 0.05f);
    }
}

TEST_CASE ("rack: prepared again at another rate, the copies play from the first block")
{
    Host host;
    host.load();
    host.run (0.2, { on (50) });
    host.plugin.prepareToPlay (44100.0, 512);
    juce::AudioBuffer<float> audio (16, 512);
    juce::MidiBuffer midi { on (60) };
    host.plugin.processBlock (audio, midi);         // with no tick() in between
    CHECK (audio.getMagnitude (0, 0, 512) > 0.01f);
    CHECK (host.plugin.pitchIn (0) == 60);
    CHECK (TestSynth::overlaps == 0);
}

TEST_CASE ("rack: sixteen copies, and back to eight")
{
    Host host;
    host.load();
    host.master().setTranspose (3);
    host.plugin.setSlotCount (16);
    host.untilReady();

    std::vector<juce::MidiMessage> notes;
    for (int i = 0; i < 16; ++i) notes.push_back (on (40 + 3 * i));
    host.run (0.05, notes);
    host.run (0.3);
    for (int slot = 0; slot < 16; ++slot) CHECK (host.plugin.pitchIn (slot) == 40 + 3 * slot);
    CHECK (host.plays (15, 40 + 45 + 3));       // the new ones have the master's sound

    host.plugin.setSlotCount (8);
    host.untilReady();
    host.run (0.1);
    for (int slot = 8; slot < 16; ++slot) { CHECK (host.plugin.pitchIn (slot) == -1); CHECK (host.peak (slot) == 0.0f); }
    CHECK (host.plugin.pitchIn (0) == 40);
}

TEST_CASE ("rack: a synth that will not load says so, and its saved sound is kept to the byte")
{
    const auto failing = [] (const juce::PluginDescription&, double, int, juce::String& error) -> std::unique_ptr<juce::AudioProcessor>
    { error = "It is not on this computer"; return nullptr; };

    auto synth = testSynth();
    synth.state = juce::MemoryBlock ("a sound nobody can play", 23);

    Host host { Variant::wide, failing };
    host.plugin.rack().load ({ synth.description, synth.state });
    host.run (0.3);
    CHECK (host.plugin.rack().hasFailed());
    CHECK (host.plugin.rack().status().contains ("It is not on this computer"));
    CHECK (host.plugin.rack().status().contains ("kept"));

    juce::MemoryBlock saved, again;
    host.plugin.getStateInformation (saved);

    Host other { Variant::multiOut, failing };
    other.plugin.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    other.run (0.3);
    REQUIRE (other.plugin.rack().current().has_value());
    CHECK (other.plugin.rack().current()->state == synth.state);
    other.plugin.getStateInformation (again);
    CHECK (again == saved);
}

TEST_CASE ("state: settings, slots and the synth's sound come back, in either plugin")
{
    juce::MemoryBlock saved;

    {
        Host host;
        host.load();
        host.master().setTranspose (4);
        host.plugin.setSlotCount (16);
        host.set (id::layout, 3.0f);
        host.set (id::seed, 1234.0f);
        host.untilReady();
        host.plugin.getStateInformation (saved);
    }

    Host host { Variant::multiOut };
    host.plugin.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));

    // Saved again before it has loaded, nothing is lost either.
    juce::MemoryBlock early;
    host.plugin.getStateInformation (early);
    CHECK (early == saved);

    host.untilReady();
    CHECK (host.plugin.rack().slotCount() == 16);
    CHECK (host.plugin.parameters().getRawParameterValue (id::seed)->load() == 1234.0f);
    CHECK (host.master().getTranspose() == 4);

    host.run (0.05, { on (60) });
    host.run (0.3);
    int playing = 0;
    for (int slot = 0; slot < 16; ++slot) playing += host.plays (slot, 64) ? 1 : 0;
    CHECK (playing == 1);
}

TEST_CASE ("state: a synth installed later is loaded with the sound that was kept")
{
    juce::MemoryBlock saved;
    {
        Host host;
        host.load();
        host.master().setTranspose (4);
        host.plugin.getStateInformation (saved);
    }

    static bool installed;
    installed = false;
    Host host { Variant::wide, [] (const juce::PluginDescription&, double, int, juce::String&) -> std::unique_ptr<juce::AudioProcessor>
                               { return installed ? std::make_unique<TestSynth>() : nullptr; } };
    host.plugin.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    host.run (0.3);
    REQUIRE (host.plugin.rack().hasFailed());

    // Saved without it, and opened again: nothing lost.
    juce::MemoryBlock without;
    host.plugin.getStateInformation (without);
    CHECK (without == saved);

    installed = true;
    host.plugin.rack().retry();
    host.untilReady();
    CHECK_FALSE (host.plugin.rack().hasFailed());
    CHECK (host.master().getTranspose() == 4);
}

TEST_CASE ("state: the engine of a later version is kept word for word")
{
    juce::XmlElement later ("Euryale");
    later.setAttribute ("version", 7);
    later.setAttribute ("slots", 16);
    auto* engineXml = later.createNewChildElement ("Engine");
    engineXml->setAttribute ("type", "built-in");
    engineXml->createNewChildElement ("Oscillator")->setAttribute ("shape", "saw");
    juce::MemoryBlock saved, again;
    juce::AudioProcessor::copyXmlToBinary (later, saved);

    Host host;
    host.load();
    host.plugin.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    host.untilReady();
    CHECK (host.plugin.unknownEngine() == "built-in");
    CHECK (host.plugin.rack().slotCount() == 16);

    host.plugin.getStateInformation (again);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (again.getData(), static_cast<int> (again.getSize()));
    REQUIRE (xml != nullptr);
    REQUIRE (xml->getChildByName ("Engine") != nullptr);
    CHECK (xml->getChildByName ("Engine")->isEquivalentTo (engineXml, false));

    // Another synth chosen replaces it.
    host.load();
    CHECK (host.plugin.unknownEngine().isEmpty());
}

TEST_CASE ("state: nonsense changes nothing")
{
    Host host;
    host.load();
    juce::MemoryBlock before, after;
    host.plugin.getStateInformation (before);
    host.plugin.setStateInformation ("nonsense", 8);
    host.plugin.setStateInformation (nullptr, 0);
    host.run (0.1);
    host.plugin.getStateInformation (after);
    CHECK (before == after);
}

TEST_CASE ("bounce: a render waits for synths that are still loading, on either thread")
{
    juce::MemoryBlock saved;
    {
        Host host;
        host.load();
        host.master().setTranspose (4);
        host.plugin.getStateInformation (saved);
    }

    for (const auto fromAnotherThread : { false, true })
    {
        Host host;
        host.plugin.setNonRealtime (true);
        host.plugin.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
        juce::AudioBuffer<float> audio (16, 4800);
        juce::MidiBuffer midi { on (60) };
        std::atomic<bool> done { false };

        if (fromAnotherThread)
        {
            std::thread render ([&] { host.plugin.processBlock (audio, midi); done = true; });
            while (! done) { host.plugin.rack().tick(); juce::Thread::sleep (2); }
            render.join();
        }
        else
            host.plugin.processBlock (audio, midi);     // no tick() by us: it has to do it itself

        CHECK (audio.getMagnitude (0, 0, 480) > 0.05f);
        CHECK (TestSynth::overlaps == 0);
    }
}

TEST_CASE ("layout: starts over by automation and by a controller")
{
    Host host;
    host.load();
    host.set (id::tailMode, 1.0f);
    host.set (id::tailTime, 0.0f);
    host.set (id::resetController, 20.0f);

    const auto slotOf = [&host] (int pitch)
    {
        host.run (0.02, { on (pitch) });
        int slot = -1;
        for (int i = 0; i < 16; ++i) if (host.plugin.pitchIn (i) == pitch) slot = i;
        host.run (0.02, { off (pitch) });
        return slot;
    };

    CHECK (slotOf (60) == 0);
    CHECK (slotOf (61) == 1);
    host.set (id::reseed, 1.0f);
    CHECK (slotOf (62) == 0);
    CHECK (slotOf (63) == 1);           // held down, it does so once
    host.set (id::reseed, 0.0f);
    CHECK (slotOf (64) == 2);
    host.run (0.02, { juce::MidiMessage::controllerEvent (1, 20, 127) });
    CHECK (slotOf (65) == 0);
}

TEST_CASE ("list: a synth is found again when its path is another computer's")
{
    const juce::TemporaryFile storage (".xml");
    juce::PluginDescription here;
    here.name = "Some Synth";
    here.pluginFormatName = "VST3";
    here.uniqueId = 1234;
    here.isInstrument = true;
    here.fileOrIdentifier = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName();   // a file that is there

    {
        juce::KnownPluginList list;
        list.addType (here);
        REQUIRE (list.createXml()->writeTo (storage.getFile()));
    }

    const SynthList list { storage.getFile(), juce::File() };
    auto there = here;
    there.fileOrIdentifier = "/Library/Audio/Plug-Ins/VST3/Some Synth.vst3";
    CHECK (list.locate (there).fileOrIdentifier == here.fileOrIdentifier);

    there.uniqueId = 99;
    there.name = "Another";
    there.fileOrIdentifier = "C:\\nowhere\\No Such Synth 8431.vst3";
    CHECK (list.locate (there).fileOrIdentifier == there.fileOrIdentifier);
}

TEST_CASE ("mpe: a copy's notes take two channels by turns, each with its own bend")
{
    Host host;
    host.load();
    host.set (id::mpe, 2.0f);
    host.plugin.setSlotCount (1);
    host.untilReady();
    host.run (0.1);
    host.master().listen();

    host.run (0.1, { juce::MidiMessage::pitchWheel (5, 8192 + 2048), on (60, 5) });
    host.run (0.1, { juce::MidiMessage::pitchWheel (6, 8192), on (72, 6) });

    std::vector<juce::String> said;
    for (const auto& m : host.master().heard())
        said.push_back (m.isPitchWheel() ? "bend " + juce::String (m.getChannel()) + " " + juce::String (m.getPitchWheelValue())
                        : m.isNoteOn() ? "on " + juce::String (m.getChannel()) : m.isNoteOff() ? "off " + juce::String (m.getChannel()) : juce::String());
    std::erase (said, juce::String());
    CHECK ((said == std::vector<juce::String> { "bend 2 10240", "on 2", "off 2", "bend 3 8192", "on 3" }));
}

TEST_CASE ("mpe: every copy is told, one message a block")
{
    Host host;
    host.load();
    host.run (0.1);
    host.master().listen();
    host.set (id::mpe, 2.0f);

    std::size_t before = 0;
    for (int b = 0; b < 8; ++b)
    {
        host.run (0.0);
        CHECK (host.master().heard().size() <= before + 1);
        before = host.master().heard().size();
    }

    REQUIRE (before == 3);
    CHECK (host.master().heard()[0].getControllerNumber() == 101);
    CHECK (host.master().heard()[1].getControllerNumber() == 100);
    CHECK (host.master().heard()[1].getControllerValue() == 6);
    CHECK (host.master().heard()[2].getControllerValue() == 15);
}

TEST_CASE ("mpe: a copy that comes back has been told before its first note")
{
    Host host;
    host.set (id::mpe, 2.0f);
    host.run (0.1);
    host.load();
    host.master().listen();
    host.run (0.1);
    CHECK (host.master().heard().empty());

    host.set (id::mpe, 1.0f);
    host.run (0.1);
    REQUIRE (host.master().heard().size() == 3);
    CHECK (host.master().heard()[2].getControllerValue() == 0);
}

TEST_CASE ("pedal: a slot that is taken lets its old note go, and the pedal stays down")
{
    Host host;
    host.load();
    host.plugin.setSlotCount (1);
    host.untilReady();
    host.run (0.1, { juce::MidiMessage::controllerEvent (1, 64, 127), on (60) });
    host.run (0.1, { off (60) });
    host.master().listen();
    host.run (0.1, { on (72) });

    std::vector<int> pedal;
    for (const auto& m : host.master().heard()) if (m.isControllerOfType (64)) pedal.push_back (m.getControllerValue());
    CHECK ((pedal == std::vector<int> { 0, 127 }));
}

TEST_CASE ("real time: playing asks for no memory")
{
    Host host;
    host.load();
    juce::AudioBuffer<float> audio (16, block);
    juce::MidiBuffer midi;
    midi.ensureSize (4096);
    juce::Random random { 5 };
    int during = 0;

    for (int b = 0; b < 4000; ++b)
    {
        midi.clear();
        if (random.nextInt (4) == 0) midi.addEvent (on (40 + random.nextInt (40)), random.nextInt (block));
        if (random.nextInt (4) == 0) midi.addEvent (off (40 + random.nextInt (40)), random.nextInt (block));
        if (random.nextInt (20) == 0) midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, random.nextInt (128)), 0);
        if (random.nextInt (5) == 0) midi.addEvent (juce::MidiMessage::pitchWheel (1, random.nextInt (16384)), 3);
        if (b % 500 == 0) host.set (id::layout, static_cast<float> (b / 500 % 6));

        const auto before = euryaletest::allocationsSoFar();
        host.plugin.processBlock (audio, midi);
        during += euryaletest::allocationsSoFar() - before;
    }

    CHECK (during == 0);
    CHECK (host.plugin.load() > 0.0f);
}

TEST_CASE ("cores: every job is done once, however the workers wake")
{
    RenderPool pool;
    pool.start (3, 1.0);
    std::array<std::atomic<int>, 16> done {};
    juce::Random random { 3 };

    for (int round = 0; round < 50000; ++round)
    {
        const auto count = 1 + random.nextInt (16);
        for (auto& d : done) d.store (0, std::memory_order_relaxed);
        pool.run (count, [] (void* context, int job) { ++(*static_cast<std::array<std::atomic<int>, 16>*> (context))[static_cast<std::size_t> (job)]; }, &done);
        bool right = true;
        for (int i = 0; i < 16; ++i) right = right && done[static_cast<std::size_t> (i)] == (i < count ? 1 : 0);
        REQUIRE (right);
        if (round % 5000 == 0) juce::Thread::sleep (5);     // long enough for them to fall asleep
    }

    pool.stop();
    int alone = 0;
    pool.run (5, [] (void* context, int) { ++*static_cast<int*> (context); }, &alone);
    CHECK (alone == 5);
}

/*  Hosts prepare a plugin several times in a row. A worker that began just after the call to stop
    slept for ever, and the host with it: found on 2026-12-26 by the test below hanging. */
TEST_CASE ("cores: started and stopped at once, again and again")
{
    RenderPool pool;
    std::atomic<int> done { 0 };

    for (int i = 0; i < 3000; ++i)
    {
        pool.start (3, 1.0);
        if (i % 3 == 0) pool.run (8, [] (void* context, int) { ++*static_cast<std::atomic<int>*> (context); }, &done);
    }

    pool.stop();
    CHECK (done == 8000);
}

TEST_CASE ("cores: several give the same sound as one, to the bit")
{
    juce::AudioBuffer<float> one, several;

    for (auto* recorded : { &one, &several })
    {
        Host host;
        host.load();
        host.plugin.forceSeveralCores (recorded == &several);
        juce::Random random { 9 };
        recorded->setSize (16, 0);

        for (int part = 0; part < 40; ++part)
        {
            host.run (0.05, { on (40 + random.nextInt (40)), on (40 + random.nextInt (40)), off (40 + random.nextInt (40)), juce::MidiMessage::pitchWheel (1, random.nextInt (16384)) });
            const auto before = recorded->getNumSamples();
            recorded->setSize (16, before + host.recorded.getNumSamples(), true);
            for (int channel = 0; channel < 16; ++channel) recorded->copyFrom (channel, before, host.recorded, channel, 0, host.recorded.getNumSamples());
        }
    }

    REQUIRE (one.getNumSamples() == several.getNumSamples());
    bool same = true;
    for (int channel = 0; channel < 16; ++channel)
        same = same && std::memcmp (one.getReadPointer (channel), several.getReadPointer (channel), static_cast<std::size_t> (one.getNumSamples()) * sizeof (float)) == 0;
    CHECK (same);
    CHECK (one.getMagnitude (0, one.getNumSamples()) > 0.1f);
}

/*  The host's two threads for real. Everything the message thread may do is done while the audio
    thread plays, and the synths themselves say whether one was touched while it ran. */
TEST_CASE ("threads: no copy is ever touched while it plays")
{
    Host host;
    host.load();
    host.plugin.forceSeveralCores (true);       // more threads, more chances to be wrong
    std::atomic<bool> stop { false };
    std::atomic<int> blocks { 0 };

    std::thread audioThread ([&]
    {
        juce::AudioBuffer<float> audio (16, block);
        juce::Random random { 11 };

        while (! stop)
        {
            juce::MidiBuffer midi;
            if (random.nextInt (3) == 0) midi.addEvent (on (40 + random.nextInt (40)), random.nextInt (block));
            if (random.nextInt (3) == 0) midi.addEvent (off (40 + random.nextInt (40)), random.nextInt (block));
            host.plugin.processBlock (audio, midi);
            ++blocks;

            // Now and then the host stops for longer than the rack waits.
            if (random.nextInt (3000) == 0) juce::Thread::sleep (300);
        }
    });

    juce::Random random { 12 };
    const auto end = juce::Time::getMillisecondCounter() + 6000;
    int done = 0;

    while (juce::Time::getMillisecondCounter() < end)
    {
        switch (random.nextInt (14))
        {
            case 0: host.plugin.rack().syncAll(); break;
            case 1: host.plugin.setSlotCount (1 + random.nextInt (16)); break;
            case 2: host.plugin.rack().load (testSynth()); break;
            case 3: { juce::MemoryBlock saved; host.plugin.getStateInformation (saved); break; }
            case 5: if (host.plugin.rack().master() != nullptr) host.master().loadPreset (random.nextInt (5)); break;
            case 6: if (host.plugin.rack().master() != nullptr) host.master().turnBrightness (random.nextFloat()); break;
            case 7: host.plugin.rack().setEditing (random.nextInt (4) != 0); break;
            case 4: if (random.nextInt (4) == 0) host.plugin.rack().unload(); break;
            default: for (int i = 0; i < 10; ++i) { host.plugin.rack().tick(); juce::Thread::sleep (2); } break;
        }
        ++done;
    }

    stop = true;
    audioThread.join();
    CHECK (TestSynth::overlaps == 0);
    CHECK (blocks > 1000);
    CHECK (done > 50);

    // And it still works.
    host.plugin.setSlotCount (8);
    host.load();
    host.set (id::layout, 2.0f);
    host.run (0.05, { juce::MidiMessage::allNotesOff (1) });
    host.run (1.0);
    host.run (0.05, { on (60) });
    host.run (0.3);
    int playing = 0;
    for (int slot = 0; slot < 16; ++slot) playing += host.plays (slot, 60) ? 1 : 0;
    CHECK (playing == 1);
}
