#include "disc.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>

namespace core::disc {
namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && (std::isspace(static_cast<unsigned char>(s[a])) || s[a] == '\0')) ++a;
    while (b > a && (std::isspace(static_cast<unsigned char>(s[b - 1])) || s[b - 1] == '\0')) --b;
    return std::string(s.substr(a, b - a));
}
std::string extension(const fs::path& p) {
    auto e = lower(p.extension().string());
    return e.empty() ? e : e.substr(1);
}
uint64_t size_of(const fs::path& p) {
    std::error_code ec;
    auto n = fs::file_size(p, ec);
    return ec ? 0 : n;
}
std::string read_at(const fs::path& file, uint64_t at, size_t n) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    in.seekg(static_cast<std::streamoff>(at));
    std::string out(n, '\0');
    in.read(out.data(), static_cast<std::streamsize>(n));
    out.resize(static_cast<size_t>(in.gcount()));
    return out;
}
const char sync[12] = {0, char(0xFF), char(0xFF), char(0xFF), char(0xFF), char(0xFF), char(0xFF), char(0xFF), char(0xFF), char(0xFF), char(0xFF), 0};
bool raw_sector(std::string_view s) { return s.size() >= 16 && s.substr(0, 12) == std::string_view(sync, 12); }
// A raw sector's data offset from its mode byte.
uint32_t data_offset(std::string_view s) { return s.size() > 15 && s[15] == 2 ? 24 : 16; }

// A file the .cue or .mds names, beside it; on a system where names have case, the first that matches without it.
fs::path beside_file(const fs::path& folder, const std::string& name) {
    fs::path p = folder / fs::path(std::u8string(name.begin(), name.end()));
    std::error_code ec;
    if (fs::exists(p, ec)) return p;
    const auto want = lower(name);
    for (const auto& e : fs::directory_iterator(folder, ec))
        if (lower(e.path().filename().string()) == want) return e.path();
    return p;
}

std::optional<Track> plain(const fs::path& file) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return std::nullopt;
    auto head = read_at(file, 0, 16);
    if (raw_sector(head)) return Track{file, 0, 2352, data_offset(head)};
    return Track{file, 0, 2048, 0};
}

std::optional<Track> from_cue(const fs::path& cue) {
    std::ifstream in(cue, std::ios::binary);
    if (!in) return std::nullopt;
    std::string line, file;
    bool data = false;
    uint32_t sector = 2352, offset = 16;
    while (std::getline(in, line)) {
        auto t = trim(line);
        auto upper = t;
        for (auto& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (upper.rfind("FILE ", 0) == 0) {
            auto q1 = t.find('"'), q2 = t.rfind('"');
            if (q1 != std::string::npos && q2 > q1) file = t.substr(q1 + 1, q2 - q1 - 1);
            else {
                auto rest = trim(std::string_view(t).substr(5));
                file = rest.substr(0, rest.find(' '));
            }
            data = false;
        } else if (upper.rfind("TRACK ", 0) == 0) {
            data = upper.find("MODE") != std::string::npos;
            sector = upper.find("/2048") != std::string::npos ? 2048 : upper.find("/2336") != std::string::npos ? 2336 : 2352;
            offset = sector == 2048 ? 0 : upper.find("MODE2") != std::string::npos ? (sector == 2336 ? 8 : 24) : 16;
        } else if (data && upper.rfind("INDEX 01", 0) == 0 && !file.empty()) {
            int mm = 0, ss = 0, ff = 0;
            if (std::sscanf(t.c_str() + 8, " %d:%d:%d", &mm, &ss, &ff) != 3) return std::nullopt;
            Track tr{beside_file(cue.parent_path(), file), static_cast<uint64_t>((mm * 60 + ss) * 75 + ff) * sector, sector, offset};
            std::error_code ec;
            if (!fs::is_regular_file(tr.file, ec)) return std::nullopt;
            return tr;
        }
    }
    return std::nullopt;
}
}

std::optional<Track> track(const fs::path& image) {
    const auto ext = extension(image);
    if (ext == "cue") return from_cue(image);
    if (ext == "mds") {
        auto mdf = image;
        mdf.replace_extension(".mdf");
        return plain(beside_file(image.parent_path(), mdf.filename().string()));
    }
    if (ext == "iso" || ext == "bin" || ext == "img" || ext == "mdf") return plain(image);
    return std::nullopt;
}

