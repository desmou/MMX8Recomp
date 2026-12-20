// Button prompts (included by gpu.cpp inside its unnamed namespace): the game's button icons drawn as another controller's.
//
// The game folder's buttons.txt names the game's icons: "icon <hash> <button>", the hash (index_hash) of the texel indices of the
// rectangle a 2D piece reads, which is the same wherever and whenever the game draws that icon. "<upper>/<lower>" names two buttons one
// above the other in one rectangle, its upper and lower half (Galerians: Ash draws L2 over L1 as one piece). A last word "untinted" says
// the game colours that icon with the piece's vertex colour (Mega Man X7 draws white symbols in red, blue, pink and green): the picture
// brings its own colours, so the piece draws it with a neutral vertex colour (0x80), its alpha kept. While a style other than the game's
// own is chosen (ps2::g_options.button_prompts; automatic follows the controller in port 1), a piece that reads such a rectangle
// reads a picture of that button instead: Kenney's vector art (button_art.inc) drawn at the inner resolution, fitted into the box of
// the game's icon, in the decoded-texture buffer (the high-definition path of fetch_at in gs.wgsl). The piece keeps its place,
// colour, blending and drawing order; only its texture changes. The game's textures are read from the processor's copy of graphics
// memory (g_state_vram_1x, g_icon_mirror), and what a rectangle holds is remembered until an upload writes one of its pages.
//
// PS2_ICON_SURVEY=<dir> (measuring aid): every small 2D piece with a palette texture the game draws is written once to <dir> as a PNG
// named by that hash, with a line in <dir>/survey.txt (frame, texture page, the rectangle it reads). That is how the icons were found.
namespace buttons {

#include "button_art.inc"

bool palette_format(std::uint32_t tpsm) { return tpsm == PSMT8 || tpsm == PSMT8H || tpsm == PSMT4 || tpsm == PSMT4HL || tpsm == PSMT4HH; }

// The texels a 2D piece reads: [r0, r2] x [r1, r3]. A piece is a sprite or half of an upright rectangle drawn as two triangles (one
// corner shares its x with another and its y with the third, as Mega Man X8 draws its menus and status bars), with texel coordinates
// (FST): each half's corners span the whole rectangle's texels.
bool exact_rect(const std::uint32_t *setup, const Vertex *v, int count, std::uint32_t prim, bool fst, int r[4]) {
    if (!fst) return false;
    if (prim >= 3 && prim <= 5) {
        if (count < 3) return false;
        const bool upright = (v[0].x == v[1].x || v[1].x == v[2].x || v[2].x == v[0].x) && (v[0].y == v[1].y || v[1].y == v[2].y || v[2].y == v[0].y);
        if (!upright) return false;
    } else if (prim != 6 || count < 2) {
        return false;
    }
    float u0, v0, u1, v1;
    if (!texel_extent(setup, v, count, prim, fst, u0, v0, u1, v1)) return false;
    r[0] = static_cast<int>(std::floor(u0 + 0.01f));
    r[1] = static_cast<int>(std::floor(v0 + 0.01f));
    r[2] = static_cast<int>(std::ceil(u1 - 0.01f)) - 1;
    r[3] = static_cast<int>(std::ceil(v1 - 0.01f)) - 1;
    const int tw = 1 << (setup[15] & 0xFFu), th = 1 << (setup[15] >> 8);
    return r[0] >= 0 && r[1] >= 0 && r[2] >= r[0] && r[3] >= r[1] && r[2] < tw && r[3] < th;
}

// FNV-1a over the size and the texel indices of the rectangle, from the processor's copy of graphics memory
std::uint64_t index_hash(const std::uint32_t *setup, const int r[4]) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const auto add = [&](std::uint32_t v) {
        h ^= v;
        h *= 0x100000001b3ull;
    };
    add(static_cast<std::uint32_t>(r[2] - r[0] + 1));
    add(static_cast<std::uint32_t>(r[3] - r[1] + 1));
    for (int y = r[1]; y <= r[3]; ++y)
        for (int x = r[0]; x <= r[2]; ++x) add(read_pixel_1x(setup + 25, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y)));
    return h;
}

