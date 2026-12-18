#!/usr/bin/env python3
"""Build the standalone Windows launcher, the RecompLauncher ZIP and the Linux archive from reviewed source.

The shared launcher's packager: a game's release/package.py runs it with the game's profile, release/game.json
(recomp_profile.use comes first)."""
import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
import recomp_icon as launcher_icon
import recomp_profile
import recomp_updates as update_tools

GAME = recomp_profile.game()
ROOT = recomp_profile.root()
MANIFEST = "release/public-files.sha256"
APP = GAME["app"]
WINDOWS_EXE = recomp_profile.windows_exe(GAME)
LINUX_DIR = GAME["files"]
LINUX_LAUNCHER = GAME["id"]
REPOSITORY = GAME["repository"]
SERIAL = GAME["serial"]
TRANSLATOR = "ps2-native-recomp"
VENDORED = "src/" + TRANSLATOR
# The shared launcher, a copy of one commit of desmou/recomp-launcher (scripts/update_launcher.py).
LAUNCHER_VENDOR = recomp_profile.VENDOR
MODES = {"100644": 0o644, "100755": 0o755}

# The launcher's own sources, in the shared launcher's windows folder; the packager writes game.h and channel.h beside them.
LAUNCHER = ("LauncherWin.cpp", "LauncherView.cpp", "LauncherView.h", "WindowsBundle.cpp", "WindowsBundle.h",
            "WindowsUpdates.cpp", "WindowsUpdates.h")
# The setup worker and the game's inputs (the profile's scripts): build_game.sh checks the disc again and passes the
# game's own inputs to the translator on both systems. The Windows build's folder name (runtime_revision) is made from them.
SCRIPTS = tuple(GAME["scripts"])
# The Linux setup worker, which only the Linux archive carries: the Windows build's folder name does not change with it.
LINUX_SCRIPTS = tuple(GAME["linux_scripts"])
# What the build on the player's PC needs from ps2-native-recomp: its build files, the translator, the runtime, the
# window program, the scripts and the test sources CMakeLists.txt names. Only text of these kinds is taken, so a disc
# image, anything read from one, a build folder or generated code can never enter the source or the launcher.
TRANSLATOR_FILES = ("CMakeLists.txt", "LICENSE")
TRANSLATOR_FOLDERS = {
    "cmake": {".cmake", ".txt"},
    "recomp": {".cpp", ".hpp", ".h", ".inc"},
    "runtime": {".cpp", ".hpp", ".h", ".inc", ".wgsl"},
    "host": {".cpp", ".hpp", ".h", ".inc", ".rc"},
    "scripts": {".sh", ".py", ".awk", ".ps1"},
    "tests": {".cpp", ".hpp", ".h"},
}
TEXT_NAMES = {"LICENSE", "NOTICE"}
PRIVATE_PARTS = {"build", "games", "generated", "third_party", "downloads", "tools", "work", "dist", "__pycache__",
                 "extract", "captures", "private", "AGENTS.md", "CLAUDE.md", "GOAL.md", "VALIDATION.md", "PROGRESS.md", "DEVELOPMENT.md"}
PRIVATE_SUFFIXES = {".iso", ".chd", ".cso", ".bin", ".cue", ".img", ".elf", ".ps2", ".state", ".exe", ".dll", ".a", ".o",
                    ".obj", ".zip", ".7z", ".png", ".jpg", ".wav", ".pss", ".afs"}
# Public files outside src/ that are not .md, .py, .cpp, .h or .txt.
PUBLIC_NAMES = {"recomplauncher.json", ".github/workflows/community.yml", "release/launcher-catalogs.json",
                recomp_profile.PROFILE, *SCRIPTS, *LINUX_SCRIPTS,
                # where each game kept its own copy of the launcher before it was shared: its history holds them
                "release/install_windows.ps1", "release/launcher_linux.sh", "tests/windows_install.ps1"}
