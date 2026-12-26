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

# The scanner: a program of its own that looks into one plugin and says what it is, so that one
# that crashes or hangs takes nothing else with it. It ships inside each plugin's bundle.
juce_add_console_app(euryale_scan
    COMPANY_NAME "Pix et Bel"
    BUNDLE_ID    "io.github.pob31.euryale.scan")

target_sources(euryale_scan PRIVATE Main.cpp)
target_compile_definitions(euryale_scan PRIVATE JUCE_PLUGINHOST_VST3=1)
target_link_libraries(euryale_scan
    PRIVATE
        juce::juce_audio_processors
        euryale::juce_config
        euryale::warnings
        juce::juce_recommended_config_flags)
