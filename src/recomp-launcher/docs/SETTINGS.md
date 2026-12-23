# Settings: the tabs, where each setting goes, names, and rebuilds

Read this before adding, moving, renaming or removing a setting, in any recomp. It holds for all three places a setting
appears (`RULES.md`): the launcher, the in-game menu (`IN_GAME_MENU.md`) and RecompLauncher's `settings` list. It also
holds for the game's README, its settings file's comments and the messages a key shows. A project that does not use
this launcher yet lays out its own launcher the same way. `tests/test_profile.py` checks that the tab table below
matches this launcher.

## The tabs

The settings are grouped in these tabs, which most PC games use, in this order, in every project. The launcher's
sidebar is always **Home**, the settings tabs, then **Build & updates**. The in-game menu shows the same tabs in the same
order, after its command row.

| Tab | What it is for | A game's setting goes here when it changes | The launcher's own | Room for a game's own |
| --- | --- | --- | --- | --- |
| Gameplay | How the game behaves and plays | Difficulty, game speed, skipping scenes, the camera's behaviour, rewards, saves, a fix or enhancement that changes play | The saves note, Open saves folder, the during-play keys line | 2 |
| Controls | How the player operates the game | Keys and buttons, the controller the game is given, stick dead zone, rumble, run-ahead, hold or toggle, inversion, camera speed, touch controls | The keyboard and controller cards, Stick dead zone, Edit keys… | 2 |
| Display | How the picture reaches the screen | Window mode and size, scaling mode, frame rate, smooth motion, aspect ratio, zoom, VSync, HDR, a CRT's output | Window mode, Frame rate, Aspect ratio, VSync, HDR, HDR paper white, HDR highlights; the `display_hint` note | 0 |
| Graphics | How the picture is made | Internal resolution, scaling filter (and shaders), anti-aliasing, texture filtering, motion blur, effects, palettes | Internal resolution, Scaling filter, Text and menus; the `graphics_hint` note | 3 |
| Audio | Sound | Volume, music, soundtrack, voices, output device, latency | (none) | 6 |
| Interface | What is drawn over the picture, and the words | FPS counter, button prompts, language, the status display's place, crosshairs, notices | FPS counter, Button prompts | 4 |
| Accessibility | Accommodations for different players | Colours, contrast, flashing, text size, input assistance | (none) | 6 |

- A tab with nothing on it for a game is left out, in all three places. On this launcher today that means Audio and
  Accessibility, which show only when a game puts one of its own settings there.
- Never give a game a tab of its own, rename a tab or change the order. A new kind of setting fits one of these tabs.
- **Cheats** is a page opened from Gameplay, not a tab: a **Cheats…** button on the launcher's Gameplay tab, a
  **Cheats >** row in the in-game menu. What makes a game easier than it was made goes there (infinite health, infinite
  lives), never among a tab's own settings. A cheat is an ordinary setting, in all three places (RecompLauncher's under
  the group Gameplay), and is off by default. A game with none has no such button or row. The launcher's page has room
  for 6 (`OPENED` in `tools/recomp_profile.py`).
- What a game unlocks for a secret button code is done once, so it is not a setting: only the in-game menu's Cheats page
  offers it (`IN_GAME_MENU.md`).
- When it is not clear where a setting goes, put it where a player would look for it first, whichever part of the
  program carries it out. The three easily confused tabs: **Display** decides how the game's image reaches the screen,
  **Graphics** how that image is made, **Interface** what information is drawn over it.

**Room.** The last column is `PAGES` in `tools/recomp_profile.py`: how many of a game's own settings fit below the
launcher's on that tab. `recomp_profile.check` refuses a game's setting on a tab that is full, or on a name that is not a
tab. If a setting belongs on a full tab, lay that page out again in `windows/LauncherWin.cpp` and raise the number.
Don't put the setting on a wrong tab to save room. Then check the page in pictures (below). A page's command is Home +
the page's place (`windows/LauncherView.h`), so a capture driver can open each page.

## Names

