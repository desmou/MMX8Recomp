"""Release-boundary regressions, using entirely synthetic files, and checks of the committed public source."""
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "release"))
sys.path.insert(0, str(ROOT / "tests"))
import package
from check_history import check_history
import shared_launcher_files as shared

WORKER = ROOT / "scripts/prepare_windows.ps1"


def constant(script, name):
    return re.search(rf"^\${name} = '?([^'\r\n]+)'?$", script, re.M)[1]


def words(source, name):
    return re.findall(r'"([a-z_0-9]+)"', re.search(rf"{name}\[\] = \{{([^}}]+)\}}", source)[1])


class ReleaseBoundary(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name).resolve()
        (self.root / "release").mkdir()
        self.code = b"print('fixture')\n"
        (self.root / "main.py").write_bytes(self.code)
        self.listing = self.root / package.MANIFEST
        self.pin("main.py", self.code)

    def pin(self, name, data):
        line = f"{hashlib.sha256(data).hexdigest()}  {name}\n"
        self.listing.write_bytes(line.encode("ascii"))

    def git(self, *args):
        subprocess.run(["git", "-C", self.root, *args], check=True, capture_output=True)

    def test_private_files_never_enter_archive(self):
        for name in ("own-disc.iso", "ps2run", "secret.cpp", "card.ps2"):
            (self.root / name).write_text("synthetic private data")
        source = package.approved_source(self.root)
        archive = self.root / "candidate.zip"
        package.write_archive(archive, "Source", source)
        with zipfile.ZipFile(archive) as result:
            self.assertEqual(set(result.namelist()), {"Source/main.py", "Source/" + package.MANIFEST})
            self.assertEqual(result.read("Source/main.py"), self.code)

    def test_changed_data_disguised_binary_and_links_fail(self):
        path = self.root / "main.py"
        path.write_text("changed")
        with self.assertRaisesRegex(ValueError, "digest"):
            package.approved_source(self.root)
        data = b"fake\0payload"
        path.write_bytes(data)
        self.pin("main.py", data)
        with self.assertRaisesRegex(ValueError, "Binary"):
            package.approved_source(self.root)
        path.rename(self.root / "original")
        try:
            path.symlink_to("original")
        except OSError as exc:
            if getattr(exc, "winerror", None) == 1314:
                return  # Windows can reserve symbolic links for Developer Mode.
            raise
        with self.assertRaisesRegex(ValueError, "regular"):
            package.approved_source(self.root)

    def test_private_names_and_traversal_fail(self):
        for name in ("secret.iso", "assets.dat", "../main.py", "build/a.cpp", ".git/config.py",
                     "src/ps2-native-recomp/games/mmx8/entries.txt", "src/ps2-native-recomp/generated/a.cpp",
                     "src/other/a.cpp", "release//main.py"):
            self.pin(name, b"fixture")
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "Disallowed"):
                package.approved_source(self.root)

    def test_git_reads_only_named_blobs_at_one_commit(self):
        self.git("init", "-q")
        self.git("add", "main.py", package.MANIFEST)
        self.git("-c", "user.name=Fixture", "-c", "user.email=fixture@localhost",
                 "commit", "-qm", "fixture")
        (self.root / "main.py").write_text("uncommitted changes")
        (self.root / "secret.iso").write_text("synthetic private file")
        self.git("add", "main.py", "secret.iso")
        source = package.approved_source(self.root)
        self.assertEqual(source, {"main.py": self.code, package.MANIFEST: self.listing.read_bytes()})

    def test_history_finds_a_deleted_file_on_another_branch(self):
        self.git("init", "-qb", "main")
        self.git("config", "user.name", "Fixture")
        self.git("config", "user.email", "fixture@localhost")
        self.git("add", "main.py", package.MANIFEST)
        self.git("commit", "-qm", "reviewed source")
        self.assertEqual(check_history(self.root), 1)
        self.git("checkout", "-qb", "other")
        extra = self.root / "fake-disc.iso"
        extra.write_text("synthetic fixture")
        self.git("add", extra.name)
        self.git("commit", "-qm", "fixture extra")
        self.git("rm", extra.name)
        self.git("commit", "-qm", "remove extra")
        self.git("checkout", "-q", "main")
        with self.assertRaisesRegex(ValueError, "fake-disc.iso"):
            check_history(self.root)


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

    def test_only_text_and_the_icon(self):
        icon = f"Source/{package.TRANSLATOR}/assets/icon.ico"
        self.assertEqual(self.payload[icon], self.icon)
        for name, data in self.payload.items():
            parts = Path(name).parts
            self.assertIn(parts[0], ("Source", "Notices"), name)
            self.assertFalse(package.PRIVATE_PARTS.intersection(parts), name)
            self.assertLess(len(data), 2_000_000, name)
            if name == icon:
                continue
            self.assertNotIn(Path(name).suffix.lower(), package.PRIVATE_SUFFIXES, name)
            self.assertNotIn(b"\0", data, name)
            self.assertNotIn(b"\r\n", data, name)
            data.decode("utf-8")
        self.assertLess(sum(map(len, self.payload.values())), 12_000_000)

    def test_has_what_setup_runs(self):
        for name in ("LLVM.txt", "MinGW-runtime.txt", "Winpthreads.txt"):
            self.assertIn("Notices/" + name, self.payload)
        for name in ("scripts/prepare_windows.ps1", "scripts/build_game.sh", "scripts/mmx8-entries.txt",
                     "scripts/mmx8-widescreen.txt", "scripts/mmx8-hud.txt", "scripts/keys.ini",
                     "ps2-native-recomp/scripts/port.sh", "ps2-native-recomp/scripts/setup.sh",
                     "ps2-native-recomp/scripts/portable.ps1", "ps2-native-recomp/CMakeLists.txt",
                     "ps2-native-recomp/LICENSE", "LICENSE", "README.md", "THIRD_PARTY.md",
                     f"release/notes-{self.version}.md"):
            self.assertIn("Source/" + name, self.payload)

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

    def test_documents_do_not_rename_the_build_folder(self):
        runtime = package.runtime_files(self.source, self.icon)
        self.assertEqual(package.runtime_revision(runtime), self.revision)
        self.assertFalse([name for name in runtime if name.endswith(".md")])
        changed = dict(runtime, **{"scripts/build_game.sh": runtime["scripts/build_game.sh"] + b"\n"})
        self.assertNotEqual(package.runtime_revision(changed), self.revision)

    def test_manifest_names_this_runtime(self):
        package.check_profile(json.loads(self.source["recomplauncher.json"]), self.revision)

    def test_every_vendored_file_is_build_source(self):
        # src/ps2-native-recomp.txt records which tagged version of the fork the folder is (scripts/update_runtime.py), and
        # src/recomp-launcher.txt which version of the shared launcher (scripts/update_launcher.py).
        records = (package.VENDORED + ".txt", package.LAUNCHER_VENDOR + ".txt")
        vendored = [name for name in self.source if name.startswith("src/") and name not in records]
        self.assertGreater(len(vendored), 250)
        for name in vendored:
            if name.startswith(package.LAUNCHER_VENDOR + "/"):
                self.assertTrue(package.launcher_allowed(name[len(package.LAUNCHER_VENDOR) + 1:]), name)
            else:
                self.assertTrue(name.startswith(package.VENDORED + "/") and package.allowed(name[len(package.VENDORED) + 1:]), name)


