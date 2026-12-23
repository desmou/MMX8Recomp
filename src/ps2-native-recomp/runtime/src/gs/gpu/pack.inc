// Texture packs (included by gpu.cpp inside its unnamed namespace, docs/texture-packs.md): packs made for PCSX2, whose pictures stand in for the
// game's textures. texpack.cpp knows the files; here a texture that is drawn gets its PCSX2 name (from the processor's copy of graphics memory,
// g_state_vram_1x), and its picture a place in the decoded-texture buffer, where the draw program reads it instead (word 24 of the set-up).
//
// - Nothing is read from the disk while drawing: the first draw of a texture asks for its picture and draws the game's own texture until the
//   picture is there, some pictures later. Pictures enter graphics memory between two pictures of the game (frame()), when no draw is waiting.
// - A picture is kept with its smaller levels (2^shift times the game's texture down to 1x, one after the other); each pixel reads the level
//   that suits its size on the screen (pack_lod in gs.wgsl), or detail smaller than a pixel would flicker.
// - The room is g_room words; the pictures that were not drawn for longest leave when it is full, never one of the last kKeep pictures.
// - Not replaced: textures the GS drew itself or copied inside graphics memory, and ones the game gives smaller levels of its own.
//
// ps2::g_options.texture_pack turns it on and off while the game runs. For tests: PS2_TEXTURES=<folder> (instead of "textures" beside
// keys.ini), PS2_TEXTURES_WAIT=1 (every picture asked for is there at the next picture of the game, so runs are repeatable),
// PS2_TEXTURES_SHIFT=0..3 (the largest size kept, 2^n times the game's texture), PS2_TEXTURES_LOG=<file> (the name of every texture looked up),
// PS2_TEXTURES_ROOM=<KB> (this much graphics memory instead).
namespace pack {

constexpr std::uint32_t kNone = 0xFFFFFFFFu;
constexpr std::uint32_t kLevels = 0x80000000u, kPart = 0x40000000u;  // word 24: smaller levels follow; only the game's region is stored (gs.wgsl)
constexpr std::uint64_t kRoomWords = 128ull << 20;                     // 512 MB
constexpr std::uint64_t kLeastWords = 16ull << 20;                     // less than 64 MB is not worth it
constexpr std::size_t kFrameWords = 6u << 20;                         // handed to the chip in one go at most (24 MB; one picture always)
constexpr std::uint64_t kKeep = 120, kRetry = 300;                    // pictures of the game: not drawn for so long: may leave; no room: asked again after

enum class Place : std::uint8_t { nowhere, loading, here, failed, no_room };
struct Slot {
    Place place = Place::nowhere;
    std::uint32_t word = kNone, offset = 0, words = 0;
    std::uint64_t used = 0;
};

std::unique_ptr<texpack::Pack> g_pack;
std::vector<Slot> g_slots;                               // one per file of the pack
std::unordered_map<std::uint64_t, int> g_known;          // what is drawn (its memory's identity, region and palette) -> file, -1: not in the pack
std::unordered_map<std::uint64_t, std::uint64_t> g_texels;  // memory's identity and region -> hash of the texels
std::map<std::uint32_t, std::uint32_t> g_free;           // free room: offset -> words
std::uint64_t g_base = 0, g_room = 0;                    // the pack's part of the decoded buffer, in words
std::uint64_t g_room_wanted = kRoomWords;
std::uint64_t g_tick = 0;
bool g_on = false, g_wait = false;
std::FILE *g_log = nullptr;
struct {
    std::uint64_t looked = 0, matched = 0, loaded = 0, words = 0, left = 0, no_room = 0, hash_ns = 0, hashes = 0;
} g_count;

bool indexed(std::uint32_t psm) { return psm == PSMT8 || psm == PSMT8H || psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH; }

// One axis of the part of a texture the game's clamp or repeat region leaves: the texels x0 up to (not with) x1.
struct Axis {
    bool part = false, ok = false;
    std::uint32_t x0 = 0, x1 = 0;
};

// As PCSX2 cuts it, for the name. `ok`: every texel the game can read lies in it, where the draw program looks for it (pack_part in gs.wgsl).
Axis axis_of(std::uint32_t mode, std::uint32_t mn, std::uint32_t mx, std::uint32_t size) {
    Axis a{false, true, 0, size};
    if (mode == 2) {
        if (mx < mn) return {};
        if (mx - mn + 1 < size || mx >= size) a = {true, true, mn, mx + 1};
    } else if (mode == 3) {
        const std::uint32_t span = (mn | mx) - mx + 1;
        if (mn != 0 && (span < size || (mx != 0 && span <= size))) a = {true, true, mx, (mn | mx) + 1};
        else a.ok = (mn | mx) < size;
    }
    return a;
}

bool drawn_as(const Axis &a, std::uint32_t mode, std::uint32_t mn, std::uint32_t mx) {
    if (mode == 2) return a.x0 == mn && a.x1 == mx + 1;
    if (mode == 3) return a.x0 == mx && a.x1 == (mn | mx) + 1;
    return !a.part;
}

// The hash of the texels, over the same bytes as PCSX2's: the 256-byte blocks as they lie in memory, row by row; or, for a texture smaller than a
// block, a format that leaves part of the word to others, or a region that does not start at the corner, the region's rows of texels.
std::uint64_t hash_texels(const std::uint32_t *w, const Axis &u, const Axis &v) {
    static std::vector<std::uint8_t> bytes;
    bytes.clear();
    const std::uint32_t psm = w[14], *f = w + 25;
    const std::uint32_t pws = f[3] & 15u, phs = (f[3] >> 4) & 15u;
    const std::uint32_t bw = pws == 7 ? (phs == 7 ? 32u : 16u) : (phs == 6 ? 16u : 8u), bh = pws == 7 ? 16u : 8u;  // as for_cells
    const std::uint32_t width = u.x1 - u.x0, height = v.x1 - v.x0;
    const bool whole_words = psm == PSMCT32 || psm == PSMZ32 || psm == PSMT8 || psm == PSMT4;
    if (whole_words && width >= bw && height >= bh && !u.part && v.x0 == 0) {
        for_cells(f, 0, 0, width - 1, height - 1, [&](std::uint32_t block, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t) {
            const std::uint8_t *from = g_state_vram_1x.data() + (block & 16383u) * 256u;
            bytes.insert(bytes.end(), from, from + 256);
        });
    } else if (indexed(psm)) {
        bytes.reserve(static_cast<std::size_t>(width) * height);
        for (std::uint32_t y = v.x0; y < v.x1; ++y)
            for (std::uint32_t x = u.x0; x < u.x1; ++x) bytes.push_back(static_cast<std::uint8_t>(read_pixel_1x(f, x, y)));
    } else {
        // Colour texels are expanded from the start of the block the region begins in, and the row is then taken as many bytes (not texels)
        // further as the region begins inside the block. That is how the names are made, so it is done here too.
        const std::uint32_t from = u.x0 / bw * bw, skip = u.x0 - from;
        std::vector<std::uint32_t> row(width + 4);  // `skip` is below 8 bytes for 32-bit texels, below 16 for 16-bit ones
        for (std::uint32_t y = v.x0; y < v.x1; ++y) {
            for (std::uint32_t x = 0; x < row.size(); ++x) row[x] = convert_texel_1x(w, read_pixel_1x(f, from + x, y));
            const std::uint8_t *b = reinterpret_cast<const std::uint8_t *>(row.data()) + skip;
            bytes.insert(bytes.end(), b, b + static_cast<std::size_t>(width) * 4);
        }
    }
    return texpack::xxh3(bytes.data(), bytes.size());
}

// The hash of the palette: its 16 or 256 colours as the texture reads them, 32 bits each.
std::uint64_t hash_palette(const std::uint32_t *w) {
    std::uint32_t colours[256];
    const std::uint32_t count = w[14] == PSMT8 || w[14] == PSMT8H ? 256u : 16u;
    for (std::uint32_t i = 0; i < count; ++i) colours[i] = convert_texel_1x(w, i);
    return texpack::xxh3(colours, count * 4);
}

int look_up(const std::uint32_t *w, std::uint64_t ident, const Axis &u, const Axis &v) {
    if (g_state_vram_1x.size() < kMemorySize || g_dump_clut.size() < kClutSlots || g_swizzle.empty()) return -1;
    const auto start = std::chrono::steady_clock::now();
    flush_pending_vram_copies();
    const std::uint32_t psm = w[14];
    const bool palette = indexed(psm), sixteen = psm == PSMCT16 || psm == PSMCT16S || psm == PSMZ16 || psm == PSMZ16S;
    texpack::Name n;
    n.bits = psm | ((w[15] & 0xFFu) << 6) | ((w[15] >> 8) << 10);
    if (sixteen || psm == PSMCT24 || psm == PSMZ24) n.bits |= ((w[20] & 0xFFu) << 15) | ((w[0] & 32768u) ? 1u << 23 : 0u) | (((w[20] >> 8) & 0xFFu) << 24);
    n.region_w = u.part ? u.x1 - u.x0 : 0;
    n.region_h = v.part ? v.x1 - v.x0 : 0;
    if (palette) n.palette = hash_palette(w);
    std::uint64_t key = mix64(ident, (static_cast<std::uint64_t>(u.x0) | (static_cast<std::uint64_t>(u.x1) << 16) | (static_cast<std::uint64_t>(v.x0) << 32) | (static_cast<std::uint64_t>(v.x1) << 48)));
    if (!palette) key = mix64(key, n.bits);
    if (const auto it = g_texels.find(key); it != g_texels.end()) {
        n.texels = it->second;
    } else {
        if (g_texels.size() >= 16384) g_texels.clear();
        n.texels = g_texels[key] = hash_texels(w, u, v);
        ++g_count.hashes;
    }
    const int entry = g_pack->find(n);
    ++g_count.looked;
    g_count.matched += entry >= 0;
    g_count.hash_ns += static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
    if (g_log)
        std::fprintf(g_log, "%d %llx-%llx-r%ux%u-%08x %ux%u psm %X at %X/%u%s\n", entry >= 0 ? 1 : 0, static_cast<unsigned long long>(n.texels), static_cast<unsigned long long>(n.palette),
                     n.region_w, n.region_h, n.bits, n.width(), n.height(), psm, w[12], w[13], (w[0] & 16384u) ? "" : " unfiltered");
    return entry;
}

// Word 24 for a set-up whose texture the pack has a picture for, kNone when it has none or the picture is not here yet.
std::uint32_t resolve(const std::uint32_t *w) {
    const std::uint32_t tw = w[15] & 0xFFu, th = w[15] >> 8;
    if (tw > 10 || th > 10 || !g_pack->has_size(w[14], tw, th)) return kNone;
    std::uint64_t ident;
    if (!texture_id(w, ident) || rendered(pages(w[12], w[13], w[14], 0, 0, (1 << tw) - 1, (1 << th) - 1))) return kNone;
    const std::uint32_t mu = (w[7] >> 24) & 3u, mv = (w[7] >> 26) & 3u;
    const Axis u = axis_of(mu, w[18] & 0xFFFFu, w[18] >> 16, 1u << tw), v = axis_of(mv, w[19] & 0xFFFFu, w[19] >> 16, 1u << th);
    if (!u.ok || !v.ok) return kNone;
    const bool part = u.part || v.part;
    if (part && ((mu >= 2 && !drawn_as(u, mu, w[18] & 0xFFFFu, w[18] >> 16)) || (mv >= 2 && !drawn_as(v, mv, w[19] & 0xFFFFu, w[19] >> 16)))) return kNone;
    std::uint64_t key = mix64(mix64(ident, w[18] | (static_cast<std::uint64_t>(w[19]) << 32)), palette_id(w));
    key = mix64(key, static_cast<std::uint64_t>(w[16] | (w[17] << 8) | (mu << 16) | (mv << 18) | ((w[0] & 32768u) << 8)) | (static_cast<std::uint64_t>(w[20]) << 32));
    int entry;
    if (const auto it = g_known.find(key); it != g_known.end()) {
        entry = it->second;
    } else {
        entry = look_up(w, ident, u, v);
        if (g_known.size() >= 32768) g_known.clear();
        g_known[key] = entry;
    }
    if (entry < 0) return kNone;
    Slot &s = g_slots[static_cast<std::size_t>(entry)];
    if (s.place == Place::here) {
        s.used = g_tick;
        return s.word | (part ? kPart : 0u);
    }
    if (s.place == Place::nowhere || (s.place == Place::no_room && g_tick >= s.used + kRetry)) {
        s.place = Place::loading;
        g_pack->want(entry);
    }
    return kNone;
}

// A flat 2D piece (a sprite, or half of an upright rectangle drawn as two triangles) that shows whole texels: unfiltered, or filtered with every
// pixel of the console exactly on a texel. The console takes one spot of the texture per pixel; the finer pixels between those spots would
// begin or end inside a texel, and at the piece's edge in the one beside it, which on a sheet of icons belongs to another icon. So its texture
// coordinates are laid anew: from the edge of the first texel the console shows to the far edge of the last, over the whole pixels of the
// console the piece covers. kWhole tells the draw program to take each pixel's colour at its own centre then.
// Only pieces whose corners lie on half pixels and half texels, as menus and status bars are laid out: a spark or a cloud of smoke is such a
// rectangle too, but it moves and grows in finer steps, and would twitch from texel to texel.
void lay_whole(std::uint32_t *rec, const std::uint32_t *w) {
    const std::uint32_t kind = rec[1] & kKindMask;
    if (kind > 1u) return;
    const int corners = kind == 0u ? 3 : 2;
    float p[3][2], st[3][3];
    std::memcpy(p, rec + 4, sizeof p);
    std::memcpy(st, rec + 15, sizeof st);
    if (kind == 1u) {
        p[1][0] += p[0][0], p[1][1] += p[0][1];  // a sprite's record has its size there
        st[0][2] = st[1][2];                     // and the second corner's q counts
    }
    const bool fst = (w[0] & 16u) != 0;
    if (!fst && (!(st[0][2] > 0.0f) || st[1][2] != st[0][2] || (corners == 3 && st[2][2] != st[0][2]))) return;
    const auto halves = [](double v) { return std::fabs(v * 2 - std::round(v * 2)) < 1.0 / 64; };
    float laid[3][2];
    for (int axis = 0; axis < 2; ++axis) {
        const float per_texel = fst ? 16.0f : st[0][2] / static_cast<float>(1u << (axis ? w[15] >> 8 : w[15] & 0xFFu));
        int a = 0, b = 1, same = -1;
        if (corners == 3) {  // two corners share this coordinate, and must share the texel's
            if (p[0][axis] == p[1][axis]) a = 0, b = 2, same = 1;
            else if (p[1][axis] == p[2][axis]) a = 1, b = 0, same = 2;
            else if (p[2][axis] == p[0][axis]) a = 2, b = 1, same = 0;
            else return;
            if (std::fabs(st[a][axis] - st[same][axis]) > per_texel / 256.0f) return;
        }
        for (const int k : {a, b})
            if (!halves(p[k][axis]) || !halves(st[k][axis] / per_texel)) return;
        const float from = std::min(p[a][axis], p[b][axis]), to = std::max(p[a][axis], p[b][axis]);
        const float first = std::ceil(from), end = std::ceil(to);  // the console's pixels: first up to (not with) end
        if (!(end > first) || end - first > 4096.0f) return;
        const double step = (static_cast<double>(st[b][axis]) - st[a][axis]) / per_texel / (static_cast<double>(p[b][axis]) - p[a][axis]);
        const auto texel = [&](double at) {
            const double t = st[a][axis] / static_cast<double>(per_texel) + step * (at - p[a][axis]), near = std::round(t);
            return std::fabs(t - near) < 1.0 / 256 ? near : t;  // an edge is an edge, whatever the rounding
        };
        const double t0 = texel(first), t1 = texel(end - 1.0f);
        if (w[0] & 16384u) {
            if (std::fabs(std::fabs(step) - 1.0) > 1.0 / 256 || std::fabs(t0 - std::floor(t0) - 0.5) > 1.0 / 16) return;
        }
        if (step == 0.0) return;
        const double e0 = std::floor(t0) + (step < 0.0 ? 1.0 : 0.0), e1 = std::floor(t1) + (step < 0.0 ? 0.0 : 1.0);
        for (int k = 0; k < corners; ++k) laid[k][axis] = static_cast<float>((e0 + (e1 - e0) * (static_cast<double>(p[k][axis]) - first) / (end - first)) * per_texel);
    }
    for (int k = 0; k < corners; ++k) st[k][0] = laid[k][0], st[k][1] = laid[k][1];
    std::memcpy(rec + 15, st, static_cast<std::size_t>(corners) * 12);
    rec[1] |= kWhole;
}

// The set-ups of a batch (plan_decodes, before the textures without a picture are decoded), and the shapes that read a picture.
void plan(std::uint32_t *setups, std::uint32_t count, const std::uint32_t *mips, std::uint32_t *prims, std::uint32_t shapes) {
    if (!g_on || !g_room) return;
    bool any = false;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t *w = setups + i * kSetupWords;
        if (!(w[0] & 2u) || w[24] != kNone || (mips && mip_top_of(mips + i * kMipWords) > 0)) continue;
        w[24] = resolve(w);
        any = any || w[24] != kNone;
    }
    if (!any) return;
    for (std::uint32_t i = 0; i < shapes; ++i) {
        std::uint32_t *rec = prims + i * kPrimWords;
        if (rec[0] >= count) continue;
        const std::uint32_t *w = setups + rec[0] * kSetupWords;
        if ((w[0] & 2u) && w[24] != kNone && (w[24] & kLevels)) lay_whole(rec, w);
    }
}

