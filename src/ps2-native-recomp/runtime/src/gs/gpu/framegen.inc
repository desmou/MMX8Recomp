// Added for the Mega Man X8 native build; under the MIT License, as the rest of this project (LICENSE).
// Pictures between the game's pictures, the graphics chip's side (../framegen.hpp tells the whole way). Part of gpu.cpp, which includes
// this file inside namespace ps2::gs::gpu { namespace { ... } } just before present().
//
// Three steps, each a pass of its own after the frame's drawing work in submit():
//   the motion picture   a scene's shapes drawn by the chip's triangle hardware into a picture of the inner resolution that holds, per
//                        pixel, how far the shape seen there moved since the scene before, and how deep it lies
//   landing              what moves goes to where it is at the time of the made picture, on a coarse grid (one cell for each PS2 pixel):
//                        a cell keeps the motion of the nearest thing that came
//   moving               each pixel of the made picture tries the motions that may have brought something to it (the one of what is there
//                        in the new picture, and the ones that landed around it): a motion counts when the new picture, that far away,
//                        holds something that moves just so. The nearest such thing gives the colour; where there is none (something
//                        hidden in the new picture shows), the colour comes from the picture before.

namespace fgpu {

const char kMotionShader[] = R"wgsl(
struct P {
    size: vec4<f32>,  // width and height of the motion picture, the scale, one by the largest depth
    f0: vec4<u32>,    // the depth buffer's format words (fmt_words): base, pages per row, table, bits
    f1: vec4<u32>,    // its mask, the scale
}
@group(0) @binding(0) var<storage, read> vram: array<u32>;
@group(0) @binding(1) var<storage, read> tables: array<u32>;
@group(0) @binding(2) var<uniform> p: P;

struct VOut {
    @builtin(position) pos: vec4<f32>,
    @location(0) mv: vec2<f32>,
    @location(1) z: f32,
    @location(2) @interpolate(flat) kind: f32,
}

// The drawing program takes sample i of PS2 pixel X at X + i / scale (gs.wgsl), the chip a pixel at its middle: half a pixel apart.
@vertex
fn vs(@location(0) at: vec2<f32>, @location(1) was: vec2<f32>, @location(2) zk: vec2<f32>) -> VOut {
    var o: VOut;
    o.pos = vec4<f32>((at.x * p.size.z + 0.5) / p.size.x * 2.0 - 1.0, 1.0 - (at.y * p.size.z + 0.5) / p.size.y * 2.0, 0.0, 1.0);
    o.mv = at - was;
    o.z = zk.x;
    o.kind = zk.y;
    return o;
}

// rg: the motion in PS2 pixels; b: the depth, 0 (far) to 1 (near), 2 for a shape that lies over everything and moves;
// a: 0 nothing known, 1 seen but not found in the scene before, 2 found, 4 a shape that lies over everything and moves, and 3 the
// mark of one that stands still (a status bar): it is drawn with only this value written, so the motion and depth stay those of
// what is under it; 5 the mark of something see-through in the scene (a shot, a flash: kEffect), drawn the same way
@fragment
fn fs(i: VOut) -> @location(0) vec4<f32> {
    let slope = fwidth(i.z);
    let kind = u32(i.kind + 0.5);
    var depth = i.z * p.size.w;
    if ((kind & 2u) == 0u) {
        // the shape is seen here when the game's depth buffer holds its depth here: what lies in front wrote a nearer one, and where its
        // texture is see-through (the alpha test) it wrote none. The chip's depth is not the drawing program's to the last bit: as far
        // apart as the depth changes over one pixel counts as the same.
        let scale = p.f1.y;
        let sx = u32(i.pos.x);
        let sy = u32(i.pos.y);
        let x = sx / scale;
        let y = sy / scale;
        let pws = p.f0.w & 15u;
        let phs = (p.f0.w >> 4u) & 15u;
        let amask = (p.f0.w >> 8u) & 3u;
        let n = tables[p.f0.z + ((y & ((1u << phs) - 1u)) << pws) + (x & ((1u << pws) - 1u))];
        let a = p.f0.x + ((x >> pws) + (y >> phs) * p.f0.y) * 8192u + n;
        let word = (a & 0x3FFFFFu) >> 2u;
        let shift = (p.f0.w >> 11u) + (a & amask) * 8u;
        let stored = (vram[word * scale * scale + (sy % scale) * scale + sx % scale] >> shift) & p.f1.x;
        if (abs(f32(stored) - i.z) > slope + 2.0 + i.z * 9.5e-7) {
            discard;
        }
    } else {
        return vec4<f32>(i.mv, 2.0, 3.0 + f32(kind & 1u) + 2.0 * f32((kind >> 2u) & 1u));
    }
    return vec4<f32>(i.mv, depth, 1.0 + f32(kind & 1u));
}
)wgsl";

const char kWarpShader[] = R"wgsl(
struct W {
    dims: vec4<u32>,   // the made picture's width and height (inner resolution), the scene's (PS2 pixels: the landing cells)
    slots: vec4<u32>,  // where in `scratch` the new picture, the one before and the made one are; the scale
    time: vec4<f32>,   // how far from the picture before to the new one (0 to 1), one less that; PS2_FG_DEBUG: tint each pixel by how it was made
    offs: vec4<i32>,   // where the scene's buffer lies in the picture; how many samples a side a landing cell takes of the motion picture;
                       // the picture's rows for each of the buffer's (2: a display of half the lines, each row of the buffer shown twice)
}
@group(0) @binding(0) var<storage, read_write> scratch: array<u32>;
@group(0) @binding(1) var<storage, read_write> landed: array<atomic<u32>>;
@group(0) @binding(2) var<uniform> w: W;
@group(0) @binding(3) var motion: texture_2d<f32>;

// What moves, to the cells around where it is at the made picture's time. A cell keeps the nearest that came: its rank above, its
// motion in quarter pixels below.
@compute @workgroup_size(8, 8)
fn scatter(@builtin(global_invocation_id) gid: vec3<u32>) {
    let mw = w.dims.z;
    let mh = w.dims.w;
    if (gid.x >= mw || gid.y >= mh) {
        return;
    }
    let scale = w.slots.w;
    let per = u32(w.offs.z);
    for (var sj = 0u; sj < per; sj++) {
        for (var si = 0u; si < per; si++) {
            let tx = gid.x * scale + ((2u * si + 1u) * scale) / (2u * per);
            let ty = gid.y * scale + ((2u * sj + 1u) * scale) / (2u * per);
            let m = textureLoad(motion, vec2<i32>(i32(tx), i32(ty)), 0);
            if (m.a < 0.5 || (m.x == 0.0 && m.y == 0.0)) {
                continue;
            }
            var rank = 4095u;
            if (m.a < 3.5 || m.a > 4.5) {  // (under an effect's mark: the scene's own motion and depth)
                rank = 1u + u32(clamp(m.z, 0.0, 1.0) * 4093.0);
            }
            let q = vec2<u32>(clamp(vec2<i32>(round(m.xy * 4.0)) + vec2<i32>(512, 512), vec2<i32>(0, 0), vec2<i32>(1023, 1023)));
            let e = (rank << 20u) | (q.x << 10u) | q.y;
            let at = (vec2<f32>(f32(tx), f32(ty)) + vec2<f32>(0.5, 0.5)) / f32(scale) - vec2<f32>(0.5, 0.5) - w.time.y * m.xy;
            let b = vec2<i32>(floor(at));
            let f = at - floor(at);
            var lo = vec2<i32>(0, 0);
            var hi = vec2<i32>(1, 1);
            if (f.x < 0.05) { hi.x = 0; }
            if (f.x > 0.95) { lo.x = 1; }
            if (f.y < 0.05) { hi.y = 0; }
            if (f.y > 0.95) { lo.y = 1; }
            for (var j = lo.y; j <= hi.y; j++) {
                for (var i = lo.x; i <= hi.x; i++) {
                    let c = b + vec2<i32>(i, j);
                    if (c.x >= 0 && c.y >= 0 && c.x < i32(mw) && c.y < i32(mh)) {
                        atomicMax(&landed[u32(c.y) * mw + u32(c.x)], e);
                    }
                }
            }
        }
    }
}

