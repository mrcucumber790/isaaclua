-- The shared run's menus (src/netlobby.lua) as REP+ draws its online ones, from REP+'s own files in the isaac-repplus mod
-- (gfx/ui/repplus/online). Places: REP+'s anm2 nulls and exe (OnlineMenu 0x8eea00, LobbyListMenu 0x8e8a00, OnlineLobby
-- 0x8f2460 of 1.9.7.20), for its 480x270 screen: a smaller one (handheld) gets the whole screen scaled down.
-- Without the link for shared runs (core.net_find) only the first screen is there, and only its files are loaded.
-- Keyboard keys of the art are left out and the console's buttons are drawn in their places.
;(function(C)
  if not (C and C.net_lobby_fn) then return end
  local ACT_BACK, ACT_TAB, ACT_LT, ACT_RT, ACT_OK = 15, 23, 21, 22, 14
  local INK, FADED = {0.212, 0.184, 0.176}, 0.45
  local DIR = "gfx/ui/repplus/online/"
  local spr, font, big = {}, nil, nil
  local loaded  -- nil: not tried yet
  local S, OX, OY = 1, 0, 0  -- the screen's scale and the place of its top left corner

  local function load()
    if not REPENTANCE_PLUS then return false end
    if loaded ~= nil then return loaded end
    loaded = true
    local files = {onlinemenu = "Idle", onlinemenusketches = "Quick Match"}
    if C.net_find then
      files.lobbylistmenu, files.lobbymodeicons, files.createlobbymenu = "Idle", "Icons", "Idle_FriendMatch"
      files.createlobbyboxes, files.onlinelobby = "Medium", "Background"
    end
    for name, anim in pairs(files) do
      local s = Sprite()
      s:Load(DIR .. name .. ".anm2", true)
      if s:IsLoaded() then s:SetFrame(anim, 0) else loaded = false end
      spr[name] = s
    end
    font, big = Font(), Font()
    font:Load("font/repplus/online10.fnt")
    big:Load("font/repplus/mystuff12.fnt")
    loaded = loaded and font:IsLoaded() and big:IsLoaded()
    return loaded
  end

  local function at(x, y) return Vector(OX + x * S, OY + y * S) end
  local function layers(s, list, x, y)
    s.Scale = Vector(S, S)
    for _, l in ipairs(list) do s:RenderLayer(l, at(x or 0, y or 0)) end
  end
  local function icon(action, x, y) C.net_ui("icon", action, OX + x * S, OY + y * S) end
  -- align: 0 left, 0.5 centre
  local function text(f, s, x, y, align, alpha)
    local w = f:GetStringWidthUTF8(s)
    f:DrawStringScaledUTF8(s, OX + (x - w * (align or 0)) * S, OY + y * S, S, S, KColor(INK[1], INK[2], INK[3], alpha or 1), 0, false)
  end
  local function fit(f, s, width)  -- cut to the width
    while #s > 1 and f:GetStringWidthUTF8(s) > width do s = s:sub(1, utf8.offset(s, -1) - 1) end
    return s
  end
  local function wrapped(f, s, x, y, width)  -- centred lines, the first one a line higher if there are more (0x8efa50)
    local t = {""}
    for word in s:gmatch("%S+") do
      local more = t[#t] == "" and word or t[#t] .. " " .. word
      if t[#t] ~= "" and f:GetStringWidthUTF8(more) >= width then t[#t + 1] = word else t[#t] = more end
    end
    local h = f:GetLineHeight()
    if #t > 1 then y = y - h end
    for i, line in ipairs(t) do text(f, line, x, y + (i - 1) * h, 0.5) end
  end

  local DESCRIPTORS = {"Jump right into the first online match available!", "Browse the list of public matches or create your own!",
                       "Create and play online matches with your friends!", "Compete solo or in groups for daily ranking!", "There's options!"}
  local SKETCHES = {"Quick Match", "Public Match", "Friend Match", "Daily Run", "Options"}
  local ITEM_LAYERS = {1, 2, 3, 12, 14}
  local draw = {}
  function draw.menu(m)
    local s = spr.onlinemenu
    s.Color = Color(1, 1, 1, 1)
    layers(s, {5, 6, 7, 9, 11, 19, 20, 15, 0, 13, 16})
    for i, l in ipairs(ITEM_LAYERS) do
      if not m.can(i) then
        s.Color = Color(1, 1, 1, 0.4)
        layers(s, {l})
        s.Color = Color(1, 1, 1, 1)
      else
        layers(s, {l})
      end
    end
    s:SetLayerFrame(4, m.item - 1)
    layers(s, {4})
    wrapped(font, m.note or DESCRIPTORS[m.item], 328, 77, 160)
    spr.onlinemenusketches:SetFrame(SKETCHES[m.item], m.tick // 2 % 10)
    layers(spr.onlinemenusketches, {0}, 287, 98)
    icon(ACT_BACK, 436, 244)
  end

  local LIST_Y, ROW = 63, 16
  function draw.list(m)
    local s = spr.lobbylistmenu
    s:SetFrame("Idle", 0)
    layers(s, {8, 9, 10, 11, 12, 15, 0, 1, 7, 18, 2})
    icon(ACT_LT, 33, 67) icon(ACT_TAB, 42, 93) icon(ACT_RT, 45, 121) icon(ACT_BACK, 404, 233)
    if #m.hosts == 0 then
      wrapped(big, m.note or m.why or "No lobbies found", 242, 130, 160)
      return
    end
    for i, h in ipairs(m.hosts) do
      local y, alpha = LIST_Y + (i - 1) * ROW, h.same and 1 or FADED
      spr.lobbymodeicons:SetFrame("Icons", h.difficulty)
      layers(spr.lobbymodeicons, {0}, 172, y)
      text(font, fit(font, h.name, 85), 192, y + 2, 0, alpha)
      text(font, "1 / 2", 290, y + 2, 0, alpha)
      if i == m.row then
        s:SetFrame("Cursor", 0)
        layers(s, {3}, 152, y - 1)
      end
    end
    local h = m.hosts[m.row]
    if not h then return end
    text(big, fit(big, h.name, 108), 405, 50, 0.5)
    text(font, m.modes[h.difficulty], 405, 76, 0.5)
    text(font, "In Lobby", 405, 94, 0.5)
    text(font, "1 / 2 Players", 405, 112, 0.5)
    text(font, h.ip, 405, 130, 0.5)
    if m.note or not h.same then wrapped(font, m.note or "Another version of isaaclua", 405, 156, 108) end
  end

  function draw.create(m)
    spr.createlobbymenu:SetFrame(m.public and "Idle" or "Idle_FriendMatch", 0)  -- the heading
    layers(spr.createlobbymenu, {3, 4, 5, 6, 7, 8, 0, 1})
    local s = spr.createlobbyboxes
    s:SetFrame("Medium", 0)
    s:SetLayerFrame(1, 1) s:SetLayerFrame(2, m.diff + 1)
    layers(s, {0, 1, 2, 10}, 97, 84)
    layers(s, {0, 3}, 230, 84)
    s:SetFrame("Small", 0)
    layers(s, {0}, 358, 164)
    icon(ACT_BACK, 60, 214) icon(ACT_TAB, 412, 228)
    if m.note then wrapped(big, m.note, 220, 226, 260) end
  end

  local FILES = {[0] = "Isaac", "Magdalene", "Cain", "Judas", "Bluebaby", "Eve", "Samson", "Azazel", "Lazarus", "Eden", "TheLost", [13] = "Lilith",
                 [14] = "Keeper", [15] = "Apollyon", [16] = "TheForgotten", [18] = "Bethany", [19] = "Jacob"}
  local portrait
  local function set_portrait(id)
    if id == portrait then return end
    portrait = id
    local tainted = {[35] = 16, [36] = 18, [37] = 19, [32] = 13, [33] = 14, [34] = 15}
    local file = id < 21 and FILES[id] or FILES[tainted[id] or id - 21] .. "_b"
    spr.onlinelobby:ReplaceSpritesheet(42, "gfx/ui/stage/PlayerPortrait_" .. file .. ".png")
    spr.onlinelobby:LoadGraphics()
  end
  function draw.room(m)
    local s, st = spr.onlinelobby, m.state or {}
    local X, Y = 24, 4  -- "Background" is moved by that as a whole
    set_portrait(m.characters[m.char][1])
    s:SetFrame("Background", 0)
    layers(s, {54, 55, 56, 9, 10, 39, 42})
    s:SetLayerFrame(36, st.slot or 0)
    layers(s, {36})
    text(font, fit(font, st.name or "", 110), 79 + X, 16 + Y, 0.5)
    text(big, m.characters[m.char][2], 79 + X, 126 + Y, 0.5)
    if st.ready then
      s:SetLayerFrame(5, 1)
      layers(s, {5})
      icon(ACT_TAB, 50 + X, 180 + Y)
    else
      layers(s, {3, 4})
      if m.other_form() then
        layers(s, {7})
        icon(ACT_RT, 15 + X, 54 + Y)
      end
      if st.met then
        layers(s, {5})
        icon(ACT_TAB, 44 + X, 169 + Y)
      end
    end
    icon(ACT_BACK, 405 + X, 245 + Y)
    -- the other player's paper: PositionPlayer1
    local px, py, there = 161 + X, -10 + Y, st.there
    s:SetFrame("PlayerInfo", 0)
    layers(s, {0}, px, py)
    if there then
      if there.ready then layers(s, {5}, px, py) end
      local i = m.index_of(there.character) or 0
      s:SetLayerFrame(2, i > #m.characters // 2 and i + 1 or i)  -- frames 0 and 18: a question mark
      s:SetLayerFrame(36, 1 - (st.slot or 0))
      layers(s, {2, 36}, px, py)
      text(font, fit(font, there.name, 74), px + 53, py + 67, 0.5)
    else
      s:SetLayerFrame(2, 0)
      s.Color = Color(1, 1, 1, 0.4)
      layers(s, {2}, px, py)
      s.Color = Color(1, 1, 1, 1)
    end
    text(font, m.status(), 301 + X, 97 + Y, 0.5)
    for i, line in ipairs(m.log) do text(font, fit(font, line, 236), 181 + X, 171 + Y - (#m.log - i) * 13) end
    if m.writing then
      local line = select(2, C.net_chat("look"))
      while #line > 1 and font:GetStringWidthUTF8(line) > 225 do line = line:sub(utf8.offset(line, 2)) end
      text(font, "> " .. line .. "_", 181 + X, 184 + Y)
    elseif there then
      icon(ACT_LT, 188 + X, 191 + Y)
      text(font, "Chat", 200 + X, 184 + Y)
    end
    s:SetFrame("Mode", 0)
    s:SetLayerFrame(12, st.slot == 1 and (there and there.difficulty or m.diff) or m.diff)
    if st.slot ~= 1 or there then layers(s, {11, 12}, 176 + X, 225 + Y) end
    text(font, "Address: " .. (C.net_ip() or "no network"), 34, 216)
    text(font, fit(font, "isaaclua " .. (C.version or ""), 150), 34, 230)
  end

  -- "closed" is the main menu itself; the screens lie side by side, as deep as they are in the menus
  local DEPTH = {closed = 0, menu = 1, list = 2, create = 3, room = 4}
  -- -> where the main menu's papers are now, nil: out of sight
  local function screen(m)
    local w, h = Isaac.GetScreenWidth(), Isaac.GetScreenHeight()
    S = math.min(w / 480, h / 270)
    OY = (h - 270 * S) / 2
    local left = (1 - m.slide) ^ 3  -- fast at first
    local dir = DEPTH[m.screen] >= DEPTH[m.prev or "closed"] and 1 or -1
    local menu_x
    local function one(name, x)
      if math.abs(x) >= w then return end
      if name == "closed" then menu_x = x return end
      OX = (w - 480 * S) / 2 + x
      draw[name](m)
    end
    one(m.screen, left * dir * w)
    if m.slide < 1 and m.prev and m.prev ~= m.screen then one(m.prev, (left - 1) * dir * w) end
    return menu_x
  end
  -- the main menu's list (repplus.lua): ONLINE where the loader has DAILY RUN. Only this is loaded with the main menu,
  -- the rest when the menus are opened
  local item
  local function have()
    if not REPENTANCE_PLUS then return false end
    if item == nil then
      item = Sprite()
      item:Load(DIR .. "gamemenu.anm2", true)
      if item:IsLoaded() then item:SetFrame("Idle", 0) else item = false end
    end
    return item ~= false
  end
  function _isaaclua_online_item(x, y)  -- main.c's kDailyItemX, kDailyItemY
    if not have() then return false end
    item:RenderLayer(3, Vector(x - 184, y - 94))
    return true
  end
  C.net_lobby_art = {have = have, load = load, draw = screen}
end)(C or core)
