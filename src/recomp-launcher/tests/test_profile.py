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

SOURCES = ("LauncherWin.cpp", "LauncherView.cpp", "WindowsBundle.cpp", "WindowsInstall.cpp", "WindowsUpdates.cpp")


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


def with_other_tabs():
    """The other shape: settings on Gameplay, Graphics, Audio and Accessibility (the last two tabs show only then) and a
    cheat on the page Gameplay opens, none on Controls, a note under Graphics, ultrawide offered, and a mod setup also builds."""
    profile = example()
    profile["picture"]["ultrawide"] = True
    profile["editions"] = [{"id": "hard20", "name": "Hard Mode 2.0", "folder": "Hard Mode", "memory_card": "exq_hard.ps2"}]
    profile["graphics_hint"] = "Soft picture blends each picture with the one before."
    def option(name, label, page):
        return {"name": name, "label": label, "page": page, "default": "on", "choices": [["on", "On"], ["off", "Off"]]}
    profile["options"] = [option("soft_picture", "Soft picture", "Graphics"), option("skip_intro", "Skip intro", "Gameplay"),
                          option("loud_music", "Loud music", "Audio"), option("big_text", "Big text", "Accessibility"),
                          {**option("endless_hearts", "Endless hearts", "Cheats"), "default": "off"}]
    return profile


def with_added_disc():
    """A game that takes its songs from another country's disc: a setting on Audio, and the disc added to the finished build."""
    profile = with_other_tabs()
    del profile["editions"]
    profile["added_disc"] = {"name": "songs", "label": "French songs", "disc": "Exemple Quête (France)", "serial": "SLES-54321",
                             "file": "{region}/{game_dir}/songs.bin", "missing": "French needs your Exemple Quête (France) disc.",
                             "note": "Used when the game next starts."}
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


def playstation():
    """A made-up PlayStation game: its settings in its build's TOML files, its own settings given in full, Home's picture
    and its emblem as shapes, a three-line title with RECOMP inline, CUE or CHD images."""
    colors = {key: "#203040" for key in recomp_profile.OPAQUE}
    colors.update({key: "#80506070" for key in recomp_profile.TRANSLUCENT})
    wide, loads = "@test.wide/wide.enabled", "@test.loads/loads.enabled"
    return {
        "console": "ps1",
        "app": "Example Racer Recomp", "title": "Example Racer", "disc": "Example Racer (Europe)", "region": "Europe",
        "serial": "TEST-00000", "system": "PlayStation", "repository": "example/ExampleRacerRecomp",
        "files": "Example-Racer-Recomp", "id": "example-racer-recomp", "env": "EXR", "short": "exr",
        "names": "ExampleRacerRecomp", "program": "Example_Racer", "disc_cue": "Example Racer (Europe).cue",
        "disc_bin": "Example Racer (Europe).bin",
        "scripts": ["scripts/prepare_windows.ps1", "scripts/build_game.py"],
        "linux_scripts": ["scripts/prepare_linux.sh"],
        "source_bundle": "release/source_bundle.py",
        "picture": {"lines": 240, "ultrawide": False},
        "display_hint": "Widescreen shows more of each track.",
        "graphics_hint": "Steady geometry keeps the corners still.",
        "setup_space": "about 1 GB beyond the disc image, 1 GB more while the game builds,",
        "disc_formats": ["cue", "chd"],
        "build_time": "a few minutes",
        "options": [],
        "settings": [
            {"name": "aspect", "label": "Aspect ratio", "page": "display", "slot": 3, "store": "file", "file": "state",
             "choices": [{"label": "Original (4:3)", "value": "0", "play": "4:3", "sets": [["state", wide, "false"]],
                          "match": [["state", wide, "!true"]]},
                         {"label": "Widescreen (16:9)", "value": "1", "play": "16:9", "sets": [["state", wide, "true"]],
                          "match": [["state", wide, "true"]]}],
             "default": "0"},
            {"name": "shorter_loads", "label": "Shorter loads", "page": "gameplay", "slot": 0, "store": "file", "file": "state",
             "absent": [["state", loads, "true"]],
             "choices": [{"label": "On", "value": "1", "play": "on", "sets": [["state", loads, "true"]],
                          "match": [["state", loads, "true"]]},
                         {"label": "Off", "value": "0", "play": "off", "sets": [["state", loads, "false"]],
                          "match": [["state", loads, "!true"]]}],
             "default": "1"},
        ],
        "art": {
            "title": ["EXAMPLE", "RACER", "TURBO"],
            "recomp": "inline",
            "colors": colors,
            "emblem": {"items": [{"kind": "ellipse", "box": [-20, -20, 40, 40], "color": "#ffe1e9ff"},
                                 {"kind": "line", "points": [[0, 0], [12.5, -3]], "width": 2.4, "color": "#ff0e1634"},
                                 {"kind": "polygon", "points": [[7, -28], [-9, 3], [-1, 3]], "color": "#ffffc838"}]},
            "picture": [
                {"kind": "clip", "box": [345, 19, 630, 474], "items": [
                    {"kind": "gradient", "box": [345, 19, 630, 475], "fill": [345, 19, 630, 474], "from": "#ff141e44",
                     "to": "#ff0b1028", "angle": 35},
                    {"kind": "dots", "x": [345, 975, 28], "y": [25, 300, 28], "size": 1.2, "color": "#be446078"},
                    {"kind": "polygon", "points": [[686, 304], [714, 304], [980, 493], [520, 493]], "color": "#781c2446"},
                    {"kind": "glow", "box": [492, 28, 350, 300], "center": "#78962446", "edge": "#00141e44"},
                    {"kind": "arc", "box": [543, 54, 248, 248], "start": 135, "sweep": 270, "width": 1.25, "color": "#aa4660a0"},
                    {"kind": "emblem", "at": [667, 178, 2.6, 0]}]},
                {"kind": "gradient", "box": [345, 372, 630, 122], "fill": [345, 373, 630, 120], "from": "#000f1734",
                 "to": "#cd0f1734", "angle": 90},
            ],
            "icon": [{"color": "#336699", "points": [[8, 8], [56, 8], [32, 56]]}],
        },
    }


