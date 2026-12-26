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

#include <functional>
#include <optional>

namespace euryale
{
    /*  THE INSTRUMENTS ON THIS MACHINE. Nothing is scanned until somebody asks, and each plugin is
        looked into by a program of its own (src/scan): one that crashes, or waits for a click, is
        noted as unreadable and the scan goes on.

        One list for all of Euryale's plugins, in the user's application data. Message thread. */
    class SynthList final : public juce::ChangeBroadcaster
    {
    public:
        explicit SynthList (juce::File storage = defaultStorage(), juce::File scanner = defaultScanner());
        ~SynthList() override;

        /** By name. */
        juce::Array<juce::PluginDescription> synths() const;

        /** Where this synth is on this computer, for a session made on another: by its place, by
            the list, or by its file name in the usual folders. As it was when it is nowhere. */
        juce::PluginDescription locate (juce::PluginDescription synth) const;

        /** Looks into every VST3 of the usual folders that is new or has changed. */
        void scan();
        bool isScanning() const noexcept            { return waiting > 0; }
        juce::String progress() const;
        juce::StringArray unreadable() const        { return failed; }

        /** Looks into one file, then calls back on the message thread: with a synth, or why not. */
        void inspect (const juce::File& plugin, std::function<void (std::optional<juce::PluginDescription>, juce::String)> done);

        static juce::File defaultStorage();
        static juce::File defaultScanner();

    private:
        struct Finding { juce::File plugin; juce::Array<juce::PluginDescription> types; juce::String problem; };

        void look (const juce::File& plugin, std::function<void (const Finding&)> done);
        static Finding lookNow (const juce::File& plugin, const juce::File& scanner);
        void add (const Finding& finding);
        void save() const;

        const juce::File file, scannerProgram;
        juce::KnownPluginList known;
        juce::StringArray failed;
        int waiting = 0, asked = 0;

        juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("Euryale scan").withNumberOfThreads (3) };

        JUCE_DECLARE_WEAK_REFERENCEABLE (SynthList)
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthList)
    };
}