fn px(base: u32, at: vec2<i32>) -> vec3<f32> {
    let q = clamp(at, vec2<i32>(0, 0), vec2<i32>(w.dims.xy) - vec2<i32>(1, 1));
    let c = scratch[base + u32(q.y) * w.dims.x + u32(q.x)];
    return vec3<f32>(f32(c & 0xFFu), f32((c >> 8u) & 0xFFu), f32((c >> 16u) & 0xFFu));
}

// `at` in pixels of the inner resolution, a pixel's middle at .5
fn smooth_px(base: u32, at: vec2<f32>) -> vec3<f32> {
    let g = at - vec2<f32>(0.5, 0.5);
    let b = floor(g);
    let f = g - b;
    let i = vec2<i32>(b);
    return mix(mix(px(base, i), px(base, i + vec2<i32>(1, 0)), f.x), mix(px(base, i + vec2<i32>(0, 1)), px(base, i + vec2<i32>(1, 1)), f.x), f.y);
}

// A place of the picture (pixels of the inner resolution) in the scene's buffer, and back; a motion of the buffer in the picture.
fn to_buf(p: vec2<f32>) -> vec2<f32> {
    let s = f32(w.slots.w);
    return vec2<f32>(p.x - f32(w.offs.x) * s, p.y / f32(w.offs.w) - f32(w.offs.y) * s);
}
fn to_pic(b: vec2<f32>) -> vec2<f32> {
    let s = f32(w.slots.w);
    return vec2<f32>(b.x + f32(w.offs.x) * s, (b.y + f32(w.offs.y) * s) * f32(w.offs.w));
}
fn pm(v: vec2<f32>) -> vec2<f32> {
    return vec2<f32>(v.x, v.y * f32(w.offs.w));
}

// The motion picture at a place of the scene's buffer (pixels of the inner resolution); a is -1 outside it.
fn mot(at: vec2<f32>) -> vec4<f32> {
    let c = vec2<i32>(floor(at));
    if (c.x < 0 || c.y < 0 || c.x >= i32(w.dims.z * w.slots.w) || c.y >= i32(w.dims.w * w.slots.w)) {
        return vec4<f32>(0.0, 0.0, 0.0, -1.0);
    }
    return textureLoad(motion, c, 0);
}

fn depth_of(m: vec4<f32>) -> f32 {
    if (m.a < 0.5) {
        return -1.0;
    }
    return m.z;
}

// Is this place of the scene's buffer a pixel of a status bar? It lies under the mark of an overlay that stands still, and it has the
// same colour in the new picture and the one before (where such an overlay is see-through, the scene behind it shows and moves).
fn bar_at(at: vec2<f32>, m: vec4<f32>) -> bool {
    if (m.a < 2.5 || m.a > 3.5) {
        return false;
    }
    let q = vec2<i32>(floor(to_pic(at)));
    if (q.x < 0 || q.y < 0 || q.x >= i32(w.dims.x) || q.y >= i32(w.dims.y)) {
        return false;
    }
    let i = u32(q.y) * w.dims.x + u32(q.x);
    let a = scratch[w.slots.x + i];
    let b = scratch[w.slots.y + i];
    let d = abs(vec3<i32>(vec3<u32>(a & 0xFFu, (a >> 8u) & 0xFFu, (a >> 16u) & 0xFFu)) - vec3<i32>(vec3<u32>(b & 0xFFu, (b >> 8u) & 0xFFu, (b >> 16u) & 0xFFu)));
    return max(d.x, max(d.y, d.z)) <= 2;
}

// Is this place of the scene's buffer a pixel of a see-through effect (a shot, a flash)? It lies under an effect's mark, and the new
// picture there differs from what the scene's motion brings there from the picture before.
fn effect_at(at: vec2<f32>, m: vec4<f32>) -> bool {
    if (m.a < 4.5 || m.a > 5.5) {
        return false;
    }
    let q = vec2<i32>(floor(to_pic(at)));
    let r = vec2<i32>(floor(to_pic(at - m.xy * f32(w.slots.w))));
    if (q.x < 0 || q.y < 0 || q.x >= i32(w.dims.x) || q.y >= i32(w.dims.y)) {
        return false;
    }
    if (r.x < 0 || r.y < 0 || r.x >= i32(w.dims.x) || r.y >= i32(w.dims.y)) {
        return true;
    }
    let a = scratch[w.slots.x + u32(q.y) * w.dims.x + u32(q.x)];
    let b = scratch[w.slots.y + u32(r.y) * w.dims.x + u32(r.x)];
    let d = abs(vec3<i32>(vec3<u32>(a & 0xFFu, (a >> 8u) & 0xFFu, (a >> 16u) & 0xFFu)) - vec3<i32>(vec3<u32>(b & 0xFFu, (b >> 8u) & 0xFFu, (b >> 16u) & 0xFFu)));
    return max(d.x, max(d.y, d.z)) > 24;
}

fn alike(p: vec2<f32>, q: vec2<f32>) -> bool {
    let d = p - q;
    let lim = 0.3 + 0.05 * length(q);
    return dot(d, d) <= lim * lim;
}

// The new picture at a place between pixels (`at`: the made picture's pixels, a pixel's middle at .5), for a thing that moves by `mv`:
// of the four pixels around, only those of things that move so. A pixel of what lies beside it would leave a line of its colour along
// the thing's edge.
fn smooth_like(at: vec2<f32>, mv: vec2<f32>) -> vec3<f32> {
    let g = at - vec2<f32>(0.5, 0.5);
    let b = floor(g);
    let f = g - b;
    let i = vec2<i32>(b);
    var sum = vec3<f32>(0.0, 0.0, 0.0);
    var total = 0.0;
    for (var j = 0; j < 2; j++) {
        for (var k = 0; k < 2; k++) {
            let q = i + vec2<i32>(k, j);
            var part = 1.0 - f.x;
            if (k == 1) {
                part = f.x;
            }
            if (j == 1) {
                part = part * f.y;
            } else {
                part = part * (1.0 - f.y);
            }
            let m = mot(to_buf(vec2<f32>(q) + vec2<f32>(0.5, 0.5)));
            if (part > 0.0 && m.a >= 0.5 && alike(m.xy, mv)) {
                sum += px(w.slots.x, q) * part;
                total += part;
            }
        }
    }
    if (total < 0.001) {
        return px(w.slots.x, vec2<i32>(floor(at)));
    }
    return sum / total;
}

struct Try {
    mv: vec2<f32>,
    depth: f32,
    ok: bool,
    fx: bool,  // not taken because an effect (a shot, a flash) is there in the new picture
}