def saturn():
    """A made-up Saturn game on two discs, read while it runs: the one chosen kept in launcher.ini, the other found beside
    it; its own settings kept in the game's settings.ini, one moved there from an earlier launcher's launcher.ini; a table
    of the console's buttons on Controls; CUE or ISO images; Home's picture as shapes."""
    profile = playstation()
    for key in ("disc_cue", "disc_bin", "source_bundle", "graphics_hint", "setup_space"):
        profile.pop(key)
    profile.update({
        "console": "saturn", "app": "Example Diver Recomp", "title": "Example Diver", "disc": "Example Diver (Europe)",
        "system": "Sega Saturn", "repository": "example/ExampleDiverRecomp", "files": "Example-Diver-Recomp",
        "id": "example-diver-recomp", "env": "EXD", "short": "exd", "names": "ExampleDiverRecomp", "program": "exdiver",
        "picture": {"lines": 224, "ultrawide": False},
        "display_hint": "Widescreen keeps each room at 4:3 in the middle.",
        "disc_formats": ["cue", "iso"],
        "build_sources": ["VERSION", "runtime/COMMIT", "games/exdiver/src", "scripts/build_game.py"],
        "carried": {"folders": ["scripts/", "games/", "runtime/", "docs/"], "files": ["VERSION", "README.md", "LICENSE"],
                    "left_out": ["runtime/android/"]},
        "discs": [{"name": "disc1", "label": "Disc 1", "products": ["TEST-00000"], "number": 1},
                  {"name": "disc2", "label": "Disc 2", "products": ["TEST-00000"], "number": 2,
                   "missing": "Disc 2 is not beside disc 1: the game asks for it at the end of disc 1."}],
        "settings": [
            {"name": "smooth", "label": "Smooth motion", "page": "display", "slot": 2, "store": "file", "file": "settings.ini",
             "key": "features.smooth_motion", "moved_from": "smooth_motion", "unchanged": ["--smooth-motion=menu"],
             "choices": [{"label": "Off", "value": "0", "play": "--smooth-motion=off"},
                         {"label": "60 a second", "value": "1", "play": "--smooth-motion=60"},
                         {"label": "120 a second", "value": "2", "play": "--smooth-motion=120"}], "default": "0"},
            {"name": "controller", "label": "Controller", "page": "controls", "slot": 0, "store": "file", "file": "settings.ini",
             "key": "features.analog_pad", "unchanged": ["menu"],
             "choices": [{"label": "Automatic", "value": "0", "play": "automatic"},
                         {"label": "Pad", "value": "1", "play": "pad"}, {"label": "Analog pad", "value": "2", "play": "3d"}],
             "default": "0"},
        ],
        # (four columns, the fourth what each does in the game, closer together than three)
        "controls_table": {"columns": ["CONSOLE", "KEYBOARD", "GAMEPAD", "IN THE GAME"],
                           "rows": [["Directions", "Arrow keys", "D-pad", "Swim"], ["Start", "Enter", "Start", "Pause"],
                                    ["A", "Z", "A", "Dive"], ["Stick", "", "Left stick", "Swim slowly"]],
                           "layout": {"x": [376, 486, 576, 726], "widths": [108, 88, 148, 226], "heading": 124, "first": 154,
                                      "step": 26, "rule": 154}},
    })
    # (the title line by line, RECOMP on the version line; ticks down the sidebar; a lens of two gradients on Home)
    profile["art"]["title"] = ["SATURN RECOMPILATION"]
    profile["art"]["recomp"] = "lines"
    profile["art"]["lines"] = [["EXAMPLE", 27, 68, "heading", "white"], ["DIVER", 25, 100, "title", "action"]]
    profile["art"]["sidebar"] = [{"kind": "line", "points": [[0, y], [15 if (y - 8) % 64 == 0 else 7, y]], "width": 1,
                                  "color": "#504ed4c6"} for y in range(8, 512, 16)]
    profile["art"]["picture"][0]["items"] += [
        {"kind": "round", "box": [550, 68, 236, 236], "from": "#ff78969c", "to": "#ff263a40", "angle": 60},
        {"kind": "round", "box": [578, 96, 180, 180], "from": "#ff166070", "to": "#ff031016", "angle": 75},
        {"kind": "arc", "box": [600, 100, 12, 12], "start": 0, "sweep": 360, "width": 1.4, "color": "#c8c8f4f0"},
        # (a ring turned about its box's centre, and a glow from a point off its centre)
        {"kind": "arc", "box": [480, 152, 376, 88], "start": 180, "sweep": 180, "width": 2, "color": "#9646a0c4", "turn": -16},
        {"kind": "glow", "box": [576, 104, 184, 184], "center": "#ffa8e8fa", "edge": "#ff18468e", "focus": [634, 156]}]
    return profile


