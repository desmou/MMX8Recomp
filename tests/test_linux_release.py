"""The disc check and the Linux setup worker, with synthetic files only. No test reads a real disc image."""
import hashlib
import importlib.util
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "release"))
sys.path.insert(0, str(ROOT / "tests"))
import package
import recomp_profile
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


@unittest.skipUnless(bash(), "needs bash")
class ShellScripts(unittest.TestCase):
    def test_scripts_parse(self):
        for name in ("scripts/prepare_linux.sh", "scripts/build_game.sh"):
            result = subprocess.run([bash(), "-n", str(ROOT / name)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, name + result.stderr)

    def test_a_setup_run_again_keeps_the_disc_image(self):
        # A setup stopped after it linked the image (a closed window, a failed download) leaves the game's disc.iso a hard link
        # of the image. The next run links it again, and mv refuses to move a file onto another name of itself.
        worker = (ROOT / "scripts/prepare_linux.sh").read_text(encoding="utf-8")
        start = worker.index("set_disc_image() {")
        function = worker[start:worker.index("\n}\n", start) + 3]
        with tempfile.TemporaryDirectory() as tmp:
            script = Path(tmp) / "run.sh"
            script.write_text("set -euo pipefail\nsay() { :; }\nfail() { echo \"$*\"; exit 1; }\nfree_kib() { echo 999999999; }\n"
                              + function + 'printf image > "$1/image.iso"\n'
                              'set_disc_image "$1/image.iso" "$1/game/disc.iso"\n'
                              'set_disc_image "$1/image.iso" "$1/game/disc.iso"\n'
                              'cat "$1/game/disc.iso"\n', encoding="utf-8", newline="\n")
            result = subprocess.run([bash(), str(script), Path(tmp).as_posix()], capture_output=True, text=True)
            self.assertEqual((result.returncode, result.stdout), (0, "image"), result.stderr)
            self.assertFalse((Path(tmp) / "game/disc.iso.part").exists())

    def test_worker_and_profile_agree(self):
        worker = (ROOT / "scripts/prepare_linux.sh").read_text(encoding="utf-8")
        build = (ROOT / "scripts/build_game.sh").read_text(encoding="utf-8")
        self.assertIn(f"Serial={package.SERIAL}", worker)
        self.assertIn("Game=mmx8", worker)
        # The launchers find the game where the worker builds it (game.json's build_dir and game_dir).
        self.assertEqual(package.GAME["build_dir"], "build/native-mmx8")
        self.assertIn('runner="build/native-$name/ps2run"', build)
        self.assertIn('"build/native-$Game/ps2run"', worker)
        commands = recomp_profile.commands_header().decode()
        self.assertIn('"build/native-mmx8/ps2run"', commands)
        self.assertIn('"games/mmx8/disc.iso"', commands)


if __name__ == "__main__":
    unittest.main()