# What the copy of the shared launcher may hold: its sources, templates, tools and tests, as text.
LAUNCHER_FOLDERS = {"windows", "linux", "tools", "tests"}
LAUNCHER_KINDS = {".cpp", ".h", ".py", ".ps1", ".sh", ".md", ".txt", ".json"}
# The compiler of the launcher itself. The game is compiled on the player's PC with the tools scripts/portable.ps1 names.
LLVM_MINGW = ("https://github.com/mstorsjo/llvm-mingw/releases/download/20261117/llvm-mingw-20261117-ucrt-x86_64.zip",
              "4d002e330a0f703625aa5ccbc37e96f8f824413e163bfc7336774aabd2c3a412")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def text(path, name):
    """A source file as UTF-8 text with LF line ends, whatever the checkout made of them."""
    if not path.is_file() or path.is_symlink():
        raise ValueError(f"Expected a regular source file: {name}")
    data = path.read_bytes()
    if b"\x00" in data:
        raise ValueError(f"Binary data in a source file: {name}")
    try:
        data.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise ValueError(f"Not UTF-8 text: {name}") from exc
    return data.replace(b"\r\n", b"\n")


def allowed(name):
    """Whether a path below ps2-native-recomp is part of what the player's build needs."""
    path = PurePosixPath(name)
    if (path.is_absolute() or ".." in path.parts or not path.parts or PRIVATE_PARTS.intersection(path.parts)
            or any(part.startswith(".") for part in path.parts) or path.suffix.lower() in PRIVATE_SUFFIXES):
        return False
    if len(path.parts) == 1:
        return name in TRANSLATOR_FILES
    kinds = TRANSLATOR_FOLDERS.get(path.parts[0])
    return kinds is not None and (path.suffix in kinds or path.name in TEXT_NAMES)


def launcher_allowed(name):
    """Whether a path below the shared launcher's repository belongs in a game's copy of it."""
    path = PurePosixPath(name)
    if (path.is_absolute() or ".." in path.parts or not path.parts or str(path) != name
            or any(part.startswith(".") or part == "__pycache__" for part in path.parts)):
        return False
    if len(path.parts) == 1:
        return name in {"README.md", "LICENSE"}
    return path.parts[0] in LAUNCHER_FOLDERS and path.suffix in LAUNCHER_KINDS


def public(name):
    """Whether a path may be part of the public source."""
    path = PurePosixPath(name)
    if (path.is_absolute() or str(path) != name or ".." in path.parts or not path.parts or name == MANIFEST
            or any(p.startswith(".") and p not in {".github", ".gitignore", ".gitattributes"} for p in path.parts)):
        return False
    if name.startswith(VENDORED + "/"):
        return allowed(name[len(VENDORED) + 1:])
    if name.startswith(LAUNCHER_VENDOR + "/"):
        return launcher_allowed(name[len(LAUNCHER_VENDOR) + 1:])
    # which version of the fork src/ps2-native-recomp is (scripts/update_runtime.py), and of the shared launcher
    # src/recomp-launcher (scripts/update_launcher.py)
    if name in (VENDORED + ".txt", LAUNCHER_VENDOR + ".txt"):
        return True
    if PRIVATE_PARTS.intersection(path.parts) or path.suffix.lower() in PRIVATE_SUFFIXES or path.parts[0] == "src":
        return False
    return (path.suffix in {".md", ".py", ".cpp", ".h", ".txt"} or path.name in {"LICENSE", ".gitignore", ".gitattributes"}
            or name in PUBLIC_NAMES)


def manifest_entries(data):
    entries = {}
    for row in data.decode("ascii").splitlines():
        match = re.fullmatch(r"([0-9a-f]{64})  ([a-zA-Z0-9._/-]+)", row)
        if not match:
            raise ValueError("Invalid line in release manifest")
        digest, name = match.groups()
        if name in entries or not public(name):
            raise ValueError(f"Disallowed release path: {name}")
        entries[name] = digest
    if not entries:
        raise ValueError("Empty release manifest")
    return entries


