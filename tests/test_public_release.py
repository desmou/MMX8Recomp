"""The game's own parts of the public source: its build inputs and patches, its settings and its RecompLauncher entry,
with synthetic files only. What every game shares is checked by tests/test_shared_launcher.py."""
import json
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "release"))
import package
import recomp_profile

WORKER = ROOT / "scripts/prepare_windows.ps1"


def constant(script, name):
    return re.search(rf"^\${name} = '?([^'\r\n]+)'?$", script, re.M)[1]


def values(name):
    """The values of a setting's choices, in the launchers' order (the settings table)."""
    (setting,) = [s for s in recomp_profile.settings() if s["name"] == name]
    return [c["value"] for c in setting["choices"]]


class AllowList(unittest.TestCase):
    def test_takes_the_build_sources(self):
        for name in ("CMakeLists.txt", "LICENSE", "scripts/port.sh", "scripts/portable.ps1", "runtime/src/system.cpp",
                     "runtime/src/gs/gpu/framegen.inc", "host/ps2run.rc", "cmake/toolchain.cmake", "tests/test_main.cpp"):
            self.assertTrue(package.allowed(name), name)

    def test_refuses_game_data_and_built_files(self):
        for name in ("games/mmx8/disc.iso", "games/mmx8/entries.txt", "generated/mmx8/unit_000.cpp",
                     "build/native-mmx8/ps2run.exe", "third_party/sdl2/SDL2.dll", "runtime/src/dump.bin",
                     "scripts/tool.exe", "host/shot.png", "../LICENSE", "/etc/passwd", ".git/config",
                     "runtime/.cache/x.cpp", "README.md", "docs/disc-boot.md", "assets/icon.ico", "scripts/SLUS_209.60",
                     "runtime/games/x.cpp", "tests/data/card.ps2", "host/movie.pss"):
            self.assertFalse(package.allowed(name), name)


