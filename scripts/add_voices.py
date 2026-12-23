#!/usr/bin/env python3
"""Takes the Japanese voices from the player's own Rockman X8 (Japan) disc for Mega Man X8 (USA).

    add_voices.py <Mega Man X8 (USA).iso> <Rockman X8 (Japan).iso> <voices.bin> [<from> <to>]
    add_voices.py --check <Rockman X8 (Japan).iso>

Both images are only read. The file written holds what differs from the American disc: the dialogue, the sound banks with
the characters' shouts, and the films' sound, each packed into the American disc's own places and tables. The game lays it
over the disc when its Voices setting is Japanese (ps2-native-recomp, docs/second-disc.md). The text and the pictures stay
the American disc's.

It prints "progress <0-1> <step>" lines, between <from> and <to> as part of a longer setup. Exit code 0: written. Exit
code 3: the second file is not that disc. Exit code 1: something else went wrong. The last line then says why.
"""
import hashlib
import os
import re
import struct
import sys

SECTOR = 2048
FIRST_BOOT = "SLUS_209.60"
SERIAL, BOOT_NAME, BOOT_SIZE = "SLPM-65730", "SLPM_657.30", 5339056
BOOT_SHA256 = "4e4d82c16dc8b5710d3f59c0ae0905da78f3b522d07c56878c2323d75b10aa90"
DISC_SIZE = 2470739968
NAME = "Rockman X8 (Japan)"

NOT_ISO = "This file is not a PlayStation 2 disc image in .iso form. Convert a CHD or CSO copy of your disc to ISO first."
MODIFIED = f"The game on this disc differs from the Japanese retail disc ({SERIAL}). Use an unmodified image made from your own disc."
SHORT = "The disc image ends early. Make a complete image of your disc."

DIALOGUE = "DATA/DEMO/VOICE.AFS"
PACK = "DATA/DATA.BIN"        # the game's files, by name
BANKS = "SND\\"               # its sound banks: the sound effects are the same on both discs, the shouts are not
PACK_TABLE, PACK_ENTRY, PACK_NAME = 0x800, 0x50, 64  # an entry: its name, then the sector it is at in the pack, its sectors, its bytes
FILMS = "DATA/MOVIE/"
FILM_SLACK = 8192             # bytes: a film's sound a few hundredths of a second longer or shorter is the same film's

IN_USE, KNOWN = 1, 2          # an extent laid over the disc only with these voices; one whose own sectors name the disc


class WrongDisc(Exception):
    pass