// Does something that moves by `mv` come to `b` (a place of the scene's buffer) at the made picture's time? It does when the new
// picture holds, that far on, a thing that moves so; one step nearer when its motion is a little different (a thing that turns).
fn try_motion(b: vec2<f32>, mv: vec2<f32>) -> Try {
    let k = w.time.y * f32(w.slots.w);
    let m1 = mot(b + k * mv);
    if (m1.a < 0.0 || bar_at(b + k * mv, m1)) {  // (what is behind a status bar or an effect in the new picture cannot be taken from it)
        return Try(mv, 0.0, false, false);
    }
    if (effect_at(b + k * mv, m1)) {
        return Try(mv, 0.0, false, true);
    }
    if (alike(m1.xy, mv)) {
        return Try(m1.xy, depth_of(m1), true, false);
    }
    let m2 = mot(b + k * m1.xy);
    if (m2.a < 0.0 || bar_at(b + k * m1.xy, m2)) {
        return Try(mv, 0.0, false, false);
    }
    if (effect_at(b + k * m1.xy, m2)) {
        return Try(mv, 0.0, false, true);
    }
    if (alike(m2.xy, m1.xy)) {
        return Try(m2.xy, depth_of(m2), true, false);
    }
    return Try(mv, 0.0, false, false);
}

@compute @workgroup_size(8, 8)
fn gather(@builtin(global_invocation_id) gid: vec3<u32>) {
    if (gid.x >= w.dims.x || gid.y >= w.dims.y) {
        return;
    }
    let scale = f32(w.slots.w);
    let at = vec2<f32>(gid.xy) + vec2<f32>(0.5, 0.5);
    let b = to_buf(at);  // in the scene's buffer
    var colour = px(w.slots.x, vec2<i32>(gid.xy));
    var how = vec3<f32>(0.0, 0.0, 0.0);  // PS2_FG_DEBUG: green its own motion, blue a motion that landed here, red taken from the picture before
    let own = mot(b);
    // (an effect's pixel stays as the new picture has it: the colour taken above)
    if (own.a >= 0.0 && !bar_at(b, own) && !effect_at(b, own)) {
        var found = false;
        var best = vec2<f32>(0.0, 0.0);
        var best_depth = -3.0;
        let first = try_motion(b, own.xy);
        let blocked = first.fx;  // its own motion brings an effect here: the new picture's colour stays (it has the effect's glow)
        if (first.ok) {
            found = true;
            best = first.mv;
            best_depth = first.depth;
            how = vec3<f32>(0.0, 96.0, 0.0);
        }
        let gc = b / scale - vec2<f32>(0.5, 0.5);
        let c0 = vec2<i32>(floor(gc));
        for (var j = 0; j < 2; j++) {
            for (var i = 0; i < 2; i++) {
                let c = c0 + vec2<i32>(i, j);
                if (c.x < 0 || c.y < 0 || c.x >= i32(w.dims.z) || c.y >= i32(w.dims.w)) {
                    continue;
                }
                let e = atomicLoad(&landed[u32(c.y) * w.dims.z + u32(c.x)]);
                if (e == 0u) {
                    continue;
                }
                let mv = (vec2<f32>(f32((e >> 10u) & 1023u), f32(e & 1023u)) - vec2<f32>(512.0, 512.0)) * 0.25;
                if (found && alike(mv, best)) {
                    continue;
                }
                let r = try_motion(b, mv);
                if (r.ok && (!found || r.depth > best_depth)) {
                    found = true;
                    best = r.mv;
                    best_depth = r.depth;
                    how = vec3<f32>(0.0, 0.0, 160.0);
                }
            }
        }
        if (found) {
            if (best.x != 0.0 || best.y != 0.0) {
                colour = smooth_like(at + w.time.y * pm(best) * scale, best);
            } else {
                how = vec3<f32>(0.0, 0.0, 0.0);
            }
        } else {
            how = vec3<f32>(160.0, 0.0, 0.0);
            // Nothing comes here: what shows at this time is hidden in the new picture (behind a thing that moved here, or outside the
            // screen's edge). It is in the picture before, and it moves the way of the farthest thing around.
            var far = own;
            var far_depth = depth_of(own);
            for (var r = 2; r <= 18; r = r * 3) {
                for (var k = 0; k < 8; k++) {
                    var n = k;
                    if (k >= 4) {
                        n = k + 1;
                    }
                    let m = mot(b + vec2<f32>(f32(n % 3 - 1), f32(n / 3 - 1)) * f32(r) * scale);
                    if (m.a < 0.0) {
                        continue;
                    }
                    let d = depth_of(m);
                    if (d < far_depth) {
                        far = m;
                        far_depth = d;
                    }
                }
            }
            let there = b - w.time.x * far.xy * scale;
            // (inside an effect's mark the new picture's colour stays: the picture before may not have the effect, a glow, there)
            if (!bar_at(there, mot(there)) && (own.a < 4.5 || own.a > 5.5) && !blocked) {
                colour = smooth_px(w.slots.y, at - w.time.x * pm(far.xy) * scale);
            }
        }
    }
    if (w.time.z > 0.5) {
        colour = colour * 0.6 + how;
    }
    let o = vec3<u32>(clamp(colour + vec3<f32>(0.5, 0.5, 0.5), vec3<f32>(0.0, 0.0, 0.0), vec3<f32>(255.0, 255.0, 255.0)));
    scratch[w.slots.z + gid.y * w.dims.x + gid.x] = o.x | (o.y << 8u) | (o.z << 16u) | 0xFF000000u;
}
)wgsl";

struct Motion {
    WGPUTexture texture = nullptr;
    WGPUTextureView view = nullptr;
    std::uint64_t serial = 0;  // of the scene it holds; 0: none
    std::uint64_t before = 0;  // of the scene its motion is measured from
    bool moving = false;
};

struct Shot {
    double due = 0.0;  // milliseconds on the steady clock
    float t = 0.0f;    // 0: the game's own picture; above: a made one, this far from the picture before to the new one; below: the picture
                       // before once more (nothing can be made for a picture that stands, a video, a cut: the screen still gets the rate)
};

struct Globals {
    bool tried = false, ok = false;
    WGPURenderPipeline raster = nullptr, raster_mark = nullptr;  // all of a pixel written, or only its kind (an overlay that stands still)
    WGPUBindGroupLayout raster_layout = nullptr, warp_layout = nullptr;
    WGPUComputePipeline scatter = nullptr, gather = nullptr;
    WGPUBuffer vertices = nullptr, raster_params = nullptr, warp_params = nullptr, landed = nullptr;
    std::uint64_t vertex_bytes = 0;
    std::uint32_t width = 0, height = 0, scale = 0;  // of the motion pictures: the scene's size in PS2 pixels, and the inner resolution's scale
    Motion motion[2];
    int next = 0;
    // for the next submit
    bool raster_pending = false, warp_pending = false;
    int raster_slot = 0, warp_slot = 0;
    std::vector<fg::Run> runs;
    // the picture at hand
    std::uint64_t shown = 0, shown_before = 0;  // the scene this picture shows, and the one the picture before showed
    std::int32_t rows = 1;  // the picture's rows for each of the scene's buffer (2: a display of half the lines)
    bool steady = false;  // fg::Boundary::steady: a picture of half the lines can be moved like a whole one
    std::int32_t dx = 0, dy = 0;
    std::uint32_t out_width = 0, out_height = 0;  // of the made picture
    // the pictures still to show, and their clock
    std::deque<Shot> shots;
    std::uint32_t blit[8] = {};
    std::uint32_t cur = 0, prev = 0;
    int shot_slot = -1;
    // The clock is the game's own: the time its thread handed each picture over (`posted`), not the time this thread came to it, which
    // the showing of the pictures before delays. A clock read here would feed its own delays back into the rate.
    bool have_clock = false;
    double posted = 0.0, posted_before = 0.0, gaps[3] = {};
    double refresh = 1000.0 / 59.94;  // the time between two of the game's refreshes, as measured (kept within 3 % of the console's)
    double base = 0.0, period = 1000.0 / 59.94;
    int repeats = 0, count_before = 1;  // the refreshes the picture at hand has been shown again, and how many the one before stood for
    int stood = 0;                      // of `repeats`, the refreshes with a picture that was shown itself (the clock went on with each)
    int fast = 0;
    double reach_ms = 4.0;   // how long after a picture is handed over this thread comes to it, evened out (its own waits not counted)
    double submit_ms = 1.0;  // how long giving the chip a frame's work takes, evened out
    double settled_ms = 0.0; // how long settle() took for the picture at hand
    double drop_ms = 4.0;    // a made picture this long past its time is not shown any more
    std::uint64_t made = 0, real = 0, again = 0, late = 0;
    // PS2_FG_LOG: the times between the pictures shown
    double last_shown = 0.0, gap_sum = 0.0, gap_square = 0.0, gap_worst = 0.0;
    std::uint64_t gap_count = 0;
    double behind[9] = {}, took[9] = {};  // per place in the row of a picture's shots: how long after its time it was begun, and how long showing it took
    std::uint64_t behind_count[9] = {};
} g;

