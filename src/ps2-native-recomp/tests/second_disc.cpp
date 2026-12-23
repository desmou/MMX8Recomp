// The file of a second disc laid over the image of the first (runtime/src/second_disc.cpp, docs/second-disc.md), against a plain copy in
// memory of what the game must read: every sector on its own, reads of any place and length, chosen or not, and files it must refuse.
// No game needed: ninja ps2seconddisctest && ./ps2seconddisctest [folder for its files]
#include "ps2/disc.hpp"
#include "ps2/second_disc.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
constexpr std::size_t kS = 2048;
int failures = 0, checks = 0;

void check(bool ok, const std::string &what) {
    ++checks;
    if (!ok) ++failures, std::printf("FAIL %s\n", what.c_str());
}

void put(Bytes &b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
}
void put_both(Bytes &b, std::size_t at, std::uint32_t v) {
    put(b, at, v);
    for (int i = 0; i < 4; ++i) b[at + 4 + i] = static_cast<std::uint8_t>(v >> (8 * (3 - i)));
}
// one record of an ISO 9660 folder; returns where the next goes
std::size_t record(Bytes &b, std::size_t at, const std::string &name, std::uint32_t sector, std::uint32_t size, bool folder) {
    const std::size_t n = 33 + name.size() + (name.size() % 2 == 0 ? 1 : 0);
    b[at] = static_cast<std::uint8_t>(n);
    put_both(b, at + 2, sector);
    put_both(b, at + 10, size);
    b[at + 25] = folder ? 2 : 0;
    b[at + 32] = static_cast<std::uint8_t>(name.size());
    std::memcpy(b.data() + at + 33, name.data(), name.size());
    return at + n;
}

struct Extent {
    std::uint32_t sector, flags;
    Bytes data;
};
constexpr std::uint32_t kInUse = ps2::disc::SecondDisc::kInUse, kKnown = ps2::disc::SecondDisc::kKnown;

Bytes make_file(const Bytes &image, const std::vector<Extent> &extents, std::uint32_t total) {
    const std::uint32_t first = static_cast<std::uint32_t>((48 + extents.size() * 12 + kS - 1) / kS);
    Bytes out(first * kS);
    std::memcpy(out.data(), "ps2-second-disc\n", 16);
    put(out, 16, 1), put(out, 20, static_cast<std::uint32_t>(image.size() / kS)), put(out, 24, total), put(out, 28, static_cast<std::uint32_t>(extents.size()));
    std::uint64_t digest = 0xCBF29CE484222325ull;
    std::size_t at = 48;
    for (const Extent &e : extents) {
        put(out, at, e.sector), put(out, at + 4, static_cast<std::uint32_t>(e.data.size() / kS)), put(out, at + 8, e.flags);
        at += 12;
        if (e.flags & kKnown)
            for (std::size_t i = 0; i < e.data.size(); ++i) digest = (digest ^ image[e.sector * kS + i]) * 0x100000001B3ull;
    }
    put(out, 32, static_cast<std::uint32_t>(digest)), put(out, 36, static_cast<std::uint32_t>(digest >> 32)), put(out, 40, first);
    for (const Extent &e : extents) out.insert(out.end(), e.data.begin(), e.data.end());
    return out;
}

void write(const std::string &path, const Bytes &data) {
    std::FILE *f = std::fopen(path.c_str(), "wb");
    if (!f || std::fwrite(data.data(), 1, data.size(), f) != data.size()) std::printf("cannot write %s\n", path.c_str()), std::exit(2);
    std::fclose(f);
}
}

