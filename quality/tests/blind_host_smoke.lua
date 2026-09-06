-- Run only in a generated disposable four-trial pack.
-- Drives the real controller's key handlers; master is muted throughout.
local _, path = reaper.get_action_context()
local root = path:match("^(.*)[/\\]")
local phase = tonumber(os.getenv("YY_SMOKE_PHASE")) or 1
local log = assert(io.open(root .. "/host-smoke-" .. phase .. ".txt", "w"))
local function record(text) log:write(text .. "\n"); log:flush() end
local master = reaper.GetMasterTrack(0)
reaper.SetMediaTrackInfo_Value(master, "B_MUTE", 1)
local queue = phase == 1 and {97, 98, 51, 110, 112, 101, 113, 116, -1}
                         or {97, 98, 50, 119, 116, -1}
local position, last, peak = 1, reaper.time_precise(), 0
local exit = reaper.atexit
reaper.atexit = function(cleanup)
  exit(function()
    cleanup()
    local active = 0
    for i=0,reaper.CountTracks(0)-1 do
      if reaper.GetMediaTrackInfo_Value(reaper.GetTrack(0,i), "B_MUTE") == 0 then active=active+1 end
    end
    record("after_close_unmuted=" .. active)
    record("max_unmuted=" .. peak)
    record("tracks=" .. reaper.CountTracks(0))
    record("status=done")
    log:close()
  end)
end
reaper.GetUserInputs = function() return true, "disposable automated note" end
gfx.getchar = function()
  local active = 0
  for i=0,reaper.CountTracks(0)-1 do
    if reaper.GetMediaTrackInfo_Value(reaper.GetTrack(0,i), "B_MUTE") == 0 then active=active+1 end
  end
  peak = math.max(peak, active)
  assert(active <= 1, "A/B overlap")
  if reaper.time_precise() - last < 0.35 then return 0 end
  last = reaper.time_precise()
  local key = queue[position] or -1
  position = position + 1
  record("key=" .. key .. " unmuted=" .. active)
  return key
end
record("phase=" .. phase)
local ok, err = xpcall(function() assert(loadfile(root .. "/listen.lua"))() end, debug.traceback)
if not ok then record("error=" .. err); log:close() end
