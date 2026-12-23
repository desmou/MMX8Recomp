#pragma once

// Cheats (docs/quick-menu.md): what a game's cheats.txt, in its game folder, says about it. Two kinds:
// - Infinite health (g_options.infinite_health, a setting): once a frame the characters' health goes back to its maximum, in the game's
//   own memory. The translated code is the same with and without it.
// - Unlocks: button codes the game itself knows and takes on one of its screens (its title). Chosen in the quick menu, a code is pressed
//   on the first controller for the player, and the game's own memory says whether it took it. Before the first one the memory card file
//   is copied (keep_memory_card_copy), since what is unlocked goes into the game's saves.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ps2::cheats {

// A value in the game's memory: 1, 2 or 4 bytes.
struct Place {
    std::uint32_t address = 0;
    unsigned bytes = 4;
};
struct Is {
    Place place;
    std::uint32_t value = 0;
};
struct Health {
    Place now, most;
};
struct Unlock {
    std::string name, about;
    std::vector<std::uint16_t> presses;  // the controller's buttons, one press after another (system.hpp, Press::buttons)
    Is taken;                            // so in memory once the game took the code
};
struct Game {
    std::vector<Health> health;
    std::string where;       // "Only while the title screen says Press Start.": shown while it does not
    std::vector<Is> screen;  // all of them hold while the game takes button codes
    std::vector<Unlock> unlocks;
};

// Reads the text of a cheats.txt. A line that is not understood is left out and named in `problems`; unlocks count only when a `screen` line
// says when the game takes them.
Game parse(const std::string &text, std::vector<std::string> &problems);
// Takes over the game's file, or nothing when there is none. Before the game starts.
void load(const std::string &path);
void set_game(Game game);
const Game &game();

// For the window's thread, as of the last frame: whether the game takes a code now, whether one is being pressed, whether it has unlock `i`.
bool ready();
bool entering();
bool unlocked(std::size_t i);
// Asks for unlock `i`: its code is pressed from the next frame on. The answer comes as a message (quick_notice).
void enter(std::size_t i);

// The emulation thread, once a frame, before the game runs on.
void frame();
// The first controller's buttons for this frame. True when it changed them: a code is being pressed, and the player's own wait.
bool press(std::uint16_t &buttons);

}  // namespace ps2::cheats
