#include "ps2/cheats.hpp"

#include "ps2/memory.hpp"
#include "ps2/os.hpp"
#include "ps2/system.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace ps2::cheats {
namespace {

// A press is held for three frames, and three pass before the next: a game that looks at its controller every second or third frame still
// sees each one. The first press waits as long, so a button the player held is let go before it.
constexpr unsigned kHeld = 3, kEach = 6;
constexpr unsigned kPatience = 60;  // frames after the last press in which the game may take the code
constexpr std::size_t kMostUnlocks = 32;

Game g_game;
std::atomic<bool> g_ready{false}, g_entering{false};
std::atomic<std::uint32_t> g_unlocked{0};
std::atomic<int> g_asked{-1};
int g_code = -1;       // the unlock whose code is being pressed
unsigned g_frame = 0;  // of its presses
bool g_kept = false;   // the memory card was copied just before it

std::string trimmed(const std::string &text) {
    const std::size_t a = text.find_first_not_of(" \t\r\n"), b = text.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : text.substr(a, b - a + 1);
}

std::vector<std::string> split(const std::string &text, char at) {
    std::vector<std::string> parts;
    for (std::size_t from = 0; from <= text.size();) {
        const std::size_t end = std::min(text.find(at, from), text.size());
        parts.push_back(trimmed(text.substr(from, end - from)));
        from = end + 1;
    }
    return parts;
}

std::vector<std::string> words(const std::string &text) {
    std::vector<std::string> list;
    for (const std::string &word : split(text, ' '))
        if (!word.empty()) list.push_back(word);
    return list;
}

bool hex(const std::string &text, std::uint32_t &value) {
    char *end = nullptr;
    const unsigned long long v = std::strtoull(text.c_str(), &end, 16);
    if (text.empty() || *end || v > 0xFFFFFFFFull) return false;
    value = static_cast<std::uint32_t>(v);
    return true;
}

// "0064D164" (4 bytes) or "0064D288:1"
bool place(const std::string &text, Place &out) {
    const std::vector<std::string> parts = split(text, ':');
    out.bytes = parts.size() == 1 ? 4u : parts[1] == "1" ? 1u : parts[1] == "2" ? 2u : parts[1] == "4" ? 4u : 0u;
    return parts.size() <= 2 && out.bytes && hex(parts[0], out.address) && out.address % out.bytes == 0 && out.address && out.address <= kRamSize - out.bytes;
}

bool is(const std::string &text, Is &out) {
    const std::vector<std::string> parts = words(text);
    return parts.size() == 2 && place(parts[0], out.place) && hex(parts[1], out.value) && (out.place.bytes == 4 || out.value >> (8 * out.place.bytes) == 0);
}

std::uint32_t get(const Place &p) { return p.bytes == 1 ? ld8(p.address) : p.bytes == 2 ? ld16(p.address) : ld32(p.address); }
void put(const Place &p, std::uint32_t value) {
    if (p.bytes == 1) st8(p.address, static_cast<std::uint8_t>(value));
    else if (p.bytes == 2) st16(p.address, static_cast<std::uint16_t>(value));
    else st32(p.address, value);
}
bool holds(const Is &condition) { return get(condition.place) == condition.value; }

bool takes_codes() {
    for (const Is &condition : g_game.screen)
        if (!holds(condition)) return false;
    return !g_game.screen.empty();
}

void finish(const std::string &text, bool failed) {
    g_code = -1;
    g_entering.store(false);
    quick_tell(text, failed ? 4 : 5);
}

void begin(int i) {
    const std::string &name = g_game.unlocks[static_cast<std::size_t>(i)].name;
    if (!takes_codes()) return finish(name + ": " + g_game.where, true);
    std::string where, why;
    const CardCopy copy = keep_memory_card_copy("before-unlocks", where, why);
    if (copy == CardCopy::failed) return finish(name + ": not done, the memory card could not be copied first (" + why + ")", true);
    g_kept = copy == CardCopy::made;
    if (g_kept) std::fprintf(stderr, "[cheats] the memory card before the first unlock: %s\n", where.c_str());
    g_code = i;
    g_frame = 0;
    g_entering.store(true);
    quick_tell(name + "...", 0);
}

}  // namespace

