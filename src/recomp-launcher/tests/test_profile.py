"""The shared launcher with a made-up game's profile: python -B -m unittest discover -s tests

Every game's own tests check the launcher as that game uses it. These check the parts a game's profile changes, with
values no real game has, so a change made for one game cannot quietly fit only that game. To also compile the Windows
launcher against such profiles, set RECOMP_LAUNCHER_CXX to LLVM-MinGW's x86_64-w64-mingw32-clang++ and
RECOMP_LAUNCHER_WINSPARKLE to the WinSparkle release folder (the one holding include/winsparkle.h).
"""

import copy
import os
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import recomp_profile  # noqa: E402

TEMPLATES = ("windows/install_windows.ps1", "linux/launcher_linux.sh", "tests/windows_install.ps1")
SOURCES = ("LauncherWin.cpp", "LauncherView.cpp", "WindowsBundle.cpp", "WindowsUpdates.cpp")


def example():
    """A game that does not exist, unlike any of the real ones where it can be: 448 lines, no ultrawide, two own
    settings on the Controls page and none on Display, CUE + BIN discs, a small RECOMP line, one emblem drawn around
    (32, 32) and shapes behind Home's grid."""
    colors = {key: "#203040" for key in recomp_profile.OPAQUE}
    colors.update({key: "#80506070" for key in recomp_profile.TRANSLUCENT})
    return {
        "app": "Example Quest Recomp",
        "title": "Example Quest",
        "disc": "Example Quest (Europe)",
        "region": "Europe",
        "serial": "SLES-12345",
        "system": "PlayStation 2",
        "repository": "example/ExampleQuestRecomp",
        "files": "Example-Quest-Recomp",
        "id": "example-quest-recomp",
        "env": "EXQ",
        "short": "exq",
        "names": "ExampleQuestRecomp",
        "game_dir": "games/exq",
        "build_dir": "build/native-exq",
        "memory_card": "exq.ps2",
        "scripts": ["scripts/build_game.sh", "scripts/prepare_windows.ps1", "scripts/exq-patches.txt"],
        "linux_scripts": ["scripts/prepare_linux.sh"],
        "picture": {"lines": 448, "ultrawide": False,
                    "sizes": ["1x", "2x", "3x (1080p)", "4x", "5x", "6x"]},
        "display_hint": "Widescreen shows more of each room.",
        "disc_formats": ["cue", "bin", "iso"],
        "build_time": "around ten minutes",
        "documents": ["VERIFICATION.md", "tests/verify_player.py"],
        "options": [
            {"name": "free_camera", "label": "Free camera", "page": "Controls", "default": "off",
             "choices": [["off", "Off (as the game had it)"], ["on", "On (right stick)"]], "menu": "free camera"},
            {"name": "skip_intro", "label": "Skip intro", "page": "Controls", "default": "on",
             "choices": [["on", "On"], ["off", "Off"]]},
        ],
        "art": {
            "title": ["EXAMPLE", "QUEST"],
            "recomp": "small",
            "colors": colors,
            "emblem": {"shapes": [{"color": "#ff112233", "points": [[32, -8], [67, 52], [-3, 52]]}],
                       "lines": [{"color": "#c0445566", "width": 1.5, "points": [[-18, 62], [82, 62]]}],
                       "origin": [32, 32]},
            "hero": {"angle": 75, "emblems": [[665, 217, 4.2, -4]],
                     "backdrop": [{"color": "#f0292f2b", "points": [[345, 282], [975, 236], [975, 342], [345, 342]]}]},
            "icon": [{"color": "#336699", "points": [[8, 8], [56, 8], [32, 56]]}],
        },
    }


def with_display_option():
    """The other shape: one option on the Display page, none on Controls, ultrawide offered."""
    profile = example()
    profile["picture"]["ultrawide"] = True
    profile["options"] = [{"name": "soft_picture", "label": "Soft picture", "page": "Display", "default": "on",
                           "choices": [["on", "On"], ["off", "Off"]]}]
    return profile


def without_options():
    """The third shape: no settings of the game's own, ISO only, a large RECOMP line, three emblems and no backdrop."""
    profile = example()
    profile["options"] = []
    profile["disc_formats"] = ["iso"]
    profile.pop("documents")
    profile["art"]["recomp"] = "large"
    profile["art"]["emblem"].pop("origin")
    profile["art"]["hero"] = {"angle": 35, "emblems": [[582, 268, 1.1, -18], [752, 196, 1.5, 12], [665, 221, 4.3, 0]],
                              "backdrop": []}
    return profile


