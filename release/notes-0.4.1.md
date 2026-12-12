# Mega Man X8 Recomp v0.4.1 — widescreen status bar fixes

Play the USA PlayStation 2 edition of *Mega Man X8* on Windows x64. The launcher builds a native game on your PC from your own disc.

> **USA PlayStation 2 disc required.** Use an `.iso` image of your own disc (`SLUS-20960`).

### Fixed in this release

- **Message windows stay in the middle.** In widescreen, v0.4.0 pushed the message window and its portraits to the left during conversations, and could split the top window apart. They keep their own place again.
- **Boss names stay in the middle.** The boss's name on the screen that brings a boss in is centred again.
- **Boss gauge moves as one.** A boss's life gauge no longer comes apart while it slides in at the start of a fight.
- **Weapon get screen.** All four corner panels of the screen that shows a new weapon now go to the corners of the wider picture; before, only the bottom two did.
- **Loading sign.** The ACCESS sign keeps its place at the right edge.

Your life and weapon gauges, the combo counter, the metal counter, the ride armor's gauge, a boss's gauge and the timer still move to the edges, and the menus stay in the middle. The status bars only change in widescreen; 4:3 is as before.

The launcher updates itself from version 0.3.0 or 0.4.0: accept the update when it is offered, or click **Build & updates → Check for Updates…**.

### Download

- **Windows x64.** Open the standalone EXE, click **Choose ISO…**, choose Standard or Portable and select a writable folder. First setup needs internet and about 2 GB beyond your image. [Windows launcher](https://github.com/desmou/MMX8Recomp/releases/download/v0.4.1/Mega-Man-X8-Recomp-Windows-x64.exe)
- **RecompLauncher.** Extract the ZIP to a library folder, keeping the EXE and `recomplauncher.json` together, then choose **Add a build**. [Windows x64 ZIP](https://github.com/desmou/MMX8Recomp/releases/download/v0.4.1/Mega-Man-X8-Recomp-v0.4.1-Windows-x64.zip)
- **Source archives.** GitHub supplies the source for this tag. [Tagged source](https://github.com/desmou/MMX8Recomp/tree/v0.4.1)

### Known limitations

A complete playthrough, hands-on controller testing, AMD and Intel graphics cards and Windows 10 remain open. Widescreen was checked in the opening stages, conversations, bosses and their introductions, the weapon get screen, Troia Base, a ride armor, the menus and the transporter; the boss WARNING sign, game over and later stages have not been checked. Button prompts were checked in the stage select and options screens; icons the game shows elsewhere keep their original look until they are added. HDR was measured on one HDR10 screen with Nvidia graphics, in a window; fullscreen HDR and other screens have not been checked. [Player guide](https://github.com/desmou/MMX8Recomp/blob/v0.4.1/README.md#known-limitations) · [Component notices](https://github.com/desmou/MMX8Recomp/blob/v0.4.1/THIRD_PARTY.md)
