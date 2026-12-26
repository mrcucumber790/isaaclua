**isaaclua 1.0.123** lets PC Lua mods run on The Binding of Isaac: Repentance for Nintendo Switch. It needs Atmosphère.

Two files:
- **`isaaclua_v1.0.123.zip`**: only the loader and its settings, no mods.
- **`isaaclua_v1.0.123-repplus.zip`**: the loader plus the Repentance+ mod `isaac-repplus`. It has no sprites, sounds or rooms of the game: a script adds them from your own PC copy of Repentance+. You need Repentance+ **1.9.7.22** (J527, 24 December 2026) from Steam. [How to make your build](https://github.com/mrcucumber790/isaaclua#making-your-own-repentance-build).

### Install
1. Copy `atmosphere/` from the zip to the root of the SD card. For the Repentance+ zip, run `get_assets` first (link above).
2. Put PC mods into `sd:/atmosphere/contents/010021C000B6A000/romfs/mods/<mod folder>/`, as in the PC `mods` folder.
3. Start the game. In a run, a line at the top of the screen reads `isaaclua v1.0.123 (Lua 5.3.6), N mod(s) loaded`.

**Updating from 1.0.118:** replace `exefs/subsdk8`. The Repentance+ mod and its files are the same, so there is no need to run `get_assets` again. **From 1.0.7 or older:** see [1.0.118](https://github.com/mrcucumber790/isaaclua/releases/tag/v1.0.118).

Some mods do not work well on the Switch: Fiend Folio, Epiphany with Samael, Stats+ and everything that needs REPENTOGON. [The list](https://github.com/mrcucumber790/isaaclua#mods-with-known-problems).

Something wrong, or an idea? [Write here](https://github.com/mrcucumber790/isaaclua/issues/new/choose).

### Changes since 1.0.118

- `MC_POST_UPDATE` no longer runs while the game is paused, changes rooms or shows the death screen, as on PC. Before, mods' timers and logic went on there.
- What mods print is no longer drawn on the screen, as on PC. `print` goes to the debug console. When there was an error or a warning, the last messages stand at the end of `errors.log`.
- Minimap API no longer logs an error in the first run after a launch.
- The mods' memory is protected from late writes of the game into memory it has freed.

**Good to know:** the memory reserve of the mods grows during a long session. With 40 mods, after a little more than an hour of play, less than 64 MB were free; the loader then cleared its caches and the game went on normally. No crash was seen from it, but nobody has measured what happens many hours later. Restarting the game frees the memory.

Everything else is in the [1.0.118 notes](https://github.com/mrcucumber790/isaaclua/releases/tag/v1.0.118).
