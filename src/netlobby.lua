-- The online menu: ONLINE on the main menu opens it, or L + R where there is no ONLINE and shared runs are built in. The
-- screens are REP+'s: PLAY ONLINE!, the list of games, CREATE A LOBBY, the lobby itself. Both pick a character, the one that
-- created the game also the difficulty, and the run starts when both are ready.
-- The link for shared runs (src/netplay.inc, core.net_find) is on the branch lan-coop only: not tried on two consoles yet. Without
-- it only DAILY RUN and OPTIONS can be picked, the other three are greyed.
-- src/netlobby_art.lua draws them with REP+'s papers; without those files they are lines of text.
;(function(C)
  if not (C and C.net_lobby_fn) then return end
  local UP, DOWN, LEFT, RIGHT, OK, BACK, OPEN, TAB, LT, RT = 1, 2, 4, 8, 16, 32, 64, 128, 256, 512  -- net_lobby_update's bits
  local MENU_DAILY, MENU_OPTIONS = 4, 10  -- MenuManager::eState
  -- player type, name, the achievement that unlocks it. The second half are the first one's tainted characters
  local CHARACTERS = {
    {0, "Isaac"}, {1, "Magdalene", 1}, {2, "Cain", 2}, {3, "Judas", 3}, {4, "???", 32}, {5, "Eve", 42}, {6, "Samson", 67},
    {7, "Azazel", 79}, {8, "Lazarus", 80}, {9, "Eden", 81}, {10, "The Lost", 82}, {13, "Lilith", 199}, {14, "Keeper", 251},
    {15, "Apollyon", 340}, {16, "The Forgotten", 390}, {18, "Bethany", 404}, {19, "Jacob & Esau", 405},
    {21, "Tainted Isaac", 474}, {22, "Tainted Magdalene", 475}, {23, "Tainted Cain", 476}, {24, "Tainted Judas", 477},
    {25, "Tainted ???", 478}, {26, "Tainted Eve", 479}, {27, "Tainted Samson", 480}, {28, "Tainted Azazel", 481},
    {29, "Tainted Lazarus", 482}, {30, "Tainted Eden", 483}, {31, "Tainted Lost", 484}, {32, "Tainted Lilith", 485},
    {33, "Tainted Keeper", 486}, {34, "Tainted Apollyon", 487}, {35, "Tainted Forgotten", 488}, {36, "Tainted Bethany", 489},
    {37, "Tainted Jacob", 490},
  }
  local HALF = #CHARACTERS // 2
  local MODES = {[0] = "Normal", "Hard", "Greed", "Greedier"}
  local ITEMS = {"Quick match", "Public match", "Friend match", "Daily run", "Options"}
  local LINK = C.net_find ~= nil
  local SLIDE = 14  -- frames from one screen to the next

  -- screen: "menu", "list", "create", "room", "closed" (sliding back to the main menu), nil: not open
  local lobby = {screen = nil, prev = nil, slide = 1, tick = 0, item = 1, row = 1, char = 1, diff = 0, hosts = {}, log = {}, note = nil,
                 characters = CHARACTERS, modes = MODES, items = ITEMS}
  local art = C.net_lobby_art  -- src/netlobby_art.lua
  local function pretty() return art and art.load() end
  local function sound(id) C.net_ui("sound", id) end
  local MOVE, PICK, LEAVE = 282, 283, 283

  local function index_of(id)
    for i, c in ipairs(CHARACTERS) do if c[1] == id then return i end end
  end
  lobby.index_of = index_of
  local function name_of(id)
    local i = index_of(id)
    return i and CHARACTERS[i][2] or "character " .. tostring(id)
  end
  local function can_play(i) local c = CHARACTERS[i] return c and (not c[3] or C.net_unlocked(c[3])) end
  function lobby.other_form()  -- the tainted one of the character, or back
    local i = lobby.char > HALF and lobby.char - HALF or lobby.char + HALF
    return can_play(i) and i or nil
  end

  local function show(screen)
    lobby.prev, lobby.screen, lobby.slide = lobby.screen or "closed", screen, pretty() and 0 or 1
  end
  local function searching(on)
    if not on and LINK then C.net_find(false) end
    lobby.hosts, lobby.why, lobby.quick = {}, nil, nil
  end
  local function close(after)
    searching(false)
    lobby.after = after
    if pretty() then show("closed") else lobby.screen = nil end
  end
  local function back_to(screen, note)
    searching(false)
    show(screen)
    lobby.note = note
  end
  local WRAP = 38  -- letters in a line of the lobby's log
  local function say(line)
    local t = lobby.log
    repeat
      local cut = utf8.offset(line, WRAP + 1)
      if cut and cut <= #line then
        local space = line:sub(1, cut):match("^.*() ")
        if space and space > 10 then cut = space end
      else cut = #line + 1 end
      t[#t + 1] = line:sub(1, cut - 1)
      line = line:sub(cut):gsub("^ ", "")
      if #t > 4 then table.remove(t, 1) end
    until line == ""
  end
  local function link(slot, ip)
    local ok, err = pcall(C.net_start, {slot = slot, ip = ip, difficulty = lobby.diff, go = false, run = true, delay = 3})
    if not ok then lobby.note, lobby.quick = tostring(err), nil return end
    searching(false)
    lobby.back = (lobby.screen == "list" or lobby.screen == "create" and lobby.public) and "list" or "menu"
    lobby.log, lobby.note, lobby.sent, lobby.met, lobby.there_ready = {}, nil, nil, false, false
    show("room")
    lobby.state = C.net_lobby()
    if not can_play(lobby.char) then lobby.char = 1 end
    say(slot == 0 and "Lobby created. This console: " .. (C.net_ip() or "no network") or "Joining " .. ip)
  end
  local function find()
    local all, why = C.net_find(true)
    local t = {}
    for _, h in ipairs(all) do if h.same or not lobby.only_same then t[#t + 1] = h end end
    lobby.hosts, lobby.why = t, why
    return t
  end

  local FIRST = LINK and 1 or 4  -- the first of ITEMS that works
  function lobby.can(i) return i >= FIRST and (i ~= 4 or C.net_ui("daily") and true or false) end
  local screens = {}
  function screens.menu(p)
    if lobby.quick then  -- the first game that is found, else one of our own
      for _, h in ipairs(find()) do if h.same then return link(1, h.ip) end end
      lobby.note = lobby.why or "Searching for lobbies..."
      if p & BACK ~= 0 then lobby.note = nil return searching(false) end
      if not lobby.why then lobby.quick = lobby.quick - 1 end
      if lobby.quick <= 0 then lobby.diff = 0 link(0) end
      return
    end
    local step = (p & DOWN ~= 0 and 1 or 0) - (p & UP ~= 0 and 1 or 0)
    if step ~= 0 then
      lobby.item, lobby.note = (lobby.item - FIRST + step) % (#ITEMS - FIRST + 1) + FIRST, nil
      sound(MOVE)
    end
    if p & BACK ~= 0 then sound(LEAVE) return close() end
    if p & OK == 0 then return end
    lobby.note = nil
    local i = lobby.item
    if not lobby.can(i) then return end
    sound(PICK)
    if i == 1 then
      -- two consoles that ask at once must not both end up waiting in a lobby of their own: each waits differently long
      local last = tonumber((C.net_ip() or ""):match("%d+$")) or 0
      searching(true)
      lobby.quick = 90 + last % 8 * 45
    elseif i == 2 then
      searching(true)
      lobby.row = 1
      show("list")
    elseif i == 3 then
      lobby.public = false
      show("create")
    else
      close(function() C.net_ui("menu", i == 4 and MENU_DAILY or MENU_OPTIONS) end)
    end
  end
  function screens.list(p)
    if p & LT ~= 0 then  -- refresh
      searching(false)
      lobby.note = nil
      sound(MOVE)
      return
    end
    if p & RT ~= 0 then  -- filter
      lobby.only_same = not lobby.only_same
      lobby.note = lobby.only_same and "Only games of this version" or nil
      sound(MOVE)
    end
    local hosts = find()
    local step = (p & DOWN ~= 0 and 1 or 0) - (p & UP ~= 0 and 1 or 0)
    if step ~= 0 and #hosts > 1 then
      lobby.row, lobby.note = lobby.row + step, nil
      sound(MOVE)
    end
    lobby.row = #hosts > 0 and (lobby.row - 1) % #hosts + 1 or 1
    if p & BACK ~= 0 then sound(LEAVE) return back_to("menu") end
    if p & TAB ~= 0 then
      sound(PICK)
      searching(false)
      lobby.note, lobby.public = nil, true
      return show("create")
    end
    local h = hosts[lobby.row]
    if p & OK == 0 or not h then return end
    if not h.same then lobby.note = "Another version of isaaclua" return end
    sound(PICK)
    link(1, h.ip)
  end
  function screens.create(p)
    local step = (p & RIGHT ~= 0 and 1 or 0) - (p & LEFT ~= 0 and 1 or 0)
    if step ~= 0 then
      lobby.diff, lobby.note = (lobby.diff + step) % 4, nil
      sound(MOVE)
    end
    if p & BACK ~= 0 then sound(LEAVE) return back_to(lobby.public and "list" or "menu") end
    if p & (OK | TAB) ~= 0 then sound(PICK) link(0) end
  end
  function screens.room(p)
    local s = C.net_lobby()
    lobby.state = s
    if s.state == "off" or s.state == "lost" then return back_to(lobby.back, s.why) end
    if s.state == "running" then
      searching(false)
      lobby.screen, lobby.slide = nil, 1  -- the run's own transition covers it
      return
    end
    local other = s.there
    if s.met and not lobby.met then lobby.met, lobby.says = true, 0 say(other.name .. " joined the lobby") end
    if other and (other.says or 0) ~= lobby.says then
      lobby.says = other.says
      if utf8.len(other.say) then say(other.name .. ": " .. other.say) sound(MOVE) end
    end
    if lobby.writing then
      local writing, line = C.net_chat()
      lobby.writing = writing == 1
      if writing == 2 and line:match("%S") then
        C.net_lobby_say(line)
        say(s.name .. ": " .. line)
      end
      return
    end
    if p & LT ~= 0 and s.met then
      lobby.writing = true
      C.net_chat(true)
      return
    end
    if p & BACK ~= 0 then
      sound(LEAVE)
      C.net_stop()
      return back_to(lobby.back)
    end
    if other and other.ready ~= lobby.there_ready then
      lobby.there_ready = other.ready
      say(other.name .. (other.ready and " is ready" or " is not ready yet"))
    end
    if s.state ~= "waiting" then return end
    local ready = s.ready
    if not ready then
      local step = (p & RIGHT ~= 0 and 1 or 0) - (p & LEFT ~= 0 and 1 or 0)
      if step ~= 0 then  -- among the characters of the same half
        local base = lobby.char > HALF and HALF or 0
        local i = lobby.char - base
        repeat i = (i - 1 + step) % HALF + 1 until can_play(i + base)
        lobby.char = i + base
        sound(MOVE)
      end
      if p & (RT | UP | DOWN) ~= 0 and lobby.other_form() then
        lobby.char = lobby.other_form()
        sound(MOVE)
      end
    end
    if p & (OK | TAB) ~= 0 and s.met then
      ready = not ready
      sound(ready and PICK or LEAVE)
    end
    local now = lobby.char .. (ready and " ready" or "")
    if now ~= lobby.sent then  -- the other console shows it at once
      C.net_go(CHARACTERS[lobby.char][1], lobby.diff, ready)
      lobby.sent, s.ready = now, ready
    end
  end
  function lobby.status()  -- the line over the lobby
    local s = lobby.state or {}
    if s.state == "starting" then return "Starting Run..." end
    if not s.met then return s.slot == 0 and "Waiting for other players" or "Joining lobby" end
    return s.ready and "Waiting for " .. s.there.name or "Waiting For Game To Start"
  end

  local function text(s, x, y, r, g, b)
    for _, d in ipairs({{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) do Isaac.RenderScaledText(s, x + d[1], y + d[2], 1, 1, 0, 0, 0, 1) end
    Isaac.RenderScaledText(s, x, y, 1, 1, r or 1, g or 1, b or 1, 1)
  end
  local plain = {}  -- the screens without REP+'s art
  function plain.menu(t)
    t[1] = "PLAY ONLINE!"
    for i, s in ipairs(ITEMS) do t[#t + 1] = (i == lobby.item and "> " or "  ") .. s .. (lobby.can(i) and "" or " (not available)") end
    return "A: choose   B: back"
  end
  function plain.list(t)
    t[1] = "PUBLIC MATCHES"
    for i, h in ipairs(lobby.hosts) do
      t[#t + 1] = (i == lobby.row and "> " or "  ") .. h.name .. " (" .. h.ip .. "), " .. (h.same and MODES[h.difficulty] or "another version")
    end
    if #lobby.hosts == 0 then t[2] = "  " .. (lobby.why or "Searching for lobbies...") end
    return "A: join   X: create a game   B: back"
  end
  function plain.create(t)
    t[1], t[2] = "CREATE A LOBBY", "> Difficulty: < " .. MODES[lobby.diff] .. " >"
    return "A: create   B: back"
  end
  function plain.room(t)
    local s = lobby.state or {}
    t[1], t[2], t[3] = "LOBBY", lobby.status(), "> Your character: < " .. CHARACTERS[lobby.char][2] .. " >" .. (s.ready and " READY" or "")
    if s.there then t[4] = "  " .. s.there.name .. ": " .. name_of(s.there.character) .. (s.there.ready and " READY" or "") end
    if s.slot == 0 then t[#t + 1] = "  " .. (C.net_ip() or "no network") .. ", " .. MODES[lobby.diff] end
    for _, line in ipairs(lobby.log) do t[#t + 1] = "    " .. line end
    if lobby.writing then t[#t + 1] = "Chat: " .. select(2, C.net_chat("look")) .. "_" end
    return "Left / right: change   A: ready   L: chat   B: leave"
  end

  C.net_lobby_fn(function(pressed)
    if not pressed then
      if not lobby.screen then
        if LINK and not (art and art.have()) then text("L + R: LAN co-op", 24, 12) end
        return false
      end
      if pretty() then return true, art.draw(lobby) end
      local t = {}
      local help = plain[lobby.screen](t)
      t[#t + 1] = lobby.note or help
      for i, s in ipairs(t) do
        text(s, Isaac.GetScreenWidth() / 2 - 130, 50 + 16 * i, 1, 1, s:sub(1, 1) == ">" and 0.4 or 1)
      end
      return true
    end
    lobby.tick = lobby.tick + 1
    if not lobby.screen then
      if pressed & OPEN == 0 then return false end
      lobby.item, lobby.note = FIRST, nil
      show("menu")
      return true
    end
    if lobby.slide < 1 then lobby.slide, pressed = math.min(1, lobby.slide + 1 / SLIDE), 0 end
    if lobby.screen == "closed" then
      if lobby.slide < 1 then return true end
      lobby.screen = nil
    else
      screens[lobby.screen](pressed & ~OPEN)
    end
    if not lobby.screen and lobby.after then lobby.after() lobby.after = nil end
    return true  -- also on the frame it closes: that button is not the menu's
  end)
  C.net_lobby_test = lobby  -- for the host test
end)(C)
