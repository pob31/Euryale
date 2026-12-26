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

/*  euryale_play <synth.vst3> [--slots N] [--notes 48,52,55,60] [--write file.wav] [--save state]
                 [--picture file.png] [--exact] [--minutes N]

    A host without a DAW, for the whole plugin with a real synth: scans the file through the
    scanner, loads it, and from a thread of its own plays the notes one after the other in real
    time, holds them, copies the master's state to all ("Sync all"), and plays them again; then
    once more, turning the master's volume down during the chord, which every copy must follow.
    Says what arrived on each channel, and fails when a note is missing, is where it should not
    be, or did not follow.

    --save writes the plugin's state, as a session would hold it; --picture its window, during
    the chord.
    --minutes plays at random for that long instead, in blocks of 128 at a sound card's pace, and
    counts the blocks that would have been dropouts. With --write, the file gets every block's
    time in milliseconds, as 32-bit floats.
    --exact also checks each channel's place and pitch: for the test synth, which plays what it is told. */

#include <plugin/PluginProcessor.h>

#include <engine/Memory.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <iostream>
#include <thread>
#include <vector>

bool makeThisAnAudioThread (double periodMs);      // RealTime.cpp

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 256;

    /** How long the chord is held after its last note, in quarters of a second. */
    constexpr int holdQuarters = 9;

    /** A sound card's: by the clock, so that a sleep that lasts too long is caught up with. */
    struct Pace
    {
        const double start = juce::Time::getMillisecondCounterHiRes();

        void waitFor (int samples) const
        {
            while (juce::Time::getMillisecondCounterHiRes() - start < 1000.0 * samples / rate)
                juce::Thread::sleep (1);
        }
    };

    juce::String decibels (float gain) { return gain < 1.0e-5f ? juce::String ("-") : juce::String (juce::Decibels::gainToDecibels (gain), 1); }

    double amount (const float* samples, int count, double frequency)
    {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < count; ++i)
        {
            const auto angle = juce::MathConstants<double>::twoPi * frequency * i / rate;
            re += static_cast<double> (samples[i]) * std::cos (angle);
            im += static_cast<double> (samples[i]) * std::sin (angle);
        }
        return 2.0 * std::hypot (re, im) / count;
    }

    /** Plays the notes a quarter of a second apart, holds them, lets them go. */
    juce::AudioBuffer<float> play (euryale::PluginProcessor& plugin, const std::vector<int>& notes, std::atomic<double>& slowest, std::array<int, 16>& placed)
    {
        const auto quarter = static_cast<int> (rate / 4) / block;
        const auto count = static_cast<int> (notes.size());
        const auto held = (count + holdQuarters) * quarter, total = held + 8 * quarter;
        juce::AudioBuffer<float> all (16, total * block), audio (16, block);
        const Pace pace;

        for (int b = 0; b < total; ++b)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            juce::MidiBuffer midi;
            if (b % quarter == 0 && b / quarter < count) midi.addEvent (juce::MidiMessage::noteOn (1, notes[static_cast<std::size_t> (b / quarter)], 0.8f), 0);
            if (b == held) for (const auto note : notes) midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);
            plugin.processBlock (audio, midi);
            if (b == held - quarter)
                for (int slot = 0; slot < 16; ++slot) placed[static_cast<std::size_t> (slot)] = plugin.pitchIn (slot);
            for (int channel = 0; channel < 16; ++channel) all.copyFrom (channel, b * block, audio, channel, 0, block);

            const auto took = juce::Time::getMillisecondCounterHiRes() - start;
            slowest = std::max (slowest.load(), took);
            pace.waitFor ((b + 1) * block);
        }

        return all;
    }

    /** The plugin says where each note is: all of them, and heard there. (Twice when an earlier
        one of the same pitch still rings.) Slots without
        a note are silent, or end the tail of an earlier one. In the exact form notes are also on
        slots `first`, `first` + 1 and so on, the layout being a plain sequence. */
    int check (const juce::AudioBuffer<float>& audio, const std::vector<int>& notes, const std::array<int, 16>& placed, int first, int slots, bool exact)
    {
        const auto quarter = static_cast<int> (rate / 4) / block * block;
        const auto from = static_cast<int> (notes.size()) * quarter, length = 2 * quarter;
        int faults = 0;

        for (int channel = 0; channel < 16; ++channel)
        {
            const auto note = placed[static_cast<std::size_t> (channel)];
            int expected = -1;
            for (int i = 0; i < static_cast<int> (notes.size()); ++i)
                if ((first + i) % slots == channel) expected = notes[static_cast<std::size_t> (i)];

            const auto peak = audio.getMagnitude (channel, from, length);
            const auto rms = audio.getRMSLevel (channel, from, length);
            auto good = note >= 0 ? peak > 1.0e-3f : peak < 1.0e-3f;
            if (exact) good = good && note == expected && (note >= 0 || peak <= 0.0f);
            if (channel >= slots) good = good && peak <= 0.0f;
            juce::String heard;

            if (note >= 0)
            {
                // Which semitone is the strongest, from an octave below to an octave above.
                int strongest = 0;
                double most = 0.0;
                for (int pitch = note - 12; pitch <= note + 12; ++pitch)
                    if (const auto a = amount (audio.getReadPointer (channel, from), length, 440.0 * std::exp2 ((pitch - 69) / 12.0)); a > most) { most = a; strongest = pitch; }
                heard = ", strongest near " + juce::MidiMessage::getMidiNoteName (strongest, true, true, 3);
                if (exact && strongest != note) good = false;
            }

            if (note >= 0 || ! good)
                std::cout << "  channel " << channel + 1 << ": " << (note >= 0 ? juce::MidiMessage::getMidiNoteName (note, true, true, 3) + " expected" : juce::String ("silence expected"))
                          << ", peak " << decibels (peak) << " dB, rms " << decibels (rms) << " dB" << heard << (good ? "" : "   <-- WRONG") << std::endl;
            faults += good ? 0 : 1;
        }

        for (const auto note : notes)
            if (const auto times = std::count (placed.begin(), placed.end(), note); times < 1 || (exact && times > 1))
            {
                std::cout << "  " << juce::MidiMessage::getMidiNoteName (note, true, true, 3) << " is in " << times << " slots   <-- WRONG" << std::endl;
                ++faults;
            }

        return faults;
    }

    /** What an hour of playing comes to. */
    struct Endurance
    {
        std::atomic<int> blocks { 0 }, late { 0 }, notes { 0 }, longest { 0 };     // the longest in microseconds
        std::atomic<bool> stuck { false }, over { false }, priority { false };

        // Read when it is over: microseconds, by tens, and by how many slots sounded.
        std::array<int, 2000> times {};
        std::array<double, 17> sums {};
        std::array<int, 17> counts {};
        std::vector<float> each;            // every block's, when asked for

        /** The time below which this share of the blocks stayed, in milliseconds. */
        double percentile (double share) const
        {
            auto left = static_cast<int> (share * blocks);
            for (std::size_t i = 0; i < times.size(); ++i)
                if ((left -= times[i]) <= 0) return static_cast<double> (i + 1) / 100.0;
            return 20.0;
        }
    };

    /*  Plays at random, chords and overlaps with the pedal now and then, in blocks of 128 at the
        pace of a sound card, and counts the blocks that took longer than they last: each would
        have been a dropout. At the end everything is let go and must fall silent. */
    void endure (euryale::PluginProcessor& plugin, int minutes, Endurance& result, const std::atomic<bool>& closing)
    {
        constexpr int samples = 128;
        const auto lasts = samples / rate;
        juce::AudioBuffer<float> audio (16, samples);
        juce::Random random { 2026 };
        std::vector<int> held;
        const auto start = juce::Time::getMillisecondCounterHiRes() / 1000.0;
        const auto total = static_cast<int> (minutes * 60 / lasts);
        result.priority = makeThisAnAudioThread (1000.0 * lasts);

        for (int b = 0; b < total && ! closing; ++b)
        {
            juce::MidiBuffer midi;

            if (random.nextInt (90) == 0 && held.size() < 12)
            {
                held.push_back (36 + random.nextInt (49));
                midi.addEvent (juce::MidiMessage::noteOn (1, held.back(), 0.3f + 0.6f * random.nextFloat()), random.nextInt (samples));
                ++result.notes;
            }

            if (! held.empty() && random.nextInt (100) == 0)
            {
                const auto which = random.nextInt (static_cast<int> (held.size()));
                midi.addEvent (juce::MidiMessage::noteOff (1, held[static_cast<std::size_t> (which)]), random.nextInt (samples));
                held.erase (held.begin() + which);
            }

            if (random.nextInt (3000) == 0) midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, random.nextBool() ? 127 : 0), 0);
            if (random.nextInt (400) == 0)  midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, random.nextInt (128)), 0);

            const auto began = juce::Time::getHighResolutionTicks();
            plugin.processBlock (audio, midi);
            const auto took = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - began);
            ++result.blocks;
            if (took > lasts) ++result.late;
            result.longest = std::max (result.longest.load(), static_cast<int> (took * 1.0e6));
            ++result.times[static_cast<std::size_t> (juce::jlimit (0, 1999, static_cast<int> (took * 1.0e5)))];
            std::size_t sounding = 0;
            for (int slot = 0; slot < 16; ++slot) if (plugin.pitchIn (slot) >= 0) ++sounding;
            result.sums[sounding] += took * 1000.0;
            ++result.counts[sounding];
            if (! result.each.empty()) result.each[static_cast<std::size_t> (b)] = static_cast<float> (took * 1000.0);

            // No faster than the sound would play.
            while (juce::Time::getMillisecondCounterHiRes() / 1000.0 < start + b * lasts)
                juce::Thread::sleep (1);
        }

        juce::MidiBuffer letGo;
        letGo.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 0);
        for (const auto note : held) letGo.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        plugin.processBlock (audio, letGo);

        for (int b = 0; b < static_cast<int> (30.0 / lasts) && ! closing; ++b)
        {
            juce::MidiBuffer none;
            plugin.processBlock (audio, none);
        }

        for (int slot = 0; slot < 16; ++slot)
            if (plugin.pitchIn (slot) >= 0) result.stuck = true;

        result.over = true;
    }

    void write (const juce::File& file, const juce::AudioBuffer<float>& audio)
    {
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        juce::WavAudioFormat format;
        if (stream != nullptr)
            if (const auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (audio.getNumChannels()).withBitsPerSample (24)))
                writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }
}

