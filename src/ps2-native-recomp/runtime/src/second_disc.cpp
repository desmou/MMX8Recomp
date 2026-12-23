#include "ps2/second_disc.hpp"

#include "ps2/os.hpp"

#include <algorithm>
#include <cstring>

namespace ps2::disc {

namespace {
constexpr std::uint32_t kSectorBytes = 2048, kHead = 48, kRecord = 12, kVersion = 1;
constexpr std::uint32_t kMostExtents = 1u << 20, kMostSectors = 1u << 23;  // 16 GiB: past any disc, and a byte offset stays far from its limits
constexpr char kMagic[17] = "ps2-second-disc\n";

std::uint32_t word(const std::uint8_t *p) {
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
}

bool seek(std::FILE *file, std::uint64_t at) {
#if defined(_WIN32)
    return _fseeki64(file, static_cast<long long>(at), SEEK_SET) == 0;
#else
    return fseeko(file, static_cast<off_t>(at), SEEK_SET) == 0;
#endif
}

std::uint64_t length(std::FILE *file) {
#if defined(_WIN32)
    const long long end = _fseeki64(file, 0, SEEK_END) == 0 ? _ftelli64(file) : -1;
#else
    const long long end = fseeko(file, 0, SEEK_END) == 0 ? static_cast<long long>(ftello(file)) : -1;
#endif
    return end < 0 ? 0 : static_cast<std::uint64_t>(end);
}
}

SecondDisc::~SecondDisc() {
    if (file_) std::fclose(file_);
}

std::shared_ptr<SecondDisc> SecondDisc::open(const std::string &path, Reader image, std::uint64_t image_size, bool chosen, std::string &why) {
    auto disc = std::make_shared<SecondDisc>();
    disc->file_ = os::open(path, "rb");
    if (!disc->file_) {
        why = "the file cannot be opened";
        return nullptr;
    }
    std::uint8_t head[kHead];
    if (std::fread(head, 1, kHead, disc->file_) != kHead || std::memcmp(head, kMagic, 16) != 0) {
        why = "it is not a second disc's file";
        return nullptr;
    }
    if (word(head + 16) != kVersion) {
        why = "it was made by another version of this program";
        return nullptr;
    }
    const std::uint32_t base = word(head + 20), total = word(head + 24), count = word(head + 28), first = word(head + 40);
    const std::uint64_t fingerprint = word(head + 32) | static_cast<std::uint64_t>(word(head + 36)) << 32;
    if (static_cast<std::uint64_t>(base) != image_size / kSectorBytes) {
        why = "it was made for another disc image";
        return nullptr;
    }
    const std::uint64_t table = static_cast<std::uint64_t>(count) * kRecord;
    if (!count || count > kMostExtents || total < base || total > kMostSectors || static_cast<std::uint64_t>(first) * kSectorBytes < kHead + table) {
        why = "its table is damaged";
        return nullptr;
    }
    std::vector<std::uint8_t> records(static_cast<std::size_t>(table));
    if (std::fread(records.data(), 1, records.size(), disc->file_) != records.size()) {
        why = "it ends early";
        return nullptr;
    }
    std::uint64_t data = static_cast<std::uint64_t>(first) * kSectorBytes, last = 0, digest = 0xCBF29CE484222325ull;
    disc->extents_.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint8_t *const r = records.data() + static_cast<std::size_t>(i) * kRecord;
        const std::uint64_t sector = word(r), sectors = word(r + 4);
        const std::uint32_t flags = word(r + 8);
        // in order, apart from each other, inside the disc; what is not switched may only lie beyond the image's end
        if (!sectors || sector < last || sector + sectors > total || (!(flags & kInUse) && sector < base)) {
            why = "its table is damaged";
            return nullptr;
        }
        last = sector + sectors;
        disc->extents_.push_back({sector * kSectorBytes, last * kSectorBytes, data, chosen || !(flags & kInUse)});
        data += sectors * kSectorBytes;
        if (!(flags & kKnown)) continue;
        std::uint8_t own[kSectorBytes];
        for (std::uint64_t s = sector; s < last; ++s) {
            if (s >= base || image(s * kSectorBytes, own, kSectorBytes) != kSectorBytes) {
                why = "it was made for another disc image";
                return nullptr;
            }
            for (const std::uint8_t b : own) digest = (digest ^ b) * 0x100000001B3ull;
        }
    }
    if (digest != fingerprint) {
        why = "it was made for another disc image";
        return nullptr;
    }
    if (length(disc->file_) != data) {
        why = "it is not complete";
        return nullptr;
    }
    disc->image_ = std::move(image);
    disc->image_size_ = image_size;
    disc->size_ = static_cast<std::uint64_t>(total) * kSectorBytes;
    return disc;
}

std::size_t SecondDisc::read(std::uint64_t offset, void *out, std::size_t size) {
    if (offset >= size_) return 0;
    size = static_cast<std::size_t>(std::min<std::uint64_t>(size, size_ - offset));
    const std::uint64_t end = offset + size;
    auto *const to = static_cast<std::uint8_t *>(out);
    auto at = std::upper_bound(extents_.begin(), extents_.end(), offset, [](std::uint64_t o, const Extent &e) { return o < e.end; });
    // the image first, unless one extent holds all of it (the added files do, and the image may have nothing there)
    const bool whole = at != extents_.end() && at->laid && at->start <= offset && at->end >= end;
    if (!whole) {
        const std::size_t have = offset < image_size_ ? static_cast<std::size_t>(std::min<std::uint64_t>(size, image_size_ - offset)) : 0;
        const std::size_t got = have ? image_(offset, to, have) : 0;
        std::memset(to + got, 0, size - got);
    }
    // then what is laid over it. The file keeps the extents' data one after another, so what one read needs is one piece of the file.
    auto stop = at;
    std::uint64_t from = 0, until = 0;
    for (; stop != extents_.end() && stop->start < end; ++stop) {
        if (!stop->laid) continue;
        const std::uint64_t a = std::max(offset, stop->start), b = std::min(end, stop->end);
        if (until == 0) from = stop->data + (a - stop->start);
        until = stop->data + (b - stop->start);
    }
    if (until == 0) return size;
    std::uint8_t *piece = to;
    if (!whole) {
        buffer_.resize(static_cast<std::size_t>(until - from));
        piece = buffer_.data();
    }
    const std::size_t want = static_cast<std::size_t>(until - from);
    if (!seek(file_, from) || std::fread(piece, 1, want, file_) != want) return 0;  // (disc::read then says so, and gives zeros)
    if (whole) return size;
    for (auto e = at; e != stop; ++e) {
        if (!e->laid) continue;
        const std::uint64_t a = std::max(offset, e->start), b = std::min(end, e->end);
        std::memcpy(to + (a - offset), piece + (e->data + (a - e->start) - from), static_cast<std::size_t>(b - a));
    }
    return size;
}

}
