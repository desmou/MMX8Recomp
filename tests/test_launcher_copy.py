"""src/recomp-launcher is a version of desmou/recomp-launcher, taken whole by scripts/update_launcher.py: no file of it is
changed, added or removed here. This game's part is its profile, release/game.json, and the release scripts that run the
shared tools with it."""
import importlib.util
import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("update_launcher", ROOT / "scripts/update_launcher.py")
update_launcher = importlib.util.module_from_spec(spec)
spec.loader.exec_module(update_launcher)
sys.path.insert(0, str(ROOT / "release"))
import package  # noqa: E402
import recomp_profile  # noqa: E402


class LauncherCopy(unittest.TestCase):
    def test_record_names_a_version(self):
        fields, files = update_launcher.read_record()
        self.assertEqual(fields.get("repository"), update_launcher.REPOSITORY)
        self.assertRegex(fields.get("commit", ""), r"^[0-9a-f]{40}$")
        if "tag" in fields:
            self.assertRegex(fields["tag"], r"^v\d+\.\d+\.\d+$")
        for name in ("windows/LauncherWin.cpp", "windows/install_windows.ps1", "linux/launcher_linux.sh",
                     "tools/recomp_package.py", "tools/recomp_profile.py"):
            self.assertIn(name, files)

    def test_copy_is_that_version(self):
        fields, recorded = update_launcher.read_record()
        found = update_launcher.on_disk()
        changed = sorted(p for p in recorded.keys() & found.keys() if recorded[p] != found[p])
        added = sorted(found.keys() - recorded.keys())
        removed = sorted(recorded.keys() - found.keys())
        problems = [f"changed: {p}" for p in changed] + [f"added: {p}" for p in added] + [f"removed: {p}" for p in removed]
        self.assertFalse(problems, f"src/recomp-launcher is no longer {fields.get('tag') or fields.get('commit')}; make the "
                                   f"change in desmou/recomp-launcher and take it with scripts/update_launcher.py:\n  "
                                   + "\n  ".join(problems[:20]))

    def test_every_file_of_the_copy_may_be_published(self):
        for name in update_launcher.on_disk():
            self.assertTrue(package.launcher_allowed(name), name)

    def test_release_scripts_are_the_shared_tools(self):
        # Each release script only hands over to the shared tool with this game's profile.
        for script, tool in (("package.py", "recomp_package"), ("update_tools.py", "recomp_updates"),
                             ("check_release.py", "recomp_release_check"), ("check_history.py", "recomp_history"),
                             ("launcher_icon.py", "recomp_icon")):
            text = (ROOT / "release" / script).read_text(encoding="utf-8")
            self.assertTrue(text.endswith(f'from shared_launcher import adopt\n\nadopt(__name__, "{tool}")\n'), script)
            self.assertLess(len(text.splitlines()), 15, script)
        for name in ("LauncherWin.cpp", "LauncherView.cpp", "install_windows.ps1", "launcher_linux.sh"):
            self.assertFalse((ROOT / "release" / name).exists(), name)

    def test_profile(self):
        profile = recomp_profile.check(json.loads((ROOT / recomp_profile.PROFILE).read_text(encoding="utf-8")))
        self.assertEqual((profile["app"], profile["serial"], profile["files"]),
                         ("Mega Man X8 Recomp", "SLUS-20960", "Mega-Man-X8-Recomp"))
        self.assertEqual(package.WINDOWS_EXE, "Mega-Man-X8-Recomp-Windows-x64.exe")
        self.assertEqual(package.LINUX_LAUNCHER, "mega-man-x8-recomp")
        # The game's build is made from the profile's scripts: each is one of the game's files.
        for name in profile["scripts"] + profile["linux_scripts"]:
            self.assertTrue((ROOT / name).is_file(), name)
        # The game draws whole 448-line pictures, has no ultrawide picture and no settings of its own.
        self.assertEqual((profile["picture"]["lines"], profile["picture"]["ultrawide"]), (448, False))
        self.assertEqual(profile["options"], [])


if __name__ == "__main__":
    unittest.main()