def approved_source(root, worktree=False):
    # A maintainer checkout exports immutable Git blobs. A source ZIP can
    # rebuild itself using the same list of reviewed paths and digests.
    if (root / ".git").exists() and not worktree:
        def git(*args):
            return subprocess.check_output(["git", "-C", root, *args])
        rev = git("rev-parse", "--verify", "HEAD^{commit}").decode().strip()
        tree = {}
        for record in git("ls-tree", "-rz", "--full-tree", rev).split(b"\0"):
            if record:
                meta, raw_name = record.split(b"\t", 1)
                mode, kind, oid = meta.decode().split()
                tree[os.fsdecode(raw_name)] = (mode, kind, oid)

        def read(name):
            if name not in tree:
                raise ValueError(f"Missing committed release file: {name}")
            mode, kind, oid = tree[name]
            if mode not in MODES or kind != "blob":
                raise ValueError(f"Expected a regular committed file: {name}")
            return git("cat-file", "blob", oid)
    else:
        def read(name):
            path = root / name
            if path.resolve() != path or not path.is_file():
                raise ValueError(f"Expected a regular source file: {name}")
            return path.read_bytes()

    listing = read(MANIFEST)
    source = {}
    for name, expected in manifest_entries(listing).items():
        data = read(name)
        if sha(data) != expected:
            raise ValueError(f"Review the contents and update the release digest for {name}")
        data.decode("utf-8")
        if b"\x00" in data or b"\r\n" in data:
            raise ValueError(f"Binary data or CRLF line ends in public source: {name}")
        source[name] = data
    source[MANIFEST] = listing
    return source


def write_manifest(root):
    """List every file Git would publish, with its digest. Anything that is not public source stops the run. In an
    unpacked source archive, which has no Git, the files of its top folder and of its source folders are listed."""
    if (root / ".git").exists():
        listing = subprocess.check_output(["git", "-C", root, "ls-files", "-z", "--cached", "--others", "--exclude-standard"])
        names = [os.fsdecode(n) for n in listing.split(b"\0") if n]
    else:
        names = [p.name for p in root.iterdir() if p.is_file() and public(p.name)]
        for parent in (".github", "src", "scripts", "release", "tests"):
            for path in (root / parent).rglob("*"):
                relative = path.relative_to(root).as_posix()
                if path.is_file() and "__pycache__" not in path.parts and relative != MANIFEST:
                    names.append(relative)
    rows = []
    for name in sorted(names):
        if name == MANIFEST or not (root / name).exists():
            continue
        if not public(name):
            raise ValueError(f"Not public source: {name}. Remove it or add it to .gitignore.")
        data = (root / name).read_bytes()
        if b"\x00" in data or b"\r\n" in data:
            raise ValueError(f"Binary data or CRLF line ends: {name}")
        data.decode("utf-8")
        rows.append(f"{sha(data)}  {name}\n")
    (root / MANIFEST).write_bytes("".join(rows).encode("ascii"))
    return len(rows)


def import_translator(root, clone):
    """Copy the build's part of a ps2-native-recomp working tree into src/, replacing what is there."""
    if not (clone / "scripts/port.sh").is_file():
        raise ValueError(f"Not a {TRANSLATOR} tree: {clone}")
    files = {}
    for path in sorted(clone.rglob("*")):
        name = path.relative_to(clone).as_posix()
        if path.is_file() and allowed(name):
            files[name] = text(path, name)
    target = root / VENDORED
    if target.exists():
        shutil.rmtree(target)
    for name, data in files.items():
        (target / name).parent.mkdir(parents=True, exist_ok=True)
        (target / name).write_bytes(data)
    return len(files)


def release_version(source):
    match = re.fullmatch(r"([1-9][0-9]{0,8}) ([0-9]+\.[0-9]+\.[0-9]+)\n?", source["release/version.txt"].decode())
    if not match:
        raise ValueError("Expected an increasing build number and a three-part display version.")
    return int(match[1]), match[2]


def runtime_files(source, icon):
    """Everything the game's build is made from, by its path under Source."""
    files = {TRANSLATOR + name[len(VENDORED):]: data for name, data in source.items() if name.startswith(VENDORED + "/")}
    for name in ("CMakeLists.txt", "LICENSE", "scripts/port.sh", "scripts/setup.sh", "scripts/portable.ps1", "host/main.cpp"):
        if f"{TRANSLATOR}/{name}" not in files:
            raise ValueError(f"Missing {VENDORED}/{name}")
    # The game's window and ps2run.exe carry the launcher's icon (host/ps2run.rc reads assets/icon.ico).
    files[f"{TRANSLATOR}/assets/icon.ico"] = icon
    for name in SCRIPTS:
        files[name] = source[name]
    return files


