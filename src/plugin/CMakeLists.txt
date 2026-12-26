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

# The two plugins, from one processor: VST3 everywhere, AU on macOS, and a standalone.
#
# PLUGIN IDENTITY (decided 2026-12-25). The VST3 class ID and the AU type, subtype and
# manufacturer are derived from the manufacturer code, the plugin code and
# JUCE_VST3_CAN_REPLACE_VST2 (cmake/EuryaleThirdParty.cmake). Once a session has saved a
# plugin, none of the three may change, or the session no longer finds it.
#
#   Company "Pix et Bel", manufacturer code PxBl, as WFS-DIY and the OSCQuery plugin.
#   EuWd  Euryale Wide        one bus of 16 channels
#   EuMo  Euryale Multi-out   16 channels on separate buses

set(EURYALE_FORMATS VST3)
if(APPLE)
    list(APPEND EURYALE_FORMATS AU)
endif()

# The processor and its editor, for the plugins and for the tests alike.
set(EURYALE_PLUGIN_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/Parameters.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/Parameters.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/PluginProcessor.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/PluginProcessor.cpp"
    "${CMAKE_SOURCE_DIR}/src/engine/HostedEngine.h"
    "${CMAKE_SOURCE_DIR}/src/engine/HostedEngine.cpp"
    "${CMAKE_SOURCE_DIR}/src/engine/Memory.h"
    "${CMAKE_SOURCE_DIR}/src/engine/Memory.cpp"
    "${CMAKE_SOURCE_DIR}/src/engine/RenderPool.h"
    "${CMAKE_SOURCE_DIR}/src/engine/RenderPool.cpp"
    "${CMAKE_SOURCE_DIR}/src/engine/SynthList.h"
    "${CMAKE_SOURCE_DIR}/src/engine/SynthList.cpp"
    "${CMAKE_SOURCE_DIR}/src/engine/SynthRack.h"
    "${CMAKE_SOURCE_DIR}/src/engine/SynthRack.cpp"
    "${CMAKE_SOURCE_DIR}/src/editor/PluginEditor.h"
    "${CMAKE_SOURCE_DIR}/src/editor/PluginEditor.cpp")
set_property(GLOBAL PROPERTY EURYALE_PLUGIN_SOURCES ${EURYALE_PLUGIN_SOURCES})

# ARGN: formats beyond the common ones.
function(euryale_add_plugin target code product variant description)
    juce_add_plugin(${target}
        COMPANY_NAME                "Pix et Bel"
        PLUGIN_MANUFACTURER_CODE    PxBl
        PLUGIN_CODE                 ${code}
        BUNDLE_ID                   "io.github.pob31.euryale.${code}"
        PRODUCT_NAME                "${product}"
        DESCRIPTION                 "${description}"
        VERSION                     "${PROJECT_VERSION}"
        FORMATS                     ${EURYALE_FORMATS} ${ARGN}
        IS_SYNTH                    TRUE
        NEEDS_MIDI_INPUT            TRUE
        NEEDS_MIDI_OUTPUT           FALSE
        IS_MIDI_EFFECT              FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD     FALSE
        VST3_CATEGORIES             Instrument Spatial
        AU_MAIN_TYPE                kAudioUnitType_MusicDevice)

    target_sources(${target} PRIVATE ${EURYALE_PLUGIN_SOURCES} PluginEntry.cpp)

    target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_include_directories(${target} SYSTEM PRIVATE "${CMAKE_SOURCE_DIR}/ThirdParty")

    target_compile_definitions(${target} PRIVATE
        EURYALE_VARIANT=${variant}
        JUCE_PLUGINHOST_VST3=1
        EURYALE_VERSION_STRING="${PROJECT_VERSION}")

    target_link_libraries(${target}
        PRIVATE
            euryale::coordinator
            juce::juce_audio_processors
            euryale::juce_config
            euryale::warnings
            juce::juce_recommended_config_flags)

    # The standalone app opens the audio device itself; a plugin has no use for either.
    if("Standalone" IN_LIST ARGN)
        target_link_libraries(${target} PRIVATE juce::juce_audio_devices juce::juce_audio_utils)
    endif()

    # The scanner goes beside each binary, inside its bundle, where SynthList looks for it.
    foreach(format IN ITEMS ${EURYALE_FORMATS} ${ARGN})
        add_dependencies(${target}_${format} euryale_scan)
        add_custom_command(TARGET ${target}_${format} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:euryale_scan>" "$<TARGET_FILE_DIR:${target}_${format}>/")
    endforeach()

    set_property(GLOBAL APPEND PROPERTY EURYALE_PLUGIN_TARGETS ${target}_All)
endfunction()

euryale_add_plugin(euryale_wide     EuWd "Euryale Wide"      wide     "One synth, one output per note, on one wide bus" Standalone)
euryale_add_plugin(euryale_multiout EuMo "Euryale Multi-out" multiOut "One synth, one output per note, on separate buses")

# Every binary an installer ships, in one target.
get_property(_euryale_plugins GLOBAL PROPERTY EURYALE_PLUGIN_TARGETS)
add_custom_target(euryale_plugins)
add_dependencies(euryale_plugins ${_euryale_plugins})
unset(_euryale_plugins)