double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::uint32_t out_base() { return g_copy_words + 2u * g_field_words; }

bool make() {
    if (g.tried) return g.ok;
    g.tried = true;
    // a program the chip's driver refuses must not end the game: what is made here is checked, and without it the game's own pictures show
    wgpuDevicePushErrorScope(g_device, WGPUErrorFilter_Validation);
    const auto module_of = [](const char *code) {
        WGPUShaderSourceWGSL source = WGPU_SHADER_SOURCE_WGSL_INIT;
        source.code = view(code);
        WGPUShaderModuleDescriptor md = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
        md.nextInChain = &source.chain;
        return wgpuDeviceCreateShaderModule(g_device, &md);
    };
    {
        WGPUShaderModule module = module_of(kMotionShader);
        WGPUBindGroupLayoutEntry le[3] = {WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT, WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT, WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT};
        le[0].binding = 0;
        le[0].visibility = WGPUShaderStage_Fragment;
        le[0].buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        le[1].binding = 1;
        le[1].visibility = WGPUShaderStage_Fragment;
        le[1].buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        le[2].binding = 2;
        le[2].visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
        le[2].buffer.type = WGPUBufferBindingType_Uniform;
        WGPUBindGroupLayoutDescriptor ld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
        ld.entryCount = 3;
        ld.entries = le;
        g.raster_layout = wgpuDeviceCreateBindGroupLayout(g_device, &ld);
        WGPUPipelineLayoutDescriptor pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
        pld.bindGroupLayoutCount = 1;
        pld.bindGroupLayouts = &g.raster_layout;
        WGPUPipelineLayout layout = wgpuDeviceCreatePipelineLayout(g_device, &pld);
        WGPUVertexAttribute attributes[3] = {WGPU_VERTEX_ATTRIBUTE_INIT, WGPU_VERTEX_ATTRIBUTE_INIT, WGPU_VERTEX_ATTRIBUTE_INIT};
        for (int i = 0; i < 3; ++i) {
            attributes[i].format = WGPUVertexFormat_Float32x2;
            attributes[i].offset = static_cast<std::uint64_t>(i) * 8;
            attributes[i].shaderLocation = static_cast<std::uint32_t>(i);
        }
        WGPUVertexBufferLayout vb = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        vb.arrayStride = sizeof(fg::MotionVertex);
        vb.stepMode = WGPUVertexStepMode_Vertex;
        vb.attributeCount = 3;
        vb.attributes = attributes;
        WGPUColorTargetState color = WGPU_COLOR_TARGET_STATE_INIT;
        color.format = WGPUTextureFormat_RGBA16Float;
        WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
        fragment.module = module;
        fragment.entryPoint = view("fs");
        fragment.targetCount = 1;
        fragment.targets = &color;
        WGPURenderPipelineDescriptor rd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        rd.layout = layout;
        rd.vertex.module = module;
        rd.vertex.entryPoint = view("vs");
        rd.vertex.bufferCount = 1;
        rd.vertex.buffers = &vb;
        rd.primitive.topology = WGPUPrimitiveTopology_TriangleList;
        rd.primitive.cullMode = WGPUCullMode_None;
        rd.fragment = &fragment;
        g.raster = wgpuDeviceCreateRenderPipeline(g_device, &rd);
        color.writeMask = WGPUColorWriteMask_Alpha;
        g.raster_mark = wgpuDeviceCreateRenderPipeline(g_device, &rd);
        wgpuPipelineLayoutRelease(layout);
        wgpuShaderModuleRelease(module);
    }
    {
        WGPUShaderModule module = module_of(kWarpShader);
        WGPUBindGroupLayoutEntry le[4] = {WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT, WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT, WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT, WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT};
        le[0].binding = 0;
        le[0].visibility = WGPUShaderStage_Compute;
        le[0].buffer.type = WGPUBufferBindingType_Storage;
        le[1].binding = 1;
        le[1].visibility = WGPUShaderStage_Compute;
        le[1].buffer.type = WGPUBufferBindingType_Storage;
        le[2].binding = 2;
        le[2].visibility = WGPUShaderStage_Compute;
        le[2].buffer.type = WGPUBufferBindingType_Uniform;
        le[3].binding = 3;
        le[3].visibility = WGPUShaderStage_Compute;
        le[3].texture.sampleType = WGPUTextureSampleType_Float;
        le[3].texture.viewDimension = WGPUTextureViewDimension_2D;
        WGPUBindGroupLayoutDescriptor ld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
        ld.entryCount = 4;
        ld.entries = le;
        g.warp_layout = wgpuDeviceCreateBindGroupLayout(g_device, &ld);
        WGPUPipelineLayoutDescriptor pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
        pld.bindGroupLayoutCount = 1;
        pld.bindGroupLayouts = &g.warp_layout;
        WGPUPipelineLayout layout = wgpuDeviceCreatePipelineLayout(g_device, &pld);
        WGPUComputePipelineDescriptor cd = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
        cd.layout = layout;
        cd.compute.module = module;
        cd.compute.entryPoint = view("scatter");
        g.scatter = wgpuDeviceCreateComputePipeline(g_device, &cd);
        cd.compute.entryPoint = view("gather");
        g.gather = wgpuDeviceCreateComputePipeline(g_device, &cd);
        wgpuPipelineLayoutRelease(layout);
        wgpuShaderModuleRelease(module);
    }
    g.raster_params = make_buffer(48, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
    g.warp_params = make_buffer(64, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
    struct Check {
        bool done = false, failed = false;
    } check;
    WGPUPopErrorScopeCallbackInfo cb = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_AllowProcessEvents;
    cb.callback = [](WGPUPopErrorScopeStatus, WGPUErrorType type, WGPUStringView message, void *user, void *) {
        Check &c = *static_cast<Check *>(user);
        if (type != WGPUErrorType_NoError) {
            c.failed = true;
            std::fprintf(stderr, "[gpu] pictures between the game's: %.*s\n", static_cast<int>(message.length == WGPU_STRLEN ? std::strlen(message.data) : message.length), message.data);
        }
        c.done = true;
    };
    cb.userdata1 = &check;
    wgpuDevicePopErrorScope(g_device, cb);
    wait_until(check.done);
    g.ok = !check.failed && g.raster && g.raster_mark && g.scatter && g.gather && g.raster_params && g.warp_params;
    if (!g.ok) std::fprintf(stderr, "[gpu] the pictures between the game's cannot be made here (the graphics chip refused their programs): the game's own pictures are shown\n");
    return g.ok;
}

// The motion pictures and the landing cells, for pictures of this size.
bool size(std::uint32_t width, std::uint32_t height) {
    if (g.width == width && g.height == height && g.scale == g_scale && g.landed) return true;
    for (Motion &m : g.motion) {
        if (m.view) wgpuTextureViewRelease(m.view);
        if (m.texture) wgpuTextureRelease(m.texture);
        m = Motion{};
    }
    if (g.landed) wgpuBufferRelease(g.landed);
    g.landed = nullptr;
    g.width = g.height = 0;
    g.raster_pending = g.warp_pending = false;
    for (Motion &m : g.motion) {
        WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
        td.size = {width * g_scale, height * g_scale, 1};
        td.format = WGPUTextureFormat_RGBA16Float;
        td.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc;
        m.texture = wgpuDeviceCreateTexture(g_device, &td);
        if (!m.texture) return false;
        m.view = wgpuTextureCreateView(m.texture, nullptr);
    }
    g.landed = make_buffer(static_cast<std::uint64_t>(width) * height * 4, WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst);
    if (!g.landed) return false;
    g.width = width;
    g.height = height;
    g.scale = g_scale;
    return true;
}

Motion *motion_of(std::uint64_t serial) {
    if (!serial) return nullptr;
    for (Motion &m : g.motion)
        if (m.serial == serial && m.view) return &m;
    return nullptr;
}

bool pending() { return g.raster_pending || g.warp_pending; }

// The end of a picture (gs.cpp, before the picture is shown or read): the scene drawn since the last one gets its motion picture with
// the next submit, while its depth buffer still holds it.
void boundary(const fg::Boundary &b, const DisplaySource &src) {
    g.shown = b.shown;
    g.steady = b.steady;
    g.rows = src.halved ? 2 : 1;
    g.dx = b.dx;
    g.dy = b.dy;
    if (!b.scene) return;
    const fg::Scene &scene = *b.scene;
    if (g_live || hwcache::g_on || !src.width || !src.height || src.width > 1024 || src.height > 1024 || src.width * src.height > (1u << 19) || !make() || !size(src.width, src.halved ? (src.height + 1) / 2 : src.height)) {
        g.shown = 0;
        return;
    }
    Motion &m = g.motion[g.next];
    m.serial = scene.serial;
    m.before = scene.before;
    m.moving = scene.moving && !scene.vertices.empty();
    const std::uint32_t zbits = (scene.zpsm == 0x32 || scene.zpsm == 0x3A) ? 16 : scene.zpsm == 0x31 ? 24 : 32;
    if (!m.moving) return;  // a scene that stands still is never moved: its motion picture is not needed
    post::drain();
    const std::uint64_t bytes = scene.vertices.size() * sizeof(fg::MotionVertex);
    if (g.vertex_bytes < bytes) {
        if (g.vertices) wgpuBufferRelease(g.vertices);
        g.vertex_bytes = std::max<std::uint64_t>(bytes * 2, 1u << 20);
        g.vertices = make_buffer(g.vertex_bytes, WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst);
    }
    wgpuQueueWriteBuffer(g_queue, g.vertices, 0, scene.vertices.data(), bytes);
    std::uint32_t f[5];
    fmt_words(scene.zpsm, scene.zbp, scene.fbw, f);
    struct {
        float size[4];
        std::uint32_t f0[4], f1[4];
    } params = {{static_cast<float>(g.width * g_scale), static_cast<float>(g.height * g_scale), static_cast<float>(g_scale), 1.0f / static_cast<float>((1ull << zbits) - 1)},
                {f[0], f[1], f[2], f[3]}, {f[4], g_scale, 0, 0}};
    wgpuQueueWriteBuffer(g_queue, g.raster_params, 0, &params, sizeof params);
    g.runs = scene.runs;
    g.raster_slot = g.next;
    g.raster_pending = true;
    g.next ^= 1;
}

// A made picture for the next submit: `t` of the way from the picture at `prev` to the one at `cur` (places in the scratch buffer), into
// the third picture place.
void warp(const Motion &m, float t, std::uint32_t cur, std::uint32_t prev, std::uint32_t width, std::uint32_t height) {
    static const bool debug = !os::env("PS2_FG_DEBUG").empty();  // each pixel of a made picture tinted by how it was made (the gather shader)
    post::drain();
    struct {
        std::uint32_t dims[4], slots[4];
        float time[4];
        std::int32_t offs[4];
    } params = {{width * g_scale, height * g_scale, g.width, g.height}, {cur, prev, out_base(), g_scale}, {t, 1.0f - t, debug ? 1.0f : 0.0f, 0.0f}, {g.dx, g.dy, g_scale > 1 ? 2 : 1, g.rows}};
    wgpuQueueWriteBuffer(g_queue, g.warp_params, 0, &params, sizeof params);
    g.out_width = width * g_scale;
    g.out_height = height * g_scale;
    g.warp_slot = static_cast<int>(&m - g.motion);
    g.warp_pending = true;
}

// submit(): after the frame's drawing work.
void encode(WGPUCommandEncoder enc) {
    if (g.raster_pending) {
        g.raster_pending = false;
        WGPUBindGroupEntry e[3] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
        e[0].binding = 0;
        e[0].buffer = g_vram;
        e[0].size = WGPU_WHOLE_SIZE;
        e[1].binding = 1;
        e[1].buffer = g_tables;
        e[1].size = WGPU_WHOLE_SIZE;
        e[2].binding = 2;
        e[2].buffer = g.raster_params;
        e[2].size = 48;
        WGPUBindGroupDescriptor bd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        bd.layout = g.raster_layout;
        bd.entryCount = 3;
        bd.entries = e;
        WGPUBindGroup group = wgpuDeviceCreateBindGroup(g_device, &bd);
        WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        color.view = g.motion[g.raster_slot].view;
        color.loadOp = WGPULoadOp_Clear;
        color.storeOp = WGPUStoreOp_Store;
        color.clearValue = WGPUColor{0.0, 0.0, 0.0, 0.0};
        WGPURenderPassDescriptor rd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        rd.colorAttachmentCount = 1;
        rd.colorAttachments = &color;
        WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &rd);
        wgpuRenderPassEncoderSetBindGroup(rp, 0, group, 0, nullptr);
        wgpuRenderPassEncoderSetVertexBuffer(rp, 0, g.vertices, 0, WGPU_WHOLE_SIZE);
        int current = -1;
        for (const fg::Run &r : g.runs) {
            if (r.sc[0] >= g.width || r.sc[1] >= g.height) continue;
            if (current != (r.mark ? 1 : 0)) {
                current = r.mark ? 1 : 0;
                wgpuRenderPassEncoderSetPipeline(rp, r.mark ? g.raster_mark : g.raster);
            }
            wgpuRenderPassEncoderSetScissorRect(rp, r.sc[0] * g.scale, r.sc[1] * g.scale, std::min(r.sc[2], g.width - r.sc[0]) * g.scale, std::min(r.sc[3], g.height - r.sc[1]) * g.scale);
            wgpuRenderPassEncoderDraw(rp, r.count, 1, r.first, 0);
        }
        wgpuRenderPassEncoderEnd(rp);
        wgpuRenderPassEncoderRelease(rp);
        wgpuBindGroupRelease(group);
    }
    if (g.warp_pending) {
        g.warp_pending = false;
        wgpuCommandEncoderClearBuffer(enc, g.landed, 0, static_cast<std::uint64_t>(g.width) * g.height * 4);
        WGPUBindGroupEntry e[4] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
        e[0].binding = 0;
        e[0].buffer = g_scratch;
        e[0].size = WGPU_WHOLE_SIZE;
        e[1].binding = 1;
        e[1].buffer = g.landed;
        e[1].size = WGPU_WHOLE_SIZE;
        e[2].binding = 2;
        e[2].buffer = g.warp_params;
        e[2].size = 64;
        e[3].binding = 3;
        e[3].textureView = g.motion[g.warp_slot].view;
        WGPUBindGroupDescriptor bd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        bd.layout = g.warp_layout;
        bd.entryCount = 4;
        bd.entries = e;
        WGPUBindGroup group = wgpuDeviceCreateBindGroup(g_device, &bd);
        WGPUComputePassDescriptor cd = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
        WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, &cd);
        wgpuComputePassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
        wgpuComputePassEncoderSetPipeline(pass, g.scatter);
        wgpuComputePassEncoderDispatchWorkgroups(pass, (g.width + 7) / 8, (g.height + 7) / 8, 1);
        wgpuComputePassEncoderSetPipeline(pass, g.gather);
        wgpuComputePassEncoderDispatchWorkgroups(pass, (g.out_width + 7) / 8, (g.out_height + 7) / 8, 1);
        wgpuComputePassEncoderEnd(pass);
        wgpuComputePassEncoderRelease(pass);
        wgpuBindGroupRelease(group);
    }
}

