// Texture packs drawn (runtime/src/gs/gpu/pack.inc, gs.wgsl): small textures whose names the test works out itself, by the rules of the names,
// are drawn with a pack that has other colours for them, and every pixel must show the pack's texel for the one the game asked for: whole
// textures, the part a clamp or repeat region leaves, every kind of format, the setting off and on again, another resolution, and with the
// argument "room" more pictures than there is room for. Needs a graphics chip, no game:
// ninja ps2texpackdrawtest && PS2_GS=gpu PS2_SCALE=4 ./ps2texpackdrawtest [room]
#include "gs/gpu/gpu.hpp"
#include "gs/gpu/texpack.hpp"
#include "gs/gs.hpp"

#include "ps2/os.hpp"
#include "ps2/system.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace ps2::gs {
void swizzle_tables(std::vector<std::uint32_t> &out);  // gs.cpp
}

namespace {
using namespace ps2::gs;

int g_bad = 0;

struct Case {
    const char *what;
    std::uint32_t psm, tw, th;
    std::uint32_t mode_u, mode_v, minu, maxu, minv, maxv;  // CLAMP
    std::uint32_t x0, x1, y0, y1;                          // the part the name is about (x1, y1: not with); all of an axis: 0 to its size
    bool part_u, part_v;
};

const Case kCases[] = {
    {"8-bit, smaller than a block", PSMT8, 3, 3, 0, 0, 0, 0, 0, 0, 0, 8, 0, 8, false, false},
    {"8-bit, region clamp both ways", PSMT8, 6, 6, 2, 2, 16, 47, 8, 39, 16, 48, 8, 40, true, true},
    {"4-bit, a cell of a sheet", PSMT4, 7, 7, 2, 2, 64, 95, 32, 63, 64, 96, 32, 64, true, true},
    {"8-bit, region clamp across, repeat down", PSMT8, 6, 5, 2, 0, 5, 20, 0, 0, 5, 21, 0, 32, true, false},
    {"8-bit, repeat across, region clamp down", PSMT8, 6, 6, 0, 2, 0, 0, 24, 39, 0, 64, 24, 40, false, true},
    {"8-bit, region repeat both ways", PSMT8, 6, 6, 3, 3, 15, 32, 7, 16, 32, 48, 16, 24, true, true},
    {"4-bit, region repeat across, clamp down", PSMT4, 6, 6, 3, 1, 15, 16, 0, 0, 16, 32, 0, 64, true, false},
    {"8-bit in the high byte", PSMT8H, 5, 5, 0, 0, 0, 0, 0, 0, 0, 32, 0, 32, false, false},
    {"4-bit in the high byte, low half", PSMT4HL, 5, 5, 1, 1, 0, 0, 0, 0, 0, 32, 0, 32, false, false},
    {"4-bit in the high byte, high half", PSMT4HH, 5, 5, 1, 1, 0, 0, 0, 0, 0, 32, 0, 32, false, false},
    {"24-bit", PSMCT24, 5, 5, 0, 0, 0, 0, 0, 0, 0, 32, 0, 32, false, false},
    {"16-bit", PSMCT16, 5, 5, 0, 0, 0, 0, 0, 0, 0, 32, 0, 32, false, false},
    {"32-bit, region clamp from a block's edge", PSMCT32, 5, 5, 2, 2, 8, 23, 8, 15, 8, 24, 8, 16, true, true},
};
constexpr int kCount = static_cast<int>(sizeof kCases / sizeof *kCases);
constexpr std::uint32_t kTexture = 8192, kPalette = 12288, kFrame = 0;  // blocks of graphics memory
constexpr std::uint32_t kTexa = 0x40u | (0x80u << 24);                 // TA0 0x40, AEM off, TA1 0x80 as the names have it
constexpr std::uint32_t kPixels = 80;                                    // drawn, 1:1, both ways: past the edges of every texture

bool palette(std::uint32_t psm) { return psm == PSMT8 || psm == PSMT8H || psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH; }
bool four(std::uint32_t psm) { return psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH; }

// The game's texture: a value for every texel, a little different for every case
std::uint32_t texel(int c, std::uint32_t x, std::uint32_t y) {
    const std::uint32_t v = x * 7 + y * 13 + static_cast<std::uint32_t>(c) * 5 + (x * y) % 11;
    const std::uint32_t psm = kCases[c].psm;
    if (four(psm)) return v & 15u;
    if (palette(psm)) return v & 255u;
    if (psm == PSMCT16) return (v * 2654435761u >> 16) & 0xFFFFu;
    return (v * 2654435761u) & (psm == PSMCT24 ? 0xFFFFFFu : 0xFFFFFFFFu);
}
std::uint32_t colour(std::uint32_t i) { return (i * 3) | ((255 - i) << 8) | (0x20u << 16) | (0x80u << 24); }

// The pack's colour for a texel: where it is, so a wrong one shows
std::uint32_t replaced(int c, std::uint32_t x, std::uint32_t y) { return (x + 100) | ((y + 50) << 8) | ((0x80u + static_cast<std::uint32_t>(c)) << 16) | (0x80u << 24); }

std::string name_of(int c) {
    const Case &k = kCases[c];
    std::vector<std::uint8_t> bytes;
    for (std::uint32_t y = k.y0; y < k.y1; ++y)
        for (std::uint32_t x = k.x0; x < k.x1; ++x) {
            std::uint32_t v = texel(c, x, y);
            if (palette(k.psm)) {
                bytes.push_back(static_cast<std::uint8_t>(v));
                continue;
            }
            if (k.psm == PSMCT24) v |= 0x40u << 24;
            if (k.psm == PSMCT16) v = ((v & 31u) << 3) | ((v >> 5 & 31u) << 11) | ((v >> 10 & 31u) << 19) | ((v & 0x8000u ? 0x80u : 0x40u) << 24);
            for (int b = 0; b < 4; ++b) bytes.push_back(static_cast<std::uint8_t>(v >> (8 * b)));
        }
    char text[128];
    int n = std::snprintf(text, sizeof text, "%llx", static_cast<unsigned long long>(texpack::xxh3(bytes.data(), bytes.size())));
    if (palette(k.psm)) {
        std::uint32_t colours[256];
        for (std::uint32_t i = 0; i < 256; ++i) colours[i] = colour(i);
        n += std::snprintf(text + n, sizeof text - n, "-%llx", static_cast<unsigned long long>(texpack::xxh3(colours, four(k.psm) ? 64 : 1024)));
    }
    if (k.part_u || k.part_v) n += std::snprintf(text + n, sizeof text - n, "-r%ux%u", k.part_u ? k.x1 - k.x0 : 0, k.part_v ? k.y1 - k.y0 : 0);
    std::snprintf(text + n, sizeof text - n, "-%08x", k.psm | (k.tw << 6) | (k.th << 10) | (k.psm == PSMCT24 || k.psm == PSMCT16 ? kTexa & 0x7F000000u | (0x40u << 15) | 0x80000000u : 0u));
    return text;
}

void write_picture(const std::string &folder, int c) {
    const Case &k = kCases[c];
    const std::uint32_t w = (k.x1 - k.x0) * 4, h = (k.y1 - k.y0) * 4;
    std::vector<std::uint32_t> f(32 + static_cast<std::size_t>(w) * h, 0u);
    std::memcpy(f.data(), "DDS ", 4);
    f[1] = 124, f[2] = 0x1007, f[3] = h, f[4] = w, f[19] = 32, f[20] = 0x41, f[22] = 32, f[23] = 0xFF, f[24] = 0xFF00, f[25] = 0xFF0000, f[26] = 0xFF000000;
    for (std::uint32_t y = 0; y < h; ++y)
        for (std::uint32_t x = 0; x < w; ++x) f[32 + y * w + x] = replaced(c, k.x0 + x / 4, k.y0 + y / 4);
    if (std::FILE *out = ps2::os::open(folder + "/" + name_of(c) + ".dds", "wb")) std::fwrite(f.data(), 4, f.size(), out), std::fclose(out);
}

void upload(std::uint32_t base, std::uint32_t bw, std::uint32_t psm, std::uint32_t w, std::uint32_t h, const std::vector<std::uint8_t> &bytes) {
    write(0x50, (static_cast<std::uint64_t>(base) << 32) | (static_cast<std::uint64_t>(bw) << 48) | (static_cast<std::uint64_t>(psm) << 56));
    write(0x51, 0);
    write(0x52, w | (static_cast<std::uint64_t>(h) << 32));
    write(0x53, 0);
    std::vector<std::uint8_t> padded = bytes;
    padded.resize((bytes.size() + 15) & ~std::size_t{15}, 0);
    write_image(padded.data(), padded.size() / 16);
}

std::uint32_t buffer_width(const Case &k) { return std::max(2u, (1u << k.tw) / 64u); }

void upload_case(int c) {
    const Case &k = kCases[c];
    const std::uint32_t w = std::max(16u, 1u << k.tw), h = 1u << k.th;
    std::vector<std::uint8_t> bytes;
    std::uint32_t half = 0;
    for (std::uint32_t y = 0; y < h; ++y)
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::uint32_t v = texel(c, x, y);
            if (four(k.psm)) {
                if (x & 1) bytes.push_back(static_cast<std::uint8_t>(half | (v << 4)));
                else half = v;
            } else {
                const int n = palette(k.psm) ? 1 : k.psm == PSMCT16 ? 2 : k.psm == PSMCT24 ? 3 : 4;
                for (int b = 0; b < n; ++b) bytes.push_back(static_cast<std::uint8_t>(v >> (8 * b)));
            }
        }
    upload(kTexture, buffer_width(k), k.psm, w, h, bytes);
}

