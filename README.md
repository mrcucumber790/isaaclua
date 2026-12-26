# isaaclua

PC Lua mods for **The Binding of Isaac: Repentance on Nintendo Switch**.

The Switch version of the game has no Lua and no mod support. isaaclua is an Atmosphère plugin that
adds Lua 5.3 (the same version as on PC) to the game and rebuilds the PC modding API on top of the
game's own code. PC mods (`main.lua`, `RegisterMod`, `mod:AddCallback(...)`, `resources/`, `content/`)
are loaded as they are, without changing their files.

Found a bug, or have an idea? [Tell me here](https://github.com/mrcucumber790/isaaclua/issues/new/choose).

Current version: **1.0.123**.

## What works

- **Callbacks:** every PC callback (`ModCallbacks`) is called, with the same filters and return values as on PC.
- **API:** 1484 of the 1498 PC API names from IsaacDocs: `Isaac`, `Game`, `Level`, `Room`, all entity and
  grid classes, `ItemPool`, `ItemConfig`, `Sprite`, `Font`, `SFXManager`, `MusicManager`, `HUD`, `Input`,
  `Options`, `RNG`, `Vector`, `Color` and others. The missing names are listed in
  [coverage/api_coverage.md](coverage/api_coverage.md).
- **Mod files:** `resources/` (sprites, animations, sounds, music, fonts) and `content/` (`items.xml`,
  `entities2.xml`, `players.xml`, `itempools.xml`, `pocketitems.xml`, `music.xml`, `sounds.xml`,
  `costumes2.xml`, `challenges.xml`, `shaders.xml`).
- **Mod save data:** `SaveData` / `LoadData`, stored in the game's own save.
- **Load order:** the same as on PC (by mod name).
- **Mods menu:** turn mods on and off from the main menu.
- **On-screen keyboard:** for mods that read keys. Press + and − together.
- **Touchscreen as the mouse.**
- **Debug console:** the PC one, with its commands, colours and completions. Hold + and − for half a second. The game is paused while it is open.
- **Daily runs** without Nintendo's servers: the game works out the day's run from the date. Scores are not sent anywhere.

Mods checked on a Switch include External Item Descriptions, Mod Config Menu, Enhanced Boss Bars,
Minimap API, StageAPI, Epiphany, Fiend Folio, Animated Items, Da Rules and GoodTrip.

## Install

You need a Switch with Atmosphère and Repentance on the current update (PC 1.7.9b content). On any
other build of the game the plugin turns itself off.

1. Download `isaaclua_v<version>.zip` (or `isaaclua_v<version>-repplus.zip`, see below) from [Releases](https://github.com/mrcucumber790/isaaclua/releases).
2. Copy the `atmosphere/` folder from the zip to the root of the SD card.
3. Put PC mods into `sd:/atmosphere/contents/010021C000B6A000/romfs/mods/`, one folder per mod, exactly
   as in the PC `mods` folder. You can take them from your PC game or from the Steam Workshop.
4. Start the game. In a run, a line at the top of the screen shows `isaaclua v1.0.123 (Lua 5.3.6), N mod(s) loaded`.

To turn a mod off, put an empty `disable.it` file in its folder, or use the Mods menu.

## Repentance+ build

Every release has two files:

- `isaaclua_v<version>.zip`: the mod loader only.
- `isaaclua_v<version>-repplus.zip`: the same loader plus the `isaac-repplus` mod, which brings the changes
  of Repentance+ (the newest PC update) to the Switch game. While it is on, mods see `REPENTANCE_PLUS = true`
  and use their REP+ code paths, as on PC.

The game still runs natively; this is not the PC game. The changes are taken from the Repentance+ PC
executable and data files and checked against the wiki. The full list, with what is done, is
`REPPLUS_CHANGES.ru.md` in the zip (in Russian).

### Making your own Repentance+ build

The zip has no sprites, sounds, animations, rooms or fonts of Repentance+. You add them from your own PC copy
of the game, once per release.

**Which game files you need:** Repentance+ for PC (Steam), version **1.9.7.22**, build J527, from 24 December 2026.
On 24 December 2026 this was still the newest version on Steam. The version is shown on the game's title screen. Files of Repentance without the plus (1.7.9b) do not work.

1. On a PC with Repentance+, run the game's own extractor and wait until it finishes:
   `<Steam>/steamapps/common/The Binding of Isaac Rebirth/tools/ResourceExtractor/ResourceExtractor.exe`.
   It writes the files to `extracted_resources` (or to `resources`) in the game folder. The script looks in both.
2. Install [Python 3](https://www.python.org/downloads/) and Pillow (`pip install pillow`; it is needed for two fonts).
3. Unpack `isaaclua_v<version>-repplus.zip` and run in its folder:

   ```
   python3 get_assets/get_assets.py "<game folder>"
   ```

   On Windows, type `py` instead of `python3`. If the game is in a usual Steam folder, you can leave the path out.
   The script shows your game's version, copies 843 files into the mod and compares each one with the tested version.
   `different version` lines mean your files are newer or older than 1.9.7.22: the build may still work, but it was
   not tested. The last line must say `0 missing, font done`.
4. Copy `atmosphere/` to the root of the SD card.

Do not skip step 3: without it rooms, sprites and sounds of Repentance+ are missing, and the mod was not tested that way.
The script also runs on an iPhone or iPad (a-Shell), once the extracted files are copied there.
To go back to plain Repentance, turn `isaac-repplus` off in the Mods menu and restart the game.

### Done

- Items, trinkets, cards, pills and characters: quality, charges, prices, tags, transformations, all item pools,
  and the behaviour changes from the Repentance+ executable and the patch notes up to 1.9.7.22.
- Bosses and enemies: new attack rules, animations, final boss armor.
- Rooms: the new and changed Repentance+ room layouts.
- Abyss locusts with their own effects, and devil deals paid on spikes.
- Local co-op: Revive Machine, ghosts that pick things up, extra items for other players, new co-op babies, the boss
  intro with all players, the SINS sheet at the end of a run.
- Look and sound: 248 new sounds, hearts, map and status icons, the pause menu, the logo, 14 new hairstyles of Eden.
- The My Stuff pause page with item descriptions and pool icons.
- The Repentance+ daily run for the day's date. As in Repentance+, it is under ONLINE in the main menu.
- The two special days: the Christmas daily (every 25 December) and the crime daily of 19 November 2026. To play one on
  another day, put `daily_date = 20261225` or `daily_date = 20261119` in `isaaclua.ini`.
- The Repentance+ Lua API additions for mods (`REPENTANCE_PLUS`, `FontRenderSettings`, `Font:DrawString`
  with settings, `...WithSource` functions).

### Not done

- Online play and everything that exists only there: lobbies, chat, emotes, Deathmatch. The ONLINE menu opens the daily run
  and the options; its three match entries are greyed out.
- The Repentance+ death screen layout: it does not fit the Switch game's code.
- The Mom's Knife Abyss locust is simplified: a drawn knife that hits at its tip.
- My Stuff descriptions are in English only.

## Settings

Settings live in `romfs/isaaclua.ini`. Every option is described inside the file.

| Setting | What it does |
|---|---|
| `language = ru` | The language mods see. By default it is the game's language. |
| `pc_screen = 1` | Mods see PC's 480x270 screen and their drawing is shrunk by about 11% to fit. Off by default: mods see the real 426x240 screen and draw at the game's size. |
| `errors = 1` | Shows mod errors and warnings at the top of the screen. They are off by default and always go to `errors.log`. |
| `game_speed_fix = 0` | Turns off the fix that keeps the game at normal speed when FPS drops (the original game runs too fast at 40–50 FPS). |
| `gpu_overlap = 0` | The CPU waits for the graphics chip after the room is drawn, as in the original game. By default it works on the HUD and mods meanwhile, which gives more FPS. |
| `triple_buffer = 0` | Two pictures for the screen, as in the original game. By default there are three, so a frame that is a little late no longer halves the FPS. |
| `lua_heap = 0` | Lua takes memory from the shared heap block by block, as before 1.0.9, instead of in its own 1 MB chunks. |
| `daily_date = 20261225` | With the Repentance+ mod, the daily run of this date instead of today's (YYYYMMDD). |
| `perf = 1` | Shows FPS, Lua time and the slowest mods at the bottom of the screen. |
| `mod_shaders = 0` | Mods' screen shaders are not drawn; only their callbacks run. |
| `menu_scale = 0.9` | The size of Mod Config Menu. |
| `keyboard = PLUS+MINUS` | The buttons that open the on-screen keyboard. |
| `L3 = F1` | Binds a pad button to a keyboard key. |

## Known problems

- **Not every PC mod works.** About 14 API names are missing, and mods that need REPENTOGON (not the
  standard API) don't work.
- **Mod shaders are new.** The loader rewrites a mod's `content/shaders.xml` for the Switch's compiler. A shader
  it can't rewrite is not drawn (`errors.log` says why), its `MC_GET_SHADER_PARAMS` still runs.
- **Smaller screen.** The Switch screen is 426x240, not 480x270. Mods see the real screen size and draw at
  the game's own size, as on PC with a small window. A mod that writes HUD positions for 480x270 by hand
  can draw past the right or bottom edge; `pc_screen = 1` fits such a mod (its drawing is then ~11% smaller).
- **Speed.** Big mods are slower than on PC, see [Mods with known problems](#mods-with-known-problems). With an
  average set of mods, the game holds 60 FPS.
- **Memory and file count.**
  - After about an hour of play with 40 mods little memory is left. The loader then clears its caches and writes
    `low memory` to `errors.log`. No crash was seen from it; restarting the game frees the memory.
  - Mods get up to 512 MB of memory. A very large set of mods at once (~200) can crash when a
    run starts.
  - Atmosphère's romfs has a file-count limit: thousands of mod files together can hang the game at boot.
- **Turning a mod off while the game is running can break mods that depend on it.** For example, StageAPI
  is needed by Minimap API's map and Fiend Folio. Restart the game after changing the mod set.
- **Mod errors are not shown on screen by default.** Set `errors = 1` to see them.
- **Messages that mods print are not shown on screen, as on PC.** `print` goes to the debug console, and the last
  messages (also `Isaac.DebugString`) stand at the end of `errors.log` when there was an error or a warning.
- **`errors.log` is rewritten at every launch.** It is the log of mod errors, kept in the game's save.
  Back it up right after a problem.

## Mods with known problems

Do not expect these to work as on PC:

| Mod | What happens |
|---|---|
| Mods that need REPENTOGON | They don't work: the loader has only the standard API. Mods that only use it when it is there are fine. |
| Fiend Folio | It runs, but slowly: 16–30 FPS in a room with many enemies. It needs StageAPI and has over 10,000 files, so with many other mods the game can hang at boot. |
| Epiphany, Samael and StageAPI together | They run, but with 39 more mods the game drops to 5–8 FPS on later floors. Epiphany takes most of the time. Epiphany and Samael also log a few Lua errors of their own. |
| Stats+ | It works, but caps the game at about 30 FPS, even alone. |
| Andromeda | It runs, but the Nix familiar gives Lua errors. |
| unintrusive pause menu | Use it only with the Repentance+ build: it is made for the Repentance+ pause menu. |

A mod that is not listed is not promised to work: most Workshop mods were never tried on a Switch.

## Feedback

[Open an issue](https://github.com/mrcucumber790/isaaclua/issues/new/choose) and pick a form (you need a GitHub
account; English or Russian):

- **Bug report:** a crash, an error, or a mod that does not work.
- **Feedback or idea:** a mod that works well, a question, a wish.

A bug report needs the isaaclua version, your mod list, the steps that lead to the problem, and:

| Problem | What to attach |
|---|---|
| The game crashes | The newest `.log` from `sd:/atmosphere/crash_reports/`, and `errors.log` |
| An error, or a mod works wrongly | `errors.log`, and a screenshot or video |
| It is slow | A screenshot with `perf = 1` set in `isaaclua.ini` |
| `get_assets` fails | Its whole output |

`errors.log` is in the game's save: close the game, back up the save with JKSV and take `isaaclua/errors.log` from the
backup. Do this before you start the game again, because every launch rewrites the file.

## Building

```
sh build.sh             # out/subsdk8; needs clang, ld.lld, llvm-readelf, python3
DEBUG=1 sh build.sh     # debug build (version ends in -debug)
```

The plugin may import only functions that the game itself imports (`tools/allowed_imports.txt`).
`build.sh` checks this. No game files are part of this repository.

Layout:

- `src/main.c`: hooks into the game, mod loading.
- `src/prelude.lua`, `src/api*.lua`: the PC API in Lua.
- `src/native.c`: calls into the game for Lua.
- `src/modfs.c`: mod files.
- `src/keyboard.c`: on-screen keyboard. `src/console.lua`: debug console.
- `lua/`: Lua 5.3.6.
