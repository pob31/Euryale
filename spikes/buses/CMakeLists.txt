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

# Spike 1.2: do 16 separate channels arrive in each DAW? Three plugins that differ only in
# their buses, each playing another tone on every channel and logging what the host sends.

# JUCE drops VST3 note expression events without a word. To see them, the VST3 wrapper of
# these three is compiled against a copy of one JUCE header with one line added. The copy is
# made here, in the build tree: the submodule is not touched.
set(_shadow "${CMAKE_CURRENT_BINARY_DIR}/shadow")
set(_header "juce_audio_processors_headless/format_types/juce_VST3Common.h")
file(READ "${CMAKE_SOURCE_DIR}/ThirdParty/JUCE/modules/${_header}" _text)
set(_anchor "            if (const auto message = toMidiMessage (e))\n                result.addEvent (*message, e.sampleOffset);")
string(FIND "${_text}" "${_anchor}" _found)
if(_found EQUAL -1)
    message(FATAL_ERROR "spikes/buses: ${_header} has changed; find the new place for the hook")
endif()
string(REPLACE "${_anchor}" "            ::euryaleSpikeEvent (e);\n${_anchor}" _text "${_text}")
string(REPLACE "#pragma once" "#pragma once\nnamespace Steinberg::Vst { struct Event; }\nvoid euryaleSpikeEvent (const Steinberg::Vst::Event&);" _text "${_text}")
file(GENERATE OUTPUT "${_shadow}/${_header}" CONTENT "${_text}")

function(euryale_add_bus_spike target code product variant)
    set(formats VST3)
    if(APPLE)
        list(APPEND formats AU)
    endif()

    juce_add_plugin(${target}
        COMPANY_NAME                "Pix et Bel"
        PLUGIN_MANUFACTURER_CODE    PxBl
        PLUGIN_CODE                 ${code}
        BUNDLE_ID                   "io.github.pob31.euryale.${code}"
        PRODUCT_NAME                "${product}"
        VERSION                     "${PROJECT_VERSION}"
        FORMATS                     ${formats}
        IS_SYNTH                    TRUE
        NEEDS_MIDI_INPUT            TRUE
        COPY_PLUGIN_AFTER_BUILD     FALSE
        VST3_CATEGORIES             Instrument
        AU_MAIN_TYPE                kAudioUnitType_MusicDevice)

    target_sources(${target} PRIVATE BusSpike.cpp NoteExpression.h NoteExpression.cpp)
    target_include_directories(${target} SYSTEM PRIVATE
        "${CMAKE_SOURCE_DIR}/ThirdParty"
        "${CMAKE_SOURCE_DIR}/ThirdParty/JUCE/modules/juce_audio_processors_headless/format_types/VST3_SDK")
    target_compile_definitions(${target} PRIVATE EURYALE_SPIKE_BUSES=${variant})
    target_link_libraries(${target}
        PRIVATE
            juce::juce_audio_processors
            euryale::juce_config
            euryale::warnings
            juce::juce_recommended_config_flags)

    target_include_directories(${target}_VST3 BEFORE PRIVATE "${_shadow}")
endfunction()

euryale_add_bus_spike(euryale_spike_wide   EsWd "Euryale Spike Wide"   wide)
euryale_add_bus_spike(euryale_spike_mono   EsMo "Euryale Spike Mono"   mono)
euryale_add_bus_spike(euryale_spike_stereo EsSt "Euryale Spike Stereo" stereo)
