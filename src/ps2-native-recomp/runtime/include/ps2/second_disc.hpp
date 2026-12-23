#pragma once
// A second disc of the player's laid over the image of the first (docs/second-disc.md): the voices of another country's edition in the game
// the player knows. The file is made when the game is set up, by the game's own script, and holds only the sectors that differ. This part
// knows nothing of a game or of what the sectors are.
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ps2::disc {

class SecondDisc {
public:
    using Reader = std::function<std::size_t(std::uint64_t offset, void *out, std::size_t size)>;
    static constexpr std::uint32_t kInUse = 1;  // an extent laid over the image only while the second disc is chosen (tables, films)
    static constexpr std::uint32_t kKnown = 2;  // the image's own sectors there are part of the fingerprint

    // Reads the file's table and checks it against the image it is for: null, with the reason in `why`, when it is not for this image or
    // is damaged. `chosen`: the extents marked kInUse are laid over the image. The others lie beyond the image's end and can be read
    // either way, so a save state made while the second disc was chosen still finds its files when it is not (and keeps those voices).
    static std::shared_ptr<SecondDisc> open(const std::string &path, Reader image, std::uint64_t image_size, bool chosen, std::string &why);
    ~SecondDisc();
    std::uint64_t size() const { return size_; }  // the image with what lies beyond its end, in bytes
    std::size_t extents() const { return extents_.size(); }
    std::size_t read(std::uint64_t offset, void *out, std::size_t size);

private:
    struct Extent {
        std::uint64_t start, end;  // in the image, bytes
        std::uint64_t data;        // in the file, bytes
        bool laid;
    };
    std::vector<Extent> extents_;
    std::vector<std::uint8_t> buffer_;
    std::FILE *file_ = nullptr;
    Reader image_;
    std::uint64_t image_size_ = 0, size_ = 0;
};

}