- Use the words players know from PC games, and avoid TV words: "Internal resolution", "Scaling filter", "Aspect ratio",
  "VSync", not "Picture", "Picture look" or "Picture shape".
- A setting's label says what it changes. Its choices say the result. "Original (…)" or "The game's own" marks the
  console's behaviour.
- Use the same name, the same choice words and the same capitals everywhere the setting appears: the launcher, the
  in-game menu, the message a key shows, the settings file's comments, the README and `recomplauncher.json`. A file key
  may keep an older spelling (`look`, `scale`), but nothing a player reads does.
- Sentence case: "Internal resolution", "Stick dead zone". Never all capitals, even when a font has only capitals: give
  the menu a font with lower case.
- A key that steps through the choices is named for the step: "F2 next scaling filter".
- Times is written ×: "2×", "Original (1×)". A game whose in-game menu draws its words in a dot font without × writes
  x instead ("2x"), and then writes it so in all three places, so that they stay the same.

### The names to use

Use these for any game that has the setting, and offer only the choices it has. For a setting not listed, pick its name
by the rules above and add it here.

| Setting | Tab | Choices | Notes |
| --- | --- | --- | --- |
| Window mode | Display | Windowed / Fullscreen (/ Borderless) | Not "Full screen", "Start in full screen". |
| Window size | Display | 1× / 2× / … | The window's size in the game's pixels. "2x" where the menu's font has no × (above). |
| Scaling mode | Display | Fit / Whole pixels / Fill / Stretch | How the picture fills the window. Not "Integer scaling", "Pixel perfect". |
| Frame rate | Display | Original (60 fps) / 120 fps / … | Pictures made between the game's own. |
| Smooth motion | Display | Off / On | Pictures made between the game's own, where that is a switch rather than a frame rate. |
| Aspect ratio | Display | Original (4:3) / Widescreen (16:9) / Ultrawide (fills the window) | Also where widescreen is only on or off: Original (4:3) / Widescreen (16:9). Not "Widescreen: On". |
| Zoom | Display | Off / On | Cuts away the black frame a game draws round its own picture, as far as the aspect ratio allows. Not "Crop", "Overscan". |
| VSync | Display | Off / On, or this launcher's three | |
| HDR, HDR paper white, HDR highlights | Display | | |
| CRT output | Display | Off / TV / Arcade monitor | The game sent to a 15 kHz CRT in its own lines and rate. Used when the game next starts. |
| CRT screen | Display | Auto / Main / Second / … | Which screen is the CRT. Used when the game next starts. |
| Internal resolution | Graphics | Original (1×) / 2× / … (or Original / 720p / 1080p / …) | The size the game draws at, not the screen's resolution. Not "Render resolution", "Scale". |
| Scaling filter | Graphics | The game's filters and shaders, in one list | How the drawn picture is enlarged: sharp, soft, CRT, xBRZ. Not "Picture look", "Shader", "Smooth scaling". |
| Text and menus | Graphics | | How the game's 2D is drawn at a higher internal resolution. |
| Anti-aliasing | Graphics | Off / 2× MSAA / … | Not "Antialiasing". |
| Texture filtering | Graphics | Original / 2× anisotropic / … | Not "Anisotropic filtering". |
| Texture pack | Graphics | Off / On | A folder of pictures drawn in place of the game's textures. On is the default: without a pack nothing changes. Not "HD textures", "Texture replacement". |
| Motion blur | Graphics | | |
| Mesh as transparency | Graphics | Off / On | A checkerboard the console drew for see-through things, drawn see-through. |
| FPS counter | Interface | Off / On, or this launcher's three | Not "Show FPS", "Performance overlay". |
| Button prompts | Interface | Automatic (as your controller) / The game's own / PlayStation / Xbox / Nintendo Switch (/ Keyboard) | |
| Language | Interface | Each language in its own words | |
| Stick dead zone | Controls | The game's own / N% | |
| Rumble | Controls | Off / Low / Medium / High | One setting, not a switch plus a strength. |
| Run-ahead | Controls | Off / 1 frame / 2 frames | It shortens the delay of the player's input. |
| Controller | Controls | Automatic / each controller the game knows | Which of the console's controllers the game is given, such as its pad or its analog pad. Not "Pad type", "Input device". |
| Touch controls | Controls | Automatic / On / Off | The buttons drawn on a touch screen. Automatic: shown until a controller or a key is used. |
| Volume, Music volume | Audio | 0% … 100% in steps of 10 | 0% is mute. |
| Voices | Audio | English / Japanese / … | The language the characters speak; the text stays as it is. Used when the game next starts. Where a language comes from another disc of the player's, the setting says so until that disc is added on Build & updates. Not "Undub", "Audio language", "Dub". |
| Difficulty | Gameplay | Original / … | |
| Game speed | Gameplay | … / Original / … | |
| Free camera | Gameplay | | The camera counts as gameplay. |
| Infinite health | Gameplay > Cheats | Off / On | Every hit is healed at once, to the character's own full health. The description says what still ends a life, such as a fall. Not "God mode", "Invincibility" (which is no hits at all). |