// The rectangle's texels as RGBA bytes (the palette as the game has it loaded now)
void texels_rgba(const std::uint32_t *setup, const int r[4], std::vector<std::uint8_t> &rgba) {
    const int w = r[2] - r[0] + 1, h = r[3] - r[1] + 1;
    if (g_dump_clut.size() < kClutSlots) g_dump_clut.assign(kClutSlots, {});
    rgba.assign(static_cast<std::size_t>(w) * h * 4, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const std::uint32_t c = convert_texel_1x(setup, read_pixel_1x(setup + 25, static_cast<std::uint32_t>(r[0] + x), static_cast<std::uint32_t>(r[1] + y)));
            std::uint8_t *p = rgba.data() + (static_cast<std::size_t>(y) * w + x) * 4;
            p[0] = static_cast<std::uint8_t>(c);
            p[1] = static_cast<std::uint8_t>(c >> 8);
            p[2] = static_cast<std::uint8_t>(c >> 16);
            const std::uint32_t a = c >> 24;
            p[3] = a >= 128u ? 255u : static_cast<std::uint8_t>(a * 2u);
        }
}

// ---- the survey (PS2_ICON_SURVEY)

bool g_survey = false;
std::string g_survey_dir;
std::unordered_set<std::uint64_t> g_surveyed;

void survey(const std::uint32_t *setup, const Vertex *v, int count, std::uint32_t prim, bool fst) {
    if (!(setup[0] & 2u) || !palette_format(setup[14]) || g_state_vram_1x.size() < kMemorySize || g_swizzle.empty()) return;
    int r[4];
    if (!exact_rect(setup, v, count, prim, fst, r)) return;
    const int w = r[2] - r[0] + 1, h = r[3] - r[1] + 1;
    if (w < 6 || h < 6 || w > 64 || h > 64) return;
    flush_pending_vram_copies();
    const std::uint64_t key = index_hash(setup, r);
    if (!g_surveyed.insert(key).second) return;
    std::vector<std::uint8_t> rgba;
    texels_rgba(setup, r, rgba);
    char name[64];
    std::snprintf(name, sizeof name, "%016llx.png", static_cast<unsigned long long>(key));
    write_png_rgba(os::utf8(os::path(g_survey_dir) / name), static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h), rgba.data());
    if (std::FILE *f = os::open(os::utf8(os::path(g_survey_dir) / "survey.txt").c_str(), "ab")) {
        std::fprintf(f, "%016llx %dx%d frame %llu tbp %X tbw %u psm %X uv %d,%d-%d,%d csa %u\n", static_cast<unsigned long long>(key), w, h,
                     static_cast<unsigned long long>(frame_count()), setup[12], setup[13], setup[14], r[0], r[1], r[2], r[3], setup[17]);
        std::fclose(f);
    }
}

// ---- drawing the art

struct Pt {
    float x, y;
};
using Contour = std::vector<Pt>;

// A path of moves, lines and quadratic curves (each letter may be followed by several sets of numbers) as closed contours of points,
// each curve as `steps` lines.
std::vector<Contour> parse(const char *d, int steps) {
    std::vector<Contour> out;
    const char *p = d;
    char cmd = 0;
    Pt at{0.0f, 0.0f};
    const auto number = [&](float &value) {
        while (*p == ' ' || *p == ',') ++p;
        if (!*p || std::isalpha(static_cast<unsigned char>(*p))) return false;
        char *end = nullptr;
        value = std::strtof(p, &end);
        if (end == p) return false;
        p = end;
        return true;
    };
    for (;;) {
        while (*p == ' ' || *p == ',') ++p;
        if (!*p) break;
        if (std::isalpha(static_cast<unsigned char>(*p))) cmd = *p++;
        float x, y, cx, cy;
        if (cmd == 'M') {
            if (!number(x) || !number(y)) break;
            at = {x, y};
            out.push_back({at});
            cmd = 'L';  // more numbers after a move are lines
        } else if (cmd == 'L') {
            if (!number(x) || !number(y)) break;
            if (out.empty()) out.push_back({at});
            at = {x, y};
            out.back().push_back(at);
        } else if (cmd == 'Q') {
            if (!number(cx) || !number(cy) || !number(x) || !number(y)) break;
            if (out.empty()) out.push_back({at});
            for (int i = 1; i <= steps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(steps), a = (1 - t) * (1 - t), b = 2 * (1 - t) * t, c = t * t;
                out.back().push_back({a * at.x + b * cx + c * x, a * at.y + b * cy + c * y});
            }
            at = {x, y};
        } else {
            break;
        }
    }
    return out;
}