class Manifest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.profile = json.loads((ROOT / "recomplauncher.json").read_text(encoding="utf-8"))
        cls.launcher = shared.windows()
        cls.worker = WORKER.read_text(encoding="utf-8")

    def test_disc_matches_the_worker(self):
        (game,) = self.profile["inputs"]
        self.assertEqual(game["id"], "game")
        self.assertEqual(game["check"], {"ids": [constant(self.worker, "Serial")], "iso9660": constant(self.worker, "BootName")})
        self.assertEqual(game["dumps"], [{"name": "USA", "size": int(constant(self.worker, "DiscSize")), "crc32": "d2191196"}])
        self.assertEqual(game["formats"], [{"type": "file", "extensions": ["iso"]}])
        self.assertEqual(constant(self.worker, "Serial"), package.SERIAL)

    def test_commands(self):
        self.assertEqual(self.profile["format"], 1)
        # RecompLauncher runs the first program made for the player's system: the EXE on Windows, the script on Linux.
        self.assertEqual(self.profile["start"], {"program": [package.WINDOWS_EXE, package.LINUX_LAUNCHER], "args": ["--play"]})
        prepare = self.profile["prepare"]
        self.assertEqual(prepare["program"], [package.WINDOWS_EXE, package.LINUX_LAUNCHER])
        self.assertEqual(prepare["args"], ["--prepare-content", "--game={input:game}"])
        self.assertIs(prepare["keeps_copy"], True)
        for path in prepare["done"]:
            self.assertRegex(path, r"^\{data\}/Installations/[0-9a-f]{16}/SLUS-20960/")
        # One list serves both systems, so it names only what both launchers' ready() look for.
        self.assertEqual([path.split("/SLUS-20960/")[1] for path in prepare["done"]], ["ready", "games/mmx8/disc.iso"])
        linux = shared.linux()
        for name in ("ready", "games/mmx8/disc.iso"):
            self.assertIn(name, re.search(r"^ready\(\) \{.*\}$", linux, re.M)[0])
        self.assertIn('#define GAME_GAME_DIR_W L"games/mmx8"', self.launcher)
        self.assertIn('disc_image = GAME_GAME_DIR_W L"/disc.iso";', self.launcher)
        self.assertIn('region / L"ready"', self.launcher)
        # The Linux launcher answers RecompLauncher's commands, with the data folder RecompLauncher gives it.
        for text in ("--prepare-content) managed_prepare", "--play) play", "RECOMPLAUNCHER_DATA", "--game=*)"):
            self.assertIn(text, linux)

    def test_folders_are_the_launchers(self):
        self.assertEqual(self.profile["folders"], {"game": [{"path": "{data}/Installations"}],
                                                   "saves": [{"path": "{data}/Memory Cards"}],
                                                   "logs": [{"path": "{data}/logs"}]})
        self.assertEqual(self.profile["saves"], ["{data}/Memory Cards/mmx8.ps2", "{data}/keys.ini"])
        for text in ('(user / L"Memory Cards/" GAME_MEMORY_CARD_W)', '#define GAME_MEMORY_CARD_W L"mmx8.ps2"', 'L"keys.ini"',
                     'data / L"logs"', 'data / L"Installations"'):
            self.assertIn(text, self.launcher)

    def test_every_setting_is_an_option_the_launcher_reads(self):
        accepted = {"--windowed", "--fullscreen", "--fps=off", "--fps=120", "--fps=180", "--fps=240"}
        accepted |= {f"--scale={n}" for n in range(1, 7)}
        accepted |= {"--look=" + word for word in words(self.launcher, "look_words")}
        accepted |= {"--sharp-2d=" + word for word in words(self.launcher, "sharp_words")}
        accepted |= {"--aspect=4:3", "--aspect=16:9"}
        accepted |= {"--vsync=" + word for word in words(self.launcher, "sync_words")}
        accepted |= {"--fps-counter=" + word for word in words(self.launcher, "counter_words")}
        zones = re.search(r"const int zones\[\] = \{([0-9, ]+)\};", self.launcher).group(1)
        accepted |= {"--stick-deadzone=" + zone.strip() for zone in zones.split(",")}
        accepted |= {"--hdr=off", "--hdr=on"}
        for name, option, zero in (("papers", "--hdr-paper-white=", "windows"), ("peaks", "--hdr-peak=", "off")):
            values = re.search(r"const int " + name + r"\[\] = \{([0-9, ]+)\};", self.launcher).group(1)
            accepted |= {option + (n.strip() if n.strip() != "0" else zero) for n in values.split(",")}
        accepted |= {"--button-prompts=" + word for word in words(self.launcher, "prompt_words")}
        for option in ("--aspect=4:3", "--aspect=16:9", "--hdr=off", "--hdr=on"):
            self.assertIn(f'L"{option}"', self.launcher)
        # The game has no settings of its own (release/game.json), and no ultrawide picture.
        self.assertEqual(package.GAME["options"], [])
        self.assertFalse(package.GAME["picture"]["ultrawide"])
        seen = set()
        for setting in self.profile["settings"]:
            self.assertEqual(setting["in"], "args")
            self.assertEqual(setting["choices"][0]["args"], [], setting["id"])
            for choice in setting["choices"]:
                self.assertLessEqual(set(choice["args"]), accepted, choice["label"])
                seen.update(choice["args"])
        self.assertEqual(seen, accepted)
        for option in ("--windowed", "--fullscreen", "--scale=", "--fps=", "--look=", "--sharp-2d=", "--vsync=",
                       "--fps-counter=", "--stick-deadzone=", "--hdr-paper-white=", "--hdr-peak=", "--button-prompts="):
            self.assertIn(f'L"{option}', self.launcher)

    def test_setting_words_are_the_games(self):
        keymap = (ROOT / package.VENDORED / "host/keymap.cpp").read_text(encoding="utf-8")
        self.assertEqual(words(self.launcher, "look_words"),
                         re.findall(r'"([a-z_]+)"', re.search(r"words\[kLookCount\] = \{([^}]+)\}", keymap)[1]))
        self.assertEqual(words(self.launcher, "sharp_words"),
                         re.findall(r'"([a-z_]+)"', re.search(r"kWords\[\] = \{([^}]+)\}", keymap)[1]))
        # the button prompts words, in the order of the game's setting (0 automatic ... 4 Nintendo Switch)
        self.assertEqual(words(self.launcher, "prompt_words"),
                         re.findall(r'"([a-z_]+)"', re.search(r"button_prompts_word\(int prompts\) \{[^{]*\{([^}]+)\}", keymap)[1]))
        # The template the launcher starts keys.ini from only has names the game reads.
        for line in (ROOT / "scripts/keys.ini").read_text(encoding="utf-8").splitlines():
            if line and line[0] != "#":
                name = line.split("=")[0].strip()
                squashed = name.replace("_", "")
                self.assertTrue(f'{{"{name}"' in keymap or f'name == "{squashed}"' in keymap, name)