// What is remembered about graphics memory is void (dec_reset: a loaded state); the pictures are not.
void forget() {
    g_known.clear();
    g_texels.clear();
}

void give_back(std::uint32_t offset, std::uint32_t words) {
    auto next = g_free.lower_bound(offset);
    if (next != g_free.begin()) {
        const auto before = std::prev(next);
        if (before->first + before->second == offset) {
            offset = before->first;
            words += before->second;
            g_free.erase(before);
        }
    }
    if (next != g_free.end() && offset + words == next->first) {
        words += next->second;
        g_free.erase(next);
    }
    g_free[offset] = words;
}

bool take(std::uint32_t words, std::uint32_t &offset) {
    for (;;) {
        for (auto it = g_free.begin(); it != g_free.end(); ++it) {
            if (it->second < words) continue;
            offset = it->first;
            const std::uint32_t rest = it->second - words;
            g_free.erase(it);
            if (rest) g_free[offset + words] = rest;
            return true;
        }
        Slot *oldest = nullptr;
        for (Slot &s : g_slots)
            if (s.place == Place::here && s.used + kKeep < g_tick && (!oldest || s.used < oldest->used)) oldest = &s;
        if (!oldest) return false;
        give_back(oldest->offset, oldest->words);
        *oldest = Slot{};
        ++g_count.left;
    }
}

