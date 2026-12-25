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

/*  Spike 1.1, throwaway: a console host that loads one synth N times and answers the plan's
    questions about copying it.

        euryale-clone <plugin.vst3> sound [--copies N] [--patch file.fxp]... [--seed N]
        euryale-clone <plugin.vst3> cost  [--copies N] [--patch file.fxp]
        euryale-clone <plugin.vst3> mpe
        euryale-clone <plugin.vst3> state
        euryale-clone <plugin.vst3> watch

    sound   does every copy sound like the master after a state copy? For each preset: the
            master takes it, the copies are compared before the copy (they must differ, or the
            comparison proves nothing) and after it (they must not).
    cost    time to load and to copy, memory, and CPU with every copy holding a note.
    mpe     is the MPE setting part of the state?
    state   what the saved state holds.
    watch   opens the master's window for a person to click in, prints what it reports, and
            compares two copies with it after each change.

    Presets are Surge XT .fxp files, or, with none given, forty parameters nudged
    at random. Large random jumps leave a synth that does not sound like itself twice.

    HOW SOUNDS ARE COMPARED. Free-running oscillators rule out comparing samples, so each
    render becomes levels in 24 bands, and the distance between two is the RMS difference in
    dB over the bands that matter. The master is rendered several times against itself first:
    that spread is what "the same" means for this synth and preset. */

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <numeric>
#include <vector>

#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
 #include <psapi.h>
#elif JUCE_MAC
 #include <mach/mach.h>
