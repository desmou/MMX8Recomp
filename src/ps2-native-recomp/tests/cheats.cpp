// The cheats (runtime/src/cheats.cpp) without a game: a cheats.txt read, infinite health written into the game's memory, and a button code
// pressed on the title screen. ninja ps2cheatstest

#include "ps2/cheats.hpp"
#include "ps2/memory.hpp"
#include "ps2/system.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace {
int g_checks = 0, g_failed = 0;
void check(bool good, const char *what) {
    ++g_checks;
    if (!good) ++g_failed, std::printf("FAILED: %s\n", what);
}

const char *const kFile = "# a comment\r\n"
                          "infinite_health | 00100000 00100004 | 00100010:2 00100012:2\n"
                          "screen | Only on the title screen. | 00100020 0 | 00100024:1 1\n"
                          "unlock | Black Zero | l1 l1 r1 | 00100030:1 1 | Black.\n"
                          "unlock | White Axl | down l3+r3 | 00100031:1 1 | White.\n";

// what the game is given frame after frame, and what it does with it: it takes the code whose presses it sees, one after another
struct Title {
    std::vector<std::uint16_t> seen;
    std::uint16_t last = 0;
    int each = 1;  // it looks at the controller every so many frames
    int frames = 0;
    void frame() {
        ps2::cheats::frame();
        std::uint16_t buttons = 0;
        if (!ps2::cheats::press(buttons)) buttons = 0;
        if (++frames % each) return;
        if (const std::uint16_t fresh = buttons & ~last) seen.push_back(fresh);
        last = buttons;
    }
};
std::string message(int &kind) {
    ps2::QuickNotice n;
    kind = -1;
    if (!ps2::quick_notice(n)) return "";
    kind = n.kind;
    return n.text;
}
}

int main() {
    using namespace ps2;
    std::vector<std::string> problems;
    cheats::Game game = cheats::parse(kFile, problems);
    check(problems.empty(), "a good file has no problems");
    check(game.health.size() == 2 && game.health[1].now.bytes == 2 && game.health[1].most.address == 0x100012, "the places of the health");
    check(game.screen.size() == 2 && game.where == "Only on the title screen.", "the screen and its words");
    check(game.unlocks.size() == 2 && game.unlocks[0].name == "Black Zero" && game.unlocks[0].about == "Black.", "the unlocks");
    check(game.unlocks[0].presses == std::vector<std::uint16_t>{0x400, 0x400, 0x800}, "the buttons of a code");
    check(game.unlocks[1].presses == std::vector<std::uint16_t>{0x40, 0x6}, "two buttons at once");

    for (const char *bad : {"infinite_health", "infinite_health | 00100000", "infinite_health | 00100001 00100004", "infinite_health | 02000000 00100004", "infinite_health | x 00100004",
                            "infinite_health | 00100000:3 00100004", "infinite_health | 01FFFFFE 00100004", "screen | | 00100020 0", "screen | words", "screen | words | 00100020",
                            "screen | words | 00100024:1 100", "unlock | a | l1 | 00100030:1 1", "unlock | | l1 | 00100030:1 1 | b", "unlock | a | | 00100030:1 1 | b", "unlock | a | l9 | 00100030:1 1 | b",
                            "unlock | a | l1:5 | 00100030:1 1 | b", "unlock | a | lup | 00100030:1 1 | b", "nonsense | a", "nonsense"}) {
        problems.clear();
        const cheats::Game got = cheats::parse(std::string("screen | w | 00100020 0\n") + bad, problems);
        check(problems.size() == 1 && got.health.empty() && got.unlocks.empty() && got.screen.size() == 1, bad);
    }
    problems.clear();
    check(cheats::parse("unlock | a | l1 | 00100030:1 1 | b", problems).unlocks.empty() && problems.size() == 1, "unlocks need a screen");

    // infinite health
    cheats::set_game(game);
    const auto health = [](std::uint32_t now, std::uint32_t most) {
        st32(0x100000, now), st32(0x100004, most);
        cheats::frame();
        return ld32(0x100000);
    };
    check(health(3, 36) == 3, "off: the health stays as it is");
    g_options.infinite_health = true;
    check(health(3, 36) == 36 && ld32(0x100004) == 36, "on: back to its maximum");
    check(health(0, 36) == 0, "a beaten character stays beaten");
    check(health(36, 36) == 36 && health(40, 36) == 40, "full health is left alone");
    check(health(0xFFFFFFFD, 36) == 0xFFFFFFFD, "and so is health below zero");
    st16(0x100010, 5), st16(0x100012, 0x1234), st16(0x100014, 0xBEEF);
    cheats::frame();
    check(ld16(0x100010) == 0x1234 && ld16(0x100012) == 0x1234 && ld16(0x100014) == 0xBEEF, "values of two bytes");
    g_options.infinite_health = false;

    // a button code
    int kind = 0;
    message(kind);
    st32(0x100020, 1), st8(0x100024, 1);
    cheats::frame();
    check(!cheats::ready(), "another screen: no codes");
    cheats::enter(0);
    cheats::frame();
    const std::string refused = message(kind);
    check(kind == 4 && refused == "Black Zero: Only on the title screen." && !cheats::entering(), "refused there, with the reason");

    for (int each : {1, 2, 3}) {
        st32(0x100020, 0), st8(0x100030, 0);
        cheats::frame();
        check(cheats::ready() && !cheats::unlocked(0), "the title screen takes codes");
        Title title;
        title.each = each;
        cheats::enter(0);
        for (int i = 0; i < 12 && title.seen.size() < 3; ++i) {
            for (int k = 0; k < 6 && title.seen.size() < 3; ++k) title.frame();
        }
        check(title.seen == game.unlocks[0].presses, "each press arrives once, in order, for a game that looks every frame, every second and every third");
        message(kind);
        check(kind == 0 && cheats::entering(), "it says that it is at work");
        st8(0x100030, 1);  // the game took it
        title.frame();
        const std::string done = message(kind);
        check(kind == 5 && done == "Black Zero: unlocked" && !cheats::entering() && cheats::unlocked(0) && !cheats::unlocked(1), "and that it is done");
        std::uint16_t buttons = 0x1234;
        check(!cheats::press(buttons) && buttons == 0x1234, "the controller is the player's again");
    }

    st8(0x100030, 0);
    cheats::enter(1);
    Title deaf;
    int frames = 0;
    for (; frames < 1000 && (deaf.frame(), frames < 2 || cheats::entering()); ++frames) {}
    const std::string deaf_text = message(kind);
    check(kind == 4 && deaf_text == "White Axl: the game did not take the code" && frames < 90, "a game that does not take it: given up soon");
    cheats::enter(1);
    deaf.frame(), deaf.frame();
    st32(0x100020, 1);
    deaf.frame();
    const std::string gone = message(kind);
    check(kind == 4 && gone == "White Axl: the game went on before the code was in" && !cheats::entering(), "another screen in the middle of it: no more presses");
    cheats::enter(99);
    cheats::frame();
    message(kind);
    check(kind == -1 && !cheats::entering(), "an unlock that is not there");

    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
