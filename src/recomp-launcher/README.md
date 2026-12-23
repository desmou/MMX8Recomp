# recomp-launcher

The launcher of desmou's recompilations, shared by every game that uses it: one place to fix the launcher, its
installer, the Linux launcher and the release tools, instead of one copy per game. Mega Man X7 Recomp, Galerians: Ash
Recomp, Mega Man X8 Recomp and Contra: Shattered Soldier Recomp use it. Each game still ships its own launcher, named
and drawn as before, with its own settings.

Version 2 (2.0.0 on, on `main`) is one launcher for every console the recompilations run on (PlayStation 2, Saturn,
PlayStation): docs/V2.md holds its decisions, the layout and the order of the work. A game on a 1.x tag moves to it
with its next release; the 1.x tags get no new work.

| Folder | What |
| --- | --- |
| `core/` | Portable C++20 both systems' launchers share: where a launcher keeps what (`layout`), moving an earlier layout's files (`move`), the settings table (`settings`), command templates (`command`), builds and the setup worker's progress (`build`), disc images (`disc`) and the ZIP reader (`zip`). |
| `consoles/` | What every game of a console shares (`ps2.json`, `ps1.json`): settings, the setup worker's and the game's command lines, the ready rule, the player's files, the texts of its pages, and whether the launcher's window has Common Controls 6 (`windows_manifest`: `window`, as the PlayStation launchers were made, or `dialog`, only the installation dialog, as the PlayStation 2 ones were). |
| `windows/` | The Windows launcher (Win32 C++ with GDI+; art drawn in code), the installer (`WindowsInstall`), the bundle and update helpers. |
| `linux/` | The Linux launcher, one program (SDL 3 and Dear ImGui, cross-compiled by the packager): its commands for a terminal and RecompLauncher and its window (`LauncherLinux`), the Windows launcher's look drawn with Dear ImGui (`LinuxView`), and its own file, the files it carries and installing it for the user (`LinuxBundle`). |
| `tools/` | The packager and release tools: `recomp_profile.py` (the game's profile), `recomp_package.py`, `recomp_updates.py` (WinSparkle feed signing), `recomp_release_check.py`, `recomp_history.py`, `recomp_icon.py`, and `recomp_game_checks.py` (the checks every game's tests run against its own profile and files). |
| `docs/` | `V2.md`: version 2's decisions, layout and order of work. The standards every recomp follows, whether or not it uses this launcher yet: `RULES.md`, the hard rules (every setting in three places) and how a standard changes; `SETTINGS.md`, the settings tabs, which setting goes on which, the names to use, how settings are added, and what needs a rebuild; `IN_GAME_MENU.md`, the in-game menu, the keys the program keeps and on-screen messages. Read them before changing what they cover. |
| `tests/` | This repository's own tests: `test_profile.py`, `test_core.py` (which builds `tests/core/*.cpp` and `tests/windows/*.cpp` for Windows and, in WSL or natively, Linux) and `test_linux.py` (the Linux program built for a made-up game and run: its commands, layouts, moves and window). |

## How a game uses it

