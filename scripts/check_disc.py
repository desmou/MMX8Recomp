#!/usr/bin/env python3
"""Checks that a disc image is Mega Man X8 (USA) with its retail game program, as scripts/prepare_windows.ps1 does.

    check_disc.py <image.iso>

Exit code 0: the disc is right (a note about an unusual size may be printed). Exit code 3: the file is the wrong disc, and
the reason is printed on stderr. Exit code 1: the file could not be read at all.
"""
import hashlib
import re
import struct
import sys

SERIAL = "SLUS-20960"
BOOT_NAME = "SLUS_209.60"
BOOT_SIZE = 5309232
BOOT_SHA256 = "0bf085c5c56b3a009f01f1e34d4a612c7a1b9fc05b7cbb88c5ad0e93cf90f382"
DISC_SIZE = 2447998976
SECTOR = 2048

NOT_ISO = "This file is not a PlayStation 2 disc image in .iso form. Convert a CHD or CSO copy of your disc to ISO first."
MODIFIED = (f"The game program on this disc differs from the USA retail disc ({SERIAL}). "
            "Use an unmodified image made from your own disc.")


class WrongDisc(Exception):
    pass


def read(stream, offset, count):
    stream.seek(offset)
    data = stream.read(count)
    if len(data) != count:
        raise WrongDisc("The disc image ends early. Make a complete image of your disc.")
    return data


def root_files(stream, size):
    """The files in the top folder of an ISO 9660 image: name -> (sector, size)."""
    if size < 20 * SECTOR:
        raise WrongDisc(NOT_ISO)
    volume = read(stream, 16 * SECTOR, SECTOR)
    if volume[0] != 1 or volume[1:6] != b"CD001":
        raise WrongDisc(NOT_ISO)
    root_sector, = struct.unpack_from("<I", volume, 158)
    root_bytes, = struct.unpack_from("<I", volume, 166)
    if root_bytes == 0 or root_bytes > 1 << 20:
        raise WrongDisc(NOT_ISO)
    folder = read(stream, root_sector * SECTOR, root_bytes)
    files = {}
    at = 0
    while at < len(folder):
        length = folder[at]
        if length == 0:  # records never cross a sector
            at = (at // SECTOR + 1) * SECTOR
            continue
        if at + 33 + folder[at + 32] > len(folder):
            break
        if not folder[at + 25] & 2:
            name = folder[at + 33:at + 33 + folder[at + 32]].decode("ascii", "replace").upper().split(";")[0]
            files[name] = struct.unpack_from("<I", folder, at + 2)[0], struct.unpack_from("<I", folder, at + 10)[0]
        at += length
    return files


def check(path):
    """Raises WrongDisc with the player's reason; returns a note, or an empty string, when the disc is right."""
    with open(path, "rb") as stream:
        stream.seek(0, 2)
        size = stream.tell()
        files = root_files(stream, size)
        if "SYSTEM.CNF" not in files or files["SYSTEM.CNF"][1] > 4096:
            raise WrongDisc("This image has no SYSTEM.CNF, so it is not a PlayStation 2 game disc.")
        config = read(stream, files["SYSTEM.CNF"][0] * SECTOR, files["SYSTEM.CNF"][1]).decode("ascii", "replace")
        match = re.search(r"^\s*BOOT2\s*=\s*cdrom0:\\+([^;\s]+)", config, re.IGNORECASE | re.MULTILINE)
        boot = match[1].upper() if match else ""
        if boot != BOOT_NAME:
            raise WrongDisc(f"This disc is {boot or 'another disc'}. Select your Mega Man X8 (USA) disc, {SERIAL}.")
        if BOOT_NAME not in files or files[BOOT_NAME][1] != BOOT_SIZE:
            raise WrongDisc(MODIFIED)
        if hashlib.sha256(read(stream, files[BOOT_NAME][0] * SECTOR, BOOT_SIZE)).hexdigest() != BOOT_SHA256:
            raise WrongDisc(MODIFIED)
    if size != DISC_SIZE:
        return (f"Note: this image is {size} bytes; the known good copy of the disc is {DISC_SIZE}. "
                "The game program matches, so setup goes on.")
    return ""


def main(argv):
    if len(argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    try:
        note = check(argv[1])
    except WrongDisc as exc:
        print(exc, file=sys.stderr)
        return 3
    except OSError as exc:
        print(f"The disc image cannot be read: {exc.strerror or exc}", file=sys.stderr)
        return 1
    if note:
        print(note)
    print(f"Identified {SERIAL}, program SHA-256 {BOOT_SHA256}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