// A scale change made new buffers: what was to be shown is gone with them.
void reset() {
    g.shots.clear();
    g.raster_pending = g.warp_pending = false;
    for (Motion &m : g.motion) m.serial = 0;
    g.shown = g.shown_before = 0;
    g.shot_slot = -1;
    g.have_clock = false;
}

void write_ppm(const std::string &path, const std::uint32_t *rgba, std::uint32_t width, std::uint32_t height) {
    std::FILE *f = os::open(path, "wb");
    if (!f) return;
    std::fprintf(f, "P6\n%u %u\n255\n", width, height);
    std::vector<std::uint8_t> row(static_cast<std::size_t>(width) * 3);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::uint32_t c = rgba[static_cast<std::size_t>(y) * width + x];
            row[x * 3] = static_cast<std::uint8_t>(c);
            row[x * 3 + 1] = static_cast<std::uint8_t>(c >> 8);
            row[x * 3 + 2] = static_cast<std::uint8_t>(c >> 16);
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    std::fclose(f);
}

// Can a picture be made between the picture before and this one? `m` is the motion picture of the scene this one shows.
bool can_make_from(const Motion *m, std::uint64_t shown_before, const DisplaySource &src, bool have_previous) {
    return m && m->moving && m->before && m->before == shown_before && have_previous && (!src.halved || g.steady)
        && static_cast<std::uint64_t>(src.width) * g_scale * src.height * g_scale <= g_field_words;
}

