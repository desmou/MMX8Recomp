#!/usr/bin/env python3
"""Check every reachable commit in a full public Git clone against its release manifest."""
from functools import lru_cache
from pathlib import Path
import subprocess
import sys

from package import MANIFEST, MODES, manifest_entries, sha


def check_history(root):
    def git(*args):
        return subprocess.check_output(["git", "-C", root, *args])

    if git("rev-parse", "--is-shallow-repository").strip() != b"false":
        raise ValueError("Fetch full history before checking a public repository")

    @lru_cache(maxsize=None)
    def text_digest(oid):
        data = git("cat-file", "blob", oid)
        data.decode("utf-8")
        if b"\x00" in data:
            raise ValueError("Binary file in public history")
        return sha(data)

    # Save work across commits that differ only in a few files.
    commits = git("rev-list", "--all", "--format=%T", "--no-commit-header").decode().splitlines()
    if not commits:
        raise ValueError("Create the initial public source commit first")
    for tree_id in dict.fromkeys(commits):
        tree = {}
        for item in git("ls-tree", "-rz", tree_id).split(b"\0"):
            if not item:
                continue
            meta, name = item.split(b"\t", 1)
            mode, kind, oid = meta.decode().split()
            if kind != "blob" or mode not in MODES:
                raise ValueError(f"Unexpected object in public tree {tree_id}: {name!r}")
            tree[name.decode()] = oid
        if MANIFEST not in tree:
            raise ValueError(f"Missing public manifest in tree {tree_id}")
        expected = manifest_entries(git("cat-file", "blob", tree[MANIFEST]))
        names = set(expected) | {MANIFEST}
        if names != tree.keys():
            raise ValueError(f"Unexpected paths in public tree {tree_id}: {sorted(names ^ tree.keys())}")
        for name, digest in expected.items():
            if text_digest(tree[name]) != digest:
                raise ValueError(f"Unreviewed contents in public tree {tree_id}: {name}")
    return len(commits)


if __name__ == "__main__":
    try:
        number = check_history(Path(__file__).resolve().parents[1])
        print(f"Verified all {number} reachable public commits")
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(f"history: {exc}")