class Profile(unittest.TestCase):
    def test_the_examples_are_accepted(self):
        for profile in (example(), with_display_option(), without_options()):
            self.assertIs(recomp_profile.check(profile), profile)

    def test_malformed_profiles_are_refused(self):
        def changed(change):
            profile = example()
            change(profile)
            return profile

        bad = {
            "missing key": changed(lambda p: p.pop("serial")),
            "unknown key": changed(lambda p: p.update(extra="x")),
            "quote in app": changed(lambda p: p.update(app="Example 'Quest' Recomp")),
            "dollar in title": changed(lambda p: p.update(title="Example $Quest")),
            "serial form": changed(lambda p: p.update(serial="SLES12345")),
            "upper-case colour": changed(lambda p: p["art"]["colors"].update(panel="#A0B0C0")),
            "opaque colour with alpha": changed(lambda p: p["art"]["colors"].update(panel="#ffa0b0c0")),
            "missing colour": changed(lambda p: p["art"]["colors"].pop("ring")),
            "two Display options": changed(lambda p: p["options"].extend(with_display_option()["options"] * 2)),
            "three Controls options": changed(lambda p: p["options"].append(
                {**copy.deepcopy(p["options"][0]), "name": "third"})),
            "repeated option": changed(lambda p: p["options"].append(copy.deepcopy(p["options"][0]))),
            "choice not on/off": changed(lambda p: p["options"][0].update(choices=[["on", "A"], ["maybe", "B"]])),
            "option page": changed(lambda p: p["options"][0].update(page="Game")),
            "five sizes": changed(lambda p: p["picture"]["sizes"].pop()),
            "icon outside": changed(lambda p: p["art"]["icon"][0].update(points=[[0, 0], [65, 0], [0, 64]])),
            "emblem shape of nine": changed(lambda p: p["art"]["emblem"]["shapes"][0].update(points=[[n, n] for n in range(9)])),
            "script outside scripts/": changed(lambda p: p["scripts"].append("release/x.py")),
            "no Windows worker": changed(lambda p: p["scripts"].remove("scripts/prepare_windows.ps1")),
            "no Linux worker": changed(lambda p: p.update(linux_scripts=["scripts/other.sh"])),
            "BIN without CUE": changed(lambda p: p.update(disc_formats=["bin", "iso"])),
            "no disc formats": changed(lambda p: p.pop("disc_formats")),
            "build time in capitals": changed(lambda p: p.update(build_time="Ten minutes")),
            "document outside": changed(lambda p: p.update(documents=["release/notes.md"])),
            "repeated document": changed(lambda p: p.update(documents=["VERIFICATION.md", "VERIFICATION.md"])),
            "RECOMP style": changed(lambda p: p["art"].update(recomp="medium")),
            "no hero": changed(lambda p: p["art"].pop("hero")),
            "seven emblems": changed(lambda p: p["art"]["hero"].update(emblems=[[0, 0, 1, 0]] * 7)),
            "emblem of size 0": changed(lambda p: p["art"]["hero"].update(emblems=[[0, 0, 0, 0]])),
            "angle past 360": changed(lambda p: p["art"]["hero"].update(angle=400)),
            "backdrop of 33 points": changed(lambda p: p["art"]["hero"]["backdrop"][0].update(points=[[n, n] for n in range(33)])),
            "opaque backdrop colour": changed(lambda p: p["art"]["hero"]["backdrop"][0].update(color="#292f2b")),
            "origin of two points": changed(lambda p: p["art"]["emblem"].update(origin=[[1, 1], [2, 2]])),
        }
        for what, profile in bad.items():
            with self.subTest(what), self.assertRaises(ValueError):
                recomp_profile.check(profile)

    def test_every_template_is_filled_from_the_profile(self):
        profile = example()
        for name in TEMPLATES:
            with self.subTest(name):
                template = (ROOT / name).read_bytes()
                self.assertIn(b"@@", template)
                text = recomp_profile.render(template, profile).decode("utf-8")
                self.assertNotIn("@@", text)
                self.assertTrue(any(profile[key] in text for key in ("app", "env", "short", "id")))

    def test_the_linux_launcher_offers_only_what_the_game_has(self):
        template = (ROOT / "linux/launcher_linux.sh").read_bytes()
        text = recomp_profile.render(template, example()).decode("utf-8")
        self.assertIn('--free-camera) case "$value" in on|off) set_key free_camera "$value"', text)
        self.assertIn("|--free-camera=*|--skip-intro=*", text)
        self.assertIn("free camera, keys", text)
        self.assertIn("448", text)
        self.assertNotIn("ultrawide) set_key", text)
        self.assertIn("setup <disc.cue|.bin|.iso>", text)
        self.assertIn("setup /path/to/Example-Quest-Europe.cue", text)
        self.assertIn('export PS2_WINDOW_TITLE="Example Quest"', text)
        self.assertIn('export EXQ_TOOL_CACHE="$data/cache/tools"', text)
        self.assertIn('[ "${EXQ_NO_AUDIO:-}" != 1 ] || export SDL_AUDIODRIVER=dummy', text)
        self.assertIn('if [ -z "$image" ] && ready "$region"; then echo "progress 1 Already built"; return 0; fi', text)
        wide = recomp_profile.render(template, with_display_option()).decode("utf-8")
        self.assertIn("ultrawide) set_key widescreen ultrawide", wide)
        self.assertNotIn("--free-camera", wide)
        iso = recomp_profile.render(template, without_options()).decode("utf-8")
        self.assertIn("setup <disc.iso>", iso)
        self.assertIn("setup /path/to/Example-Quest-Europe.iso", iso)

    def test_an_unknown_token_stops_the_build(self):
        with self.assertRaises(ValueError):
            recomp_profile.render(b"echo @@NOT_A_KEY@@\n", example())

    def test_the_header_carries_the_profile(self):
        text = recomp_profile.header(example()).decode("utf-8")
        for line in ('#define GAME_APP_W L"Example Quest Recomp"', '#define GAME_SERIAL "SLES-12345"',
                     '#define GAME_KICKER_W L"EXAMPLE"', "inline constexpr int picture_lines = 448;",
                     "inline constexpr bool ultrawide = false;", "inline constexpr std::array<Option, 2> options{{",
                     'Option{"freecamera", "free_camera", L"--free-camera", L"Free camera", launcher_view::Page::Controls, 0, '
                     '{L"Off (as the game had it)", L"On (right stick)"}, {0, 1}},',
                     "inline constexpr COLORREF panel = RGB(32, 48, 64);",
                     "inline constexpr unsigned ring = 0x80506070u;  // ARGB",
                     "Shape{0xFF112233u, 3, {{32.0f, -8.0f}, {67.0f, 52.0f}, {-3.0f, 52.0f}}},",
                     "Stroke{0xC0445566u, 1.5f, {{-18.0f, 62.0f}, {82.0f, 62.0f}}},",
                     "inline constexpr float emblem_origin[2] = {32.0f, 32.0f};",
                     '#define GAME_BUILD_TIME_W L"around ten minutes"',
                     '#define GAME_CHOOSE_W L"Choose disc…"',
                     '#define GAME_DISC_KIND_W L"Your CUE + BIN or ISO"',
                     '#define GAME_DISC_PATTERN_W L" (*.cue, *.bin, *.iso)\\0*.cue;*.bin;*.iso\\0"',
                     "inline constexpr bool recomp_small = true;",
                     "inline constexpr float hero_angle = 75.0f;",
                     "inline constexpr std::array<Placement, 1> hero_emblems{{",
                     "    Placement{665.0f, 217.0f, 4.2f, -4.0f},",
                     "    Backdrop{0xF0292F2Bu, 4, {{345.0f, 282.0f}, {975.0f, 236.0f}, {975.0f, 342.0f}, {345.0f, 342.0f}}},"):
            self.assertIn(line, text)
        plain = recomp_profile.header(without_options()).decode("utf-8")
        for line in ("std::array<Option, 0> options{{", '#define GAME_CHOOSE_W L"Choose ISO…"',
                     '#define GAME_DISC_PATTERN_W L" (*.iso)\\0*.iso\\0"', "inline constexpr bool recomp_small = false;",
                     "inline constexpr float emblem_origin[2] = {0.0f, 0.0f};", "std::array<Backdrop, 0> hero_backdrop{{"):
            self.assertIn(line, plain)