class Profile(unittest.TestCase):
    def test_the_examples_are_accepted(self):
        for profile in (example(), with_other_tabs(), with_added_disc(), without_options(), playstation(), saturn()):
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
            "a Display option": changed(lambda p: p["options"].append({**copy.deepcopy(p["options"][0]), "name": "d", "page": "Display"})),
            "four Graphics options": changed(lambda p: p["options"].extend(
                {**copy.deepcopy(p["options"][0]), "name": f"g{n}", "page": "Graphics"} for n in range(4))),
            "graphics hint not text": changed(lambda p: p.update(graphics_hint=["x"])),
            "three Controls options": changed(lambda p: p["options"].append(
                {**copy.deepcopy(p["options"][0]), "name": "third"})),
            "repeated option": changed(lambda p: p["options"].append(copy.deepcopy(p["options"][0]))),
            "choice not on/off": changed(lambda p: p["options"][0].update(choices=[["on", "A"], ["maybe", "B"]])),
            "option page": changed(lambda p: p["options"][0].update(page="Game")),
            "five sizes": changed(lambda p: p["picture"]["sizes"].pop()),
            "icon outside": changed(lambda p: p["art"]["icon"][0].update(points=[[0, 0], [65, 0], [0, 64]])),
            "icon shape of 129 points": changed(lambda p: p["art"]["icon"][0].update(points=[[8 + k % 2, 8 + k * .3] for k in range(129)])),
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
            "no discs": changed(lambda p: p.update(discs=[])),
            "disc without label": changed(lambda p: p.update(discs=[{"name": "game"}])),
            "disc named twice": changed(lambda p: p.update(discs=[{"name": "game", "label": "A"}, {"name": "game", "label": "B"}])),
            "first disc not required": changed(lambda p: p.update(discs=[{"name": "game", "label": "A", "required": False}])),
            "disc number 10": changed(lambda p: p.update(discs=[{"name": "game", "label": "A", "number": 10}])),
            "lower-case product": changed(lambda p: p.update(discs=[{"name": "game", "label": "A", "products": ["t-1234"]}])),
            "disc argument with a quote": changed(lambda p: p.update(discs=[{"name": "game", "label": "A", "play": ['--x="y"']}])),
            "disc variable in lower case": changed(lambda p: p.update(discs=[{"name": "game", "label": "A", "env": "discs"}])),
            "controls table of two columns": changed(lambda p: p.update(controls_table={"columns": ["A", "B"], "rows": [["a", "b"]]})),
            "four columns with no layout": changed(lambda p: p.update(controls_table={"columns": ["A", "B", "C", "D"],
                                                                                     "rows": [["a", "b", "c", "d"]]})),
            "chosen_in_drive for one disc": changed(lambda p: p.update(chosen_in_drive=True)),
            "a heading of the table blank": changed(lambda p: p.update(controls_table={"columns": ["A", "", "C"], "rows": [["a", "b", "c"]]})),
            "a cell with a quote": changed(lambda p: p.update(controls_table={"columns": ["A", "B", "C"], "rows": [["a", '"b"', "c"]]})),
            "a row of the table short": changed(lambda p: p.update(controls_table={"columns": ["A", "B", "C"], "rows": [["a", "b"]]})),
            "table past the frame": changed(lambda p: p.update(controls_table={
                "columns": ["A", "B", "C"], "rows": [["a", "b", "c"]] * 9,
                "layout": {"x": [376, 536, 696], "widths": [150, 150, 250], "heading": 128, "first": 162, "step": 40, "rule": 160}})),
            "edition without a card": changed(lambda p: p.update(editions=[{"id": "x", "name": "X", "folder": "X"}])),
            "edition named retail": changed(lambda p: p.update(editions=[
                {"id": "retail", "name": "X", "folder": "X", "memory_card": "x.ps2"}])),
            "edition sharing the disc's card": changed(lambda p: p.update(editions=[
                {"id": "x", "name": "X", "folder": "X", "memory_card": p["memory_card"]}])),
            "edition in the cards' folder": changed(lambda p: p.update(editions=[
                {"id": "x", "name": "X", "folder": "Memory Cards", "memory_card": "x.ps2"}])),
            "edition in the saves' folder": changed(lambda p: p.update(editions=[
                {"id": "x", "name": "X", "folder": "saves", "memory_card": "x.ps2"}])),
            "edition with a quote": changed(lambda p: p.update(editions=[
                {"id": "x", "name": 'X "2"', "folder": "X", "memory_card": "x.ps2"}])),
            "repeated edition": changed(lambda p: p.update(editions=[
                {"id": "x", "name": "X", "folder": "X", "memory_card": "x.ps2"},
                {"id": "x", "name": "Y", "folder": "Y", "memory_card": "y.ps2"}])),
        }
        for what, change in {
            "no build sources": lambda p: p.pop("build_sources"),
            "nothing carried": lambda p: p.pop("carried"),
            "moved from a key in capitals": lambda p: p["settings"][0].update(moved_from="Smooth"),
            "unchanged with a space": lambda p: p["settings"][0].update(unchanged=["in menu"]),
        }.items():
            profile = saturn()
            change(profile)
            bad["saturn: " + what] = profile
        # (a mod keeps a memory card of its own: only a console whose games keep one has editions)
        bad["saturn: an edition"] = saturn()
        bad["saturn: an edition"]["editions"] = [{"id": "x", "name": "X", "folder": "X", "memory_card": "x.ps2"}]
        for what, change in {
            "no text": lambda p: p["added_disc"].pop("note"),
            "the game's own disc's name": lambda p: p["added_disc"].update(name="game"),
            "a serial without its dash": lambda p: p["added_disc"].update(serial="SLES54321"),
            "a file outside the build": lambda p: p["added_disc"].update(file="{user}/songs.bin"),
            "no setting on Audio": lambda p: p["options"].pop(2),
        }.items():
            profile = with_added_disc()
            change(profile)
            bad["added disc: " + what] = profile
        # (a game that reads its discs while it runs is given them there: its setup adds nothing)
        bad["saturn: an added disc"] = saturn()
        bad["saturn: an added disc"]["added_disc"] = with_added_disc()["added_disc"]
        for what, profile in bad.items():
            with self.subTest(what), self.assertRaises(ValueError):
                recomp_profile.check(profile)

    def test_discs(self):
        """One disc unless the profile lists them; the templates may name only the profile's discs."""
        self.assertEqual(recomp_profile.discs(example()),
                         [{"name": "game", "label": "Example Quest (Europe)", "products": [], "number": 0, "required": True,
                           "setup": [], "play": [], "env": "", "legacy": [], "missing": "", "chosen": "", "env_legacy": []}])
        four = example()
        four["discs"] = [{"name": f"disc{n}", "label": f"Disc {n}", "number": n} for n in range(1, 5)]
        recomp_profile.check(four)
        self.assertEqual([d["required"] for d in recomp_profile.discs(four)], [True, False, False, False])
        header = recomp_profile.commands_header(four).decode()
        self.assertIn('Disc{"disc3", "Disc 3", "", 3, false, disc_setup_2, disc_play_2, "", "", "", "", ""},', header)
        # (the other discs are looked for, and added, as the kinds setup reads, unless the game reads more for them)
        self.assertIn('inline constexpr std::array<std::string_view, 3> other_disc_formats{{"cue", "bin", "iso"}};', header)
        # A console whose discs are read while the game runs: each disc's arguments, the first's and the others'.
        two = saturn()
        header = recomp_profile.commands_header(recomp_profile.check(two)).decode()
        self.assertIn('inline constexpr std::array<std::string_view, 2> disc_setup_1{{"--other-disc", "{path}"}};', header)
        self.assertIn('inline constexpr std::array<std::string_view, 2> disc_play_0{{"--disc", "{path}"}};', header)
        self.assertIn('Row{{"Start", "Enter", "Start", "Pause"}}', header)
        self.assertIn('Row{{"Stick", "", "Left stick", "Swim slowly"}}', header)
        self.assertIn("inline constexpr std::array<int, 4> controls_x{{376, 486, 576, 726}};", header)
        self.assertIn("controls_heading = 124, controls_first = 154, controls_step = 26, controls_rule = 154;", header)
        # (three columns are where they always were, unless the profile says)
        three = saturn()
        three["controls_table"] = {"columns": ["A", "B", "C"], "rows": [["a", "b", "c"]]}
        header = recomp_profile.commands_header(recomp_profile.check(three)).decode()
        self.assertIn("inline constexpr std::array<int, 3> controls_x{{376, 536, 696}};", header)
        self.assertIn("inline constexpr std::array<int, 3> controls_widths{{150, 150, 250}};", header)
        self.assertIn("controls_heading = 128, controls_first = 162, controls_step = 34, controls_rule = 160;", header)
        self.assertIn('inline constexpr std::string_view kept_disc = "";', header)
        # (other discs of more kinds than setup reads, and an earlier launcher's variables for them, cleared as it starts)
        more = saturn()
        more["other_disc_formats"] = ["cue", "bin", "mds", "mdf", "iso"]
        more["discs"][1]["env_legacy"] = ["TEST_OLD_DISC", "TEST_OTHER"]
        checked = recomp_profile.check(more)
        header = recomp_profile.commands_header(checked).decode()
        self.assertIn('other_disc_formats{{"cue", "bin", "mds", "mdf", "iso"}};', header)
        self.assertIn('"TEST_OLD_DISC|TEST_OTHER"},', header)
        self.assertIn('#define GAME_OTHER_DISC_PATTERN_W L" (*.cue, *.bin, *.mds, *.mdf, *.iso)\\0*.cue;*.bin;*.mds;*.mdf;*.iso\\0"',
                      recomp_profile.header(checked).decode())
        self.assertIn('other_disc_patterns = "cue;bin;mds;mdf;iso";', recomp_profile.linux_header(checked).decode())
        for what, change in {"a kind the launcher cannot tell": ["chd"], "twice": ["cue", "cue"], "none": [], "a word": "cue"}.items():
            bad = saturn()
            bad["other_disc_formats"] = change
            with self.subTest(what), self.assertRaises(ValueError):
                recomp_profile.check(bad)
        bad = saturn()
        bad["discs"][1]["env_legacy"] = ["lower_case"]
        with self.assertRaises(ValueError):
            recomp_profile.check(bad)
        bad = example()
        bad["other_disc_formats"] = ["iso"]
        with self.assertRaises(ValueError):
            recomp_profile.check(bad)
        # (of several discs, the player is asked for the first by its label; of one, for the disc)
        self.assertIn('#define GAME_DISC_NOUN "Disc 1"', recomp_profile.linux_header(two).decode())
        self.assertIn('#define GAME_DISC_NOUN_W L"Disc 1"', recomp_profile.header(two).decode())
        self.assertIn('#define GAME_DISC_NOUN "disc"', recomp_profile.linux_header(recomp_profile.check(example())).decode())
        # (an arc's turn and a glow's focus follow their other numbers; a glow without one spreads from its box's centre)
        art = recomp_profile.header(two).decode()
        self.assertIn("{480.0f, 152.0f, 376.0f, 88.0f, 180.0f, 180.0f, 2.0f, -16.0f}", art)
        self.assertIn("{576.0f, 104.0f, 184.0f, 184.0f, 634.0f, 156.0f}", art)
        self.assertIn("{600.0f, 100.0f, 12.0f, 12.0f, 0.0f, 360.0f, 1.4f, 0.0f}", art)
        self.assertIn("{492.0f, 28.0f, 350.0f, 300.0f, 667.0f, 178.0f}", recomp_profile.linux_header(two).decode())
        bad = saturn()
        bad["art"]["picture"][0]["items"][-1]["focus"] = [634]
        with self.assertRaises(ValueError):
            recomp_profile.check(bad)
        settings = recomp_profile.settings_header(two).decode()
        self.assertIn('"features.smooth_motion"', settings)
        # (an earlier launcher's values that are not the game's, written as pairs; only beside moved_from)
        moved = saturn()
        moved["settings"][0]["moved_values"] = {"1": "0", "0": "1"}
        self.assertIn('"smooth_motion", "1=0|0=1", {}}', recomp_profile.settings_header(recomp_profile.check(moved)).decode())
        del moved["settings"][0]["moved_from"]
        with self.assertRaises(ValueError):
            recomp_profile.check(moved)
        self.assertIn('"--smooth-motion=menu", "smooth_motion", "", {}}', settings)
        self.assertEqual([s["name"] for s in recomp_profile.settings(two)],
                         ["window", "window_size", "scaling_mode", "aspect", "vsync", "crt_output", "crt_screen", "rumble",
                          "run_ahead", "touch_controls", "scaling_filter", "smooth", "controller"])
        # (a value taken once from an earlier version's keys: moves, written as a table of core::Move)
        self.assertIn('core::Move{assign_2, "2", assign_3},', settings)
        self.assertIn('"widescreen", "", moves_3},', settings)
        for bad_move in ({"when": [], "value": "1"}, {"when": [["settings.ini", "features.x", "1"]], "value": "9"},
                         {"when": [["nowhere", "x", "1"]], "value": "1"}, {"value": "1"}):
            moving = saturn()
            moving["settings"][0]["moves"] = [bad_move]
            with self.subTest(bad_move), self.assertRaises(ValueError):
                recomp_profile.check(moving)
        self.assertEqual(recomp_profile.template([{"if": "disc:disc2", "then": ["--disc", "{disc:disc2}"]}], four, "t"),
                         ["\x01?disc:disc2", "--disc", "{disc:disc2}", "\x01."])
        for items in (["{disc:disc5}"], [{"if": "!disc:disc5", "then": ["x"]}]):
            with self.subTest(items), self.assertRaises(ValueError):
                recomp_profile.template(items, four, "t")

    def test_the_linux_header_carries_the_profile(self):
        text = recomp_profile.linux_header(example()).decode("utf-8")
        for line in ('#define GAME_APP "Example Quest Recomp"', '#define GAME_ID "example-quest-recomp"', '#define GAME_ENV "EXQ"',
                     'inline constexpr const char* kicker = "EXAMPLE";', 'inline constexpr const char* name = "QUEST";',
                     "inline constexpr bool recomp_small = true;", 'inline constexpr const char* system_upper = "PLAYSTATION 2";',
                     'inline constexpr const char* choose = "Choose disc\\342\\200\\246";', 'inline constexpr const char* disc_patterns = "cue;bin;iso";',
                     'inline constexpr const char* disc_choice = "the CUE + BIN or ISO image of your";',
                     "inline constexpr int picture_lines = 448;", 'inline constexpr const char* disc_arg = "disc.cue|.bin|.iso";',
                     'inline constexpr const char* iso_example = "Example-Quest-Europe.cue";',
                     'inline constexpr const char* aspects = "4:3|16:9";',
                     'inline constexpr const char* quick_menu = "frame rate, scaling filter, aspect ratio, free camera, keys";',
                     "inline constexpr unsigned panel = 0xFF203040u;", "inline constexpr unsigned ring = 0x80506070u;",
                     "    Shape{0xFF112233u, 3, {{32.0f, -8.0f}, {67.0f, 52.0f}, {-3.0f, 52.0f}}},",
                     "    Stroke{0xC0445566u, 1.5f, {{-18.0f, 62.0f}, {82.0f, 62.0f}}},",
                     "inline constexpr float emblem_origin[2] = {32.0f, 32.0f};", "inline constexpr float hero_angle = 75.0f;",
                     "    Placement{665.0f, 217.0f, 4.2f, -4.0f},",
                     "    Backdrop{0xF0292F2Bu, 4, {{345.0f, 282.0f}, {975.0f, 236.0f}, {975.0f, 342.0f}, {345.0f, 342.0f}}},"):
            self.assertIn(line, text)
        self.assertNotIn("COLORREF", text)
        self.assertNotIn("wchar_t", text)
        for line in ('setup_patterns = "cue;bin;iso";', "std::array<Edition, 0> editions{{}};", 'memory_card = "exq.ps2";',
                     'usage_patch = "";'):
            self.assertIn(line, text)
        wide = recomp_profile.linux_header(with_other_tabs()).decode("utf-8")
        self.assertIn('aspects = "4:3|16:9|ultrawide";', wide)
        for line in ('setup_patterns = "cue;bin;iso;xdelta";',
                     'std::array<Edition, 1> editions{{Edition{"hard20", "Hard Mode 2.0", "Hard Mode", "exq_hard.ps2"}}};',
                     "setup <patch.xdelta> [<disc.cue|.bin|.iso>] [--portable] [--no-shortcut]", "(Hard Mode 2.0)"):
            self.assertIn(line, wide)
        self.assertIn('quick_menu = "frame rate, scaling filter, aspect ratio, keys";', wide)
        plain = recomp_profile.linux_header(without_options()).decode("utf-8")
        for line in ('choose = "Choose ISO\\342\\200\\246";', 'disc_patterns = "iso";', 'disc_arg = "disc.iso";',
                     'iso_example = "Example-Quest-Europe.iso";', "recomp_small = false;", "std::array<Backdrop, 0> hero_backdrop{{"):
            self.assertIn(line, plain)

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
        for line in ("std::array<Edition, 0> editions{{}};", "#define GAME_SETUP_PATTERN_W GAME_DISC_PATTERN_W",
                     'inline constexpr const wchar_t* memory_card = L"exq.ps2";'):
            self.assertIn(line, text)
        mod = recomp_profile.header(with_other_tabs()).decode("utf-8")
        for line in ('std::array<Edition, 1> editions{{Edition{"hard20", L"Hard Mode 2.0", L"Hard Mode", L"exq_hard.ps2"}}};',
                     '#define GAME_SETUP_PATTERN_W L" (*.cue, *.bin, *.iso, *.xdelta)\\0*.cue;*.bin;*.iso;*.xdelta\\0"'):
            self.assertIn(line, mod)
        # The PlayStation 2 commands take the edition's folder and card, and a mod's patch, as the launcher runs.
        commands = recomp_profile.commands_header(recomp_profile.check(with_other_tabs())).decode("utf-8")
        for line in ('"\\001?patch", "-Patch", "{patch}", "\\001."', '"\\001?patch", "--patch", "{patch}", "\\001."',
                     '"--quick-dir", "{game_data}"', '"{user}\\\\Memory Cards/{memory_card}"',
                     'keys_file = "{game_data}/keys.ini";'):
            self.assertIn(line, commands)
        plain = recomp_profile.header(without_options()).decode("utf-8")
        for line in ("std::array<Option, 0> options{{", '#define GAME_CHOOSE_W L"Choose ISO…"',
                     '#define GAME_DISC_PATTERN_W L" (*.iso)\\0*.iso\\0"', "inline constexpr bool recomp_small = false;",
                     "inline constexpr float emblem_origin[2] = {0.0f, 0.0f};", "std::array<Backdrop, 0> hero_backdrop{{"):
            self.assertIn(line, plain)


