#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Texture packs made for PCSX2: a folder of pictures (.dds, .png) that replace the game's textures, each named after what it replaces.
// This part knows the names, the hash they are made with and the picture files, and loads pictures on threads of its own; it knows nothing
// of the graphics chip. pack.inc (in gpu.cpp) finds the picture for a texture the game draws and puts it into graphics memory. No code is
// taken from PCSX2: the names and the hash are a file format, written again here (docs/texture-packs.md).
namespace ps2::gs::texpack {

// XXH3, 64 bits, seed 0: the hash in the names.
std::uint64_t xxh3(const void *data, std::size_t size);

// What a picture replaces, as its name says it: the hash of the texels, the hash of the palette (0: none), the size of the part of the
// texture the game's region clamp or repeat leaves (0: all of it, for each axis), and the format word: PSM (6 bits), TW (4), TH (4), one
// bit unused (always 0 here), TA0 (8), AEM (1), TA1 (8).
struct Name {
    std::uint64_t texels = 0, palette = 0;
    std::uint32_t region_w = 0, region_h = 0, bits = 0;
    bool operator==(const Name &) const = default;
    std::uint32_t psm() const { return bits & 63u; }
    std::uint32_t tw() const { return (bits >> 6) & 15u; }
    std::uint32_t th() const { return (bits >> 10) & 15u; }
    std::uint32_t width() const { return region_w ? region_w : 1u << tw(); }    // in the game's texels
    std::uint32_t height() const { return region_h ? region_h : 1u << th(); }
};

// Reads a file name without its extension; false when it is not such a name (also for the smaller levels, "-mip1" and so on: they are made
// here from the picture itself).
bool parse_name(std::string_view stem, Name &out);

// A picture as words, red in the low byte. Alpha is the console's (0x80 opaque) in packs, and is kept as the file has it.
struct Picture {
    std::uint32_t width = 0, height = 0;
    std::vector<std::uint32_t> words;
};

// DDS files: BC1 to BC3 (DXT1 to DXT5), BC7, and uncompressed 24 and 32 bits. The largest level only.
bool read_dds(const std::uint8_t *data, std::size_t size, Picture &out);

// The picture brought to 2^shift times width x height, the smallest power of two that keeps its detail but at most `max_shift`, with every
// smaller level down to 1x after it (averages of four), in one run of words.
void build_levels(Picture &&from, std::uint32_t width, std::uint32_t height, std::uint32_t max_shift, std::uint32_t &shift, std::vector<std::uint32_t> &words);

struct Loaded {
    int entry = -1;
    std::uint32_t shift = 0;
    std::vector<std::uint32_t> words;  // empty: the file could not be read
};

using PngReader = bool (*)(const std::string &path, std::uint32_t &width, std::uint32_t &height, std::vector<std::uint32_t> &words);

class Pack {
public:
    // The names in the folder and the folders in it (not in one called "dumps", where PCSX2 writes the game's own textures under the same names).
    Pack(const std::string &folder, PngReader png, std::uint32_t max_shift);
    ~Pack();
    std::size_t size() const;
    const Name &name(int entry) const;
    int find(const Name &name) const;                                          // -1 when the pack has no such picture
    bool has_size(std::uint32_t psm, std::uint32_t tw, std::uint32_t th) const;  // whether it has any picture for such a texture: a quick no
    void want(int entry);       // load it on another thread
    bool next(Loaded &out);     // a picture that is loaded, if one is
    void wait();                // until everything wanted is loaded or has been handed out (tests)

private:
    struct State;
    std::shared_ptr<State> state_;  // shared with the threads, which may still read a file while the program ends
};

}  // namespace ps2::gs::texpack
