# Mega Man X8 Recomp

[![GitHub stars](https://img.shields.io/github/stars/desmou/MMX8Recomp?style=flat)](https://github.com/desmou/MMX8Recomp)
[![Windows preview 0.5.1](https://img.shields.io/badge/Windows_preview-v0.5.1-blue)](https://github.com/desmou/MMX8Recomp/releases/tag/v0.5.1)
[![GPL-3.0-only](https://img.shields.io/badge/license-GPL--3.0--only-blue)](LICENSE)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

**Mega Man X8** for PlayStation 2 runs natively on PC using a copy you build from your own disc, at up to 4K and 240 frames per second, with optional widescreen and HDR. Windows x64 is the supported platform for this preview; an experimental [Linux version](#linux) builds the game with your distribution's own compiler. [Download the Windows launcher](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.1/Mega-Man-X8-Recomp-Windows-x64.exe) · [Linux archive](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.1/Mega-Man-X8-Recomp-v0.5.1-Linux-x64.tar.gz) · [0.5.1 release notes](release/notes-0.5.1.md)

The downloads are version 0.5.1. This page already describes the next version, v0.5.2, which is not released yet: texture packs, Japanese voices, the cheats and the quick menu's tabs, for example, are not in 0.5.1.

> **USA PlayStation 2 disc required.** Use an `.iso` image of your own disc, serial `SLUS-20960`. Convert a CHD or CSO copy to ISO first. The launcher contains no game data.

## What you need

An Intel or AMD x64 PC with Windows 10 or 11, a graphics card with a Direct3D 12 driver, a writable install folder and about 2 GB free beyond your disc image. First setup needs internet: the launcher downloads its own compiler and build tools (about 350 MB) and compiles the game on your PC. Nothing else has to be installed.

## Set it up

### 1. Install the game

1. Open **Mega-Man-X8-Recomp-Windows-x64.exe** and click **Choose ISO…** when you’re ready to select your disc image.
2. Choose **Standard** for a Start menu shortcut and account-based saves, or **Portable** to keep the game and saves together. Select a writable folder and click **Install**.
3. Let the launcher check the disc and build the game. The status line names the current step, and **Build & updates → Open Log** shows the details. The build took about six minutes on a recent desktop PC; an older PC or a slow connection needs longer.

The installation keeps your disc image available to the game: as a link that takes no extra space when the image is on the same drive, or as a copy (another 2.3 GB) when it is on a different one.

**Using RecompLauncher.** Extract the Windows x64 ZIP to a library folder, keeping the EXE and `recomplauncher.json` together. In RecompLauncher, enable **Settings → Developers → Developer tools**, then choose **Add a build** and select that folder. In Easy Setup, choose your USA disc image and start the build. Play opens the game directly, including offline after setup. The game page offers window mode, resolution, frame rate and picture settings.

Managed saves and settings live under `recompdata` in that library folder. For a local **Add a build** entry, copy `recompdata/Memory Cards/mmx8.ps2` and `recompdata/keys.ini` to back them up. The disc image has 2,447,998,976 bytes and CRC32 `d2191196`, the values Redump lists for the USA disc. An image of another size is accepted when the game program on it is the retail one.

### 2. Check the installation

The Home button changes to **Play** when the game is ready. After playing and saving, a Portable installation contains these files.

```text
Mega Man X8 Recomp.exe
portable.txt               Marks the folder as Portable
Data/
  Installations/           Built game
  Tools/                   Compiler and build tools
  Source/                  The launcher's own files, unpacked from it
  Memory Cards/mmx8.ps2    Memory card
  keys.ini                 Keys and graphics settings
  launcher.ini             The launcher's own settings
  states/                  Quick saves
  textures/                A texture pack, if you add one
  logs/                    The launcher's and the game's logs
```

### 3. Play

Press **Play**. The installed game can run offline. Save to the memory card from the game's own menus as on the console, or press **F5** for a quick save of the whole game and **F8** to load it.

### If something goes wrong

- If the disc is rejected, the launcher says what it found. It accepts the USA disc `SLUS-20960` with its original game program, in `.iso` form, and for the Japanese voices the Japanese disc `SLPM-65730`.
- If the build stops, open **Build & updates → Open Log**; the reason is at the end. Choose the image again to retry. Tools already downloaded are kept.
- If a download fails, check the connection and any security software that blocks downloads from GitHub, python.org or frippery.org, then retry.
- If setup says a folder’s path is too long, move the game folder nearer the drive root, such as `C:\Games`, and set it up again.
- If a scene stutters the first time you see it, the game met a vector program that the test run during setup did not reach and compiled it on the spot. It is kept for the next time; **Build & updates → Rebuild game** builds everything recorded so far into the game.
- If the picture cannot keep up, press **F1** and choose a lower resolution, or set **Frame rate** to Original.
- If something looks or sounds wrong, press **F9**. It saves a problem report in the `reports` folder beside your saves. Reports contain game data: keep them private and describe the problem in words when you report it.

### Linux

The Linux version is experimental. Its launcher is one program with the same pages and settings as the Windows launcher, which also answers commands in a terminal. It needs an x64 PC with glibc 2.35 or newer, an X11 desktop (or Wayland with XWayland), a Vulkan graphics driver, about 2 GB free beyond your disc image, and these packages for building the game:

| Distribution | Install command |
| --- | --- |
| Ubuntu 24.04, Debian 13 | `sudo apt install clang cmake ninja-build python3 libsdl2-dev pkg-config curl unzip libvulkan1 mesa-vulkan-drivers` |
| Fedora | `sudo dnf install clang cmake ninja-build python3 SDL2-devel pkgconf curl unzip vulkan-loader mesa-vulkan-drivers` |
| Arch | `sudo pacman -S --needed clang cmake ninja python sdl2 pkgconf curl unzip vulkan-icd-loader` |

The compiler must be clang 17 or newer; Ubuntu 22.04 and Debian 12 need clang-18 and libc++-18-dev from apt.llvm.org. Then unpack **Mega-Man-X8-Recomp-vX.Y.Z-Linux-x64.tar.gz** and open **mega-man-x8-recomp** in the unpacked folder. Choose your disc image, then **Install** (the launcher goes to `~/.local/bin` and the applications menu, the game and saves to `~/.local/share/mega-man-x8-recomp`) or **Keep it here** (a `Data` folder beside the launcher). In a terminal the same is:

```sh
./mega-man-x8-recomp setup ~/Games/Mega-Man-X8-USA.iso      # add --portable to keep it here
./mega-man-x8-recomp play
```

Setup checks the disc as on Windows, lists any missing package with the command that installs it and builds the game (the only download is the pinned wgpu-native graphics library, about 20 MB). `./mega-man-x8-recomp help` lists the other commands: `add-disc`, `rebuild`, `verify`, `check`, `keys`, `folders` and `shortcut`.

Settings are changed in the launcher's pages, in the quick menu (**F1**) or in `keys.ini`; the first start picks the resolution that fills the screen. `--fullscreen` opens the game fullscreen, and the Windows launcher's setting arguments, such as `--scale=4`, `--fps=120` or `--aspect=16:9`, are kept in `keys.ini`. To update, unpack the new archive and open its launcher: it asks before it replaces the installed one, rebuilds the game from the disc image the earlier installation kept if the new version changes the game itself, and keeps your saves. HDR is not available on Linux.

The archive also carries `recomplauncher.json`, so RecompLauncher on Linux can set the game up and start it with the same disc check, using its own data folder. RecompLauncher's catalog lists the game for Windows only for now, and the Linux archive has not been tried in RecompLauncher itself.

The Linux program was tried on Ubuntu 24.04 under WSL2: it updated an installation that 0.5.1's launcher script had set up, built the game again from the disc image that installation kept, kept the memory card and `keys.ini`, and the game ran its first 600 pictures. Its predecessor, the launcher script, was tested there too: setup from the disc, the opening, the menus and the first stage. WSL2 offers the game only CPU rendering (llvmpipe), which is too slow to play, so a native Linux PC with a Vulkan graphics driver is needed to play; speed, controllers and other distributions have not been checked there yet.

### Updating

From version 0.3.0 the standalone launcher updates itself. It checks once a day, or when you click **Build & updates → Check for Updates…**, shows the release notes, and downloads and installs the new launcher after verifying it against the project's update key. If the new version changes the game itself, it rebuilds the game from the disc image your installation kept. Your memory card, quick saves and settings stay. Clear **Check for launcher updates automatically** to turn the daily check off.

From 0.2.0 or older, update by hand once: download the new EXE, close the game and the old launcher, open the new EXE, click **Use existing installation…** and select the folder containing the installed launcher. Under RecompLauncher, that launcher brings the updates.

The first start after an update from 0.5.1 or earlier tidies a Standard installation in the default folder: the built game and its tools move from `%LOCALAPPDATA%\Programs\Mega Man X8 Recomp\Data` to `%LOCALAPPDATA%\Mega Man X8 Recomp`, and a link is left in their place for the earlier launcher. Your saves do not move. The launcher says once where things went, and `logs\moved.log` lists each step.

## Saves and removal

| Mode | Player data folder | Built game, tools and logs |
| --- | --- | --- |
| Standard | `%APPDATA%\Mega Man X8 Recomp\` | `%LOCALAPPDATA%\Mega Man X8 Recomp\` (or `Data\` in a folder you chose) |
| Portable | `Data\` inside the chosen installation folder | the same |
| RecompLauncher | `recompdata\` in the library folder | the same |
| Linux | `~/.local/share/mega-man-x8-recomp/`, or `Data/` beside a portable launcher | the same |

With the game and launcher closed, back up `Memory Cards\mmx8.ps2`, `keys.ini` and `states`. To move a Portable installation, move the whole folder and reopen **Mega Man X8 Recomp.exe**. To uninstall it, back up `Data` outside that folder first, then delete the folder. For Standard, delete the installation folder (`%LOCALAPPDATA%\Programs\Mega Man X8 Recomp` unless you chose another), `%LOCALAPPDATA%\Mega Man X8 Recomp` and the Start menu shortcut. Your account retains the player data.

## Display and graphics

Choose the settings in the launcher's **Gameplay**, **Display**, **Graphics**, **Audio** and **Interface** pages, or press **F1** during play to open the quick menu over the paused game. It has the same settings on the same tabs, and both write the same lines of `keys.ini`.

**Gameplay**: how the game plays.

- **Cheats** opens a page of its own, with **Infinite health** and, during play, the game's secret codes. See [Cheats](#cheats) below.

**Display**: how the picture reaches your screen.

- **Window mode** opens the game in a window or fullscreen. **F11** or **Alt+Enter** switches during play, and the choice is kept.
- **Frame rate** shows pictures made between the game's own 60 a second, for 120, 180 or 240 pictures a second on a screen that refreshes that fast. The game itself runs at its original speed, and its picture arrives about a hundredth of a second later. Original turns this off.
- **Aspect ratio** chooses the console's 4:3 picture or **Widescreen (16:9)**. See [Widescreen](#widescreen) below. **F1** switches it during play.
- **VSync** sets how pictures wait for the screen. **Fast** shows the newest picture at each refresh, with no tearing and no waiting. **On** makes every picture wait for a refresh. **Off** shows each picture at once, and a tear line can show.
- **HDR** shows the game on an HDR screen. See [HDR](#hdr) below.

**Graphics**: how the game's picture is made.

- **Internal resolution** draws the game at 1 to 6 times the console's own resolution. 3× fills a 1080p screen, 4× a 1440p screen and 5× a 4K screen. The launcher picks the step that fills your screen the first time.
- **Scaling filter** chooses how the picture is enlarged to the window: sharp, crisp or soft, each with or without smoothed edges. **F2** switches to the next filter during play, going round all six.
- **Text and menus** sets how sharply the 2D parts are drawn above 1×.
- **Texture pack** draws a texture pack made for PCSX2 in place of the game's textures. See [Texture packs](#texture-packs) below. **F1** switches it during play.

**Audio**: what you hear.

- **Voices** chooses the language the characters speak, English or Japanese. Japanese needs your own Japanese disc. See [Japanese voices](#japanese-voices) below. A change in the launcher or with **F1** is used when the game next starts.

**Interface**: what is drawn over the picture.

- **FPS counter** shows two rates in the top left corner: the pictures shown on the screen (amber) and the game's own frames (green). **Rates and frame times** adds a graph of the time between the last pictures, in the same colours, with faint lines at 60 and 30 a second.
- **Button prompts** chooses the icons the game shows in its menus and messages; see [Controls](#controls).

On a laptop with two graphics chips, the game asks Windows for the faster one.

### Cheats

Cheats are off when you first install. They are in the launcher under **Gameplay → Cheats…**, and during play under **F1**, **Gameplay → Cheats**.

- **Infinite health** heals every hit at once. What ends a life at a stroke, such as a fall, still does. It switches at any time.
- **Unlock …** enters one of the game's own secret button codes for you: Ultimate Armor X, Black Zero, White Axl, the Sigma Blade, the navigators Alia, Layer and Pallette to play as, and the fight against Cut Man. These are in the quick menu only, and work while the title screen says **Press Start**. A message says whether the game took the code.

The game gives what a code unlocks to the next game you start, in Normal or Hard; it gives nothing in Easy. If you then save, it is on your memory card too. The memory card is copied before the first unlock, to `Memory Cards\mmx8.backups\mmx8.before-unlocks.ps2` in the player data folder, and that copy is never replaced.

Testing covered Infinite health with X and Axl in the opening stage and its boss, and the eight codes with new games in all three difficulties. The game's program gives the unlocks to a loaded save as well, but that has not been tried.

### Widescreen

Widescreen is off when you first install. With it on, the game's 3D view is widened so each stage shows more at the sides, and nothing is stretched. It switches without rebuilding the game, so you can turn it on and off at any time.

- The status bars move out to the sides, each the same distance from its edge of the screen as in 4:3: your life and weapon gauges, the ride armor's gauge and the combo counter on the left; the metal counter, a boss's life gauge, the stage timer and the loading screen's ACCESS sign on the right. The corner panels of the weapon get screen go to their corners.
- The message window, character portraits, a boss's name as it is brought in and the menus keep their own shape, in the middle of the wider picture.
- Screens with no 3D, such as the title screen and the main menus, and the opening films are shown 4:3 with black bars at the sides.
- Testing covered the opening, the title screen, the menus, the first stages, conversations, bosses and their introductions, the weapon get screen, the timed Troia Base stage and a ride armor. Later stages and the ending have not been checked in widescreen. If a scene looks wrong, switch **Aspect ratio** back to Original (4:3) and please report the stage and what you saw.

The widened view comes from nemesis2000's widescreen patch in PCSX2's community collection, built into the game as three instructions that switch on and off (`scripts/mmx8-widescreen.txt`).

### Texture packs

The game can draw the pictures of a texture pack made for PCSX2, for the USA version (`SLUS-20960`), in place of its own textures. No pack comes with the game.

1. Make a folder named `textures` in the player data folder, beside `keys.ini`. **Gameplay → Open saves folder** opens that folder.
2. Put the pack's files in it as they are, `.dds` or `.png`, with their folders and names unchanged.
3. Start the game. The folder is read each time the game starts.

**Texture pack** is on by default, and without a pack nothing changes. Turn it off to compare the pictures during play.

- Pictures are kept at up to 4 times the size of the game's textures, in up to 512 MB of graphics memory. Larger ones are reduced as they load.
- A picture loads when its texture is first drawn, so the game's own texture can show for a moment.
- A pack asks more of the graphics card, most of all at a high internal resolution. If the picture cannot keep up, lower **Internal resolution**.
- Testing covered part of one pack in the jungle stage, on one PC with an Nvidia card.

### Japanese voices

With your own copy of the Japanese edition, the characters can speak Japanese: in the dialogue, in battle and in the films. The text and the pictures stay those of the USA disc. No voices come with this project.

1. Make an `.iso` image of your **Rockman X8 (Japan)** disc, `SLPM-65730`.
2. Set the game up from the USA disc as usual, then choose **Build & updates → Add disc…** and select the Japanese image. The launcher checks it and takes the voices, usually in less than a minute, without building the game again. They take about 230 MB; the Japanese image is not needed after that.
3. Set **Audio → Voices** to **Japanese** and start the game.

In RecompLauncher, choose the Japanese image under the game's add-ons when you set it up. On Linux, `./mega-man-x8-recomp add-disc <image>` does the same as **Add disc…**.

- A quick save goes on with the voices it was made with, whichever language is chosen. Memory card saves have no language.
- The demo film shown when the title screen is left alone is cut differently on the Japanese disc and keeps its English sound.
- Testing covered the opening film, the start of the game and the first stage with its boss. Later stages and the endings have not been played with the Japanese voices.

### HDR

HDR is off when you first install. It needs **Use HDR** turned on for the screen in Windows (**Settings → System → Display**), and the game's Direct3D 12 renderer, which Windows PCs use. The quick menu shows whether the picture is in HDR, and why not when it isn't.

- **HDR paper white** is how bright ordinary white is. **Windows' SDR brightness**, the default, follows the SDR content brightness slider in Windows' HDR settings, so the game matches the rest of the desktop. You can also pick a level from 80 to 400 nits.
- **HDR highlights** lets the brightest parts of the picture, such as shots, flashes and glows, rise above paper white, up to 600 nits by default and never past your screen's own peak. Colours below about 80% of white stay exactly as in SDR. **Not raised** keeps the SDR picture as it is, shown on the HDR screen.

The PlayStation 2 drew no light brighter than white, so the extra brightness comes from stretching the colours already closest to white. The quick menu and the FPS counter stay at paper white.

## Controls

A controller works as soon as it is plugged in; its buttons are those of the PlayStation pad in the same places. If a stick drifts, raise **Controls → Stick dead zone** in the launcher, or **Stick dead zone** in the quick menu.

**Button prompts** chooses the button icons the game shows in its menus and messages: **PlayStation** (Cross, Circle, Square, Triangle), **Xbox** (A, B, X, Y), **Nintendo Switch** (B, A, Y, X, in the same places as the Xbox letters' buttons) or **The game's own**. **Automatic**, the default, follows the controller in port 1 and keeps the game's own icons with a keyboard. The icons are drawn sharply at the game's resolution from Kenney's Input Prompts (CC0). Set it in the launcher's **Interface** page or the quick menu. The keyboard and mouse stand for the pad's buttons as follows.

| PlayStation button | Default keys |
| --- | --- |
| D-pad | Arrow keys |
| Left stick | W, A, S, D |
| Right stick | I, J, K, L |
| Cross | Space, Enter |
| Circle | E, middle mouse button |
| Square | Left mouse button |
| Triangle | Right mouse button |
| L1 / R1 | Left Shift / F |
| L2 / R2 | Q / R |
| Start | Esc |
| Select | Tab, Backspace |

Press **F1** and choose **Controls → Keyboard keys** to see or change them during play, or use **Controls → Edit keys…** in the launcher to open `keys.ini`. The function keys belong to the program: **F1** quick menu, **F2** next scaling filter, **F5** quick save, **F8** quick load, **F9** problem report, **F11** or **Alt+Enter** fullscreen. On a controller, hold Select and press Start for the quick menu.

In the quick menu, the arrow keys or the D-pad move and change a value, **Enter** or Cross is OK, **Q** and **E** or L1 and R1 change the tab, **Del** or Square puts a setting back to its default, and **Backspace** or Circle goes back. **F1**, **Esc** or Select and Start together close it. The mouse works too. **Gameplay → Reset all options** puts every setting back and turns the cheats off; your keys stay.

## Known limitations

Testing covered setup from the disc on one Windows 11 PC with an Nvidia card, the standalone and RecompLauncher command paths, the title screen, menus and the opening stage at 4K and 120 frames per second. A complete playthrough, hands-on controller testing, AMD and Intel graphics cards and Windows 10 remain open. Pictures made between the game's own can show brief artefacts around fast-moving objects and at scene changes. A scene the setup's test run did not reach compiles its vector programs the first time it is shown, which can stutter once. Widescreen was checked in the opening stages, conversations, bosses and their introductions, the weapon get screen, Troia Base, a ride armor, the menus and the transporter. Button prompts were checked in the stage select and options screens; an icon the game shows elsewhere keeps its original look until it is added to `scripts/mmx8-buttons.txt`. HDR was measured on one HDR10 screen with Nvidia graphics, in a window; fullscreen HDR and other screens have not been checked. The launcher's in-app update was tested only with a local test release. The move to this launcher was tried the same way, from the earlier launcher: a Standard and a Portable installation, each built from the disc and holding a memory card and a changed `keys.ini`, kept both byte for byte, and the Standard one built the game again in its new folder. The launcher is unsigned, so Windows SmartScreen may ask before opening it.

## Building from source

From a tagged source archive or a clean checkout, run the following in the folder containing `release/` with Python 3.11 or newer on Windows.

```powershell
python release/package.py --fetch-windows-tools
```

The packager verifies the pinned compiler download and writes the launcher, the RecompLauncher ZIP, the Linux archive and `SHA256SUMS` under `dist/`. The launcher itself, its installer, the Linux launcher and the release tools are the shared launcher in `src/recomp-launcher` (the version `src/recomp-launcher.txt` names), with this game's names and artwork from `release/game.json`. The launcher embeds the translator's source from `src/` and the build scripts only. `python3 release/package.py --linux-only` writes just the Linux archive. Its launcher is compiled against a pinned Linux build-tool pack the packager downloads: on Linux with that pack's own clang, on Windows with LLVM-MinGW's (`--fetch-windows-tools`) or another clang++ given with `--linux-cxx`. `python release/check_release.py dist/<release folder>` checks a release before it is uploaded: one package per system, each a valid archive holding the program and `recomplauncher.json` that launchers start, the checksums, the update feed and the catalog file patterns in `release/launcher-catalogs.json` (`--live` also reports what the live catalogs would pick).

The packager also fetches the pinned WinSparkle 0.9.4 SDK and checks its SHA-256. A launcher built this way reads the project's update feed and accepts only releases signed with the project's key (`release/update-public-key.txt`); pass `--public-key ""` to build one that opens the Releases page instead. `python release/update_tools.py sign dist/<release folder>` signs a release with the maintainer's private key and writes the `appcast.xml` that is uploaded with it. The private key never leaves the maintainer's PC.

The default launcher uses the project's own artwork. To build a launcher with your own artwork, install Pillow on the build machine and pass `--launcher-art <folder>` to the packager. Supply a square `icon.png` (256 px or larger), a 16:9 `backdrop.jpg`, and a transparent `title-logo.png`. The packager embeds them in the EXE.

## Contributing

Report the launcher version, install mode, Windows version, GPU and driver, the stage or menu, and steps to reproduce the issue. For a rights concern, identify the affected path or release. Keep disc images, generated game code, problem reports, saves and captures private. Remove personal paths from log excerpts.

Submit original or appropriately licensed source with its notices and use synthetic test fixtures. Update the corresponding SHA-256 entries in `release/public-files.sha256` in the same commit; `python release/package.py --write-manifest` writes them from a reviewed working tree. The packager verifies the committed tree or the files in a source archive. A full checkout can also verify the release history.

```powershell
python -m unittest discover -s tests -p "test_*.py"
python release/check_history.py
python release/package.py --check
```

## License

Copyright © 2026 Mega Man X8 Recomp contributors. The project’s original code and documentation are licensed under the GNU General Public License, version 3 only (`GPL-3.0-only`). Third-party components retain their own licenses. [Project license](LICENSE) · [Upstream authors and component licenses](THIRD_PARTY.md)

The game and its trademarks belong to their respective owners. This is an independent project unaffiliated with Capcom or Sony Interactive Entertainment.