class Sources(unittest.TestCase):
    def test_no_game_is_written_into_the_shared_sources(self):
        names = re.compile(r"Mega ?Man|MMX|Galerians|\bContra\b|Command Mission|S[LC][UEP][SMD][-_]\d{3}|mmx\d|\bga\b|\bcss\b",
                           re.IGNORECASE)
        for path in sorted((ROOT / "windows").iterdir()) + sorted((ROOT / "linux").iterdir()) + sorted((ROOT / "tools").glob("*.py")):
            with self.subTest(path.name):
                found = names.findall(path.read_text(encoding="utf-8"))
                self.assertEqual(found, [])

    @unittest.skipUnless(os.environ.get("RECOMP_LAUNCHER_CXX") and os.environ.get("RECOMP_LAUNCHER_WINSPARKLE"),
                         "set RECOMP_LAUNCHER_CXX and RECOMP_LAUNCHER_WINSPARKLE")
    def test_the_windows_launcher_compiles_for_each_shape_of_profile(self):
        cxx, sparkle = os.environ["RECOMP_LAUNCHER_CXX"], os.environ["RECOMP_LAUNCHER_WINSPARKLE"]
        channel = ('#define LAUNCHER_FEED "https://example.invalid/appcast.xml"\n#define LAUNCHER_KEY "key"\n'
                   '#define LAUNCHER_SUPPORT_SHA L"0"\n#define LAUNCHER_VERSION_W L"1.0.0"\n'
                   '#define LAUNCHER_BUILD_NUMBER 1\n#define LAUNCHER_BUILD_W L"1"\n'
                   '#define LAUNCHER_RELEASES_W L"https://example.invalid/releases"\n')
        for shape in (example, with_display_option, without_options):
            with self.subTest(shape.__name__), tempfile.TemporaryDirectory() as work:
                Path(work, "game.h").write_bytes(recomp_profile.header(shape()))
                Path(work, "channel.h").write_text(channel, encoding="ascii")
                for name in SOURCES:
                    result = subprocess.run([cxx, "-std=c++20", "-fsyntax-only", "-municode", "-I", work,
                                             "-I", str(ROOT / "windows"), "-I", str(Path(sparkle, "include")), '-DLAUNCHER_RUNTIME_ID=L"0000000000000000"',
                                             str(ROOT / "windows" / name)], capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, name + "\n" + result.stderr[-3000:])


if __name__ == "__main__":
    unittest.main()
