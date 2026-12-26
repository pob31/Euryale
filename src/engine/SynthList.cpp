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

#include "SynthList.h"

namespace euryale
{
    namespace
    {
        constexpr int patienceMs = 30000;

        /** Euryale in Euryale would load itself for ever. */
        bool isEuryale (const juce::PluginDescription& type)
        {
            return type.name == "Euryale Wide" || type.name == "Euryale Multi-out";
        }
    }

    juce::File SynthList::defaultStorage()
    {
        auto folder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        folder = folder.getChildFile ("Application Support");
       #endif
        return folder.getChildFile ("Euryale").getChildFile ("synths.xml");
    }

    juce::File SynthList::defaultScanner()
    {
        // Beside the plugin's own binary, inside its bundle.
       #if JUCE_WINDOWS
        const auto name = "euryale_scan.exe";
       #else
        const auto name = "euryale_scan";
       #endif
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (name);
    }

    SynthList::SynthList (juce::File storage, juce::File scanner)
        : file (std::move (storage)), scannerProgram (std::move (scanner))
    {
        if (const auto xml = juce::parseXML (file))
            known.recreateFromXml (*xml);
    }

    SynthList::~SynthList()
    {
        // A child still looking is given up: the thread sees the pool closing and stops it.
        pool.removeAllJobs (true, patienceMs + 5000);
    }

    juce::Array<juce::PluginDescription> SynthList::synths() const
    {
        juce::Array<juce::PluginDescription> list;

        for (const auto& type : known.getTypes())
            if (type.isInstrument && ! isEuryale (type))
                list.add (type);

        std::sort (list.begin(), list.end(), [] (const auto& a, const auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
        return list;
    }

    juce::PluginDescription SynthList::locate (juce::PluginDescription synth) const
    {
        const auto exists = [] (const juce::String& path) { return juce::File::isAbsolutePath (path) && juce::File (path).exists(); };

        if (exists (synth.fileOrIdentifier))
            return synth;

        for (const auto& type : known.getTypes())
            if (type.uniqueId == synth.uniqueId && type.name == synth.name && exists (type.fileOrIdentifier))
                return type;

        // From the other system's path too, whatever its separators.
        const auto name = synth.fileOrIdentifier.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
        juce::VST3PluginFormat format;

        if (name.isNotEmpty())
            for (const auto& path : format.searchPathsForPlugins (format.getDefaultLocationsToSearch(), true, false))
                if (juce::File (path).getFileName().equalsIgnoreCase (name))
                {
                    synth.fileOrIdentifier = path;
                    break;
                }

        return synth;
    }

    juce::String SynthList::progress() const
    {
        return isScanning() ? "Looking into " + juce::String (asked - waiting + 1) + " of " + juce::String (asked) : juce::String();
    }

    //==============================================================================
    SynthList::Finding SynthList::lookNow (const juce::File& plugin, const juce::File& scanner)
    {
        Finding finding { plugin, {}, {} };

        if (! scanner.existsAsFile())
        {
            finding.problem = "Euryale's scanner is missing: " + scanner.getFullPathName();
            return finding;
        }

        const juce::TemporaryFile output (".xml");
        juce::ChildProcess child;

        if (! child.start (juce::StringArray { scanner.getFullPathName(), plugin.getFullPathName(), output.getFile().getFullPathName() }, 0))
        {
            finding.problem = "Euryale's scanner would not start";
            return finding;
        }

        for (int waited = 0; child.isRunning(); waited += 50)
        {
            auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();

            if (waited > patienceMs || (job != nullptr && job->shouldExit()))
            {
                child.kill();
                finding.problem = "it did not answer in " + juce::String (patienceMs / 1000) + " seconds";
                return finding;
            }

            juce::Thread::sleep (50);
        }

        if (const auto xml = juce::parseXML (output.getFile()))
            for (const auto* child_ : xml->getChildIterator())
            {
                juce::PluginDescription type;
                if (type.loadFromXml (*child_)) finding.types.add (type);
            }

        if (finding.types.isEmpty())
            finding.problem = "it could not be read";

        return finding;
    }

    void SynthList::look (const juce::File& plugin, std::function<void (const Finding&)> done)
    {
        ++waiting;
        ++asked;

        pool.addJob ([safe = juce::WeakReference<SynthList> (this), plugin, scanner = scannerProgram, then = std::move (done)]
        {
            const auto finding = lookNow (plugin, scanner);

            juce::MessageManager::callAsync ([safe, finding, then]
            {
                if (safe == nullptr)
                    return;

                if (--safe->waiting == 0) safe->asked = 0;
                then (finding);
                safe->sendChangeMessage();
            });
        });
    }

    void SynthList::add (const Finding& finding)
    {
        for (const auto& type : finding.types)
            known.addType (type);

        const auto name = finding.plugin.getFileNameWithoutExtension();
        failed.removeString (name);
        if (finding.types.isEmpty()) failed.add (name);
    }

    void SynthList::save() const
    {
        file.getParentDirectory().createDirectory();
        if (const auto xml = known.createXml())
            xml->writeTo (file);        // through a temporary file: another Euryale may be reading
    }

    void SynthList::scan()
    {
        if (isScanning())
            return;

        juce::VST3PluginFormat format;
        failed.clear();

        for (const auto& path : format.searchPathsForPlugins (format.getDefaultLocationsToSearch(), true, false))
            if (! known.isListingUpToDate (path, format))
                look (juce::File (path), [this] (const Finding& finding)
                {
                    add (finding);
                    if (! isScanning()) save();
                });

        sendChangeMessage();
    }

    void SynthList::inspect (const juce::File& plugin, std::function<void (std::optional<juce::PluginDescription>, juce::String)> done)
    {
        look (plugin, [this, then = std::move (done)] (const Finding& finding)
        {
            add (finding);
            save();

            for (const auto& type : finding.types)
                if (type.isInstrument && ! isEuryale (type))
                {
                    then (type, {});
                    return;
                }

            then ({}, finding.plugin.getFileName() + ": " + (finding.problem.isNotEmpty() ? finding.problem : juce::String ("it is not a synth")));
        });

        sendChangeMessage();
    }
}