int main(int argc, char **argv) {
    std::error_code error;
    const std::filesystem::path folder = argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::temp_directory_path() / "ps2seconddisctest";
    std::filesystem::create_directories(folder, error);
    std::mt19937 random(8);
    const auto noise = [&](std::size_t sectors) {
        Bytes b(sectors * kS);
        for (auto &x : b) x = static_cast<std::uint8_t>(random());
        return b;
    };

    // an image: VOICE.BIN at sector 30 (40 sectors), FILM.PSS at 100 (300 sectors)
    constexpr std::uint32_t kImage = 600, kFolder = 20, kVoice = 30, kFilm = 100;
    Bytes image = noise(kImage);
    std::fill(image.begin() + 16 * kS, image.begin() + 21 * kS, std::uint8_t{0});
    std::memcpy(image.data() + 16 * kS, "\x01" "CD001\x01", 7);
    put_both(image, 16 * kS + 80, kImage);
    record(image, 16 * kS + 156, std::string(1, '\0'), kFolder, kS, true);
    const auto make_folder = [&](Bytes &b, std::size_t base, std::uint32_t voice, std::uint32_t size) {
        std::size_t at = record(b, base, std::string(1, '\0'), kFolder, kS, true);
        at = record(b, at, std::string(1, '\1'), kFolder, kS, true);
        at = record(b, at, "FILM.PSS;1", kFilm, 300 * kS, false);
        record(b, at, "VOICE.BIN;1", voice, size, false);
    };
    make_folder(image, kFolder * kS, kVoice, 40 * kS);

    // the second disc: another folder, single sectors and runs of the film, and a longer VOICE.BIN beyond the image's end
    std::vector<Extent> extents;
    Bytes names(kS);
    make_folder(names, 0, kImage + 5, 70 * kS - 100);
    extents.push_back({kFolder, kInUse | kKnown, names});
    for (std::uint32_t s = kFilm; s < kFilm + 300;) {
        const std::uint32_t n = std::min<std::uint32_t>(1 + random() % 5, kFilm + 300 - s);
        extents.push_back({s, kInUse, noise(n)});
        s += n + random() % 7;
    }
    extents.push_back({kImage - 1, kInUse, noise(1)});
    extents.push_back({kImage + 5, 0, noise(70)});
    const std::uint32_t total = kImage + 80;
    const Bytes file = make_file(image, extents, total);
    const std::string image_path = (folder / "first.iso").string(), path = (folder / "second.bin").string();
    write(image_path, image);

    for (const bool chosen : {false, true}) {
        Bytes want = image;
        want.resize(static_cast<std::size_t>(total) * kS);
        for (const Extent &e : extents)
            if (chosen || !(e.flags & kInUse)) std::copy(e.data.begin(), e.data.end(), want.begin() + e.sector * kS);
        const std::string name = chosen ? "chosen" : "not chosen";
        write(path, file);
        check(ps2::disc::open(image_path), name + ": the image opens");
        check(ps2::disc::add_second_disc(path, chosen), name + ": the file is taken");
        check(ps2::disc::sector_count() == total, name + ": the size");
        const auto voice = ps2::disc::find("cdrom0:\\VOICE.BIN;1");
        check(voice && voice->sector == (chosen ? kImage + 5 : kVoice) && voice->size == (chosen ? 70 * kS - 100 : 40 * kS), name + ": where VOICE.BIN is");
        Bytes got(64 * kS);
        for (std::uint32_t s = 0; s < total; ++s)
            check(ps2::disc::read(s, 1, got.data()) && std::memcmp(got.data(), want.data() + s * kS, kS) == 0, name + ": sector " + std::to_string(s));
        for (int i = 0; i < 20000; ++i) {
            const std::uint32_t s = random() % total, n = std::min<std::uint32_t>(1 + random() % 64, total - s);
            std::fill(got.begin(), got.end(), std::uint8_t{0xA5});
            if (!ps2::disc::read(s, n, got.data()) || std::memcmp(got.data(), want.data() + s * kS, n * kS) != 0) {
                check(false, name + ": " + std::to_string(n) + " sectors at " + std::to_string(s));
                break;
            }
        }
        ++checks;
        // past the end: zeros, and what lies before it as it is
        ps2::disc::read(total - 2, 4, got.data());
        check(std::memcmp(got.data(), want.data() + (total - 2) * kS, 2 * kS) == 0, name + ": the last sectors of a read past the end");
        check(std::count(got.begin() + 2 * kS, got.begin() + 4 * kS, std::uint8_t{0}) == static_cast<std::ptrdiff_t>(2 * kS), name + ": zeros past the end");
    }

    // files that must be left out, and the image as it was afterwards
    const auto refused = [&](const std::string &what, const Bytes &data) {
        write(path, data);
        check(ps2::disc::open(image_path), what + ": the image opens");
        check(!ps2::disc::add_second_disc(path, true), what + ": left out");
        Bytes got(kS);
        check(ps2::disc::sector_count() == kImage && ps2::disc::read(kFolder, 1, got.data()) && std::memcmp(got.data(), image.data() + kFolder * kS, kS) == 0, what + ": the image as it was");
    };
    Bytes bad = file;
    bad[0] ^= 1, refused("another kind of file", bad);
    bad = file, put(bad, 16, 2), refused("another version", bad);
    bad = file, put(bad, 20, kImage - 1), refused("an image of another size", bad);
    bad = file, bad[32] ^= 1, refused("another image", bad);
    bad = file, bad.resize(bad.size() - kS), refused("a file cut short", bad);
    bad = file, bad.resize(100), refused("a table cut short", bad);
    bad = file, bad.resize(20), refused("a head cut short", bad);
    bad = file, put(bad, 28, 0), refused("no extents", bad);
    bad = file, put(bad, 28, 0xFFFFFFFFu), refused("a count beyond reason", bad);
    bad = file, put(bad, 24, 0xFFFFFFFFu), refused("a size beyond reason", bad);
    bad = file, put(bad, 40, 0), refused("data inside the table", bad);
    bad = file, put(bad, 48 + 12, kFolder), refused("extents over each other", bad);
    bad = file, put(bad, 48 + 12 + 4, 0xFFFFFFF0u), refused("an extent beyond the disc", bad);
    bad = file, put(bad, 48 + 12 + 8, 0), refused("a change of the image that is not switched", bad);
    check(!ps2::disc::add_second_disc((folder / "none.bin").string(), true), "a file that is not there");
    std::printf("%s: %d checks, %d failed\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