void upload_palette() {  // 16 x 16 as an 8-bit texture's palette lies there: the second and third group of eight in every 32 are swapped
    std::vector<std::uint8_t> bytes;
    for (std::uint32_t y = 0; y < 16; ++y)
        for (std::uint32_t x = 0; x < 16; ++x) {
            const std::uint32_t at = y * 16 + x, i = (at & ~0x18u) | ((at & 8u) << 1) | ((at & 16u) >> 1), v = colour(i);
            for (int b = 0; b < 4; ++b) bytes.push_back(static_cast<std::uint8_t>(v >> (8 * b)));
        }
    upload(kPalette, 1, PSMCT32, 16, 16, bytes);
}

std::uint32_t wrapped(std::uint32_t v, std::uint32_t mode, std::uint32_t mn, std::uint32_t mx, std::uint32_t size) {
    return mode == 0 ? v & (size - 1) : mode == 1 ? std::min(v, size - 1) : mode == 2 ? std::min(std::max(v, mn), mx) : (v & mn) | mx;
}

void draw(int c) {
    const Case &k = kCases[c];
    write(0x4C, kFrame | (2ull << 16));                      // FRAME_1: 128 wide, 32 bits
    write(0x4E, (0x100ull) | (1ull << 32));                   // ZBUF_1: masked
    write(0x40, 0 | (127ull << 16) | (127ull << 48));         // SCISSOR_1
    write(0x18, 0);                                          // XYOFFSET_1
    write(0x47, 0x30000);                                    // TEST_1: depth always passes
    write(0x1A, 1);                                          // PRMODECONT
    write(0x3B, 0x40u | (0x80ull << 32));                     // TEXA
    write(0x14, 0);                                          // TEX1_1: unfiltered, one level
    write(0x08, k.mode_u | (k.mode_v << 2) | (static_cast<std::uint64_t>(k.minu) << 4) | (static_cast<std::uint64_t>(k.maxu) << 14) | (static_cast<std::uint64_t>(k.minv) << 24) |
                    (static_cast<std::uint64_t>(k.maxv) << 34));
    std::uint64_t tex0 = kTexture | (static_cast<std::uint64_t>(buffer_width(k)) << 14) | (static_cast<std::uint64_t>(k.psm) << 20) | (static_cast<std::uint64_t>(k.tw) << 26) |
                         (static_cast<std::uint64_t>(k.th) << 30) | (1ull << 34) | (1ull << 35);  // TCC, decal: the texel as it is
    if (palette(k.psm)) tex0 |= (static_cast<std::uint64_t>(kPalette) << 37) | (1ull << 61);
    write(0x3F, 0);
    write(0x06, tex0);
    write(0x00, 6 | (1u << 4) | (1u << 8));  // PRIM: sprite, textured, FST
    write(0x01, 0x80808080ull | (0x3F800000ull << 32));
    write(0x03, 0);
    write(0x05, 0);
    write(0x03, (kPixels * 16) | (static_cast<std::uint64_t>(kPixels * 16) << 16));
    write(0x05, (kPixels * 16) | (static_cast<std::uint64_t>(kPixels * 16) << 16));
}