/*  The whole session: a small sequence of steps, each waiting for something, on a timer. */
struct Session final : private juce::Timer
{
    Session (juce::File synthFile, int slotsWanted, std::vector<int> notesToPlay, juce::File output, bool isExact, juce::File stateFile, juce::File pictureFile, int minutesToPlay)
        : plugin (euryale::Variant::wide), file (std::move (synthFile)), slots (slotsWanted), notes (std::move (notesToPlay)), wav (std::move (output)), exact (isExact), saved (std::move (stateFile)), picture (std::move (pictureFile)), minutes (minutesToPlay),
          list (temporary.getFile(), euryale::SynthList::defaultScanner())
    {
        plugin.prepareToPlay (rate, minutes > 0 ? 128 : block);
        plugin.setSlotCount (slots);
        host = std::thread ([this]
        {
            runHost();
        });

        list.inspect (file, [this] (std::optional<juce::PluginDescription> synth, const juce::String& problem)
        {
            if (! synth.has_value()) { std::cout << "SCAN: " << problem << std::endl; finish (1); return; }
            std::cout << "scanned: " << synth->name << " " << synth->version << ", " << synth->manufacturerName << std::endl;
            began = juce::Time::getMillisecondCounter();
            plugin.rack().load ({ *synth, {} });
            step = 1;
        });

        startTimer (20);
    }

