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

#include "HostedEngine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace euryale
{
    /*  THE MESSAGE THREAD'S SIDE OF THE HOSTED ENGINE: loads the synth into every slot, copies
        state from the master to the others, and puts each copy back to work when it is ready.

        Slot 0 holds the MASTER, the only copy whose window opens. While it is open (setEditing)
        the copies follow it, in two ways (docs/spikes/1.1-cloning.md says why both):

          a parameter turned by hand is turned in every copy, a tick later, notes sounding;
          a new preset is copied whole, when the synth has said "program" and then been quiet for
          half a second: Surge XT tells no parameter of it, Equator2 tells hundreds in two waves.

        BY HAND means: on the message thread. A synth also reports what MIDI does to its
        parameters, from the audio thread, and that is one note's business: passed on, one
        finger's slide would move every note.

        A loaded synth blocks the message thread for as long as it takes to load, up to a second
        for a large one. Copies are therefore loaded one a tick, and the slots that are ready
        play while the others load.

        tick() does all the work, from a timer in the plugin and by hand in the tests. */
    class SynthRack final : private juce::Timer
    {
    public:
        struct Listener
        {
            virtual ~Listener() = default;
            virtual void rackChanged() {}
            virtual void masterAboutToGo() {}       ///< close its window now
        };

        /** What to load, and how it should sound. */
        struct Synth
        {
            juce::PluginDescription description;
            juce::MemoryBlock state;                ///< empty: as the synth starts

            bool operator== (const Synth&) const = delete;
        };

        /** Makes one copy, not yet prepared, or says why not. */
        using Factory = std::function<std::unique_ptr<juce::AudioProcessor> (const juce::PluginDescription&, double rate, int block, juce::String& error)>;

        /** With no factory, VST3s are loaded. */
        explicit SynthRack (HostedEngine& engineToFill, Factory factory = {});
        ~SynthRack() override;

        void run()                                  { startTimer (20); }

        void load (Synth synth);
        void unload();
        void setSlotCount (int count);
        int slotCount() const noexcept              { return wantedSlots; }

        /** Tries again to load a synth that was missing. */
        void retry();
        bool hasFailed() const noexcept             { return error.isNotEmpty(); }

        /** Gives every copy the master's state. */
        void syncAll();

        /** Whether the master's window is open, and the copies are to follow it. */
        void setEditing (bool isOpen);

        /** The master has said that something changed which no parameter tells and which is no
            preset either. "Sync all" would pass it on. */
        bool hasUntoldEdit() const noexcept         { return untold; }

        /** From prepareToPlay, while no block runs. */
        void prepare (double rate, int block);

        void tick();

        //==============================================================================
        juce::AudioProcessor* master() const noexcept;
        bool isBusy() const noexcept;

        /** For a render that can wait, from any thread: blocks until the copies are ready, or for
            `atMostMs`. Whether they are. */
        bool waitUntilReady (int atMostMs);
        juce::String name() const                   { return wanted.has_value() ? wanted->description.name : juce::String(); }

        /** In words, for the window: what is happening, or what went wrong. */
        juce::String status() const;

        /** What to save. The state is the one last given until the master has taken it, so that
            a synth that is still loading, or missing, loses nothing. */
        std::optional<Synth> current() const;

        int latency() const;

        /** What one copy takes, in megabytes, as seen while the second one loaded; 0 when unknown.
            The first brings what all share. */
        double memoryPerCopy() const noexcept       { return perCopy; }

        void addListener (Listener* l)              { listeners.add (l); }
        void removeListener (Listener* l)           { listeners.remove (l); }

    private:
        enum class Job { none, empty, load, giveState, settle };

        struct Work
        {
            Job job = Job::none;
            juce::uint32 since = 0;                 // when it began to wait
            int ran = 0, quiet = 0;                 // while settling: blocks
            bool toldMpe = false;
        };

        /** Hears the master, from any thread. */
        struct Ear final : juce::AudioProcessorListener
        {
            void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float value) override;
            void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override;

            std::map<int, float> turned;            // message thread only
            std::atomic<bool> preset { false }, other { false }, latency { false };
            std::atomic<juce::uint32> last { 0 };
        };

        void timerCallback() override               { tick(); }
        void follow (juce::uint32 now);
        void turn (int slot, const std::map<int, float>& parameters);
        void setMaster (juce::AudioProcessor* synth);

        void begin (int slot, Job job);
        bool isDetached (int slot);
        void loadInto (int slot);
        bool hasSettled (int slot, Work& w, juce::uint32 now);
        void prepareSynth (juce::AudioProcessor& synth) const;
        void changed()                              { listeners.call (&Listener::rackChanged); }

        static std::unique_ptr<juce::AudioProcessor> loadVst3 (juce::AudioPluginFormatManager&, const juce::PluginDescription&, double, int, juce::String&);

        HostedEngine& engine;
        juce::AudioPluginFormatManager formats;
        Factory make;

        std::optional<Synth> wanted;
        double perCopy = 0.0;
        juce::MemoryBlock given;                    // the state the copies are to have, or empty
        bool masterHasState = false;
        juce::String error;
        int wantedSlots = 8;
        std::array<Work, HostedEngine::capacity> work;

        Ear ear;
        juce::AudioProcessor* listenedTo = nullptr;
        std::map<int, float> turnedSince;           // since `given` was read: for copies still away
        bool editing = false, closing = false, untold = false;
        std::atomic<bool> busy { false };           // isBusy(), for other threads
        std::atomic<int> toPrepare { 0 };           // prepare() calls the message thread has yet to finish

        /*  A synth may run the message loop while it loads, for a licence's window say, and the
            timer with it: tick() must not begin again inside itself. And whoever chooses another
            synth meanwhile must not find the first one in a slot. */
        bool ticking = false;
        int loads = 0;

        std::uint32_t lastBlocks = 0;
        juce::uint32 lastBlockTime = 0;

        juce::ListenerList<Listener> listeners;

        // Held by tick() and prepare(), which some hosts call from a thread of their own.
        juce::CriticalSection preparing;

        JUCE_DECLARE_WEAK_REFERENCEABLE (SynthRack)
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthRack)
    };
}