// Every sample of the frame, as [sample][y][x]
std::vector<std::uint32_t> frame(std::uint32_t &samples) {
    std::vector<std::uint32_t> vram, clut;
    std::uint32_t scale = 1;
    gpu::read_state(vram, scale, clut);
    samples = scale * scale;
    std::vector<std::uint32_t> tables;
    swizzle_tables(tables);
    std::vector<std::uint32_t> out(static_cast<std::size_t>(samples) * 128 * 128);
    for (std::uint32_t k = 0; k < samples; ++k)
        for (std::uint32_t y = 0; y < 128; ++y)
            for (std::uint32_t x = 0; x < 128; ++x)
                out[(static_cast<std::size_t>(k) * 128 + y) * 128 + x] = vram[static_cast<std::size_t>((x / 64 + y / 32 * 2) * 2048 + tables[(y % 32) * 64 + x % 64] / 4) * samples + k];
    return out;
}

// Draws case c and compares every pixel with the pack's texels (`pack`) or the game's
void check(int c, bool pack, const char *when) {
    const Case &k = kCases[c];
    draw(c);
    std::uint32_t samples;
    const std::vector<std::uint32_t> got = frame(samples);
    int wrong = 0;
    for (std::uint32_t s = 0; s < samples; ++s)
        for (std::uint32_t y = 0; y < kPixels; ++y)
            for (std::uint32_t x = 0; x < kPixels; ++x) {
                const std::uint32_t tx = wrapped(x, k.mode_u, k.minu, k.maxu, 1u << k.tw), ty = wrapped(y, k.mode_v, k.minv, k.maxv, 1u << k.th);
                std::uint32_t want;
                if (pack) want = replaced(c, tx, ty);
                else if (palette(k.psm)) want = colour(texel(c, tx, ty));
                else continue;  // the game's own colours of the other formats are other tests' work
                const std::uint32_t have = got[(static_cast<std::size_t>(s) * 128 + y) * 128 + x];
                if (have != want && wrong++ < 3) std::printf("  %s, %s: pixel %u,%u sample %u is %08x, not %08x\n", k.what, when, x, y, s, have, want);
            }
    if (wrong) ++g_bad, std::printf("FAIL: %s, %s: %d samples\n", k.what, when, wrong);
}

