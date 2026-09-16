-- YinYeng VST3 host smoke via ReaScript API composition.
-- Launch: REAPER -newinst -nosplash -cfgfile <profile>/reaper.ini <this script>
-- Config via env (inherited by REAPER): YY_PROBE, YY_RENDER_DIR, YY_SRATE,
-- YY_STATUS. Renders twice: default state (identity baseline) and with the
-- analogFinish parameter (index 7) enabled, then quits REAPER.
local PROBE = os.getenv("YY_PROBE")
local RENDER_DIR = os.getenv("YY_RENDER_DIR")
local DURATION = tonumber(os.getenv("YY_DURATION")) or 6
local SRATE = tonumber(os.getenv("YY_SRATE")) or 48000
local EVIDENCE = os.getenv("YY_STATUS") or "/tmp/yinyeng-vst3-smoke-status.txt"
local FINISH_PARAM_INDEX = 7 -- host order: yin yang input mix output autoGain quality analogFinish bypass

local function write_status(status, detail)
  local file = io.open(EVIDENCE, "w")
  if file then
    file:write("status=" .. tostring(status) .. "\n")
    file:write("detail=" .. tostring(detail or "") .. "\n")
    file:close()
  end
end

write_status("boot", "")

if not PROBE or not RENDER_DIR or DURATION <= 0 or SRATE <= 0 then
  write_status("error", "set YY_PROBE and YY_RENDER_DIR; positive duration/rate")
  return
end
if reaper.CountTracks(0) ~= 0 then
  write_status("error", "requires an empty isolated project")
  return
end

local function render_configured(name)
  local output_path = RENDER_DIR .. "/" .. name .. ".wav"
  local old = io.open(output_path, "rb")
  if old then
    old:close()
    return nil, "output already exists: " .. name
  end
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", RENDER_DIR, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", name, true)
  reaper.GetSetProjectInfo(0, "RENDER_BOUNDSFLAG", 0, true)
  reaper.GetSetProjectInfo(0, "RENDER_STARTPOS", 0, true)
  reaper.GetSetProjectInfo(0, "RENDER_ENDPOS", DURATION, true)
  reaper.GetSetProjectInfo(0, "RENDER_SRATE", SRATE, true)
  reaper.GetSetProjectInfo(0, "RENDER_CHANNELS", 2, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "evaw", true)
  reaper.GetSetProjectInfo(0, "RENDER_TAIL", 0, true)
  return output_path
end

local track = reaper.GetTrack(0, 0)
if not track then
  reaper.InsertTrackAtIndex(0, false)
  track = reaper.GetTrack(0, 0)
end
local fx_ok = reaper.TrackFX_AddByName(track, "YinYeng", false, -1)
if fx_ok < 0 then
  write_status("error", "VST3 not found by name; fx_ok=" .. tostring(fx_ok))
  return
end
-- Raise yin/yang macros off zero so the wet chain (and the analog finish
-- toggle under test) actually shapes audio in both render passes.
reaper.TrackFX_SetParam(track, 0, 0, 0.8)
reaper.TrackFX_SetParam(track, 0, 1, 0.6)
local fx_count = reaper.TrackFX_GetCount(track)
local param_count = fx_count > 0 and reaper.TrackFX_GetNumParams(track, 0) or -1
local _, fx_name = reaper.TrackFX_GetFXName(track, 0, "")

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

local phase = "default"
local first_path = render_configured("vst3-smoke-default")
if not first_path then
  write_status("error", "first render setup failed")
  return
end

write_status("fx-loaded", "count=" .. tostring(fx_count) .. " params=" .. tostring(param_count) .. " name=" .. tostring(fx_name))

reaper.Main_OnCommand(42230, 0) -- render project using the most recent settings
local t0 = reaper.time_precise()
local finish_set = false

local function wait_file(path, deadline)
  local now = reaper.time_precise()
  local result = io.open(path, "rb")
  if result then
    local header = result:read(12) or ""
    local bytes = result:seek("end") or 0
    result:close()
    if header:sub(1, 4) == "RIFF" and header:sub(9, 12) == "WAVE"
      and bytes >= DURATION * SRATE * 2 * 2 then
      return true, "bytes=" .. tostring(bytes)
    end
  end
  if now - t0 < deadline then
    reaper.defer(function() wait_file(path, deadline) end)
  else
    write_status("render-timeout", phase)
  end
end

local function poll()
  local ok, detail = wait_file(first_path, 120)
  if not ok then
    return
  end
  if phase == "default" then
    phase = "finish"
    reaper.TrackFX_SetParam(track, 0, FINISH_PARAM_INDEX, 1.0)
    local check_name, check_value = reaper.TrackFX_GetParam(track, 0, FINISH_PARAM_INDEX)
    finish_set = math.abs((check_value or 0) - 1.0) < 0.01
    local second = render_configured("vst3-smoke-finish")
    if not second then
      write_status("error", "second render setup failed")
      return
    end
    first_path = second
    t0 = reaper.time_precise()
    write_status("phase2", "finish_param=" .. tostring(finish_set))
    reaper.Main_OnCommand(42230, 0)
    reaper.defer(poll2)
  else
    write_status("done", "finish_param=" .. tostring(finish_set))
    reaper.Main_OnCommand(40004, 0) -- File: Quit, post-evidence
  end
end

function poll2()
  local ok, detail = wait_file(first_path, 120)
  if ok then
    write_status("done", "finish_param=" .. tostring(finish_set))
    reaper.Main_OnCommand(40004, 0)
  end
end

reaper.defer(poll)
