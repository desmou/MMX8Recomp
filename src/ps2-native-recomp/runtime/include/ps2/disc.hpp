#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ps2::disc {

inline constexpr std::uint32_t kSector = 2048;

struct Entry {
    std::uint32_t sector;
    std::uint32_t size;
    bool directory;
};

using Reader = std::function<std::size_t(std::uint64_t offset, void *out, std::size_t size)>;
using Probe = std::function<bool(std::uint64_t offset, std::size_t size)>;

bool open(const std::string &path);
bool open(const std::string &name, std::uint64_t size, Reader reader, Probe probe = {});
bool is_open();
std::uint32_t media_type();  // sceCdPS2CD or sceCdPS2DVD for the mounted image
bool movie_exact_30();       // the currently streamed PSS declares 30.000 pictures per second
// The game folder's disc.txt, read once the game folder is known (host/main.cpp), before the game starts:
//   disc_type cd|dvd   what sceCdGetDiskType answers, for an image that does not show it (by default: CD with the XA signature)
//   exact_30_films     a film whose MPEG header says 30.000 pictures a second plays with 60 fields a second, not 59.94, so its
//                      pictures keep up with its sound (movie_exact_30)
void load_settings(const std::string &path);
// The file made from a second disc of the player's (second_disc.hpp, docs/second-disc.md), laid over the open image before the game starts.
// chosen: the game finds the second disc's files in place of its own. False, and a line in the log, when the file is not for this image.
bool add_second_disc(const std::string &path, bool chosen);
bool read(std::uint32_t sector, std::uint32_t count, void *out);
bool ready(std::uint32_t sector, std::uint32_t count);
std::optional<Entry> find(const std::string &path);  // layer 0's file system first, as cdvdman's sceCdSearchFile
std::optional<Entry> find(const std::string &path, int layer);  // sceCdLayerSearchFile: layer 1's entry when it has one
std::uint32_t layer1_start();
std::uint64_t sector_count();

// Read SYSTEM.CNF's BOOT2 file from the open ISO without extracting it. Returns its guest path and exact ELF bytes.
// Host allocation limits: 64 KiB for SYSTEM.CNF and 128 MiB for the ELF (including non-loadable/debug data).
// On failure outputs are cleared and why explains the problem.
bool read_boot_elf(std::string &program, std::vector<std::uint8_t> &elf, std::string &why);

}