class Cheats(unittest.TestCase):
    """Cheats, the page Gameplay opens: a game's option there, off by default, no more than the page has room for."""

    def with_cheats(self, count, default="off"):
        profile = without_options()
        profile["options"] = [{"name": f"cheat_{n}", "label": f"Cheat {n}", "page": "Cheats", "default": default,
                               "choices": [["off", "Off"], ["on", "On"]]} for n in range(count)]
        return profile

    def test_a_cheat_is_a_setting_on_the_page_gameplay_opens(self):
        profile = recomp_profile.check(self.with_cheats(recomp_profile.OPENED["Cheats"]))
        cheats = [s for s in recomp_profile.settings(profile) if s["page"] == "cheats"]
        self.assertEqual([(s["slot"], s["default"]) for s in cheats], [(n, "off") for n in range(6)])
        table = recomp_profile.settings_header(profile).decode("utf-8")
        self.assertIn(f"core::Page({recomp_profile.PAGE_NUMBERS['cheats']})", table)
        self.assertIn("launcher_view::Page::Cheats", recomp_profile.header(profile).decode("utf-8"))

    def test_a_cheat_is_off_by_default_and_the_page_has_an_end(self):
        for profile in (self.with_cheats(1, "on"), self.with_cheats(recomp_profile.OPENED["Cheats"] + 1)):
            with self.assertRaises(ValueError):
                recomp_profile.check(profile)