Game parse(const std::string &text, std::vector<std::string> &problems) {
    Game out;
    int number = 0;
    for (std::size_t from = 0; from < text.size();) {
        const std::size_t end = std::min(text.find('\n', from), text.size());
        const std::string row = trimmed(text.substr(from, end - from));
        from = end + 1;
        ++number;
        if (row.empty() || row[0] == '#') continue;
        const std::vector<std::string> parts = split(row, '|');
        bool good = parts.size() >= 2;
        if (parts[0] == "infinite_health") {
            std::vector<Health> list;
            for (std::size_t i = 1; good && i < parts.size(); ++i) {
                const std::vector<std::string> pair = words(parts[i]);
                Health h;
                good = pair.size() == 2 && place(pair[0], h.now) && place(pair[1], h.most);
                list.push_back(h);
            }
            if (good) out.health = std::move(list);
        } else if (parts[0] == "screen") {
            std::vector<Is> list;
            good = parts.size() >= 3 && !parts[1].empty();
            for (std::size_t i = 2; good && i < parts.size(); ++i) {
                Is condition;
                good = is(parts[i], condition);
                list.push_back(condition);
            }
            if (good) out.where = parts[1], out.screen = std::move(list);
        } else if (parts[0] == "unlock") {
            Unlock u;
            good = parts.size() == 5 && !parts[1].empty() && is(parts[3], u.taken) && !parts[4].empty() && out.unlocks.size() < kMostUnlocks;
            if (good) {
                u.name = parts[1];
                u.about = parts[4];
                for (const std::string &button : words(parts[2])) {
                    Press press{};
                    good = good && button.find(':') == std::string::npos && parse_press("0:" + button, press) && press.buttons && !press.stick;
                    u.presses.push_back(press.buttons);
                }
                good = good && !u.presses.empty();
            }
            if (good) out.unlocks.push_back(std::move(u));
        } else {
            good = false;
        }
        if (!good) problems.push_back("line " + std::to_string(number) + " is not understood, left out: " + row);
    }
    if (out.screen.empty() && !out.unlocks.empty()) {
        problems.push_back("no line says on which screen the game takes the codes, so the unlocks are left out");
        out.unlocks.clear();
    }
    return out;
}

void set_game(Game game) {
    g_game = std::move(game);
    g_ready.store(false);
    g_entering.store(false);
    g_unlocked.store(0);
    g_asked.store(-1);
    g_code = -1;
}

const Game &game() { return g_game; }

void load(const std::string &path) {
    std::FILE *f = os::open(path, "rb");
    if (!f) return set_game({});
    std::string text;
    char buffer[4096];
    for (std::size_t n; (n = std::fread(buffer, 1, sizeof buffer, f)) > 0;) text.append(buffer, n);
    std::fclose(f);
    std::vector<std::string> problems;
    set_game(parse(text, problems));
    for (const std::string &p : problems) std::fprintf(stderr, "[cheats] %s: %s\n", path.c_str(), p.c_str());
}

bool ready() { return g_ready.load(std::memory_order_relaxed); }
bool entering() { return g_entering.load(std::memory_order_relaxed); }
bool unlocked(std::size_t i) { return i < kMostUnlocks && (g_unlocked.load(std::memory_order_relaxed) >> i & 1u) != 0; }
void enter(std::size_t i) {
    if (i < g_game.unlocks.size()) g_asked.store(static_cast<int>(i));
}

void frame() {
    if (g_options.infinite_health.load(std::memory_order_relaxed))
        for (const Health &h : g_game.health) {
            // 0 is a character that is beaten, or not there: the game goes on with what it does then
            const std::uint32_t now = get(h.now), most = get(h.most);
            if (now && now < most) put(h.now, most);
        }
    if (g_game.unlocks.empty()) return;
    std::uint32_t done = 0;
    for (std::size_t i = 0; i < g_game.unlocks.size(); ++i)
        if (holds(g_game.unlocks[i].taken)) done |= 1u << i;
    // PS2_TEST_UNLOCK=<frame>:<number>[,...]: asks for that unlock (from 1) at that frame, for tests without a window
    static const std::vector<std::string> tests = split(os::env("PS2_TEST_UNLOCK"), ',');
    for (const std::string &test : tests)
        if (const std::size_t colon = test.find(':'); colon != std::string::npos && std::strtoull(test.c_str(), nullptr, 10) == frame_count())
            enter(static_cast<std::size_t>(std::atoi(test.c_str() + colon + 1)) - 1);
    if (g_code >= 0) {
        const Unlock &u = g_game.unlocks[static_cast<std::size_t>(g_code)];
        ++g_frame;
        if (done >> g_code & 1u) finish(u.name + ": unlocked" + (g_kept ? " (your memory card was copied first)" : ""), false);
        else if (!takes_codes()) finish(u.name + ": the game went on before the code was in", true);
        else if (g_frame > u.presses.size() * kEach + kPatience) finish(u.name + ": the game did not take the code", true);
    }
    if (const int asked = g_asked.exchange(-1); asked >= 0 && g_code < 0) begin(asked);
    g_unlocked.store(done, std::memory_order_relaxed);
    g_ready.store(takes_codes(), std::memory_order_relaxed);
}

bool press(std::uint16_t &buttons) {
    if (g_code < 0) return false;
    const std::vector<std::uint16_t> &presses = g_game.unlocks[static_cast<std::size_t>(g_code)].presses;
    const unsigned step = g_frame / kEach, at = g_frame % kEach;
    buttons = step < presses.size() && at >= kEach - kHeld ? presses[step] : 0;
    return true;
}

}  // namespace ps2::cheats
