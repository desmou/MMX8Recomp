# Mega Man X8 Recomp v0.4.0 — HDR, button prompts and widescreen status bars

Play the USA PlayStation 2 edition of *Mega Man X8* on Windows x64. The launcher builds a native game on your PC from your own disc.

> **USA PlayStation 2 disc required.** Use an `.iso` image of your own disc (`SLUS-20960`).

### New in this release

- **HDR.** On a screen with **Use HDR** turned on in Windows, the game can show in HDR. Ordinary white matches the rest of the desktop, and the brightest parts of the picture, such as shots, flashes and glows, rise above it, up to 600 nits by default and never past your screen's own peak. Colours below about 80% of white stay exactly as in SDR.
- **HDR paper white** sets how bright ordinary white is. By default it follows Windows' SDR content brightness.
- **HDR highlights** sets how bright the brightest parts may become, or keeps them as in SDR.

- **Button prompts.** The game's button icons can show as **PlayStation** (Cross, Circle, Square, Triangle), **Xbox** (A, B, X, Y) or **Nintendo Switch** buttons, drawn sharply at the game's resolution from Kenney's Input Prompts (CC0). **Automatic**, the default, follows the controller you plug in; **The game's own** keeps the original icons.
- **Widescreen status bars.** In widescreen, a boss's life gauge and the Troia Base timer now move to the right edge, and the ride armor's gauge to the left, each keeping its 4:3 margin, like your life gauge and the metal counter.

The HDR settings are on the launcher's **Graphics → Picture** page and button prompts on its **Controls** page. Both are also in RecompLauncher's settings and in the quick menu (**F1**) during play. The quick menu shows whether the picture is in HDR, and why not when it isn't.

The launcher updates itself from version 0.3.0: accept the update when it is offered, or click **Build & updates → Check for Updates…**.

### Download

- **Windows x64.** Open the standalone EXE, click **Choose ISO…**, choose Standard or Portable and select a writable folder. First setup needs internet and about 2 GB beyond your image. [Windows launcher](https://github.com/desmou/MMX8Recomp/releases/download/v0.4.0/Mega-Man-X8-Recomp-Windows-x64.exe)
- **RecompLauncher.** Extract the ZIP to a library folder, keeping the EXE and `recomplauncher.json` together, then choose **Add a build**. [Windows x64 ZIP](https://github.com/desmou/MMX8Recomp/releases/download/v0.4.0/Mega-Man-X8-Recomp-v0.4.0-Windows-x64.zip)
- **Source archives.** GitHub supplies the source for this tag. [Tagged source](https://github.com/desmou/MMX8Recomp/tree/v0.4.0)

### Known limitations

A complete playthrough, hands-on controller testing, AMD and Intel graphics cards and Windows 10 remain open. Widescreen was checked in the opening stages, a boss, Troia Base and a ride armor. Button prompts were checked in the stage select and options screens; icons the game shows elsewhere keep their original look until they are added. HDR was measured on one HDR10 screen with Nvidia graphics, in a window; fullscreen HDR and other screens have not been checked. [Player guide](https://github.com/desmou/MMX8Recomp/blob/v0.4.0/README.md#known-limitations) · [Component notices](https://github.com/desmou/MMX8Recomp/blob/v0.4.0/THIRD_PARTY.md)