class Image:
    """An ISO 9660 image: its files by path (name -> (sector, size)), and where each one's folder record is."""

    def __init__(self, path):
        self.stream = open(path, "rb")
        try:
            self.open()
        except BaseException:
            self.stream.close()
            raise

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.stream.close()

    def open(self):
        self.stream.seek(0, 2)
        self.size = self.stream.tell()
        if self.size < 20 * SECTOR:
            raise WrongDisc(NOT_ISO)
        volume = self.at(16 * SECTOR, SECTOR)
        if volume[0] != 1 or volume[1:6] != b"CD001":
            raise WrongDisc(NOT_ISO)
        self.files, self.records = {}, {}
        self.folder(struct.unpack_from("<I", volume, 158)[0], struct.unpack_from("<I", volume, 166)[0], "", 0)

    def at(self, offset, count):
        self.stream.seek(offset)
        data = self.stream.read(count)
        if len(data) != count:
            raise WrongDisc(SHORT)
        return data

    def folder(self, sector, size, path, depth):
        if not 0 < size <= 1 << 20 or depth > 8:
            raise WrongDisc(NOT_ISO)
        data, at = self.at(sector * SECTOR, size), 0
        while at < size:
            length = data[at]
            if length == 0:  # records never cross a sector
                at = (at // SECTOR + 1) * SECTOR
                continue
            if at + 33 + data[at + 32] > size:
                break
            name = data[at + 33:at + 33 + data[at + 32]]
            if name not in (b"\0", b"\1"):
                name = path + name.decode("ascii", "replace").upper().split(";")[0]
                place = struct.unpack_from("<I", data, at + 2)[0], struct.unpack_from("<I", data, at + 10)[0]
                if data[at + 25] & 2:
                    self.folder(*place, name + "/", depth + 1)
                else:
                    self.files[name], self.records[name] = place, sector * SECTOR + at
            at += length

    def read(self, name):
        sector, size = self.files[name]
        return self.at(sector * SECTOR, size)


def boot_name(image):
    if "SYSTEM.CNF" not in image.files or image.files["SYSTEM.CNF"][1] > 4096:
        raise WrongDisc("This image has no SYSTEM.CNF, so it is not a PlayStation 2 game disc.")
    match = re.search(r"^\s*BOOT2\s*=\s*cdrom0:\\+([^;\s]+)", image.read("SYSTEM.CNF").decode("ascii", "replace"), re.IGNORECASE | re.MULTILINE)
    return match[1].upper() if match else ""


def check(image):
    """That the image is the Japanese disc. Raises WrongDisc with the player's reason."""
    boot = boot_name(image)
    if boot != BOOT_NAME:
        found = "the USA disc the game is built from" if boot == FIRST_BOOT else boot or "another disc"
        raise WrongDisc(f"This disc is {found}. Select your {NAME} disc, {SERIAL}.")
    if image.files.get(BOOT_NAME, (0, 0))[1] != BOOT_SIZE or hashlib.sha256(image.read(BOOT_NAME)).hexdigest() != BOOT_SHA256:
        raise WrongDisc(MODIFIED)


def pack_files(data):
    """The pack's files: name -> (its place in the table, sector, bytes)"""
    count = struct.unpack_from("<I", data, 4)[0]
    if not 0 < count < 10000 or PACK_TABLE + count * PACK_ENTRY > len(data):
        raise WrongDisc(MODIFIED)
    files = {}
    for n in range(count):
        at = PACK_TABLE + n * PACK_ENTRY
        sector, _, size = struct.unpack_from("<III", data, at + PACK_NAME)
        if sector * SECTOR + size > len(data):
            raise WrongDisc(MODIFIED)
        files[data[at:at + PACK_NAME].split(b"\0")[0].decode("ascii", "replace")] = at, sector, size
    return files


def sound_packets(film):
    """Where a film's sound is: (start, end) of each packet's data, after its four-byte head"""
    at, out, size = 0, [], len(film)
    while at + 6 <= size:
        if film[at:at + 3] != b"\0\0\1":
            at = film.find(b"\0\0\1", at + 1)
            if at < 0:
                break
            continue
        kind = film[at + 3]
        if kind == 0xBA:
            at += 14 + (film[at + 13] & 7)
        elif kind == 0xB9:
            at += 4
        else:
            end = at + 6 + (film[at + 4] << 8 | film[at + 5])
            if kind == 0xBD:
                out.append((at + 9 + film[at + 8] + 4, min(end, size)))
            at = end
    return out


def film_sound(film, packets):
    """(head, samples): the sound's own head up to its samples, and the samples"""
    sound = b"".join([film[a:b] for a, b in packets])
    if sound[:4] != b"SShd" or b"SSbd" not in sound[:256]:
        return None
    first = sound.index(b"SSbd") + 8
    return sound[:first], sound[first:]


def dubbed(film, other):
    """`film` with the sound of `other`, or None when they are not the same film (or sound the same already)"""
    packets = sound_packets(film)
    own, new = film_sound(film, packets), film_sound(other, sound_packets(other))
    if not own or not new or own[1] == new[1] or abs(len(own[1]) - len(new[1])) > FILM_SLACK:
        return None
    if own[0][8:24] != new[0][8:24]:  # its kind, rate, channels and interleave
        return None
    sound = own[0] + (new[1] + bytes(FILM_SLACK))[:len(own[1])]
    out, at = bytearray(film), 0
    for a, b in packets:
        out[a:b] = sound[at:at + b - a]
        at += b - a
    return out


class Writer:
    """The file of a second disc: its extents in the order of the disc, their data one after another (docs/second-disc.md)"""

    def __init__(self, first):
        self.first, self.extents = first, []
        self.end = self.base = first.size // SECTOR

    def change(self, sector, data, known=False):
        """What the disc has from `sector` on, changed: only the sectors that differ (all of it when it names the disc)"""
        own = self.first.at(sector * SECTOR, len(data))
        if known:
            self.extents.append((sector, IN_USE | KNOWN, bytes(data)))
            return
        run = None
        for n in range(0, len(data), SECTOR):
            if data[n:n + SECTOR] == own[n:n + SECTOR]:
                run = None
            elif run is None:
                run = [sector + n // SECTOR, IN_USE, n, n + SECTOR]
                self.extents.append(run)
            else:
                run[3] = n + SECTOR
        for i, e in enumerate(self.extents):
            if isinstance(e, list):
                self.extents[i] = e[0], e[1], bytes(data[e[2]:e[3]])

    def add(self, data):
        """New data beyond the disc's end; returns its sector"""
        sector = self.end
        self.extents.append((sector, 0, bytes(data) + bytes(-len(data) % SECTOR)))
        self.end += (len(data) + SECTOR - 1) // SECTOR
        return sector

    def write(self, path):
        self.extents.sort(key=lambda e: e[0])
        digest = 0xCBF29CE484222325
        for sector, flags, data in self.extents:
            if flags & KNOWN:
                for byte in self.first.at(sector * SECTOR, len(data)):
                    digest = (digest ^ byte) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
        start = (48 + 12 * len(self.extents) + SECTOR - 1) // SECTOR
        head = b"ps2-second-disc\n" + struct.pack("<IIIIQII", 1, self.base, self.end, len(self.extents), digest, start, 0)
        head += b"".join(struct.pack("<III", s, len(d) // SECTOR, f) for s, f, d in self.extents)
        pending = path + ".part"
        with open(pending, "wb") as out:
            out.write(head + bytes(start * SECTOR - len(head)))
            for _, _, data in self.extents:
                out.write(data)
        os.replace(pending, path)


SPAN = [0.0, 1.0]  # where this step's progress lies in the setup's


def say(fraction, step):
    print(f"progress {SPAN[0] + fraction * (SPAN[1] - SPAN[0]):.3g} {step}", flush=True)


def add(first, second, out_path):
    """Writes what differs on the second disc for the first, and says what it took."""
    say(0.02, f"Checking your {NAME} disc")
    check(second)
    print(f"Identified {SERIAL}, program SHA-256 {BOOT_SHA256}")
    if second.size != DISC_SIZE:
        print(f"Note: this image is {second.size} bytes; the known good copy of the disc is {DISC_SIZE}. The game program matches, so it is used.")
    if boot_name(first) != FIRST_BOOT:
        raise OSError(f"the first image is not the disc the game is built from ({FIRST_BOOT})")
    writer = Writer(first)
    tables = {}  # the folders' sectors and the pack's table, changed

    def table(offset):
        sector = offset // SECTOR
        return tables.setdefault(sector, bytearray(first.at(sector * SECTOR, SECTOR))), offset % SECTOR

    def record(name, sector, size):  # where the disc's folder says a file is (each number in both byte orders)
        data, at = table(first.records[name])
        struct.pack_into("<I", data, at + 2, sector), struct.pack_into(">I", data, at + 6, sector)
        struct.pack_into("<I", data, at + 10, size), struct.pack_into(">I", data, at + 14, size)

    say(0.10, "Taking the dialogue")
    dialogue = second.read(DIALOGUE)
    if dialogue[:4] != b"AFS\0" or dialogue[4:8] != first.at(first.files[DIALOGUE][0] * SECTOR + 4, 4):
        raise WrongDisc(MODIFIED)
    record(DIALOGUE, writer.add(dialogue), len(dialogue))
    clips = struct.unpack_from("<I", dialogue, 4)[0]
    del dialogue

    say(0.25, "Taking the battle voices")
    base = first.files[PACK][0]
    own, new = first.read(PACK), second.read(PACK)
    mine, theirs = pack_files(own), pack_files(new)
    banks = 0
    for name, (at, sector, size) in sorted(mine.items()):
        if not name.startswith(BANKS):
            continue
        if name not in theirs:
            raise WrongDisc(MODIFIED)
        _, other_sector, other_size = theirs[name]
        data = new[other_sector * SECTOR:other_sector * SECTOR + other_size]
        if data == own[sector * SECTOR:sector * SECTOR + size]:
            continue
        entry = struct.pack("<III", writer.add(data) - base, (len(data) + SECTOR - 1) // SECTOR, len(data))
        for n, byte in enumerate(entry):
            sheet, place = table(base * SECTOR + at + PACK_NAME + n)
            sheet[place] = byte
        banks += 1
    record(PACK, base, (writer.end - base) * SECTOR)  # (the pack reaches what was added to it)
    del own, new

    films = [n for n in sorted(first.files) if n.startswith(FILMS) and n.endswith(".PSS") and n in second.files]
    taken = 0
    for n, name in enumerate(films):
        say(0.35 + 0.5 * n / len(films), "Taking the films' sound")
        film = dubbed(first.read(name), second.read(name))
        if film:
            film += bytes(-len(film) % SECTOR)
            writer.change(first.files[name][0], film)
            taken += 1
    for sector, data in tables.items():
        writer.change(sector, data, known=True)
    say(0.88, "Writing the voices")
    writer.write(out_path)
    print(f"Voices: {clips} lines of dialogue, {banks} sound files, the sound of {taken} films, {os.path.getsize(out_path)} bytes")


def main(argv):
    sys.stdout.reconfigure(encoding="utf-8")
    only_check = len(argv) == 3 and argv[1] == "--check"
    if not only_check and len(argv) not in (4, 6):
        print(__doc__.strip())
        return 2
    pending = "" if only_check else argv[3] + ".part"
    try:
        if only_check:
            with Image(argv[2]) as second:
                check(second)
            return 0
        SPAN[:] = (float(argv[4]), float(argv[5])) if len(argv) == 6 else (0.0, 1.0)
        with Image(argv[2]) as second, Image(argv[1]) as first:
            add(first, second, argv[3])
    except WrongDisc as exc:
        print(exc)
        return 3
    except (OSError, KeyError, struct.error) as exc:
        print(f"The voices could not be taken: {getattr(exc, 'strerror', None) or exc}")
        return 1
    finally:
        if pending and os.path.exists(pending):
            os.remove(pending)
    say(1, "The Japanese voices are added")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