// Even-odd coverage (0 to 1) of the contours (in pixels) on a w x h grid: 16 rows of samples per pixel, each crossed exactly.
void coverage(const std::vector<Contour> &contours, int w, int h, std::vector<float> &cov) {
    cov.assign(static_cast<std::size_t>(w) * h, 0.0f);
    constexpr int kRows = 16;
    constexpr float kWeight = 1.0f / kRows;
    std::vector<float> xs;
    for (int y = 0; y < h; ++y) {
        float *row = cov.data() + static_cast<std::size_t>(y) * w;
        for (int s = 0; s < kRows; ++s) {
            const float sy = static_cast<float>(y) + (static_cast<float>(s) + 0.5f) * kWeight;
            xs.clear();
            for (const Contour &c : contours)
                for (std::size_t i = 0, n = c.size(); i < n; ++i) {
                    const Pt a = c[i], b = c[(i + 1) % n];
                    if ((a.y <= sy) != (b.y <= sy)) xs.push_back(a.x + (sy - a.y) / (b.y - a.y) * (b.x - a.x));
                }
            std::sort(xs.begin(), xs.end());
            for (std::size_t i = 0; i + 1 < xs.size(); i += 2) {
                const float x0 = std::clamp(xs[i], 0.0f, static_cast<float>(w)), x1 = std::clamp(xs[i + 1], 0.0f, static_cast<float>(w));
                if (x1 <= x0) continue;
                const int i0 = static_cast<int>(x0), i1 = static_cast<int>(x1);
                if (i0 == i1) {
                    row[std::min(i0, w - 1)] += (x1 - x0) * kWeight;
                    continue;
                }
                row[i0] += (static_cast<float>(i0 + 1) - x0) * kWeight;
                for (int x = i0 + 1; x < i1; ++x) row[x] += kWeight;
                if (i1 < w) row[i1] += (x1 - static_cast<float>(i1)) * kWeight;
            }
        }
    }
}

const Art *find_art(int style, const std::string &button) {
    for (const Art &a : kArt)
        if (a.style == style && button == a.button) return &a;
    return nullptr;
}