def runtime_revision(files):
    digest = hashlib.sha256()
    for name in sorted(files):
        digest.update(name.encode() + b"\0" + hashlib.sha256(files[name]).digest())
    return digest.hexdigest()


def player_documents(source, version):
    """What the release archives carry for players to read: the guide, notices, license and release notes, and the
    documents the game's profile adds (documents)."""
    names = ("README.md", *GAME.get("documents", []), "THIRD_PARTY.md", "LICENSE", f"release/notes-{version}.md")
    return {name: source[name] for name in names}


def done_paths(revision):
    # RecompLauncher has one list for every system, so it names only what both launchers leave: the marker each writes
    # last, after the game's test run, and the disc image the next build is made from.
    region = "{data}/Installations/" + revision[:16] + "/" + SERIAL + "/"
    return [region + name for name in ("ready", GAME["game_dir"] + "/disc.iso")]


def check_profile(profile, revision):
    if profile.get("repo") != REPOSITORY:
        raise ValueError(f"recomplauncher.json names another repository than {REPOSITORY}.")
    # Of these, RecompLauncher runs the first made for the player's system: the EXE on Windows, the script on Linux.
    if (profile["start"]["program"] != [WINDOWS_EXE, LINUX_LAUNCHER] or profile["prepare"]["program"] != [WINDOWS_EXE, LINUX_LAUNCHER]
            or profile["prepare"]["done"] != done_paths(revision)):
        raise ValueError("Update the RecompLauncher program or preparation paths for this runtime "
                         "(release/package.py --write-manifest).")


def sync_profile(path, revision):
    """Rewrite the runtime's folder name in prepare.done, leaving every other byte of the file as it is."""
    source = path.read_text(encoding="utf-8")
    updated = re.sub(r"(\{data\}/Installations/)[0-9a-f]{16}(/)", lambda m: m[1] + revision[:16] + m[2], source)
    if updated != source:
        path.write_text(updated, encoding="utf-8", newline="\n")
    return updated != source


def check_windows_launcher(binary):
    if binary[:2] != b"MZ" or len(binary) < 64:
        raise ValueError("Expected a Windows executable")
    pe = struct.unpack_from("<I", binary, 60)[0]
    if (len(binary) < pe + 94 or binary[pe:pe+4] != b"PE\0\0"
            or struct.unpack_from("<H", binary, pe + 4)[0] != 0x8664
            or struct.unpack_from("<H", binary, pe + 24)[0] != 0x20b
            or struct.unpack_from("<H", binary, pe + 92)[0] != 2):
        raise ValueError("Expected a 64-bit x86 Windows GUI launcher")


def windows_resources(binary, resource_type=10):
    """Read a numbered resource type directly from the x64 PE (10 selects RCDATA)."""
    check_windows_launcher(binary)
    pe = struct.unpack_from("<I", binary, 60)[0]
    sections = struct.unpack_from("<H", binary, pe + 6)[0]
    optional_size = struct.unpack_from("<H", binary, pe + 20)[0]
    table_rva, table_size = struct.unpack_from("<II", binary, pe + 24 + 128)
    def file_offset(rva, size):
        for i in range(sections):
            header = pe + 24 + optional_size + 40 * i
            address, raw_size, offset = struct.unpack_from("<III", binary, header + 12)
            delta = rva - address
            if 0 <= delta <= raw_size - size and offset + delta + size <= len(binary):
                return offset + delta
        raise ValueError("Invalid PE resource address")
    base = file_offset(table_rva, table_size)
    def children(offset):
        if not 0 <= offset <= table_size - 16:
            raise ValueError("Invalid PE resource directory")
        named, ids = struct.unpack_from("<HH", binary, base + offset + 12)
        first = offset + 16
        if first + 8 * (named + ids) > table_size:
            raise ValueError("Invalid PE resource count")
        return dict(struct.iter_unpack("<II", binary[base + first:base + first + 8 * (named + ids)]))
    subtree = 1 << 31
    root = children(0).get(resource_type, 0)
    if not root & subtree:
        raise ValueError("Missing launcher resource directory")
    result = {}
    for key, entry in children(root ^ subtree).items():
        if not entry & subtree:
            raise ValueError("Invalid launcher resource")
        leaves = list(children(entry ^ subtree).values())
        if len(leaves) != 1 or leaves[0] > table_size - 16:
            raise ValueError("Invalid launcher resource variant")
        rva, size = struct.unpack_from("<II", binary, base + leaves[0])
        start = file_offset(rva, size)
        result[key] = binary[start:start + size]
    return result