// PS2_FG_DUMP=<folder>, a run without a window: the picture, the one made for half way from the picture before, and the motion picture
// used for it, as files. Keeps the two picture places of the scratch buffer itself (present() does in a window).
void dump(const DisplaySource &src, std::uint32_t frame) {
    static std::uint32_t field = 0, last_width = 0, last_height = 0;
    static bool have = false;
    const std::uint32_t cur = field_base(field), prev = field_base(field + 1);
    const std::uint32_t width = src.width * g_scale, height = src.height * g_scale;
    if (static_cast<std::uint64_t>(width) * height > g_field_words) return;
    flush_all();
    push_display(src, cur, display_params(src, cur));
    Motion *m = motion_of(g.shown);
    const bool wanted = fg::dump_wanted(frame);
    const bool made = can_make_from(m, g.shown_before, src, have && last_width == src.width && last_height == src.height);
    submit();
    if (wanted) {
        char name[64];
        const std::string dir = fg::dump_dir();
        std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height);
        read_back(g_scratch, pixels.size() * 4, pixels.data(), static_cast<std::uint64_t>(cur) * 4);
        std::snprintf(name, sizeof name, "/f%05u_b_real.ppm", frame);
        write_ppm(dir + name, pixels.data(), width, height);
        if (made) {
            const auto from = std::chrono::steady_clock::now();
            warp(*m, 0.5f, cur, prev, src.width, src.height);
            submit();
            read_back(g_scratch, pixels.size() * 4, pixels.data(), static_cast<std::uint64_t>(out_base()) * 4);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
            std::snprintf(name, sizeof name, "/f%05u_a_made.ppm", frame);
            write_ppm(dir + name, pixels.data(), width, height);
            // the motion picture: red and green the motion (grey: none), blue what is known there
            const std::uint32_t mw = g.width * g.scale, mh = g.height * g.scale;
            const std::uint32_t stride = (mw * 8 + 255) / 256 * 256;
            const std::uint64_t bytes = static_cast<std::uint64_t>(stride) * mh;
            WGPUBuffer buffer = make_buffer(bytes, WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst);
            WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g_device, nullptr);
            WGPUTexelCopyTextureInfo from_texture = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            from_texture.texture = m->texture;
            WGPUTexelCopyBufferInfo to = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
            to.buffer = buffer;
            to.layout.bytesPerRow = stride;
            to.layout.rowsPerImage = mh;
            const WGPUExtent3D extent = {mw, mh, 1};
            wgpuCommandEncoderCopyTextureToBuffer(enc, &from_texture, &to, &extent);
            WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
            wgpuQueueSubmit(g_queue, 1, &cmd);
            wgpuCommandBufferRelease(cmd);
            wgpuCommandEncoderRelease(enc);
            bool done = false;
            WGPUBufferMapCallbackInfo cb = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
            cb.mode = WGPUCallbackMode_AllowProcessEvents;
            cb.callback = [](WGPUMapAsyncStatus, WGPUStringView, void *flag, void *) { *static_cast<bool *>(flag) = true; };
            cb.userdata1 = &done;
            wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, bytes, cb);
            wait_until(done);
            if (const void *mapped = wgpuBufferGetConstMappedRange(buffer, 0, bytes)) {
                const auto half = [](std::uint16_t h) {
                    const int e = (h >> 10) & 31, f = h & 1023;
                    const float v = e == 0 ? std::ldexp(static_cast<float>(f), -24) : e == 31 ? 65536.0f : std::ldexp(static_cast<float>(f + 1024), e - 25);
                    return (h & 0x8000) ? -v : v;
                };
                std::vector<std::uint32_t> look(static_cast<std::size_t>(mw) * mh);
                std::uint64_t counts[5] = {};
                double far = 0.0;
                for (std::uint32_t y = 0; y < mh; ++y) {
                    const std::uint16_t *line = reinterpret_cast<const std::uint16_t *>(static_cast<const std::uint8_t *>(mapped) + static_cast<std::size_t>(y) * stride);
                    for (std::uint32_t x = 0; x < mw; ++x) {
                        const float p[4] = {half(line[x * 4]), half(line[x * 4 + 1]), half(line[x * 4 + 2]), half(line[x * 4 + 3])};
                        const int kind = std::clamp(static_cast<int>(p[3] + 0.5f), 0, 4);
                        ++counts[kind];
                        far = std::max(far, static_cast<double>(std::hypot(p[0], p[1])));
                        const auto channel = [](float v) { return static_cast<std::uint32_t>(std::clamp(128.0f + v * 8.0f, 0.0f, 255.0f)); };
                        look[static_cast<std::size_t>(y) * mw + x] = channel(p[0]) | (channel(p[1]) << 8) | (static_cast<std::uint32_t>(kind * 60) << 16);
                    }
                }
                std::snprintf(name, sizeof name, "/f%05u_c_motion.ppm", frame);
                write_ppm(dir + name, look.data(), mw, mh);
                std::fprintf(stderr, "[fg] frame %u: of %u pixels %llu unknown, %llu not found, %llu found, %llu over all; the farthest moved %.1f pixels; made in %.1f ms with the read\n", frame,
                             mw * mh, static_cast<unsigned long long>(counts[0]), static_cast<unsigned long long>(counts[1]), static_cast<unsigned long long>(counts[2]),
                             static_cast<unsigned long long>(counts[3] + counts[4]), far, ms);
            }
            wgpuBufferUnmap(buffer);
            wgpuBufferRelease(buffer);
        } else {
            std::fprintf(stderr, "[fg] frame %u: no picture made (%s)\n", frame,
                         !have ? "no picture before" : !g.shown ? "the picture shows no scene that was recorded" : !m ? "no motion picture for the scene shown" : !m->moving ? "nothing moved"
                         : m->before != g.shown_before ? "the picture before showed another scene than the motion is measured from" : "the size changed");
        }
    }
    ++field;
    have = true;
    last_width = src.width;
    last_height = src.height;
    if (g.shown) g.shown_before = g.shown;  // a picture that shows nothing known is taken for the same picture once more
}

