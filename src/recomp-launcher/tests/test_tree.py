"""The packager for a console whose game is built from the repository's own files (consoles/saturn.json: source "tree"),
on a made-up Saturn game committed to a new Git repository: what the launcher carries, the build's folder name, and
what RecompLauncher is told is ready. python -B -m unittest discover -s tests
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))

import test_profile  # noqa: E402

# Run in a Python of its own: the packager reads the game's profile as it is imported.
CHECKS = r"""
import hashlib, json, subprocess, sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import recomp_profile
repo = Path(sys.argv[2])
recomp_profile.use(repo)
import recomp_package as package

assert package.TREE and not package.BUNDLE
source = package.committed_source(repo)
files = package.runtime_files(source, None)
# What is carried: the folders and files the profile names, less what it leaves out; never the launcher or the tests.
assert sorted(files) == ["LICENSE", "README.md", "VERSION", "docs/GUIDE.md", "games/exdiver/game.cfg",
                         "games/exdiver/src/main.cpp", "runtime/COMMIT", "runtime/icon.png", "runtime/main.cpp",
                         "runtime/windows.cmd", "scripts/build_game.py", "scripts/prepare_linux.sh",
                         "scripts/prepare_windows.ps1"], sorted(files)
# Bytes as Git keeps them: a file it leaves as it is keeps its CRLF; a picture is carried as it is.
assert files["runtime/windows.cmd"] == b"@echo off\r\nexit 0\r\n"
assert files["runtime/icon.png"].startswith(b"\x89PNG")
# The build's folder name: the setup workers and build_sources, as the Saturn launchers made it.
inputs = ["games/exdiver/src/main.cpp", "runtime/COMMIT", "scripts/build_game.py", "scripts/prepare_linux.sh",
          "scripts/prepare_windows.ps1", "VERSION"]
digest = hashlib.sha256()
for name in sorted(inputs):
    digest.update(name.encode() + b"\0" + hashlib.sha256(files[name]).digest())
revision = package.runtime_revision(files)
assert revision == digest.hexdigest(), (revision, digest.hexdigest())
assert package.runtime_revision(package.runtime_files(dict(source, **{"README.md": b"new"}), None)) == revision
assert package.runtime_revision(package.runtime_files(dict(source, **{"games/exdiver/game.cfg": b"new"}), None)) == revision
assert package.runtime_revision(package.runtime_files(dict(source, **{"runtime/COMMIT": b"new"}), None)) != revision
# RecompLauncher is told the build is ready by its marker alone: the game reads its disc while it runs.
assert package.done_paths(revision) == ["{data}/Installations/" + revision[:16] + "/TEST-00000/ready"]
# A disc, a save or a program among the carried files stops the packager; so does one too large.
for name, data in (("games/exdiver/disc.iso", b"x"), ("runtime/backup.bkr", b"x"), ("runtime/big.cpp", b"x" * (3 << 20))):
    try:
        package.runtime_files(dict(source, **{name: data}), None)
    except ValueError:
        pass
    else:
        raise AssertionError(name + " was carried")
# What the launcher carries, by the release's version: the documents, and VERSION kept in step with version.txt.
payload, same = package.support_payload(source, "1.2.3", None)
assert same == revision and payload["release/notes-1.2.3.md"] == b"notes\n"
assert "THIRD_PARTY.md" not in payload and "NOTICES.md" in payload
assert package.release_version(source) == (10203, "1.2.3")
print("tree checks passed")
"""


class TreeConsole(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.repo = Path(tempfile.mkdtemp(prefix="rl-tree-"))
        profile = test_profile.saturn()
        profile["documents"] = ["NOTICES.md"]
        files = {
            "release/game.json": json.dumps(profile),
            "release/version.txt": "10203 1.2.3\n",
            "release/notes-1.2.3.md": "notes\n",
            "recomplauncher.json": "{}\n",
            "VERSION": "1.2.3\n",
            "README.md": "# Example Diver Recomp\n",
            "LICENSE": "license\n",
            "NOTICES.md": "notices\n",
            "scripts/prepare_windows.ps1": "exit 0\n",
            "scripts/prepare_linux.sh": "exit 0\n",
            "scripts/build_game.py": "print('build')\n",
            "games/exdiver/src/main.cpp": "int main() {}\n",
            "games/exdiver/game.cfg": "disc_product = TEST-00000\n",
            "runtime/COMMIT": "0123456\n",
            "runtime/main.cpp": "// runtime\n",
            "runtime/android/app.gradle": "left out\n",
            "docs/GUIDE.md": "guide\n",
            "tests/test_game.py": "# not carried\n",
            "src/recomp-launcher/README.md": "not carried\n",
        }
        for name, text in files.items():
            path = cls.repo / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(text.encode("utf-8"))
        (cls.repo / "runtime/windows.cmd").write_bytes(b"@echo off\r\nexit 0\r\n")
        (cls.repo / "runtime/icon.png").write_bytes(b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR")
        (cls.repo / ".gitattributes").write_bytes(b"* text=auto eol=lf\nruntime/** -text\n")
        cls.git("init", "-q")
        cls.git("add", "-A")
        cls.git("-c", "user.name=Test", "-c", "user.email=test@example.invalid", "commit", "-q", "-m", "A made-up game")

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.repo, ignore_errors=True)

    @classmethod
    def git(cls, *args):
        subprocess.run(["git", "-C", cls.repo, "-c", "core.autocrlf=false", *args], check=True, capture_output=True)

    def checks(self):
        return subprocess.run([sys.executable, "-B", "-c", CHECKS, str(ROOT / "tools"), str(self.repo)],
                              capture_output=True, text=True, env=dict(os.environ, PYTHONDONTWRITEBYTECODE="1"))

    def test_what_is_carried_and_the_build_folder(self):
        result = self.checks()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("tree checks passed", result.stdout)

    def test_an_uncommitted_change_stops_the_packager(self):
        path = self.repo / "scripts/build_game.py"
        before = path.read_bytes()
        path.write_bytes(before + b"# changed\n")
        try:
            result = self.checks()
        finally:
            path.write_bytes(before)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Commit the changes before packaging", result.stderr)


if __name__ == "__main__":
    unittest.main()