#endif

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 128;

    using Instance = std::unique_ptr<juce::AudioPluginInstance>;
    using Clock = std::chrono::steady_clock;

    double msSince (Clock::time_point start)
    {
        return std::chrono::duration<double, std::milli> (Clock::now() - start).count();
    }

    double memoryMB()
    {
       #if JUCE_WINDOWS
        PROCESS_MEMORY_COUNTERS_EX info {};
        GetProcessMemoryInfo (GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&info), sizeof (info));
        return static_cast<double> (info.PrivateUsage) / 1048576.0;
       #elif JUCE_MAC
        task_vm_info_data_t info {};
        mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
        task_info (mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t> (&info), &count);
        return static_cast<double> (info.phys_footprint) / 1048576.0;
       #else
        const auto pages = juce::StringArray::fromTokens (juce::File ("/proc/self/statm").loadFileAsString(), " ", "");
        return pages[1].getDoubleValue() * 4096.0 / 1048576.0;
       #endif
    }

    /** Lets the plugin's own timers and messages run, as they would in a DAW. */
    void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    //==============================================================================
    struct Host
    {
        juce::AudioPluginFormatManager formats;
        juce::PluginDescription description;

        bool find (const juce::String& path)
        {
            formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
            juce::OwnedArray<juce::PluginDescription> found;
            formats.getFormat (0)->findAllTypesForFile (found, path);

            for (const auto* candidate : found)
                if (candidate->isInstrument) { description = *candidate; return true; }

            return false;
        }

        Instance load()
        {
            juce::String error;
            auto instance = formats.createPluginInstance (description, rate, block, error);

            if (instance == nullptr) { std::cout << "LOAD FAILED: " << error << std::endl; std::exit (1); }

            // Main output stereo, everything else off, as Euryale will ask.
            auto layout = instance->getBusesLayout();
            for (auto& bus : layout.inputBuses)  bus = juce::AudioChannelSet::disabled();
            for (int i = 0; i < layout.outputBuses.size(); ++i)
                layout.outputBuses.getReference (i) = i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
            if (! instance->setBusesLayout (layout))
                std::cout << "note: it refused stereo out with its other buses off" << std::endl;

            instance->prepareToPlay (rate, block);
            return instance;
        }
    };

    //==============================================================================
    /** Runs `seconds` of audio, with `midi` at its start, and returns the mono sum. */
    std::vector<float> run (juce::AudioPluginInstance& instance, double seconds, juce::MidiBuffer midi = {})
    {
        const auto channels = std::max (2, std::max (instance.getTotalNumInputChannels(), instance.getTotalNumOutputChannels()));
        juce::AudioBuffer<float> audio { channels, block };
        std::vector<float> mono;
        const auto blocks = static_cast<int> (seconds * rate / block);
        mono.reserve (static_cast<std::size_t> (blocks * block));

        for (int b = 0; b < blocks; ++b)
        {
            audio.clear();
            instance.processBlock (audio, midi);
            midi.clear();
            for (int i = 0; i < block; ++i)
                mono.push_back (0.5f * (audio.getSample (0, i) + audio.getSample (1, i)));
        }

        return mono;
    }

    float peakOf (const std::vector<float>& audio)
    {
        float peak = 0.0f;
        for (const auto sample : audio) peak = std::max (peak, std::abs (sample));
        return peak;
    }

    juce::String dB (float gain) { return gain <= 0.0f ? "silence" : juce::String (juce::Decibels::gainToDecibels (gain, -200.0f), 1) + " dB"; }

    constexpr int bandCount = 24;
    using Bands = std::array<double, bandCount>;

    Bands bandsOf (const std::vector<float>& audio)
    {
        constexpr int order = 12, size = 1 << order;
        juce::dsp::FFT fft { order };
        juce::dsp::WindowingFunction<float> window { static_cast<std::size_t> (size), juce::dsp::WindowingFunction<float>::hann };
        std::vector<float> work (static_cast<std::size_t> (2 * size));
        Bands power {};

        for (std::size_t start = 0; start + size <= audio.size(); start += size / 2)
        {
            std::fill (work.begin(), work.end(), 0.0f);
            std::copy_n (audio.begin() + static_cast<std::ptrdiff_t> (start), size, work.begin());
            window.multiplyWithWindowingTable (work.data(), size);
            fft.performFrequencyOnlyForwardTransform (work.data(), true);

            for (int bin = 1; bin < size / 2; ++bin)
            {
                const auto frequency = bin * rate / size;
                const auto band = static_cast<int> (std::floor (bandCount * std::log (frequency / 40.0) / std::log (16000.0 / 40.0)));
                if (band >= 0 && band < bandCount)
                    power[static_cast<std::size_t> (band)] += static_cast<double> (work[static_cast<std::size_t> (bin)]) * static_cast<double> (work[static_cast<std::size_t> (bin)]);
            }
        }

        for (auto& p : power) p = 10.0 * std::log10 (p + 1.0e-12);
        return power;
    }

    /** RMS difference in dB, over the bands within 50 dB of the louder render's peak. */
    double distance (const Bands& a, const Bands& b)
    {
        const auto loudest = std::max (*std::max_element (a.begin(), a.end()), *std::max_element (b.begin(), b.end()));
        const auto floor = loudest - 50.0;
        double sum = 0.0;
        int used = 0;

        for (std::size_t i = 0; i < a.size(); ++i)
            if (std::max (a[i], b[i]) > floor)
            {
                const auto d = std::max (a[i], floor) - std::max (b[i], floor);
                sum += d * d;
                ++used;
            }

        return used == 0 ? 0.0 : std::sqrt (sum / used);
    }

    /** One note, a second and a half held and half a second released, from a quiet synth. */
    Bands play (juce::AudioPluginInstance& instance)
    {
        run (instance, 0.05, juce::MidiBuffer { juce::MidiMessage::allSoundOff (1) });
        auto audio = run (instance, 1.5, juce::MidiBuffer { juce::MidiMessage::noteOn (1, 60, 0.8f) });
        const auto released = run (instance, 0.5, juce::MidiBuffer { juce::MidiMessage::noteOff (1, 60) });
        audio.insert (audio.end(), released.begin(), released.end());

        // Out of the way of the next render.
        for (int i = 0; i < 40 && peakOf (run (instance, 0.1)) > 1.0e-4f; ++i) {}
        return bandsOf (audio);
    }

    //==============================================================================
    juce::MemoryBlock stateOf (juce::AudioPluginInstance& instance)
    {
        juce::MemoryBlock state;
        instance.getStateInformation (state);
        return state;
    }

    void give (juce::AudioPluginInstance& instance, const juce::MemoryBlock& state)
    {
        instance.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    }

    /** Waits until a synth that loads its preset in the background has done so: its state has
        the size of the one it was given (or, given none, has stopped changing for a second
        and a half). Returns the milliseconds that took, or -1 at the limit. */
    double settle (juce::AudioPluginInstance& instance, std::size_t expected = 0, bool withAudio = true, double limit = 10000.0)
    {
        const auto start = Clock::now();
        auto changed = start;
        std::size_t size = 0;

        while (msSince (start) < limit)
        {
            const auto now = stateOf (instance).getSize();
            if (now != size) { size = now; changed = Clock::now(); }

            // Within a hundredth: some synths write a date or a counter into their state.
            if (expected != 0 && std::abs (static_cast<double> (now) / static_cast<double> (expected) - 1.0) < 0.01)
                return msSince (start);
            if (expected == 0 && msSince (changed) > 1500.0 && msSince (start) > 2500.0)
                return std::chrono::duration<double, std::milli> (changed - start).count();

            pump (10);
            if (withAudio) run (instance, 0.01);        // some synths take a state only while processing
        }

        return -1.0;
    }

    /** A Surge XT patch file as the state its VST3 expects: the .fxp's chunk, after its
        60-byte header, is what the plugin saves. */
    juce::MemoryBlock stateFromFxp (const juce::File& file)
    {
        juce::MemoryBlock raw, state;
        file.loadFileAsData (raw);
        jassert (raw.getSize() > 60);
        const juce::MemoryBlock chunk { static_cast<const char*> (raw.getData()) + 60, raw.getSize() - 60 };
        juce::XmlElement xml ("VST3PluginState");
        xml.createNewChildElement ("IComponent")->addTextElement (chunk.toBase64Encoding());
        juce::AudioProcessor::copyXmlToBinary (xml, state);
        return state;
    }

    void applyPreset (juce::AudioPluginInstance& master, const juce::File& patch, int seed)
    {
        if (patch != juce::File())
            give (master, stateFromFxp (patch));
        else
        {
            juce::Random random { seed };
            int changed = 0;
            for (auto* parameter : master.getParameters())
                if (parameter->isAutomatable() && ! parameter->getName (64).containsIgnoreCase ("MIDI CC") && random.nextInt (20) == 0 && ++changed <= 40)
                    parameter->setValue (juce::jlimit (0.0f, 1.0f, parameter->getValue() + (random.nextBool() ? 0.2f : -0.2f)));
        }

        run (master, 0.3);
        settle (master);
    }

    /** The parameters on which a copy still differs from its master. */
    juce::String differences (juce::AudioPluginInstance& master, juce::AudioPluginInstance& copy)
    {
        int count = 0;
        juce::StringArray names;
        for (int i = 0; i < master.getParameters().size(); ++i)
        {
            auto *a = master.getParameters()[i], *b = copy.getParameters()[i];
            if (a->getName (64).containsIgnoreCase ("MIDI CC") || std::abs (a->getValue() - b->getValue()) < 0.005f) continue;
            if (++count <= 6) names.add (a->getName (40) + " " + a->getCurrentValueAsText() + "/" + b->getCurrentValueAsText());
        }
        return juce::String (count) + (count > 0 ? " parameters differ: " + names.joinIntoString ("; ") : juce::String (" parameters differ"));
    }

    //==============================================================================
    int sound (Host& host, int copies, const juce::StringArray& patches, int firstSeed)
    {
        auto master = host.load();
        std::vector<Instance> others;
        for (int i = 1; i < copies; ++i) others.push_back (host.load());
        for (auto& copy : others) settle (*copy);

        const auto rounds = patches.isEmpty() ? 4 : patches.size();
        int failures = 0;
        std::cout << "preset | master against itself | copies before | copies after | noise after the copy | verdict" << std::endl;

        for (int round = 0; round < rounds; ++round)
        {
            const juce::File patch { patches.isEmpty() ? juce::String() : patches[round] };
            applyPreset (*master, patch, firstSeed + round);

            std::vector<Bands> own;
            for (int i = 0; i < 5; ++i) own.push_back (play (*master));

            double itself = 0.0;
            for (std::size_t i = 0; i < own.size(); ++i)
                for (std::size_t j = i + 1; j < own.size(); ++j)
                    itself = std::max (itself, distance (own[i], own[j]));

            const auto nearest = [&own] (const Bands& bands)
            {
                double best = 1.0e9;
                for (const auto& o : own) best = std::min (best, distance (o, bands));
                return best;
            };

            double before = 1.0e9, after = 0.0;
            for (auto& copy : others) before = std::min (before, nearest (play (*copy)));

            const auto state = stateOf (*master);
            float noise = 0.0f;

            for (auto& copy : others) give (*copy, state);
            for (auto& copy : others)
                if (settle (*copy, state.getSize()) < 0.0) std::cout << "note: a copy's state never reached the master's size" << std::endl;
            pump (300);

            juce::StringArray each;
            for (auto& copy : others)
            {
                noise = std::max (noise, peakOf (run (*copy, 0.5)));
                const auto d = nearest (play (*copy));
                each.add (juce::String (d, 1));
                after = std::max (after, d);
            }

            const auto silent = *std::max_element (own[0].begin(), own[0].end()) < -60.0;
            const auto limit = std::max (1.0, 1.5 * itself);
            const auto same = after <= limit;
            const auto telling = before > limit;
            if (! same) ++failures;

            std::cout << (patches.isEmpty() ? "nudge " + juce::String (round + 1) : patch.getFileNameWithoutExtension())
                      << " | " << juce::String (itself, 2) << " dB | " << juce::String (before, 2) << " dB | " << juce::String (after, 2) << " dB | "
                      << dB (noise) << " | " << (silent ? "silent preset, proves nothing" : ! same ? "DIFFERENT" : telling ? "same" : "same, but it was before too") << std::endl;
            if (! same)
                std::cout << "  each copy: " << each.joinIntoString (" ") << " dB; loudest band of the master " << juce::String (*std::max_element (own[0].begin(), own[0].end()), 1)
                          << std::endl << "  " << differences (*master, *others[0]) << std::endl;
        }

        std::cout << "failures: " << failures << " of " << rounds << std::endl;
        return failures == 0 ? 0 : 1;
    }

    //==============================================================================
    int cost (Host& host, int copies, const juce::StringArray& patches)
    {
        const auto atStart = memoryMB();
        std::vector<Instance> all;
        std::vector<double> loads, gives;
        const auto loading = Clock::now();

        for (int i = 0; i < copies; ++i)
        {
            const auto start = Clock::now();
            all.push_back (host.load());
            loads.push_back (msSince (start));
            if (i == 0) std::cout << "memory, first copy: " << juce::String (juce::roundToInt (memoryMB() - atStart)) << " MB" << std::endl;
        }

        const auto loaded = msSince (loading);
        std::cout << "ready: the first copy's state stopped changing " << juce::roundToInt (settle (*all[0])) << " ms after the last load" << std::endl;
        for (auto& instance : all) settle (*instance);
        if (! patches.isEmpty()) applyPreset (*all[0], juce::File (patches[0]), 0);

        const auto getting = Clock::now();
        const auto state = stateOf (*all[0]);
        const auto got = msSince (getting);

        for (std::size_t i = 1; i < all.size(); ++i)
        {
            const auto start = Clock::now();
            give (*all[i], state);
            gives.push_back (msSince (start));
        }

        if (all.size() > 1)
        {
            const auto quiet = settle (*all[1], state.getSize(), false, 3000.0);
            std::cout << "state: given to a copy that is not processing, it showed " << (quiet < 0.0 ? juce::String ("NOTHING in three seconds") : "after " + juce::String (juce::roundToInt (quiet)) + " ms") << std::endl;
        }

        double settled = 0.0;
        const auto settling = Clock::now();
        for (std::size_t i = 1; i < all.size(); ++i)
            if (settle (*all[i], state.getSize()) < 0.0) std::cout << "note: a copy's state never reached the master's size" << std::endl;
        settled = msSince (settling);
        pump (1000);
        std::cout << "parameters: " << all[0]->getParameters().size() << ", programs: " << all[0]->getNumPrograms()
                  << ", latency: " << all[0]->getLatencySamples() << " samples, state: " << juce::String (static_cast<int> (state.getSize() / 1024)) << " KB" << std::endl;
        std::cout << "load: first " << juce::String (juce::roundToInt (loads.front())) << " ms, others " << juce::String (loads.size() > 1 ? juce::roundToInt (*std::max_element (loads.begin() + 1, loads.end())) : 0)
                  << " ms at worst, all " << copies << " in " << juce::String (juce::roundToInt (loaded)) << " ms" << std::endl;
        std::cout << "state: read in " << juce::String (got, 1) << " ms, given in " << juce::String (gives.empty() ? 0.0 : *std::max_element (gives.begin(), gives.end()), 1)
                  << " ms at worst, all copies in " << juce::String (juce::roundToInt (std::accumulate (gives.begin(), gives.end(), 0.0))) << " ms" << std::endl;
        std::cout << "state: every copy showed the master's state " << juce::roundToInt (settled) << " ms after the last one was given" << std::endl;
        std::cout << "memory, all " << copies << ": " << juce::String (juce::roundToInt (memoryMB() - atStart)) << " MB" << std::endl;

        // CPU, on one thread at the audio priority a DAW would use.
        std::vector<juce::AudioBuffer<float>> audio;
        for (auto& instance : all)
            audio.emplace_back (std::max (2, instance->getTotalNumOutputChannels()), block);

        struct Meter final : public juce::Thread
        {
            Meter (std::vector<Instance>& i, std::vector<juce::AudioBuffer<float>>& a) : Thread ("audio"), instances (i), buffers (a) {}

            void measure (bool notes, double seconds)
            {
                withNotes = notes;
                blocks = static_cast<int> (seconds * rate / block);
                times.clear();
                times.reserve (static_cast<std::size_t> (blocks));
                startThread (Priority::highest);
                waitForThreadToExit (-1);
            }

            void run() override
            {
                juce::MidiBuffer midi;
                for (int b = 0; b < blocks; ++b)
                {
                    const auto start = Clock::now();
                    for (std::size_t i = 0; i < instances.size(); ++i)
                    {
                        midi.clear();
                        if (withNotes && b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 48 + static_cast<int> (i) * 2, 0.8f), 0);
                        buffers[i].clear();
                        instances[i]->processBlock (buffers[i], midi);
                    }
                    times.push_back (msSince (start));
                }
            }

            juce::String result()
            {
                const auto budget = 1000.0 * block / rate;
                const auto mean = std::accumulate (times.begin(), times.end(), 0.0) / static_cast<double> (times.size());
                std::sort (times.begin(), times.end());
                return juce::String (100.0 * mean / budget, 1) + " % of one core on average, "
                         + juce::String (100.0 * times[times.size() * 999 / 1000] / budget, 1) + " % for the slowest block in a thousand";
            }

            std::vector<Instance>& instances;
            std::vector<juce::AudioBuffer<float>>& buffers;
            std::vector<double> times;
            bool withNotes = false;
            int blocks = 0;
        };

        Meter meter { all, audio };
        meter.measure (false, 5.0);
        std::cout << "CPU, silent: " << meter.result() << std::endl;
        meter.measure (true, 10.0);
        std::cout << "CPU, a note on each: " << meter.result() << std::endl;
        return 0;
    }

    //==============================================================================
    /** Bends channel 2 while a note sounds on channel 3. In MPE the note does not move. */
    double effectOfAnotherChannelsBend (juce::AudioPluginInstance& instance)
    {
        const auto note = [&instance] (int bend)
        {
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::pitchWheel (2, bend), 0);
            midi.addEvent (juce::MidiMessage::noteOn (3, 60, 0.8f), 1);
            const auto audio = run (instance, 1.0, midi);
            juce::MidiBuffer off;
            off.addEvent (juce::MidiMessage::noteOff (3, 60), 0);
            off.addEvent (juce::MidiMessage::pitchWheel (2, 8192), 1);
            run (instance, 1.5, off);
            return bandsOf (audio);
        };

        // Less what the synth does by itself between two notes.
        const auto straight = note (8192), again = note (8192);
        return std::max (0.0, distance (straight, note (16383)) - distance (straight, again));
    }

    int mpe (Host& host)
    {
        auto master = host.load(), copy = host.load();
        settle (*master);
        settle (*copy);
        std::cout << "bend on another channel moves the note by (large: not MPE, small: MPE)" << std::endl;
        std::cout << "  master as loaded: " << juce::String (effectOfAnotherChannelsBend (*master), 2) << " dB" << std::endl;

        // The MPE configuration message: RPN 6 on channel 1, fifteen member channels.
        // One message per block. A VST3 host turns controllers into parameter changes, which
        // lose their order within a block: an RPN sent whole does not arrive as one.
        for (const auto metadata : juce::MPEMessages::setLowerZone (15, 48, 2))
            run (*master, 0.003, juce::MidiBuffer { metadata.getMessage() });
        pump (300);
        std::cout << "  master after the MPE message: " << juce::String (effectOfAnotherChannelsBend (*master), 2) << " dB" << std::endl;

        std::cout << "  copy before the state copy: " << juce::String (effectOfAnotherChannelsBend (*copy), 2) << " dB" << std::endl;
        const auto state = stateOf (*master);
        give (*copy, state);
        settle (*copy, state.getSize());
        pump (300);
        std::cout << "  copy after it: " << juce::String (effectOfAnotherChannelsBend (*copy), 2) << " dB" << std::endl;
        return 0;
    }

    //==============================================================================
    /** What the state holds, as loaded, after a parameter change, and with time passing. */
    int state (Host& host)
    {
        auto instance = host.load();

        const auto show = [&instance] (const juce::String& when)
        {
            const auto data = stateOf (*instance);
            const auto xml = juce::AudioProcessor::getXmlFromBinary (data.getData(), static_cast<int> (data.getSize()));
            std::cout << "== " << when << ": " << data.getSize() << " bytes, " << juce::roundToInt (memoryMB()) << " MB" << std::endl;

            if (xml != nullptr)
                for (const auto* child : xml->getChildIterator())
                {
                    juce::MemoryBlock inner;
                    inner.fromBase64Encoding (child->getAllSubText());
                    juce::String text;
                    for (std::size_t i = 0; i < std::min<std::size_t> (inner.getSize(), 700); ++i)
                        if (const auto c = inner[i]; c >= 32 && c < 127) text << juce::String::charToString (c);
                    std::cout << child->getTagName() << ", " << inner.getSize() << " bytes: " << text << std::endl;
                }
        };

        show ("as loaded");
        pump (5000);
        show ("five seconds later");
        int changed = 0;
        for (auto* parameter : instance->getParameters())
            if (parameter->isAutomatable() && ! parameter->getName (64).containsIgnoreCase ("MIDI CC") && ++changed <= 40)
            {
                if (changed <= 12) std::cout << parameter->getName (40) << " = " << parameter->getCurrentValueAsText() << std::endl;
                parameter->setValue (parameter->getValue() > 0.5f ? 0.2f : 0.8f);
            }
        run (*instance, 0.3);
        pump (1000);
        show ("after 40 parameter changes");
        return 0;
    }

    //==============================================================================
    juce::File watchLog;

    /** To the console, and to a file, so that nobody has to copy it. */
    void log (const juce::String& line)
    {
        std::cout << line << std::endl;
        watchLog.appendText (line + "\n");
    }

    /** Prints what the master reports, gathered into bursts. */
    struct Watcher final : public juce::AudioProcessorListener, private juce::Timer
    {
        explicit Watcher (juce::AudioPluginInstance& i) : instance (i) { instance.addListener (this); startTimer (100); }
        ~Watcher() override { instance.removeListener (this); }

        void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float) override
        {
            const juce::ScopedLock lock (guard);
            ++parameters;
            different.add (index);
            last = Clock::now();
        }

        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
        {
            const juce::ScopedLock lock (guard);
            juce::StringArray kinds;
            if (details.programChanged)           kinds.add ("program");
            if (details.parameterInfoChanged)     kinds.add ("parameter info");
            if (details.nonParameterStateChanged) kinds.add ("other state");
            if (details.latencyChanged)           kinds.add ("latency");
            const auto kind = kinds.joinIntoString (" + ");
            reports.set (kind, juce::String (reports[kind].getIntValue() + 1));
            last = Clock::now();
        }

        void timerCallback() override
        {
            const juce::ScopedLock lock (guard);
            if ((parameters == 0 && reports.size() == 0) || msSince (last) < 400.0) return;
            juce::StringArray counted;
            for (const auto& kind : reports.getAllKeys()) counted.add (kind + " x" + reports[kind]);
            log (juce::Time::getCurrentTime().toString (false, true) + "  " + juce::String (parameters) + " changes on " + juce::String (different.size())
                   + " parameters; reported: " + (counted.isEmpty() ? juce::String ("nothing else") : counted.joinIntoString (", ")));
            parameters = 0;
            different.clear();
            reports.clear();
            settled = true;
        }

        juce::AudioPluginInstance& instance;
        juce::CriticalSection guard;
        int parameters = 0;
        juce::SortedSet<int> different;
        juce::StringPairArray reports;
        Clock::time_point last;
        bool settled = false;       // message thread
    };

    int watch (Host& host, int copies)
    {
        watchLog = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("watch " + host.description.name + ".txt");
        log ("== " + host.description.name + " " + host.description.version + ", " + juce::Time::getCurrentTime().toString (true, true));
        std::cout << "loading; written to " << watchLog.getFullPathName() << std::endl;
        auto master = host.load();
        std::vector<Instance> others;
        for (int i = 1; i < copies; ++i) others.push_back (host.load());
        settle (*master);
        for (auto& copy : others) settle (*copy);
        Watcher watcher { *master };
        std::cout << "ready. After each change the copies are compared with the master; that takes a few seconds." << std::endl;

        struct Window final : public juce::DocumentWindow
        {
            explicit Window (juce::AudioProcessorEditor* editor) : DocumentWindow ("Euryale: change presets, turn knobs, then close", juce::Colours::black, closeButton)
            {
                setUsingNativeTitleBar (true);
                setContentOwned (editor, true);
                centreWithSize (getWidth(), getHeight());
                setVisible (true);
            }
            void closeButtonPressed() override { closed = true; }
            bool closed = false;
        };

        Window window { master->createEditorAndMakeActive() };

        // The synth needs its audio running, or some wait before loading a preset.
        struct Audio final : public juce::HighResolutionTimer
        {
            explicit Audio (juce::AudioPluginInstance& i) : instance (i) { resume(); }
            void resume() { startTimer (3); }
            ~Audio() override { stopTimer(); }
            void hiResTimerCallback() override { audio.clear(); midi.clear(); instance.processBlock (audio, midi); }
            juce::AudioPluginInstance& instance;
            juce::AudioBuffer<float> audio { 8, block };
            juce::MidiBuffer midi;
        } audio { *master };

        while (! window.closed)
        {
            pump (50);
            if (! watcher.settled) continue;

            audio.stopTimer();
            const auto first = play (*master), second = play (*master), third = play (*master);
            const auto itself = std::max ({ distance (first, second), distance (first, third), distance (second, third) });
            const auto nearest = [&] (const Bands& b) { return std::min ({ distance (first, b), distance (second, b), distance (third, b) }); };
            const auto state = stateOf (*master);
            double before = 1.0e9, after = 0.0, slowest = 0.0;

            for (auto& copy : others)
            {
                before = std::min (before, nearest (play (*copy)));
                give (*copy, state);
                slowest = std::max (slowest, settle (*copy, state.getSize()));
                pump (100);
                after = std::max (after, nearest (play (*copy)));
            }

            const auto telling = before > std::max (1.0, 1.5 * itself);
            log ("    master against itself " + juce::String (itself, 2) + " dB, copies before " + juce::String (before, 2) + " dB, after " + juce::String (after, 2)
                   + " dB, ready in " + juce::String (juce::roundToInt (slowest)) + " ms: "
                   + (after > std::max (1.0, 1.5 * itself) ? "DIFFERENT, " + differences (*master, *others[0]) : juce::String (telling ? "same" : "same, but it was before too")));
            watcher.settled = false;
            audio.resume();
        }

        return 0;
    }
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juce;
    juce::StringArray arguments, patches;
    int copies = 8, seed = 1000;

    for (int i = 1; i < argc; ++i)
    {
        const auto argument = juce::String::fromUTF8 (argv[i]);
        if (argument == "--copies" && i + 1 < argc)     copies = juce::jlimit (2, 32, juce::String (argv[++i]).getIntValue());
        else if (argument == "--seed" && i + 1 < argc)  seed = juce::String (argv[++i]).getIntValue();
        else if (argument == "--patch" && i + 1 < argc) patches.add (juce::String::fromUTF8 (argv[++i]));
        else                                            arguments.add (argument);
    }

    Host host;
    if (arguments.size() != 2 || ! host.find (arguments[0]))
    {
        std::cout << "usage: euryale-clone <plugin.vst3> sound|cost|mpe|state|watch [--copies N] [--patch file.fxp]..." << std::endl;
        return 2;
    }

    std::cout << host.description.name << " " << host.description.version << ", " << arguments[1] << ", " << copies << " copies" << std::endl;

    if (arguments[1] == "sound") return sound (host, copies, patches, seed);
    if (arguments[1] == "cost")  return cost (host, copies, patches);
    if (arguments[1] == "mpe")   return mpe (host);
    if (arguments[1] == "state") return state (host);
    if (arguments[1] == "watch") return watch (host, std::min (copies, 3));
    return 2;
}
