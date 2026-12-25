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

#include "NoteExpression.h"

JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wall", "-Wextra", "-Wnon-virtual-dtor", "-Wzero-as-null-pointer-constant", "-Wpedantic", "-Wunused-parameter", "-Wextra-semi", "-Wmissing-prototypes")
JUCE_BEGIN_IGNORE_WARNINGS_MSVC (4100 4244 4267 4127 6011)
#include <pluginterfaces/base/funknown.h>
#include <pluginterfaces/vst/ivstevents.h>
#include <pluginterfaces/vst/ivstnoteexpression.h>
#include <pluginterfaces/vst/ivstphysicalui.h>
JUCE_END_IGNORE_WARNINGS_MSVC
JUCE_END_IGNORE_WARNINGS_GCC_LIKE

#include <array>
#include <atomic>

void euryaleSpikeEvent (const Steinberg::Vst::Event& event);

namespace
{
    thread_local std::array<euryale::spike::NoteExpressionEvent, 512> pending;
    thread_local std::size_t pendingCount = 0;

    using namespace Steinberg;

    struct Kind { Vst::NoteExpressionTypeID type; Vst::PhysicalUITypeID gesture; const char16_t* name; bool bipolar; };

    // The VST3 SDK's own pairing: x is pitch, y is timbre, pressure is pressure.
    constexpr Kind kinds[] {
        { Vst::kTuningTypeID,     Vst::kPUIXMovement, u"Tuning",     true  },
        { Vst::kBrightnessTypeID, Vst::kPUIYMovement, u"Brightness", false },
        { Vst::kExpressionTypeID, Vst::kPUIPressure,  u"Expression", false }
    };

    void copyName (const char16_t* from, Vst::String128 to)
    {
        int i = 0;
        for (; from[i] != 0 && i < 127; ++i)
            to[i] = static_cast<Vst::TChar> (from[i]);
        to[i] = 0;
    }

    /*  COUNTED, AND ON ITS OWN: the host may keep this after it has destroyed the plugin.
        REAPER does, and releases it then; as a member of the processor it crashed REAPER on
        macOS each time the plugin was closed. */
    class Controller final : public Vst::INoteExpressionController,
                             public Vst::INoteExpressionPhysicalUIMapping
    {
    public:
        tresult PLUGIN_API queryInterface (const TUID wanted, void** obj) override
        {
            if (FUnknownPrivate::iidEqual (wanted, Vst::INoteExpressionController_iid))
                *obj = static_cast<Vst::INoteExpressionController*> (this);
            else if (FUnknownPrivate::iidEqual (wanted, Vst::INoteExpressionPhysicalUIMapping_iid))
                *obj = static_cast<Vst::INoteExpressionPhysicalUIMapping*> (this);
            else
            {
                *obj = nullptr;
                return kNoInterface;
            }

            addRef();
            return kResultOk;
        }

        uint32 PLUGIN_API addRef() override  { return ++references; }

        uint32 PLUGIN_API release() override
        {
            const auto left = --references;
            if (left == 0) delete this;
            return left;
        }

        int32 PLUGIN_API getNoteExpressionCount (int32, int16) override { return static_cast<int32> (std::size (kinds)); }

        tresult PLUGIN_API getNoteExpressionInfo (int32, int16, int32 index, Vst::NoteExpressionTypeInfo& info) override
        {
            if (index < 0 || index >= static_cast<int32> (std::size (kinds)))
                return kInvalidArgument;

            const auto& kind = kinds[index];
            info = {};
            info.typeId = kind.type;
            info.unitId = -1;
            copyName (kind.name, info.title);
            copyName (kind.name, info.shortTitle);
            info.valueDesc.defaultValue = kind.bipolar ? 0.5 : 0.0;
            info.valueDesc.minimum = 0.0;
            info.valueDesc.maximum = 1.0;
            info.valueDesc.stepCount = 0;
            info.flags = kind.bipolar ? Vst::NoteExpressionTypeInfo::kIsBipolar : 0;
            return kResultOk;
        }

        tresult PLUGIN_API getNoteExpressionStringByValue (int32, int16, Vst::NoteExpressionTypeID, Vst::NoteExpressionValue value, Vst::String128 text) override
        {
            // By hand: the SDK's string helpers are compiled into the VST3 wrapper only.
            juce::String (value, 3).copyToUTF16 (reinterpret_cast<juce::CharPointer_UTF16::CharType*> (text), 128 * sizeof (Vst::TChar));
            return kResultOk;
        }

        tresult PLUGIN_API getNoteExpressionValueByString (int32, int16, Vst::NoteExpressionTypeID, const Vst::TChar* text, Vst::NoteExpressionValue& value) override
        {
            value = juce::String (juce::CharPointer_UTF16 (reinterpret_cast<const juce::CharPointer_UTF16::CharType*> (text))).getDoubleValue();
            return kResultOk;
        }

        tresult PLUGIN_API getPhysicalUIMapping (int32, int16, Vst::PhysicalUIMapList& list) override
        {
            for (uint32 i = 0; i < list.count; ++i)
            {
                list.map[i].noteExpressionTypeID = Vst::kInvalidTypeID;

                for (const auto& kind : kinds)
                    if (kind.gesture == list.map[i].physicalUITypeID)
                        list.map[i].noteExpressionTypeID = kind.type;
            }

            return kResultOk;
        }

    private:
        virtual ~Controller() = default;

        std::atomic<uint32> references { 1 };
    };

    class Extensions final : public juce::VST3ClientExtensions
    {
    public:
        Extensions() = default;
        ~Extensions() override { controller->release(); }

        int32_t queryIEditController (const TUID iid, void** obj) override { return controller->queryInterface (iid, obj); }

    private:
        Controller* const controller = new Controller();

        JUCE_DECLARE_NON_COPYABLE (Extensions)
    };
}

void euryaleSpikeEvent (const Steinberg::Vst::Event& event)
{
    if (event.type == Steinberg::Vst::Event::kNoteExpressionValueEvent && pendingCount < pending.size())
        pending[pendingCount++] = { static_cast<int> (event.noteExpressionValue.typeId),
                                    static_cast<int> (event.noteExpressionValue.noteId),
                                    event.noteExpressionValue.value,
                                    static_cast<int> (event.sampleOffset) };
}

namespace euryale::spike
{
    void drainNoteExpressions (void (*callback) (void*, const NoteExpressionEvent&), void* context)
    {
        for (std::size_t i = 0; i < pendingCount; ++i)
            callback (context, pending[i]);

        pendingCount = 0;
    }

    std::unique_ptr<juce::VST3ClientExtensions> createNoteExpressionExtensions()
    {
        return std::make_unique<Extensions>();
    }
}
