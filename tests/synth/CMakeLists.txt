# This file is part of Euryale — https://github.com/pob31/Euryale
#
# Copyright (C) 2026 Pierre-Olivier Boulant
#
# Euryale is free software: you can redistribute it and/or modify it under the
# terms of the GNU General Public License as published by the Free Software
# Foundation, either version 3 of the License, or (at your option) any later
# version. Euryale is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
# or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
# (LICENSE, at the repository root) for more details.
#
# SPDX-License-Identifier: GPL-3.0-or-later

# The test synth: a known quantity to host. See TestSynth.cpp for what it can do.
juce_add_plugin(euryale_testsynth
    COMPANY_NAME                "Pix et Bel"
    PLUGIN_MANUFACTURER_CODE    PxBl
    PLUGIN_CODE                 EuTs
    BUNDLE_ID                   "io.github.pob31.euryale.EuTs"
    PRODUCT_NAME                "Euryale Test Synth"
    DESCRIPTION                 "A synth with known behaviour, for Euryale's tests"
    VERSION                     "${PROJECT_VERSION}"
    FORMATS                     VST3
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Instrument)

target_sources(euryale_testsynth PRIVATE TestSynth.cpp TestSynth.h)
target_link_libraries(euryale_testsynth
    PRIVATE
        juce::juce_audio_processors
        euryale::juce_config
        euryale::warnings
        juce::juce_recommended_config_flags)
