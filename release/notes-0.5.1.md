# Mega Man X8 Recomp v0.5.1

Play the USA PlayStation 2 edition of *Mega Man X8* on Windows x64, and try it on Linux x64 (experimental). The launcher builds a native game on your PC from your own disc.

> **USA PlayStation 2 disc required.** Use an `.iso` image of your own disc (`SLUS-20960`).

### Fixed in this release

- **Setup on exFAT and FAT32 drives.** With the game folder on a drive formatted exFAT or FAT32 (common on external and secondary drives), Windows setup stopped at "The build tools could not be fetched" while unpacking Ninja. Windows' own unpacker gives these files a 1970 date, which those drives cannot store. Setup now unpacks them another way when that happens, and it builds the game on such drives.
- **A clearer message.** When the build tools cannot be set up, the message no longer blames the internet connection for every failure: the lines above it say what went wrong.

Nothing changes in the game itself, but the launcher builds the game again once from the disc image your installation kept: accept the update when it is offered, or click **Build & updates → Check for Updates…**. If setup failed for you before, simply run it again.

### Download

- **Windows x64.** Open the standalone EXE, click **Choose ISO…**, choose Standard or Portable and select a writable folder. First setup needs internet and about 2 GB beyond your image. [Windows launcher](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.1/Mega-Man-X8-Recomp-Windows-x64.exe)
- **RecompLauncher.** Extract the ZIP to a library folder, keeping the EXE and `recomplauncher.json` together, then choose **Add a build**. [Windows x64 ZIP](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.1/Mega-Man-X8-Recomp-v0.5.1-Windows-x64.zip)
- **Linux x64 (experimental).** Unpack the archive and run `./mega-man-x8-recomp setup` followed by the path of your image. [Linux archive](https://github.com/desmou/MMX8Recomp/releases/download/v0.5.1/Mega-Man-X8-Recomp-v0.5.1-Linux-x64.tar.gz)
- **Source archives.** GitHub supplies the source for this tag. [Tagged source](https://github.com/desmou/MMX8Recomp/tree/v0.5.1)

### Known limitations

The Linux version has been tested only on Ubuntu 24.04 under WSL2, which is too slow to play, and HDR is not available on Linux. On Windows, a complete playthrough, hands-on controller testing, AMD and Intel graphics cards and Windows 10 remain open. [Player guide](https://github.com/desmou/MMX8Recomp/blob/v0.5.1/README.md#known-limitations) · [Component notices](https://github.com/desmou/MMX8Recomp/blob/v0.5.1/THIRD_PARTY.md)