class EmbeddedSource(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = package.approved_source(ROOT)
        cls.build, cls.version = package.release_version(cls.source)
        cls.icon = package.launcher_art(None)[0][0]
        cls.payload, cls.revision = package.support_payload(cls.source, cls.version, cls.icon)

    def test_entry_points_are_addresses(self):
        lines = (ROOT / "scripts/mmx8-entries.txt").read_text(encoding="ascii").split()
        self.assertEqual(len(lines), 93)
        self.assertEqual(lines, sorted(set(lines)))
        for line in lines:
            self.assertRegex(line, r"^[0-9a-f]{6}$")

    def test_widescreen_toggles_are_three_instructions(self):
        # Addresses and the 16:9 instructions only: the game's own code at them comes from the player's disc.
        lines = [line.split("#")[0].split() for line in (ROOT / "scripts/mmx8-widescreen.txt").read_text(encoding="ascii").splitlines()]
        lines = [fields for fields in lines if fields]
        self.assertEqual([fields[0] for fields in lines], ["0010F10C", "0010F110", "0010F118"])
        for address, word, condition in lines:
            self.assertRegex(word, r"^[0-9A-F]{8}$")
            self.assertEqual(condition, "widescreen")
        self.assertIn('--toggles "$here/mmx8-widescreen.txt"', (ROOT / "scripts/build_game.sh").read_text(encoding="utf-8"))

    def test_status_bar_page_reaches_the_game_folder(self):
        lines = [line.split("#")[0].split() for line in (ROOT / "scripts/mmx8-hud.txt").read_text(encoding="ascii").splitlines()]
        self.assertEqual([fields for fields in lines if fields],
                         [["hud_page", "3E00"], ["hud_page", "30E0", "tbw", "2", "psm", "20", "rows", "300", "520"],
                          ["hud_page", "30E0", "tbw", "4", "psm", "19", "rows", "-200", "130", "cols", "-100", "400", "texels", "0", "255", "0", "127"],
                          ["hud_page", "30E0", "tbw", "8", "psm", "19", "rows", "300", "520"],
                          ["hud_page", "30E0", "tbw", "8", "psm", "19", "rows", "0", "130", "texels", "0", "255", "0", "59"]])
        self.assertIn('"$here/mmx8-hud.txt" > "$game/hud.txt"', (ROOT / "scripts/build_game.sh").read_text(encoding="utf-8"))
        gs = (ROOT / package.VENDORED / "runtime/src/gs/gs.cpp").read_text(encoding="utf-8")
        self.assertIn('"/hud.txt"', gs)
        for word in ("hud_page", "tbw", "psm", "rows", "cols", "texels"):
            self.assertIn(f'"{word}"', gs)

    def test_button_icons_reach_the_game_folder(self):
        art = (ROOT / package.VENDORED / "runtime/src/gs/gpu/button_art.inc").read_text(encoding="utf-8")
        drawn = {(int(style), name) for style, name in re.findall(r'\{([0-9]), "([a-z_0-9]+)"', art)}
        icons = [line.split("#")[0].split() for line in (ROOT / "scripts/mmx8-buttons.txt").read_text(encoding="ascii").splitlines()]
        icons = [fields for fields in icons if fields]
        self.assertTrue(icons)
        for word, hash_, button in icons:
            self.assertEqual(word, "icon")
            self.assertRegex(hash_, r"^[0-9a-f]{16}$")
            for style in (2, 3, 4):  # PlayStation, Xbox and Nintendo Switch each have a picture of the button
                self.assertIn((style, button), drawn)
        self.assertEqual(len({fields[1] for fields in icons}), len(icons))
        self.assertIn('"$here/mmx8-buttons.txt" > "$game/buttons.txt"', (ROOT / "scripts/build_game.sh").read_text(encoding="utf-8"))
        self.assertIn("Creative Commons Zero", art)


class Manifest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.profile = json.loads((ROOT / "recomplauncher.json").read_text(encoding="utf-8"))
        cls.worker = WORKER.read_text(encoding="utf-8")

    def test_disc_matches_the_worker(self):
        game, voices = self.profile["inputs"]
        self.assertEqual(game["id"], "game")
        self.assertEqual(game["check"], {"ids": [constant(self.worker, "Serial")], "iso9660": constant(self.worker, "BootName")})
        self.assertEqual(game["dumps"], [{"name": "USA", "size": int(constant(self.worker, "DiscSize")), "crc32": "d2191196"}])
        self.assertEqual(game["formats"], [{"type": "file", "extensions": ["iso"]}])
        self.assertEqual(constant(self.worker, "Serial"), package.SERIAL)
        # The disc of the Japanese voices is an extra one, which setup checks itself.
        self.assertEqual((voices["id"], voices["role"], voices["optional"]), ("voices", "other", True))
        self.assertIn(constant(self.worker, "VoicesSerial"), voices["label"])
        self.assertIn(constant(self.worker, "VoicesName"), voices["label"])

    def test_saves_and_settings(self):
        self.assertEqual(self.profile["saves"], ["{data}/Memory Cards/mmx8.ps2", "{data}/keys.ini"])
        self.assertEqual(package.GAME["memory_card"], "mmx8.ps2")
        # RecompLauncher offers every setting the launchers have.
        self.assertEqual([s["id"] for s in self.profile["settings"]],
                         ["window", "aspect", "scale", "fps", "vsync", "look", "sharp_2d", "texture_pack",
                          "fps_counter", "hdr", "hdr_paper_white", "hdr_peak", "voices", "button_prompts", "stick_deadzone"])
        self.assertEqual({s["id"] for s in self.profile["settings"]}, {s["name"] for s in recomp_profile.settings()})
        # The game has no ultrawide picture: 4:3 or 16:9.
        self.assertFalse(package.GAME["picture"]["ultrawide"])
        self.assertEqual(values("aspect"), ["off", "on"])
        (aspect,) = [s for s in self.profile["settings"] if s["id"] == "aspect"]
        self.assertEqual([c["args"] for c in aspect["choices"]], [[], ["--aspect=4:3"], ["--aspect=16:9"]])

    def test_texture_pack_in_all_three_places(self):
        # The game's one setting of its own: the same name, choices and default in the launcher, RecompLauncher and the quick menu.
        (option,) = package.GAME["options"]
        self.assertEqual((option["name"], option["label"], option["page"], option["default"]), ("texture_pack", "Texture pack", "Graphics", "on"))
        self.assertEqual(option["choices"], [["off", "Off"], ["on", "On"]])
        (setting,) = [s for s in self.profile["settings"] if s["id"] == "texture_pack"]
        self.assertEqual(setting["label"], option["label"])
        self.assertEqual([(c["label"], c["args"]) for c in setting["choices"]],
                         [("In-game setting", []), ("Off", ["--texture-pack=off"]), ("On", ["--texture-pack=on"])])
        host = ROOT / package.VENDORED / "host"
        menu = (host / "quickmenu.cpp").read_text(encoding="utf-8")
        self.assertIn('"Texture pack:  < off >"', menu)
        self.assertIn('"Texture pack:  < on >"', menu)
        self.assertRegex(menu.split("Command Menu::side()")[1], r"Command::texture_pack")
        # The game reads and writes the launcher's line of keys.ini, and takes a file without one as on.
        keymap = (host / "keymap.cpp").read_text(encoding="utf-8")
        self.assertIn('name == "texturepack"', keymap)
        self.assertIn('"texture_pack = "', keymap)
        self.assertIn("std::atomic<bool> texture_pack{true};",
                      (ROOT / package.VENDORED / "runtime/include/ps2/system.hpp").read_text(encoding="utf-8"))
        self.assertIn("# texture_pack = on", (ROOT / "scripts/keys.ini").read_text(encoding="utf-8").splitlines())

    def test_voices_in_all_three_places(self):
        # The same name, choices and default in the launcher, RecompLauncher and the quick menu, which has the languages of voices.txt.
        (own,) = package.GAME["settings"]
        self.assertEqual((own["name"], own["label"], own["page"], own["default"]), ("voices", "Voices", "audio", "english"))
        self.assertEqual([(c["label"], c["value"]) for c in own["choices"]], [("English", "english"), ("Japanese", "japanese")])
        (setting,) = [s for s in self.profile["settings"] if s["id"] == "voices"]
        self.assertEqual([(c["label"], c["args"]) for c in setting["choices"]],
                         [("In-game setting", []), ("English", ["--voices=english"]), ("Japanese", ["--voices=japanese"])])
        lines = [x for x in (ROOT / "scripts/mmx8-voices.txt").read_text(encoding="utf-8").splitlines() if x and x[0] != "#"]
        self.assertEqual(lines, ["voices " + " | ".join(c["label"] for c in own["choices"])])
        self.assertIn('"$here/mmx8-voices.txt" > "$game/voices.txt"', (ROOT / "scripts/build_game.sh").read_text(encoding="utf-8"))
        host = ROOT / package.VENDORED / "host"
        self.assertIn('return "Voices:  < " + v.voices_next', (host / "quickmenu.cpp").read_text(encoding="utf-8"))
        self.assertIn('name == "voices"', (host / "keymap.cpp").read_text(encoding="utf-8"))
        self.assertIn('game_dir / "voices.bin"', (host / "main.cpp").read_text(encoding="utf-8"))
        self.assertIn("# voices = english", (ROOT / "scripts/keys.ini").read_text(encoding="utf-8").splitlines())
        for name in ("scripts/add_voices.py", "scripts/mmx8-voices.txt"):
            self.assertIn(name, package.SCRIPTS)

    def test_setting_words_are_the_games(self):
        keymap = (ROOT / package.VENDORED / "host/keymap.cpp").read_text(encoding="utf-8")
        self.assertEqual(sorted(values("look")),
                         sorted(re.findall(r'"([a-z_]+)"', re.search(r"words\[kLookCount\] = \{([^}]+)\}", keymap)[1])))
        self.assertEqual(values("sharp_2d"),
                         re.findall(r'"([a-z_]+)"', re.search(r"kWords\[\] = \{([^}]+)\}", keymap)[1]))
        # the button prompts words, in the order of the game's setting (0 automatic ... 4 Nintendo Switch)
        self.assertEqual(values("button_prompts"),
                         re.findall(r'"([a-z_]+)"', re.search(r"button_prompts_word\(int prompts\) \{[^{]*\{([^}]+)\}", keymap)[1]))
        # The template the launcher starts keys.ini from only has names the game reads.
        for line in (ROOT / "scripts/keys.ini").read_text(encoding="utf-8").splitlines():
            if line and line[0] != "#":
                name = line.split("=")[0].strip()
                squashed = name.replace("_", "")
                self.assertTrue(f'{{"{name}"' in keymap or f'name == "{squashed}"' in keymap, name)


class LauncherSources(unittest.TestCase):
    def test_names(self):
        files = {"game.h": recomp_profile.header().decode(), "game_linux.h": recomp_profile.linux_header().decode(),
                 "game_settings.h": recomp_profile.settings_header().decode(),
                 "game_commands.h": recomp_profile.commands_header().decode(), WORKER.name: WORKER.read_text(encoding="utf-8")}
        for name, source in files.items():
            for other in ("Command Mission", "MMXCM", "mmxcm", "GXRP08", "CommandMission", "dolphin", "Dolphin"):
                self.assertNotIn(other, source, f"{name}: {other}")
        self.assertIn("scripts/prepare_windows.ps1", package.SCRIPTS)
        self.assertIn("scripts/prepare_linux.sh", package.LINUX_SCRIPTS)

    def test_profile_is_this_games(self):
        profile = package.GAME
        self.assertEqual((profile["app"], profile["serial"], profile["files"], profile["id"]),
                         ("Mega Man X8 Recomp", "SLUS-20960", "Mega-Man-X8-Recomp", "mega-man-x8-recomp"))
        self.assertEqual((profile["game_dir"], profile["build_dir"]), ("games/mmx8", "build/native-mmx8"))
        # The game draws whole 448-line pictures, has no ultrawide picture and one setting of its own.
        self.assertEqual((profile["picture"]["lines"], profile["picture"]["ultrawide"]), (448, False))
        self.assertEqual([o["name"] for o in profile["options"]], ["texture_pack"])

    def test_default_keys_describe_the_newer_settings(self):
        text = (ROOT / "scripts/keys.ini").read_text(encoding="utf-8")
        lines = {line.split("=")[0].strip().lstrip("# ") for line in text.splitlines() if "=" in line}
        for name in ("vsync", "show_fps", "stick_deadzone", "widescreen"):
            self.assertIn(name, lines)
        self.assertIn("\nstick_deadzone = 0\n", text)
        # The first start writes scale and fps over the commented lines of the game's own keys.ini.
        self.assertIn("# scale = 1", text.splitlines())
        self.assertIn("# fps = off", text.splitlines())

    def test_version(self):
        build, version = package.release_version({"release/version.txt": (ROOT / "release/version.txt").read_bytes()})
        self.assertGreaterEqual(build, 1)
        self.assertTrue((ROOT / f"release/notes-{version}.md").is_file())
        self.assertIn(f"v{version}", (ROOT / "README.md").read_text(encoding="utf-8"))
        notices = (ROOT / "THIRD_PARTY.md").read_text(encoding="utf-8")
        self.assertIn(package.LLVM_MINGW[0].split("/")[-2], notices)


if __name__ == "__main__":
    unittest.main()