// The art fitted into the box [bx0, bx1) x [by0, by1) of a w x h picture (keeping its shape, in the middle of the box), as texel words
// (alpha 0x80 opaque). The holes the shapes cut (the symbol of a face button) are filled with a dark backing, so the button reads the
// same over any background.
// px: picture texels per texel of the game's icon. The picture gets a soft dark rim one game texel wide, as the game's own icons have,
// so a light button stays readable over a light background; the art is fitted inside the box less that rim.
void paint(const Art &art, int w, int h, float bx0, float by0, float bx1, float by1, int px, std::vector<std::uint32_t> &out) {
    const float rim = static_cast<float>(px);
    if (bx1 - bx0 > 4 * rim && by1 - by0 > 4 * rim) bx0 += rim, by0 += rim, bx1 -= rim, by1 -= rim;
    const int steps = std::clamp(static_cast<int>(std::max(bx1 - bx0, by1 - by0) / 4.0f), 4, 24);
    std::vector<Contour> layers[2];
    float ax0 = 1e9f, ay0 = 1e9f, ax1 = -1e9f, ay1 = -1e9f;
    for (int l = 0; l < art.layers; ++l) {
        layers[l] = parse(art.layer[l].path, steps);
        for (const Contour &c : layers[l])
            for (const Pt &q : c) ax0 = std::min(ax0, q.x), ay0 = std::min(ay0, q.y), ax1 = std::max(ax1, q.x), ay1 = std::max(ay1, q.y);
    }
    out.assign(static_cast<std::size_t>(w) * h, 0u);
    if (!(ax1 > ax0) || !(ay1 > ay0)) return;
    const float scale = std::min((bx1 - bx0) / (ax1 - ax0), (by1 - by0) / (ay1 - ay0));
    const float ox = (bx0 + bx1) * 0.5f - (ax0 + ax1) * 0.5f * scale, oy = (by0 + by1) * 0.5f - (ay0 + ay1) * 0.5f * scale;
    for (auto &layer : layers)
        for (Contour &c : layer)
            for (Pt &q : c) q = {ox + q.x * scale, oy + q.y * scale};
    const std::size_t n = static_cast<std::size_t>(w) * h;
    std::vector<float> r(n, 0.0f), g(n, 0.0f), b(n, 0.0f), a(n, 0.0f), cov, solid(n, 0.0f);
    // the backing: each contour of the first layer filled on its own, together (no holes)
    for (const Contour &c : layers[0]) {
        coverage({c}, w, h, cov);
        for (std::size_t i = 0; i < n; ++i) solid[i] = std::max(solid[i], std::min(cov[i], 1.0f));
    }
    constexpr float kBack = 0x22 / 255.0f;
    for (std::size_t i = 0; i < n; ++i) r[i] = g[i] = b[i] = kBack * solid[i], a[i] = solid[i];
    for (int l = 0; l < art.layers; ++l) {
        coverage(layers[l], w, h, cov);
        const std::uint32_t rgb = art.layer[l].rgb;
        const float lr = static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f, lg = static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f, lb = static_cast<float>(rgb & 0xFFu) / 255.0f;
        for (std::size_t i = 0; i < n; ++i) {
            const float c = std::min(cov[i], 1.0f);
            r[i] = lr * c + r[i] * (1 - c), g[i] = lg * c + g[i] * (1 - c), b[i] = lb * c + b[i] * (1 - c), a[i] = c + a[i] * (1 - c);
        }
    }
    // the rim: the picture's coverage spread over a disc of the rim's radius, softened at its edge, under the picture
    constexpr float kRim = 0x10 / 255.0f, kRimAlpha = 0.8f;
    const int reach = static_cast<int>(std::ceil(rim)) + 1;
    std::vector<float> spread(n, 0.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float m = 0.0f;
            for (int dy = -reach; dy <= reach && m < 1.0f; ++dy) {
                const int yy = y + dy;
                if (yy < 0 || yy >= h) continue;
                for (int dx = -reach; dx <= reach; ++dx) {
                    const int xx = x + dx;
                    if (xx < 0 || xx >= w) continue;
                    const float weight = std::clamp(rim + 0.5f - std::sqrt(static_cast<float>(dx * dx + dy * dy)), 0.0f, 1.0f);
                    m = std::max(m, a[static_cast<std::size_t>(yy) * w + xx] * weight);
                }
            }
            spread[static_cast<std::size_t>(y) * w + x] = m;
        }
    for (std::size_t i = 0; i < n; ++i) {
        const float under = spread[i] * kRimAlpha * (1 - a[i]);
        r[i] += kRim * under, g[i] += kRim * under, b[i] += kRim * under, a[i] += under;
    }
    // the empty texels next to the picture take the rim's colour, so filtering fades into it
    for (std::size_t i = 0; i < n; ++i) {
        if (a[i] < 1.0f / 512.0f) {
            out[i] = 0x101010u;
            continue;
        }
        const auto byte = [&](float premultiplied) { return static_cast<std::uint32_t>(std::clamp(premultiplied / a[i] * 255.0f + 0.5f, 0.0f, 255.0f)); };
        out[i] = byte(r[i]) | (byte(g[i]) << 8) | (byte(b[i]) << 16) | (static_cast<std::uint32_t>(std::clamp(a[i] * 128.0f + 0.5f, 0.0f, 128.0f)) << 24);
    }
}

// ---- the game's icons and their pictures

constexpr std::uint32_t kIconWords = 2u << 20;  // room in the decoded-texture buffer for the pictures of the style in use (8 MB)

struct Icon {
    std::string button, lower;  // lower: a second button in the lower half of the rectangle ("l2/l1"), the first in the upper half
    bool untinted = false;      // drawn with a neutral vertex colour: the game tints the icon (buttons.txt "untinted")
    int w = 0, h = 0;
    int box[4] = {0, 0, 0, 0};  // the texels of the game's icon that are not transparent: the box the art fills
    int box2[4] = {0, 0, 0, 0}; // with a lower button: the upper half's box in box, the lower half's here
    bool measured = false;
    // per way the game lays the texture on the screen (bit 0 mirrored left to right, bit 1 upside down: Mega Man X8 keeps its textures
    // upside down): the decoded-buffer word for fetch_at (offset | level << 28), ~0u when not drawn yet
    std::uint32_t image[4] = {~0u, ~0u, ~0u, ~0u};
    bool failed[4] = {false, false, false, false};
};

struct Seen {
    std::uint64_t a = 0, b = 0, gen = 0;
    int icon = -1;
};

