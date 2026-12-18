"""Exercise Windows packaging and setup using synthetic fixtures."""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "release"))
sys.path.insert(0, str(ROOT / "tests"))
import package
import shared_launcher_files as shared

WORKER = ROOT / "scripts/prepare_windows.ps1"


class WindowsPreview(unittest.TestCase):
    shell = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32/WindowsPowerShell/v1.0/powershell.exe"

    def run_shell(self, *args):
        return subprocess.run([str(self.shell), "-NoLogo", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", *args],
                              capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=300)

    @unittest.skipUnless(os.name == "nt", "Windows PowerShell scripts")
    def test_scripts_parse(self):
        with tempfile.TemporaryDirectory() as tmp:
            installer = Path(tmp) / "install_windows.ps1"
            installer.write_bytes(shared.installer().encode("utf-8"))
            for path in (WORKER, installer):
                result = self.run_shell("-Command", "$e = $null; [void][Management.Automation.Language.Parser]::ParseFile("
                                        f"'{path}', [ref]$null, [ref]$e); $e | ForEach-Object {{ $_.ToString() }}; exit $e.Count")
                self.assertEqual((result.returncode, result.stdout.strip()), (0, ""), path.name)

    @unittest.skipUnless(os.name == "nt", "Windows installer and Start menu shortcut")
    def test_standard_and_portable_installation_folders(self):
        """The installer's own functions, with a registry and a Start menu that live in the temporary folder."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()   # a temporary folder can arrive in its 8.3 short form; setup returns full names
            archive = root / "player.zip"
            with zipfile.ZipFile(archive, "w") as bundle:
                bundle.writestr(f"{package.APP}/{package.APP}.exe", "player fixture")
                bundle.writestr(f"{package.APP}/Source/scripts/prepare_windows.ps1", "# fixture")
            scripts = root / "scripts"
            scripts.mkdir()
            (scripts / "windows_install.ps1").write_bytes(shared.installer_test().encode("utf-8"))
            (scripts / "install_windows.ps1").write_bytes(shared.installer().encode("utf-8"))
            result = self.run_shell("-File", str(scripts / "windows_install.ps1"), str(scripts / "install_windows.ps1"),
                                    str(archive), hashlib.sha256(archive.read_bytes()).hexdigest(), str(root))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_windows_archive_requires_x64_gui(self):
        with self.assertRaisesRegex(ValueError, "Windows executable"):
            package.check_windows_launcher(b"not a program")
        header = bytearray(512)
        header[:2] = b"MZ"
        header[60:64] = (128).to_bytes(4, "little")
        header[128:132] = b"PE\0\0"
        header[132:134] = (0x8664).to_bytes(2, "little")
        header[152:154] = (0x20b).to_bytes(2, "little")
        header[220:222] = (3).to_bytes(2, "little")     # a console program
        with self.assertRaisesRegex(ValueError, "GUI launcher"):
            package.check_windows_launcher(bytes(header))
        header[220:222] = (2).to_bytes(2, "little")
        package.check_windows_launcher(bytes(header))


if __name__ == "__main__":
    unittest.main()
