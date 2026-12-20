# Mega Man X8 Recomp v0.5.2

Play the USA PlayStation 2 edition of *Mega Man X8* on Windows x64, and try it on Linux x64 (experimental). The launcher builds a native game on your PC from your own disc.

> **USA PlayStation 2 disc required.** Use an `.iso` image of your own disc (`SLUS-20960`).

### Changed in this release

- **First setup works again.** Since 19 December the site that served BusyBox, a few small Unix commands the build tools need, refuses every download, so a first setup stopped while fetching the build tools. Setup now fetches the same file, checked against the same checksum, from a copy kept with this project's runtime when that site refuses it.
- **The downloaded launcher finds your installation.** Opening a newly downloaded launcher on a PC with a Standard installation used to offer setup as if the game had never been set up. It now opens your installed launcher straight away, or, if your installation is older, asks whether to update it. Choose No to set up a separate installation instead.
- **Old builds no longer pile up.** Each version that changes the game builds it again, and every earlier build was kept. Once a new build is ready, an installation now keeps it and the one before it, so the previous version still opens from its own launcher, and removes anything older. Saves and settings are never touched.
- **Tidier Standard installations.** The first start after this update moves the built game and its tools from `%LOCALAPPDATA%\Programs\Mega Man X8 Recomp\Data` to `%LOCALAPPDATA%\Mega Man X8 Recomp`, and leaves a link in their place. Your memory card, quick saves and settings stay where they are, in `%APPDATA%\Mega Man X8 Recomp`. The launcher says once where things went, and `logs\moved.log` lists each step. Portable installations and RecompLauncher's are left as they are.
- **A Linux launcher with a window.** On Linux the launcher is now one program with the same pages and settings as the Windows launcher, instead of a script for the terminal. It still answers the same commands in a terminal (`help` lists them).
- **A stopped Linux setup can be run again.** If a setup or an update on Linux stopped after it had linked the disc image (the window closed during the build, a download that failed), every later attempt stopped at “Preparing the game folder”. It now goes on.
- **Settings named as in PC games.** The launcher's settings are grouped in the tabs most PC games use (Gameplay, Controls, Display, Graphics, Interface) and named as they are: **Internal resolution**, **Scaling filter**, **Aspect ratio** and **Window mode**, in the launcher, the quick menu, RecompLauncher and `keys.ini` alike. Your settings are kept.
- **Nintendo controllers' buttons by their place.** A Nintendo Switch controller's face buttons now work by their place, as the Nintendo button prompts show them: the bottom button is Cross on every controller. Before, the Switch's A, on the right, worked as Cross while the prompts showed B for it ([issue #1](https://github.com/desmou/MMX8Recomp/issues/1)).

This version brings the runtime's newer fixes, so the launcher builds the game again once from the disc image your installation kept; the game plays as before, and saves and settings are kept. Accept the update when it is offered, or click **Build & updates → Check for Updates…**.

### Download

- **Windows x64.** Open the standalone EXE, click **Choose ISO…**, choose Standard or Portable and select a writable folder. First setup needs internet and about 2 GB beyond your image. [Windows launcher](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.2/Mega-Man-X8-Recomp-Windows-x64.exe)
- **RecompLauncher.** Extract the ZIP to a library folder, keeping the EXE and `recomplauncher.json` together, then choose **Add a build**. [Windows x64 ZIP](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.2/Mega-Man-X8-Recomp-v0.5.2-Windows-x64.zip)
- **Linux x64 (experimental).** Unpack the archive and open **mega-man-x8-recomp**, or run `./mega-man-x8-recomp setup` followed by the path of your image. [Linux archive](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.2/Mega-Man-X8-Recomp-v0.5.2-Linux-x64.tar.gz)
- **Source archives.** GitHub supplies the source for this tag. [Tagged source](https://github.com/desmou/MMX8Recomp/tree/v0.5.2)

### Known limitations

Tested for this version: a recorded 13-minute session replayed on 0.5.1 and on 0.5.2 gave the same pictures throughout, and updates from 0.5.1 installations were tried on Windows (Standard and Portable) and on Linux under WSL2. The Linux version has been tested only on Ubuntu 24.04 under WSL2, which is too slow to play, and HDR is not available on Linux. On Windows, a complete playthrough, hands-on controller testing (a Nintendo controller included), AMD and Intel graphics cards and Windows 10 remain open. [Player guide](https://github.com/desmou/MMX8Recomp/blob/v0.5.2/README.md#known-limitations) · [Component notices](https://github.com/desmou/MMX8Recomp/blob/v0.5.2/THIRD_PARTY.md)
