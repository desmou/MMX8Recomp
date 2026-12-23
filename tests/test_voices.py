"""scripts/add_voices.py with two made-up discs: what the game then reads, worked out here from the file's documented layout
(ps2-native-recomp, docs/second-disc.md), and the discs it must refuse. No game data."""
import contextlib
import hashlib
import importlib.util
import io
import random
import re
import struct
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("add_voices", ROOT / "scripts/add_voices.py")
add_voices = importlib.util.module_from_spec(spec)
spec.loader.exec_module(add_voices)

S = 2048
PROGRAM = bytes(range(256)) * 16


def padded(data):
    return data + bytes(-len(data) % S)


def record(name, sector, size, folder=False):
    data = struct.pack("<BB", 0, 0) + struct.pack("<I", sector) + struct.pack(">I", sector) + struct.pack("<I", size) + struct.pack(">I", size)
    data += bytes(7) + bytes([2 if folder else 0]) + bytes(6) + bytes([len(name)]) + name
    data += bytes(len(data) % 2)
    return bytes([len(data)]) + data[1:]


def iso(files):
    """An image with files by path, one or two folders deep"""
    folders = sorted({"/".join(p.split("/")[:n]) for p in files for n in range(1, p.count("/") + 1)})
    place = {name: 18 + n for n, name in enumerate([""] + folders)}
    at, where = 18 + len(place), {}
    for name, data in files.items():
        where[name] = at
        at += len(padded(data)) // S
    out = bytearray(at * S)
    out[16 * S:16 * S + 7] = b"\x01CD001\x01"
    root = record(b"\0", place[""], S, True)
    out[16 * S + 156:16 * S + 156 + len(root)] = root
    for folder, sector in place.items():
        rows = record(b"\0", sector, S, True) + record(b"\1", place[folder.rpartition("/")[0]], S, True)
        prefix = folder + "/" if folder else ""
        for name in folders:
            if name.startswith(prefix) and name != folder and "/" not in name[len(prefix):]:
                rows += record(name[len(prefix):].encode(), place[name], S, True)
        for name, data in files.items():
            if name.startswith(prefix) and "/" not in name[len(prefix):]:
                rows += record(name[len(prefix):].encode() + b";1", where[name], len(data))
        out[sector * S:sector * S + len(rows)] = rows
    for name, data in files.items():
        out[where[name] * S:where[name] * S + len(data)] = data
    return bytes(out)


