"""release/check_release.py on made-up release folders, and its rules against the packager's and the launchers'."""
import hashlib
import io
import json
from pathlib import Path
import re
import struct
import sys
import tarfile
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "release"))
sys.path.insert(0, str(ROOT / "tests"))
import check_release  # noqa: E402
import package  # noqa: E402
import shared_launcher_files as shared  # noqa: E402

VERSION = "9.8.7"
PROFILE = (ROOT / "recomplauncher.json").read_bytes()
CATALOGS = json.loads((ROOT / "release/launcher-catalogs.json").read_text(encoding="utf-8"))


def exe():
    """The smallest file check_windows_launcher takes for a 64-bit x86 Windows GUI program."""
    data = bytearray(256)
    data[:2] = b"MZ"
    struct.pack_into("<I", data, 60, 64)
    data[64:68] = b"PE\0\0"
    struct.pack_into("<H", data, 68, 0x8664)
    struct.pack_into("<H", data, 88, 0x20b)
    struct.pack_into("<H", data, 156, 2)
    return bytes(data)


def linux_files(profile=PROFILE, launcher_mode=0o755):
    files = {name: (b"#!/usr/bin/env bash\n", 0o755) for name in check_release.LINUX_EXECUTABLES}
    files.update({name: (b"x", 0o644) for name in check_release.LINUX_FILES})
    files[package.LINUX_LAUNCHER] = (b"#!/usr/bin/env bash\n", launcher_mode)
    files["recomplauncher.json"] = (profile, 0o644)
    return files


def write_tar(path, files, compression):
    with tarfile.open(path, "w:" + compression) as archive:
        for name, (data, mode) in sorted(files.items()):
            info = tarfile.TarInfo(f"{package.LINUX_DIR}/{name}")
            info.size, info.mode = len(data), mode
            archive.addfile(info, io.BytesIO(data))


def release(folder, linux=("tar.gz",), profile=PROFILE, launcher_mode=0o755, extra=(), sums=True):
    """A release folder like the packager's: the standalone EXE, the Windows ZIP, the Linux archives named in `linux`."""
    (folder / check_release.STANDALONE).write_bytes(exe())
    with zipfile.ZipFile(folder / f"Mega-Man-X8-Recomp-v{VERSION}-Windows-x64.zip", "w") as archive:
        archive.writestr(package.WINDOWS_EXE, exe())
        archive.writestr("recomplauncher.json", profile)
    for extension in linux:
        write_tar(folder / f"Mega-Man-X8-Recomp-v{VERSION}-Linux-x64.{extension}", linux_files(profile, launcher_mode),
                  extension.split(".")[1])
    for name in extra:
        (folder / name).write_bytes(b"extra")
    if sums:
        names = sorted(p.name for p in folder.iterdir())
        (folder / check_release.SUMS).write_text(
            "".join(f"{hashlib.sha256((folder / n).read_bytes()).hexdigest()}  {n}\n" for n in names), encoding="ascii")
    return folder


def run(folder, catalogs=CATALOGS, platforms=tuple(check_release.PLATFORMS)):
    return check_release.check(folder, list(platforms), catalogs, VERSION)[0]


def with_linux_pattern(pattern):
    catalogs = json.loads(json.dumps(CATALOGS))
    catalogs["recomplauncher"]["assets"]["linux-x64"]["pattern"] = pattern
    return catalogs


