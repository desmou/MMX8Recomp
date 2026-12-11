"""Check the launcher's update channel, the update feed and the keys.ini lines of the newer settings, with synthetic inputs."""
import base64
from pathlib import Path
import sys
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "release")]
import update_tools

SPARKLE = "{http://www.andymatuschak.org/xml-namespaces/sparkle}"


class LauncherUpdates(unittest.TestCase):
    def test_production_and_offline_channels(self):
        key = base64.b64encode(bytes(range(32))).decode()
        self.assertEqual(update_tools.channel(None, ""), "")
        self.assertEqual(update_tools.channel(None, key),
                         "https://github.com/desmou/MMX8Recomp/releases/latest/download/appcast.xml")
        loopback = "http://127.0.0.1:8011/appcast.xml"
        self.assertEqual(update_tools.channel(loopback, key), loopback)
        for url, signing_key in [(loopback, ""), (None, "badkey"), ("", key),
                                 ("http://example.com/appcast.xml", key),
                                 ("https://user:pass@example.com/channel", key),
                                 ("https://example.com:invalid/channel", key)]:
            with self.subTest(url=url), self.assertRaises(ValueError):
                update_tools.channel(url, signing_key)

    def test_official_key_is_an_ed25519_public_key(self):
        key = update_tools.official_key()
        self.assertEqual(len(base64.b64decode(key, validate=True)), 32)

    def test_feed_names_the_release_and_its_notes(self):
        notes = (ROOT / "release/notes-0.3.0.md").read_text(encoding="utf-8")
        signature = base64.b64encode(bytes(64)).decode()
        feed = ET.fromstring(update_tools.appcast("4", "0.3.0", 1234, signature, notes))
        item = feed.find("channel/item")
        self.assertEqual(item.find(SPARKLE + "version").text, "4")
        self.assertEqual(item.find(SPARKLE + "shortVersionString").text, "0.3.0")
        enclosure = item.find("enclosure")
        self.assertEqual(enclosure.get("url"), "https://github.com/desmou/MMX8Recomp/releases/download/v0.3.0/"
                                               "Mega-Man-X8-Recomp-Windows-x64.exe")
        self.assertEqual(enclosure.get("length"), "1234")
        self.assertEqual(enclosure.get(SPARKLE + "edSignature"), signature)
        self.assertEqual(enclosure.get(SPARKLE + "os"), "windows-x64")
        description = item.find("description").text
        self.assertIn("<h3>New in this release</h3>", description)
        self.assertNotIn("Download", description)
        self.assertNotIn("](", description)
        self.assertNotIn("**", description)
        test = ET.fromstring(update_tools.appcast("4", "0.3.0", 1, signature, notes, "http://127.0.0.1:8011/a.exe"))
        self.assertEqual(test.find("channel/item/enclosure").get("url"), "http://127.0.0.1:8011/a.exe")

    def test_release_version_matches_its_notes(self):
        build, version = (ROOT / "release/version.txt").read_text(encoding="ascii").split()
        self.assertTrue(int(build) > 0)
        self.assertTrue((ROOT / f"release/notes-{version}.md").is_file())

    def test_default_keys_describe_the_new_settings(self):
        text = (ROOT / "scripts/keys.ini").read_text(encoding="utf-8")
        lines = {line.split("=")[0].strip().lstrip("# ") for line in text.splitlines() if "=" in line}
        for name in ("vsync", "show_fps", "stick_deadzone", "widescreen"):
            self.assertIn(name, lines)
        self.assertIn("\nstick_deadzone = 0\n", text)


if __name__ == "__main__":
    unittest.main()
