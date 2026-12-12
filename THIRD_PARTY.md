# Credits and licenses

| Component | How this project uses it | Upstream |
| --- | --- | --- |
| ps2-native-recomp | The recompiler, PlayStation 2 runtime and window program derive from the MIT-licensed work of Samir Nuri and exoteric33 at `3f20af6`. The source includes the original notice and the part of the tool that the local build needs. This project adds inner resolutions up to 6×, the frame rate setting with pictures made between the game's own (`runtime/src/gs/framegen.cpp`, `framegen.hpp`, `gpu/framegen.inc`), a window that uses the screen's real pixels on a scaled desktop, widescreen that keeps the 2D in shape and moves the status bars to the sides, HDR output, the button prompts setting, the VSync setting, the FPS counter and the stick dead zone. | [Source](https://github.com/exoteric33/ps2-native-recomp/tree/3f20af64d60e9f5de98cf018c27e54cdb45672f9) · [Included license](src/ps2-native-recomp/LICENSE) |
| Widescreen patch by nemesis2000 | `scripts/mmx8-widescreen.txt` holds the three instructions of the "Widescreen 16:9" patch for this disc (`SLUS-20960_196DF4E5.pnach`) from PCSX2's community patch collection, which gives no license. The build translates them as instructions switched by the player's picture shape. | [Patch collection](https://github.com/PCSX2/pcsx2_patches) |
| Kenney Input Prompts 1.5 | `runtime/src/gs/gpu/button_art.inc` holds the vector outlines and colours of the PlayStation, Xbox and Nintendo Switch buttons from Kenney's Input Prompts, released under CC0 (public domain). The game draws them at its inner resolution for the button prompts setting. | [Kenney Input Prompts](https://kenney.nl/assets/input-prompts) |
| Command Mission Recomp | The Windows launcher and its installer derive from the GPL-3.0-only launcher of Command Mission Recomp. | [Source](https://github.com/desmou/MMXCMRecomp) |
| WinSparkle 0.9.4 | The standalone Windows launcher contains the publisher's x64 DLL, which checks for, verifies and installs launcher updates, with its MIT and Expat notices and the notices for the libraries used to build it. These include wxWidgets with its binary distribution exception, Expat, Ed25519 and OpenSSL with the original SSLeay terms. This product includes software developed by the OpenSSL Project for use in the OpenSSL Toolkit, and cryptographic software written by Eric Young. The WebView2 SDK notices accompany the Windows update UI. The updater code in `release/WindowsUpdates.cpp` derives from Command Mission Recomp's. | [Publisher release](https://github.com/vslavik/winsparkle/releases/tag/v0.9.4) · [Pinned components](https://github.com/vslavik/winsparkle/tree/v0.9.4/3rdparty) · [WebView2 SDK 1.0.3967.48](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.3967.48) |
| wgpu-native v29.0.1.1 | First setup fetches the publisher's built library, which draws the game through Direct3D 12. It uses the MIT or Apache-2.0 license; its WebGPU headers use BSD-3-Clause. | [Publisher release](https://github.com/gfx-rs/wgpu-native/releases/tag/v29.0.1.1) |
| SDL 2.32.10 | The locally built game uses SDL2 for windowing, input and audio. SDL2 uses the zlib license. | [SDL licensing](https://www.libsdl.org/license.php) |
| DirectX Shader Compiler v1.9.2609 | First setup fetches `dxcompiler.dll` and `dxil.dll`, which compile the game's shaders. The archive contains their license files. | [Publisher release](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.9.2609) |
| CPython 3.13.16 (Windows x64) | Windows setup downloads the Python Software Foundation's embeddable ZIP, checks its SHA-256 and uses it privately for the local build. The archive contains its license and component notices. | [Publisher download](https://www.python.org/downloads/release/python-31316/) · [Python license](https://docs.python.org/3.13/license.html) |

## Code included in the launcher downloads

| Component | Shipped code and corresponding notices |
| --- | --- |
| LLVM-MinGW 20261117 | The launcher statically links Windows runtime code. The LLVM, MinGW-w64 runtime and winpthreads notices come from that exact x64 toolchain release. [Toolchain release](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261117) |

The installed Windows launcher has a `Notices` folder. The source release includes the corresponding maintainer-supplied notices in `release/notices`. The packager also retrieves the original WinSparkle notices directly from its pinned SDK archive. Each third-party component retains its own license.

## Tools supplied separately

On Windows, first setup downloads LLVM-MinGW 20260908, CMake, Ninja, MinGit and BusyBox to the player's tool cache, and checks each file's SHA-256. The running game uses that compiler for vector programs it meets for the first time. The publishers supply notices with their downloads. [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases/tag/20260908) · [CMake](https://github.com/Kitware/CMake/releases/tag/v4.4.4) · [Ninja](https://github.com/ninja-build/ninja/releases/tag/v1.13.2) · [MinGit](https://github.com/git-for-windows/git/releases/tag/v2.56.0.windows.2) · [BusyBox for Windows](https://frippery.org/busybox/)

The game is not part of this project. The disc image, everything read from it and the code translated from the game's program stay on the player's PC.