def pack(files):
    at, table, data = 16, b"", b""
    for name, content in files.items():
        table += name.encode().ljust(64, b"\0") + struct.pack("<IIII", at + len(data) // S, len(padded(content)) // S, len(content), 0)
        data += padded(content)
    return (b"PACK" + struct.pack("<I", len(files))).ljust(0x800, b"\0") + table.ljust(16 * S - 0x800, b"\0") + data


def film(picture, samples, cut):
    """Packets of picture and sound in turn, `cut` bytes of sound in each"""
    head = b"SShd" + struct.pack("<IIIIII", 24, 1, 48000, 2, 512, 0) + b"SSbd" + struct.pack("<I", len(samples))
    sound, out, n = head + samples, b"", 0
    while n * cut < len(sound) or n * 100 < len(picture):
        out += b"\0\0\1\xba" + bytes(9) + b"\xf8"
        for kind, body in ((0xE0, picture[n * 100:n * 100 + 100]), (0xBD, sound[n * cut:n * cut + cut])):
            if body:
                body = b"\x80\0\0" + (b"\xff\xa0\0\0" if kind == 0xBD else b"") + body
                out += b"\0\0\1" + bytes([kind]) + struct.pack(">H", len(body)) + body
        n += 1
    return out + b"\0\0\1\xb9"


def packets(data, wanted):
    """The payloads of one kind of packet, joined (a reader of its own, not the script's)"""
    at, out = 0, b""
    while data[at + 3] != 0xB9:
        if data[at + 3] == 0xBA:
            at += 14
            continue
        size = struct.unpack_from(">H", data, at + 4)[0]
        if data[at + 3] == wanted:
            out += data[at + 9 + (4 if wanted == 0xBD else 0):at + 6 + size]
        at += 6 + size
    return out


class Laid:
    """The disc as the game reads it with the Japanese voices chosen (or not): voices.bin laid over the first disc"""

    def __init__(self, first, voices, chosen):
        magic, version, base, total, count, digest, start, _ = struct.unpack_from("<16sIIIIQII", voices)
        assert (magic, version, base) == (b"ps2-second-disc\n", 1, len(first) // S)
        self.data = bytearray(first.ljust(total * S, b"\0"))
        check, at, last = 0xCBF29CE484222325, start * S, 0
        for n in range(count):
            sector, sectors, flags = struct.unpack_from("<III", voices, 48 + 12 * n)
            assert sector >= last and (flags & 1 or sector >= base), "in order, and unswitched only past the end"
            last = sector + sectors
            if flags & 2:
                for byte in first[sector * S:last * S]:
                    check = (check ^ byte) * 0x100000001B3 % 2**64
            if chosen or not flags & 1:
                self.data[sector * S:last * S] = voices[at:at + sectors * S]
            at += sectors * S
        assert check == digest and at == len(voices) and last <= total

    def files(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp, "x.iso")
            path.write_bytes(self.data)
            image = add_voices.Image(str(path))
            out = {name: image.read(name) for name in image.files}
            image.stream.close()
        return out


def pack_contents(data):
    return {name: data[sector * S:sector * S + size] for name, (_, sector, size) in add_voices.pack_files(data).items()}


class Voices(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        rng = random.Random(8)
        noise = rng.randbytes
        cls.saved = add_voices.BOOT_SIZE, add_voices.BOOT_SHA256
        add_voices.BOOT_SIZE, add_voices.BOOT_SHA256 = len(PROGRAM), hashlib.sha256(PROGRAM).hexdigest()
        config = lambda boot: f"BOOT2 = cdrom0:\\{boot};1\r\nVER = 1.00\r\n".encode()  # noqa: E731
        picture, other_picture, same = noise(20000), noise(20000), noise(60000)
        head = b"AFS\0" + struct.pack("<I", 3)
        shared = noise(3000)
        cls.first = {
            "SYSTEM.CNF": config("SLUS_209.60"), "SLUS_209.60": noise(5000),
            "DATA/DEMO/VOICE.AFS": head + noise(9000),
            "DATA/DATA.BIN": pack({"MES\\A.MCB": b"English text", "SND\\A.HD": noise(700), "SND\\A.BD": noise(5000), "SND\\SAME.BD": shared}),
            "DATA/MOVIE/OP.PSS": film(picture, noise(60000), 700), "DATA/MOVIE/SHORT.PSS": film(picture, noise(60000), 700),
            "DATA/MOVIE/LONG.PSS": film(picture, noise(60000), 700), "DATA/MOVIE/PV.PSS": film(picture, noise(60000), 700),
            "DATA/MOVIE/SAME.PSS": film(picture, same, 700), "ZLAST.BIN": noise(300)}
        cls.sound = {"OP": noise(60000), "SHORT": noise(58000), "LONG": noise(62000), "PV": noise(90000), "SAME": same}
        cls.second = {
            "SYSTEM.CNF": config("SLPM_657.30"), "SLPM_657.30": PROGRAM,
            "DATA/DEMO/VOICE.AFS": head + noise(31000),
            "DATA/DATA.BIN": pack({"EXTRA.BIN": noise(100), "MES\\A.MCB": b"Japanese text", "SND\\A.HD": noise(900), "SND\\A.BD": noise(8000),
                                   "SND\\SAME.BD": shared}),
            **{f"DATA/MOVIE/{n}.PSS": film(other_picture if n == "PV" else picture, s, 500) for n, s in cls.sound.items()}}
        cls.tmp = tempfile.TemporaryDirectory()
        cls.folder = Path(cls.tmp.name)
        (cls.folder / "us.iso").write_bytes(iso(cls.first))
        (cls.folder / "jp.iso").write_bytes(iso(cls.second))

    @classmethod
    def tearDownClass(cls):
        add_voices.BOOT_SIZE, add_voices.BOOT_SHA256 = cls.saved
        cls.tmp.cleanup()

    def run_script(self, *args):
        # (its output goes to a text file object, as to the launcher's log)
        out = io.TextIOWrapper(io.BytesIO(), encoding="ascii")
        with contextlib.redirect_stdout(out):
            code = add_voices.main(["add_voices.py", *map(str, args)])
        out.seek(0)
        return code, out.read()

    def test_the_game_reads_the_japanese_sound_and_nothing_else(self):
        code, said = self.run_script(self.folder / "us.iso", self.folder / "jp.iso", self.folder / "voices.bin", "0.1", "0.15")
        self.assertEqual(code, 0, said)
        steps = [float(x) for x in re.findall(r"^progress (\S+) ", said, re.M)]
        self.assertEqual((steps, steps[-1]), (sorted(steps), 0.15))
        self.assertGreaterEqual(steps[0], 0.1)
        self.assertIn("Voices: 3 lines of dialogue, 2 sound files, the sound of 3 films", said)
        self.assertEqual(sorted(p.name for p in self.folder.iterdir()), ["jp.iso", "us.iso", "voices.bin"])
        first, voices = (self.folder / "us.iso").read_bytes(), (self.folder / "voices.bin").read_bytes()

        english = Laid(first, voices, False)
        self.assertEqual(bytes(english.data[:len(first)]), first)  # (not a byte of the disc changes while English is chosen)
        self.assertEqual(english.files(), self.first)

        japanese = Laid(first, voices, True).files()
        self.assertEqual(set(japanese), set(self.first))
        self.assertEqual(japanese["DATA/DEMO/VOICE.AFS"], self.second["DATA/DEMO/VOICE.AFS"])
        for name in ("SYSTEM.CNF", "SLUS_209.60", "ZLAST.BIN", "DATA/MOVIE/PV.PSS", "DATA/MOVIE/SAME.PSS"):
            self.assertEqual(japanese[name], self.first[name], name)
        mine, theirs, got = (pack_contents(d["DATA/DATA.BIN"]) for d in (self.first, self.second, japanese))
        self.assertEqual(got, {n: theirs[n] if n.startswith("SND") else mine[n] for n in mine})
        for name in ("OP", "SHORT", "LONG"):
            film_name = f"DATA/MOVIE/{name}.PSS"
            self.assertEqual(packets(japanese[film_name], 0xE0), packets(self.first[film_name], 0xE0), name)
            sound, own = packets(japanese[film_name], 0xBD), packets(self.first[film_name], 0xBD)
            self.assertEqual((sound[:36], len(sound)), (own[:36], len(own)), name)
            self.assertEqual(sound[36:], self.sound[name].ljust(60000, b"\0")[:60000], name)

    def test_other_discs_are_refused(self):
        changed = dict(self.second, **{"SLPM_657.30": PROGRAM[:-1] + b"x"})
        other = {"SYSTEM.CNF": b"BOOT2 = cdrom0:\\SLPS_123.45;1\r\n"}
        whole = iso(self.second)
        for name, data, reason in (("us.iso", None, "This disc is the USA disc the game is built from. Select"), ("changed.iso", iso(changed), "differs from the Japanese retail disc"),
                                   ("other.iso", iso(other), "This disc is SLPS_123.45. Select your Rockman X8 (Japan) disc, SLPM-65730."),
                                   ("zeros.iso", bytes(64 * S), "not a PlayStation 2 disc image"), ("tiny.iso", b"x", "not a PlayStation 2 disc image"),
                                   ("cut.iso", whole[:len(whole) // 2], "ends early")):
            with self.subTest(name), tempfile.TemporaryDirectory() as tmp:
                path = self.folder / name if data is None else Path(tmp, name)
                if data is not None:
                    path.write_bytes(data)
                out = Path(tmp, "voices.bin")
                out.write_bytes(b"the voices added before")
                code, said = self.run_script(self.folder / "us.iso", path, out)
                self.assertEqual(code, 3, said)
                self.assertIn(reason, said.splitlines()[-1])
                self.assertEqual(out.read_bytes(), b"the voices added before")
                self.assertFalse(out.with_name("voices.bin.part").exists())
                if name != "cut.iso":  # (its program is there: the rest is found missing as it is read)
                    self.assertEqual(self.run_script("--check", path), (3, said.splitlines()[-1] + "\n"))
        self.assertEqual(self.run_script("--check", self.folder / "jp.iso"), (0, ""))
        self.assertEqual(self.run_script("--check", self.folder / "none.iso")[0], 1)
        code, said = self.run_script(self.folder / "none.iso", self.folder / "jp.iso", self.folder / "x.bin")
        self.assertEqual((code, said.splitlines()[-1]), (1, "The voices could not be taken: No such file or directory"))

    def test_the_windows_worker_checks_the_same_disc(self):
        worker = (ROOT / "scripts/prepare_windows.ps1").read_text(encoding="utf-8")
        size, digest = self.saved
        for name, value in (("VoicesName", add_voices.NAME), ("VoicesSerial", add_voices.SERIAL), ("VoicesBootName", add_voices.BOOT_NAME),
                            ("VoicesBootSize", size), ("VoicesBootSha256", digest), ("BootName", add_voices.FIRST_BOOT)):
            self.assertRegex(worker, rf"(?m)^\${name} = '?{re.escape(str(value))}'?$")


if __name__ == "__main__":
    unittest.main()