std::optional<std::string> sector(const Track& t, uint32_t lba) {
    const uint64_t at = t.start + static_cast<uint64_t>(lba) * t.sector + t.data;
    if (at + 2048 > size_of(t.file)) return std::nullopt;
    auto s = read_at(t.file, at, 2048);
    if (s.size() != 2048) return std::nullopt;
    return s;
}

Identity saturn_header(std::string_view s) {
    Identity id;
    if (s.size() < 0x100 || s.substr(0, 16) != "SEGA SEGASATURN ") return id;
    id.console = "saturn";
    id.product = trim(s.substr(0x20, 10));
    id.version = trim(s.substr(0x2A, 6));
    id.title = trim(s.substr(0x60, 0x70));
    auto device = trim(s.substr(0x38, 8));
    int n = 0, m = 0;
    if (std::sscanf(device.c_str(), "CD-%d/%d", &n, &m) == 2 && n >= 1 && m >= n) {
        id.number = n;
        id.count = m;
    }
    return id;
}

Identity system_cnf(std::string_view text) {
    Identity id;
    size_t from = 0;
    while (from < text.size()) {
        auto end = text.find('\n', from);
        auto line = trim(text.substr(from, end == std::string_view::npos ? std::string_view::npos : end - from));
        from = end == std::string_view::npos ? text.size() : end + 1;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto key = lower(trim(std::string_view(line).substr(0, eq)));
        auto value = trim(std::string_view(line).substr(eq + 1));
        if (key == "boot2" || key == "boot") {
            id.console = key == "boot2" ? "ps2" : "ps1";
            auto name = value.substr(value.find_last_of(":\\/") == std::string::npos ? 0 : value.find_last_of(":\\/") + 1);
            name = name.substr(0, name.find(';'));
            std::string product;
            for (char c : name) {
                if (c == '_') product += '-';
                else if (c != '.') product += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
            id.product = product;
        } else if (key == "ver") {
            id.version = value;
        }
    }
    return id;
}

std::optional<std::string> root_file(const Track& t, std::string_view name, uint32_t largest) {
    auto pvd = sector(t, 16);
    if (!pvd || (*pvd)[0] != 1 || pvd->substr(1, 5) != "CD001") return std::nullopt;
    auto u32 = [](std::string_view s, size_t at) {
        return static_cast<uint32_t>(static_cast<uint8_t>(s[at]) | static_cast<uint8_t>(s[at + 1]) << 8 |
                                     static_cast<uint8_t>(s[at + 2]) << 16 | static_cast<uint32_t>(static_cast<uint8_t>(s[at + 3])) << 24);
    };
    const uint32_t root = u32(*pvd, 156 + 2), size = std::min<uint32_t>(u32(*pvd, 156 + 10), 64 * 2048);
    const auto want = lower(std::string(name));
    for (uint32_t done = 0; done < size; done += 2048) {
        auto s = sector(t, root + done / 2048);
        if (!s) return std::nullopt;
        for (size_t at = 0; at < 2048;) {
            const uint8_t len = static_cast<uint8_t>((*s)[at]);
            if (len < 34 || at + len > 2048) break;
            const uint8_t name_len = static_cast<uint8_t>((*s)[at + 32]);
            auto entry = lower(s->substr(at + 33, std::min<size_t>(name_len, len - 33)));
            entry = entry.substr(0, entry.find(';'));
            if (entry == want && !(static_cast<uint8_t>((*s)[at + 25]) & 2)) {
                const uint32_t extent = u32(*s, at + 2), bytes = u32(*s, at + 10);
                if (bytes > largest) return std::nullopt;
                std::string out;
                for (uint32_t got = 0; got < bytes; got += 2048) {
                    auto part = sector(t, extent + got / 2048);
                    if (!part) return std::nullopt;
                    out += part->substr(0, std::min<uint32_t>(2048, bytes - got));
                }
                return out;
            }
            at += len;
        }
    }
    return std::nullopt;
}

Identity identify(const fs::path& image) {
    auto t = track(image);
    if (!t) return {};
    if (auto first = sector(*t, 0)) {
        auto id = saturn_header(*first);
        if (!id.console.empty()) return id;
    }
    if (auto cnf = root_file(*t, "SYSTEM.CNF")) return system_cnf(*cnf);
    return {};
}

bool matches(const Identity& id, const Want& want, const Identity& chosen) {
    if (id.console.empty()) return false;
    if (want.products.empty()) {
        if (id.product != chosen.product) return false;
    } else if (std::find(want.products.begin(), want.products.end(), id.product) == want.products.end()) {
        return false;
    }
    return !want.number || id.number == want.number;
}

std::vector<fs::path> beside(const fs::path& chosen, std::span<const std::string> formats) {
    std::vector<fs::path> out;
    std::set<fs::path> seen;
    auto images = [&](const fs::path& folder) {
        std::vector<fs::path> found;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(folder, ec)) {
            if (!e.is_regular_file(ec)) continue;
            auto ext = extension(e.path());
            if (std::find(formats.begin(), formats.end(), ext) != formats.end()) found.push_back(e.path());
        }
        std::sort(found.begin(), found.end());
        for (auto& f : found)
            if (seen.insert(f).second) out.push_back(f);
    };
    auto folders = [](const fs::path& folder) {
        std::vector<fs::path> found;
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(folder, ec))
            if (e.is_directory(ec)) found.push_back(e.path());
        std::sort(found.begin(), found.end());
        return found;
    };
    const auto folder = chosen.parent_path();
    images(folder);
    for (const auto& inside : folders(folder)) images(inside);
    if (folder.has_parent_path() && folder.parent_path() != folder)
        for (const auto& next : folders(folder.parent_path()))
            if (next != folder) images(next);
    return out;
}