- **A copy, not a link.** The game keeps a copy of one version in `src/recomp-launcher`, taken whole by its
  `scripts/update_launcher.py <clone> <tag or commit>`, which also writes `src/recomp-launcher.txt` (the version, its
  commit and each file's SHA-256). The game's tests check the copy against that record, and the game's packager only
  ever builds from committed files, so a release always names the launcher version it was made from.
- **A profile.** `release/game.json` holds everything that belongs to the game (see below). The packager writes it as
  `game.h` for the Windows launcher and `game_linux.h` for the Linux one, and both read `game_settings.h` and
  `game_commands.h` (the settings and command lines of its console, `consoles/<console>.json`, with the game's own).
- **Its release scripts.** `release/package.py`, `update_tools.py`, `check_release.py`, `check_history.py` and
  `launcher_icon.py` stay in the game and hand over to the tools here through `release/shared_launcher.py`, which calls
  `recomp_profile.use(<game repository>)` first. The commands of a release do not change.
- **The shared checks.** A game's `tests/test_shared_launcher.py` imports `recomp_game_checks`: its copy of the
  launcher, its profile and the headers written from it, `recomplauncher.json` against the launchers' commands,
  settings and folders, what the packages carry, the release check on made-up folders and the update feed. The game's
  own tests keep what is the game's (its disc, its patches, its setup worker).
- **Its own build.** The setup workers (`scripts/prepare_windows.ps1`, `prepare_linux.sh`, `build_game.sh`) and the
  game's inputs stay in the game and are listed in the profile: the build folder's name (the runtime id) is made from
  them and the translator, not from the launcher, so a launcher change never makes players build the game again.

A game's repository layout is the one the tools expect: `release/` (version.txt, notes-<version>.md, notices/,
update-public-key.txt, launcher-catalogs.json, public-files.sha256), `recomplauncher.json`, `src/ps2-native-recomp`.

## The profile, release/game.json

| Key | Example (Mega Man X7 Recomp) | Used for |
| --- | --- | --- |
| `app` | `Mega Man X7 Recomp` | Window, messages, program and folder names, registry key, Start menu |
| `title` | `Mega Man X7` | The game window's title, "… is installed on this PC" |
| `disc` | `Mega Man X7 (USA)` | "Choose the image of your … disc" |
| `region` | `USA` | "USA disc setup" on Home |
| `serial` | `SLUS-20487` | The build folder (`Installations/<id>/<serial>`), its `ready` marker, Home |
| `system` | `PlayStation 2` | Home (in capitals), the file chooser, the memory card text, the Linux menu entry |
| `repository` | `desmou/MMX7Recomp` | Releases page, update feed, `recomplauncher.json` check |
| `files` | `Mega-Man-X7-Recomp` | Release file names (`<files>-Windows-x64.exe`, `<files>-v<version>-…`) and the Linux archive's folder |
| `id` | `mega-man-x7-recomp` | The Linux program's name (`~/.local/bin/<id>`), its XDG data folder and applications menu entry, `~/.config/<id>` |
| `env` | `MMX7` | Environment variables: `<env>_TEST_ACCOUNT`, `_GAME_ARGS`, `_NO_AUDIO`, `_INSTALL_ROOT`, `_TOOL_CACHE`, `_DATA`, `_UPDATE_KEY`, `_UPDATE_TOOLS`, `_PACKAGE_TOOLS` |
| `maintainer_folder` | | Optional: the folder under `~/.config` (the update key) and `~/.cache` (packaging tools) in place of `id` |
| `short` | `mmx7` | The installer's lock file (`.<short>-install.lock`, removed when setup ends) |
| `names` | `MegaManX7Recomp` | Window class and locks (`<names>Launcher`, `<names>Setup`) |
| `game_dir`, `build_dir`, `memory_card` | `games/mmx7`, `build/native-mmx7`, `mmx7.ps2` | PlayStation 2: where the build keeps the disc, ps2run and SDL2, and the card's file name |
| `program`, `disc_cue`, `disc_bin` | | PlayStation: the game program's name and the disc copy's two files the build keeps (`<serial>/disc/`) |
| `source_bundle` | `release/source_bundle.py` | PlayStation: the game's script that makes `source.zip`, the source its build is made from (its digest names the build folder) |
| `scripts`, `linux_scripts` | `scripts/prepare_windows.ps1`, … | The setup workers and game inputs players receive under `Source/` |
| `picture` | `{"lines": 224, "ultrawide": true, "sizes": [6 labels]}` | One picture's height (each resolution step adds it), whether Ultrawide is offered, the resolution list's labels |
| `display_hint` | | The text under the Display page's settings |
| `graphics_hint`, `setup_space` | | Optional: the text under the Graphics tab's settings (above the console's note), and the Setup Guide's space needed (`about 2 GB beyond the disc image`) |
| `disc_formats` | `["iso"]` | `["iso"]`, `["cue", "bin", "iso"]` when the game's setup also reads a CUE with its BIN, or `["cue", "chd"]`: the Choose ISO… or Choose disc… button, the file chooser, Home's line and the guide follow it |
| `other_disc_formats` | `disc_formats`' | For a game with other discs (`discs`) that it reads in more kinds than setup reads the first: some of `cue`, `bin`, `img`, `mds`, `mdf`, `iso`, the images looked at beside the chosen disc and offered by Add disc… |
| `discs` | | Optional: the discs the game takes, each `name` (the templates' `{disc:name}`), `label`, `products`, a Saturn header's `number` and `required`; for a console that gives each disc its own arguments, `setup` and `play` (`{path}`: its image), `env`, `legacy` (earlier launcher.ini keys), `env_legacy` (an earlier launcher's variables for it, cleared as the game starts), `missing` and `chosen` (the status line's texts while it is not found, and while it is the one chosen); without it one disc, the game's. Of several, the first one's label is what the player is asked to choose ("your <disc> Disc 1") |
| `chosen_in_drive` | | Optional, for a game of several discs read while it runs: the disc chosen is given first, in the first disc's place (it is in the drive as the game starts), and the first disc in its place |
| `added_disc` | | Optional, for a console whose setup can add something from another disc of the player's to the build (PlayStation 2), as another country's voices: `name` (its input in recomplauncher.json, `optional`, given as `--added-disc={input:<name>}`), `label` (what it gives), `disc` and `serial` (the disc), `file` (what setup makes of it, below `{region}`), and the Audio tab's note without it (`missing`) and with it (`note`). Build & updates then says whether it was added and has Add disc…, which works on the finished build; setup gets `{added}` (the `added` condition, with `add_only` when only this is to be done: the finished build stays as it is). A wrong file is named in a `wrong-input <name> <reason>` line |
| `controls_table` | | Optional: a table of the console's buttons on the Controls page in place of the device cards: `columns` (three or four headings) and `rows` (one to nine, a cell each; a cell may be blank), and with four columns its `layout` (`x` and `widths` of each column, the headings' y `heading`, the first row's `first`, the rows' `step`, the first rule's `rule`) |
| `build_sources`, `carried` | | Optional: the files whose digest names the build folder, and the folders and files the launchers carry as the game's source (`folders`, `files`, `left_out`), for a game without a `source_bundle` |
| `console` | `ps2` | Optional: the console (`consoles/<console>.json`); `ps2` when left out |
| `build_time` | `a few minutes` | How long the first build takes, in the Setup Guide |
| `documents` | | Optional: files the release archives carry beside README.md (`VERIFICATION.md`, `tests/verify_player.py`, …) |
| `editions` | | Optional, for a console whose games keep a memory card file: mods of the disc that setup also builds, each `{id, name, folder, memory_card}`. The game's setup names the one it built on the `ready` marker's second line (empty or `retail`: the disc itself); the launcher then gives the console's commands that mod's `{game_data}` (`folder` in the player's folder, where its keys.ini, seeded with the disc's, and its quick saves are) and `{memory_card}`, names it on Home, and accepts a mod's `.xdelta` patch besides a disc image: setup gets `{patch}` (the `patch` condition) with the disc's build the installation kept, or the disc the player chooses next. With editions, Set up from disc or patch… stays available after a build, so either may replace the other; `--prepare PATCH [IMAGE]` (Windows) and `setup <patch.xdelta> [<disc>]` (Linux) set up a mod from the command line |
| `options` | motion blur | The game's own on/off settings: `name` (the keys.ini line and the `--name=on\|off` Play option), `label`, `page` (the tab it goes on: `Gameplay` or `Controls`, at most two each; `Graphics`, at most three; `Interface`, at most four; `Audio` or `Accessibility`, at most six, and those tabs show only then; never `Display`, which is full; or `Cheats`, the page Gameplay opens, at most six, each `off` by default), `default`, `choices` (`[value, label]` in list order) and an optional `menu` word for the Linux help |
| `settings` | | Optional: more settings, written as the console's are (`core::Setting`), each on a tab (`page`: `gameplay`, `controls`, `display`, `graphics`, `audio`, `interface` or `accessibility`, or the page `cheats`, docs/SETTINGS.md): one kept in the game's own TOML files (`store` `file`) says what each choice writes (`sets`, `[file, path, literal]`) and how it is recognised (`match`; `!x` is anything else, an empty literal no value there), and what the game takes when its files do not say (`absent`); one an earlier launcher kept in launcher.ini names that key (`moved_from`), and the choice each of its values is when they are not the game's (`moved_values`, `{"1": "0"}`); one an earlier version of the game kept in other keys of its files gives, for each, the conditions, its value and the earlier keys emptied (`moves`: `{"when": [...], "value": "1", "sets": [...]}`, the first that holds, once). A path is `table.key`, or `@package/feature.key` for a mod's feature in a `[[feature]]` block |
| `art` | | `title` (the two lines above RECOMP, or three with `recomp` `inline`), `recomp` (`large`: RECOMP as the title's third line; `small`: a line in the kicker's type; `inline`: after the title's third line, in the kicker's type), `colors` (every colour the launcher draws: `#rrggbb`, or `#aarrggbb` for the artwork), `emblem` (`shapes` and `lines` around 0,0, or around an optional `origin`; or `items`, shapes as `picture`'s), `hero` (Home's picture: the gradient's `angle`, the `emblems` placed on it as `[x, y, size, angle]`, and `backdrop` shapes behind its grid) or `picture` (Home's picture whole, as a list of shapes: `gradient`, `dots`, `line`, `polygon`, `ellipse`, `glow` (from its box's centre, or its `focus`), `arc` (on an ellipse turned `turn` degrees about its box's centre, if it says), `round`, `emblem`, and `clip` holding its own) and `icon` (facets on a 64-unit square) |

`recomp_profile.check` lists what is missing or malformed. All art must be original: no logos, characters, box art or
screenshots of the game.

## Changing the launcher

1. Change it here, run `python -B -m unittest discover -s tests` and commit. The tests use a made-up game's profiles
   (no ultrawide, settings on the Controls page, none at all, a PlayStation game with its own picture); with `RECOMP_LAUNCHER_CXX` (LLVM-MinGW's clang++) and
   `RECOMP_LAUNCHER_WINSPARKLE` (the WinSparkle release folder) set they also compile the Windows launcher for each and
   build and run the core's tests and the installer's (under a test account); with `RECOMP_LAUNCHER_WSL` (a WSL
   distribution with g++) the core's tests also run on Linux. With `RECOMP_LAUNCHER_LINUX_TOOLS` (a folder for the
   pinned Linux build-tool pack, Dear ImGui and Inter: the packager's tool cache) and a clang++ that targets Linux
   (the plain `clang++` beside `RECOMP_LAUNCHER_CXX`, or `RECOMP_LAUNCHER_LINUX_CXX`) they build the Linux program and
   run it in that WSL distribution, its window on SDL's dummy video driver, driven by `<ENV>_TEST_SCRIPT` steps.
2. In each game that should have it: `python scripts/update_launcher.py ../recomp-launcher <commit or tag>`, then
   `python release/package.py --write-manifest` and the game's unit tests, and package it.
3. A change meant to leave a game as it was should leave its package's support archive as it was, and every launcher page
   the same to the pixel. Each game's move here was checked so against its
   last release: Mega Man X7's and Galerians: Ash's pages were the same to the pixel; Mega Man X8 and Contra, from older
   launchers, kept Home, the picture page and Build & updates to the pixel and took the newer Display, Game and Controls
   layout (Mega Man X8's Controls settings had overlapped the device cards).

A history check of a game accepts the paths where games kept their own launcher before it was shared
(`release/install_windows.ps1`, `release/launcher_linux.sh`, `tests/windows_install.ps1`).

## License

GPL-3.0-only (`LICENSE`). The launcher, packager and installer derive from those of Mega Man X8 Recomp
(desmou/MMX8Recomp), Contra: Shattered Soldier Recomp (desmou/CSSRecomp), Galerians: Ash Recomp (desmou/GARecomp) and
Mega Man X7 Recomp (desmou/MMX7Recomp), and the Windows launcher and its installer from the launcher of Command Mission
Recomp (desmou/MMXCMRecomp), all GPL-3.0-only; the original author notices are retained. The packager fetches
LLVM-MinGW and WinSparkle from their publishers and checks their digests; each game's `THIRD_PARTY.md` lists their
notices. For the Linux program it fetches the retcomm Linux build-tool pack (its system root and SDL 3), Dear ImGui and
the Inter typeface, also checked by their digests; their notices go with the program (`Notices/linux-launcher.txt`).