std::vector<Icon> g_icons;
std::unordered_map<std::uint64_t, int> g_by_hash;
std::unordered_map<std::uint64_t, Seen> g_rects;  // what a rectangle of a texture page held when last looked at
std::uint32_t g_page_gen[512] = {};                // per page of graphics memory: how often an upload wrote it
std::uint32_t g_icon_base = 0, g_icon_used = 0;    // the pictures' part of the decoded buffer, in words
int g_style = 1, g_level = 0;                      // the style drawn (1 the game's own) and the pictures' resolution (2^level per texel)
int g_forced = -1;                                  // PS2_BUTTON_PROMPTS, -1 when not set
bool g_active = false;

void wrote(const Range &r) {
    if (r.lo >= r.hi) return;
    for (std::uint64_t at = r.lo & ~8191ull; at < r.hi; at += 8192) ++g_page_gen[(at >> 13) & 511u];
}

void wrote_all() {
    for (std::uint32_t &g : g_page_gen) ++g;
}

void init(std::uint32_t icon_base) {
    g_icon_base = icon_base;
    g_survey_dir = os::env("PS2_ICON_SURVEY");
    g_survey = !g_survey_dir.empty();
    if (g_survey) {
        std::error_code ec;
        std::filesystem::create_directories(os::path(g_survey_dir), ec);
        g_icon_mirror = true;
        std::fprintf(stderr, "[buttons] writing the small palette pieces the game draws to %s\n", g_survey_dir.c_str());
    }
    // PS2_BUTTON_PROMPTS (auto, original, playstation, xbox, switch) wins over the setting, also where no window reads keys.ini
    if (const std::string word = os::env("PS2_BUTTON_PROMPTS"); !word.empty()) {
        static const char *const kWords[] = {"auto", "original", "playstation", "xbox", "switch"};
        for (int i = 0; i < 5; ++i)
            if (word == kWords[i] || word == std::to_string(i)) g_forced = i;
        if (g_forced < 0) std::fprintf(stderr, "[buttons] PS2_BUTTON_PROMPTS=%s is not auto, original, playstation, xbox or switch, ignored\n", word.c_str());
    }
    std::string path = os::env("PS2_BUTTONS_FILE");
    if (path.empty() && !ps2::g_options.game_dir.empty()) path = ps2::g_options.game_dir + "/buttons.txt";
    std::FILE *f = path.empty() ? nullptr : os::open(path.c_str(), "rb");
    if (!f) return;
    char line[256];
    while (std::fgets(line, sizeof line, f)) {
        char word[16] = {}, button[32] = {}, how[16] = {};
        unsigned long long hash = 0;
        const int words = std::sscanf(line, " %15s %llx %31s %15s", word, &hash, button, how);
        if (words < 3 || std::string(word) != "icon") continue;
        if (words == 4 && how[0] != '#' && std::string(how) != "untinted") {
            std::fprintf(stderr, "[buttons] %s: icon %llx: \"%s\" is not untinted, line ignored\n", path.c_str(), hash, how);
            continue;
        }
        std::string upper = button, lower;
        if (const std::size_t slash = upper.find('/'); slash != std::string::npos) lower = upper.substr(slash + 1), upper.resize(slash);
        if (!find_art(2, upper) || (!lower.empty() && !find_art(2, lower)) || g_by_hash.count(hash)) continue;
        g_by_hash[hash] = static_cast<int>(g_icons.size());
        g_icons.push_back(Icon{upper, lower, words == 4 && std::string(how) == "untinted"});
    }
    std::fclose(f);
    if (g_icons.empty()) return;
    g_icon_mirror = true;  // the game's textures must be known from the start: an icon page is often uploaded once, at the title
    std::fprintf(stderr, "[buttons] %s: %zu of the game's button icons can be drawn as PlayStation, Xbox or Nintendo Switch buttons\n", path.c_str(), g_icons.size());
}

// Once a picture: the style asked for, and the resolution that suits the inner resolution.
void frame() {
    if (g_icons.empty()) return;
    int want = g_forced >= 0 ? g_forced : ps2::g_options.button_prompts.load(std::memory_order_relaxed);
    if (want == 0) want = ps2::g_options.pad_family.load(std::memory_order_relaxed);
    if (want < 2 || want > 4) want = 1;
    int level = 0;
    while (level < 3 && (1u << level) < g_scale) ++level;
    if (want != g_style || level != g_level) {
        if (want != g_style) std::fprintf(stderr, "[buttons] button prompts: %s\n", want == 2 ? "PlayStation" : want == 3 ? "Xbox" : want == 4 ? "Nintendo Switch" : "the game's own");
        g_style = want;
        g_level = level;
        for (Icon &i : g_icons)
            for (int k = 0; k < 4; ++k) i.image[k] = ~0u, i.failed[k] = false;
        g_icon_used = 0;
    }
    g_active = g_style >= 2;
}

