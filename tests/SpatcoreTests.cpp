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

/*  spatcore's headers against THIS repository's JUCE. Each header the plan takes from
    spatcore is compiled here before anything depends on it. */

#include <doctest/doctest.h>

#include <juce_audio_basics/juce_audio_basics.h>

#include <spatcore/io/TestSignalGenerator.h>
#include <spatcore/rt/RtTripleBuffer.h>

TEST_CASE ("spatcore: the triple buffer hands over the latest value")
{
    struct Settings { int slots; };
    spatcore::rt::RtTripleBuffer<Settings> settings;

    CHECK (settings.acquire().slots == 0);

    settings.publish ({ 8 });
    settings.publish ({ 16 });
    CHECK (settings.acquire().slots == 16);
}

TEST_CASE ("spatcore: the test signal plays on its own channel only")
{
    spatcore::io::TestSignalGenerator generator;
    generator.prepare (48000.0, 512);
    generator.setSignalType (spatcore::io::TestSignalGenerator::SignalType::Tone);
    generator.setFrequency (1000.0f);
    generator.setLevel (-12.0f);
    generator.setOutputChannel (4);

    juce::AudioBuffer<float> audio { 16, 512 };

    // A second, past the half-second ramp that protects ears.
    for (int block = 0; block < 94; ++block)
    {
        audio.clear();
        generator.renderNextBlock (audio, 0, 512);
    }

    for (int channel = 0; channel < 16; ++channel)
    {
        INFO ("channel " << channel);

        if (channel == 4)
            CHECK (audio.getMagnitude (channel, 0, 512) > 0.2f);
        else
            CHECK (audio.getMagnitude (channel, 0, 512) == 0.0f);
    }
}
