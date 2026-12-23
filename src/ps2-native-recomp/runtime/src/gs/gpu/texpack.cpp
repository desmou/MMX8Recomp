#include "texpack.hpp"

#include "ps2/os.hpp"

#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace ps2::gs::texpack {

namespace {

std::uint32_t le32(const std::uint8_t *p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint64_t le64(const std::uint8_t *p) {
    std::uint64_t v;  // the machines this runs on are little endian
    std::memcpy(&v, p, 8);
    return v;
}

// ---- XXH3 ------------------------------------------------------------------------------------------------------------------
// Written again here after the reference implementation, xxHash (its steps and its table of constants), for the 64-bit result with seed 0:
//
// Copyright (C) 2012-2023 Yann Collet
// BSD 2-Clause License (https://www.opensource.org/licenses/bsd-license.php)
//
// Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions
// are met:
//    * Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
//    * Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in
//      the documentation and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
// COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
// BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
// AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT
// OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
constexpr std::uint8_t kSecret[192] = {
    0xb8, 0xfe, 0x6c, 0x39, 0x23, 0xa4, 0x4b, 0xbe, 0x7c, 0x01, 0x81, 0x2c, 0xf7, 0x21, 0xad, 0x1c, 0xde, 0xd4, 0x6d, 0xe9, 0x83, 0x90, 0x97, 0xdb,
    0x72, 0x40, 0xa4, 0xa4, 0xb7, 0xb3, 0x67, 0x1f, 0xcb, 0x79, 0xe6, 0x4e, 0xcc, 0xc0, 0xe5, 0x78, 0x82, 0x5a, 0xd0, 0x7d, 0xcc, 0xff, 0x72, 0x21,
    0xb8, 0x08, 0x46, 0x74, 0xf7, 0x43, 0x24, 0x8e, 0xe0, 0x35, 0x90, 0xe6, 0x81, 0x3a, 0x26, 0x4c, 0x3c, 0x28, 0x52, 0xbb, 0x91, 0xc3, 0x00, 0xcb,
    0x88, 0xd0, 0x65, 0x8b, 0x1b, 0x53, 0x2e, 0xa3, 0x71, 0x64, 0x48, 0x97, 0xa2, 0x0d, 0xf9, 0x4e, 0x38, 0x19, 0xef, 0x46, 0xa9, 0xde, 0xac, 0xd8,
    0xa8, 0xfa, 0x76, 0x3f, 0xe3, 0x9c, 0x34, 0x3f, 0xf9, 0xdc, 0xbb, 0xc7, 0xc7, 0x0b, 0x4f, 0x1d, 0x8a, 0x51, 0xe0, 0x4b, 0xcd, 0xb4, 0x59, 0x31,
    0xc8, 0x9f, 0x7e, 0xc9, 0xd9, 0x78, 0x73, 0x64, 0xea, 0xc5, 0xac, 0x83, 0x34, 0xd3, 0xeb, 0xc3, 0xc5, 0x81, 0xa0, 0xff, 0xfa, 0x13, 0x63, 0xeb,
    0x17, 0x0d, 0xdd, 0x51, 0xb7, 0xf0, 0xda, 0x49, 0xd3, 0x16, 0x55, 0x26, 0x29, 0xd4, 0x68, 0x9e, 0x2b, 0x16, 0xbe, 0x58, 0x7d, 0x47, 0xa1, 0xfc,
    0x8f, 0xf8, 0xb8, 0xd1, 0x7a, 0xd0, 0x31, 0xce, 0x45, 0xcb, 0x3a, 0x8f, 0x95, 0x16, 0x04, 0x28, 0xaf, 0xd7, 0xfb, 0xca, 0xbb, 0x4b, 0x40, 0x7e};

constexpr std::uint64_t kP32_1 = 0x9E3779B1u, kP32_2 = 0x85EBCA77u, kP32_3 = 0xC2B2AE3Du;
constexpr std::uint64_t kP64_1 = 0x9E3779B185EBCA87ull, kP64_2 = 0xC2B2AE3D27D4EB4Full, kP64_3 = 0x165667B19E3779F9ull, kP64_4 = 0x85EBCA77C2B2AE63ull, kP64_5 = 0x27D4EB2F165667C5ull;

std::uint64_t fold(std::uint64_t a, std::uint64_t b) {
    const unsigned __int128 m = static_cast<unsigned __int128>(a) * b;
    return static_cast<std::uint64_t>(m) ^ static_cast<std::uint64_t>(m >> 64);
}

std::uint64_t finish_short(std::uint64_t h) {
    h = (h ^ (h >> 33)) * kP64_2;
    h = (h ^ (h >> 29)) * kP64_3;
    return h ^ (h >> 32);
}

std::uint64_t finish(std::uint64_t h) {
    h = (h ^ (h >> 37)) * 0x165667919E3779F9ull;
    return h ^ (h >> 32);
}

std::uint64_t rotl(std::uint64_t v, int n) { return (v << n) | (v >> (64 - n)); }

std::uint64_t mix16(const std::uint8_t *p, const std::uint8_t *secret) { return fold(le64(p) ^ le64(secret), le64(p + 8) ^ le64(secret + 8)); }

void stripe(std::uint64_t *acc, const std::uint8_t *p, const std::uint8_t *secret) {
    std::uint64_t v[8], k[8];
    std::memcpy(v, p, 64);
    std::memcpy(k, secret, 64);
    for (int i = 0; i < 8; ++i) k[i] ^= v[i];
    for (int i = 0; i < 8; ++i) acc[i] += v[i ^ 1] + (k[i] & 0xFFFFFFFFu) * (k[i] >> 32);
}

}  // namespace

std::uint64_t xxh3(const void *data, std::size_t n) {
    const std::uint8_t *p = static_cast<const std::uint8_t *>(data);
    if (n == 0) return finish_short(le64(kSecret + 56) ^ le64(kSecret + 64));
    if (n <= 3) {
        const std::uint32_t v = (static_cast<std::uint32_t>(p[0]) << 16) | (static_cast<std::uint32_t>(p[n >> 1]) << 24) | p[n - 1] | (static_cast<std::uint32_t>(n) << 8);
        return finish_short(v ^ static_cast<std::uint64_t>(le32(kSecret) ^ le32(kSecret + 4)));
    }
    if (n <= 8) {
        std::uint64_t h = (le32(p + n - 4) + (static_cast<std::uint64_t>(le32(p)) << 32)) ^ (le64(kSecret + 8) ^ le64(kSecret + 16));
        h ^= rotl(h, 49) ^ rotl(h, 24);
        h *= 0x9FB21C651E98DF25ull;
        h ^= (h >> 35) + n;
        h *= 0x9FB21C651E98DF25ull;
        return h ^ (h >> 28);
    }
    if (n <= 16) {
        const std::uint64_t lo = le64(p) ^ (le64(kSecret + 24) ^ le64(kSecret + 32)), hi = le64(p + n - 8) ^ (le64(kSecret + 40) ^ le64(kSecret + 48));
        return finish(n + __builtin_bswap64(lo) + hi + fold(lo, hi));
    }
    if (n <= 128) {
        std::uint64_t acc = n * kP64_1;
        for (int i = static_cast<int>((n - 1) / 32); i >= 0; --i) acc += mix16(p + 16 * i, kSecret + 32 * i) + mix16(p + n - 16 * (i + 1), kSecret + 32 * i + 16);
        return finish(acc);
    }
    if (n <= 240) {
        std::uint64_t acc = n * kP64_1;
        for (std::size_t i = 0; i < 8; ++i) acc += mix16(p + 16 * i, kSecret + 16 * i);
        acc = finish(acc);
        for (std::size_t i = 8; i < n / 16; ++i) acc += mix16(p + 16 * i, kSecret + 16 * (i - 8) + 3);
        return finish(acc + mix16(p + n - 16, kSecret + 136 - 17));
    }
    std::uint64_t acc[8] = {kP32_3, kP64_1, kP64_2, kP64_3, kP64_4, kP32_2, kP64_5, kP32_1};
    const std::size_t blocks = (n - 1) / 1024;
    for (std::size_t b = 0; b < blocks; ++b) {
        for (std::size_t s = 0; s < 16; ++s) stripe(acc, p + b * 1024 + s * 64, kSecret + s * 8);
        for (int i = 0; i < 8; ++i) acc[i] = (acc[i] ^ (acc[i] >> 47) ^ le64(kSecret + 128 + 8 * i)) * kP32_1;
    }
    const std::size_t rest = (n - 1 - blocks * 1024) / 64;
    for (std::size_t s = 0; s < rest; ++s) stripe(acc, p + blocks * 1024 + s * 64, kSecret + s * 8);
    stripe(acc, p + n - 64, kSecret + 192 - 64 - 7);
    std::uint64_t h = n * kP64_1;
    for (int i = 0; i < 4; ++i) h += fold(acc[2 * i] ^ le64(kSecret + 11 + 16 * i), acc[2 * i + 1] ^ le64(kSecret + 11 + 16 * i + 8));
    return finish(h);
}

// ---- names -----------------------------------------------------------------------------------------------------------------

namespace {

bool hex(std::string_view text, std::uint64_t &out) {
    if (text.empty() || text.size() > 16) return false;
    out = 0;
    for (const char c : text) {
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return false;
        out = (out << 4) | static_cast<std::uint64_t>(d);
    }
    return true;
}

bool number(std::string_view text, std::uint32_t &out) {
    if (text.empty() || text.size() > 4) return false;
    out = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return false;
        out = out * 10 + static_cast<std::uint32_t>(c - '0');
    }
    return true;
}

// "r<width>x<height>", or as older versions wrote it the rectangle as one number: 16 bits each of left, right, top, bottom (from the low end)
bool region(std::string_view text, Name &out) {
    if (text.empty() || text[0] != 'r') return false;
    text.remove_prefix(1);
    if (const std::size_t x = text.find('x'); x != std::string_view::npos) {
        if (!number(text.substr(0, x), out.region_w) || !number(text.substr(x + 1), out.region_h)) return false;
    } else {
        std::uint64_t r;
        if (!hex(text, r)) return false;
        const std::uint32_t x0 = r & 0xFFFFu, x1 = (r >> 16) & 0xFFFFu, y0 = (r >> 32) & 0xFFFFu, y1 = static_cast<std::uint32_t>(r >> 48);
        if (x1 < x0 || y1 < y0) return false;
        out.region_w = x1 - x0;
        out.region_h = y1 - y0;
    }
    return out.region_w <= 1024 && out.region_h <= 1024;
}

}  // namespace