    ~Session() override { closing = true; if (host.joinable()) host.join(); }

    int result = 1;
    bool finished = false;

private:
    void timerCallback() override
    {
        if (step != 8 && juce::Time::getMillisecondCounter() - started > 110000) { std::cout << "TOO LONG, at step " << step << ": " << plugin.rack().status() << std::endl; finish (1); return; }

        if (step == 1 && ! plugin.rack().isBusy())
        {
            if (plugin.rack().master() == nullptr) { std::cout << "LOAD: " << plugin.rack().status() << std::endl; finish (1); return; }
            std::cout << plugin.rack().status() << " after " << juce::Time::getMillisecondCounter() - began << " ms, latency " << plugin.getLatencySamples() << " samples" << std::endl;
            began = juce::Time::getMillisecondCounter();
            step = 2;
        }
        else if (step == 2 && juce::Time::getMillisecondCounter() - began > 2500)      // a preset may still be loading behind
        {
            if (picture != juce::File()) editor.reset (plugin.createEditorAndMakeActive());
            if (minutes > 0)
            {
                std::cout << "playing for " << minutes << " minutes, " << juce::roundToInt (euryale::processMemoryMB()) << " MB" << std::endl;
                if (wav != juce::File()) endurance.each.resize (static_cast<std::size_t> (minutes) * 22500);
                toEndure = true;
                began = juce::Time::getMillisecondCounter();
                step = 8;
                return;
            }

            toPlay = true;
            step = 3;
        }
        else if (step == 3 && editor != nullptr && juce::Time::getMillisecondCounter() - began > 4300)
        {
            // While the chord is held, with a test tone in the last output.
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
            picture.deleteFile();
            if (const auto stream = picture.createOutputStream()) juce::PNGImageFormat().writeImageToStream (image, *stream);
            editor.reset();
        }
        else if (step == 3 && ! toPlay)
        {
            std::cout << "first time:" << std::endl;
            faults += check (taken, notes, placed, 0, slots, exact);
            if (wav != juce::File()) write (wav, taken);
            began = juce::Time::getMillisecondCounter();
            plugin.rack().syncAll();
            step = 4;
        }
        else if (step == 4 && ! plugin.rack().isBusy())
        {
            std::cout << "synced in " << juce::Time::getMillisecondCounter() - began << " ms" << std::endl;
            toPlay = true;
            step = 5;
        }
        else if (step == 5 && ! toPlay)
        {
            std::cout << "after Sync all:" << std::endl;
            faults += check (taken, notes, placed, static_cast<int> (notes.size()) % slots, slots, exact);

            if (saved != juce::File())
            {
                juce::MemoryBlock state;
                plugin.getStateInformation (state);
                saved.replaceWithData (state.getData(), state.getSize());
            }

            if (volume = findVolume(); volume != nullptr)
            {
                plugin.rack().setEditing (true);
                began = juce::Time::getMillisecondCounter();
                toPlay = true;
                step = 6;
                return;
            }

            std::cout << "no volume parameter found: following not tried" << std::endl;
            step = 7;
        }
        else if (step == 6 && ! turned && juce::Time::getMillisecondCounter() - began > static_cast<juce::uint32> (250 * notes.size() + 500))
        {
            // By hand, as far as the synth can tell, and while the chord is held.
            std::cout << "turning \"" << volume->getName (40) << "\" down from " << volume->getCurrentValueAsText();
            volume->setValueNotifyingHost (0.0f);       // all the way: some presets swell by themselves
            std::cout << " to " << volume->getCurrentValueAsText() << std::endl;
            turned = true;
        }
        else if (step == 6 && ! toPlay)
        {
            const auto quarter = static_cast<int> (rate / 4);
            const auto before = static_cast<int> (notes.size()) * quarter + quarter / 2, after = before + (holdQuarters - 2) * quarter;     // reverbs have died away

            for (int slot = 0; slot < 16; ++slot)
                if (placed[static_cast<std::size_t> (slot)] >= 0 && taken.getRMSLevel (slot, before, quarter) > 1.0e-3f)
                {
                    const auto change = juce::Decibels::gainToDecibels (taken.getRMSLevel (slot, after, quarter) / taken.getRMSLevel (slot, before, quarter), -200.0f);
                    const auto good = change < -20.0f;
                    std::cout << "  channel " << slot + 1 << ": " << juce::String (change, 1) << " dB" << (good ? "" : "   <-- WRONG") << std::endl;
                    faults += good ? 0 : 1;
                }

            step = 7;
        }
        else if (step == 8 && (endurance.over || juce::Time::getMillisecondCounter() - began > 600000))
        {
            began = juce::Time::getMillisecondCounter();
            std::cout << juce::Time::getCurrentTime().toString (false, true) << "  " << endurance.notes << " notes, " << endurance.blocks << " blocks, " << endurance.late
                      << " late, the longest " << juce::String (endurance.longest / 1000.0, 2) << " ms of 2.67, " << juce::roundToInt (euryale::processMemoryMB()) << " MB" << std::endl;

            if (endurance.over)
            {
                std::cout << "a DAW's priority: " << (endurance.priority ? "yes" : "NO") << "; half the blocks took under " << juce::String (endurance.percentile (0.5), 2)
                          << " ms, 99 % under " << juce::String (endurance.percentile (0.99), 2) << ", 99.9 % under " << juce::String (endurance.percentile (0.999), 2) << std::endl;
                if (! endurance.each.empty()) wav.replaceWithData (endurance.each.data(), endurance.each.size() * sizeof (float));
                std::cout << "by slots sounding:";
                for (std::size_t i = 0; i < endurance.counts.size(); ++i)
                    if (endurance.counts[i] > 0) std::cout << "  " << i << ": " << juce::String (endurance.sums[i] / endurance.counts[i], 2);
                std::cout << " ms" << std::endl;
                std::cout << (endurance.stuck ? "a note never ended   <-- WRONG" : "every note ended") << std::endl;
                std::cout << (endurance.stuck || endurance.late > 0 ? "FAIL" : "PASS") << std::endl;
                finish (endurance.stuck || endurance.late > 0 ? 1 : 0);
            }
        }
        else if (step == 7)
        {
            std::cout << "slowest block " << juce::String (slowest.load(), 2) << " ms of " << juce::String (1000.0 * block / rate, 2) << std::endl;
            std::cout << (faults == 0 ? "PASS" : "FAIL") << std::endl;
            finish (faults == 0 ? 0 : 1);
        }
    }

