"""Every setting is in all three places, with the same name, tab, choices and default: the launcher (consoles/ps2.json and
release/game.json, through recomp_profile), the quick menu (host/quickmenu_table.inc, with this game's menu.txt,
voices.txt and cheats.txt) and RecompLauncher (recomplauncher.json). The rule: src/recomp-launcher/docs/RULES.md."""
import json
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "release"))
sys.path.insert(0, str(ROOT / "src/recomp-launcher/tools"))
import package  # noqa: E402
import recomp_profile  # noqa: E402

TABS = ["gameplay", "cheats", "controls", "display", "graphics", "audio", "interface", "accessibility"]  # docs/SETTINGS.md (cheats: the page Gameplay opens)
STRING = r'"((?:[^"\\]|\\.)*)"'


def lines(path):
    text = (ROOT / path).read_text(encoding="utf-8").splitlines()
    return [x for x in text if x.strip() and not x.startswith("#")]


def quick_menu():
    """The quick menu's settings as this game shows them on Windows, in their order: tab, name, key, default, choices."""
    found = []
    for line in (ROOT / package.VENDORED / "host/quickmenu_table.inc").read_text(encoding="utf-8").splitlines():
        if m := re.match(rf"SETTING\((\w+), (\w+), {STRING}, {STRING}, {STRING}, {STRING}\)$", line):
            found.append({"tab": {"ui": "interface"}.get(m[2], m[2]), "name": m[3], "key": m[4], "default": m[5], "choices": [],
                          "windows": False, "game": False})
        elif m := re.match(rf"CHOICE\({STRING}, {STRING}\)$", line):
            found[-1]["choices"].append((m[1], m[2]))
        elif line == "WINDOWS_ONLY()":
            found[-1]["windows"] = True
        elif line == "GAME_SETTING()":
            found[-1]["game"] = True
        elif line == "CHEAT()":
            assert found[-1]["tab"] == "gameplay", found[-1]["name"]
            found[-1]["tab"] = "cheats"
        else:
            assert not line or line.startswith(("//", "HALF_CHOICE(", "OTHER(")), line
    own = {}
    for line in lines("scripts/mmx8-menu.txt"):
        key, name, *choices = [x.strip() for x in line.split("|")]
        own[key] = (name, [tuple(x.strip() for x in reversed(c.split("=", 1))) for c in choices])
    (voices,) = lines("scripts/mmx8-voices.txt")
    languages = [x.strip() for x in voices.removeprefix("voices ").split("|")]
    for s in found:
        if s["game"] and s["key"] in own:
            s["name"], s["choices"] = own[s["key"]]
        if s["key"] == "voices":
            s["choices"] = [(x, x.lower()) for x in languages]
            s["default"] = languages[0].lower()
        if s["key"] == "widescreen" and not package.GAME["picture"]["ultrawide"]:
            s["choices"] = [c for c in s["choices"] if c[1] != "ultrawide"]
    unknown = set(own) - {s["key"] for s in found if s["game"]}
    assert not unknown, unknown
    return [s for s in found if not s["game"] or s["key"] in own]


def launcher():
    settings = sorted(recomp_profile.settings(), key=lambda s: (TABS.index(s["page"]), s["slot"]))
    return [{"tab": s["page"], "name": s["label"], "key": s["key"], "default": s["default"], "id": s["name"],
             "choices": [(c["label"], c["value"]) for c in s["choices"]], "play": [c.get("play") or c["value"] for c in s["choices"]],
             "windows": s.get("linux", True) is False} for s in settings]