void pictures(int n) {  // the ends of n pictures of the game: where the pack puts its own in place
    for (int i = 0; i < n; ++i) gpu::flush();
}

// Room for two of the larger pictures (32 x 32 at 4x and its smaller levels is 84 KB): the ones drawn long ago make place for the new one,
// never one drawn a moment ago; the texture then keeps the game's colours, and gets its picture when there is room again.
void full() {
    const int big[3] = {1, 2, 4};
    for (int round = 0; round < 2; ++round)
        for (const int c : big) {
            upload_case(c);
            draw(c);
            pictures(1);
            check(c, true, round ? "loaded again after it had to leave" : "room made by one drawn long ago");
            pictures(130);
        }
    for (const int c : big) upload_case(c), draw(c), pictures(1);
    upload_case(big[2]);
    check(big[2], false, "no room: the two others were drawn a moment ago");
    pictures(310);
    draw(big[2]);  // asked for again
    pictures(1);
    check(big[2], true, "room again later");
}

}  // namespace

int main(int argc, char **argv) {
    const bool room = argc > 1 && std::string(argv[1]) == "room";
    if (room) ps2::os::set_env("PS2_TEXTURES_ROOM", "180");
    std::error_code ec;
    const std::filesystem::path top = std::filesystem::temp_directory_path() / ("ps2texpackdraw-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(top, ec);
    const std::string folder = ps2::os::utf8(top);
    for (int c = 0; c < kCount; ++c) write_picture(folder, c);
    ps2::os::set_env("PS2_TEXTURES", folder);
    ps2::os::set_env("PS2_TEXTURES_WAIT", "1");
    init();
    if (gpu::mode() != gpu::Mode::primary) {
        std::printf("no graphics chip: run with PS2_GS=gpu\n");
        return 1;
    }
    pictures(1);
    upload_palette();
    if (room) {
        full();
        std::filesystem::remove_all(top, ec);
        std::printf(g_bad ? "FAIL: %d\n" : "ok: more pictures than room\n", g_bad);
        return g_bad ? 1 : 0;
    }
    for (int c = 0; c < kCount; ++c) {
        upload_case(c);
        check(c, false, "before its picture is loaded");
        pictures(1);
        check(c, true, "with the pack");
    }
    ps2::g_options.texture_pack = false;
    pictures(1);
    check(kCount - 2, false, "the setting off");
    upload_case(1);
    check(1, false, "the setting off");
    ps2::g_options.texture_pack = true;
    pictures(1);
    check(1, false, "the setting on again, not loaded yet");
    pictures(1);
    check(1, true, "the setting on again");
    upload_case(0);  // the same place, other texels: the picture of the texture before must not stay
    draw(0);
    pictures(1);
    check(0, true, "another texture in the same place");
    for (const std::uint32_t scale : {3u, 1u, 4u}) {
        gpu::set_scale(scale);
        check(0, true, "another resolution");
        upload_case(2);
        draw(2);
        pictures(1);
        check(2, true, "another texture at another resolution");
        upload_case(0);
    }
    std::filesystem::remove_all(top, ec);
    std::printf(g_bad ? "FAIL: %d\n" : "ok: %d kinds of texture, the setting off and on, another texture in the same place, other resolutions\n", g_bad ? g_bad : kCount);
    return g_bad ? 1 : 0;
}
