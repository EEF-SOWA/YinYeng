-- YinYeng VST3 PDC probe: reports host-observed plugin delay per quality tier.
-- Launch: REAPER -newinst -nosplash -cfgfile <profile>/reaper.ini <this script>
-- Env: YY_STATUS (status output path). Quits REAPER when done.
local STATUS = os.getenv("YY_STATUS") or "/tmp/yinyeng-pdc-status.txt"
local QUALITY_PARAM = 6 -- host order: yin yang input mix output autoGain quality analogFinish bypass

local out = io.open(STATUS, "w")
local function w(s)
  out:write(s .. "\n")
  out:flush()
end

w("status=boot")
reaper.InsertTrackAtIndex(0, false)
local track = reaper.GetTrack(0, 0)
local fx = reaper.TrackFX_AddByName(track, "YinYeng", false, -1)
if fx < 0 then
  w("status=error detail=vst3-not-found")
  out:close()
  reaper.Main_OnCommand(40004, 0)
  return
end

local tier = 0
local settle_until = 0
local function step()
  local now = reaper.time_precise()
  if now < settle_until then
    reaper.defer(step)
    return
  end
  local ok, pdc = reaper.TrackFX_GetNamedConfigParm(track, fx, "pdc")
  w(string.format("q%d pdc=%s ok=%s", tier, tostring(pdc), tostring(ok)))
  tier = tier + 1
  if tier <= 2 then
    reaper.TrackFX_SetParam(track, fx, QUALITY_PARAM, tier / 2)
    settle_until = reaper.time_precise() + 0.5
    reaper.defer(step)
  else
    w("status=done")
    out:close()
    reaper.Main_OnCommand(40004, 0)
  end
end

reaper.TrackFX_SetParam(track, fx, QUALITY_PARAM, 0.0)
settle_until = reaper.time_precise() + 0.5
reaper.defer(step)