class ThreePlaces(unittest.TestCase):
    maxDiff = None

    def test_the_quick_menu_has_the_launchers_settings(self):
        parts = ("tab", "name", "key", "default", "choices", "windows")
        self.assertEqual([{k: s[k] for k in parts} for s in quick_menu()], [{k: s[k] for k in parts} for s in launcher()])

    def test_recomplauncher_has_the_launchers_settings(self):
        theirs = json.loads((ROOT / "recomplauncher.json").read_text(encoding="utf-8"))["settings"]
        self.assertEqual([(s["group"].lower(), s["label"], s["id"]) for s in theirs], 
                         [({"cheats": "gameplay"}.get(s["tab"], s["tab"]), s["name"], s["id"]) for s in launcher()])
        for s, ours in zip(theirs, launcher()):
            first, *choices = s["choices"]
            # (left alone, a setting is as the player has it; the window follows RecompLauncher's own mode)
            self.assertEqual(first, {"label": "Automatic" if s["id"] == "window" else "In-game setting", "args": []})
            self.assertEqual([c["label"] for c in choices], [c[0] for c in ours["choices"]], s["id"])
            words = [w.split("|")[0] for w in ours["play"]]
            if s["id"] != "window":
                words = [f"--{s['id'].replace('_', '-')}={w}" for w in words]
            self.assertEqual([c["args"] for c in choices], [[w] for w in words], s["id"])

    def test_the_game_folder_gets_the_menus_file(self):
        self.assertIn('"$here/mmx8-menu.txt" > "$game/menu.txt"', (ROOT / "scripts/build_game.sh").read_text(encoding="utf-8"))
        self.assertIn("scripts/mmx8-menu.txt", package.SCRIPTS)
        self.assertIn('game_dir / "menu.txt"', (ROOT / package.VENDORED / "host/main.cpp").read_text(encoding="utf-8"))

    def test_the_cheats_page(self):
        # cheats.txt: where the health is, the screen that takes the codes, and the eight codes the README names, whose descriptions
        # say that Easy gives nothing. What a cheat is called and its default: test_the_quick_menu_has_the_launchers_settings.
        found = {}
        for line in lines("scripts/mmx8-cheats.txt"):
            what, *rest = [x.strip() for x in line.split("|")]
            found.setdefault(what, []).append(rest)
        self.assertEqual(set(found), {"infinite_health", "screen", "unlock"})
        self.assertEqual([len(found["infinite_health"]), len(found["screen"])], [1, 1])
        (health,) = found["infinite_health"]
        places = [tuple(int(x, 16) for x in each.split()) for each in health]
        self.assertEqual([(b - a) for a, b in places], [4, 4, 4])
        self.assertEqual([b[0] - a[0] for a, b in zip(places, places[1:])], [0x210, 0x210])  # (a record for each character)
        readme = (ROOT / "README.md").read_text(encoding="utf-8")
        flags = []
        for name, buttons, taken, about in found["unlock"]:
            self.assertIn(name, readme)
            self.assertTrue(set(buttons.split()) <= {"up", "down", "left", "right", "cross", "circle", "square", "triangle",
                                                     "l1", "r1", "l2", "r2", "l3", "r3"}, name)
            self.assertIn("in Normal or Hard (not Easy)", about)
            flags.append(taken)
        self.assertEqual(sorted(flags), [f"{0x64C950 + n:08X}:1 1" for n in range(8)])
        self.assertIn('"$here/mmx8-cheats.txt" > "$game/cheats.txt"', (ROOT / "scripts/build_game.sh").read_text(encoding="utf-8"))
        self.assertIn("scripts/mmx8-cheats.txt", package.SCRIPTS)
        self.assertIn('game_dir / "cheats.txt"', (ROOT / package.VENDORED / "host/main.cpp").read_text(encoding="utf-8"))
        self.assertIn("std::atomic<bool> infinite_health{false};",
                      (ROOT / package.VENDORED / "runtime/include/ps2/system.hpp").read_text(encoding="utf-8"))

    def test_keys_ini_describes_every_setting(self):
        text = (ROOT / "scripts/keys.ini").read_text(encoding="utf-8").splitlines()
        for s in launcher():
            self.assertTrue(any(x in text for x in (f"{s['key']} = {s['default']}", f"# {s['key']} = {s['default']}")), s["key"])

    def test_the_readme_names_every_setting(self):
        text = (ROOT / "README.md").read_text(encoding="utf-8")
        for s in launcher():
            self.assertRegex(text, rf"\*\*(?:\w+ → )?{re.escape(s['name'])}\*\*", s["name"])


if __name__ == "__main__":
    unittest.main()
