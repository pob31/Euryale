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

#include "Parameters.h"

namespace euryale
{
    namespace
    {
        constexpr int version = 1;      // the parameters' version hint, for AU

        juce::String noteName (int note, int)   { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }
    }

    juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout list;

        const auto choice = [&list] (const char* identifier, const char* name, juce::StringArray choices, int initial)
        { list.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { identifier, version }, name, choices, initial)); };

        const auto number = [&list] (const char* identifier, const char* name, int low, int high, int initial, juce::AudioParameterIntAttributes attributes = {})
        { list.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { identifier, version }, name, low, high, initial, attributes)); };

        const auto toggle = [&list] (const char* identifier, const char* name, bool initial)
        { list.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { identifier, version }, name, initial)); };

        const auto asNote = juce::AudioParameterIntAttributes().withStringFromValueFunction (noteName);
        const auto inMs = juce::AudioParameterIntAttributes().withLabel ("ms");

        // In the order of the coordinator's enumerations.
        choice (id::layout, "Layout", { "Pitch", "Pitch class", "Sequence", "Shuffle", "Random", "Chord spread" }, 2);
        number (id::seed, "Seed", 1, 9999, 1);
        number (id::lowNote, "Low note", 0, 127, 36, asNote);
        number (id::highNote, "High note", 0, 127, 84, asNote);
        toggle (id::reverse, "Reverse", false);
        choice (id::rootNote, "Root note", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0);
        choice (id::direction, "Direction", { "Forward", "Backward", "Ping-pong" }, 0);
        number (id::step, "Step", 1, 16, 1);
        toggle (id::noRepeat, "No repeat across a reshuffle", true);
        number (id::distance, "Minimum distance", 0, 15, 1);
        number (id::centre, "Centre", 1, 16, 5);
        number (id::width, "Width", 1, 16, 8);
        number (id::chordWindow, "Chord window", 1, 500, 30, inMs);

        choice (id::whenBusy, "When busy", { "Nearest free slot", "Steal the slot" }, 0);
        toggle (id::samePlace, "Same note, same place", false);
        choice (id::tailMode, "Tail", { "Measured", "Fixed time" }, 0);
        number (id::tailTime, "Tail time", 0, 30000, 1000, inMs);
        choice (id::mpe, "MPE", { "Automatic", "Off", "On" }, 0);
        toggle (id::resetOnStart, "Start over with the transport", true);
        number (id::resetController, "Start over on controller", -1, 127, -1, juce::AudioParameterIntAttributes().withStringFromValueFunction (
                [] (int controller, int) { return controller < 0 ? juce::String ("Off") : "CC " + juce::String (controller); }));
        toggle (id::reseed, "Start over now", false);
        choice (id::cores, "Cores", { "Several when needed", "One" }, 0);
        choice (id::monoRead, "Read each copy as", { "Left + right", "Left", "Right" }, 0);

        return list;
    }

    ParameterReader::ParameterReader (const juce::AudioProcessorValueTreeState& state)
    {
        const auto find = [&state] (const char* identifier)
        {
            const auto* value = state.getRawParameterValue (identifier);
            jassert (value != nullptr);
            return value;
        };

        layout = find (id::layout);         seed = find (id::seed);             lowNote = find (id::lowNote);
        highNote = find (id::highNote);     reverse = find (id::reverse);       rootNote = find (id::rootNote);
        direction = find (id::direction);   step = find (id::step);             noRepeat = find (id::noRepeat);
        distance = find (id::distance);     centre = find (id::centre);         width = find (id::width);
        chordWindow = find (id::chordWindow);                                   whenBusy = find (id::whenBusy);
        samePlace = find (id::samePlace);   tailMode = find (id::tailMode);     tailTime = find (id::tailTime);
        mpe = find (id::mpe);               resetOnStart = find (id::resetOnStart);
        mono = find (id::monoRead);
        resetController = find (id::resetController);
        reseedNow = find (id::reseed);
        coresToUse = find (id::cores);
    }

    Settings ParameterReader::settings (int slotCount) const noexcept
    {
        const auto whole = [] (Value value) { return juce::roundToInt (value->load (std::memory_order_relaxed)); };
        const auto isOn = [] (Value value)  { return value->load (std::memory_order_relaxed) > 0.5f; };

        Settings s;
        s.slotCount = slotCount;
        s.layout.kind = static_cast<LayoutKind> (whole (layout));
        s.layout.seed = static_cast<std::uint64_t> (whole (seed));
        s.layout.lowNote = whole (lowNote);
        s.layout.highNote = whole (highNote);
        s.layout.reverse = isOn (reverse);
        s.layout.rootNote = whole (rootNote);
        s.layout.direction = static_cast<Direction> (whole (direction));
        s.layout.step = whole (step);
        s.layout.noRepeat = isOn (noRepeat);
        s.layout.minimumDistance = whole (distance);
        s.layout.centre = whole (centre) - 1;
        s.layout.width = whole (width);
        s.layout.chordWindowMs = whole (chordWindow);
        s.whenBusy = static_cast<WhenBusy> (whole (whenBusy));
        s.sameNoteSamePlace = isOn (samePlace);
        s.tailMode = static_cast<TailMode> (whole (tailMode));
        s.fixedTailMs = whole (tailTime);
        s.mpe = static_cast<MpeMode> (whole (mpe));
        s.resetOnTransportStart = isOn (resetOnStart);
        s.resetController = whole (resetController);
        return s;
    }

    Cores ParameterReader::cores() const noexcept
    {
        return coresToUse->load (std::memory_order_relaxed) > 0.5f ? Cores::one : Cores::automatic;
    }

    bool ParameterReader::reseed() const noexcept
    {
        return reseedNow->load (std::memory_order_relaxed) > 0.5f;
    }

    MonoRead ParameterReader::monoRead() const noexcept
    {
        return static_cast<MonoRead> (juce::roundToInt (mono->load (std::memory_order_relaxed)));
    }
}
