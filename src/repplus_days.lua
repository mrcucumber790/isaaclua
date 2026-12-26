---------------------------------------------------------------- Repentance+: the special daily runs
-- Follows src/repplus.lua in the same chunk. The native half is src/repplus_days.inc (C.repplus_day). Christmas = seed effect 54
-- of REP+ 1.9.7.22, set by the daily of 25 December: six presents (894.0-5) lie about the floor, are carried to the tree of the
-- first room (960.10) and raise a stat each; six of them give an item. The numbers are the exe's.
;(function()
  local M = setmetatable({Name = "isaac-repplus-days"}, Mod_mt)
  local cb = ModCallbacks
  local function always(id, fn, param) Isaac.AddPriorityCallback(M, id, -9000, fn, param) end
  local later = {}                               -- callbacks of a special day, added when the first one is played
  local function on(...) later[#later + 1] = {...} end
  local PRESENT, TREE, TREE_VAR, BEATEN = 894, 960, 10, 99
  local FREE, GIVEN = 3, 16                      -- State of a present
  local WAS_GIVEN = 1 << 42                      -- entity flag: comes from the saved room, lies under the tree
  local HELD = 0x17a0                            -- Entity_Player: the lifted entity
  local STAT = {[0] = CacheFlag.CACHE_DAMAGE, CacheFlag.CACHE_FIREDELAY, CacheFlag.CACHE_RANGE, CacheFlag.CACHE_SHOTSPEED,
                CacheFlag.CACHE_SPEED, CacheFlag.CACHE_LUCK}
  local GIFTS = {544, 362, 530, 658, 150, 436, 515, 418}  -- by floor
  local XMAS = "gfx/promo/xmas/"
  local given, entry, rewind = {0, 0, 0, 0, 0, 0}, nil, false
  local mode                                     -- "xmas", "crime" or nil; asked at every new run and room

  local function ask_mode()
    mode = REPENTANCE_PLUS and C.repplus_day() or nil
    if mode and later then
      local t = later
      later = nil
      for _, c in ipairs(t) do always(table.unpack(c)) end
    end
  end

  local function level() return Game():GetLevel() end
  local function room() return Game():GetRoom() end
  local function same(a, b) return a and b and GetPtrHash(a) == GetPtrHash(b) end
  local function xmas() return mode == "xmas" end
  local function players()
    local i, n = -1, Game():GetNumPlayers()
    return function() i = i + 1; if i < n then return Isaac.GetPlayer(i) end end
  end
  local function first_room()
    return level():GetCurrentRoomIndex() == level():GetStartingRoomIndex()
  end
  local function holder(e)
    local p = C.ptr(e)
    for pl in players() do if p and peek(C.ptr(pl), HELD, "p") == p then return pl end end
  end

  -------------------------------- what was given, kept with the run
  local function put_given() C.repplus_day("given", table.unpack(given)) end
  local function save() M:SaveData(Game():GetSeeds():GetStartSeed() .. "," .. table.concat(given, ",")) end
  local function restat(kinds)
    for p in players() do
      for i in pairs(kinds) do p:AddCacheFlags(STAT[i]) end
      p:EvaluateItems()
    end
  end
  local ALL = {[0] = 1, 1, 1, 1, 1, 1}

  -------------------------------- the tree and its presents
  local function spot(e, i)  -- where present i lies around e
    local rng = RNG()
    rng:SetSeed(e.InitSeed, i + 10)
    local a = math.rad((2.5 - i) * 35 - 2 + rng:RandomFloat() * 4)
    local x, y = -math.sin(a) * 60, math.cos(a) * 40
    if e.Type == 102 then return e.Position + Vector(x, y + 30) end
    x = x * (0.9 + rng:RandomFloat() * 0.2)
    y = y * (0.9 + rng:RandomFloat() * 0.2)
    return e.Position + Vector(x, y)
  end
  local function lay(e, parent)
    e:ToNPC().State = GIVEN
    e.Parent = parent
    e.TargetPosition = spot(parent, e.Variant)
  end
  -- the presents near `e` that can be taken: lying there or in the hands of a player who stands there
  local function offered(e, fn)
    local at = e.Position + Vector(0, 10)
    local function near(p) local d = p.Position - at; return (d.X / (66 + p.Size)) ^ 2 + (d.Y / (33 + p.Size)) ^ 2 < 1 end
    for _, x in ipairs(Isaac.FindByType(PRESENT)) do
      local n = x:ToNPC()
      if n and n.State ~= GIVEN and not x:IsDead() then
        local h = holder(x)
        if near(h or x) and (h or x.Visible) and fn(x, h) then return end
      end
    end
  end

  local function tree_init(t)
    local n = t:ToNPC()
    n.State, n.Visible = 3, true  -- one that the room kept comes back unseen until its AI has run
    t:AddEntityFlags(0x44250011 | 0x2008 << 32)
    t:ToNPC():ClearEntityFlags(EntityFlag.FLAG_APPEAR)
    t:GetSprite():Play("Idle", true)
    t:GetData().at = Vector(t.Position.X, t.Position.Y)
    poke(C.ptr(t), 0x384, "u8", 1)  -- invincible
  end
  on(cb.MC_NPC_UPDATE, function(_, t)
    if t.Variant ~= TREE_VAR then return end
    if t.State ~= 3 then tree_init(t) end
    local at = t:GetData().at or t.Position
    t.Velocity = at - t.Position
    local have, n = {}, 0
    for _, p in ipairs(Isaac.FindByType(PRESENT)) do
      if p:HasEntityFlags(WAS_GIVEN) then
        p:ClearEntityFlags(WAS_GIVEN)
        lay(p, t)
        p.Position = p.TargetPosition
      end
      if p:ToNPC().State == GIVEN and same(p.Parent, t) and not have[p.Variant] then have[p.Variant] = true; n = n + 1 end
    end
    if n >= 6 then return end
    offered(t, function(p, h)
      local v = p.Variant
      if have[v] or v > 5 then return end
      if h then C.repplus_day("drop", C.ptr(h)) end
      SFXManager():Play(SoundEffect.SOUND_1UP or 1)
      lay(p, t)
      have[v] = true; n = n + 1
      given[v + 1] = given[v + 1] + 1
      put_given(); save(); restat({[v] = 1})
      if n == 6 then
        local st = level():GetStage()
        local rng = t:GetDropRNG()
        local item = GIFTS[st] or GIFTS[(rng:Next() & 7) + 1]
        Game():Spawn(5, 100, room():FindFreePickupSpawnPosition(at + Vector(0, 80), 0, true), Vector(0, 0), nil, item, rng:Next())
        return true
      end
    end)
  end, TREE)

  local function spawn_tree()
    local r = room()
    if Game():IsGreedMode() or level():GetStage() > 8 or not first_room() then return end
    if #Isaac.FindByType(TREE, TREE_VAR) > 0 then return end
    local rng = RNG()
    rng:SetSeed(r:GetSpawnSeed(), 0x41 % 81)
    local t = Game():Spawn(TREE, TREE_VAR, r:GetGridPosition(65), Vector(0, 0), nil, 0, rng:Next())
    if t:ToNPC() then tree_init(t) end
  end

  -------------------------------- a new floor: six presents in six rooms
  local NO_ROOM = {[5] = true, [8] = true, [10] = true, [0x17] = true, [0x1d] = true}
  local function place_presents()
    local lv, g = level(), Game()
    local stage, kind = lv:GetStage(), lv:GetStageType()
    if stage > 8 or g.Difficulty > 1 then return end
    local list, rooms, start = {}, lv:GetRooms(), lv:GetStartingRoomIndex()
    for i = 0, rooms.Size - 1 do
      local d = rooms:Get(i)
      if d and d.Data and d.SafeGridIndex ~= start and not NO_ROOM[d.Data.Type] then list[#list + 1] = d end
    end
    if #list == 0 then return end
    local rng = RNG()
    rng:SetSeed(math.max(lv:GetDungeonPlacementSeed(), 1), 32)
    for i = #list - 1, 1, -1 do
      local j = rng:RandomInt(i + 1)
      list[i + 1], list[j + 1] = list[j + 1], list[i + 1]
    end
    local count = 6
    if stage == 1 and kind ~= 5 then count = kind == 4 and 6 or 5 end
    for i = 0, count - 1 do
      C.repplus_day("put", rawget(list[i % #list + 1], "_p"), PRESENT, i, 0, rng:Next(), 100)
    end
    if count == 5 then g:Spawn(PRESENT, 5, room():GetGridPosition(42), Vector(0, 0), nil, 0, rng:Next()) end
  end

  always(cb.MC_POST_CURSE_EVAL, function(_, curses)
    ask_mode()
    if not xmas() then return end
    curses = curses & ~LevelCurse.CURSE_OF_LABYRINTH
    if level():GetStage() == 5 and select(9, C.repplus_daily()) == 19 then
      curses = LevelCurse.CURSE_OF_DARKNESS
      for p in players() do if p:HasCollectible(260) then curses = 0 end end
    end
    return curses
  end)

  -------------------------------- Isaac: beaten, he sends Krampus and wants a present
  local function beaten(n)
    local s, r, d = n:GetSprite(), room(), n:GetData()
    if n.State == 3 and not d.hit then
      d.hit = true
      s:Load("gfx/001.000_Player.anm2", true)
      s:Play("Hit", true)
      SFXManager():Play(0x37); SFXManager():Play(0x1e)
      MusicManager():Fadeout(0.08)
      poke(C.ptr(n), 0x308, "vec", r:GetClampedPosition(n.Position, 32))
      n:ClearEntityFlags(EntityFlag.FLAG_NO_STATUS_EFFECTS)
      n:AddEntityFlags(EntityFlag.FLAG_DONT_COUNT_BOSS_HP)
      n.CanShutDoors = false  -- entities2.xml of REP+ says so; the room counts as cleared without him
    end
    n.Velocity = (n.TargetPosition - n.Position) * 0.25
    n.EntityCollisionClass = n.State == 4 and not d.gone and 4 or 0
    if n.State == 3 then
      if s:IsFinished("Hit") then
        SFXManager():Play(0xd9)
        s:Play("DeathTeleport", true)
        n.State, n.StateFrame = 0xd, 60
      end
    elseif n.State == 0xd then
      n.StateFrame = n.StateFrame - 1
      if n.StateFrame <= 0 then
        n.State, n.StateFrame, n.I1 = 4, 0, 0
        Game():Spawn(81, 1, r:GetCenterPos(), Vector(0, 0), n, 1, n:GetDropRNG():Next())
        SFXManager():Play(0x133)
      end
    elseif n.State == 4 then
      if d.taken then
        n.StateFrame = n.StateFrame - 1
        if n.StateFrame == 0 then s:Play("Appear", true) end
        if n.StateFrame == -45 then
          local ending = C.call(C.sym("_ZN15IsaacRepentance4Game14GetChestEndingEb"), "ipi", C.gameptr(), 1)
          Game():End(ending or 3)
        end
        return
      end
      if not r:IsClear() or #Isaac.FindByType(81, 1) > 0 then return end
      n.StateFrame = n.StateFrame + 1
      if n.I1 > 0 then
        n.I1 = n.I1 - 1
        if n.I1 == 0 then
          local rng = n:GetDropRNG()
          local at = r:FindFreePickupSpawnPosition(r:GetRandomPosition(0), 0, true)
          local p = Game():Spawn(PRESENT, rng:RandomInt(6), at, Vector(0, 0), nil, 0, rng:Next())
          p.MaxHitPoints, p.HitPoints = 9999, 9999
          Isaac.Spawn(1000, 15, 0, at, Vector(0, 0), nil)
        end
      elseif n.StateFrame > 30 and #Isaac.FindByType(PRESENT) == 0 then n.I1 = 30 end
      offered(n, function(p, h)
        if h then C.repplus_day("drop", C.ptr(h)) end
        SFXManager():Play(1)
        lay(p, n)
        d.taken, n.StateFrame = true, 10
        s:Play("Appear", true)
        return true
      end)
    end
  end
  on(cb.MC_NPC_UPDATE, function(_, n)
    if n.Variant == 0 and n.SubType == BEATEN and xmas() then beaten(n) end
  end, 102)
  local function beaten_again()  -- the room is entered once more after the fight
    for _, e in ipairs(Isaac.FindByType(102, 0, BEATEN)) do
      local n, s = e:ToNPC(), e:GetSprite()
      n:GetData().hit = true
      s:Load("gfx/001.000_Player.anm2", true)
      s:Play("DeathTeleport", true)
      s:SetLastFrame()
      poke(C.ptr(n), 0x308, "vec", n.Position)
      n:ClearEntityFlags(EntityFlag.FLAG_APPEAR)
      n:AddEntityFlags(EntityFlag.FLAG_DONT_COUNT_BOSS_HP)
      n.CanShutDoors = false
      n.State, n.StateFrame, n.I1 = 4, 0, 0
    end
  end
  on(cb.MC_PRE_SPAWN_CLEAN_AWARD, function()
    local lv = level()
    if xmas() and lv:GetStage() == 10 and lv:GetStageType() == 1 and room():GetType() == RoomType.ROOM_BOSS then return true end
  end)
  on(cb.MC_POST_NPC_DEATH, function(_, n)
    if n.Variant ~= 1 or n.SubType ~= 1 or not xmas() then return end
    local rng = n:GetDropRNG()
    if room():GetType() == RoomType.ROOM_BOSS then
      local p = Game():Spawn(PRESENT, rng:RandomInt(6), room():FindFreePickupSpawnPosition(n.Position, 0, true), Vector(0, 0), nil, 0, rng:Next())
      p.MaxHitPoints, p.HitPoints = 9999, 9999
      SFXManager():Play(0x10a)
    end
  end, 81)
  -- his own item stays away
  on(cb.MC_PRE_ENTITY_SPAWN, function(_, t, v, s, _, _, sp)
    if xmas() and t == 5 and v == 100 and sp and sp.Type == 81 and sp.Variant == 1 and sp.SubType == 1 then return {1000, 15, 0, 0} end
  end)

  -------------------------------- the look
  local function decoration(anm2, anim, pos)
    local e = Isaac.Spawn(1000, 140, 0, pos, Vector(0, 0), nil)
    local s = e:GetSprite()
    s:Load(XMAS .. "backdrop/" .. anm2 .. ".anm2", true)
    s:Play(anim, true)
    return e, s
  end
  local function first_floor_drawings(t)
    local lv = level()
    local kind = lv:GetStageType()
    if lv:GetStage() ~= 1 or kind == 4 or kind == 5 or select(9, C.repplus_daily()) ~= 19 then return end
    local dark = room():GetBackdropType() == 3
    decoration("controls", "Controls", room():GetCenterPos()).Color = dark and Color(0.7, 0.6, 0.6, 1) or Color(1, 1, 1, 1)
    local a = dark and 0.7 or 1
    for i = 0, 5 do
      local e = decoration("controls", "PresentMarker", spot(t, i) + Vector(0, -5))
      e.Color = Color(1, 1, 1, a)
    end
  end
  -- lights and snow on the walls (0x9598c4): by wall tile of 40 units, counted from each corner of the room
  local function wall_details()
    local r = room()
    if r:GetType() == RoomType.ROOM_DUNGEON then return end
    local a, b = r:GetTopLeftPos() - Vector(100, 100), r:GetBottomRightPos() + Vector(100, 100)
    local rng = RNG()
    rng:SetSeed(math.max(r:GetDecorationSeed(), 1), 32)
    for corner = 0, 3 do
      local right, down = corner & 1 == 1, corner & 2 == 2
      local function put(side, tile, anim, frame)
        local x, y = side and 20 or tile * 40 + 20, side and tile * 40 + 20 or 20
        local pos = Vector(right and b.X - x or a.X + x, down and b.Y - y or a.Y + y)
        local inside = Vector(math.min(math.max(pos.X, r:GetTopLeftPos().X + 20), r:GetBottomRightPos().X - 20),
                              math.min(math.max(pos.Y, r:GetTopLeftPos().Y + 20), r:GetBottomRightPos().Y - 20))
        if not r:IsPositionInRoom(inside, 0) then return end  -- L-shaped rooms
        local _, s = decoration("xmas_details", anim, pos)
        if frame then s:SetFrame(anim, frame) end
        s.FlipX, s.FlipY = right, down
        if side then s.Rotation, s.FlipY = -90, not down end
      end
      for tile = 2, 7 do
        for _, side in ipairs({false, true}) do
          if tile == 2 and rng:RandomInt(3) == 0 then
            put(side, tile, "lights" .. (side and (rng:RandomInt(2) == 0 and 4 or 2) or rng:RandomInt(4) + 1))
          elseif (tile == 3 or tile == 5 or tile == 7 and not side) and rng:RandomInt(3) == 0 then
            put(side, tile, "snow", rng:RandomInt(4))
          end
        end
      end
    end
  end
  local flakes = {}
  local function flake(pos)
    local e = Isaac.Spawn(1000, 140, 10, pos, Vector(0, 0), nil)
    local s = e:GetSprite()
    s:Load(XMAS .. "1000.087_snow particle.anm2", true)
    s:Play("Idle" .. math.random(4), true)
    e.DepthOffset = 200
    flakes[#flakes + 1] = {e, math.random() * 1.6 - 0.8, 1.5 + math.random() * 1.5}
  end
  local function fall()
    local low = room():GetBottomRightPos().Y + 60
    for i = #flakes, 1, -1 do
      local f = flakes[i]
      local e = f[1]
      if not e:Exists() then table.remove(flakes, i)
      elseif e.Position.Y > low then e:Remove() table.remove(flakes, i)
      else e.Velocity = Vector(f[2] + 0.5 * math.sin((e.FrameCount + i * 40) / 25), f[3]) end
    end
  end
  local function snow_here()
    return xmas() and room():GetType() ~= RoomType.ROOM_DUNGEON
  end
  on(cb.MC_POST_UPDATE, function()
    fall()
    if snow_here() and math.random(8) == 1 then
      local a, b = room():GetTopLeftPos(), room():GetBottomRightPos()
      flake(Vector(a.X + math.random() * (b.X - a.X), -10))
    end
  end)
  local function poops()
    local r = room()
    for i = 0, r:GetGridSize() - 1 do
      local g = r:GetGridEntity(i)
      if g and g:GetType() == GridEntityType.GRID_POOP and g:GetVariant() == 0 and g.Desc.SpawnSeed % 10 == 0 then
        local s = g:GetSprite()
        s:ReplaceSpritesheet(0, XMAS .. "grid/grid_poop_" .. (g.Desc.SpawnSeed // 10 % 2 + 1) .. ".png")
        s:LoadGraphics()
      end
    end
  end
  local NAMES = {[150] = {"Christmas Love", "Bauble shot"}, [362] = {"Stocking", "Filled with goodies"}, [436] = {"Eggnog", "Tasty!"},
                 [530] = {"Naughty List", "Hopefully you're not on it"}, [544] = {"Candy Cane", "It's sharp!"},
                 [658] = {"North Pole", "Little helpers"}}
  -- the names on the streak of a picked up item (HUD::ShowItemText): asked by the HUD part of src/repplus.lua's own items
  M.names = NAMES
  local shown = {}
  on(cb.MC_POST_PEFFECT_UPDATE, function(_, p)
    if not xmas() then return end
    local q, k = p.QueuedItem.Item, GetPtrHash(p)
    local id = q and q:IsCollectible() and q.ID or nil
    if id and id ~= shown[k] and NAMES[id] then Game():GetHUD():ShowItemText(NAMES[id][1], NAMES[id][2]) end
    shown[k] = id
  end)
  on(cb.MC_POST_PLAYER_UPDATE, function(_, p)  -- a Santa hat, or the crown of the day
    if not xmas() or p:GetData().xmas_hat or p.FrameCount < 1 then return end
    p:GetData().xmas_hat = true
    local t = p:GetPlayerType()
    if t ~= 9 and t ~= 30 and select(9, C.repplus_daily()) ~= 19 then p:AddNullCostume(16) end
  end)

  -------------------------------- runs, floors and rooms
  always(cb.MC_POST_NEW_LEVEL, function()
    ask_mode()
    if C.repplus_day("level") and xmas() then place_presents() end
  end)
  always(cb.MC_POST_NEW_ROOM, function()
    ask_mode()
    if not xmas() then return end
    if rewind and entry then given = entry; put_given(); save(); restat(ALL) end
    rewind, entry = false, {table.unpack(given)}
    spawn_tree()
    beaten_again()
    local t = Isaac.FindByType(TREE, TREE_VAR)[1]
    if t then first_floor_drawings(t) end
    wall_details()
    poops()
    if snow_here() then
      local a, b = room():GetTopLeftPos(), room():GetBottomRightPos()
      for _ = 1, 20 do flake(Vector(a.X + math.random() * (b.X - a.X), a.Y + math.random() * (b.Y - a.Y))) end
    end
  end)
  always(cb.MC_POST_GAME_STARTED, function(_, continued)
    given, entry, rewind, shown = {0, 0, 0, 0, 0, 0}, nil, false, {}
    ask_mode()
    if not mode then return end
    if continued then
      C.repplus_day("level")
      if xmas() and M:HasData() then
        local t = {}
        for n in M:LoadData():gmatch("%d+") do t[#t + 1] = tonumber(n) end
        if t[1] == Game():GetSeeds():GetStartSeed() and #t == 7 then given = {table.unpack(t, 2, 7)} end
      end
    end
    put_given()
    if xmas() then restat(ALL) end
  end)
  on(cb.MC_USE_ITEM, function() if xmas() then rewind = true end end, 422)  -- Glowing Hourglass
end)()

