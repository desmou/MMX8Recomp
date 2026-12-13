# Mega Man X8 Recomp v0.5.0 — experimental Linux version

Play the USA PlayStation 2 edition of *Mega Man X8* on Windows x64, and now try it on Linux x64. The launcher builds a native game on your PC from your own disc.

> **USA PlayStation 2 disc required.** Use an `.iso` image of your own disc (`SLUS-20960`).

### New in this release

- **Experimental Linux version.** Unpack the Linux archive and run `./mega-man-x8-recomp setup` with your disc image. Setup checks the disc as on Windows, lists any package that is missing with the command that installs it, builds the game with your distribution's own clang, and adds **Mega Man X8 Recomp** to the applications menu. It needs an x64 PC with a Vulkan graphics driver, clang 17 or newer, CMake, Ninja and SDL2. The README lists the packages for Ubuntu, Debian, Fedora and Arch.
- **Saves and settings on Linux.** Saves, quick saves and `keys.ini` go in `~/.local/share/mega-man-x8-recomp`, or in a `Data` folder beside the launcher with `--portable`. The quick menu (**F1**) works as on Windows, and the Windows launcher's setting arguments, such as `--scale=4`, `--fps=120` or `--aspect=16:9`, are kept in `keys.ini`. On first start the game picks the resolution that fills your screen.

Nothing changes in the game on Windows. The launcher updates itself from version 0.3.0 or later: accept the update when it is offered, or click **Build & updates → Check for Updates…**. After the update it builds the game again once from the disc image your installation kept.

### Download

- **Windows x64.** Open the standalone EXE, click **Choose ISO…**, choose Standard or Portable and select a writable folder. First setup needs internet and about 2 GB beyond your image. [Windows launcher](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.0/Mega-Man-X8-Recomp-Windows-x64.exe)
- **RecompLauncher.** Extract the ZIP to a library folder, keeping the EXE and `recomplauncher.json` together, then choose **Add a build**. [Windows x64 ZIP](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.0/Mega-Man-X8-Recomp-v0.5.0-Windows-x64.zip)
- **Linux x64 (experimental).** Unpack the archive and run `./mega-man-x8-recomp setup` followed by the path of your image. First setup needs internet and about 2 GB beyond your image. [Linux archive](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.0/Mega-Man-X8-Recomp-v0.5.0-Linux-x64.tar.gz)
- **Source archives.** GitHub supplies the source for this tag. [Tagged source](https://github.com/desmou/MMX8Recomp/tree/v0.5.0)

### Known limitations

The Linux version was tested only on Ubuntu 24.04 under WSL2: setup from the disc, the opening, the menus and the first stage. WSL2 renders on the CPU, which is too slow to play, so speed on a native Linux PC, graphics drivers, controllers, saving to the memory card and other distributions have not been checked. It has no window of its own yet, and HDR is not available on Linux. The archive carries `recomplauncher.json` for RecompLauncher on Linux, but that has not been tried, and RecompLauncher's catalog lists the game for Windows only for now. On Windows, a complete playthrough, hands-on controller testing, AMD and Intel graphics cards and Windows 10 remain open. [Player guide](https://github.com/desmou/MMX8Recomp/blob/v0.5.0/README.md#known-limitations) · [Component notices](https://github.com/desmou/MMX8Recomp/blob/v0.5.0/THIRD_PARTY.md)
