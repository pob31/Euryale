-- This file is part of Euryale. SPDX-License-Identifier: GPL-3.0-or-later
--
-- Runs inside REAPER, started by run.py: Euryale on a 16-channel track with a saved state,
-- a chord, a render at once, while the synth is still loading; then the project saved, opened
-- again and rendered at once again.

local folder, plugin, preset = os.getenv("EURYALE_OUT"), os.getenv("EURYALE_PLUGIN"), os.getenv("EURYALE_PRESET")
local patience = tonumber(os.getenv("EURYALE_WAIT") or "0")     -- seconds before each render; 0 is the hard case
local log = io.open(folder .. "/reaper.log", "w")
local function say(text) log:write(text .. "\n"); log:flush() end

local function render(file)
  for name, value in pairs({ RENDER_SETTINGS = 0, RENDER_BOUNDSFLAG = 0, RENDER_STARTPOS = 0, RENDER_ENDPOS = 4,
                             RENDER_CHANNELS = 16, RENDER_SRATE = 48000, RENDER_TAILFLAG = 0 }) do
    reaper.GetSetProjectInfo(0, name, value, true)
  end
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", folder, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", file, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "evaw", true)
  reaper.Main_OnCommand(42230, 0)
end

-- Without stopping REAPER's message loop, which the synths load on.
local function after(seconds, what)
  local start = reaper.time_precise()
  local function wait()
    if reaper.time_precise() - start < seconds then reaper.defer(wait) else what() end
  end
  wait()
end

say("REAPER " .. reaper.GetAppVersion())
reaper.InsertTrackAtIndex(0, false)
local track = reaper.GetTrack(0, 0)
reaper.SetMediaTrackInfo_Value(track, "I_NCHAN", 16)
reaper.SetMediaTrackInfo_Value(reaper.GetMasterTrack(0), "I_NCHAN", 16)
reaper.SetMediaTrackInfo_Value(track, "C_MAINSEND_NCH", 0)
local fx = reaper.TrackFX_AddByName(track, plugin, false, -1)
say("plugin index " .. fx)
say("state taken: " .. tostring(reaper.TrackFX_SetPreset(track, fx, preset)))

local take = reaper.GetActiveTake(reaper.CreateNewMIDIItemInProj(track, 0, 4, false))
for i, pitch in ipairs({ 48, 52, 55, 60, 64 }) do                -- from the first sample on
  reaper.MIDI_InsertNote(take, false, false, 0, 5760, 0, pitch, 100, true)
end
reaper.MIDI_Sort(take)

after(patience, function()
  render("first")
  reaper.Main_SaveProjectEx(0, folder .. "/chord.rpp", 0)
  reaper.Main_openProject("noprompt:" .. folder .. "/chord.rpp")
  after(patience, function()
    render("reopened")
    reaper.Main_SaveProjectEx(0, folder .. "/chord.rpp", 0)
    say("done")
    log:close()
    reaper.Main_OnCommand(40004, 0)
  end)
end)
