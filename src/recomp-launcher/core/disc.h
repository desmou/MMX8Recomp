// Disc images (docs/V2.md "Shape of the code"): reading a data track's sectors from .iso, .cue + .bin, .img, .bin and
// .mds + .mdf images; telling what a disc is (a Saturn disc's header, a PlayStation disc's SYSTEM.CNF); and finding the
// other discs of a game beside the one the player chose.
//
// A single-disc game's launcher never refuses an image itself: the setup checks it, so a format the launcher cannot
// read (.chd) still reaches it. Identification is for games with several discs, to put each image in its place.
#pragma once
#include <functional>
#include <map>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace core::disc {
namespace fs = std::filesystem;

// Where an image's first data track lies in which file, and how its sectors are laid out.
struct Track {
    fs::path file;
    uint64_t start = 0;      // byte offset of the track's first sector
    uint32_t sector = 2048;  // 2048, or 2352 for raw sectors
    uint32_t data = 0;       // offset of the 2048 data bytes in a sector: 0, 16 (mode 1) or 24 (mode 2 form 1)
};
// The first data track, or nothing for an image the launcher cannot read (.chd, a missing .bin, audio only).
std::optional<Track> track(const fs::path& image);
// 2048 bytes of sector `lba`, or nothing past the end.
std::optional<std::string> sector(const Track&, uint32_t lba);

struct Identity {
    std::string console;      // "saturn", "ps1", "ps2", or empty when unknown
    std::string product;      // T-9999G, TEST-12345 (PlayStation serials with a hyphen, no dot)
    std::string version;      // V1.000, 1.00
    int number = 1, count = 1;  // a Saturn header's CD-n/m
    std::string title;        // a Saturn header's title, trimmed
};
Identity identify(const fs::path& image);
// The Saturn header (sector 0) and the PlayStation boot line (BOOT2 = cdrom0:\TEST_123.45;1), on their own for tests.
Identity saturn_header(std::string_view sector0);
Identity system_cnf(std::string_view text);
// A file of an ISO 9660 disc's root folder, by name without case (SYSTEM.CNF), at most `largest` bytes.
std::optional<std::string> root_file(const Track&, std::string_view name, uint32_t largest = 65536);

// A disc a game takes, as the profile's "discs" says.
struct Want {
    std::string name;                   // the profile's name: game, disc2, voices
    std::vector<std::string> products;  // any of these; empty: any product of the chosen disc
    int number = 0;                     // a Saturn header's n, or 0 for any
};
struct Placed {
    std::string name;
    fs::path image;
    bool by_hand = false;
};
// The images beside `chosen` in the order they are looked at: its folder, the folders inside it, then the folders beside
// it; each sorted by name, and only images with an extension in `formats` (lower case, without the dot).
std::vector<fs::path> beside(const fs::path& chosen, std::span<const std::string> formats);
// Puts discs in the wants' places: `chosen` takes the first want it matches; then the images chosen by hand, then those
// beside, each in the first free place it matches. Images that match nothing are left out.
std::vector<Placed> place(const fs::path& chosen, std::span<const Want> wants, std::span<const fs::path> by_hand,
                          std::span<const std::string> formats);
bool matches(const Identity&, const Want&, const Identity& chosen);

// The discs a launcher that reads them while the game runs keeps in launcher.ini: the image the player chose (disc=) and
// those chosen by hand (other_disc=, a line each). An earlier launcher's own keys for discs (legacy) are read as chosen
// by hand too.
struct Chosen {
    fs::path chosen;
    std::vector<fs::path> by_hand;
    bool operator==(const Chosen&) const = default;
};
Chosen chosen_discs(std::string_view launcher_ini, std::span<const std::string> legacy_keys);
// launcher.ini with those lines (disc= first) where the first of the earlier ones was, or at the end; the earlier ones
// and the legacy keys' lines go, the rest stays.
std::string with_chosen(std::string_view launcher_ini, const Chosen&, std::span<const std::string> legacy_keys, bool crlf);

// What setup and the game are given for the discs placed: each disc's items in the wants' order, {path} its image (the
// first disc's place taken by the chosen image when it was not placed), and the variables discs are given in (their
// images '|' between them).
struct DiscItems {
    std::span<const std::string_view> setup, play;
    std::string_view env;
};
struct Given {
    std::vector<std::string> setup, play;
    std::map<std::string, std::string> environment;
};
// A file's name (UTF-8) in at most `room` letters, for a line of a fixed width: a longer one keeps its extension and
// the start and end of the rest, with "…" between.
size_t letters(std::string_view utf8);
std::string shortened(std::string_view name, size_t room);
// head + name + tail, the name shortened only as far as the line needs to be no wider than `width` by `measure` (the
// window's own font; no measure: never shortened), and to 8 letters at most.
using Measure = std::function<float(std::string_view)>;
std::string fitted(std::string_view head, std::string_view name, std::string_view tail, const Measure& measure, float width);

using PathText = std::function<std::string(const fs::path&)>;
Given given(std::span<const Placed>, std::span<const Want>, std::span<const DiscItems>, const fs::path& chosen,
            const PathText& setup_path, const PathText& play_path);
}