    /** The master's overall level, by whatever name. */
    juce::AudioProcessorParameter* findVolume()
    {
        for (const auto* name : { "Global Volume", "Preset Level", "Master Volume", "Volume", "Level" })
            for (auto* parameter : plugin.rack().master()->getParameters())
                if (parameter->getName (64).equalsIgnoreCase (name))
                    return parameter;

        return nullptr;
    }

    void finish (int code)
    {
        stopTimer();
        result = code;
        finished = true;
    }

    void runHost()
    {
        juce::AudioBuffer<float> audio (16, block);

        while (! closing)
        {
            if (toEndure)
            {
                endure (plugin, minutes, endurance, closing);
                toEndure = false;
                continue;
            }

            if (toPlay)
            {
                taken = play (plugin, notes, slowest, placed);
                toPlay = false;
                continue;
            }

            juce::MidiBuffer midi;
            plugin.processBlock (audio, midi);
            juce::Thread::sleep (static_cast<int> (1000.0 * block / rate));
        }
    }

    juce::TemporaryFile temporary { ".xml" };
    euryale::PluginProcessor plugin;
    const juce::File file;
    const int slots;
    const std::vector<int> notes;
    const juce::File wav;
    const bool exact;
    const juce::File saved, picture;
    const int minutes;
    euryale::SynthList list;

