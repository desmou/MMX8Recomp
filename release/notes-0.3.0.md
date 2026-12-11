# Mega Man X8 Recomp v0.3.0 — Updates and display settings

Play the USA PlayStation 2 edition of *Mega Man X8* on Windows x64. The launcher builds a native game on your PC from your own disc.

> **USA PlayStation 2 disc required.** Use an `.iso` image of your own disc (`SLUS-20960`).

### New in this release

- **Updates inside the launcher.** From this version the standalone launcher checks for a new release once a day, or when you click **Build & updates → Check for Updates…**. It shows the release notes, then downloads and installs the new launcher after verifying it against the project's update key. Clear **Check for launcher updates automatically** to turn the daily check off.
- **Widescreen keeps the 2D in shape.** The status bar, the message window, portraits and the pause menus are no longer stretched; they keep their shape in the middle of the wider picture. Screens with no 3D, such as the title screen and the main menus, are shown 4:3 with black bars.
- **VSync setting.** Fast (the default) shows the newest picture at each refresh with no tearing and no waiting, On makes every picture wait for the screen, and Off shows each picture at once.
- **FPS counter.** Shows the rate of the pictures on the screen and of the game's own frames, optionally over a graph of frame times.
- **Stick dead zone** for a controller stick that drifts.
- **Alt+Enter** switches fullscreen, as F11 does.
- On a laptop with two graphics chips, the game asks Windows for the faster one.

The new settings are on the launcher's **Graphics** and **Controls** pages, in RecompLauncher's settings, and in the quick menu (**F1**) during play.

Version 0.2.0 has no updater, so update to this version by hand once: download the new EXE, close the game and the old launcher, open the new EXE, click **Use existing installation…** and select the folder containing the installed launcher. The game is rebuilt from the copy of your disc it kept, in about a minute.

### Download

- **Windows x64.** Open the standalone EXE, click **Choose ISO…**, choose Standard or Portable and select a writable folder. First setup needs internet and about 2 GB beyond your image. [Windows launcher](https://github.com/desmou/MMX8Recomp/releases/download/v0.3.0/Mega-Man-X8-Recomp-Windows-x64.exe)
- **RecompLauncher.** Extract the ZIP to a library folder, keeping the EXE and `recomplauncher.json` together, then choose **Add a build**. [Windows x64 ZIP](https://github.com/desmou/MMX8Recomp/releases/download/v0.3.0/Mega-Man-X8-Recomp-v0.3.0-Windows-x64.zip)
- **Source archives.** GitHub supplies the source for this tag. [Tagged source](https://github.com/desmou/MMX8Recomp/tree/v0.3.0)

### Known limitations

A complete playthrough, hands-on controller testing, AMD and Intel graphics cards and Windows 10 remain open. Widescreen was checked only in the opening and the first stage. [Player guide](https://github.com/desmou/MMX8Recomp/blob/v0.3.0/README.md#known-limitations) · [Component notices](https://github.com/desmou/MMX8Recomp/blob/v0.3.0/THIRD_PARTY.md)