## Adding a setting

1. Choose its tab and its name from this file.
2. Add it to all three places in the same change: the launcher's tab, the in-game menu's tab and `recomplauncher.json`'s
   settings. Also add it to the README's section for that tab and the settings file's comments.
3. All three read and write the same value in the same file. The in-game menu saves to the file the launcher reads
   (`IN_GAME_MENU.md`).

**A game's own on/off setting on this launcher.** This is an entry in `options` in the game's `release/game.json`: `name`
(the keys.ini line and the `--name=on|off` Play option), `label`, `page` (its tab), `default`, `choices` and an optional
`menu` word for the Linux help. The game's runtime must read `name = on|off` from keys.ini, switch it as the game runs
and offer it in its in-game menu.

**A setting for every game on this launcher.** Add it to `windows/LauncherWin.cpp` (its field on its tab, the `Settings`
it reads and writes in keys.ini, its Play option), `linux/launcher_linux.sh` (the Play option and `set_key`), the
runtime (keys.ini, the in-game menu) and the README's table here.

**Check it in pictures.** Capture each changed tab with PrintWindow on the launcher's own window, never with a screen
capture. Capture it before setup (the "unlock after disc setup" notes) and with a game installed. Nothing may overlap or
run past the frame, and the sidebar must stay above the status line.

## Settings that need a rebuild

A recomp is compiled from the player's disc or cartridge on the player's PC, so some changes seem to need a new build.
The rules:

1. **A setting never needs a rebuild.** Everything on a settings tab, in the in-game menu, in the settings file or in
   `recomplauncher.json` takes effect at once or at the next start of the game. The in-game menu says which.
2. **A change to the game's code is built in once and switched while the game runs.** Translate the change into the game
   beside the original code, and let the runtime choose between them as the game runs (on the PS2 runtime: its toggle
   files). A widescreen patch works so: it is in every build, and Aspect ratio switches it during play. A fix, a
   restoration of the original behaviour or an enhancement written so becomes an ordinary setting on its tab. A change
   that is always on (an `always` toggle) is a permanent fix of the port, not a setting.
3. **What only a new build can give is an installation choice, not a setting.** Today that is a different game program:
   a mod's patched disc, another edition. It goes on **Build & updates** (Set up from disc or patch…, from the profile's
   `editions`), never on a settings tab or in the in-game menu. Home names what is installed, and the build records it
   (the edition on the `ready` marker's second line). If it changes what the saves hold, it has its own memory card and
   folder.
4. **When such a choice is offered:**
   - Say what it costs before it starts (the profile's `build_time`).
   - Keep the current build playable until the new one is ready (each build goes into a new folder).
   - Keep the choice with the build, never in keys.ini.
   - Never offer it in the in-game menu or in `recomplauncher.json`'s settings, since neither can rebuild. RecompLauncher
     gets it through `--prepare-content --game=<file>`.

**Rebuild game** on Build & updates is not a setting: it compiles the vector programs recorded during play, which only
makes scenes faster.
