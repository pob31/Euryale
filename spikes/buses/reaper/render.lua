-- This file is part of Euryale. SPDX-License-Identifier: GPL-3.0-or-later
--
-- Runs inside REAPER: puts one bus spike plugin on a 16-channel track, renders two seconds to
-- a 16-channel file, saves the project, opens it again and renders once more. run.py starts it.
-- The settings come from environment variables, because REAPER passes a script no arguments.

local name   = os.getenv("EURYALE_PLUGIN")
local folder = os.getenv("EURYALE_OUT")
local log    = io.open(folder .. "/reaper.log", "w")

local function say(text) log:write(text .. "\n"); log:flush() end

local function render(file)
  reaper.GetSetProjectInfo(0, "RENDER_SETTINGS", 0, true)      -- the master mix
  reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 0, true)    -- custom bounds
  reaper.GetSetProjectInfo(0, "RENDER_STARTPOS", 0, true)
  reaper.GetSetProjectInfo(0, "RENDER_ENDPOS", 2, true)
  reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 16, true)
  reaper.GetSetProjectInfo(0, "RENDER_SRATE", 48000, true)
  reaper.GetSetProjectInfo(0, "RENDER_TAILFLAG", 0, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", folder, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", file, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "evaw", true)
  reaper.Main_OnCommand(42230, 0)                              -- render, close when done
end

say("REAPER " .. reaper.GetAppVersion())
reaper.InsertTrackAtIndex(0, false)
local track = reaper.GetTrack(0, 0)
reaper.SetMediaTrackInfo_Value(track, "I_NCHAN", 16)
reaper.SetMediaTrackInfo_Value(reaper.GetMasterTrack(0), "I_NCHAN", 16)
reaper.SetMediaTrackInfo_Value(track, "C_MAINSEND_NCH", 0)     -- every channel to the master

local fx = reaper.TrackFX_AddByName(track, name, false, -1)
say("plugin index " .. fx)

if fx >= 0 then
  local _, ins, outs = reaper.TrackFX_GetIOSize(track, fx)
  say("input pins " .. ins .. ", output pins " .. outs)
  local pins = {}
  for pin = 0, outs - 1 do
    local low = reaper.TrackFX_GetPinMappings(track, fx, 1, pin)
    pins[#pins + 1] = string.format("%x", low)
  end
  say("output pin masks " .. table.concat(pins, " "))

  -- Two MPE notes, on channels 2 and 3, each with its own bend, slide and pressure.
  local take = reaper.GetActiveTake(reaper.CreateNewMIDIItemInProj(track, 0, 2, false))
  for channel = 1, 2 do                                        -- counted from 0
    reaper.MIDI_InsertNote(take, false, false, 480, 1920, channel, 60 + channel, 100, true)
    for step = 1, 5 do
      local at = 480 + step * 100
      reaper.MIDI_InsertCC(take, false, false, at, 0xE0, channel, 0, 64 + step)
      reaper.MIDI_InsertCC(take, false, false, at, 0xB0, channel, 74, 60 + step)
      reaper.MIDI_InsertCC(take, false, false, at, 0xD0, channel, 50 + step, 0)
    end
  end
  reaper.MIDI_Sort(take)

  render("first")
  reaper.Main_SaveProjectEx(0, folder .. "/spike.rpp", 0)
  reaper.Main_openProject("noprompt:" .. folder .. "/spike.rpp")
  render("reopened")
  reaper.Main_SaveProjectEx(0, folder .. "/spike.rpp", 0)
end

say("done")
log:close()
reaper.Main_OnCommand(40004, 0)                                -- quit