def launcher_art(directory):
    if directory is None:
        return launcher_icon.windows_icon(), {}
    try:
        from PIL import Image
    except ImportError as exc:
        raise ValueError("--launcher-art requires Pillow on the packaging machine") from exc

    def read(name, fmt):
        data = (directory / name).read_bytes()
        with Image.open(io.BytesIO(data)) as image:
            if image.format != fmt or image.width * image.height > 16_777_216 or getattr(image, "is_animated", False):
                raise ValueError(f"Expected a single {fmt} image of at most 16 megapixels for {name}")
            image.load()
            return data, image.copy()

    _, portrait = read("icon.png", "PNG")
    backdrop_data, backdrop = read("backdrop.jpg", "JPEG")
    logo_data, logo = read("title-logo.png", "PNG")
    if portrait.width != portrait.height or portrait.width < 256:
        raise ValueError("icon.png must be square and at least 256 pixels wide")
    if backdrop.width * 9 != backdrop.height * 16:
        raise ValueError("backdrop.jpg must have a 16:9 aspect ratio")
    if logo.convert("RGBA").getchannel("A").getextrema() != (0, 255):
        raise ValueError("title-logo.png must have both transparent and opaque pixels")
    portrait = portrait.convert("RGBA")
    icon = launcher_icon.windows_icon(
        lambda size: portrait.resize((size, size), Image.Resampling.LANCZOS).tobytes())
    return icon, {204: ("backdrop.jpg", backdrop_data), 205: ("title-logo.png", logo_data)}


def write_archive(target, prefix, files):
    expected = {(prefix + "/" if prefix else "") + name: data for name, data in files.items()}
    with zipfile.ZipFile(target, "x") as archive:
        for name, data in sorted(expected.items()):
            item = zipfile.ZipInfo(name, (2000, 1, 1, 0, 0, 0))
            item.create_system = 3
            item.external_attr = (stat.S_IFREG | 0o644) << 16
            item.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(item, data)
    with zipfile.ZipFile(target) as archive:
        if sorted(archive.namelist()) != sorted(expected):
            raise ValueError("Archive contents differ from the approved file list")
        for name, data in expected.items():
            if archive.read(name) != data:
                raise ValueError(f"Archive verification failed: {name}")


def support_payload(source, version, icon):
    """The files the launcher unpacks next to itself: the build's source and the player's documents under Source,
    and the notices of the code linked into the launcher under Notices."""
    runtime = runtime_files(source, icon)
    payload = {"Source/" + name: data for name, data in runtime.items()}
    payload.update({"Source/" + name: data for name, data in player_documents(source, version).items()})
    payload.update({"Notices/" + Path(name).name: data for name, data in source.items()
                    if name.startswith("release/notices/")})
    return payload, runtime_revision(runtime)


def linux_files(source, version, icon):
    """The Linux archive's files below its top folder, with their modes: the launcher, its icon for the applications
    menu, recomplauncher.json for RecompLauncher (as in the Windows ZIP), and the build's source, the Linux worker and
    the player's documents under Source."""
    files = {LINUX_LAUNCHER: (recomp_profile.render(source[LAUNCHER_VENDOR + "/linux/launcher_linux.sh"], GAME), 0o755),
             "icon.png": (launcher_icon.png(256), 0o644),
             "recomplauncher.json": (source["recomplauncher.json"], 0o644)}
    runtime = runtime_files(source, icon)
    runtime.update({name: source[name] for name in LINUX_SCRIPTS})
    runtime.update(player_documents(source, version))
    for name, data in runtime.items():
        files["Source/" + name] = (data, 0o755 if name.endswith(".sh") else 0o644)
    return files