// A decoded buffer with `room` words for the pack behind everything else (0: none), with what the old one held in front.
bool resize(std::uint64_t room) {
    const WGPUBufferUsage usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc;
    struct Answer {
        bool done = false, ok = true;
    } answer[2];
    WGPUPopErrorScopeCallbackInfo cb = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_AllowProcessEvents;
    cb.callback = [](WGPUPopErrorScopeStatus, WGPUErrorType type, WGPUStringView, void *to, void *) {
        static_cast<Answer *>(to)->ok = type == WGPUErrorType_NoError;
        static_cast<Answer *>(to)->done = true;
    };
    wgpuDevicePushErrorScope(g_device, WGPUErrorFilter_OutOfMemory);
    wgpuDevicePushErrorScope(g_device, WGPUErrorFilter_Validation);
    const WGPUBuffer made = make_buffer((g_base + room) * 4, usage);
    for (Answer &a : answer) {
        cb.userdata1 = &a;
        wgpuDevicePopErrorScope(g_device, cb);
    }
    for (const Answer &a : answer) wait_until(a.done);
    if (!made || !answer[0].ok || !answer[1].ok) {
        if (made) wgpuBufferRelease(made);
        return false;
    }
    if (g_decoded) {
        const WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g_device, nullptr);
        wgpuCommandEncoderCopyBufferToBuffer(enc, g_decoded, 0, made, 0, g_base * 4);
        const WGPUCommandBuffer commands = wgpuCommandEncoderFinish(enc, nullptr);
        wgpuQueueSubmit(g_queue, 1, &commands);
        wgpuCommandBufferRelease(commands);
        wgpuCommandEncoderRelease(enc);
        wgpuBufferRelease(g_decoded);
    }
    g_decoded = made;
    g_room = room;
    g_free.clear();
    if (room) g_free[static_cast<std::uint32_t>(g_base)] = static_cast<std::uint32_t>(room);
    for (Slot &s : g_slots)
        if (s.place != Place::loading && s.place != Place::failed) s = Slot{};
    return true;
}

