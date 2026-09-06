-- YinYeng headless render via ReaScript API composition.
-- Launch: REAPER -newinst -nosplash -cfgfile <profile>/reaper.ini <this script>
-- Config via env (inherited by REAPER): YY_PROBE, YY_RENDER_DIR, YY_RENDER_NAME,
-- YY_DURATION, YY_SRATE, YY_STATUS.
local PROBE = os.getenv("YY_PROBE")
local RENDER_DIR = os.getenv("YY_RENDER_DIR")
local RENDER_NAME = os.getenv("YY_RENDER_NAME") or "lab-smoke"
local DURATION = tonumber(os.getenv("YY_DURATION")) or 8
local SRATE = tonumber(os.getenv("YY_SRATE")) or 48000
local EVIDENCE = os.getenv("YY_STATUS") or "/tmp/yinyeng-reaper-lab-render-status.txt"

local function write_status(status, detail)
  local file = io.open(EVIDENCE, "w")
  if file then
    file:write("status=" .. tostring(status) .. "\n")
    file:write("detail=" .. tostring(detail or "") .. "\n")
    file:close()
  end
end

write_status("boot", "")

if not PROBE or not RENDER_DIR or DURATION <= 0 or SRATE <= 0
  or not RENDER_NAME:match("^[%w_-]+$") then
  write_status("error", "Set YY_PROBE and YY_RENDER_DIR; use positive duration/rate and a plain render name")
  return
end
if reaper.CountTracks(0) ~= 0 then
  write_status("error", "requires an empty isolated project")
  return
end
local output_path = RENDER_DIR .. "/" .. RENDER_NAME .. ".wav"
local old = io.open(output_path, "rb")
if old then
  old:close()
  write_status("error", "output already exists; choose a fresh YY_RENDER_NAME")
  return
end

reaper.GetSetProjectInfo_String(0, "RENDER_FILE", RENDER_DIR, true)
reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", RENDER_NAME, true)
reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 0, true)
reaper.GetSetProjectInfo(0, "RENDER_STARTPOS", 0, true)
reaper.GetSetProjectInfo(0, "RENDER_ENDPOS", DURATION, true)
reaper.GetSetProjectInfo(0, "RENDER_SRATE", SRATE, true)
reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)
reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "evaw", true)
reaper.GetSetProjectInfo(0, "RENDER_TAIL", 0, true)

reaper.InsertTrackAtIndex(0, false)
local track = reaper.GetTrack(0, 0)
local fx_ok = reaper.TrackFX_AddByName(track, "EON/YinYeng_DSP_Lab.jsfx", false, -1)
if fx_ok < 0 then
  write_status("error", "fx not found: " .. tostring(fx_ok))
  return
end

local item = reaper.AddMediaItemToTrack(track)
reaper.SetMediaItemInfo_Value(item, "D_POSITION", 0)
reaper.SetMediaItemInfo_Value(item, "D_LENGTH", DURATION)
local take = reaper.AddTakeToMediaItem(item)
local src = reaper.PCM_Source_CreateFromFile(PROBE)
if not src then
  write_status("error", "pcm source failed")
  return
end
reaper.SetMediaItemTake_Source(take, src)

write_status("tracks", tostring(reaper.CountTracks(0)))

reaper.Main_OnCommand(42230, 0)
local t0 = reaper.time_precise()
local function poll_render()
  local now = reaper.time_precise()
  -- Idle transport does not prove a render completed. Require a fresh WAV;
  -- external afinfo/audio checks remain the acceptance gate.
  local result = io.open(output_path, "rb")
  if result then
    local header = result:read(12) or ""
    local bytes = result:seek("end") or 0
    result:close()
    if header:sub(1,4) == "RIFF" and header:sub(9,12) == "WAVE"
      and bytes >= DURATION * SRATE * 2 * 2 then
      write_status("render-file-present", "bytes=" .. bytes)
      return
    end
  end
  if now - t0 < 90 then
    reaper.defer(poll_render)
  else
    write_status("render-timeout", "")
  end
end
reaper.defer(poll_render)
