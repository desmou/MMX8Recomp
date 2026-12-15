"""src/ps2-native-recomp is a tagged version of desmou/ps2-native-recomp, taken whole by scripts/update_runtime.py: no file of
it is changed, added or removed here. A fix to the runtime goes into the fork and comes back as a new tag."""
import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("update_runtime", ROOT / "scripts/update_runtime.py")
update_runtime = importlib.util.module_from_spec(spec)
spec.loader.exec_module(update_runtime)


class RuntimeCopy(unittest.TestCase):
    def test_record_names_a_tag(self):
        fields, files = update_runtime.read_record()
        self.assertEqual(fields.get("repository"), update_runtime.REPOSITORY)
        self.assertRegex(fields.get("tag", ""), r"^desmou-\d{4}\.\d{2}\.\d{2}\.\d+$")
        self.assertRegex(fields.get("commit", ""), r"^[0-9a-f]{40}$")
        self.assertGreater(len(files), 200)

    def test_copy_is_the_tagged_version(self):
        fields, recorded = update_runtime.read_record()
        found = update_runtime.on_disk()
        changed = sorted(p for p in recorded.keys() & found.keys() if recorded[p] != found[p])
        added = sorted(found.keys() - recorded.keys())
        removed = sorted(recorded.keys() - found.keys())
        problems = [f"changed: {p}" for p in changed] + [f"added: {p}" for p in added] + [f"removed: {p}" for p in removed]
        self.assertFalse(problems, f"src/ps2-native-recomp is no longer {fields.get('tag')}; make the change in "
                                   f"desmou/ps2-native-recomp, tag it and take it with scripts/update_runtime.py:\n  "
                                   + "\n  ".join(problems[:20]))

    def test_left_out_files(self):
        for path in ("README.md", "FORK.md", "app/app.ps1", "tests/disc_boot.py", "web/shell.html", "assets/icon.ico"):
            self.assertFalse(update_runtime.wanted(path), path)
        for path in ("LICENSE", "CMakeLists.txt", "runtime/src/gs/gs.cpp", "tests/stick_map.cpp", "scripts/port.sh"):
            self.assertTrue(update_runtime.wanted(path), path)


if __name__ == "__main__":
    unittest.main()
