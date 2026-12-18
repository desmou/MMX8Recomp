"""The Linux archive and setup worker, with synthetic files only. No test reads a real disc image."""
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "release"))
sys.path.insert(0, str(ROOT / "tests"))
import package
import shared_launcher_files as shared
from test_disc_identity import iso
from test_public_release import constant

spec = importlib.util.spec_from_file_location("check_disc", ROOT / "scripts/check_disc.py")
check_disc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check_disc)

WRONG = {
    "zeros.iso": (bytes(64 * 2048), "not a PlayStation 2 disc image"),
    "short.iso": (b"CD001", "not a PlayStation 2 disc image"),
    "no-config.iso": (iso(), "no SYSTEM.CNF"),
    "other-game.iso": (iso("SLUS_123.45"), "This disc is SLUS_123.45"),
    "no-program.iso": (iso("SLUS_209.60"), "differs from the USA retail disc"),
    "changed-program.iso": (iso("SLUS_209.60", bytes(5309232)), "differs from the USA retail disc"),
}


def bash():
    """A bash that runs Linux shell scripts: not WSL's launcher in System32, which would need a distribution."""
    found = shutil.which("bash")
    return found if found and "system32" not in found.lower() else None


class DiscCheck(unittest.TestCase):
    def test_same_disc_as_the_windows_worker(self):
        worker = (ROOT / "scripts/prepare_windows.ps1").read_text(encoding="utf-8")
        self.assertEqual(check_disc.SERIAL, constant(worker, "Serial"))
        self.assertEqual(check_disc.BOOT_NAME, constant(worker, "BootName"))
        self.assertEqual(check_disc.BOOT_SIZE, int(constant(worker, "BootSize")))
        self.assertEqual(check_disc.BOOT_SHA256, constant(worker, "BootSha256"))
        self.assertEqual(check_disc.DISC_SIZE, int(constant(worker, "DiscSize")))

    def test_wrong_files_are_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            for name, (data, reason) in WRONG.items():
                image = Path(tmp) / name
                image.write_bytes(data)
                with self.assertRaises(check_disc.WrongDisc, msg=name) as caught:
                    check_disc.check(image)
                self.assertIn(reason, str(caught.exception), name)
                result = subprocess.run([sys.executable, "-I", str(ROOT / "scripts/check_disc.py"), str(image)],
                                        capture_output=True, text=True)
                self.assertEqual(result.returncode, 3, name)
                self.assertIn(reason, result.stderr, name)
            missing = subprocess.run([sys.executable, "-I", str(ROOT / "scripts/check_disc.py"), str(Path(tmp) / "none.iso")],
                                     capture_output=True, text=True)
            self.assertEqual(missing.returncode, 1)

    def test_the_retail_program_is_accepted_whatever_its_digest_here(self):
        # The real program cannot be part of the tests, so the expected digest is the one of a made-up program.
        program = bytes(range(256)) * (5309232 // 256) + bytes(5309232 % 256)
        with tempfile.TemporaryDirectory() as tmp:
            image = Path(tmp) / "fixture.iso"
            image.write_bytes(iso("SLUS_209.60", program))
            saved = check_disc.BOOT_SHA256
            check_disc.BOOT_SHA256 = hashlib.sha256(program).hexdigest()
            try:
                self.assertIn("The game program matches", check_disc.check(image))
            finally:
                check_disc.BOOT_SHA256 = saved


@unittest.skipUnless(sys.platform.startswith("linux"), "the Linux setup worker runs on Linux")
class LinuxWorker(unittest.TestCase):
    def test_wrong_files_are_refused_before_anything_is_built(self):
        with tempfile.TemporaryDirectory() as tmp:
            for name, (data, reason) in WRONG.items():
                image = Path(tmp) / name
                image.write_bytes(data)
                root = Path(tmp) / "Installations" / name
                result = subprocess.run(["bash", str(ROOT / "scripts/prepare_linux.sh"), "--image", str(image),
                                         "--build-root", str(root)], capture_output=True, text=True, timeout=120)
                lines = result.stdout.strip().splitlines()
                self.assertEqual(result.returncode, 3, name + result.stdout + result.stderr)
                self.assertTrue(lines[-2].startswith("wrong-input game ") and reason in lines[-2], f"{name}: {lines}")
                self.assertTrue(lines[-1].startswith("Linux setup: "), f"{name}: {lines}")
                self.assertFalse(root.exists(), name)

    def test_recomplaunchers_setup_step_hears_why_a_file_is_wrong(self):
        # RecompLauncher runs the launcher with --prepare-content --game=PATH and RECOMPLAUNCHER_DATA, reads the
        # wrong-input line and shows the last lines printed.
        with tempfile.TemporaryDirectory() as tmp:
            image = Path(tmp) / "other-game.iso"
            image.write_bytes(WRONG["other-game.iso"][0])
            data = Path(tmp) / "recompdata"
            data.mkdir()
            with shared.in_checkout("launcher_linux.sh", shared.linux()) as launcher:
                result = subprocess.run(["bash", str(launcher), "--prepare-content", f"--game={image}"],
                                        capture_output=True, text=True, timeout=120,
                                        env=dict(__import__("os").environ, RECOMPLAUNCHER_DATA=str(data)))
                # Without the image (the launcher no longer has it) and no installation, it asks for the image again.
                again = subprocess.run(["bash", str(launcher), "--prepare-content"],
                                       capture_output=True, text=True, timeout=120,
                                       env=dict(__import__("os").environ, RECOMPLAUNCHER_DATA=str(data)))
            lines = result.stdout.strip().splitlines()
            self.assertEqual(result.returncode, 3, result.stdout + result.stderr)
            self.assertTrue(any(line.startswith("wrong-input game This disc is SLUS_123.45") for line in lines), lines)
            self.assertTrue(lines[-1].startswith("Linux setup: "), lines)
            self.assertTrue((data / "logs/setup.log").is_file())
            self.assertFalse((data / "Installations").exists())
            self.assertEqual(again.returncode, 1)
            self.assertIn("Choose your Mega Man X8 (USA) disc image again", again.stdout)


class LinuxArchive(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = package.approved_source(ROOT, worktree=True)
        cls.version = package.release_version(cls.source)[1]
        cls.files = package.linux_files(cls.source, cls.version, package.launcher_art(None)[0][0])

    def test_has_what_setup_runs(self):
        self.assertEqual(self.files[package.LINUX_LAUNCHER], (shared.linux().encode("utf-8"), 0o755))
        for name in package.SCRIPTS + package.LINUX_SCRIPTS:
            self.assertIn("Source/" + name, self.files)
        for name in ("port.sh", "setup.sh", "fetch_wgpu.sh", "cxx.sh"):
            self.assertEqual(self.files[f"Source/ps2-native-recomp/scripts/{name}"][1], 0o755)
        self.assertEqual(self.files["Source/scripts/prepare_linux.sh"][1], 0o755)
        self.assertEqual(self.files["icon.png"][0][:8], b"\x89PNG\r\n\x1a\n")
        self.assertIn("Source/README.md", self.files)
        self.assertIn("Source/LICENSE", self.files)

    def test_no_game_data_or_built_files(self):
        for name in self.files:
            if name.startswith("Source/ps2-native-recomp/"):
                inner = name[len("Source/ps2-native-recomp/"):]
                self.assertTrue(package.allowed(inner) or inner == "assets/icon.ico", name)
            elif name != "icon.png":
                self.assertNotIn(Path(name).suffix.lower(), package.PRIVATE_SUFFIXES, name)

    def test_linux_scripts_leave_the_windows_build_folder_alone(self):
        icon = package.launcher_art(None)[0][0]
        before = package.runtime_revision(package.runtime_files(self.source, icon))
        changed = dict(self.source, **{name: self.source[name] + b"\n"
                                       for name in package.LINUX_SCRIPTS + (package.LAUNCHER_VENDOR + "/linux/launcher_linux.sh",)})
        self.assertEqual(package.runtime_revision(package.runtime_files(changed, icon)), before)

    def test_archive_is_the_same_bytes_each_time(self):
        with tempfile.TemporaryDirectory() as tmp:
            first, second = Path(tmp) / "a.tar.gz", Path(tmp) / "b.tar.gz"
            package.write_tarball(first, package.LINUX_DIR, self.files)
            package.write_tarball(second, package.LINUX_DIR, self.files)
            self.assertEqual(first.read_bytes(), second.read_bytes())
            with tarfile.open(first) as archive:
                launcher = archive.getmember(f"{package.LINUX_DIR}/{package.LINUX_LAUNCHER}")
                self.assertEqual(launcher.mode, 0o755)
                self.assertTrue(all(m.name.startswith(package.LINUX_DIR + "/") or m.name == package.LINUX_DIR
                                    for m in archive.getmembers()))

    def test_existing_archive_is_not_overwritten(self):
        with tempfile.TemporaryDirectory() as tmp:
            target = Path(tmp) / "a.tar.gz"
            files = {"x.sh": (b"echo\n", 0o755)}
            package.write_tarball(target, "top", files)
            with self.assertRaises(FileExistsError):
                package.write_tarball(target, "top", files)


@unittest.skipUnless(bash(), "needs bash")
class ShellScripts(unittest.TestCase):
    def test_scripts_parse(self):
        for name in ("scripts/prepare_linux.sh", "scripts/build_game.sh"):
            result = subprocess.run([bash(), "-n", str(ROOT / name)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, name + result.stderr)
        with shared.in_checkout("launcher_linux.sh", shared.linux()) as launcher:
            result = subprocess.run([bash(), "-n", str(launcher)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, "the Linux launcher" + result.stderr)

    def test_launcher_finds_its_files_in_a_checkout(self):
        with shared.in_checkout("launcher_linux.sh", shared.linux()) as launcher:
            result = subprocess.run([bash(), str(launcher), "help"], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("setup <disc.iso>", result.stdout)

    def test_worker_and_launcher_agree(self):
        launcher = shared.linux()
        worker = (ROOT / "scripts/prepare_linux.sh").read_text(encoding="utf-8")
        build = (ROOT / "scripts/build_game.sh").read_text(encoding="utf-8")
        self.assertIn(f"serial={package.SERIAL}", launcher)
        self.assertIn(f"Serial={package.SERIAL}", worker)
        self.assertIn('runner="build/native-mmx8/ps2run"', launcher)
        self.assertIn('runner="build/native-$name/ps2run"', build)
        self.assertIn('"build/native-$Game/ps2run"', worker)
        # Every setting RecompLauncher offers is one the Linux launcher reads (HDR only to say it is not there).
        profile = json.loads((ROOT / "recomplauncher.json").read_text(encoding="utf-8"))
        for setting in profile["settings"]:
            for choice in setting["choices"]:
                for arg in choice["args"]:
                    if arg.startswith("--") and "=" in arg:
                        self.assertRegex(launcher, rf"[ |]{re.escape(arg.split('=')[0])}[|)]", arg)
        # The first start writes scale and fps over the commented lines of the game's own keys.ini.
        keys = (ROOT / "scripts/keys.ini").read_text(encoding="utf-8").splitlines()
        self.assertIn("# scale = 1", keys)
        self.assertIn("# fps = off", keys)


if __name__ == "__main__":
    unittest.main()
