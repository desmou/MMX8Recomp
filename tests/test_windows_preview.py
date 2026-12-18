"""The Windows setup worker parses (PowerShell's own parser); the launcher and its installer are the shared launcher's,
checked by tests/test_shared_launcher.py."""
import os
from pathlib import Path
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]
WORKER = ROOT / "scripts/prepare_windows.ps1"


class WindowsWorker(unittest.TestCase):
    shell = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32/WindowsPowerShell/v1.0/powershell.exe"

    @unittest.skipUnless(os.name == "nt", "Windows PowerShell scripts")
    def test_scripts_parse(self):
        result = subprocess.run([str(self.shell), "-NoLogo", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
                                 "-Command", "$e = $null; [void][Management.Automation.Language.Parser]::ParseFile("
                                 f"'{WORKER}', [ref]$null, [ref]$e); $e | ForEach-Object {{ $_.ToString() }}; exit $e.Count"],
                                capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=300)
        self.assertEqual((result.returncode, result.stdout.strip()), (0, ""), WORKER.name)


if __name__ == "__main__":
    unittest.main()