class Sources(unittest.TestCase):
    def test_the_settings_guide_names_the_launchers_tabs_in_order_with_their_room(self):
        # docs/SETTINGS.md's tab table, the profile's PAGES and PAGE_NUMBERS, and the pages of core and both windows
        # say the same tabs in the same order
        guide = (ROOT / "docs/SETTINGS.md").read_text(encoding="utf-8")
        table = guide.split("## The tabs", 1)[1].split("\n\n- ", 1)[0]
        rows = [[cell.strip() for cell in line.strip("|").split("|")] for line in table.splitlines() if line.startswith("| ")]
        documented = {row[0]: int(row[-1]) for row in rows[2:]}  # under the heading and its rule
        self.assertEqual(list(documented), list(recomp_profile.PAGES))
        self.assertEqual(documented, recomp_profile.PAGES)
        # (after the tabs comes Build & updates, then the page a tab opens)
        tabs, opened = list(recomp_profile.PAGES), list(recomp_profile.OPENED)
        self.assertEqual(list(recomp_profile.PAGE_NUMBERS), [p.lower() for p in tabs + opened])
        self.assertEqual(list(recomp_profile.PAGE_NUMBERS.values()),
                         [*range(1, len(tabs) + 1), *range(len(tabs) + 2, len(tabs) + 2 + len(opened))])
        self.assertIn(f"for {recomp_profile.OPENED['Cheats']} (`OPENED` in", guide)
        self.assertEqual(set(recomp_profile.PAGE_ROWS), set(recomp_profile.PAGE_NUMBERS))
        for path, pattern, ends in (("windows/LauncherView.h", r"enum class Page \{([^}]*)\}", ["Build", *opened, "All"]),
                                    ("linux/LinuxView.h", r"enum class Page \{([^}]*)\}", ["Build", *opened]),
                                    ("core/settings.h", r"enum Page : int \{([^}]*)\}", ["Build", *opened])):
            enum = re.search(pattern, (ROOT / path).read_text(encoding="utf-8")).group(1)
            self.assertEqual([p.strip() for p in enum.split(",")], ["Home", *recomp_profile.PAGES, *ends], path)

    def test_no_game_is_written_into_the_shared_sources(self):
        names = re.compile(r"Mega ?Man|MMX|Galerians|\bContra\b|Command Mission|S[LC][UEP][SMD][-_]\d{3}|mmx\d|\bga\b|\bcss\b",
                           re.IGNORECASE)
        shared = [ROOT / "windows", ROOT / "linux", ROOT / "core", ROOT / "consoles", ROOT / "tests" / "core", ROOT / "tests" / "windows"]
        for path in ([p for folder in shared for p in sorted(folder.iterdir()) if p.is_file()] + sorted((ROOT / "tools").glob("*.py"))
                     + sorted((ROOT / "docs").glob("*.md"))):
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
        for shape in (example, with_other_tabs, with_added_disc, without_options, playstation, saturn):
            with self.subTest(shape.__name__), tempfile.TemporaryDirectory() as work:
                Path(work, "game.h").write_bytes(recomp_profile.header(shape()))
                Path(work, "game_settings.h").write_bytes(recomp_profile.settings_header(recomp_profile.check(shape())))
                Path(work, "game_commands.h").write_bytes(recomp_profile.commands_header(recomp_profile.check(shape())))
                Path(work, "channel.h").write_text(channel, encoding="ascii")
                for name in SOURCES:
                    result = subprocess.run([cxx, "-std=c++20", "-fsyntax-only", "-municode", "-Wall", "-Wextra", "-I", work,
                                             "-I", str(ROOT / "core"),
                                             "-I", str(ROOT / "windows"), "-I", str(Path(sparkle, "include")), '-DLAUNCHER_RUNTIME_ID=L"0000000000000000"',
                                             str(ROOT / "windows" / name)], capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, name + "\n" + result.stderr[-3000:])


if __name__ == "__main__":
    unittest.main()
