-- Copied into each anonymous run as listen.lua. Never reads private/key.json.
local _, script = reaper.get_action_context()
local root = script:match("^(.*)[/\\]")
local project = reaper.EnumProjects(-1, "")
local function fail(message)
  reaper.ShowMessageBox(message, "YinYeng listening", 0)
end
local function exists(path)
  local f = io.open(path, "r")
  if f then f:close(); return true end
  return false
end
local function read_trials()
  local file = assert(io.open(root .. "/trials.tsv", "r"), "Run builder first")
  assert(file:read("*l") == "trial\tA\tB", "Invalid trial header")
  local rows = {}
  for line in file:lines() do
    local id, a, b = line:match("^(t%d+)\t(audio/t%d+%-A.wav)\t(audio/t%d+%-B.wav)$")
    assert(id and a == "audio/" .. id .. "-A.wav" and b == "audio/" .. id .. "-B.wav",
           "Invalid anonymous paths")
    rows[#rows+1] = {id=id, A=a, B=b}
  end
  file:close()
  assert(#rows > 0, "Empty session")
  return rows
end
local trials = read_trials()
local by_id, votes = {}, {}
for _, row in ipairs(trials) do by_id[row.id] = row end
local file = assert(io.open(root .. "/votes.tsv", "r"))
assert(file:read("*l") == "trial\tchoice\tconfidence\tnote", "Invalid vote header")
for line in file:lines() do
  local id, choice, confidence, note = line:match("^(t%d+)\t([ABtie]+)\t([123])\t([^\t\r\n]*)$")
  assert(id and by_id[id] and not votes[id], "Duplicate or malformed vote")
  assert(choice == "A" or choice == "B" or choice == "tie", "Invalid vote")
  votes[id] = {choice=choice, confidence=confidence, note=note}
end
file:close()

local _, owner = reaper.GetProjExtState(project, "YinYengBlind", "root")
local count = reaper.CountTracks(project)
if count ~= 0 and (owner ~= root or count ~= #trials * 2) then
  fail("Open an empty project or this run's listening.rpp.")
  return
end
local tracks = {}
local function mute_all()
  for _, track in ipairs(tracks) do
    if reaper.ValidatePtr2(project, track, "MediaTrack*") then
      reaper.SetMediaTrackInfo_Value(track, "B_MUTE", 1)
    end
  end
end
local function stop()
  if not reaper.ValidatePtr(project, "ReaProject*") then return end
  reaper.OnStopButtonEx(project)
  mute_all()
end
reaper.atexit(stop)
for _, row in ipairs(trials) do
  for _, side in ipairs({"A", "B"}) do
    local index = #tracks
    if count == 0 then reaper.InsertTrackAtIndex(index, false) end
    local track = reaper.GetTrack(project, index)
    tracks[#tracks+1] = track
    row[side .. "_track"] = track
    reaper.SetMediaTrackInfo_Value(track, "B_MUTE", 1)
    reaper.SetMediaTrackInfo_Value(track, "B_SHOWINTCP", 0)
    reaper.SetMediaTrackInfo_Value(track, "B_SHOWINMIXER", 0)
    reaper.SetMediaTrackInfo_Value(track, "D_VOL", 1)
    reaper.SetMediaTrackInfo_Value(track, "D_PAN", 0)
    if count == 0 then
      reaper.GetSetMediaTrackInfo_String(track, "P_NAME", row.id .. "-" .. side, true)
      local src = assert(reaper.PCM_Source_CreateFromFile(root .. "/" .. row[side]), "Missing WAV")
      local duration = reaper.GetMediaSourceLength(src)
      local item = reaper.AddMediaItemToTrack(track)
      reaper.SetMediaItemInfo_Value(item, "D_POSITION", 0)
      reaper.SetMediaItemInfo_Value(item, "D_LENGTH", duration)
      local take = reaper.AddTakeToMediaItem(item)
      reaper.SetMediaItemTake_Source(take, src)
      reaper.GetSetMediaItemTakeInfo_String(take, "P_NAME", row.id .. "-" .. side, true)
    end
  end
end
reaper.SetProjExtState(project, "YinYengBlind", "root", root)
-- Do not save over a reopened project. Votes persist independently in TSV.
if count == 0 then reaper.Main_SaveProjectEx(project, root .. "/listening.rpp", 0) end

local index, confidence, note, selected = 1, 2, "", nil
local closed = exists(root .. "/closed")
local message = closed and "Session closed. Votes locked." or "Choose A or B to listen."
while index < #trials and votes[trials[index].id] do index = index + 1 end
local function navigate(delta)
  stop()
  index = math.max(1, math.min(#trials, index + delta))
  confidence, note, selected = 2, "", nil
end
local function listen(side)
  if closed then return end
  -- Stop, mute both, select one, restart from zero: no unequal excerpts.
  stop()
  reaper.SetMediaTrackInfo_Value(trials[index][side .. "_track"], "B_MUTE", 0)
  reaper.SetEditCurPos2(project, 0, false, false)
  reaper.OnPlayButtonEx(project)
  selected = side
end
local function vote(choice)
  if closed or votes[trials[index].id] then message = "Vote already locked."; return end
  stop()
  local f, err = io.open(root .. "/votes.tsv", "a")
  if not f then message = tostring(err); return end
  local safe_note = note:gsub("[\t\r\n]", " ")
  local ok = f:write(trials[index].id .. "\t" .. choice .. "\t" .. confidence .. "\t" .. safe_note .. "\n")
  local saved = f:close()
  if not ok or not saved then message = "Vote write failed; reopen to check."; return end
  votes[trials[index].id] = {choice=choice, confidence=confidence, note=safe_note}
  local total = 0
  for _ in pairs(votes) do total = total + 1 end
  message = "Vote locked."
  if total == #trials then
    local flag = assert(io.open(root .. "/closed", "w"))
    flag:write("complete\n"); flag:close()
    closed = true
    message = "All votes locked. Close window before scoring."
  else navigate(1) end
end
local function change_note()
  if closed or votes[trials[index].id] then return end
  local ok, text = reaper.GetUserInputs("One-line note", 1, "Note", note)
  if ok then note = text:gsub("[\t\r\n]", " ") end
end
gfx.init("YinYeng blind listening", 620, 360)
gfx.setfont(1, "Arial", 18)
local previous_mouse = false
local function loop()
  if reaper.EnumProjects(-1, "") ~= project then return end
  if reaper.CountTracks(project) ~= #tracks then
    fail("Track layout changed. Close and reopen this listening project.")
    return
  end
  for i, track in ipairs(tracks) do
    if reaper.GetTrack(project, i-1) ~= track then
      fail("Track order changed. Close and reopen this listening project.")
      return
    end
  end
  local char = gfx.getchar()
  if char < 0 or char == 27 then return end
  local click = gfx.mouse_cap & 1 == 1 and not previous_mouse
  previous_mouse = gfx.mouse_cap & 1 == 1
  gfx.set(0.08, 0.10, 0.12); gfx.rect(0, 0, gfx.w, gfx.h, true)
  local function label(x, y, text)
    gfx.set(0.9, 0.93, 0.95); gfx.x, gfx.y = x, y; gfx.drawstr(text)
  end
  local function button(x, y, text, action)
    gfx.set(0.20, 0.27, 0.32); gfx.rect(x, y, 180, 36, true)
    label(x+8, y+8, text)
    if click and gfx.mouse_x >= x and gfx.mouse_x < x+180 and gfx.mouse_y >= y and gfx.mouse_y < y+36 then
      action()
    end
  end
  label(20, 18, "Trial " .. index .. "/" .. #trials .. (votes[trials[index].id] and "  [LOCKED]" or ""))
  label(20, 46, "Selected: " .. (selected or "-") .. "     Confidence: " .. confidence .. " / 3")
  button(20, 80, "[A] Listen A", function() listen("A") end)
  button(220, 80, "[B] Listen B", function() listen("B") end)
  button(420, 80, "[Space] Stop", stop)
  button(20, 130, "[Q] Choose A", function() vote("A") end)
  button(220, 130, "[W] Choose B", function() vote("B") end)
  button(420, 130, "[T] Tie", function() vote("tie") end)
  button(20, 180, "[P] Previous", function() navigate(-1) end)
  button(220, 180, "[N] Next", function() navigate(1) end)
  button(420, 180, "[E] Note", change_note)
  for c=1,3 do
    button(20+(c-1)*200, 230, "[" .. c .. "] Confidence", function() confidence=c end)
  end
  label(20, 282, message)
  label(20, 316, "Note: " .. note:sub(1, 55))
  if char == 97 then listen("A")
  elseif char == 98 then listen("B")
  elseif char == 32 then stop()
  elseif char == 113 then vote("A")
  elseif char == 119 then vote("B")
  elseif char == 116 then vote("tie")
  elseif char == 112 then navigate(-1)
  elseif char == 110 then navigate(1)
  elseif char == 101 then change_note()
  elseif char >= 49 and char <= 51 then confidence = char - 48 end
  gfx.update()
  reaper.defer(loop)
end
loop()
