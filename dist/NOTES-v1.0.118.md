**isaaclua 1.0.118** lets PC Lua mods run on The Binding of Isaac: Repentance for Nintendo Switch. It needs Atmosphère.

Two files:
- **`isaaclua_v1.0.118.zip`**: only the loader and its settings, no mods.
- **`isaaclua_v1.0.118-repplus.zip`**: the loader plus the Repentance+ mod `isaac-repplus`. It has no sprites, sounds or rooms of the game: a script adds them from your own PC copy of Repentance+. You need Repentance+ **1.9.7.22** (J527, 24 December 2026) from Steam. [How to make your build](https://github.com/mrcucumber790/isaaclua#making-your-own-repentance-build).

### Install
1. Copy `atmosphere/` from the zip to the root of the SD card. For the Repentance+ zip, run `get_assets` first (link above).
2. Put PC mods into `sd:/atmosphere/contents/010021C000B6A000/romfs/mods/<mod folder>/`, as in the PC `mods` folder.
3. Start the game. In a run, a line at the top of the screen reads `isaaclua v1.0.118 (Lua 5.3.6), N mod(s) loaded`.

**Updating from 1.0.7:** the loader zip replaces `exefs/subsdk8` and `romfs/isaaclua.ini`, so keep a copy of the ini if you changed it. For Repentance+, run `get_assets` again: it now adds 843 files instead of about 230.

Some mods do not work well on the Switch: Fiend Folio, Epiphany with Samael, Stats+ and everything that needs REPENTOGON. [The list](https://github.com/mrcucumber790/isaaclua#mods-with-known-problems).

Something wrong, or an idea? [Write here](https://github.com/mrcucumber790/isaaclua/issues/new/choose).

### Changes since 1.0.7: mod loader

**New**
- Debug console like the one on PC, with the same look, commands and completions. In a run, hold + and − for half a second. The game is paused while it is open, X opens the Switch keyboard, and the command history is kept.
- Mod shaders (`content/shaders.xml`) are drawn.
- Daily and Mods lines in the main menu look like in Repentance+. Up and down skip a greyed out Continue.
- Ten more PC API names (1484 of 1498), among them `Entity.SplatColor`, `EntityPlayer.FriendBallEnemy`, `Game:AddPixelation` and `Room:GetLavaIntensity`.
- New settings: `game_speed_fix`, `gpu_overlap`, `triple_buffer`, `mod_shaders`, `lua_heap`.

**Changed**
- Mods see the real 426x240 screen and draw at the game's own size. `pc_screen = 1` brings back the old 480x270 mode.
- The game no longer runs up to 1.4 times too fast at 40–50 FPS.

**Faster**
- The CPU no longer waits for the graphics chip after the room is drawn: the first room with 40 mods holds 60 FPS docked instead of 38–60.
- A frame that is a little late no longer halves the FPS: a heavy scene with 120 items went from 40 to 50 FPS docked (the original game alone: 30).
- The hitch when you change rooms is 3 to 4 times shorter, and 2 to 3 times shorter on a new floor (docked, 40 mods).
- Mod code takes less time per frame. In one heavy scene on the console it went from 16.5 to 13.9 ms between 1.0.61 and 1.0.75; builds before 1.0.61 were not measured in that scene.
- The game starts about 4 seconds faster (36 to 32 s with 40 mods, docked).
- Lua has its own memory, and mods take less of it while they load.

**Closer to PC**
- Drawing and update callbacks run at the same point of the frame as on PC, so mod drawing is under or over the HUD where it should be.
- `PRE/POST_GET_COLLECTIBLE` run for every item roll, `POST_CURSE_EVAL` before the floor is laid out.
- Dozens of functions and fields that were approximate (lasers, knives, bombs, doors, pickups, pathfinding, music, seeds, `Isaac.Explode`, `CountEnemies` and others) now do what the PC ones do.
- A removed entity keeps its last values (Regret Pedestals shows the item after a reroll), and names of vanilla characters and entities are found.
- Mod effects can follow another object and outlive it (Animated Items shows the taken item over the head).
- What a mod writes to `Game().TimeCounter`, `Challenge`, `ScreenShakeOffset` and two boss timers reaches the game (Lil Timer no longer stops after the Da Rules menu).
- Mods are asked about the fullscreen, mute and restart buttons (the item search in Da Rules shows every match).
- Mods learn about the start of every run before its first update, not only of the first run after a launch.
- One button press counts once for a mod that checks every controller. Menu buttons have their PC numbers.

**Fixed crashes and hangs**
- A door that leads to a missing room, which could crash a run with Red Key rooms.
- Entering a room, moving between dimensions, using an entity that is gone, wrong arguments in a mod's call, a method called on its class.

### Changes since 1.0.7: Repentance+

**New**
- Repentance+ rooms: 416 new, about 1500 changed.
- Local co-op: Revive Machine, ghosts that pick things up, extra items for other players, 21 co-op babies, prices by the nearest player, the boss intro with all players, the SINS sheet.
- Almost all remaining sounds: 248 are in.
- Hearts, map and status icons, chests, menu art, the logo, 14 hairstyles of Eden, animations of Camillo Jr., the orange Little Horn and Stone Eye.
- The Repentance+ daily run for the day's date, no Steam needed. Scores are not sent.
- Devil deals paid on spikes work as in Repentance+.

**Items and enemies**
- Abyss locusts: pushing shots away, eating pickups, the knife locust, double locusts that dash together.
- Holy shields from different sources add up, also in a new room, and Wooden Cross no longer refills when dropped.
- Changed as in Repentance+: Clicker, Dr. Fetus, Monstro's Lung, Echo Chamber, Glitched Crown, Sharp Plug, Technology 2 beams, The Parasite with Tech X, Gello with Brimstone, Karma and the Donation Machine, Lil Portal, Card Reading, Adoption Papers, More Options and others.
- Patch fixes up to 1.9.7.20: Found Soul, Glowing Hourglass, Missing No., Tainted Lazarus, Tainted Isaac, D12, Void, Mr. ME!, Satan, Red Skull, Hush summoned by Delirious and others.
- The patch of 24 December 2026 (1.9.7.22), 44 of its 62 notes; the rest concern online play and the PC version, or need no change here. The pause lines have its order: Resume, Options, My Stuff, Exit. Among them: the Zodiac icon, all Scissors heads shoot, Paper Clip on Mega Chests, rerolls of devil sacrifice items, Lil Portal, lemons put out fires, the first treasure room next to the start, Mother's Shadow keeps hearts and items, The Lamb's dash, Tech X with Multidimensional Baby.
- ONLINE in the main menu, placed as in Repentance+: the daily run is inside. Its three match entries are grey, there is no network play.
- The completion sheet shows the Delirium mark of tainted characters (with mods such as unintrusive pause menu).
- The Revive Machine no longer flashes in the first room of a floor when you play alone.
- Co-op: the SINS sheet stands beside the death note, and Tainted Eden's face flickers for every player on the boss screen.
- The Boss Rush wave counter moves below the big map, and golden Flat File also stops the floor spikes of bosses.
- Mods can pass `IgnoreBosses` to `Entity:AddBurn` and the other status effects.
- Walking diagonally with the stick is as fast as walking straight.
- The two special dailies. Christmas (every 25 December): tree, presents, snow, holiday items and its own ending. The crime daily of 19 November 2026: guns with ammo, wanted stars, police, cars, theft. `daily_date` in `isaaclua.ini` plays any day's daily. The crime daily was not tried in co-op, in Greed Mode or to the very end.

Not in it: online play. The full list is `REPPLUS_CHANGES.ru.md` in the zip (in Russian).