// Room for the pack: as much as is wanted, less when the graphics chip has not got it.
void make_room() {
    WGPULimits limits = WGPU_LIMITS_INIT;
    wgpuDeviceGetLimits(g_device, &limits);
    const std::uint64_t most = std::min<std::uint64_t>({limits.maxStorageBufferBindingSize / 4, limits.maxBufferSize / 4, 1ull << 28});  // word 24 has 28 bits
    for (std::uint64_t room = g_room_wanted; room >= std::min(kLeastWords, g_room_wanted); room /= 2)
        if (g_base + room <= most && resize(room)) {
            std::fprintf(stderr, "[textures] texture pack on: %zu pictures, up to %llu MB of graphics memory\n", g_pack->size(), static_cast<unsigned long long>(room >> 18));
            return;
        }
    std::fprintf(stderr, "[textures] there is no room for the texture pack in graphics memory: the game's own textures stay\n");
}

bool read_png(const std::string &path, std::uint32_t &w, std::uint32_t &h, std::vector<std::uint32_t> &words) { return decode_png_rgba_ps2(path, w, h, words, false); }

// Before the decoded buffer is made, of `base` words without the pack. Returns whether the draw program needs the pack's part.
bool init(std::uint64_t base) {
    g_base = base;
    ps2::g_options.texture_pack_files = 0;
    if (hw::enabled() || !g_dec_on || !g_decode) return false;
    std::string folder = os::env("PS2_TEXTURES");
    if (folder.empty()) folder = ps2::quick_folder("textures");
    std::error_code ec;
    if (folder.empty() || !std::filesystem::is_directory(os::path(folder), ec)) return false;
    const std::string shift = os::env("PS2_TEXTURES_SHIFT");
    g_pack = std::make_unique<texpack::Pack>(folder, read_png, shift.empty() ? 2u : static_cast<std::uint32_t>(std::clamp(std::atoi(shift.c_str()), 0, 3)));
    if (!g_pack->size()) {
        g_pack.reset();
        return false;
    }
    std::fprintf(stderr, "[textures] %s: %zu pictures named after the game's textures\n", folder.c_str(), g_pack->size());
    ps2::g_options.texture_pack_files = static_cast<int>(g_pack->size());
    g_slots.assign(g_pack->size(), Slot{});
    g_wait = os::env("PS2_TEXTURES_WAIT") == "1";
    if (const std::string kb = os::env("PS2_TEXTURES_ROOM"); !kb.empty()) g_room_wanted = std::clamp<std::uint64_t>(static_cast<std::uint64_t>(std::max(1, std::atoi(kb.c_str()))) * 256, 256, kRoomWords);
    if (const std::string log = os::env("PS2_TEXTURES_LOG"); !log.empty()) g_log = os::open(log, "wb");
    // the copy of graphics memory from the start on, also while the setting is off: a texture may be uploaded once and drawn for hours
    g_pack_mirror = true;
    if (g_state_vram_1x.size() < kMemorySize) g_state_vram_1x.assign(kMemorySize, 0);
    if (g_dump_clut.size() < kClutSlots) g_dump_clut.assign(kClutSlots, {});
    return true;
}