std::vector<Placed> place(const fs::path& chosen, std::span<const Want> wants, std::span<const fs::path> by_hand,
                          std::span<const std::string> formats) {
    std::vector<Placed> out;
    std::vector<bool> taken(wants.size());
    std::set<fs::path> used;
    const auto first = identify(chosen);
    auto put = [&](const fs::path& image, const Identity& id, bool hand) {
        for (size_t i = 0; i < wants.size(); ++i)
            if (!taken[i] && matches(id, wants[i], first)) {
                taken[i] = true;
                used.insert(image);
                out.push_back({wants[i].name, image, hand});
                return;
            }
    };
    // The chosen disc goes in the first place it matches, or the first place when it cannot be read: the setup checks it.
    if (!wants.empty()) {
        bool placed = false;
        for (size_t i = 0; i < wants.size() && !placed; ++i)
            if (matches(first, wants[i], first)) {
                taken[i] = placed = true;
                out.push_back({wants[i].name, chosen, false});
            }
        if (!placed) {
            taken[0] = true;
            out.push_back({wants[0].name, chosen, false});
        }
        used.insert(chosen);
    }
    for (const auto& image : by_hand)
        if (!used.count(image)) put(image, identify(image), true);
    if (std::find(taken.begin(), taken.end(), false) != taken.end()) {
        std::error_code ec;
        for (const auto& image : beside(chosen, formats)) {
            if (used.count(image) || fs::equivalent(image, chosen, ec)) continue;
            put(image, identify(image), false);
            if (std::find(taken.begin(), taken.end(), false) == taken.end()) break;
        }
    }
    std::stable_sort(out.begin(), out.end(), [&](const Placed& a, const Placed& b) {
        auto index = [&](const std::string& n) {
            for (size_t i = 0; i < wants.size(); ++i)
                if (wants[i].name == n) return i;
            return wants.size();
        };
        return index(a.name) < index(b.name);
    });
    return out;
}

namespace {
std::vector<std::string_view> ini_rows(std::string_view text) {
    std::vector<std::string_view> rows;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        rows.push_back(text.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos));
        pos = end == std::string_view::npos ? text.size() : end + 1;
    }
    return rows;
}
// A row's key (lower case) and value, or an empty key for a row that sets none.
std::pair<std::string, std::string> ini_row(std::string_view row) {
    auto t = trim(row);
    if (t.empty() || t[0] == '#' || t[0] == ';' || t[0] == '[') return {};
    auto eq = t.find('=');
    if (eq == std::string::npos) return {};
    return {lower(trim(std::string_view(t).substr(0, eq))), trim(std::string_view(t).substr(eq + 1))};
}
fs::path utf8_path(const std::string& text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}
std::string path_utf8(const fs::path& path) {
    auto text = path.u8string();
    return std::string(text.begin(), text.end());
}
}

