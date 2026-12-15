"""Take a tagged version of the translator and runtime into src/ps2-native-recomp.

  python scripts/update_runtime.py <clone of desmou/ps2-native-recomp> <tag>

The copy in src/ps2-native-recomp is never edited here: fix the runtime in desmou/ps2-native-recomp, tag it
(desmou-<upstream date>.<n>, see its FORK.md) and take the tag with this script. It replaces the folder with the tag's
files the player's build needs (release/package.py's rule, the same one the packager ships by), and writes
src/ps2-native-recomp.txt: the tag, its commit and a SHA-256 for each file, which tests/test_runtime_copy.py
checks the folder against. Run release/package.py --write-manifest afterwards."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
COPY = ROOT / "src/ps2-native-recomp"
RECORD = ROOT / "src/ps2-native-recomp.txt"
REPOSITORY = "https://github.com/desmou/ps2-native-recomp"
sys.path.insert(0, str(ROOT / "release"))
import package  # noqa: E402  (release/package.py: which files of the runtime the player's build needs)


def wanted(path):
    return package.allowed(path)


def digest(data):
    """SHA-256 of a file as the record holds it: line ends counted as LF, as a checkout of either repository may write CRLF."""
    return hashlib.sha256(data.replace(b"\r\n", b"\n")).hexdigest()


def read_record(path=RECORD):
    """(fields, {path: sha256}) of src/ps2-native-recomp.txt"""
    fields, files = {}, {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        key, _, value = line.partition(" ")
        if len(key) == 64 and value.startswith(" "):
            files[value[1:]] = key
        else:
            fields[key] = value
    return fields, files


def on_disk(folder=COPY):
    """{path: sha256} of the files in the copy (Python's caches left out)"""
    found = {}
    for path in sorted(folder.rglob("*")):
        rel = path.relative_to(folder).as_posix()
        if path.is_file() and "__pycache__" not in path.parts and path.suffix != ".pyc":
            found[rel] = digest(path.read_bytes())
    return found


def main(clone, tag):
    def git(*args, data=None):
        return subprocess.run(["git", "-C", str(clone), *args], input=data, capture_output=True, check=True).stdout

    if not tag.startswith("desmou-"):
        sys.exit(f"{tag}: take a tagged version of the fork (desmou-<upstream date>.<n>)")
    try:
        commit = git("rev-parse", "--verify", f"refs/tags/{tag}^{{commit}}").decode().strip()
    except subprocess.CalledProcessError:
        sys.exit(f"{clone} has no tag {tag}: fetch the fork's tags first (git fetch origin --tags)")
    entries = []
    for record in git("ls-tree", "-r", "-z", "--full-tree", commit).split(b"\0"):
        if not record:
            continue
        meta, name = record.split(b"\t", 1)
        mode, kind, oid = meta.decode().split()
        name = name.decode("utf-8")
        if kind != "blob" or mode not in ("100644", "100755"):
            sys.exit(f"{tag}: {name} is not a regular file")
        if wanted(name):
            entries.append((name, mode, oid))
    blobs = git("cat-file", "--batch", data="".join(oid + "\n" for _, _, oid in entries).encode())
    contents, at = {}, 0
    for name, _, oid in entries:
        header_end = blobs.index(b"\n", at)
        size = int(blobs[at:header_end].split()[2])
        contents[name] = blobs[header_end + 1:header_end + 1 + size]
        at = header_end + 1 + size + 1

    if COPY.exists():
        shutil.rmtree(COPY)
    for name, data in contents.items():
        target = COPY / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data.replace(b"\r\n", b"\n"))  # this repository's text is LF (.gitattributes; the packager checks it)
    executable = [f"src/ps2-native-recomp/{name}" for name, mode, _ in entries if mode == "100755"]
    if executable and (ROOT / ".git").exists():  # Windows keeps no executable bit on disk: set it in the index
        subprocess.run(["git", "-C", str(ROOT), "add", "--", *executable], check=True)
        subprocess.run(["git", "-C", str(ROOT), "update-index", "--chmod=+x", "--", *executable], check=True)

    lines = [
        "# src/ps2-native-recomp is this tagged version of the fork, taken whole by scripts/update_runtime.py and not edited",
        "# here: fix the runtime in the fork, tag it, and take the new tag. tests/test_runtime_copy.py checks the folder.",
        f"repository {REPOSITORY}",
        f"tag {tag}",
        f"commit {commit}",
        "",
    ] + [f"{digest(contents[name])}  {name}" for name in sorted(contents)]
    RECORD.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"src/ps2-native-recomp is now {tag} ({commit[:12]}): {len(contents)} files")
    print("Next: python release/package.py --write-manifest, then the unit tests.")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(Path(sys.argv[1]).resolve(), sys.argv[2])