class Folders(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.folder = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_a_release_like_the_packagers_passes(self):
        self.assertEqual(run(release(self.folder)), [])

    def test_a_tar_xz_fails_a_stale_zip_selector_while_windows_still_passes(self):
        # A launcher whose Linux pattern still names a .zip cannot pick a .tar.xz; the Windows ZIP keeps its own match.
        saved = check_release.PLATFORMS["linux-x64"]["extension"]
        check_release.PLATFORMS["linux-x64"]["extension"] = "tar.xz"
        try:
            release(self.folder, linux=("tar.xz",))
            problems = run(self.folder, with_linux_pattern("Mega-Man-X8-Recomp-*-Linux-x64.zip"))
            self.assertEqual(len(problems), 1, problems)
            self.assertIn("assets.linux", problems[0])
            self.assertIn("matches no file", problems[0])
            self.assertIn("Linux-x64.tar.xz", problems[0])
            self.assertFalse([p for p in problems if "windows" in p.lower()], problems)
            # The pattern that names the format the release ships passes.
            self.assertEqual(run(self.folder, with_linux_pattern("Mega-Man-X8-Recomp-*-Linux-x64.tar.xz")), [])
        finally:
            check_release.PLATFORMS["linux-x64"]["extension"] = saved

    def test_linux_in_another_format_than_the_projects_is_refused(self):
        problems = run(release(self.folder, linux=("tar.xz",)))
        self.assertTrue(any("a linux-x64 package is a .tar.gz" in p for p in problems), problems)
        self.assertTrue(any("assets.linux" in p and "matches no file" in p for p in problems), problems)

    def test_a_missing_or_second_package_is_refused(self):
        problems = run(release(self.folder, linux=()))
        self.assertTrue(any(p.startswith("no linux-x64 package") for p in problems), problems)
        with tempfile.TemporaryDirectory() as tmp:
            problems = run(release(Path(tmp), linux=("tar.gz", "tar.xz")))
            self.assertTrue(any("2 linux-x64 packages" in p for p in problems), problems)

    def test_a_linux_only_folder_passes_when_only_linux_is_asked_for(self):
        name = f"Mega-Man-X8-Recomp-v{VERSION}-Linux-x64.tar.gz"
        write_tar(self.folder / name, linux_files(), "gz")
        (self.folder / check_release.SUMS).write_text(
            f"{hashlib.sha256((self.folder / name).read_bytes()).hexdigest()}  {name}\n", encoding="ascii")
        self.assertEqual(run(self.folder, CATALOGS, ["linux-x64"]), [])
        problems = run(self.folder)
        self.assertTrue(any(p.startswith("no windows-x64 package") for p in problems), problems)

    def test_an_archive_that_does_not_open_is_refused(self):
        release(self.folder, sums=False)
        (self.folder / f"Mega-Man-X8-Recomp-v{VERSION}-Linux-x64.tar.gz").write_bytes(b"not an archive")
        problems = run(self.folder)
        self.assertTrue(any("not a valid tar.gz archive" in p for p in problems), problems)

    def test_a_launcher_that_is_not_executable_is_refused(self):
        problems = run(release(self.folder, launcher_mode=0o644))
        self.assertTrue(any(f"{package.LINUX_LAUNCHER} is not executable" in p for p in problems), problems)

    def test_a_manifest_without_a_linux_program_is_refused(self):
        profile = json.loads(PROFILE)
        for step in ("start", "prepare"):
            profile[step]["program"] = [package.WINDOWS_EXE]
        problems = run(release(self.folder, profile=json.dumps(profile).encode()))
        self.assertTrue(any("start.program names no program for linux" in p for p in problems), problems)
        self.assertTrue(any("prepare.program names no program for linux" in p for p in problems), problems)
        self.assertFalse([p for p in problems if "Windows-x64.zip" in p], problems)

    def test_checksums_unknown_files_and_versions(self):
        release(self.folder)
        (self.folder / f"Mega-Man-X8-Recomp-v{VERSION}-Windows-x64.zip").write_bytes(
            (self.folder / f"Mega-Man-X8-Recomp-v{VERSION}-Windows-x64.zip").read_bytes() + b"\0")
        problems = run(self.folder)
        self.assertTrue(any("SHA-256 differs" in p for p in problems), problems)
        with tempfile.TemporaryDirectory() as tmp:
            problems = run(release(Path(tmp), extra=("notes.txt", "Mega-Man-X8-Recomp-v1.0.0-Linux-arm64.tar.gz")))
            self.assertTrue(any(p.startswith("notes.txt: not one of") for p in problems), problems)
            self.assertTrue(any("carries version 1.0.0" in p for p in problems), problems)
            self.assertTrue(any("Linux-arm64 is not a system" in p for p in problems), problems)

    def test_the_update_feed_must_name_this_releases_launcher(self):
        release(self.folder)
        feed = ('<rss xmlns:sparkle="http://www.andymatuschak.org/xml-namespaces/sparkle"><channel><item><enclosure '
                f'url="https://example.com/v1.0.0/{check_release.STANDALONE}" length="1" sparkle:shortVersionString="1.0.0"/>'
                '</item></channel></rss>')
        (self.folder / check_release.FEED).write_text(feed, encoding="utf-8")
        problems = run(self.folder)
        self.assertTrue(any("not v9.8.7's" in p for p in problems), problems)
        self.assertTrue(any("is for version 1.0.0" in p for p in problems), problems)
        self.assertTrue(any("bytes, but it has" in p for p in problems), problems)


class Rules(unittest.TestCase):
    def test_recomplaunchers_pattern_rule(self):
        self.assertTrue(check_release.wild("Game-*-Windows.zip", "game-v1.2-windows.ZIP"))
        self.assertTrue(check_release.wild("Game-?.zip", "Game-1.zip"))
        self.assertFalse(check_release.wild("Game-?.zip", "Game-12.zip"))
        self.assertFalse(check_release.wild("Game-*-Linux-x64.zip", "Game-v1-Linux-x64.tar.xz"))

    def test_the_catalog_patterns_pick_the_packagers_names(self):
        names = package.package_names(VERSION)
        for catalog in ("recomplauncher",):
            for platform, selector in CATALOGS[catalog]["assets"].items():
                self.assertEqual([n for n in names.values() if check_release.wild(selector["pattern"], n)], [names[platform]])
        for platform, name in names.items():
            self.assertEqual(check_release.infer_platform(name), (check_release.PLATFORMS[platform]["os"], "x64"), name)
            self.assertRegex(name, check_release.PACKAGE)
            self.assertTrue(name.endswith("." + check_release.PLATFORMS[platform]["extension"]))
        self.assertEqual(check_release.infer_platform(package.WINDOWS_EXE), ("windows", "x64"))
        # The live Windows pattern is recorded as live; Linux is only proposed until a catalog takes it.
        self.assertEqual(CATALOGS["recomplauncher"]["assets"]["windows-x64"]["status"], "live")
        self.assertEqual(CATALOGS["recomplauncher"]["assets"]["linux-x64"]["status"], "planned")

    def test_recomplauncher_runs_each_systems_own_launcher(self):
        profile = json.loads(PROFILE)
        for step in ("start", "prepare"):
            self.assertEqual(check_release.first_program(profile[step]["program"], "windows"), package.WINDOWS_EXE)
            self.assertEqual(check_release.first_program(profile[step]["program"], "linux"), package.LINUX_LAUNCHER)

    def test_what_the_check_looks_for_is_what_the_archive_has(self):
        source = package.approved_source(ROOT, worktree=True)
        files = package.linux_files(source, package.release_version(source)[1], package.launcher_art(None)[0][0])
        for name in check_release.LINUX_EXECUTABLES:
            self.assertEqual(files[name][1], 0o755, name)
        for name in check_release.LINUX_FILES + ("recomplauncher.json",):
            self.assertIn(name, files)
        self.assertEqual(files["recomplauncher.json"][0], PROFILE.replace(b"\r\n", b"\n"))
        launcher = shared.linux()
        for name in ("Source/scripts/prepare_linux.sh", "recomplauncher.json", "icon.png"):
            self.assertIn(name.split("/")[-1], launcher)


if __name__ == "__main__":
    unittest.main()