def package_names(display):
    """The catalog packages' names, by system and processor (release/check_release.py and release/launcher-catalogs.json
    select them by these names)."""
    return {"windows-x64": f"{GAME['files']}-v{display}-Windows-x64.zip",
            "linux-x64": f"{GAME['files']}-v{display}-Linux-x64.tar.gz"}


def write_tarball(target, prefix, files):
    """A gzip tar of `files` (name -> (data, mode)) below `prefix`, the same bytes for the same files."""
    with open(target, "xb") as raw:
        with (gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=0) as packed,
              tarfile.open(fileobj=packed, mode="w", format=tarfile.PAX_FORMAT) as archive):
            folders = sorted({prefix} | {prefix + "/" + str(parent) for name in files
                                         for parent in PurePosixPath(name).parents if str(parent) != "."})
            for folder in folders:
                item = tarfile.TarInfo(folder)
                item.type, item.mode, item.mtime = tarfile.DIRTYPE, 0o755, 946684800
                archive.addfile(item)
            for name, (data, mode) in sorted(files.items()):
                item = tarfile.TarInfo(prefix + "/" + name)
                item.size, item.mode, item.mtime = len(data), mode, 946684800
                archive.addfile(item, io.BytesIO(data))
    with tarfile.open(target) as archive:
        members = {m.name: m for m in archive.getmembers() if m.isfile()}
        if sorted(members) != sorted(prefix + "/" + name for name in files):
            raise ValueError("Archive contents differ from the approved file list")
        for name, (data, mode) in files.items():
            member = members[prefix + "/" + name]
            if archive.extractfile(member).read() != data or member.mode != mode:
                raise ValueError(f"Archive verification failed: {name}")


def windows_launcher(source, work, compiler, build, version, feed, key, cache, artwork=None):
    cc = compiler or shutil.which("x86_64-w64-mingw32-clang++")
    if not cc:
        raise ValueError("Supply --windows-cxx with the x64 LLVM-MinGW compiler, or use --fetch-windows-tools")
    filename = APP + ".exe"
    for name in LAUNCHER:
        (work / name).write_bytes(source[LAUNCHER_VENDOR + "/windows/" + name])
    (work / "game.h").write_bytes(recomp_profile.header(GAME))
    (icon_file, icon_images), images = artwork if artwork is not None else launcher_art(None)
    payload, revision = support_payload(source, version, icon_file)
    # The updater: WinSparkle.dll beside the launcher, its notices with the others, and its header and import library
    # in the work folder for the compiler.
    payload.update(update_tools.windows_files(cache, work))
    support = work / "support.zip"
    write_archive(support, APP, payload)
    support_hash = sha(support.read_bytes())
    location = recomp_profile.render(source[LAUNCHER_VENDOR + "/windows/install_windows.ps1"], GAME)
    (work / "location.ps1").write_bytes(location)
    channel = json.dumps(dict(build=build, version=version, feed=feed, public_key=key), sort_keys=True).encode("ascii")
    (work / "update.json").write_bytes(channel)
    (work / "launcher.ico").write_bytes(icon_file)
    for name, data in images.values():
        (work / name).write_bytes(data)
    (work / "bundle.rc").write_text('1 ICON "launcher.ico"\n201 RCDATA "support.zip"\n202 RCDATA "location.ps1"\n'
                                    '203 RCDATA "update.json"\n' +
                                    ''.join(f'{rid} RCDATA "{name}"\n' for rid, (name, _) in images.items()),
                                    encoding="ascii")
    cc = Path(cc)
    windres = cc.with_name(cc.name.replace("clang++", "windres"))
    if windres == cc or not windres.is_file():
        raise ValueError("Use the LLVM-MinGW clang++ compiler with its matching windres resource compiler")
    subprocess.run([windres, "-i", "bundle.rc", "-o", "bundle.o"], cwd=work, check=True)
    (work / "channel.h").write_text(
        f'#define LAUNCHER_FEED {json.dumps(feed)}\n#define LAUNCHER_KEY {json.dumps(key)}\n'
        f'#define LAUNCHER_SUPPORT_SHA L"{support_hash}"\n'
        f'#define LAUNCHER_VERSION_W L"{version}"\n#define LAUNCHER_BUILD_NUMBER {build}\n#define LAUNCHER_BUILD_W L"{build}"\n'
        f'#define LAUNCHER_RELEASES_W L"https://github.com/{REPOSITORY}/releases"\n',
        encoding="ascii")
    subprocess.run([cc, "-std=c++20", "-Os", "-static", "-s", "-municode", "-mwindows",
                    "-Wl,--no-insert-timestamp", "-Wl,--build-id=none", f'-DLAUNCHER_RUNTIME_ID=L"{revision[:16]}"',
                    "-I.", "LauncherWin.cpp", "LauncherView.cpp", "WindowsBundle.cpp", "WindowsUpdates.cpp", "bundle.o",
                    "-Wl,--delayload=WinSparkle.dll", "WinSparkle.lib", "-ldelayimp", "-o", filename,
                    "-lcomdlg32", "-lshell32", "-lgdi32", "-lgdiplus", "-lcomctl32", "-ldwmapi", "-luxtheme",
                    "-luser32", "-ladvapi32", "-lole32", "-lshlwapi"],
                   cwd=work, check=True)
    binary = (work / filename).read_bytes()
    if sorted(windows_resources(binary, 3).values()) != sorted(icon_images.values()):
        raise ValueError("Linked Windows icon differs from the supplied artwork")
    if windows_resources(binary) != {201: support.read_bytes(), 202: location, 203: channel,
                                     **{rid: data for rid, (_, data) in images.items()}}:
        raise ValueError("Linked Windows resources differ from the packaged inputs")
    return binary


