// Texture packs made for PCSX2 (runtime/src/gs/gpu/texpack.cpp): the hash, the file names, the picture formats, the smaller levels and the
// threads that load. No game and no graphics chip needed: ninja ps2texpacktest. "ps2texpacktest dump <folder>" writes the BC7 blocks and the
// BC3 blocks it checks as .dds files with the decoded texels beside them (.rgba), to compare with another decoder.
#include "gs/gpu/texpack.hpp"

#include "ps2/os.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

using namespace ps2::gs::texpack;

namespace {

int g_bad = 0;
void check(bool ok, const char *what) {
    if (ok) return;
    ++g_bad;
    std::printf("FAIL: %s\n", what);
}

std::uint32_t g_seed = 1;
std::uint8_t random_byte() {
    g_seed = g_seed * 1664525u + 1013904223u;
    return static_cast<std::uint8_t>(g_seed >> 24);
}

std::vector<std::uint8_t> dds(std::uint32_t w, std::uint32_t h, const char *four, std::uint32_t dxgi, const std::vector<std::uint8_t> &body, std::uint32_t bits = 0, const std::uint32_t *masks = nullptr) {
    std::vector<std::uint8_t> f(128 + (dxgi ? 20 : 0), 0);
    const auto put = [&](std::size_t at, std::uint32_t v) { std::memcpy(f.data() + at, &v, 4); };
    std::memcpy(f.data(), "DDS ", 4);
    put(4, 124), put(8, 0x1007), put(12, h), put(16, w), put(76, 32);
    if (four) put(80, 4), std::memcpy(f.data() + 84, four, 4);
    if (masks) put(80, masks[3] ? 0x41 : 0x40), put(88, bits), put(92, masks[0]), put(96, masks[1]), put(100, masks[2]), put(104, masks[3]);
    if (dxgi) put(128, dxgi), put(132, 3), put(140, 1);
    f.insert(f.end(), body.begin(), body.end());
    return f;
}

void hashes() {
    // XXH3-64 of the bytes 0, 7, 14, 21, ... (mod 251), from the reference library, for a length of every kind
    static const struct {
        std::size_t n;
        std::uint64_t h;
    } known[] = {
        {0, 0x2d06800538d394c2ull}, {1, 0xc44bdff4074eecdbull}, {2, 0x9093381c8763d62eull}, {3, 0xc3489259e968ad9eull},
        {4, 0xd3d60c1519014e89ull}, {7, 0x0ffc4827844c63a6ull}, {8, 0xb88dee77f6bf6980ull}, {9, 0x03688dcad730d826ull},
        {15, 0x2e52bc81c6a30fa3ull}, {16, 0x9da23836adf2be1eull}, {17, 0xf34c3c9cf5a112d1ull}, {32, 0x99cb9ad0f1a11fbeull},
        {33, 0xc077b45492d29cdeull}, {64, 0xfaecd52effbb854full}, {65, 0xfd2b8a4f15d954d0ull}, {96, 0x8f8a0c940d32e958ull},
        {97, 0x92b3a831febf71acull}, {128, 0x4c659b745f435148ull}, {129, 0xb85222b83902b6e5ull}, {143, 0xdbbf853f67aceb7eull},
        {144, 0x4030d31d75951b8full}, {239, 0x6b9d88f6418559a4ull}, {240, 0xd6dfbf67b0675b54ull}, {241, 0xc614c8c3575348c1ull},
        {255, 0x7170ba88ecc1b4d7ull}, {256, 0xf4186dc163a3283cull}, {1023, 0x540c9523214a845bull}, {1024, 0xf22ef3dc84ff47eaull},
        {1025, 0x43f869a83769a435ull}, {1088, 0x40d71f037cd0c530ull}, {1089, 0xc1f23f6bfa8243a4ull}, {2048, 0x3d2649f662a2e191ull},
        {2049, 0x4583128afa3a2985ull}, {16384, 0x864dbfe804f84fdaull}, {65536, 0xdb485bf0653067e1ull}, {70000, 0xa0013843c2d0ee14ull},
    };
    std::vector<std::uint8_t> b(70000);
    for (std::size_t i = 0; i < b.size(); ++i) b[i] = static_cast<std::uint8_t>(i * 7 % 251);
    for (const auto &k : known)
        if (xxh3(b.data(), k.n) != k.h) {
            ++g_bad;
            std::printf("FAIL: the hash of %zu bytes is %016llx\n", k.n, static_cast<unsigned long long>(xxh3(b.data(), k.n)));
        }
}

void names() {
    Name n;
    check(parse_name("fe257d628333a0a2-2f73111efd95ec98-00006213", n) && n.texels == 0xfe257d628333a0a2ull && n.palette == 0x2f73111efd95ec98ull && n.bits == 0x2213 && n.psm() == 0x13 &&
              n.width() == 256 && n.height() == 256 && !n.region_w,
          "texels, palette and format, the unused bit dropped");
    check(parse_name("1b338a26a5993a38-473729c181f5286-00006253", n) && n.palette == 0x473729c181f5286ull && n.width() == 512 && n.height() == 256, "a hash written without its leading zero");
    check(parse_name("1b40e0e02f078148-11293c823356ab35-r20000000800060-000059d4", n) && n.region_w == 32 && n.region_h == 32 && n.psm() == 0x14 && n.width() == 32, "the older form of a region");
    check(parse_name("1b40e0e02f078148-11293c823356ab35-r64x48-000059d4", n) && n.region_w == 64 && n.region_h == 48, "a region");
    check(parse_name("1b40e0e02f078148-r0x48-00001a00", n) && n.palette == 0 && n.region_w == 0 && n.region_h == 48 && n.width() == 256 && n.height() == 48, "a region of one axis, no palette");
    check(parse_name("1b40e0e02f078148-00002200", n) && n.palette == 0 && n.psm() == 0, "no palette");
    for (const char *bad : {"", "readme", "a-b", "fe257d628333a0a2", "fe257d628333a0a2-2f73111efd95ec98-00006213-mip1", "fe257d628333a0a2-2f73111efd95ec98-6213", "xyz-00006213",
                            "fe257d628333a0a2-2f73111efd95ec98-r9999x9999-00006213", "fe257d628333a0a2-2f73111efd95ec98-0000ffff", "-00006213", "fe257d628333a0a2--00006213"})
        check(!parse_name(bad, n), bad);
}

// Random blocks of every kind; the hash of what they decode to was compared texel by texel with another decoder (Pillow) when it was written.
std::vector<std::uint8_t> bc7_blocks() {
    g_seed = 7;
    std::vector<std::uint8_t> b(64 * 64 * 16);
    for (std::size_t i = 0; i < b.size(); ++i) b[i] = random_byte();
    for (std::size_t i = 0; i < b.size() / 16; ++i) {  // every mode as often, and in each every partition
        const std::size_t mode = i % 8, part = i / 8 % 64;
        b[i * 16] = static_cast<std::uint8_t>((1u << mode) | (static_cast<std::uint32_t>(b[i * 16]) << (mode + 1)));
        if (mode == 0) b[i * 16] = static_cast<std::uint8_t>((b[i * 16] & 0xE1u) | ((part & 15u) << 1));
        if (mode == 1 || mode == 2 || mode == 3 || mode == 7) {
            std::uint32_t v;
            std::memcpy(&v, &b[i * 16], 4);
            v = (v & ~(63u << (mode + 1))) | (static_cast<std::uint32_t>(part) << (mode + 1));
            std::memcpy(&b[i * 16], &v, 4);
        }
    }
    return b;
}

std::vector<std::uint8_t> bc3_blocks() {
    g_seed = 3;
    std::vector<std::uint8_t> b(32 * 32 * 16);
    for (std::uint8_t &v : b) v = random_byte();
    return b;
}

void pictures(const std::string &folder) {
    Picture p;
    const std::vector<std::uint8_t> seven = dds(256, 256, "DX10", 98, bc7_blocks()), three = dds(128, 128, "DXT5", 0, bc3_blocks());
    const auto keep = [&](const char *name, const std::vector<std::uint8_t> &file) {
        if (folder.empty()) return;
        if (std::FILE *f = ps2::os::open(folder + "/" + name + ".dds", "wb")) std::fwrite(file.data(), 1, file.size(), f), std::fclose(f);
        if (std::FILE *f = ps2::os::open(folder + "/" + name + ".rgba", "wb")) std::fwrite(p.words.data(), 4, p.words.size(), f), std::fclose(f);
    };
    check(read_dds(seven.data(), seven.size(), p) && p.width == 256 && p.height == 256, "BC7 is read");
    keep("bc7", seven);
    check(xxh3(p.words.data(), p.words.size() * 4) == 0x80b30dd0e0a30709ull, "BC7 texels");
    check(read_dds(three.data(), three.size(), p) && p.width == 128, "BC3 is read");
    keep("bc3", three);
    check(xxh3(p.words.data(), p.words.size() * 4) == 0x3b35841931b1ef43ull, "BC3 texels");
    check(!read_dds(three.data(), three.size() - 1, p), "a file cut short is refused");
    check(!read_dds(three.data(), 100, p), "a header cut short is refused");

    // One BC1 block, by hand: white and black, then the third way with transparent black
    const std::vector<std::uint8_t> one = {0xFF, 0xFF, 0x00, 0x00, 0xE4, 0xE4, 0xE4, 0xE4}, other = {0x00, 0x00, 0xFF, 0xFF, 0xE4, 0xE4, 0xE4, 0xE4};
    std::vector<std::uint8_t> file = dds(4, 4, "DXT1", 0, one);
    check(read_dds(file.data(), file.size(), p) && p.words[0] == 0xFFFFFFFFu && p.words[1] == 0xFF000000u && p.words[2] == 0xFFAAAAAAu && p.words[3] == 0xFF555555u, "BC1 with four colours");
    file = dds(3, 2, "DXT1", 0, other);
    check(read_dds(file.data(), file.size(), p) && p.words.size() == 6 && p.words[0] == 0xFF000000u && p.words[1] == 0xFFFFFFFFu && p.words[2] == 0xFF7F7F7Fu && p.words[3] == 0xFF000000u,
          "BC1 with three colours, a size that is not a whole block");
    file = dds(4, 4, "DXT3", 0, {0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE, 0xFF, 0xFF, 0x00, 0x00, 0, 0, 0, 0});
    check(read_dds(file.data(), file.size(), p) && p.words[0] == 0x00FFFFFFu && p.words[1] == 0x11FFFFFFu && p.words[15] == 0xFFFFFFFFu, "BC2");

    const std::uint32_t bgra[4] = {0xFF0000u, 0xFF00u, 0xFFu, 0xFF000000u}, bgr[4] = {0xFF0000u, 0xFF00u, 0xFFu, 0u};
    file = dds(2, 1, nullptr, 0, {1, 2, 3, 4, 5, 6, 7, 8}, 32, bgra);
    check(read_dds(file.data(), file.size(), p) && p.words[0] == 0x04010203u && p.words[1] == 0x08050607u, "32 bits, blue first, alpha as it is");
    file = dds(2, 1, nullptr, 0, {1, 2, 3, 5, 6, 7}, 24, bgr);
    check(read_dds(file.data(), file.size(), p) && p.words[0] == 0xFF010203u && p.words[1] == 0xFF050607u, "24 bits");
    file = dds(1, 1, "DX10", 28, {1, 2, 3, 4});
    check(read_dds(file.data(), file.size(), p) && p.words[0] == 0x04030201u, "32 bits, red first");
    file = dds(4, 4, "DX10", 95, std::vector<std::uint8_t>(16));
    check(!read_dds(file.data(), file.size(), p), "a format that is not known is refused");
}

void levels() {
    std::uint32_t shift = 9;
    std::vector<std::uint32_t> words;
    Picture p{32, 16, std::vector<std::uint32_t>(32 * 16)};  // 8 times 4 x 2: every texel of the game's is one colour
    const auto colour = [](std::uint32_t x, std::uint32_t y) { return (x * 40u) | (y * 100u << 8) | (7u << 16) | (0x80u - x << 24); };
    for (std::uint32_t y = 0; y < 16; ++y)
        for (std::uint32_t x = 0; x < 32; ++x) p.words[y * 32 + x] = colour(x / 8, y / 8);
    build_levels(Picture(p), 4, 2, 2, shift, words);
    bool ok = shift == 2 && words.size() == 16 * 8 + 8 * 4 + 4 * 2;
    std::size_t at = 0;
    for (std::uint32_t s = 2; ok && s < 3; --s) {
        for (std::uint32_t y = 0; y < (2u << s); ++y)
            for (std::uint32_t x = 0; x < (4u << s); ++x) ok = ok && words[at++] == colour(x >> s, y >> s);
    }
    check(ok, "an 8x picture kept at 4x, 2x and 1x");
    build_levels(Picture(p), 4, 2, 3, shift, words);
    check(shift == 3 && words.size() == 32 * 16 + 16 * 8 + 8 * 4 + 4 * 2, "kept at 8x when that is allowed");
    build_levels(Picture{2, 2, {0x00000000u, 0xFFFFFFFFu, 0x01010101u, 0x02020202u}}, 1, 1, 0, shift, words);
    check(shift == 0 && words.size() == 1 && words[0] == 0x41414141u, "the average of four, each channel on its own");
    build_levels(Picture{12, 6, std::vector<std::uint32_t>(72, 0x80112233u)}, 4, 2, 2, shift, words);
    check(shift == 2 && words.size() == 16 * 8 + 8 * 4 + 4 * 2 && words[5] == 0x80112233u && words.back() == 0x80112233u, "a 3x picture is stretched to 4x");
    build_levels(Picture{2, 1, {1, 2}}, 4, 2, 2, shift, words);
    check(shift == 0 && words.size() == 8, "a picture smaller than the game's texture is stretched to its size");
}

void folder() {
    std::error_code ec;
    const std::filesystem::path top = std::filesystem::temp_directory_path() / ("ps2texpacktest-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(top / "SLUS-20960" / "replacements" / "stage", ec);
    std::filesystem::create_directories(top / "SLUS-20960" / "dumps", ec);
    const auto write = [&](const std::filesystem::path &at, const std::vector<std::uint8_t> &bytes) {
        if (std::FILE *f = ps2::os::open(ps2::os::utf8(top / at), "wb")) std::fwrite(bytes.data(), 1, bytes.size(), f), std::fclose(f);
    };
    // 8 x 8 textures of 8-bit indices (PSM 13, TW 3, TH 3): 0x0cd3
    const std::vector<std::uint8_t> good = dds(16, 16, "DXT5", 0, std::vector<std::uint8_t>(16 * 16, 0x55));
    write("SLUS-20960/replacements/00000000000000a1-00000000000000b1-00000cd3.dds", good);
    write("SLUS-20960/replacements/stage/a2-b2-00004cd3.DDS", good);
    write("SLUS-20960/replacements/a3-b3-00000cd3.dds", {1, 2, 3});
    write("SLUS-20960/replacements/a3-b3-00000cd3-mip1.dds", good);
    write("SLUS-20960/dumps/a4-b4-00000cd3.dds", good);
    write("SLUS-20960/readme.txt", good);
    {
        Pack pack(ps2::os::utf8(top), nullptr, 2);
        check(pack.size() == 3, "the pictures in the folder and its folders, not the dumps");
        check(pack.has_size(0x13, 3, 3) && !pack.has_size(0x14, 3, 3) && !pack.has_size(0x13, 3, 4), "the sizes the pack has");
        const int one = pack.find(Name{0xa1, 0xb1, 0, 0, 0xcd3}), two = pack.find(Name{0xa2, 0xb2, 0, 0, 0xcd3}), broken = pack.find(Name{0xa3, 0xb3, 0, 0, 0xcd3});
        check(one >= 0 && two >= 0 && broken >= 0 && pack.find(Name{0xa4, 0xb4, 0, 0, 0xcd3}) < 0 && pack.find(Name{0xa1, 0xb2, 0, 0, 0xcd3}) < 0, "pictures are found by all of their name");
        Loaded l;
        check(!pack.next(l), "nothing is loaded before it is wanted");
        for (int entry : {one, two, broken}) pack.want(entry);
        int seen = 0, empty = 0;
        for (pack.wait(); pack.next(l); ++seen) {
            empty += l.words.empty();
            check(l.words.empty() == (l.entry == broken), "only the broken file has no picture");
            if (!l.words.empty()) check(l.shift == 1 && l.words.size() == 16 * 16 + 8 * 8, "2x and 1x");
        }
        check(seen == 3 && empty == 1, "three files asked for, three answers");
        for (int i = 0; i < 40; ++i) pack.want(i % 2 ? one : two);  // more than may wait to be taken
        for (seen = 0, pack.wait(); pack.next(l); pack.wait()) ++seen;
        check(seen == 40, "every picture comes, however many are asked for at once");
        for (int i = 0; i < 40; ++i) pack.want(one);
    }  // the pack goes while its threads load
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::filesystem::remove_all(top, ec);
    check(Pack(ps2::os::utf8(top), nullptr, 2).size() == 0, "no folder, no pictures");
}

}  // namespace

int main(int argc, char **argv) {
    hashes();
    names();
    pictures(argc == 3 && std::string(argv[1]) == "dump" ? argv[2] : "");
    levels();
    folder();
    std::printf(g_bad ? "FAIL: %d\n" : "ok: hash, names, pictures, levels and the folder\n", g_bad);
    return g_bad ? 1 : 0;
}
