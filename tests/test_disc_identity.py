"""The setup worker's disc check, against small synthetic ISO 9660 images. No test reads a real disc image."""
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
WORKER = ROOT / "scripts/prepare_windows.ps1"


def iso(boot=None, program=b""):
    """A small ISO 9660 image with SYSTEM.CNF and, when given, a boot program of zeros or of `program`."""
    def record(name, sector, size, folder=False):
        ident = name.encode("ascii")
        body = (struct.pack("<I", sector) + struct.pack(">I", sector) + struct.pack("<I", size) + struct.pack(">I", size)
                + bytes(7) + bytes([2 if folder else 0, 0, 0]) + struct.pack("<H", 1) + struct.pack(">H", 1)
                + bytes([len(ident)]) + ident)
        body += bytes(len(body) % 2)
        return bytes([len(body) + 2, 0]) + body
    config = b"" if boot is None else f"BOOT2 = cdrom0:\\{boot};1\r\nVER = 1.00\r\nVMODE = NTSC\r\n".encode("ascii")
    folder = record("\0", 18, 2048, True) + record("\1", 18, 2048, True)
    if boot is not None:
        folder += record("SYSTEM.CNF;1", 19, len(config))
    if program:
        folder += record("SLUS_209.60;1", 20, len(program))
    volume = bytearray(2048)
    volume[0:6] = b"\1CD001"
    volume[156:156 + 34] = record("\0", 18, 2048, True)
    image = bytes(16 * 2048) + bytes(volume) + bytes(2048) + folder.ljust(2048, b"\0") + config.ljust(2048, b"\0") + program
    return image + bytes(-len(image) % 2048)


@unittest.skipUnless(os.name == "nt", "the setup worker is Windows PowerShell")
class TestDiscIdentity(unittest.TestCase):
    shell = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32/WindowsPowerShell/v1.0/powershell.exe"

    def run_shell(self, *args):
        return subprocess.run([str(self.shell), "-NoLogo", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", *args],
                              capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=300)

    def test_wrong_files_are_refused_before_anything_is_built(self):
        cases = {
            "zeros.iso": (bytes(64 * 2048), "not a PlayStation 2 disc image"),
            "short.iso": (b"CD001", "not a PlayStation 2 disc image"),
            "no-config.iso": (iso(), "no SYSTEM.CNF"),
            "other-game.iso": (iso("SLUS_123.45"), "This disc is SLUS_123.45"),
            "no-program.iso": (iso("SLUS_209.60"), "differs from the USA retail disc"),
            "changed-program.iso": (iso("SLUS_209.60", bytes(5309232)), "differs from the USA retail disc"),
        }
        with tempfile.TemporaryDirectory() as tmp:
            # The worker runs from the launcher's unpacked files: its scripts beside the translator's.
            source = Path(tmp) / "Source"
            (source / "scripts").mkdir(parents=True)
            (source / "ps2-native-recomp/scripts").mkdir(parents=True)
            (source / "ps2-native-recomp/scripts/port.sh").write_text("# fixture\n")
            worker = source / "scripts/prepare_windows.ps1"
            worker.write_bytes(WORKER.read_bytes())
            for name, (data, reason) in cases.items():
                image = Path(tmp) / name
                image.write_bytes(data)
                root = Path(tmp) / "Installations" / name
                result = self.run_shell("-File", str(worker), "-Image", str(image), "-BuildRoot", str(root), "-Managed")
                lines = result.stdout.strip().splitlines()
                self.assertEqual(result.returncode, 1, name + result.stdout + result.stderr)
                self.assertTrue(lines[-2].startswith("wrong-input game ") and reason in lines[-2], f"{name}: {lines}")
                self.assertTrue(lines[-1].startswith("Windows setup: "), f"{name}: {lines}")
                self.assertFalse(root.exists(), name)
            missing = self.run_shell("-File", str(worker), "-Image", str(Path(tmp) / "none.iso"), "-BuildRoot",
                                     str(Path(tmp) / "Installations/none"), "-Managed")
            self.assertEqual(missing.returncode, 1)
            self.assertNotIn("wrong-input", missing.stdout)
            self.assertIn("Windows setup: The disc image is not there", missing.stdout)


if __name__ == "__main__":
    unittest.main()