    std::thread host;
    std::atomic<bool> closing { false }, toPlay { false }, toEndure { false };
    Endurance endurance;
    std::atomic<double> slowest { 0.0 };
    juce::AudioBuffer<float> taken;
    std::array<int, 16> placed {};
    std::unique_ptr<juce::AudioProcessorEditor> editor;

    int step = 0, faults = 0;
    juce::AudioProcessorParameter* volume = nullptr;
    bool turned = false;
    const juce::uint32 started = juce::Time::getMillisecondCounter();
    juce::uint32 began = 0;
};

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juce;
    juce::File synth, wav, save, picture;
    int slots = 8, minutes = 0;
    bool exact = false;
    std::vector<int> notes { 48, 52, 55, 60, 64 };
    const auto here = juce::File::getCurrentWorkingDirectory();

    for (int i = 1; i < argc; ++i)
    {
        const auto argument = juce::String::fromUTF8 (argv[i]);
        const auto next = i + 1 < argc ? juce::String::fromUTF8 (argv[i + 1]) : juce::String();
        if (argument == "--slots")      { slots = juce::jlimit (1, 16, next.getIntValue()); ++i; }
        else if (argument == "--write") { wav = here.getChildFile (next); ++i; }
        else if (argument == "--save") { save = here.getChildFile (next); ++i; }
        else if (argument == "--minutes") { minutes = next.getIntValue(); ++i; }
        else if (argument == "--picture") { picture = here.getChildFile (next); ++i; }
        else if (argument == "--exact") exact = true;
        else if (argument == "--notes") { notes.clear(); for (const auto& n : juce::StringArray::fromTokens (next, ",", "")) notes.push_back (n.getIntValue()); ++i; }
        else                            synth = here.getChildFile (argument);
    }

    if (synth == juce::File())
    {
        std::cout << "usage: euryale_play <synth.vst3> [--slots N] [--notes 48,52,...] [--write file.wav] [--save state] [--picture file.png] [--exact] [--minutes N]" << std::endl;
        return 2;
    }

    Session session (synth, slots, notes, wav, exact, save, picture, minutes);

    // A moment at a time: on macOS the endless loop returns at once in a console program.
    while (! session.finished)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);

    return session.result;
}