// One picture to the window: a made one (its moving goes with this submit) or the game's own.
void show(const Shot &s) {
    post::drain();
    std::uint32_t words[8];
    std::memcpy(words, g.blit, sizeof words);
    const float sw = static_cast<float>(g_surface_width), sh = static_cast<float>(g_surface_height);
    const float aspect = ps2::picture_aspect();
    const float vw = std::min(sw, sh * aspect), vh = vw / aspect;
    words[5] = static_cast<std::uint32_t>(vw);
    words[6] = static_cast<std::uint32_t>(vh);
    words[7] = ps2::video_options();
    if (s.t > 0.0f) {
        if (g.shot_slot < 0 || !g.motion[g.shot_slot].view) return;
        warp(g.motion[g.shot_slot], s.t, g.cur, g.prev, words[0] / g_scale, words[1] / g_scale);
        words[2] = out_base();
        words[4] = 0;
        ++g.made;
    } else if (s.t < 0.0f) {
        words[2] = g.prev;
        words[4] = 0;
        ++g.again;
    } else {
        ++g.real;
    }
    wgpuQueueWriteBuffer(g_queue, g_blit_params, 0, words, sizeof words);
    hdr_poll();
    WGPUSurfaceTexture st = WGPU_SURFACE_TEXTURE_INIT;
    wgpuSurfaceGetCurrentTexture(g_surface, &st);
    if (st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal && st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
        if (st.texture) wgpuTextureRelease(st.texture);
        if (st.status == WGPUSurfaceGetCurrentTextureStatus_Outdated || st.status == WGPUSurfaceGetCurrentTextureStatus_Lost) configure_surface();
        if (pending()) submit();
        return;
    }
    WGPUTextureView target = wgpuTextureCreateView(st.texture, nullptr);
    submit(target);
#ifndef __EMSCRIPTEN__
    wgpuSurfacePresent(g_surface);
#endif
    ps2::count_picture_shown();
    wgpuTextureViewRelease(target);
    wgpuTextureRelease(st.texture);
    const double now = now_ms();
    if (g.last_shown > 0.0 && now - g.last_shown < 100.0) {
        const double gap = now - g.last_shown;
        g.gap_sum += gap;
        g.gap_square += gap * gap;
        g.gap_worst = std::max(g.gap_worst, gap);
        ++g.gap_count;
    }
    g.last_shown = now;
}

void wait_until_ms(double due) {
    for (;;) {
        const double left = due - now_ms();
        if (left <= 0.0) return;
        if (left > 2.0) std::this_thread::sleep_for(std::chrono::microseconds(static_cast<long long>((left - 1.5) * 1000.0)));
        else std::this_thread::yield();
    }
}

// Shows the first of the waiting pictures, now.
void show_front() {
    const Shot s = g.shots.front();
    g.shots.pop_front();
    const double begun = now_ms();
    if (begun - s.due > 3.0) ++g.late;
    show(s);
    const int place = s.t > 0.0f ? std::clamp(static_cast<int>(s.t * 8.0f + 0.5f), 1, 7) : s.t < 0.0f ? 0 : 8;
    g.behind[place] += begun - s.due;
    g.took[place] += now_ms() - begun;
    ++g.behind_count[place];
}

// Shows the pictures whose time has come. `spin`: the thread has nothing else to do, so when the next one is less than this many
// milliseconds away it waits for that one (and only that one: the game's next commands are not kept waiting for the ones after).
void tick(double spin) {
    while (!g.shots.empty()) {
        const Shot &s = g.shots.front();
        const double now = now_ms();
        if (s.due > now) {
            if (s.due - now > spin) return;
            wait_until_ms(s.due);
            spin = 0.0;
        } else if (s.t > 0.0f ? now - s.due > g.drop_ms : s.t < 0.0f && g.shots.size() > 1 && now > g.shots[1].due - 1.0) {
            // a made picture whose time is long past (this thread was held up): the next one is due. The picture before once more
            // is the picture the screen has, so it is only left out when the next one's time has come.
            g.shots.pop_front();
            ++g.late;
            continue;
        }
        show_front();
    }
}

// The game's next picture is here: what is still to be shown of the one before. Never a long wait, which would hold the game back: a
// picture due within 2.5 ms is waited for; of the others the made ones are left out and the game's own is shown now. (That happens
// when the game drew a picture sooner than the ones before it let expect.)
void settle() {
    const double begun = now_ms();
    if (g.shown && g.shown == g.shown_before) {  // the same picture once more: the pictures made for it go on
        tick(0.0);
    } else {
        while (!g.shots.empty()) {
            const Shot &s = g.shots.front();
            const double now = now_ms();
            if (s.due - now > 2.5) {
                if (s.t != 0.0f) {
                    g.shots.pop_front();
                    ++g.late;
                    continue;
                }
            } else if (s.due > now) {
                wait_until_ms(s.due);
            }
            show_front();
        }
    }
    g.settled_ms = now_ms() - begun;
}

// Milliseconds until the next picture is to be shown; negative: none waits.
double due_in() { return g.shots.empty() ? -1.0 : std::max(0.0, g.shots.front().due - now_ms()); }