def check_running(source):
    """Every Python file of the repository this run has loaded (the game's release scripts and the copy of the shared
    launcher) is the committed and reviewed one, and so is the profile."""
    for module in list(sys.modules.values()):
        path = getattr(module, "__file__", None)
        if not path:
            continue
        path = Path(path).resolve()
        if not path.is_relative_to(ROOT):
            continue
        name = path.relative_to(ROOT).as_posix()
        if path.read_bytes().replace(b"\r\n", b"\n") != source.get(name):
            raise ValueError(f"Run the committed and reviewed packaging script: {name} differs from it")
    if recomp_profile.check(json.loads(source[recomp_profile.PROFILE])) != GAME:
        raise ValueError(f"Commit {recomp_profile.PROFILE} before packaging")


def fetch_windows_tools(cache, work):
    url, digest = LLVM_MINGW
    archive = cache / url.rsplit("/", 1)[1]
    if not archive.exists():
        cache.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=cache) as tmp:
            pending = Path(tmp) / archive.name
            with urllib.request.urlopen(url, timeout=90) as response, pending.open("wb") as out:
                shutil.copyfileobj(response, out)
            pending.replace(archive)
    with archive.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != digest:
            raise ValueError(f"Unexpected publisher digest for {archive.name}. Delete it and run again.")
    with zipfile.ZipFile(archive) as bundle:
        bundle.extractall(work)
    return work / Path(archive.stem) / "bin/x86_64-w64-mingw32-clang++.exe"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--windows-cxx", type=Path, help="x64 LLVM-MinGW C++ compiler for the Windows launcher")
    parser.add_argument("--fetch-windows-tools", action="store_true",
                        help="obtain the pinned Windows-hosted LLVM-MinGW before packaging")
    parser.add_argument("--tool-cache", type=Path,
                        default=Path(os.environ.get(GAME["env"] + "_PACKAGE_TOOLS",
                                                    Path.home() / ".cache" / GAME["id"] / "package-tools")))
    parser.add_argument("--update-tools", type=Path, default=update_tools.cache_dir(),
                        help="where the pinned WinSparkle SDK is kept (fetched on first use)")
    parser.add_argument("--feed-url", help="testing: the update feed the launcher reads, in place of the project's")
    parser.add_argument("--public-key", help="testing: the base64 Ed25519 key for --feed-url's updates")
    parser.add_argument("--launcher-art", type=Path,
                        help="embed icon.png, backdrop.jpg and title-logo.png from this directory")
    parser.add_argument("--output", type=Path, default=ROOT / "dist")
    parser.add_argument("--check", action="store_true", help="verify reviewed source without building")
    parser.add_argument("--linux-only", action="store_true",
                        help="write only the Linux archive, which needs no compiler on the packaging machine")
    parser.add_argument("--write-manifest", action="store_true",
                        help="maintainers: after reviewing a change, write the runtime's folder name into "
                             "recomplauncher.json and every file's digest into " + MANIFEST)
    parser.add_argument("--import-translator", type=Path,
                        help=f"maintainers: replace {VENDORED} with the build's part of this {TRANSLATOR} working tree")
    args = parser.parse_args()
    if args.import_translator:
        print(f"{import_translator(ROOT, args.import_translator.resolve())} files in {VENDORED}")
        return
    if args.write_manifest:
        write_manifest(ROOT)
        files = runtime_files(approved_source(ROOT, worktree=True), launcher_art(None)[0][0])
        if sync_profile(ROOT / "recomplauncher.json", runtime_revision(files)):
            print("Updated recomplauncher.json for runtime " + runtime_revision(files)[:16])
        print(f"{write_manifest(ROOT)} files in {MANIFEST}")
        return
    source = approved_source(ROOT)
    check_running(source)
    version = sha(source[MANIFEST])[:16]
    build, display = release_version(source)
    artwork = launcher_art(args.launcher_art) if args.launcher_art else None
    icon = (artwork or launcher_art(None))[0][0]
    payload, revision = support_payload(source, display, icon)
    check_profile(json.loads(source["recomplauncher.json"]), revision)
    if artwork:
        (ico, _), images = artwork
        version += "-art-" + sha(ico + b"".join(data for _, data in images.values()))[:12]
    official = update_tools.official_key(source["release/update-public-key.txt"].decode("ascii"))
    key = args.public_key if args.public_key is not None else official
    feed = update_tools.channel(args.feed_url, key)
    if (feed, key) != (update_tools.OFFICIAL_FEED, official):
        # A launcher for a test feed never takes the name of a release.
        version += "-feed-" + sha(f"{feed}\n{key}".encode())[:12]
    if args.check:
        print(f"Verified {len(source)} public source files ({version})")
        return
    if args.linux_only and (args.fetch_windows_tools or args.windows_cxx):
        parser.error("--linux-only builds no Windows launcher")
    if args.fetch_windows_tools and (os.name != "nt" or args.windows_cxx):
        parser.error("--fetch-windows-tools takes the place of --windows-cxx on Windows")
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    destination = out / f"{display}-{version}"
    if destination.exists():
        raise ValueError(f"Output already exists: {destination}. Choose another --output for a rebuild.")
    with tempfile.TemporaryDirectory(prefix=".pack-", dir=out) as tmp:
        work = Path(tmp)
        if args.fetch_windows_tools:
            args.windows_cxx = fetch_windows_tools(args.tool_cache, work / "toolchain")
        result = work / "artifacts"
        result.mkdir()
        written = []
        if not args.linux_only:
            # LLVM-MinGW selects the target from the invoked name.
            compiler = args.windows_cxx.absolute() if args.windows_cxx else None
            update_tools.sdk(args.update_tools, update_tools.WIN_SDK, download=True)
            binary = windows_launcher(source, work, compiler, build, display, feed, key, args.update_tools, artwork)
            (result / WINDOWS_EXE).write_bytes(binary)
            catalog_zip = package_names(display)["windows-x64"]
            write_archive(result / catalog_zip, "", {WINDOWS_EXE: binary, "recomplauncher.json": source["recomplauncher.json"]})
            written += [WINDOWS_EXE, catalog_zip]
        linux_tar = package_names(display)["linux-x64"]
        write_tarball(result / linux_tar, LINUX_DIR, linux_files(source, display, icon))
        written.append(linux_tar)
        (result / "SHA256SUMS").write_bytes(
            "".join(f"{sha((result / name).read_bytes())}  {name}\n" for name in written).encode("ascii"))
        result.rename(destination)
    print(destination)


def run():
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(f"package: {exc}")