Chosen chosen_discs(std::string_view text, std::span<const std::string> legacy) {
    Chosen out;
    for (auto row : ini_rows(text)) {
        auto [key, value] = ini_row(row);
        if (key.empty() || value.empty()) continue;
        if (key == "disc" && out.chosen.empty()) out.chosen = utf8_path(value);
        else if (key == "other_disc" || std::find(legacy.begin(), legacy.end(), key) != legacy.end()) {
            auto path = utf8_path(value);
            if (std::find(out.by_hand.begin(), out.by_hand.end(), path) == out.by_hand.end()) out.by_hand.push_back(path);
        }
    }
    return out;
}

std::string with_chosen(std::string_view text, const Chosen& discs, std::span<const std::string> legacy, bool crlf) {
    const char* end = crlf ? "\r\n" : "\n";
    std::string lines;
    if (!discs.chosen.empty()) lines += "disc=" + path_utf8(discs.chosen) + end;
    for (const auto& other : discs.by_hand) lines += "other_disc=" + path_utf8(other) + end;
    std::string out;
    bool put = false;
    for (auto row : ini_rows(text)) {
        auto key = ini_row(row).first;
        if (key == "disc" || key == "other_disc" || std::find(legacy.begin(), legacy.end(), key) != legacy.end()) {
            if (!put) out += lines;
            put = true;
            continue;
        }
        out += row;
        out += '\n';
    }
    if (!put) {
        if (out.empty() && !lines.empty()) out = std::string("[Launcher]") + end;
        out += lines;
    }
    return out;
}

Given given(std::span<const Placed> placed, std::span<const Want> wants, std::span<const DiscItems> items,
            const fs::path& chosen, const PathText& setup_path, const PathText& play_path) {
    Given out;
    for (size_t i = 0; i < wants.size() && i < items.size(); ++i) {
        fs::path image;
        for (const auto& p : placed)
            if (p.name == wants[i].name) image = p.image;
        if (image.empty() && i == 0) image = chosen;
        if (image.empty()) continue;
        auto add = [&](std::span<const std::string_view> from, std::vector<std::string>& to, const PathText& text) {
            for (auto item : from) {
                std::string arg(item);
                if (auto at = arg.find("{path}"); at != std::string::npos) arg.replace(at, 6, text(image));
                to.push_back(arg);
            }
        };
        add(items[i].setup, out.setup, setup_path);
        add(items[i].play, out.play, play_path);
        if (!items[i].env.empty()) {
            auto& value = out.environment[std::string(items[i].env)];
            value += (value.empty() ? "" : "|") + play_path(image);
        }
    }
    for (const auto& item : items)
        if (!item.env.empty()) out.environment.try_emplace(std::string(item.env));
    return out;
}

size_t letters(std::string_view utf8) {
    return static_cast<size_t>(std::count_if(utf8.begin(), utf8.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}
std::string shortened(std::string_view name, size_t room) {
    if (letters(name) <= room) return std::string(name);
    const size_t dot = name.rfind('.');
    const std::string_view ext = dot != std::string_view::npos && dot > 0 && name.size() - dot <= 6 ? name.substr(dot) : std::string_view{},
                           stem = name.substr(0, name.size() - ext.size());
    const size_t keep = room > letters(ext) + 1 ? room - letters(ext) - 1 : 0, tail = keep / 2, head = keep - tail;
    // (cut between letters: a byte that continues one is never the first kept)
    size_t start = 0;
    for (size_t n = 0; start < stem.size() && n < head; ++n)
        do ++start; while (start < stem.size() && (static_cast<unsigned char>(stem[start]) & 0xC0) == 0x80);
    size_t end = stem.size();
    for (size_t n = 0; end > start && n < tail; ++n)
        do --end; while (end > start && (static_cast<unsigned char>(stem[end]) & 0xC0) == 0x80);
    return std::string(stem.substr(0, start)) + "\xE2\x80\xA6" + std::string(stem.substr(end)) + std::string(ext);
}
std::string fitted(std::string_view head, std::string_view name, std::string_view tail, const Measure& measure, float width) {
    std::string line = std::string(head) + std::string(name) + std::string(tail);
    if (!measure || measure(line) <= width) return line;
    for (size_t room = letters(name); room-- > 8;) {
        line = std::string(head) + shortened(name, room) + std::string(tail);
        if (measure(line) <= width) break;
    }
    return line;
}
}