// present(): the game's new picture is in the scratch buffer at `blit[2]` (its display step is among the commands), the one before at
// `blit[3]`. Sets the times of this picture and of the made ones before it and gives the chip the frame's work; tick() shows them.
// False: this picture is to be shown the usual way, now (the rate is the game's, or the game runs faster than its rate).
bool schedule(const DisplaySource &src, const std::uint32_t blit[8], bool have_previous) {
    const int target = fg::target();
    const std::uint64_t shown_before = g.shown_before;
    if (g.shown) g.shown_before = g.shown;  // a picture that shows nothing known is taken for the same picture once more
    if (!target || g_live || hwcache::g_on || g_profile_out) {
        g.have_clock = false;
        g.shots.clear();  // (this picture is shown now: none of an older one after it)
        return false;
    }
    const double nominal = g_options.pal ? 20.0 : 1001.0 / 60.0;
    const double now = now_ms();
    const double posted = g.posted > 0.0 ? std::min(g.posted, now) : now;
    // the time between the game's refreshes, each one counted, so early and late ones even out; never far from the console's, whatever
    // the measurements say
    const double gap = posted - g.posted_before;
    g.posted_before = posted;
    g.gaps[2] = g.gaps[1], g.gaps[1] = g.gaps[0], g.gaps[0] = gap;
    const double mean = (g.gaps[0] + g.gaps[1] + g.gaps[2]) / 3.0;
    if (gap > 0.9 * nominal && gap < 1.1 * nominal) g.refresh = std::clamp(g.refresh + 0.02 * (gap - g.refresh), 0.97 * nominal, 1.03 * nominal);
    // three in a row faster than the console (the speed limit is off): no time to show more pictures. One that comes early after a late
    // one is not that.
    if (mean < 0.75 * nominal) g.fast = 30;
    else if (g.fast) --g.fast;
    if (g.fast) {
        g.have_clock = false;
        g.repeats = 0;
        g.shots.clear();
        return false;
    }
    // The same scene once more. A game that draws every second picture: the pictures made for the first go on, the screen has it. With
    // none waiting it is a picture that stands (a menu, a pause; what is drawn over the scene may still change): it is shown like any
    // other that nothing can be made for, and the count of the refreshes goes on for the scene that comes next.
    const bool again = g.shown && g.shown == shown_before;
    if (again) {
        ++g.repeats;
        if (!g.shots.empty() || (src.halved && !g.steady)) {
            submit();
            return true;
        }
    }
    // How many refreshes a picture of the game stands for is counted, not timed: the picture before this one did for `count`. The next
    // is taken to do for the fewer of the last two (one picture the game was late with does not stretch the ones after it: pictures
    // set over too long a time would have to be left out when the game's next one comes, ones set over too short a time only stand).
    const int count = std::min(g.repeats + 1 - g.stood, 4);
    double period = g.refresh;  // a picture that stands does for one refresh
    if (!again) {
        g.repeats = 0;
        const int refreshes = std::min(count, g.count_before);
        g.count_before = count;
        period = g.period = refreshes * g.refresh;
    }
    // The first picture is shown this long after the game handed its picture over: the time this thread takes to come to it and to
    // give the chip the frame's work, and a millisecond and a half more, so a picture that comes a little late is still in time.
    // (This thread comes to a picture some milliseconds after the game hands it over: it draws the picture's commands first. Longer
    // times are followed at once, shorter ones slowly: a picture set too early is shown late.)
    const double reach = std::clamp(now - posted - g.settled_ms, 0.0, 12.0);
    g.reach_ms += (reach > g.reach_ms ? 0.3 : 0.03) * (reach - g.reach_ms);
    const double lead = std::clamp(1.5 + g.reach_ms + g.submit_ms, 2.0, 16.0);
    // No more pictures than fit: the last one of a picture's row must be shown before this thread comes to the game's next picture,
    // or it falls behind the game's.
    int factor = std::clamp(static_cast<int>(std::lround(target * period / 1000.0)), 1, 8);
    while (factor > 1 && period / factor < lead - g.reach_ms + 0.5) --factor;
    // (the clock has gone on with each picture that stood: `stood` of the refreshes counted are in it already)
    const double wanted = posted + lead, passed = (again ? 1 : count) * g.refresh;
    if (!g.have_clock || std::fabs(wanted - (g.base + passed)) > 0.5 * g.refresh) g.base = wanted;
    else g.base += passed + 0.1 * (wanted - (g.base + passed));
    g.have_clock = true;
    g.stood = again ? g.stood + 1 : 0;
    g.drop_ms = std::max(2.0, 0.5 * period / factor);

    Motion *m = again ? nullptr : motion_of(g.shown);
    const bool made = !again && factor > 1 && can_make_from(m, shown_before, src, have_previous);
    std::memcpy(g.blit, blit, sizeof g.blit);
    g.cur = blit[2];
    g.prev = blit[3];
    g.shot_slot = made ? static_cast<int>(m - g.motion) : -1;
    const double step = period / factor;
    if (made)
        for (int k = 1; k < factor; ++k) g.shots.push_back(Shot{g.base + (k - 1) * step, static_cast<float>(k) / static_cast<float>(factor)});
    else if (have_previous && (!src.halved || g.steady))  // nothing to make: the picture before stays for those times, shown again, so the rate is the asked one
        for (int k = 1; k < factor; ++k) g.shots.push_back(Shot{g.base + (k - 1) * step, -1.0f});
    g.shots.push_back(Shot{g.base + (factor - 1) * step, 0.0f});
    submit();  // the frame's work starts on the chip now; the pictures follow at their times
    g.submit_ms += 0.1 * (std::min(now_ms() - now, 8.0) - g.submit_ms);
    tick(0.0);
    static const bool log = !os::env("PS2_FG_LOG").empty();
    if (log) {
        static std::uint64_t pictures = 0, with = 0;
        with += made;
        // why none was made, counted: no scene known for the picture, a scene that stands still, a cut, another scene shown before,
        // no picture before, a picture of half the lines, too large
        static std::uint32_t why[8] = {};
        if (!made) {
            const int reason = factor <= 1 ? 0 : !m ? 1 : !m->moving ? 2 : !m->before ? 3 : m->before != shown_before ? 4 : !have_previous ? 5 : src.halved && !g.steady ? 6 : 7;
            ++why[reason];
        }
        if ((pictures + 1) % 300 == 0) {
            static std::uint64_t made_before = 0, real_before = 0, again_before = 0;
            std::fprintf(stderr, "[fg] shown: %llu of the game's, %llu made, %llu once more. None made: %u no time, %u standing (no motion picture), %u nothing moved, %u a cut, "
                         "%u another scene before, %u no picture before, %u half lines, %u too large\n", static_cast<unsigned long long>(g.real - real_before),
                         static_cast<unsigned long long>(g.made - made_before), static_cast<unsigned long long>(g.again - again_before), why[0], why[1], why[2], why[3], why[4], why[5],
                         why[6], why[7]);
            made_before = g.made, real_before = g.real, again_before = g.again;
            std::memset(why, 0, sizeof why);
        }
        if (++pictures % 300 == 0) {
            const double n = static_cast<double>(std::max<std::uint64_t>(g.gap_count, 1)), even = g.gap_sum / n;
            std::fprintf(stderr, "[fg] %llu of the last 300 pictures had pictures made before them (%d for each), %llu late or left out; the game's come every %.2f ms "
                         "(shown %.1f ms after they are handed over); shown pictures are %.2f ms apart (spread %.2f ms, the longest %.1f ms)\n",
                         static_cast<unsigned long long>(with), factor - 1, static_cast<unsigned long long>(g.late), g.period, lead + (factor - 1) * g.period / factor, even,
                         std::sqrt(std::max(0.0, g.gap_square / n - even * even)), g.gap_worst);
            for (int i = 1; i < 9; ++i)
                if (g.behind_count[i]) {
                    std::fprintf(stderr, "[fg]   %s %d/8: begun %.2f ms after its time, took %.2f ms\n", i == 8 ? "the game's picture" : "a made picture at", i == 8 ? 8 : i,
                                 g.behind[i] / static_cast<double>(g.behind_count[i]), g.took[i] / static_cast<double>(g.behind_count[i]));
                    g.behind[i] = g.took[i] = 0.0;
                    g.behind_count[i] = 0;
                }
            with = 0;
            g.late = 0;
            g.gap_sum = g.gap_square = g.gap_worst = 0.0;
            g.gap_count = 0;
        }
    }
    return true;
}

}  // namespace fgpu