class LauncherSources(unittest.TestCase):
    def test_names(self):
        files = {name: shared.source("windows/" + name) for name in package.LAUNCHER}
        files.update({"game.h": shared.header(), "the installer": shared.installer(), "the Linux launcher": shared.linux(),
                      WORKER.name: WORKER.read_text(encoding="utf-8")})
        for name, source in files.items():
            for other in ("Command Mission", "MMXCM", "mmxcm", "GXRP08", "CommandMission", "dolphin", "Dolphin"):
                self.assertNotIn(other, source, f"{name}: {other}")
        installer = shared.installer()
        self.assertIn(r"Source\scripts\prepare_windows.ps1", installer)
        self.assertIn("scripts/prepare_windows.ps1", package.SCRIPTS)

    def test_version(self):
        build, version = package.release_version({"release/version.txt": (ROOT / "release/version.txt").read_bytes()})
        self.assertGreaterEqual(build, 1)
        self.assertTrue((ROOT / f"release/notes-{version}.md").is_file())
        self.assertIn(f"v{version}", (ROOT / "README.md").read_text(encoding="utf-8"))
        notices = (ROOT / "THIRD_PARTY.md").read_text(encoding="utf-8")
        self.assertIn(package.LLVM_MINGW[0].split("/")[-2], notices)


if __name__ == "__main__":
    unittest.main()
