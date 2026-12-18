"""The shared launcher as this game ships it: its sources in src/recomp-launcher, the game.h the packager writes from
release/game.json, and the installer and the Linux launcher filled in for this game. Tests read these where they once
read the launcher's files in release/."""
from contextlib import contextmanager
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "release"))
import package  # noqa: E402  (the shared packager with this game's profile)
import recomp_profile  # noqa: E402

SHARED = ROOT / package.LAUNCHER_VENDOR


def source(name):
    return (SHARED / name).read_text(encoding="utf-8")


def header():
    return recomp_profile.header().decode("utf-8")


def windows():
    """LauncherWin.cpp, then the game.h the packager writes beside it."""
    return source("windows/LauncherWin.cpp") + "\n" + header()


def view():
    return source("windows/LauncherView.cpp")


def installer():
    return recomp_profile.render((SHARED / "windows/install_windows.ps1").read_bytes()).decode("utf-8")


def installer_test():
    return recomp_profile.render((SHARED / "tests/windows_install.ps1").read_bytes()).decode("utf-8")


def linux():
    return recomp_profile.render((SHARED / "linux/launcher_linux.sh").read_bytes()).decode("utf-8")


@contextmanager
def in_checkout(name, text):
    """text as a file one folder below the checkout, where release/launcher_linux.sh was, for a script that finds the
    checkout from its own folder; removed afterwards."""
    with tempfile.TemporaryDirectory(dir=ROOT, prefix=".shared-") as folder:
        path = Path(folder) / name
        path.write_bytes(text.encode("utf-8"))
        yield path