bool parse_name(std::string_view stem, Name &out) {
    std::string_view part[4];
    std::size_t parts = 0;
    for (std::size_t at = 0;;) {
        if (parts == 4) return false;
        const std::size_t end = stem.find('-', at);
        part[parts++] = stem.substr(at, end == std::string_view::npos ? end : end - at);
        if (end == std::string_view::npos) break;
        at = end + 1;
    }
    if (parts < 2) return false;
    Name n;
    std::uint64_t bits;
    if (part[parts - 1].size() != 8 || !hex(part[parts - 1], bits) || !hex(part[0], n.texels)) return false;
    n.bits = static_cast<std::uint32_t>(bits) & ~(1u << 14);  // the unused bit: files written by different versions have it 0 or 1
    if (parts == 3 && !region(part[1], n) && !hex(part[1], n.palette)) return false;
    if (parts == 4 && (!hex(part[1], n.palette) || !region(part[2], n))) return false;
    if (n.tw() > 10 || n.th() > 10) return false;
    out = n;
    return true;
}

// ---- pictures --------------------------------------------------------------------------------------------------------------

namespace {

constexpr std::uint32_t kMaxSide = 16384;

std::uint32_t rgba(std::uint32_t r, std::uint32_t g, std::uint32_t b, std::uint32_t a) { return r | (g << 8) | (b << 16) | (a << 24); }

// The colour half of a BC1, BC2 or BC3 block. `four`: always four colours (BC2, BC3); else the third way with three and transparent black.
void bc_colour(const std::uint8_t *p, bool four, std::uint32_t out[16]) {
    const std::uint32_t c0 = p[0] | (p[1] << 8), c1 = p[2] | (p[3] << 8), index = le32(p + 4);
    const auto r = [](std::uint32_t c) { return ((c >> 11) << 3) | (c >> 13); };
    const auto g = [](std::uint32_t c) { return (((c >> 5) & 63u) << 2) | ((c >> 9) & 3u); };
    const auto b = [](std::uint32_t c) { return ((c & 31u) << 3) | ((c >> 2) & 7u); };
    std::uint32_t e[4] = {rgba(r(c0), g(c0), b(c0), 255), rgba(r(c1), g(c1), b(c1), 255), 0, 0};
    if (four || c0 > c1) {
        e[2] = rgba((2 * r(c0) + r(c1)) / 3, (2 * g(c0) + g(c1)) / 3, (2 * b(c0) + b(c1)) / 3, 255);
        e[3] = rgba((r(c0) + 2 * r(c1)) / 3, (g(c0) + 2 * g(c1)) / 3, (b(c0) + 2 * b(c1)) / 3, 255);
    } else {
        e[2] = rgba((r(c0) + r(c1)) / 2, (g(c0) + g(c1)) / 2, (b(c0) + b(c1)) / 2, 255);
    }
    for (int i = 0; i < 16; ++i) out[i] = e[(index >> (2 * i)) & 3u];
}

void bc1(const std::uint8_t *p, std::uint32_t out[16]) { bc_colour(p, false, out); }

void bc2(const std::uint8_t *p, std::uint32_t out[16]) {
    bc_colour(p + 8, true, out);
    const std::uint64_t a = le64(p);
    for (int i = 0; i < 16; ++i) out[i] = (out[i] & 0xFFFFFFu) | (static_cast<std::uint32_t>((a >> (4 * i)) & 15u) * 17u << 24);
}

void bc3(const std::uint8_t *p, std::uint32_t out[16]) {
    bc_colour(p + 8, true, out);
    const std::uint32_t a0 = p[0], a1 = p[1];
    std::uint32_t a[8] = {a0, a1, 0, 0, 0, 0, 0, 255};
    if (a0 > a1)
        for (std::uint32_t i = 1; i < 7; ++i) a[i + 1] = ((7 - i) * a0 + i * a1) / 7;
    else
        for (std::uint32_t i = 1; i < 5; ++i) a[i + 1] = ((5 - i) * a0 + i * a1) / 5;
    const std::uint64_t index = le64(p) >> 16;
    for (int i = 0; i < 16; ++i) out[i] = (out[i] & 0xFFFFFFu) | (a[(index >> (3 * i)) & 7u] << 24);
}

// BC7. Which of two parts a texel belongs to (one bit each), and of three (two bits each); the texels whose index has one bit less.
constexpr std::uint16_t kParts2[64] = {
    0xcccc, 0x8888, 0xeeee, 0xecc8, 0xc880, 0xfeec, 0xfec8, 0xec80, 0xc800, 0xffec, 0xfe80, 0xe800, 0xffe8, 0xff00, 0xfff0, 0xf000, 0xf710, 0x008e, 0x7100, 0x08ce, 0x008c, 0x7310,
    0x3100, 0x8cce, 0x088c, 0x3110, 0x6666, 0x366c, 0x17e8, 0x0ff0, 0x718e, 0x399c, 0xaaaa, 0xf0f0, 0x5a5a, 0x33cc, 0x3c3c, 0x55aa, 0x9696, 0xa55a, 0x73ce, 0x13c8, 0x324c, 0x3bdc,
    0x6996, 0xc33c, 0x9966, 0x0660, 0x0272, 0x04e4, 0x4e40, 0x2720, 0xc936, 0x936c, 0x39c6, 0x639c, 0x9336, 0x9cc6, 0x817e, 0xe718, 0xccf0, 0x0fcc, 0x7744, 0xee22};
constexpr std::uint32_t kParts3[64] = {
    0xaa685050, 0x6a5a5040, 0x5a5a4200, 0x5450a0a8, 0xa5a50000, 0xa0a05050, 0x5555a0a0, 0x5a5a5050, 0xaa550000, 0xaa555500, 0xaaaa5500, 0x90909090, 0x94949494,
    0xa4a4a4a4, 0xa9a59450, 0x2a0a4250, 0xa5945040, 0x0a425054, 0xa5a5a500, 0x55a0a0a0, 0xa8a85454, 0x6a6a4040, 0xa4a45000, 0x1a1a0500, 0x0050a4a4, 0xaaa59090,
    0x14696914, 0x69691400, 0xa08585a0, 0xaa821414, 0x50a4a450, 0x6a5a0200, 0xa9a58000, 0x5090a0a8, 0xa8a09050, 0x24242424, 0x00aa5500, 0x24924924, 0x24499224,
    0x50a50a50, 0x500aa550, 0xaaaa4444, 0x66660000, 0xa5a0a5a0, 0x50a050a0, 0x69286928, 0x44aaaa44, 0x66666600, 0xaa444444, 0x54a854a8, 0x95809580, 0x96969600,
    0xa85454a8, 0x80959580, 0xaa141414, 0x96960000, 0xaaaa1414, 0xa05050a0, 0xa0a5a5a0, 0x96000000, 0x40804080, 0xa9a8a9a8, 0xaaaaaa44, 0x2a4a5254};
constexpr std::uint8_t kAnchor2[64] = {15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2, 8, 2, 2, 8, 8, 15, 2, 8, 2, 2, 8, 8, 2, 2,
                                       15, 15, 6, 8, 2, 8, 15, 15, 2, 8, 2, 2, 2, 15, 15, 6, 6, 2, 6, 8, 15, 15, 2, 2, 15, 15, 15, 15, 15, 2, 2, 15};
constexpr std::uint8_t kAnchor3a[64] = {3, 3, 15, 15, 8, 3, 15, 15, 8, 8, 6, 6, 6, 5, 3, 3, 3, 3, 8, 15, 3, 3, 6, 10, 5, 8, 8, 6, 8, 5, 15, 15,
                                        8, 15, 3, 5, 6, 10, 8, 15, 15, 3, 15, 5, 15, 15, 15, 15, 3, 15, 5, 5, 5, 8, 5, 10, 5, 10, 8, 13, 15, 12, 3, 3};
constexpr std::uint8_t kAnchor3b[64] = {15, 8, 8, 3, 15, 15, 3, 8, 15, 15, 15, 15, 15, 15, 15, 8, 15, 8, 15, 3, 15, 8, 15, 8, 3, 15, 6, 10, 15, 15, 10, 8,
                                        15, 3, 15, 10, 10, 8, 9, 10, 6, 15, 8, 15, 3, 6, 6, 8, 15, 3, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 3, 15, 15, 8};
constexpr std::uint8_t kWeights[5][16] = {{}, {}, {0, 21, 43, 64}, {0, 9, 18, 27, 37, 46, 55, 64}, {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64}};

struct Bc7Mode {
    std::uint8_t parts, part_bits, rotation, selector, colour, alpha, own_low, shared_low, index, index2;
};
constexpr Bc7Mode kModes[8] = {{3, 4, 0, 0, 4, 0, 1, 0, 3, 0}, {2, 6, 0, 0, 6, 0, 0, 1, 3, 0}, {3, 6, 0, 0, 5, 0, 0, 0, 2, 0}, {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
                               {1, 0, 2, 1, 5, 6, 0, 0, 2, 3}, {1, 0, 2, 0, 7, 8, 0, 0, 2, 2}, {1, 0, 0, 0, 7, 7, 1, 0, 4, 0}, {2, 6, 0, 0, 5, 5, 1, 0, 2, 0}};

struct Bits {
    std::uint64_t lo, hi;
    std::uint32_t take(int n) {
        if (!n) return 0;
        const std::uint32_t v = static_cast<std::uint32_t>(lo & ((1ull << n) - 1));
        lo = (lo >> n) | (hi << (64 - n));
        hi >>= n;
        return v;
    }
};

void bc7(const std::uint8_t *p, std::uint32_t out[16]) {
    int m = 0;
    while (m < 8 && !(p[0] & (1u << m))) ++m;
    if (m == 8) {  // not a mode: transparent black
        std::fill(out, out + 16, 0u);
        return;
    }
    const Bc7Mode &mode = kModes[m];
    Bits bits{le64(p), le64(p + 8)};
    bits.take(m + 1);
    const std::uint32_t part = bits.take(mode.part_bits), rotation = bits.take(mode.rotation), selector = bits.take(mode.selector);
    std::uint32_t e[3][2][4] = {};
    for (int c = 0; c < 3; ++c)
        for (int s = 0; s < mode.parts; ++s)
            for (int k = 0; k < 2; ++k) e[s][k][c] = bits.take(mode.colour);
    for (int s = 0; s < mode.parts; ++s)
        for (int k = 0; k < 2; ++k) e[s][k][3] = bits.take(mode.alpha);
    int colour = mode.colour, alpha = mode.alpha;
    if (mode.own_low || mode.shared_low) {
        for (int s = 0; s < mode.parts; ++s) {
            std::uint32_t low[2];
            low[0] = bits.take(1);
            low[1] = mode.shared_low ? low[0] : bits.take(1);
            for (int k = 0; k < 2; ++k)
                for (int c = 0; c < 4; ++c) e[s][k][c] = (e[s][k][c] << 1) | low[k];
        }
        ++colour;
        if (alpha) ++alpha;
    }
    for (int s = 0; s < mode.parts; ++s)
        for (int k = 0; k < 2; ++k)
            for (int c = 0; c < 4; ++c) {
                const int n = c == 3 ? alpha : colour;
                e[s][k][c] = n == 0 ? 255u : ((e[s][k][c] << (8 - n)) | (e[s][k][c] >> (2 * n - 8)));
            }
    const auto part_of = [&](int i) { return mode.parts == 2 ? (kParts2[part] >> i) & 1u : mode.parts == 3 ? (kParts3[part] >> (2 * i)) & 3u : 0u; };
    const auto anchor = [&](int i) {
        return i == 0 || (mode.parts == 2 && i == kAnchor2[part]) || (mode.parts == 3 && (i == kAnchor3a[part] || i == kAnchor3b[part]));
    };
    std::uint32_t first[16], second[16] = {};
    for (int i = 0; i < 16; ++i) first[i] = bits.take(mode.index - (anchor(i) ? 1 : 0));
    if (mode.index2)
        for (int i = 0; i < 16; ++i) second[i] = bits.take(mode.index2 - (i == 0 ? 1 : 0));
    for (int i = 0; i < 16; ++i) {
        std::uint32_t wc = kWeights[mode.index][first[i]], wa = mode.index2 ? kWeights[mode.index2][second[i]] : wc;
        if (selector) std::swap(wc, wa);
        const auto &q = e[part_of(i)];
        std::uint32_t v[4];
        for (int c = 0; c < 4; ++c) {
            const std::uint32_t w = c == 3 ? wa : wc;
            v[c] = ((64 - w) * q[0][c] + w * q[1][c] + 32) >> 6;
        }
        if (rotation) std::swap(v[3], v[rotation - 1]);
        out[i] = rgba(v[0], v[1], v[2], v[3]);
    }
}

// The average of each square of four texels, each channel on its own (alpha too: what it means is the game's affair).
void half(const std::uint32_t *from, std::uint32_t w, std::uint32_t h, std::uint32_t *to) {
    for (std::uint32_t y = 0; y < h / 2; ++y) {
        const std::uint32_t *a = from + static_cast<std::size_t>(2 * y) * w, *b = a + w;
        std::uint32_t *o = to + static_cast<std::size_t>(y) * (w / 2);
        for (std::uint32_t x = 0; x < w / 2; ++x) {
            constexpr std::uint32_t kEven = 0x00FF00FFu;
            const std::uint32_t p = a[2 * x], q = a[2 * x + 1], r = b[2 * x], s = b[2 * x + 1];
            const std::uint32_t even = (p & kEven) + (q & kEven) + (r & kEven) + (s & kEven) + 0x00020002u;
            const std::uint32_t odd = ((p >> 8) & kEven) + ((q >> 8) & kEven) + ((r >> 8) & kEven) + ((s >> 8) & kEven) + 0x00020002u;
            o[x] = ((even >> 2) & kEven) | (((odd >> 2) & kEven) << 8);
        }
    }
}

// Any size to any other, between the four nearest texels: for pictures that are not a power of two times the game's texture.
Picture stretch(const Picture &from, std::uint32_t w, std::uint32_t h) {
    Picture out{w, h, std::vector<std::uint32_t>(static_cast<std::size_t>(w) * h)};
    const float sx = static_cast<float>(from.width) / static_cast<float>(w), sy = static_cast<float>(from.height) / static_cast<float>(h);
    for (std::uint32_t y = 0; y < h; ++y) {
        const float fy = std::clamp((static_cast<float>(y) + 0.5f) * sy - 0.5f, 0.0f, static_cast<float>(from.height - 1));
        const std::uint32_t y0 = static_cast<std::uint32_t>(fy), y1 = std::min(y0 + 1, from.height - 1);
        for (std::uint32_t x = 0; x < w; ++x) {
            const float fx = std::clamp((static_cast<float>(x) + 0.5f) * sx - 0.5f, 0.0f, static_cast<float>(from.width - 1));
            const std::uint32_t x0 = static_cast<std::uint32_t>(fx), x1 = std::min(x0 + 1, from.width - 1);
            const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
            const auto at = [&](std::uint32_t px, std::uint32_t py) { return from.words[static_cast<std::size_t>(py) * from.width + px]; };
            const std::uint32_t c[4] = {at(x0, y0), at(x1, y0), at(x0, y1), at(x1, y1)};
            const float t[4] = {(1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty};
            std::uint32_t word = 0;
            for (int s = 0; s < 32; s += 8) {
                float v = 0.5f;
                for (int k = 0; k < 4; ++k) v += static_cast<float>((c[k] >> s) & 255u) * t[k];
                word |= static_cast<std::uint32_t>(std::min(v, 255.0f)) << s;
            }
            out.words[static_cast<std::size_t>(y) * w + x] = word;
        }
    }
    return out;
}

}  // namespace

bool read_dds(const std::uint8_t *data, std::size_t size, Picture &out) {
    if (size < 128 || std::memcmp(data, "DDS ", 4) != 0 || le32(data + 4) != 124) return false;
    const std::uint32_t h = le32(data + 12), w = le32(data + 16), flags = le32(data + 80), four = le32(data + 84), depth = le32(data + 88);
    if (!w || !h || w > kMaxSide || h > kMaxSide) return false;
    const auto code = [](const char *t) { return le32(reinterpret_cast<const std::uint8_t *>(t)); };
    std::size_t at = 128, block_bytes = 0, texel_bytes = 0;
    void (*block)(const std::uint8_t *, std::uint32_t *) = nullptr;
    std::uint32_t mask[4] = {le32(data + 92), le32(data + 96), le32(data + 100), (flags & 1u) ? le32(data + 104) : 0u};
    if (flags & 4u) {
        std::uint32_t format = 0;
        if (four == code("DX10")) {
            if (size < 148) return false;
            format = le32(data + 128);
            at = 148;
        }
        if (four == code("DXT1") || format == 71 || format == 72) block = bc1, block_bytes = 8;
        else if (four == code("DXT2") || four == code("DXT3") || format == 74 || format == 75) block = bc2, block_bytes = 16;
        else if (four == code("DXT4") || four == code("DXT5") || format == 77 || format == 78) block = bc3, block_bytes = 16;
        else if (format == 98 || format == 99) block = bc7, block_bytes = 16;
        else if (format == 28 || format == 29) texel_bytes = 4, mask[0] = 0xFFu, mask[1] = 0xFF00u, mask[2] = 0xFF0000u, mask[3] = 0xFF000000u;
        else if (format == 87 || format == 91) texel_bytes = 4, mask[0] = 0xFF0000u, mask[1] = 0xFF00u, mask[2] = 0xFFu, mask[3] = 0xFF000000u;
        else if (format == 88 || format == 93) texel_bytes = 4, mask[0] = 0xFF0000u, mask[1] = 0xFF00u, mask[2] = 0xFFu, mask[3] = 0u;
        else return false;
    } else if ((flags & 0x40u) && (depth == 32 || depth == 24)) {
        texel_bytes = depth / 8;
    } else {
        return false;
    }
    out.width = w;
    out.height = h;
    if (block) {
        const std::size_t across = (w + 3) / 4, down = (h + 3) / 4;
        if (size - at < across * down * block_bytes) return false;
        out.words.resize(static_cast<std::size_t>(w) * h);
        for (std::size_t by = 0; by < down; ++by)
            for (std::size_t bx = 0; bx < across; ++bx) {
                std::uint32_t t[16];
                block(data + at + (by * across + bx) * block_bytes, t);
                for (std::size_t y = by * 4; y < std::min<std::size_t>(by * 4 + 4, h); ++y)
                    for (std::size_t x = bx * 4; x < std::min<std::size_t>(bx * 4 + 4, w); ++x) out.words[y * w + x] = t[(y & 3) * 4 + (x & 3)];
            }
        return true;
    }
    int shift[4];
    for (int c = 0; c < 4; ++c) {  // whole bytes only
        shift[c] = 0;
        if (!mask[c] && c == 3) continue;
        while (shift[c] < 32 && (mask[c] >> shift[c]) != 0xFFu) shift[c] += 8;
        if (shift[c] >= static_cast<int>(texel_bytes) * 8) return false;
    }
    if (size - at < static_cast<std::size_t>(w) * h * texel_bytes) return false;
    out.words.resize(static_cast<std::size_t>(w) * h);
    for (std::size_t i = 0; i < out.words.size(); ++i) {
        std::uint8_t t[4] = {};
        std::memcpy(t, data + at + i * texel_bytes, texel_bytes);
        const std::uint32_t v = le32(t);
        out.words[i] = rgba((v >> shift[0]) & 255u, (v >> shift[1]) & 255u, (v >> shift[2]) & 255u, mask[3] ? (v >> shift[3]) & 255u : 255u);
    }
    return true;
}

void build_levels(Picture &&from, std::uint32_t width, std::uint32_t height, std::uint32_t max_shift, std::uint32_t &shift, std::vector<std::uint32_t> &words) {
    shift = 0;
    while (shift < max_shift && ((width << shift) < from.width || (height << shift) < from.height)) ++shift;
    const std::uint32_t w = width << shift, h = height << shift;
    while (from.width >= 2 * w && from.height >= 2 * h && !(from.width & 1u) && !(from.height & 1u)) {
        half(from.words.data(), from.width, from.height, from.words.data());  // in place: each result lies before the texels it is made from
        from.width /= 2;
        from.height /= 2;
        from.words.resize(static_cast<std::size_t>(from.width) * from.height);
    }
    if (from.width != w || from.height != h) from = stretch(from, w, h);
    std::size_t total = 0;
    for (std::uint32_t s = 0; s <= shift; ++s) total += (static_cast<std::size_t>(width) << s) * (static_cast<std::size_t>(height) << s);
    words = std::move(from.words);
    words.resize(total);
    std::size_t at = 0;
    for (std::uint32_t s = shift; s > 0; --s) {
        const std::size_t n = (static_cast<std::size_t>(width) << s) * (static_cast<std::size_t>(height) << s);
        half(words.data() + at, width << s, height << s, words.data() + at + n);
        at += n;
    }
}

// ---- the folder and the threads ----------------------------------------------------------------------------------------------

namespace {
struct NameHash {
    std::size_t operator()(const Name &n) const {
        std::uint64_t h = n.texels ^ rotl(n.palette, 21);
        h ^= (static_cast<std::uint64_t>(n.bits) | (static_cast<std::uint64_t>(n.region_w) << 32) | (static_cast<std::uint64_t>(n.region_h) << 48)) * kP64_1;
        return static_cast<std::size_t>(h ^ (h >> 32));
    }
};
}  // namespace

struct Pack::State {
    struct File {
        Name name;
        std::filesystem::path path;
        bool png;
    };
    std::vector<File> files;
    std::unordered_map<Name, int, NameHash> index;
    bool sizes[64][11][11] = {};
    PngReader png = nullptr;
    std::uint32_t max_shift = 0;
    // shared with the threads
    std::mutex mutex;
    std::condition_variable work, done;
    std::deque<int> wanted;
    std::deque<Loaded> loaded;
    int loading = 0, threads = 0;
    bool stop = false;

    static constexpr std::size_t kMaxLoaded = 8;  // pictures waiting to be taken: more would only fill the memory
    static constexpr int kMaxThreads = 3;

    Loaded load(int entry) const {
        const File &f = files[static_cast<std::size_t>(entry)];
        Loaded out;
        out.entry = entry;
        const std::string path = os::utf8(f.path);
        Picture p;
        bool ok = false;
        try {
            if (f.png) {
                ok = png && png(path, p.width, p.height, p.words);
            } else if (std::FILE *file = os::open(path, "rb")) {
                std::error_code ec;
                const std::uintmax_t size = std::filesystem::file_size(f.path, ec);
                if (!ec && size <= (1ull << 30)) {
                    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
                    ok = std::fread(bytes.data(), 1, bytes.size(), file) == bytes.size() && read_dds(bytes.data(), bytes.size(), p);
                }
                std::fclose(file);
            }
            if (ok) build_levels(std::move(p), f.name.width(), f.name.height(), max_shift, out.shift, out.words);
        } catch (const std::exception &) {  // no memory for it
            out.words.clear();
            ok = false;
        }
        if (!ok) std::fprintf(stderr, "[textures] cannot read %s (.dds with BC1, BC2, BC3, BC7 or plain colours, and .png with 8 bits a channel, work): the game's own texture stays\n", path.c_str());
        return out;
    }

    void run() {
        std::unique_lock<std::mutex> lock(mutex);
        for (;;) {
            work.wait(lock, [&] { return stop || (!wanted.empty() && loaded.size() < kMaxLoaded); });
            if (stop) return;
            const int entry = wanted.front();
            wanted.pop_front();
            ++loading;
            lock.unlock();
            Loaded l = load(entry);
            lock.lock();
            --loading;
            loaded.push_back(std::move(l));
            done.notify_all();
        }
    }
};

Pack::Pack(const std::string &folder, PngReader png, std::uint32_t max_shift) : state_(std::make_shared<State>()) {
    State &s = *state_;
    s.png = png;
    s.max_shift = max_shift;
    std::error_code ec;
    using Walk = std::filesystem::recursive_directory_iterator;
    for (Walk it(os::path(folder), std::filesystem::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        const auto lower = [](std::string t) {
            for (char &c : t)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
            return t;
        };
        if (it->is_directory(e)) {
            if (lower(os::utf8(it->path().filename())) == "dumps") it.disable_recursion_pending();
            continue;
        }
        const std::string kind = lower(os::utf8(it->path().extension()));
        Name name;
        if ((kind != ".dds" && kind != ".png") || !parse_name(os::utf8(it->path().stem()), name)) continue;
        s.files.push_back({name, it->path(), kind == ".png"});
    }
    // two files for one texture (two packs in the folder, say): the first in the order of their paths, whatever order the system lists them in
    std::sort(s.files.begin(), s.files.end(), [](const State::File &a, const State::File &b) { return a.path < b.path; });
    for (std::size_t i = 0; i < s.files.size(); ++i) {
        const Name &n = s.files[i].name;
        s.index.emplace(n, static_cast<int>(i));
        s.sizes[n.psm()][n.tw()][n.th()] = true;
    }
}

Pack::~Pack() {
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->stop = true;
    state_->work.notify_all();
}

std::size_t Pack::size() const { return state_->files.size(); }
const Name &Pack::name(int entry) const { return state_->files[static_cast<std::size_t>(entry)].name; }

int Pack::find(const Name &name) const {
    const auto it = state_->index.find(name);
    return it == state_->index.end() ? -1 : it->second;
}

bool Pack::has_size(std::uint32_t psm, std::uint32_t tw, std::uint32_t th) const { return psm < 64 && tw < 11 && th < 11 && state_->sizes[psm][tw][th]; }

void Pack::want(int entry) {
    std::lock_guard<std::mutex> lock(state_->mutex);
    state_->wanted.push_back(entry);
#ifndef __EMSCRIPTEN__
    if (state_->threads < State::kMaxThreads && state_->threads < static_cast<int>(state_->wanted.size()) + state_->loading) {
        ++state_->threads;
        std::thread([s = state_] { s->run(); }).detach();
    }
    state_->work.notify_one();
#endif
}

bool Pack::next(Loaded &out) {
    std::lock_guard<std::mutex> lock(state_->mutex);
#ifdef __EMSCRIPTEN__
    if (!state_->wanted.empty()) {  // no threads there: one picture a call
        state_->loaded.push_back(state_->load(state_->wanted.front()));
        state_->wanted.pop_front();
    }
#endif
    if (state_->loaded.empty()) return false;
    out = std::move(state_->loaded.front());
    state_->loaded.pop_front();
    state_->work.notify_one();
    return true;
}

void Pack::wait() {
#ifndef __EMSCRIPTEN__
    std::unique_lock<std::mutex> lock(state_->mutex);
    state_->done.wait(lock, [&] { return state_->loaded.size() >= State::kMaxLoaded || (state_->wanted.empty() && !state_->loading); });
#endif
}

}  // namespace ps2::gs::texpack