// Between two pictures of the game, after everything drawn was handed over: the setting, and the pictures that are loaded.
void frame() {
    if (!g_pack) return;
    ++g_tick;
    if (const bool on = ps2::g_options.texture_pack.load(std::memory_order_relaxed); on != g_on) {
        g_on = on;
        wait_idle();
        if (on) {
            make_room();
        } else if (g_room && resize(0)) {
            std::fprintf(stderr, "[textures] texture pack off\n");
        }
        rebuild_group();
    }
    if (!g_on || !g_room) return;
    std::size_t sent = 0;
    texpack::Loaded l;
    for (;;) {
        if (g_wait) g_pack->wait();
        else if (sent >= kFrameWords) break;
        if (!g_pack->next(l)) break;
        Slot &s = g_slots[static_cast<std::size_t>(l.entry)];
        const auto words = static_cast<std::uint32_t>(l.words.size());
        std::uint32_t offset;
        if (!words) {
            s.place = Place::failed;
            continue;
        }
        if (!take(words, offset)) {
            s = Slot{};
            s.place = Place::no_room;
            s.used = g_tick;
            if (!g_count.no_room++) std::fprintf(stderr, "[textures] the pack needs more graphics memory than it has here: some of the game's own textures stay\n");
            continue;
        }
        if (!sent) post::drain();  // a write goes before every submit made after it, so the last one must be out
        wgpuQueueWriteBuffer(g_queue, g_decoded, static_cast<std::uint64_t>(offset) * 4, l.words.data(), static_cast<std::uint64_t>(words) * 4);
        s = Slot{Place::here, offset | (l.shift << 28) | kLevels, offset, words, g_tick};
        sent += words;
        ++g_count.loaded;
        g_count.words += words;
    }
}

void report() {
    if (!g_pack) return;
    std::uint64_t here = 0, words = 0;
    for (const Slot &s : g_slots)
        if (s.place == Place::here) ++here, words += s.words;
    std::fprintf(stderr, "[textures] %llu textures looked up, %llu of them in the pack; %llu pictures loaded (%.0f MB), %llu left again, %llu found no room; %llu in graphics memory at the end (%.0f MB); "
                         "%llu hashes, names took %.1f ms in all\n",
                 static_cast<unsigned long long>(g_count.looked), static_cast<unsigned long long>(g_count.matched), static_cast<unsigned long long>(g_count.loaded),
                 static_cast<double>(g_count.words) * 4 / 1048576, static_cast<unsigned long long>(g_count.left), static_cast<unsigned long long>(g_count.no_room), static_cast<unsigned long long>(here),
                 static_cast<double>(words) * 4 / 1048576, static_cast<unsigned long long>(g_count.hashes), static_cast<double>(g_count.hash_ns) / 1e6);
    if (g_log) std::fflush(g_log);
}

}  // namespace pack