// The box of the icon's visible texels, from its texels as they are now.
void measure(Icon &icon, const std::uint32_t *setup, const int r[4]) {
    std::vector<std::uint8_t> rgba;
    texels_rgba(setup, r, rgba);
    const int w = r[2] - r[0] + 1, h = r[3] - r[1] + 1;
    // the box of the visible texels in rows [from, to)
    const auto visible = [&](int from, int to, int box[4]) {
        int x0 = w, y0 = to, x1 = -1, y1 = -1;
        for (int y = from; y < to; ++y)
            for (int x = 0; x < w; ++x)
                if (rgba[(static_cast<std::size_t>(y) * w + x) * 4 + 3] >= 64) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
        if (x1 < x0) x0 = 0, y0 = from, x1 = w - 1, y1 = to - 1;
        box[0] = x0, box[1] = y0, box[2] = x1 + 1, box[3] = y1 + 1;
    };
    icon.w = w;
    icon.h = h;
    if (icon.lower.empty()) {
        visible(0, h, icon.box);
    } else {
        visible(0, h / 2, icon.box);
        visible(h / 2, h, icon.box2);
    }
    icon.measured = true;
}

int log2_up(int v) {
    int n = 0;
    while ((1 << n) < v) ++n;
    return n;
}

// The decoded-buffer word of the icon's picture in the style in use for the way `turn` the game lays it on the screen (bit 0 mirrored,
// bit 1 upside down), drawn on first use; ~0u if there is no room.
std::uint32_t image(Icon &icon, int turn) {
    if (icon.image[turn] != ~0u || icon.failed[turn]) return icon.image[turn];
    const Art *art = find_art(g_style, icon.button), *art2 = icon.lower.empty() ? nullptr : find_art(g_style, icon.lower);
    const int level = g_level, w = icon.w << level, h = icon.h << level, pitch = 1 << (log2_up(icon.w) + level);
    const std::uint32_t words = static_cast<std::uint32_t>(pitch) * static_cast<std::uint32_t>(h);
    if (!art || (!icon.lower.empty() && !art2) || g_icon_used + words > kIconWords) {
        icon.failed[turn] = true;
        return ~0u;
    }
    // drawn as the screen shows it (the box turned the same way), then turned into the texture's own order
    const float k = static_cast<float>(1 << level);
    const bool mirror = turn & 1, upside_down = turn & 2;
    const auto draw = [&](const Art &a, const int box[4], std::vector<std::uint32_t> &out) {
        const float x0 = (mirror ? icon.w - box[2] : box[0]) * k, x1 = (mirror ? icon.w - box[0] : box[2]) * k;
        const float y0 = (upside_down ? icon.h - box[3] : box[1]) * k, y1 = (upside_down ? icon.h - box[1] : box[3]) * k;
        paint(a, w, h, x0, y0, x1, y1, 1 << level, out);
    };
    std::vector<std::uint32_t> picture, rows(words, 0u);
    draw(*art, icon.box, picture);
    if (art2) {  // the lower button, in its own half: where the two pictures meet, the more opaque one
        std::vector<std::uint32_t> second;
        draw(*art2, icon.box2, second);
        for (std::size_t i = 0; i < picture.size(); ++i)
            if ((second[i] >> 24) > (picture[i] >> 24)) picture[i] = second[i];
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            rows[static_cast<std::size_t>(y) * pitch + x] = picture[static_cast<std::size_t>(upside_down ? h - 1 - y : y) * w + (mirror ? w - 1 - x : x)];
    const std::uint32_t at = g_icon_base + g_icon_used;
    wgpuQueueWriteBuffer(g_queue, g_decoded, static_cast<std::uint64_t>(at) * 4, rows.data(), static_cast<std::uint64_t>(words) * 4);
    g_icon_used += words;
    icon.image[turn] = at | (static_cast<std::uint32_t>(level) << 28);
    return icon.image[turn];
}

// A 2D piece that reads one of the game's icons: `alt` becomes the set-up that reads the picture instead (a texture of the icon's size
// at 2^level samples per texel, clamped to it, filtered), and the piece's texture coordinates in `rec` move to that texture's corner.
bool swap(const std::uint32_t *setup, const Vertex *v, int count, std::uint32_t prim, bool fst, std::uint32_t *rec, std::uint32_t *alt) {
    if (!palette_format(setup[14]) || !(setup[0] & 8192u) || g_swizzle.empty()) return false;  // TCC: the texture's alpha counts
    int r[4];
    if (!exact_rect(setup, v, count, prim, fst, r)) return false;
    const int w = r[2] - r[0] + 1, h = r[3] - r[1] + 1;
    if (w < 6 || h < 6 || w > 64 || h > 64) return false;
    const Range pr = pages(setup[12], setup[13], setup[14], r[0], r[1], r[2], r[3]);
    if (rendered(pr)) return false;
    std::uint64_t gen = 0;
    for (std::uint64_t at = pr.lo; at < pr.hi; at += 8192) gen += g_page_gen[(at >> 13) & 511u];
    const std::uint64_t a = static_cast<std::uint64_t>(setup[12]) | (static_cast<std::uint64_t>(setup[13]) << 14) | (static_cast<std::uint64_t>(setup[14]) << 20) |
                            (static_cast<std::uint64_t>(setup[15]) << 26);
    const std::uint64_t b = static_cast<std::uint64_t>(r[0]) | (static_cast<std::uint64_t>(r[1]) << 16) | (static_cast<std::uint64_t>(r[2]) << 32) | (static_cast<std::uint64_t>(r[3]) << 48);
    const std::uint64_t key = mix64(a, b);
    int found = -1;
    const auto it = g_rects.find(key);
    if (it != g_rects.end() && it->second.a == a && it->second.b == b && it->second.gen == gen) {
        found = it->second.icon;
    } else {
        if (g_state_vram_1x.size() < kMemorySize) return false;
        flush_pending_vram_copies();
        const auto f = g_by_hash.find(index_hash(setup, r));
        found = f == g_by_hash.end() ? -1 : f->second;
        if (g_rects.size() >= 65536) g_rects.clear();
        g_rects[key] = Seen{a, b, gen, found};
    }
    if (found < 0) return false;
    Icon &icon = g_icons[static_cast<std::size_t>(found)];
    if (!icon.measured) measure(icon, setup, r);
    if (icon.w != w || icon.h != h) return false;
    // how the texture lies on the screen: u falling where x grows is mirrored, v falling where y grows upside down
    const int corners = prim == 6 ? 2 : 3;
    int left = 0, right = 0, top = 0, bottom = 0;
    for (int n = 1; n < corners; ++n) {
        if (v[n].x < v[left].x) left = n;
        if (v[n].x > v[right].x) right = n;
        if (v[n].y < v[top].y) top = n;
        if (v[n].y > v[bottom].y) bottom = n;
    }
    const int turn = (v[left].u > v[right].u ? 1 : 0) | (v[top].v > v[bottom].v ? 2 : 0);
    const std::uint32_t dec = image(icon, turn);
    if (dec == ~0u) return false;
    std::memcpy(alt, setup, kSetupWords * 4);
    alt[0] |= 16384u;  // filtered: the picture has more samples than the screen has pixels per texel
    alt[7] = (alt[7] & ~(0xFu << 24)) | (2u << 24) | (2u << 26);  // region clamp on both axes
    alt[15] = static_cast<std::uint32_t>(log2_up(w)) | (static_cast<std::uint32_t>(log2_up(h)) << 8);
    alt[18] = static_cast<std::uint32_t>(w - 1) << 16;
    alt[19] = static_cast<std::uint32_t>(h - 1) << 16;
    alt[24] = dec;
    for (int n = 0; n < corners; ++n) {
        if (icon.untinted) rec[12 + n] = (rec[12 + n] & 0xFF000000u) | 0x808080u;
        rec[15 + n * 3] = f2u(u2f(rec[15 + n * 3]) - static_cast<float>(r[0] * 16));
        rec[16 + n * 3] = f2u(u2f(rec[16 + n * 3]) - static_cast<float>(r[1] * 16));
    }
    return true;
}

}  // namespace buttons
