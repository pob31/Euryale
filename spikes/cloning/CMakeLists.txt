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

# Spike 1.1: can a synth be copied cleanly, and what does it cost? A console host.
juce_add_console_app(euryale_clone COMPANY_NAME "Pix et Bel" BUNDLE_ID "io.github.pob31.euryale.clone")
target_sources(euryale_clone PRIVATE Clone.cpp)
# Its own switches rather than euryale::juce_config: a console host has to run the message
# loop for a moment at a time, which needs the modal loops the plugins forbid.
target_compile_definitions(euryale_clone PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
target_compile_features(euryale_clone PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(euryale_clone PRIVATE /bigobj /utf-8)
endif()
target_link_libraries(euryale_clone
    PRIVATE
        juce::juce_audio_processors
        juce::juce_dsp
        euryale::warnings
        juce::juce_recommended_config_flags)
if(WIN32)
    target_link_libraries(euryale_clone PRIVATE psapi)
endif()
