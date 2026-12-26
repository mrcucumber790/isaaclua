---------------------------------------------------------------- Repentance+: the "crime" daily of 19 November 2026
-- Follows src/repplus_days.lua in the same chunk. Seed effect 80 of REP+ 1.9.7.22 (class CrimeMode): guns with ammo, a wanted
-- level that brings the police, cars, theft in shops. The numbers are the exe's. The native half (police sprites, shop prices, the
-- car's empty AI and its place in a saved room) is in src/repplus_days.inc.
;(function()
  local M = setmetatable({Name = "isaac-repplus-crime"}, Mod_mt)
  local cb = ModCallbacks
  local later, active = {}, false
  local function on(id, fn, param, priority) later[#later + 1] = {id, priority or -9000, fn, param} end
  local DIR = "gfx/promo/crime/"
  local GUN_PICKUP, AMMO_PICKUP, CAR, CAR_VAR, HOLDER = 420, 421, 965, 1, 140  -- effect 140: an empty one that takes any drawing
  local ZERO = Vector(0, 0)

  -- damage, rate, shot speed and range are factors; kick: how hard it throws the player back; at: where the bullet starts
  local GUN = {
    {name = "Pistol", tag = "Pew pew!", file = "pistol", damage = 1.33, rate = 1, speed = 2.5, range = 2.5, scale = 0.85,
     want = 0.005, tear = 13, at = {15, 0}, max = 96, add = 16, weight = 0, extra = 0, kick = 1, flash = "small",
     muzzle = {{0, 4}, {18, -4}, {1, -25}, {-18, -6}}},
    {name = "Shotgun", tag = "KABLOW!", file = "shotgun", damage = 1.25, rate = 0.33, speed = 2.5, range = 1.5, scale = 0.85,
     want = 0.01, tear = 13, spread = 20, at = {5, -3}, max = 48, add = 8, weight = 75, extra = 2, kick = 6, flash = "shotgun",
     muzzle = {{0, 12}, {28, -2}, {1, -26}, {-28, -4}}},
    {name = "SMG", tag = "RATATATA!", file = "smg", damage = 0.75, rate = 4, speed = 2.5, range = 1.15, scale = 0.75,
     want = 0.0035, tear = 13, spread = 15, mass = 0.25, at = {20, 20}, max = 288, add = 48, weight = 75, extra = 2, kick = 1,
     flash = "smg", muzzle = {{-1, 9}, {20, -3}, {1, -30}, {-20, -4}}},
    {name = "Grenade Launcher", tag = "KABOOM!", file = "grenadelauncher", damage = 8, rate = 0.25, speed = 1, range = 0.5,
     scale = 1.2, want = 0.03, tear = 23, flags = 1 << 12, accel = 1, fall = -10, at = {20, 0}, max = 36, add = 6, weight = 50,
     extra = 2, kick = 10, flash = "launcher", muzzle = {{0, 14}, {28, -3}, {0, -26}, {-28, -2}}},
  }
  -- police by wanted level: type, variant, weight; each level adds its row
  local POLICE = {{{10, 1, 1}, {208, 0, 0.5}}, {{284, 0, 1}, {12, 0, 1}, {244, 0, 0.75}, {208, 1, 0.75}},
                  {{227, 0, 1}, {89, 0, 0.75}, {209, 0, 1}}, {{39, 0, 1}, {86, 0, 1}, {56, 0, 1}}, {{204, 0, 0.75}, {219, 0, 1}}}
  local CHIEF = {{}, {}, {{405, 0, 0.15}}, {{63, 0, 1}, {20, 0, 0.15}, {404, 0, 0.15}}, {{66, 0, 0.15}, {43, 0, 0.15}}}
  local ON_FOOT = {[244] = true, [56] = true, [219] = true, [209] = true}
  local NOT_IN_POOLS = {105, 489, 609, 284, 283, 533, 316, 237, 48, 336, 572, 462, 704, 628, 437, 69, 299, 622, 260, 672}
  local GUNS_ON_FLOOR = {[0] = -1, 0, 0, 1, 1, 2, 2, 3, 3}  -- the last gun that lies in the first room
  local PLACES = {{{0, 0}}, {{-40, 0}, {40, 0}}, {{-80, 0}, {0, 0}, {80, 0}}, {{-80, 40}, {-40, 0}, {40, 0}, {80, 40}}}

  local function level() return Game():GetLevel() end
  local function room() return Game():GetRoom() end
  local function same(a, b) return a and b and GetPtrHash(a) == GetPtrHash(b) end
  local rng = RNG()
  local function roll(n) return n > 0 and rng:RandomInt(n) or 0 end
  local function chance() return rng:RandomFloat() end
  local function on_floor_start()
    return level():GetCurrentRoomIndex() == level():GetStartingRoomIndex() and room():GetType() ~= RoomType.ROOM_DUNGEON
  end
  local function clamp(x, a, b) return x < a and a or x > b and b or x end

  local ids = {}
  local function sound_id(name)
    if not ids[name] then ids[name] = Isaac.GetSoundIdByName("Crime " .. name) end
    return ids[name]
  end
  local function play(name, volume, pitch, loop)
    local id = sound_id(name)
    if id and id > 0 then SFXManager():Play(id, volume or 1, 2, loop or false, pitch or 1) end
  end
  local function drawing(anm2, anim, pos, vel)
    local e = Isaac.Spawn(1000, HOLDER, 11, pos, vel or ZERO, nil)
    local s = e:GetSprite()
    s:Load(anm2, true)
    s:Play(anim, true)
    e:ClearEntityFlags(EntityFlag.FLAG_APPEAR)
    return e, s
  end

  -------------------------------- the state of the run
  local wanted, events, blink, cooldown = 0, {}, 0, 0
  local arms = {}                                -- by player: own (bit set), gun (1..4 or 0), ammo[1..4], car (HP of the driven one)
  local function arm(p)
    local n = 0
    for i = 0, Game():GetNumPlayers() - 1 do if same(Isaac.GetPlayer(i), p) then n = i end end
    if not arms[n] then arms[n] = {own = 0, gun = 0, ammo = {0, 0, 0, 0}, car = 0} end
    return arms[n], n
  end
  local function save()
    local t = {Game():GetSeeds():GetStartSeed(), string.format("%.4f", wanted), rng:GetSeed()}
    for i = 0, Game():GetNumPlayers() - 1 do
      local a = arm(Isaac.GetPlayer(i))
      for _, v in ipairs({a.own, a.gun, a.ammo[1], a.ammo[2], a.ammo[3], a.ammo[4], math.floor(a.car)}) do t[#t + 1] = v end
    end
    M:SaveData(table.concat(t, ","))
  end
  local function load()
    if not M:HasData() then return end
    local t = {}
    for v in M:LoadData():gmatch("[^,]+") do t[#t + 1] = tonumber(v) or 0 end
    if t[1] ~= Game():GetSeeds():GetStartSeed() then return end
    wanted = t[2]
    rng:SetSeed(math.max(math.tointeger(t[3]) or 1, 1), 35)
    for i = 4, #t - 6, 7 do
      local function n(k) return math.floor(t[i + k]) end
      arms[(i - 4) // 7] = {own = n(0), gun = n(1), ammo = {n(2), n(3), n(4), n(5)}, car = n(6)}
    end
  end

  -------------------------------- the wanted level (0x42aaa0) and the police it calls (0x42c510)
  local function queue(count, delay, follow)
    local slots = {}
    for i = 0, DoorSlot.NUM_DOOR_SLOTS - 1 do if room():GetDoor(i) then slots[#slots + 1] = i end end
    if #slots == 0 then return end
    local slot, tier = slots[roll(#slots) + 1], clamp(math.floor(wanted), 1, 5)
    local by_car = wanted >= 3 and roll(3) == 0
    local kind = room():GetType()
    local chief = wanted >= 3 and roll(5) == 0 and level():GetStage() >= 3 and kind ~= RoomType.ROOM_SHOP and
                  kind ~= RoomType.ROOM_ERROR and kind ~= RoomType.ROOM_BOSS and kind ~= RoomType.ROOM_SECRET
    local function pick(rows)
      local list, sum = {}, 0
      for i = 1, tier do for _, e in ipairs(rows[i]) do list[#list + 1] = e; sum = sum + e[3] end end
      local x = chance() * sum
      for _, e in ipairs(list) do x = x - e[3]; if x <= 0 then return e end end
      return list[#list]
    end
    local at = Game():GetFrameCount() + delay
    events[#events + 1] = {at = at, slot = slot, follow = follow}
    at = at + 60
    for _ = 1, count do
      local e = chief and pick(CHIEF)
      local boss = e and true
      chief, e = false, e or pick(POLICE)
      local car = by_car and not boss and not ON_FOOT[e[1]]
      if car then by_car = false end
      events[#events + 1] = {at = at, slot = slot, follow = follow, who = e, car = car}
      at = at + 8
    end
  end
  local function want(amount, at_least_one)
    local old = wanted
    local d = amount > 0 and amount / (1 + old * 0.15) or amount / math.max(1 - old * 0.15, 0.1)
    wanted = clamp(old + d, at_least_one and 1 or 0, 6)
    if amount > 0 then
      if math.floor(wanted) > math.floor(old) then
        wanted = math.max(wanted, math.floor(wanted) + 0.25)
        if blink >= 0 then blink = 56 end
        if math.floor(old) == 0 then queue(2, 5, true) end
      end
      cooldown = 20
    elseif math.floor(old) > wanted then blink = -10 end
  end
  local INWARD = {[0] = Vector(1, 0), Vector(0, 1), Vector(-1, 0), Vector(0, -1)}  -- by Direction
  local new_car
  local function arrive(ev)
    local door = room():GetDoor(ev.slot)
    if not door then return end
    if not ev.who then play("siren") return end
    if door:GetVariant() == 7 then door:TryBlowOpen(true, nil)
    elseif not door:IsOpen() then
      door:Open()
      SFXManager():Play(0x24)
      ev.shut = Game():GetFrameCount() + 9
    end
    local into = INWARD[door.Direction] or Vector(0, 1)
    local pos, vel = door.Position + into * 10, into * (5 + 5 * chance())
    C.repplus_day("police", true)
    local e = Game():Spawn(ev.who[1], ev.who[2], pos, vel, nil, 0, math.max(rng:Next(), 1))
    C.repplus_day("police", false)
    e:GetData().police = true
    e:ClearEntityFlags(EntityFlag.FLAG_APPEAR)
    if ev.car then
      local c = new_car(pos, into, 1, 75)
      c:GetData().driver = e
      c.Velocity = into * 8
    end
  end
  local shutting = {}
  on(cb.MC_POST_UPDATE, function()
    local now = Game():GetFrameCount()
    if blink > 0 then blink = blink - 1 elseif blink < 0 then blink = blink + 1 end
    if cooldown > 0 then cooldown = cooldown - 1 elseif wanted > 0 then want(-1 / 1500, false) end
    for i = #events, 1, -1 do
      local ev = events[i]
      if ev.at > now + 600 then ev.at = now end  -- the clock went back
      if ev.at <= now then
        table.remove(events, i)
        arrive(ev)
        if ev.shut then shutting[#shutting + 1] = ev end
      end
    end
    for i = #shutting, 1, -1 do
      if shutting[i].shut <= now then
        local door = room():GetDoor(shutting[i].slot)
        if door and not room():IsClear() then door:Close(true) end
        table.remove(shutting, i)
      end
    end
  end)

  -------------------------------- guns
  local STATS = CacheFlag.CACHE_DAMAGE | CacheFlag.CACHE_FIREDELAY | CacheFlag.CACHE_SHOTSPEED | CacheFlag.CACHE_RANGE
  local function select_gun(p, g)
    local a = arm(p)
    if a.gun == g then return end
    a.gun = g
    p:AddCacheFlags(STATS)
    p:EvaluateItems()
  end
  local function add_ammo(a, g, n) a.ammo[g] = g == 1 and GUN[1].max or clamp(a.ammo[g] + n, 0, GUN[g].max) end
  local function next_gun(p)
    local a = arm(p)
    for i = 0, 2 do
      local g = (a.gun + i) % 4 + 1
      if a.own & 1 << g ~= 0 and (g == 1 or a.ammo[g] > 0) then
        select_gun(p, g)
        play("weapon switch")
        return
      end
    end
  end
  on(cb.MC_EVALUATE_CACHE, function(_, p, flag)
    local g = GUN[arm(p).gun]
    if not g then return end
    if flag == CacheFlag.CACHE_DAMAGE then p.Damage = p.Damage * g.damage
    elseif flag == CacheFlag.CACHE_FIREDELAY then p.MaxFireDelay = 30 / (30 / (p.MaxFireDelay + 1) * g.rate) - 1
    elseif flag == CacheFlag.CACHE_SHOTSPEED then p.ShotSpeed = p.ShotSpeed * g.speed
    elseif flag == CacheFlag.CACHE_RANGE then p.TearRange = p.TearRange * g.range end
  end, nil, 9000)

  local FACE = {[Direction.LEFT] = 4, [Direction.UP] = 3, [Direction.RIGHT] = 2, [Direction.DOWN] = 1}
  local AIM = {Vector(0, 1), Vector(1, 0), Vector(0, -1), Vector(-1, 0)}
  local function face_of(v) return math.abs(v.X) > math.abs(v.Y) and (v.X > 0 and 2 or 4) or v.Y >= 0 and 1 or 3 end
  local HAND = Vector(0, -6)  -- the gun is held this high
  local flashes = {}
  local function shot(p, dir)  -- once for all the bullets of a shot
    local a = arm(p)
    local g = GUN[a.gun]
    if a.gun ~= 1 then add_ammo(a, a.gun, -1) end
    play(g.file .. " shot")
    local face = face_of(dir)
    local d = p:GetData()
    d.crime_face, d.crime_face_until = face, p.FrameCount + 15
    local m = g.muzzle[face]
    local anim = g.flash == "smg" and "Flash" .. math.random(0, 3) or "Flash"
    local e, s = drawing(DIR .. "guns/muzzle_flash_" .. g.flash .. ".anm2", anim, p.Position + (Vector(m[1], m[2]) + HAND) / 0.65, p.Velocity)
    s.Rotation = dir:GetAngleDegrees()
    e.DepthOffset = face == 3 and -5 or 20
    flashes[#flashes + 1] = e
    p.Velocity = p.Velocity - AIM[face] * g.kick
    for _, n in ipairs(Isaac.GetRoomEntities()) do
      if n:IsActiveEnemy(false) and n:CanShutDoors() then want(g.want, false) break end
    end
    if a.gun ~= 1 and a.ammo[a.gun] <= 0 then d.crime_empty = true end
  end
  local function shape(t, g, dir)  -- 0xa16840
    t:ChangeVariant(g.tear)
    local s = t:GetSprite()
    s:Load(DIR .. (g.tear == 23 and "grenade tear" or "bullet tear") .. ".anm2", true)
    t.Scale = math.max(t.Scale * g.scale, 0.01)
    t:ResetSpriteScale()
    if g.flags then t:AddTearFlags(BitSet128(g.flags, 0)) end
    if g.fall then t.FallingSpeed = g.fall end
    if g.accel then t.FallingAcceleration = g.accel end
    if g.spread then t.Velocity = t.Velocity:Rotated((chance() * 2 - 1) * g.spread) end
    if g.mass then t.Mass = t.Mass * g.mass end
    t.Position = t.Position + Vector(dir.X * g.at[1], dir.Y * g.at[2])
    t:GetData().bullet = true
    s.Rotation = t.Velocity:GetAngleDegrees()
  end
  local nested = false
  on(cb.MC_POST_FIRE_TEAR, function(_, t)
    if nested then return end
    local p = t.SpawnerEntity and t.SpawnerEntity:ToPlayer()
    local a = p and arm(p)
    local g = a and GUN[a.gun]
    if not g then return end
    local vel, pos = t.Velocity, t.Position
    if vel:Length() < 0.01 then return end
    local dir, d = vel:Normalized(), p:GetData()
    if d.crime_shot ~= p.FrameCount then
      d.crime_shot = p.FrameCount
      shot(p, dir)
    end
    if a.gun == 2 then
      nested = true
      for _ = 1, 5 do
        local x = p:FireTear(pos, vel * (0.85 + 0.15 * chance()), true, false, true, p)
        shape(x, g, dir)
      end
      nested = false
    end
    shape(t, g, dir)
  end)
  on(cb.MC_POST_UPDATE, function()
    for i = #flashes, 1, -1 do
      local e = flashes[i]
      if not e:Exists() then table.remove(flashes, i)
      elseif e:GetSprite():IsFinished(e:GetSprite():GetAnimation()) then e:Remove() table.remove(flashes, i) end
    end
  end)

  -- the gun in the hands: turned the way he shoots or looks
  local function hold_gun(p, a)
    local d, g = p:GetData(), GUN[a.gun]
    local e = d.crime_gun
    if e and (not g or not e:Exists() or d.crime_gun_kind ~= a.gun) then
      if e:Exists() then e:Remove() end
      e = nil
    end
    d.crime_gun = e
    if not g then return end
    if not e then
      e = drawing(DIR .. "guns/" .. g.file .. "_held.anm2", "Idle", p.Position)
      e:ToEffect():FollowParent(p)
      e.Parent = p
      d.crime_gun, d.crime_gun_kind = e, a.gun
    end
    local look = p:GetFireDirection()
    local face = (d.crime_face_until or 0) > p.FrameCount and d.crime_face or FACE[look] or FACE[p:GetHeadDirection()] or 1
    if (d.crime_face_until or 0) > p.FrameCount + 15 then d.crime_face_until = 0 end
    e:GetSprite():SetFrame("Idle", face - 1)
    e.DepthOffset = face == 3 and -5 or 15
    e.SpriteOffset = p.SpriteOffset + HAND
    e.Visible = p.Visible and p:IsExtraAnimationFinished()
  end
  local drive_with
  on(cb.MC_POST_PEFFECT_UPDATE, function(_, p)
    local a, d = arm(p), p:GetData()
    if not d.crime_suit then
      d.crime_suit = true
      p:AddNullCostume(Isaac.GetCostumeIdByPath("gfx/characters/crime_suit.anm2"))
    end
    if d.crime_empty then d.crime_empty = nil; next_gun(p) end
    if (d.crime_no_car or 0) > 0 then d.crime_no_car = d.crime_no_car - 1 end
    if Input.IsActionTriggered(ButtonAction.ACTION_DROP, p.ControllerIndex) and p.ControlsEnabled then
      if d.crime_car then drive_with(p, nil) elseif a.gun > 0 then next_gun(p) end
    end
    hold_gun(p, a)
  end)

  -------------------------------- guns and ammo on the floor
  local spotlight
  on(cb.MC_POST_PICKUP_INIT, function(_, k)
    local g = GUN[k.SubType]
    if not g then return end
    local s = k:GetSprite()
    local altar = k.SubType == 1 and level():GetStage() == 1
    s:ReplaceSpritesheet(0, DIR .. "guns/" .. g.file .. (altar and "_altar.png" or "_floor.png"))
    s:LoadGraphics()
    if altar then k.SpriteOffset = Vector(0, 6.5) end
    s:Play("Idle", true)
    k:ClearEntityFlags(EntityFlag.FLAG_APPEAR)
  end, GUN_PICKUP)
  on(cb.MC_POST_PICKUP_UPDATE, function(_, k)
    k.Velocity = k.Velocity * 0.5
    k.EntityCollisionClass = 4
    if k.SubType ~= 1 or level():GetStage() ~= 1 or not on_floor_start() then return end
    -- the first gun: dark, the doors are shut until it is taken (0x6f1d9a)
    for i = 0, DoorSlot.NUM_DOOR_SLOTS - 1 do
      local door = room():GetDoor(i)
      if door and door:IsOpen() then door:Close(true) end
    end
    Game():Darken(1, 2)
    if not (spotlight and spotlight:Exists()) then
      local s
      spotlight, s = drawing(DIR .. "spotlight.anm2", "Idle", k.Position + Vector(-1, -335))
      s.Scale = Vector(0.125, 1)
      spotlight.DepthOffset = 400
    end
  end, GUN_PICKUP)
  local function take_ammo(k)
    k:GetSprite():Play("Collect", true)
    k.EntityCollisionClass = 0
    k:Die()
    play("ammo pickup")
  end
  on(cb.MC_PRE_PICKUP_COLLISION, function(_, k, o)
    local p = o:ToPlayer()
    local g = k.SubType
    if not p or not GUN[g] then return end
    local a = arm(p)
    if a.own & 1 << g ~= 0 or not p:IsExtraAnimationFinished() then return true end
    a.own = a.own | 1 << g
    local up = Sprite()
    up:Load("gfx/005.350_Trinket.anm2", false)
    up:ReplaceSpritesheet(0, DIR .. "guns/" .. GUN[g].file .. "_pickup.png")
    up:LoadGraphics()
    up:Play("Idle", true)
    p:AnimatePickup(up, true, "Pickup")
    Game():GetHUD():ShowItemText(GUN[g].name, GUN[g].tag)
    play(GUN[g].file .. " pickup")
    add_ammo(a, g, GUN[g].add)
    select_gun(p, g)
    for _ = 1, GUN[g].extra do
      local at = room():FindFreePickupSpawnPosition(k.Position, 40, true)
      Game():Spawn(5, AMMO_PICKUP, at, ZERO, nil, g, math.max(rng:Next(), 1))
    end
    local all = true
    for i = 0, Game():GetNumPlayers() - 1 do all = all and arm(Isaac.GetPlayer(i)).own & 1 << g ~= 0 end
    if all then
      k:Remove()
      if spotlight then
        if spotlight:Exists() then spotlight:Remove() end
        spotlight = nil
        for i = 0, DoorSlot.NUM_DOOR_SLOTS - 1 do
          local door = room():GetDoor(i)
          if door and not door:IsOpen() and not door:IsLocked() then door:Open() end
        end
      end
    end
    save()
    return true
  end, GUN_PICKUP)
  on(cb.MC_PRE_PICKUP_COLLISION, function(_, k, o)
    local p, g = o:ToPlayer(), k.SubType
    if not p or not GUN[g] then return end
    local a = arm(p)
    if k:IsDead() then return true end
    if a.ammo[g] >= GUN[g].max then return end
    add_ammo(a, g, GUN[g].add)
    take_ammo(k)
    return true
  end, AMMO_PICKUP)
  on(cb.MC_POST_PICKUP_INIT, function(_, k)
    if GUN[k.SubType] and k:GetSprite():IsPlaying("Appear") then play("ammo spawn", 0.7) end
  end, AMMO_PICKUP)
  local function first_room_guns()
    if not on_floor_start() or not room():IsFirstVisit() then return end
    local last, list = GUNS_ON_FLOOR[math.min(level():GetStage(), 8)] or -1, {}
    for g = 1, last + 1 do
      for i = 0, Game():GetNumPlayers() - 1 do
        if arm(Isaac.GetPlayer(i)).own & 1 << g == 0 then list[#list + 1] = g break end
      end
    end
    local at = room():GetCenterPos() + Vector(0, -40)
    for i, g in ipairs(list) do
      local x = PLACES[#list][i]
      Game():Spawn(5, GUN_PICKUP, at + Vector(x[1], x[2]), ZERO, nil, g, math.max(rng:Next(), 1))
    end
  end

  -------------------------------- kills
  on(cb.MC_ENTITY_TAKE_DMG, function(_, e, _, _, ref)
    local s = ref and ref.Entity
    if not s or not e:ToNPC() then return end
    if s:GetData().bullet or s.Type == 1 and arm(s:ToPlayer()).gun > 0 then e:GetData().crime_gunned = true end
  end)
  on(cb.MC_POST_NPC_DEATH, function(_, n)
    if n.Type == CAR or not n:IsEnemy() or n.MaxHitPoints <= 0 or n:HasEntityFlags(EntityFlag.FLAG_FRIENDLY) then return end
    local d, boss = n:GetData(), n:IsBoss()
    want((d.police and 0.1 or 0.05) + (boss and 0.15 or 0) + (d.crime_run_over and 0.04 or 0),
         d.crime_gunned or d.crime_run_over or false)
    local percent, count = d.police and 30 or 15, 1 + (d.police and roll(3) or 0)
    if boss then
      local k = math.max(Isaac.CountBosses(), 1)
      percent, count = 100 / k, math.max(5 // k, 1)
    end
    if chance() * 100 >= percent then return end
    for _ = 1, count do
      local list, sum = {}, 0
      for i = 0, Game():GetNumPlayers() - 1 do
        local a = arm(Isaac.GetPlayer(i))
        for g = 2, 4 do
          if a.own & 1 << g ~= 0 then
            local w = GUN[g].weight * (a.ammo[g] * 3 > GUN[g].max and 1 or 3)
            list[#list + 1], sum = {g, w}, sum + w
          end
        end
      end
      local x = chance() * sum
      for _, v in ipairs(list) do
        x = x - v[2]
        if x <= 0 then
          local k = Game():Spawn(5, AMMO_PICKUP, n.Position, RandomVector() * (3 * chance()), n, v[1], math.max(rng:Next(), 1))
          k:ToPickup().Timeout = 150
          break
        end
      end
    end
  end)
  on(cb.MC_PRE_NPC_COLLISION, function(_, n, o)
    if n.Type == CAR and n.Variant == CAR_VAR then return true end
    if n.FrameCount < 30 and n:GetData().police and o:GetData().police then return true end
  end)

  -------------------------------- cars (965.1): 0x4d45b0 on
  local cars = {}
  local function car_dir(d) return Vector(math.cos(math.rad(d.angle)), math.sin(math.rad(d.angle))) end
  local function set_up_car(n, dir)
    local d = n:GetData()
    n = n:ToNPC()
    d.angle = dir and dir:GetAngleDegrees() or n:GetDropRNG():RandomFloat() * 360
    d.before, d.cool = ZERO, 0
    n:AddEntityFlags(0x22010001)
    n:ClearEntityFlags(EntityFlag.FLAG_APPEAR)
    n.CanShutDoors = false
    n.State, n.Visible = 4, true  -- a car that waited in its room is unseen until its AI has run
    n.GridCollisionClass = 5
    n.EntityCollisionClass = 2
    n.SplatColor = Color(0, 0, 0, 0)
    if n.HitPoints <= 0 then n.HitPoints = n.MaxHitPoints end
  end
  new_car = function(pos, dir, kind, hp)
    local n = Game():Spawn(CAR, CAR_VAR, pos, ZERO, nil, kind, math.max(rng:Next(), 1))
    set_up_car(n, dir)
    n.HitPoints = hp
    return n
  end
  local engine
  local function engine_sound(x)
    local want_id = x and clamp(math.floor(1 + 5 * x), 1, 6) or nil
    if engine == want_id then return end
    if engine then SFXManager():Stop(sound_id("engine " .. engine)) end
    engine = want_id
    if engine then play("engine " .. engine, 0.6, 1, true) end
  end
  drive_with = function(p, car)
    local d = p:GetData()
    local old = d.crime_car
    if old and old:Exists() then
      old:GetData().driver = nil
      old:ToNPC().I1 = 0
      old.EntityCollisionClass = 2
    end
    d.crime_car = car
    arm(p).car = car and car.HitPoints or 0
    if car then
      car:GetData().driver = p
      car:ToNPC().I1 = 1               -- goes on with him: not kept in the room
      car.EntityCollisionClass = 0
      d.crime_mounted = p.FrameCount
      p.SpriteOffset = Vector(0, -5)
    else
      p.SpriteOffset = ZERO
      d.crime_no_car = 30
      p:SetMinDamageCooldown(45)
      engine_sound(nil)
    end
  end
  local function hurt_car(n, amount)
    local d = n:GetData()
    if d.gone then return end
    n.HitPoints = n.HitPoints - amount
    play("impact", clamp(0.2 + 0.8 * (amount - 0.5) / 3.5, 0.2, 1), 0.9 + math.random() * 0.25)
    for _ = 1, 2 do Isaac.Spawn(1000, 35, 1, n.Position, RandomVector() * (2 + math.random() * 3), n) end
    if n.HitPoints > 0 then return end
    d.gone = true
    local p = d.driver and d.driver:ToPlayer()
    if p then drive_with(p, nil) end
    if d.driver and d.driver:Exists() then d.driver.Velocity = d.driver.Velocity + RandomVector() * 25 end
    want(0.75, true)
    Game():BombExplosionEffects(n.Position, 100, BitSet128(0, 0), Color(1, 1, 1, 1), p or n, 1, true, false)
    SFXManager():Play(0x1e1)
    n:Remove()
  end
  on(cb.MC_ENTITY_TAKE_DMG, function(_, e, amount, flags, ref)
    if e.Variant ~= CAR_VAR then return end
    local d = e:GetData()
    local from = ref and ref.Type or 0
    if flags & DamageFlag.DAMAGE_FIRE ~= 0 or from == 9 or from == 7 then amount = math.min(amount, 1)
    elseif flags & DamageFlag.DAMAGE_EXPLOSION ~= 0 then
      if d.driver and d.driver.Type == 1 then amount = math.min(amount, 5 + e.HitPoints * 0.5) end
    elseif flags & 0x80 ~= 0 then amount = math.min(amount, 2)
    elseif from == 2 or from == 1 then amount = math.min(amount, 5) end
    if e.HitPoints <= 10 then amount = amount * 0.5 end
    d.hit = (d.hit or 0) + amount
    return false
  end, CAR)

  -- the car takes it for him (0x780dbb): only red heart, heart item, invincible and cursed door damage goes through
  on(cb.MC_ENTITY_TAKE_DMG, function(_, e, _, flags)
    local car = e:GetData().crime_car
    if car and car:Exists() and flags & 0x52820 == 0 then return false end
  end, EntityType.ENTITY_PLAYER)

  local BREAKS = {[2] = true, [4] = true, [5] = true, [6] = true, [12] = true, [14] = true, [22] = true, [25] = true, [26] = true, [27] = true}
  local function boosted(p)
    local e = p:GetEffects()
    return e:HasCollectibleEffect(130) or e:HasCollectibleEffect(181) or e:HasCollectibleEffect(77) or e:HasCollectibleEffect(298)
  end
  local function controls(p)
    local function v(a) return Input.GetActionValue(a, p.ControllerIndex) end
    local up, down = math.max(v(2), v(6)), math.max(v(3), v(7))
    if not p.ControlsEnabled then return 0, 0 end
    return up > 0.75 and 1 or down > 0.75 and -1 or 0, clamp(v(1) - v(0), -1, 1)
  end
  local function drive(n)
    n = n:ToNPC()
    local d = n:GetData()
    if not d.angle then set_up_car(n) end
    if d.gone then return end
    cars[GetPtrHash(n)] = n
    if d.cool > 0 then d.cool = d.cool - 1 end
    if d.hit then
      local h = d.hit
      d.hit = nil
      hurt_car(n, h)
      if d.gone then return end
    end
    local who = d.driver
    if who and (not who:Exists() or who:IsDead()) then who, d.driver = nil, nil end
    local p = who and who:ToPlayer()
    local dir, vel, speed = car_dir(d), n.Velocity, n.Velocity:Length()

    -- walls, rocks and doors in the way
    if speed >= 1 then
      local go = vel:Normalized()
      for i = -1, 1 do
        local at = n.Position + go * (16 + speed) + Vector(-go.Y, go.X) * (i * 11)
        local g = room():GetGridEntityFromPos(at)
        if g and BREAKS[g:GetType()] and g.CollisionClass ~= 0 and speed >= 5 then
          if g:Destroy(true) and d.cool <= 0 then d.cool = 5; hurt_car(n, 1) end
          if d.gone then return end
        elseif g and g:GetType() == GridEntityType.GRID_DOOR and speed >= 5 then
          local door = g:ToDoor()
          if door and not door:IsOpen() and not (spotlight and spotlight:Exists()) then door:TryBlowOpen(false, n) end
        end
      end
    end
    local was = d.before:Length()
    if n:CollidesWithGrid() and was >= 5 and speed < was * 0.9 and d.cool <= 0 then
      d.cool = 5
      vel = d.before * -0.4
      hurt_car(n, 1 + 3 * clamp((was - 5) / 10, 0, 1))
      if d.gone then return end
    end

    -- the wheel and the pedal
    local fast = p and boosted(p)
    local accel, steer, top = fast and 1 or 0.5, fast and 8.45 or 6.5, fast and 30 or 15
    local gas, turn = 0, 0
    if p then
      gas, turn = controls(p)
      if room():IsMirrorWorld() then turn = -turn end
    elseif who then
      local v = who.Velocity
      if v:Length() > 0.01 then
        turn = clamp(((v:GetAngleDegrees() - d.angle + 180) % 360 - 180) / 60, -1, 1)
        gas = clamp(0.2 * v:Dot(dir), -1, 1)
      end
    end
    vel = vel + dir * (gas * accel)
    if who then
      local f = clamp(vel:Dot(dir) / 7.5, -1, 1)
      local a = turn * steer * f
      d.angle = (d.angle + a) % 360
      vel = vel:Rotated(a)
      dir = car_dir(d)
    end
    local through = false
    if vel:Length() > 0.01 then  -- the wheels hold: sideways it slides less
      local along = dir * vel:Dot(dir)
      vel = along + (vel - along) * 0.85
      -- an open door ahead pulls the car in line with it
      for i = 0, DoorSlot.NUM_DOOR_SLOTS - 1 do
        local door = p and room():GetDoor(i)
        if door and door:IsOpen() then
          local out, to = INWARD[door.Direction] and INWARD[door.Direction] * -1, door.Position - n.Position
          -- the engine lets only players through an open door, so the car does not touch it
          if out and to:Length() < 70 and math.abs(to:Dot(Vector(-out.Y, out.X))) < 18 then through = true end
          if out and to:Dot(out) > 0 and to:Length() < 120 and vel:Dot(out) > 1 and dir:Dot(out) > 0.5 then
            local side = Vector(-out.Y, out.X)
            local w = 1 - to:Length() / 120
            vel = vel + side * (clamp(to:Dot(side) * 0.1 - vel:Dot(side), -3, 3) * 0.2 * (1 + w))
          end
        end
      end
    end
    n.GridCollisionClass = through and 0 or 5
    if vel:Length() > top then vel = vel:Normalized() * top end
    vel = vel * (p and 0.975 or who and 0.96 or 0.9)
    n.Velocity, d.before = vel, vel
    speed = vel:Length()

    if who then
      who.Position = Vector(n.Position.X, n.Position.Y)
      who.Velocity = p and vel * 0.5 or vel
      if p then
        arm(p).car = n.HitPoints
        engine_sound(clamp(speed / 14.75 * 0.8 + math.abs(gas) * 0.2, 0, 1))
        if p:GetSprite():IsPlaying("Trapdoor") or p:IsDead() then drive_with(p, nil) end
      elseif speed <= 0.75 and n.FrameCount > 15 then d.driver = nil end
    end

    -- run over; get in
    if speed > 1 or not who then
      for _, e in ipairs(Isaac.FindInRadius(n.Position, 40, EntityPartition.ENEMY | EntityPartition.PLAYER)) do
        local near = e.Position:Distance(n.Position) < e.Size + n.Size + 2
        local q = near and e:ToPlayer()
        if q then
          local qd = q:GetData()
          if not who and n.FrameCount > 3 and not (qd.crime_car and qd.crime_car:Exists()) and (qd.crime_no_car or 0) == 0 and not q:IsDead() and
             q:IsExtraAnimationFinished() then
            drive_with(q, n)
            who, p = q, q
          end
        elseif near and not same(e, who) and not same(e, n) and e.Type >= 10 and e.Type < 999 and e.Type ~= CAR and e.HitPoints > 0 and
               speed > 1 and e:IsVulnerableEnemy() then
          local ed = e:GetData()
          if (ed.crime_hit_at or -9) + 3 <= Game():GetFrameCount() then
            ed.crime_hit_at = Game():GetFrameCount()
            if p then ed.crime_run_over = true end
            local dmg = math.min(math.floor(2 * speed), 15)
            e:TakeDamage(dmg, 0, EntityRef(p or n), 3)
            local off = (e.Position - n.Position):Normalized() * 3
            e.Velocity = e.Velocity + off
            if e.HitPoints > dmg then
              n.Velocity = n.Velocity - off
              if d.cool <= 0 then d.cool = 5; hurt_car(n, 2) end
              if d.gone then return end
            end
          end
        end
      end
    end

    -- the look
    local s = n:GetSprite()
    local k = math.floor(((180 - d.angle) % 360) * 16 / 360 + 0.5) & 15
    local anim, frame = "Move" .. (k + 1), who and n.FrameCount % 6 or 0
    s:SetFrame(anim, frame)
    local r = 0.65 + 0.35 * (n.HitPoints / math.max(n.MaxHitPoints, 1)) ^ 2
    n.Color = Color(r, r, r, 1)
    local f = d.front
    if who and not (f and f:Exists()) then
      f = drawing(DIR .. "cars/car_normal_front.anm2", anim, n.Position)
      f:ToEffect():FollowParent(n)
      f.Parent = n
      f.DepthOffset = 25
      d.front = f
    elseif not who and f then
      if f:Exists() then f:Remove() end
      d.front, f = nil, nil
    end
    if f then f:GetSprite():SetFrame(anim, frame); f.Color = n.Color end
    local burns = n.HitPoints <= 10
    if burns and not (d.fire and d.fire:Exists()) then
      d.fire = drawing("gfx/033.010_movable fireplace.anm2", "Idle", n.Position)
      d.fire.DepthOffset = 30
    elseif d.fire and not burns then d.fire:Remove(); d.fire = nil end
    if d.fire then
      d.fire.SpriteScale = Vector(0.6, 0.6)
      d.fire.Position, d.fire.Velocity = n.Position + dir * -15, n.Velocity
    end
  end
  on(cb.MC_NPC_UPDATE, function(_, n) if n.Variant == CAR_VAR then drive(n) end end, CAR)
  on(cb.MC_POST_ENTITY_REMOVE, function(_, e)
    local d = e:GetData()
    if d.front and d.front:Exists() then d.front:Remove() end
    if d.fire and d.fire:Exists() then d.fire:Remove() end
  end, CAR)
  local function cars_on_floor()  -- 0x752b74: one for each player, in rooms not seen yet
    local lv = level()
    local list, rooms, start = {}, lv:GetRooms(), lv:GetStartingRoomIndex()
    local NO = {[5] = true, [7] = true, [8] = true, [0x17] = true, [0x1d] = true}
    for i = 0, rooms.Size - 1 do
      local d = rooms:Get(i)
      if d and d.Data and d.SafeGridIndex ~= start and not NO[d.Data.Type] then list[#list + 1] = d end
    end
    if #list == 0 then return end
    for _ = 1, math.max(Game():GetNumPlayers(), 1) do
      C.repplus_day("put", rawget(list[roll(#list) + 1], "_p"), CAR, CAR_VAR, 0, math.max(rng:Next(), 1), 100)
    end
  end

  -------------------------------- theft (0x6f3c9a, 0x824950): what one cannot pay for goes for what there is
  local stealing
  local function caught(k)
    for _, e in ipairs(Isaac.FindByType(5)) do
      local o = e:ToPickup()
      if o and not same(o, k) and o.Price > 0 and o:Exists() then
        Isaac.Spawn(1000, 15, 0, o.Position + Vector(0, 10), ZERO, nil)
        o.Timeout = 4
      end
    end
    want(1, false)
    play("stealing")
    local keepers = Isaac.FindByType(17)
    if #keepers == 0 then return end
    MusicManager():Fadeout(0.08)
    for _, e in ipairs(keepers) do
      local v = (e.Variant == 3 or e.Variant == 4) and 1 or 0
      local g = Game():Spawn(50, v, e.Position, ZERO, nil, 0, math.max(e.InitSeed, 1))
      g.MaxHitPoints = g.MaxHitPoints / #keepers
      g.HitPoints = g.MaxHitPoints
      e:Remove()
    end
    room():SetClear(false)
    for i = 0, DoorSlot.NUM_DOOR_SLOTS - 1 do
      local door = room():GetDoor(i)
      if door then door:Close(true) end
    end
  end
  on(cb.MC_PRE_PICKUP_COLLISION, function(_, k, o)
    local p = o:ToPlayer()
    if not p or k.Price <= 0 or stealing or p:GetNumCoins() >= k.Price or k:IsDead() or k.Timeout > 0 then return end
    stealing = {k = k, price = k.Price, kind = k.SubType, at = Game():GetFrameCount(), coins = p:GetNumCoins()}
    k.AutoUpdatePrice = false
    k.Price = math.min(stealing.coins, k.Price)
  end, nil, 9000)
  on(cb.MC_POST_UPDATE, function()
    local t = stealing
    if not t then return end
    stealing = nil
    local k = t.k
    local taken = not k:Exists() or k:IsDead() or k:GetSprite():IsPlaying("Collect") or k.SubType ~= t.kind or k.Price == 0 and t.coins > 0
    if taken then caught(k) return end
    k.Price, k.AutoUpdatePrice = t.price, true
  end)

  -- Greed and Super Greed of a shop carry a shotgun (0x47c480)
  local AT = {Vector(0, 1), Vector(1, 0), Vector(0, -1), Vector(-1, 0)}
  on(cb.MC_NPC_UPDATE, function(_, n)  -- the game's own AI is left out here: C.repplus_day("shop")
    if room():GetType() ~= RoomType.ROOM_SHOP or n:IsDead() then return end
    local d, s, g = n:GetData(), n:GetSprite(), GUN[2]
    if n.State == 0 then n.State, n.StateFrame = 4, 0 end
    if not (d.gun and d.gun:Exists()) then
      d.gun = drawing(DIR .. "guns/shotgun_held.anm2", "Idle", n.Position)
      d.gun:ToEffect():FollowParent(n)
      d.gun.Parent = n
    end
    n.Friction = n.Friction * 0.75
    local target = n:GetPlayerTarget()
    if n.State == 4 then
      n:AnimWalkFrame("WalkHori", "WalkVert", 0.1)
      n.Pathfinder:FindGridPath(target.Position, 1.5, 1, true)
      if n.Velocity:Length() > 0.1 then d.face = face_of(n.Velocity) end
      if math.random(50) == 1 then
        n.StateFrame = 0
        n.State = math.random(3) == 1 and Isaac.CountEnemies() < 3 and 13 or 8
      elseif math.random(20) == 1 then n.StateFrame, n.State = 0, 8 end
    elseif n.State == 8 then
      if n.StateFrame == 1 then
        local to = target.Position - n.Position
        d.face = face_of(to)
        s:Play(({"Attack01Down", "Attack01Hori", "Attack01Up", "Attack01Hori"})[d.face], true)
        s.FlipX = d.face == 4
        play("shotgun pickup", 0.95, 1.35)
      elseif n.StateFrame == 0x11 then
        local v = AT[d.face or 1]
        play("shotgun shot")
        n:FireProjectiles(n.Position, v * 20, n.Variant == 1 and 4 or 2, ProjectileParams())
        n.Velocity = n.Velocity - v * 40
        local m = g.muzzle[d.face or 1]
        local e, f = drawing(DIR .. "guns/muzzle_flash_shotgun.anm2", "Flash", n.Position + Vector(m[1], m[2]) / 0.65)
        f.Rotation, e.DepthOffset = v:GetAngleDegrees(), 20
        flashes[#flashes + 1] = e
      elseif n.StateFrame > 0x14 then n.State = 4 end
    elseif n.State == 13 then
      if n.StateFrame == 1 then s:Play("Attack02", true)
      elseif n.StateFrame == 5 then
        n:PlaySound(0x109, 1.2, 0, false, 1)
        local two = math.max(Isaac.CountEnemies(), 0) == 1
        for i = -1, 1, 2 do
          local at = n.Position + (two and Vector(50 * i, 0) or Vector(0, 50 * i))
          Isaac.Spawn(n.Variant == 1 and 86 or 29, 0, 0, room():FindFreePickupSpawnPosition(at, 0), ZERO, n)
        end
      elseif n.StateFrame > 0x1a then n.State = 4 end
    end
    n.StateFrame = n.StateFrame + 1
    d.gun:GetSprite():SetFrame("Idle", (d.face or 1) - 1)
    d.gun.DepthOffset = d.face == 3 and -5 or 15
  end, 50)
  on(cb.MC_POST_ENTITY_REMOVE, function(_, e)
    local g = e:GetData().gun
    if g and g:Exists() then g:Remove() end
  end, 50)
  on(cb.MC_POST_PROJECTILE_UPDATE, function(_, b)
    if b.FrameCount > 1 or b:GetData().bullet or b.SpawnerType ~= 50 or room():GetType() ~= RoomType.ROOM_SHOP then return end
    b:GetData().bullet = true
    local s = b:GetSprite()
    local anim = s:GetAnimation()
    s:Load(DIR .. "bullet tear.anm2", true)
    s:Play(anim, true)
  end)

  -------------------------------- machines and beggars count as crimes too
  on(cb.MC_PRE_PLAYER_COLLISION, function(_, p, o)
    if o.Type == 6 and o.Variant == 4 then p:GetData().crime_coins = p:GetNumCoins() end
  end)
  on(cb.MC_ENTITY_TAKE_DMG, function(_, _, _, _, ref)
    if ref and ref.Type == 6 and (ref.Variant == 2 or ref.Variant == 17) then want(0.15, true) end
  end, 1)
  on(cb.MC_POST_UPDATE, function()
    for i = 0, Game():GetNumPlayers() - 1 do
      local p = Isaac.GetPlayer(i)
      local d = p:GetData()
      if d.crime_coins then
        if p:GetNumCoins() < d.crime_coins then want(0.05, true) end
        d.crime_coins = nil
      end
    end
    for _, e in ipairs(Isaac.FindByType(6)) do
      local d = e:GetData()
      local broken, leaves = e.GridCollisionClass == 5, e.Variant == 4 and e:GetSprite():IsPlaying("Teleport")
      if d.crime_seen then
        if broken and not d.crime_broken then want(0.75, true) end
        if leaves and not d.crime_left then want(0.5, true) end
      end
      d.crime_seen, d.crime_broken, d.crime_left = true, broken, leaves
    end
  end)
  -- louder explosions, by who made them (0x6158e0)
  on(cb.MC_POST_EFFECT_INIT, function(_, e)
    local t = e.SpawnerType
    local kind = t == 4 and "explosion a" or (t == 2 or t == 7 or t == 8 or t == 9) and "explosion c" or t == CAR and "explosion d" or
                 t >= 10 and t < 1000 and "explosion enemies" or t == 6 and "explosion b" or (t == 1 or t == 3) and "explosion items"
    if kind then play(kind) end
  end, 1)

  -------------------------------- the screen: stars under the map, ammo beside the coins
  local star, icons, font
  on(cb.MC_POST_RENDER, function()
    if not Game():GetHUD():IsVisible() or Game():GetSeeds():HasSeedEffect(SeedEffect.SEED_NO_HUD) then return end
    if not star then
      star, icons, font = Sprite(), Sprite(), Font()
      star:Load(DIR .. "ui/wanted_star.anm2", true)
      icons:Load(DIR .. "ui/ammo_icons.anm2", true)
      font:Load("font/pftempestasevencondensed.fnt")
    end
    local off = Options.HUDOffset or 1
    if wanted >= 1 then
      local x, y = Isaac.GetScreenWidth() - 11 - 24 * off, 58 + 12 * off
      for i = 0, 4 do
        local full = wanted >= i + 1
        if not (full and blink > 0 and blink % 16 >= 8) then
          star:SetFrame("Idle", full and 1 or 0)
          star:Render(Vector(x - 11 * i, y), ZERO, ZERO)
        end
      end
    end
    local a = arm(Isaac.GetPlayer(0))
    local x, y = 38 + 20 * off, 31 + 12 * off
    for g = 1, 4 do
      if a.own & 1 << g ~= 0 then
        icons:SetFrame("Idle", g - 1)
        icons:Render(Vector(x, y), ZERO, ZERO)
        if g == 1 then
          icons:SetFrame("Idle", 4)
          icons:Render(Vector(x + 16, y + 1), ZERO, ZERO)
        else font:DrawString(tostring(a.ammo[g]), x + 16, y + 1, KColor(1, 1, 1, 1), 0, false) end
      end
      y = y + 12
    end
  end)

  -------------------------------- runs, floors and rooms
  local function start()
    local crime = REPENTANCE_PLUS and C.repplus_day() == "crime"
    if crime and later then
      for _, c in ipairs(later) do Isaac.AddPriorityCallback(M, c[1], c[2], c[3], c[4]) end
      later = nil
    elseif not crime and active then
      engine_sound(nil)
    end
    active = crime
    return crime
  end
  local add = Isaac.AddPriorityCallback
  for _, c in ipairs(later) do  -- after a crime run the callbacks stay, and do nothing in other runs
    local fn = c[3]
    c[3] = function(...) if active then return fn(...) end end
  end
  local new_level, fresh = false, false
  local function always(id, fn) add(M, id, -8900, fn) end
  always(cb.MC_POST_NEW_LEVEL, function() if start() then new_level = true end end)
  always(cb.MC_POST_NEW_ROOM, function()
    if not start() then return end
    local now = Game():GetFrameCount()
    if fresh and now > 0 then  -- a continued run
      load()
      for i = 0, Game():GetNumPlayers() - 1 do
        Isaac.GetPlayer(i):AddCacheFlags(STATS)
        Isaac.GetPlayer(i):EvaluateItems()
      end
    end
    fresh = false
    local keep = {}
    for _, ev in ipairs(events) do if ev.follow then keep[#keep + 1] = ev end end
    events, shutting, spotlight, stealing = keep, {}, nil, nil
    if #keep > 0 then
      local slots = {}
      for i = 0, DoorSlot.NUM_DOOR_SLOTS - 1 do if room():GetDoor(i) then slots[#slots + 1] = i end end
      local slot = slots[roll(#slots) + 1]
      for _, ev in ipairs(keep) do ev.at = math.max(ev.at, now) + 60; ev.slot = slot or ev.slot end
    end
    C.repplus_day("shop", room():GetType() == RoomType.ROOM_SHOP)
    if new_level then
      new_level = false
      if C.repplus_day("level") then cars_on_floor() end
    end
    for i = 0, Game():GetNumPlayers() - 1 do  -- the car comes along
      local p = Isaac.GetPlayer(i)
      local a, d = arm(p), p:GetData()
      local hp = a.car
      d.crime_car, d.crime_gun = nil, nil
      if hp > 0 then
        local door = room():GetDoor(level().EnterDoor)
        local dir = door and INWARD[door.Direction] or Vector(0, 1)
        if room():GetType() == RoomType.ROOM_DUNGEON then a.car = 0; p.SpriteOffset = ZERO; engine_sound(nil)
        else
          local car = new_car(p.Position, dir, 0, hp)
          drive_with(p, car)
          car.Velocity = dir * 4
        end
      end
    end
    first_room_guns()
    if #events == 0 and wanted >= 1 and room():GetType() ~= RoomType.ROOM_DUNGEON then
      local x = 0.15 * wanted
      if room():IsClear() then x = wanted >= 4 and x * 0.1 or 0 end
      if chance() < x then queue(roll(math.floor(wanted) + 1) + 3, roll(90), false) end
    end
    save()
  end)
  always(cb.MC_PRE_GAME_EXIT, function() if active then save() end; engine_sound(nil) end)
  always(cb.MC_POST_GAME_STARTED, function(_, continued)
    if not start() then return end
    if continued then return end
    local pool = Game():GetItemPool()
    for _, id in ipairs(NOT_IN_POOLS) do pool:RemoveCollectible(id) end
    save()
  end)
  always(cb.MC_POST_PLAYER_INIT, function(_, p)  -- before the first room of a run, new or continued
    if Game():GetNumPlayers() > 1 then return end
    wanted, events, shutting, blink, cooldown, arms = 0, {}, {}, 0, 0, {}
    rng:SetSeed(math.max(Game():GetSeeds():GetStartSeed(), 1), 35)
    fresh = true
  end)
  M.state = function() return wanted, arms, events end  -- for the console tests
  M.want, M.queue, M.new_car, M.drive_with = want, queue, function(...) return new_car(...) end, function(...) return drive_with(...) end
  REPPLUS_CRIME = M
end)()
