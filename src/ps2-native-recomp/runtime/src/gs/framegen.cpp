// Added for the Mega Man X8 native build; under the MIT License, as the rest of this project (LICENSE).
// Pictures between the game's pictures: the recording of a picture's shapes and their matching with the picture before (framegen.hpp).

#include "framegen.hpp"

#include "ps2/os.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>

namespace ps2::gs::fg {

bool g_record = false;

namespace {

std::atomic<int> g_target{0};

constexpr std::uint32_t kNone = 0xFFFFFFFFu;
constexpr std::size_t kMaxVerts = 4u << 20;  // a picture with more vertices than any game draws is not recorded past this
constexpr float kMaxMove = 80.0f;            // pixels a vertex may move from one picture to the next and still be the same thing
constexpr float kMaxTexMove = 1.0f;          // texels its texture coordinate may differ
constexpr float kOverlayArea = 0.25f;
constexpr float kEffectArea = 0.10f;         // a see-through group in the scene larger than this (a glow over much of it) keeps the scene's motion        // an overlay group larger than this part of the picture is an effect over the scene, not a status bar

// zclass: how a group meets the depth buffer
enum : std::uint8_t {
    kDepth,    // writes depth: seen exactly where the depth buffer holds its depth at the end
    kOver,     // no depth test and no depth written: over everything drawn before it
    kTested,   // depth test without writing: something see-through in the scene (smoke, a glow, a shadow)
    kNever,    // never passes
};

struct Vert {
    float x, y, u, v;
    std::uint32_t z, group;
};

struct Group {
    std::uint32_t first_vert = 0, verts = 0, first_prim = 0, prims = 0;
    std::uint32_t fbp = 0, fbw = 0, fpsm = 0, zbp = 0, zpsm = 0, tbp = 0, tpsm = 0;
    std::uint8_t prim = 0, zclass = kDepth;
    bool blend = false, textured = false;
    std::uint16_t sc[4] = {};  // scissor x0, y0, x1, y1, inclusive
    std::uint16_t ofy = 0;     // XYOFFSET's y (Boundary::steady)
    std::uint64_t key = 0;
    std::uint64_t loose = 0;   // the key without the texture's address (match(): the second look)
    std::int32_t match = -1;   // the group of the picture before that this one is
};

struct Prim {
    std::uint32_t a, b, c, group;  // vertices; c is kNone for a sprite (a and b are opposite corners)
};

struct Picture {
    std::vector<Vert> verts;
    std::vector<Group> groups;
    std::vector<Prim> prims;
    std::uint32_t fbp = 0, fbw = 0, fpsm = 0;  // the scene's buffer, once chosen
    std::uint64_t serial = 0;
    void clear() {
        verts.clear();
        groups.clear();
        prims.clear();
        serial = 0;
    }
};

struct Recorder {
    Picture pic;
    std::uint32_t generation = 0;
    bool open = false;      // a group of this picture is open (generation is its drawing state's)
    std::uint32_t q[3] = {kNone, kNone, kNone};  // the vertices in the state's queue
    int ofx = 0, ofy = 0;
    bool fst = false, textured = false;
    float tw = 1.0f, th = 1.0f;
} g_rec;

Picture g_last;    // the last picture that had a scene
Scene g_scene;     // what end_picture hands out
std::uint64_t g_serials = 0;
std::uint64_t g_before_serial = 0;                 // the scene before g_scene, for a game that shows its scene one picture late
std::uint32_t g_before_fbp = kNone;
// The height the last scene was drawn at (XYOFFSET's y), and whether the one before it was drawn at the same (Boundary::steady)
std::uint32_t g_scene_ofy = kNone;
bool g_steady = false;
std::vector<std::uint32_t> g_targets[2];           // the buffers drawn into in this picture and the one before (blocks)

std::uint64_t mix(std::uint64_t a, std::uint64_t b) {
    std::uint64_t z = a ^ (b + 0x9E3779B97F4A7C15ull + (a << 6) + (a >> 2));
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

void begin_group(const State &s) {
    Recorder &r = g_rec;
    std::uint64_t attr = s.prim;
    if (!(s.prmodecont & 1u)) attr = (s.prim & 7u) | (s.prmode & ~7ull);
    const Context &c = s.ctx[(attr >> 9) & 1u];
    Group g;
    g.first_vert = static_cast<std::uint32_t>(r.pic.verts.size());
    g.first_prim = static_cast<std::uint32_t>(r.pic.prims.size());
    g.prim = static_cast<std::uint8_t>(s.prim & 7u);
    g.blend = (attr >> 6) & 1u;
    g.textured = (attr >> 4) & 1u;
    g.fbp = (static_cast<std::uint32_t>(c.frame) & 0x1FFu) * 32;
    g.fbw = static_cast<std::uint32_t>(c.frame >> 16) & 0x3Fu;
    g.fpsm = static_cast<std::uint32_t>(c.frame >> 24) & 0x3Fu;
    g.zbp = (static_cast<std::uint32_t>(c.zbuf) & 0x1FFu) * 32;
    g.zpsm = (static_cast<std::uint32_t>(c.zbuf >> 24) & 0xFu) | 0x30u;
    const bool zmsk = (c.zbuf >> 32) & 1u, zte = (c.test >> 16) & 1u;
    const std::uint32_t ztst = static_cast<std::uint32_t>(c.test >> 17) & 3u;
    // An alpha test that never passes, its failed pixels keeping the colour only (AFAIL FB_ONLY or RGB_ONLY), writes no depth whatever
    // ZMSK says: Contra draws its shots, muzzle flashes, sparks and smoke so. Taken for depth writers, they were looked for in a depth
    // buffer they never wrote and left out of the motion picture, and in a made picture they moved the way of the scene behind them.
    const bool ate = c.test & 1u;
    const std::uint32_t atst = static_cast<std::uint32_t>(c.test >> 1) & 7u, afail = static_cast<std::uint32_t>(c.test >> 12) & 3u;
    const bool colour_only = ate && atst == 0 && (afail == 1 || afail == 3);
    if ((zte && ztst == 0) || (ate && atst == 0 && afail == 0)) g.zclass = kNever;
    else if (!zmsk && !colour_only) g.zclass = kDepth;
    else if (!zte || ztst == 1) g.zclass = kOver;
    else g.zclass = kTested;
    g.tbp = g.textured ? static_cast<std::uint32_t>(c.tex0) & 0x3FFFu : kNone;
    g.tpsm = g.textured ? static_cast<std::uint32_t>(c.tex0 >> 20) & 0x3Fu : 0;
    g.sc[0] = static_cast<std::uint16_t>(c.scissor & 0x7FFu);
    g.sc[2] = static_cast<std::uint16_t>((c.scissor >> 16) & 0x7FFu);
    g.sc[1] = static_cast<std::uint16_t>((c.scissor >> 32) & 0x7FFu);
    g.sc[3] = static_cast<std::uint16_t>((c.scissor >> 48) & 0x7FFu);
    g.ofy = static_cast<std::uint16_t>((c.xyoffset >> 32) & 0xFFFFu);
    r.pic.groups.push_back(g);
    r.generation = g_setup_generation;
    r.open = true;
    r.ofx = static_cast<int>(c.xyoffset & 0xFFFFu);
    r.ofy = static_cast<int>((c.xyoffset >> 32) & 0xFFFFu);
    r.textured = g.textured;
    r.fst = (attr >> 8) & 1u;
    r.tw = static_cast<float>(1u << (static_cast<std::uint32_t>(c.tex0 >> 26) & 0xFu));
    r.th = static_cast<float>(1u << (static_cast<std::uint32_t>(c.tex0 >> 30) & 0xFu));
}

// The numbers of vertices and shapes of each group (a group ends where the next begins).
void close_groups(Picture &p) {
    for (std::size_t i = 0; i < p.groups.size(); ++i) {
        Group &g = p.groups[i];
        const bool last = i + 1 == p.groups.size();
        g.verts = (last ? static_cast<std::uint32_t>(p.verts.size()) : p.groups[i + 1].first_vert) - g.first_vert;
        g.prims = (last ? static_cast<std::uint32_t>(p.prims.size()) : p.groups[i + 1].first_prim) - g.first_prim;
        g.key = mix(mix(mix(g.prim, g.verts), g.tbp), (static_cast<std::uint64_t>(g.tpsm) << 8) | (g.blend ? 2u : 0u) | (g.textured ? 1u : 0u) | (static_cast<std::uint64_t>(g.zclass) << 4));
        g.loose = mix(mix(g.prim, g.verts), (static_cast<std::uint64_t>(g.tpsm) << 8) | (g.blend ? 2u : 0u) | (g.textured ? 1u : 0u) | (static_cast<std::uint64_t>(g.zclass) << 4));
        g.match = -1;
    }
}

// Up to eight vertices spread over a group, enough to tell two groups of the same kind and size apart and to say how far one moved.
template <typename Fn> void samples(std::uint32_t n, Fn &&fn) {
    const std::uint32_t count = std::min<std::uint32_t>(n, 8);
    for (std::uint32_t k = 0; k < count; ++k) fn(count > 1 ? static_cast<std::uint32_t>(static_cast<std::uint64_t>(k) * (n - 1) / (count - 1)) : 0u);
}

// The groups of the picture before by key and by where their corners are: squares of kCell pixels. A group's move is the middle one of its
// sampled corners' moves, so of any group that moved less than the best found so far, more than half of the corners moved less: among
// the first corners_looked() of them one did. Each group is filed under those corners and looked for around its own, nearest first, as
// far as the best move found: the groups found are those found when each one was compared with every group of its key (but for rounding:
// 4 of 1.7 million in 1700 pictures), which Galerians: Ash (some 7000 small groups of a few keys in a room) made 6 million comparisons a
// picture, and at 120 a second the game ran at a seventh of its speed. (Looking near each group's place in the drawing order instead took a neighbour for a group in a turning view, and one
// place for each group lost the large ones near the camera, whose corners beyond its plane are thrown across the picture.)
constexpr float kCell = 64.0f;
constexpr std::int32_t kRings = static_cast<std::int32_t>(kMaxMove / kCell) + 2;
std::uint32_t corners_looked(std::uint32_t verts) {
    const std::uint32_t sampled = std::min<std::uint32_t>(verts, 8);
    return sampled - (sampled - 1) / 2;
}
// the vertex of a group's k-th sampled corner, as samples() spreads them
std::uint32_t sample_at(std::uint32_t verts, std::uint32_t k) {
    const std::uint32_t count = std::min<std::uint32_t>(verts, 8);
    return count > 1 ? static_cast<std::uint32_t>(static_cast<std::uint64_t>(k) * (verts - 1) / (count - 1)) : 0u;
}
struct Filed {
    std::uint32_t group;
    float x, y;
};
// The squares that hold any, in a table of their own (open addressing: a std::unordered_map took most of the time), and their groups.
struct Grid {
    struct Square {
        std::uint64_t key;
        std::uint32_t begin, end;  // its entries; end 0: a free place
    };
    std::vector<Filed> entries;  // by square
    std::vector<Square> squares;
    std::uint64_t mask = 0;
    std::vector<std::uint64_t> keys;  // (while filling) each one's square
    std::vector<Filed> found;         // (while filling) in the order found
    Square *place(std::uint64_t key) {
        for (std::uint64_t i = key & mask;; i = (i + 1) & mask)
            if (!squares[i].end || squares[i].key == key) return &squares[i];
    }
    const Square *find(std::uint64_t key) const {
        for (std::uint64_t i = key & mask;; i = (i + 1) & mask) {
            const Square &q = squares[i];
            if (!q.end) return nullptr;
            if (q.key == key) return &q;
        }
    }
    // the squares counted, then the groups put in their places (no sorting: it took as long as the looking)
    void fill() {
        std::size_t size = 16;
        while (size < 2 * keys.size()) size *= 2;
        squares.assign(size, Square{0, 0, 0});
        mask = size - 1;
        for (const std::uint64_t key : keys) {
            Square *q = place(key);
            q->key = key;
            ++q->end;
        }
        std::uint32_t next = 0;
        for (Square &q : squares)
            if (q.end) next += q.end, q.begin = q.end = next;  // filled from the end down
        entries.resize(found.size());
        for (std::size_t i = found.size(); i-- > 0;) entries[--place(keys[i])->begin] = found[i];
    }
};
std::int32_t square_of(float v) { return static_cast<std::int32_t>(std::floor(v / kCell)); }
// a square of a key's k-th corners (`corner_key` the key and k mixed)
std::uint64_t square_key(std::uint64_t corner_key, std::int32_t sx, std::int32_t sy) {
    return mix(corner_key, (static_cast<std::uint64_t>(static_cast<std::uint32_t>(sx)) << 32) | static_cast<std::uint32_t>(sy));
}
bool placeable(const Vert &v) { return std::fabs(v.x) < 1e6f && std::fabs(v.y) < 1e6f; }  // (false for a NaN too)

// Finds each group of `now` (drawn into `fbp`) in `old` (drawn into `old_fbp`: the same buffer, or for a game that draws each picture into
// one of two buffers in turn, the other). Returns the part of the scene's vertices that was found, and sets `moving`.
std::uint64_t g_checks = 0;  // PS2_FG_LOG=2: groups of the picture before compared in the last match()
float match(Picture &now, const Picture &old, std::uint32_t fbp, std::uint32_t old_fbp, bool &moving) {
    moving = false;
    g_checks = 0;
    std::vector<char> taken(old.groups.size(), 0);
    static std::vector<std::uint32_t> seen;  // the group of `now` a group of `old` was last compared for (+1), kept for its memory
    seen.assign(old.groups.size(), 0);
    static Grid grid;  // kept for its memory
    const auto fill = [&](bool loose) {
        grid.keys.clear();
        grid.found.clear();
        for (std::uint32_t i = 0; i < old.groups.size(); ++i) {
            const Group &o = old.groups[i];
            if (taken[i] || o.fbp != old_fbp || !o.verts || (loose && !o.textured)) continue;
            const Vert *b = old.verts.data() + o.first_vert;
            for (std::uint32_t k = 0, n = corners_looked(o.verts); k < n; ++k) {
                const Vert &v = b[sample_at(o.verts, k)];
                if (!placeable(v)) continue;
                grid.keys.push_back(square_key(mix(loose ? o.loose : o.key, k), square_of(v.x), square_of(v.y)));
                grid.found.push_back(Filed{i, v.x, v.y});
            }
        }
        grid.fill();
    };
    std::uint64_t total = 0, found = 0;
    float largest = 0.0f;
    // the nearest group of the picture before that is the same kind of thing (and from the same texture, unless `loose`); of two as near,
    // the one drawn first
    const auto nearest = [&](std::uint32_t gi, bool loose, float &best_move) {
        best_move = kMaxMove;
        if (grid.entries.empty()) return -1;
        const Group &g = now.groups[gi];
        const std::uint64_t key = loose ? g.loose : g.key;
        const Vert *a = now.verts.data() + g.first_vert;
        std::int32_t best = -1;
        const auto look = [&](std::uint32_t oi) {
            if (taken[oi] || seen[oi] == gi + 1) return;
            seen[oi] = gi + 1;
            ++g_checks;
            const Group &o = old.groups[oi];
            if ((loose ? o.loose : o.key) != key || o.verts != g.verts || o.prim != g.prim || (!loose && o.tbp != g.tbp) || o.zclass != g.zclass) return;
            const Vert *b = old.verts.data() + o.first_vert;
            // the middle one of the moves: a corner that jumped (it crossed the camera's plane) does not speak for the group. Squared,
            // and given up once more corners moved further than the best move than the middle one allows.
            const std::uint32_t count = std::min<std::uint32_t>(g.verts, 8), allowed = count - ((count - 1) / 2 + 1);
            const float limit = best_move * best_move;
            bool same = true;
            float moves[8];
            std::uint32_t n = 0, further = 0;
            samples(g.verts, [&](std::uint32_t k) {
                if (!same || further > allowed) return;
                if (g.textured && (std::fabs(a[k].u - b[k].u) > kMaxTexMove || std::fabs(a[k].v - b[k].v) > kMaxTexMove)) same = false;
                const float dx = a[k].x - b[k].x, dy = a[k].y - b[k].y, d = dx * dx + dy * dy;
                moves[n++] = d == d ? d : 1e18f;
                further += !(d <= limit);
            });
            if (!same || further > allowed) return;
            std::nth_element(moves, moves + (n - 1) / 2, moves + n);
            const float move = std::sqrt(moves[(n - 1) / 2]);
            if (move < best_move || (move == best_move && best >= 0 && oi < static_cast<std::uint32_t>(best))) {
                best_move = move;
                best = static_cast<std::int32_t>(oi);
            }
        };
        for (std::uint32_t k = 0, n = corners_looked(g.verts); k < n; ++k) {
            const Vert &v = a[sample_at(g.verts, k)];
            if (!placeable(v)) continue;
            const float px = v.x, py = v.y;
            const std::uint64_t corner_key = mix(key, k);
            const auto square = [&](std::int32_t sx, std::int32_t sy) {
                // nothing in a square further than the best move
                const float x0 = static_cast<float>(sx) * kCell, y0 = static_cast<float>(sy) * kCell;
                const float dx = std::max({x0 - px, px - (x0 + kCell), 0.0f}), dy = std::max({y0 - py, py - (y0 + kCell), 0.0f});
                if (dx * dx + dy * dy > best_move * best_move) return;
                const Grid::Square *q = grid.find(square_key(corner_key, sx, sy));
                if (!q) return;
                for (std::uint32_t i = q->begin; i < q->end; ++i) {
                    const Filed &e = grid.entries[i];
                    const float ex = e.x - px, ey = e.y - py;
                    if (ex * ex + ey * ey <= best_move * best_move) look(e.group);
                }
            };
            const std::int32_t cx = square_of(px), cy = square_of(py);
            square(cx, cy);
            for (std::int32_t r = 1; r <= kRings; ++r) {
                // the squares r away hold nothing nearer than r - 1 squares
                if (static_cast<float>(r - 1) * kCell > best_move) break;
                for (std::int32_t d = -r; d <= r; ++d) square(cx + d, cy - r), square(cx + d, cy + r);
                for (std::int32_t d = -r + 1; d <= r - 1; ++d) square(cx - r, cy + d), square(cx + r, cy + d);
            }
        }
        return best;
    };
    const auto take = [&](Group &g, std::int32_t best, float move) {
        g.match = best;
        taken[best] = 1;
        largest = std::max(largest, move);
        if (g.zclass == kDepth) found += g.verts;
    };
    fill(false);
    for (std::uint32_t gi = 0; gi < now.groups.size(); ++gi) {
        Group &g = now.groups[gi];
        if (g.fbp != fbp || !g.verts) continue;
        if (g.zclass == kDepth) total += g.verts;
        float move;
        const std::int32_t best = nearest(gi, false, move);
        if (best >= 0) take(g, best, move);
    }
    // A second look for what was not found, without the texture's address: a game that streams its textures into video memory each
    // picture puts them somewhere else when one thing more or less is drawn before them. In Contra a player blinking after a hit or an
    // enemy flashing as it is hit moved the textures of everything drawn after it, nothing was found again, every second picture was
    // taken for a cut and none was made for it, and the whole scene stood still and went on in turn (a flicker in time with the flash).
    // The shape, the number of vertices, the texture coordinates and a place nearby still have to agree. (A group without a texture was
    // looked for so already.)
    seen.assign(old.groups.size(), 0);
    fill(true);
    if (!grid.entries.empty())
        for (std::uint32_t gi = 0; gi < now.groups.size(); ++gi) {
            Group &g = now.groups[gi];
            if (g.fbp != fbp || !g.verts || g.match >= 0 || !g.textured) continue;
            float move;
            const std::int32_t best = nearest(gi, true, move);
            if (best >= 0) take(g, best, move);
        }
    moving = largest > 0.05f;
    return total ? static_cast<float>(found) / static_cast<float>(total) : 0.0f;
}

bool is_target(std::uint32_t tbp) {
    for (const auto &list : g_targets)
        if (std::find(list.begin(), list.end(), tbp) != list.end()) return true;
    return false;
}

// The triangles of the motion picture, in drawing order, for the groups drawn into the scene's buffer.
void build(const Picture &now, const Picture &old, std::uint32_t fbp, std::uint32_t width, std::uint32_t height, Scene &out) {
    out.vertices.clear();
    out.runs.clear();
    out.moving = false;
    const float screen = static_cast<float>(width) * static_cast<float>(height);
    const auto before = [&](std::uint32_t vi, float &px, float &py) -> bool {
        const Vert &v = now.verts[vi];
        const Group &g = now.groups[v.group];
        if (g.match < 0) {
            px = v.x, py = v.y;
            return false;
        }
        const Vert &o = old.verts[old.groups[g.match].first_vert + (vi - g.first_vert)];
        if (!(std::hypot(v.x - o.x, v.y - o.y) < 1.5f * kMaxMove)) {
            px = v.x, py = v.y;
            return false;
        }
        px = o.x, py = o.y;
        return true;
    };
    for (std::uint32_t gi = 0; gi < now.groups.size(); ++gi) {
        const Group &g = now.groups[gi];
        if (g.fbp != fbp || !g.prims || g.zclass == kNever) continue;
        const std::uint32_t sx0 = g.sc[0], sy0 = g.sc[1], sx1 = std::min<std::uint32_t>(g.sc[2], 2047u), sy1 = std::min<std::uint32_t>(g.sc[3], 2047u);
        if (sx1 < sx0 || sy1 < sy0) continue;
        if (g.zclass == kOver || g.zclass == kTested) {
            // a status bar and the like: drawn from a texture of its own and small. A picture laid over the whole scene (a blur, a fade, the
            // backdrop behind everything) says nothing about what moves where. Something see-through in the scene (kTested: a shot, a
            // flash, a spark) that is not too large marks its pixels (kEffect): left out, it took the motion of the scene behind it, and
            // Contra's shots in a made picture left the line they fly along (two streams, from two places, at 120 a second).
            if (!g.textured || is_target(g.tbp)) continue;
            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            for (std::uint32_t k = 0; k < g.verts; ++k) {
                const Vert &v = now.verts[g.first_vert + k];
                x0 = std::min(x0, v.x), y0 = std::min(y0, v.y), x1 = std::max(x1, v.x), y1 = std::max(y1, v.y);
            }
            x0 = std::max(x0, static_cast<float>(sx0)), y0 = std::max(y0, static_cast<float>(sy0));
            x1 = std::min({x1, static_cast<float>(sx1 + 1), static_cast<float>(width)}), y1 = std::min({y1, static_cast<float>(sy1 + 1), static_cast<float>(height)});
            if (x1 <= x0 || y1 <= y0 || (x1 - x0) * (y1 - y0) > (g.zclass == kTested ? kEffectArea : kOverlayArea) * screen) continue;
        }
        const float kind = g.zclass == kOver || g.zclass == kTested ? kOverlay : 0.0f;
        const std::uint32_t first = static_cast<std::uint32_t>(out.vertices.size());
        const bool was_moving = out.moving;
        for (std::uint32_t k = 0; k < g.prims; ++k) {
            const Prim &p = now.prims[g.first_prim + k];
            if (p.c != kNone) {
                bool all = true;
                MotionVertex t[3];
                const std::uint32_t idx[3] = {p.a, p.b, p.c};
                for (int n = 0; n < 3; ++n) {
                    const Vert &v = now.verts[idx[n]];
                    t[n].x = v.x, t[n].y = v.y, t[n].z = static_cast<float>(v.z);
                    all = before(idx[n], t[n].px, t[n].py) && all;
                }
                // a triangle with a corner from a group that was not found again does not move as a whole
                for (int n = 0; n < 3; ++n) {
                    if (!all) t[n].px = t[n].x, t[n].py = t[n].y;
                    else if (std::fabs(t[n].px - t[n].x) > 0.05f || std::fabs(t[n].py - t[n].y) > 0.05f) out.moving = true;
                    t[n].flags = kind + (all ? kMatched : 0.0f);
                    out.vertices.push_back(t[n]);
                }
            } else {
                // a sprite: the rectangle between two corners, its depth the second corner's
                const Vert &a = now.verts[p.a], &b = now.verts[p.b];
                float apx, apy, bpx, bpy;
                const bool am = before(p.a, apx, apy), bm = before(p.b, bpx, bpy);
                const bool all = am && bm;
                if (!all) apx = a.x, apy = a.y, bpx = b.x, bpy = b.y;
                else if (std::fabs(apx - a.x) > 0.05f || std::fabs(apy - a.y) > 0.05f || std::fabs(bpx - b.x) > 0.05f || std::fabs(bpy - b.y) > 0.05f) out.moving = true;
                const float z = static_cast<float>(b.z), flags = kind + (all ? kMatched : 0.0f);
                const MotionVertex c00{a.x, a.y, apx, apy, z, flags}, c10{b.x, a.y, bpx, apy, z, flags}, c01{a.x, b.y, apx, bpy, z, flags}, c11{b.x, b.y, bpx, bpy, z, flags};
                for (const MotionVertex &v : {c00, c10, c01, c10, c11, c01}) out.vertices.push_back(v);
            }
        }
        const std::uint32_t count = static_cast<std::uint32_t>(out.vertices.size()) - first;
        if (!count) continue;
        // an overlay that stands still (or was not found again) only marks its pixels; one that moves is drawn like the rest, in front
        bool mark = false;
        if (g.zclass == kTested) {
            // only a mark: the motion and depth stay the scene's. Its shape is a rectangle, see-through texels and all, so the gather
            // pass decides each pixel: where the new picture differs from the scene the motion brings there, the effect shows, and it
            // stays where the new picture has it (it steps with the game's pictures); elsewhere the scene moves as it would.
            mark = true;
            for (std::uint32_t k = first; k < out.vertices.size(); ++k) out.vertices[k].flags = kOverlay + kEffect;
            out.moving = was_moving;
        } else if (g.zclass == kOver) {
            bool moved = false;
            for (std::uint32_t k = first; k < out.vertices.size() && !moved; ++k) {
                const MotionVertex &v = out.vertices[k];
                moved = std::fabs(v.px - v.x) > 0.05f || std::fabs(v.py - v.y) > 0.05f;
            }
            mark = !moved;
            if (mark) {
                for (std::uint32_t k = first; k < out.vertices.size(); ++k) out.vertices[k].flags = kOverlay;
                out.moving = was_moving;
            } else {
                for (std::uint32_t k = first; k < out.vertices.size(); ++k) out.vertices[k].flags = kOverlay + kMatched;
            }
        }
        const std::uint32_t sc[4] = {sx0, sy0, sx1 - sx0 + 1, sy1 - sy0 + 1};
        if (!out.runs.empty() && out.runs.back().mark == mark && std::equal(sc, sc + 4, out.runs.back().sc)) out.runs.back().count += count;
        else out.runs.push_back(Run{first, count, {sc[0], sc[1], sc[2], sc[3]}, mark});
    }
}

}  // namespace

void set_target(int fps) {
    g_target.store(fps < 70 ? 0 : std::min(fps, 480), std::memory_order_relaxed);
    g_record = g_target.load(std::memory_order_relaxed) != 0 || dump_dir();
}

int target() { return g_target.load(std::memory_order_relaxed); }

const char *dump_dir() {
    static const std::string dir = os::env("PS2_FG_DUMP");
    return dir.empty() ? nullptr : dir.c_str();
}

bool dump_wanted(std::uint64_t frame) {
    static const std::string at = os::env("PS2_FG_DUMP_AT");
    if (at.empty()) return true;
    unsigned long long first = 0, count = 1;
    std::sscanf(at.c_str(), "%llu,%llu", &first, &count);
    return frame >= first && frame < first + count;
}

void add_vertex_slow(const State &s, int slot) {
    Recorder &r = g_rec;
    if (r.pic.verts.size() >= kMaxVerts) return;
    if (!r.open || r.generation != g_setup_generation) begin_group(s);
    const Vertex &v = s.queue[slot];
    Vert o;
    o.x = static_cast<float>(static_cast<int>(v.x) - r.ofx) * 0.0625f;
    o.y = static_cast<float>(static_cast<int>(v.y) - r.ofy) * 0.0625f;
    o.z = v.z;
    o.group = static_cast<std::uint32_t>(r.pic.groups.size() - 1);
    if (!r.textured) o.u = o.v = 0.0f;
    else if (r.fst) o.u = static_cast<float>(v.u) * 0.0625f, o.v = static_cast<float>(v.v) * 0.0625f;
    else {
        const float inv = v.q != 0.0f ? 1.0f / v.q : 0.0f;
        o.u = v.s * inv * r.tw, o.v = v.t * inv * r.th;
    }
    r.q[slot] = static_cast<std::uint32_t>(r.pic.verts.size());
    r.pic.verts.push_back(o);
}

void add_prim_slow(std::uint32_t prim, int needed) {
    Recorder &r = g_rec;
    if (!r.open || r.pic.groups.empty()) return;
    const std::uint32_t group = static_cast<std::uint32_t>(r.pic.groups.size() - 1);
    if (needed == 3) {
        if (r.q[0] == kNone || r.q[1] == kNone || r.q[2] == kNone) return;
        r.pic.prims.push_back(Prim{r.q[0], r.q[1], r.q[2], group});
    } else if (prim == 6) {
        if (r.q[0] == kNone || r.q[1] == kNone) return;
        r.pic.prims.push_back(Prim{r.q[0], r.q[1], kNone, group});
    }
}

void placed_slow(const Vertex *q, int needed) {
    Recorder &r = g_rec;
    for (int i = 0; i < needed && i < 3; ++i)
        if (r.q[i] != kNone && r.q[i] < r.pic.verts.size()) r.pic.verts[r.q[i]].x = static_cast<float>(static_cast<int>(q[i].x) - r.ofx) * 0.0625f;
}

void rotate_slow(std::uint32_t prim) {
    Recorder &r = g_rec;
    switch (prim) {
    case 2: r.q[0] = r.q[1]; break;
    case 4:
        r.q[0] = r.q[1];
        r.q[1] = r.q[2];
        break;
    case 5: r.q[1] = r.q[2]; break;
    default: break;
    }
}

void forget() {
    g_rec.pic.clear();
    g_rec.open = false;
    g_rec.q[0] = g_rec.q[1] = g_rec.q[2] = kNone;
    g_last.clear();
    g_scene = Scene{};
    g_before_serial = 0;
    g_before_fbp = kNone;
    g_scene_ofy = kNone;
    g_steady = false;
    g_targets[0].clear();
    g_targets[1].clear();
}

bool end_picture(std::uint32_t fbp, std::uint32_t dbx, std::uint32_t dby, std::uint32_t width, std::uint32_t height, Boundary &out) {
    out = Boundary{};
    Recorder &r = g_rec;
    if (!g_record) {
        if (!r.pic.groups.empty() || g_last.serial) forget();
        return false;
    }
    static Picture now;  // kept for its memory
    now.clear();
    std::swap(now, r.pic);
    r.open = false;
    r.q[0] = r.q[1] = r.q[2] = kNone;  // a strip that goes on over the end of the picture starts again
    close_groups(now);

    // the buffers of this picture, and among them the scene's: the one most shapes were drawn into
    g_targets[1].swap(g_targets[0]);
    g_targets[0].clear();
    std::uint32_t best = kNone, best_prims = 0;
    {
        std::unordered_map<std::uint32_t, std::uint32_t> counts;
        for (const Group &g : now.groups)
            if (g.prims && g.zclass != kNever) counts[g.fbp] += g.prims;
        for (const auto &[target, n] : counts) {
            g_targets[0].push_back(target);
            if (n > best_prims || (n == best_prims && target < best)) best = target, best_prims = n;
        }
    }
    const std::uint64_t before_serial = g_scene.serial ? g_scene.serial : g_before_serial;
    const std::uint32_t before_fbp = g_scene.serial ? g_scene.fbp : g_before_fbp;
    std::int32_t first_scene = -1, last_scene = -1;
    bool have = false;
    if (best != kNone && best_prims >= 16) {
        for (std::uint32_t i = 0; i < now.groups.size(); ++i)
            if (now.groups[i].fbp == best && now.groups[i].prims) {
                if (first_scene < 0) {
                    first_scene = static_cast<std::int32_t>(i);
                    now.fbp = best, now.fbw = now.groups[i].fbw, now.fpsm = now.groups[i].fpsm;
                }
                last_scene = static_cast<std::int32_t>(i);
            }
        // the depth buffer of the scene: the one its depth-writing groups use most
        std::uint32_t zbp = 0, zpsm = 0x30, zbest = 0;
        {
            std::unordered_map<std::uint64_t, std::uint32_t> counts;
            for (const Group &g : now.groups)
                if (g.fbp == best && g.zclass == kDepth) {
                    const std::uint32_t n = counts[(static_cast<std::uint64_t>(g.zbp) << 8) | g.zpsm] += g.prims;
                    if (n > zbest) zbest = n, zbp = g.zbp, zpsm = g.zpsm;
                }
        }
        const std::uint32_t ofy = now.groups[static_cast<std::uint32_t>(first_scene)].ofy;
        g_steady = g_scene_ofy == ofy;
        g_scene_ofy = ofy;
        bool moving = false;
        float part = 0.0f;
        // The scene before was drawn into the same buffer, or (two buffers in turn, as Galerians: Ash draws) into the one shown now while
        // this one was drawn into the other.
        if (g_last.serial && (g_last.fbp == best || g_last.fbp == fbp)) part = match(now, g_last, best, g_last.fbp, moving);
        if (part < 0.35f)  // another scene (a cut): nothing in it moves from the one before
            for (Group &g : now.groups) g.match = -1;
        (void)moving;
        g_before_serial = before_serial;
        g_before_fbp = before_fbp;
        g_scene.serial = now.serial = ++g_serials;
        g_scene.fbp = now.fbp, g_scene.fbw = now.fbw, g_scene.fpsm = now.fpsm;
        g_scene.zbp = zbp, g_scene.zpsm = zpsm;
        g_scene.before = part < 0.35f ? 0 : g_last.serial;
        build(now, g_last, best, width, height, g_scene);
        if (!g_scene.before) g_scene.moving = false;
        static const bool log = os::env("PS2_FG_LOG") == "2";  // every scene: how much of it was found again and how far it moved
        if (log) {
            std::uint32_t groups = 0, matched = 0, depth_groups = 0;
            float far = 0.0f, sum = 0.0f;
            std::uint32_t moved = 0;
            for (const Group &g : now.groups) {
                if (g.fbp != best || !g.verts) continue;
                ++groups;
                depth_groups += g.zclass == kDepth;
                if (g.match < 0) continue;
                ++matched;
                const Vert &a = now.verts[g.first_vert], &b = g_last.verts[g_last.groups[g.match].first_vert];
                const float d = std::hypot(a.x - b.x, a.y - b.y);
                if (d < 1.5f * kMaxMove) far = std::max(far, d), sum += d, ++moved;
            }
            std::fprintf(stderr, "[fg] scene %llu: %u groups (%u write depth), %u found again (%.0f%% of the depth vertices), %zu triangles' corners, moving %d, first corners moved %.1f on average, %.1f at most; %llu compared\n",
                         static_cast<unsigned long long>(g_scene.serial), groups, depth_groups, matched, part * 100.0f, g_scene.vertices.size(), g_scene.moving ? 1 : 0, moved ? sum / moved : 0.0f, far, static_cast<unsigned long long>(g_checks));
        }
        std::swap(g_last, now);
        out.scene = &g_scene;
        have = true;
    } else if (g_scene.serial) {
        // nothing new was drawn: the scene before stays the one to compare the next with, and it is still what a late copy shows
        g_before_serial = g_scene.serial;
        g_before_fbp = g_scene.fbp;
        g_scene.serial = 0;
    }
    out.steady = g_steady;
    const Picture &pic = have ? g_last : now;  // the groups of this picture
    // What the display shows now. The scene just drawn, when it was drawn into the shown buffer or copied there after it was done; the scene
    // before, when the picture begins with a copy of that scene's buffer to the shown one (the game shows each scene one picture late).
    if (have && fbp == pic.fbp) {
        out.shown = g_scene.serial;
        out.dx = -static_cast<std::int32_t>(dbx), out.dy = -static_cast<std::int32_t>(dby);
    } else if (have && before_serial && before_fbp == fbp && before_fbp != pic.fbp &&
               std::none_of(pic.groups.begin(), pic.groups.end(), [fbp](const Group &g) { return g.fbp == fbp && g.prims; })) {
        // two buffers in turn: the game drew this scene into one while the other, with the scene before, is shown
        out.shown = before_serial;
        out.dx = -static_cast<std::int32_t>(dbx), out.dy = -static_cast<std::int32_t>(dby);
    } else {
        for (std::uint32_t i = 0; i < pic.groups.size(); ++i) {
            const Group &g = pic.groups[i];
            if (g.fbp != fbp || g.prim != 6 || !g.textured || !g.prims) continue;
            const bool late = g.tbp == before_fbp && before_serial && (first_scene < 0 || static_cast<std::int32_t>(i) < first_scene || before_fbp != pic.fbp);
            const bool fresh = have && g.tbp == pic.fbp && static_cast<std::int32_t>(i) > last_scene;
            if (!late && !fresh) continue;
            const Prim &p = pic.prims[g.first_prim];
            const Vert &a = pic.verts[p.a];
            out.shown = fresh ? g_scene.serial : before_serial;
            out.dx = static_cast<std::int32_t>(std::floor(a.x - a.u + 0.75f)) - static_cast<std::int32_t>(dbx);
            out.dy = static_cast<std::int32_t>(std::floor(a.y - a.v + 0.75f)) - static_cast<std::int32_t>(dby);
            break;
        }
    }
    return true;
}

}
