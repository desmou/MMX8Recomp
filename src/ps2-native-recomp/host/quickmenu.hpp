#pragma once

// The quick menu (F1, or Select then Start / Guide on a controller): a panel drawn over the game picture in the window, while the game
// waits. A row of commands at the top, then the settings in tabs (quickmenu_table.inc: the launcher's tabs, names and choices), a
// description of what is selected, and the keys that work it. This file only knows the entries, the selection and how the panel looks;
// host/window.cpp opens it, holds the game, feeds it the keys and does what an entry asks for. The panel is a picture made here on the CPU
// (a built-in pixel font, our own), which the window lays over the game's picture: the WebGPU present pass (runtime/src/gs/gpu/overlay.hpp)
// or the SDL renderer. The game itself, its saved pictures and its save states never see it.

#include <cstdint>
#include <string>
#include <vector>

namespace quickmenu {

enum class Tab { gameplay, controls, display, graphics, audio, ui, accessibility, count };  // (ui: "Interface", a word Windows' headers take)
const char *tab_name(Tab tab);

enum class Item {
    none,
    resume, save, load, quit,  // the command row
    free_camera, infinite_health, stick_deadzone, window, fps, aspect, vsync, hdr, hdr_paper, hdr_peak, scale, look, sharp_2d, motion_blur, texture_pack, voices,
    fps_counter, button_prompts,        // the settings
    keyboard_keys, controller_buttons,  // Controls: the rows that open a page
    cheats,                             // Gameplay: the row that opens the cheats page
    unlock,                             // the cheats page: something the game unlocks for a button code
    reset_all,                          // Gameplay: every setting back to its default
    key,                                // the keyboard page: one button of the controller and its keys
    default_keys,                       // ... and all of them back to the defaults
    button,                             // the controller page: one button (it cannot be changed)
    count
};

struct Choice {
    std::string label, value;  // the words shown, and the value in keys.ini
};

struct Setting {
    Item item = Item::none;
    Tab tab = Tab::gameplay;
    std::string name, key, standard, about;  // `key`: its line in keys.ini; `standard`: its default value
    std::string other;                       // the words for a value that is none of the choices ("{} fps")
    std::vector<Choice> choices, half;       // `half`: the choices where the game draws half-height pictures (use_half)
    bool use_half = false;
    bool game_only = false;                  // only some games have it
    bool cheat = false;                      // on the cheats page
    bool offered = true;

    const std::vector<Choice> &shown() const { return use_half && !half.empty() ? half : choices; }
    const Choice *choice(const std::string &value) const;
    std::string label(const std::string &value) const;
    // the value one choice on (step 1) or back (-1). `round`: from the last to the first (OK); else it stops at the ends (left, right).
    // From a value between two choices, the one next to it.
    std::string stepped(const std::string &value, int step, bool round) const;
};

// What a setting is now; the window fills it in before each drawing.
struct State {
    std::string value;   // as keys.ini has it
    std::string reason;  // why it does nothing now: the row is dimmed and its description says this. "": it works.
    std::string note;    // more for the description ("This run: Sharp.")
};

struct Values {
    State of[static_cast<int>(Item::count)];
    State &operator[](Item item) { return of[static_cast<int>(item)]; }
    const State &operator[](Item item) const { return of[static_cast<int>(item)]; }
    // the pages: one row for each button of the controller, with the keyboard's keys or the player's controller's own button
    struct Row {
        std::string label, keys;
        bool changed = false;  // the keys are not the default ones
    };
    std::vector<Row> key_rows, button_rows;
    std::vector<bool> unlocked;  // for each of Menu::unlocks: the game took its code already
    std::string unlock_reason;   // why the game takes no code now. "": it does.
    int pad_family = 2;  // whose button names the footer uses: 2 PlayStation, 3 Xbox, 4 Nintendo Switch
};

// The panel: straight (not premultiplied) RGBA, one std::uint32_t per pixel with red in the low byte, placed at x, y in window pixels.
struct Picture {
    std::vector<std::uint32_t> rgba;
    int width = 0, height = 0, x = 0, y = 0;
    float dim = 0.0f;  // how much of the game's light is taken away around and behind the panel (0 to 1)
};

// What the window has to do after a key.
enum class Does {
    nothing,        // draw the panel again
    resume,         // close the menu (Resume, or Back at the top)
    save, load, quit,
    set,            // give `item` the value `value`
    reset_all,      // every setting back to its default
    unlock,         // close the menu and enter the button code of the unlock `value` (its number, from 0)
    key_edit,       // the selected key row waits for a key (capturing() is true from now on)
    key_standard,   // the selected key row gets its default keys back
    keys_standard   // all key rows do
};
struct Action {
    Does does = Does::nothing;
    Item item = Item::none;
    std::string value;
};

// Something the game unlocks for a button code (ps2/cheats.hpp), which the program enters for the player.
struct Unlock {
    std::string name, about;
};

class Menu {
public:
    Menu();
    // --- what the menu offers ---
    std::vector<Setting> &settings() { return settings_; }
    Setting &setting(Item item);
    // The settings only some games have (GAME_SETTING in quickmenu_table.inc), from the text of the game's menu.txt: "key | Name | value =
    // Label | value = Label", a line each; those it does not name are left out. Without such a file the menu shows them all.
    void read_game_settings(const std::string &text, std::vector<std::string> &problems);
    std::vector<Unlock> unlocks;  // the cheats page's, from the game's cheats.txt

    // --- open and closed ---
    bool is_open() const { return open_; }
    void open();  // on the row where it was closed; on Resume the first time
    void close();

    // --- keys, buttons and the mouse ---
    Action move(int dx, int dy);  // up and down through the rows, round at the ends; left and right change a value, or go along the commands
    Action ok();
    Action back();                // leaves a page, takes back "Press again", closes the menu
    Action standard();            // the selected setting, or key row, back to its default
    void tab(int step);           // the next or previous tab, round at the ends
    bool point(int x, int y);     // the mouse: selects what is under the pointer (window pixels); false when that is nothing
    Action click(int x, int y);
    Action wheel(int x, int y, int step);  // through the rows, or the tabs over the tab strip

    bool capturing() const { return capturing_; }  // a key row waits for the next key or mouse button
    void stop_capture() { capturing_ = false; }
    int key_row() const { return row_; }           // the selected line of the keyboard page (a button of the controller, in the order of keys.ini)

    void say(const std::string &text, bool failed);  // shown in the description area until say("") or the next move
    void draw(int window_width, int window_height, const Values &values, Picture &out);
    // One line at the top of the window while the game runs ("Quick save: done")
    static void draw_note(int window_width, int window_height, const std::string &text, bool failed, Picture &out);

    static bool can_draw(const std::string &text);  // every character has its picture in the font

private:
    enum class Page { main, keyboard, controller, cheats };
    struct Line {
        Item item = Item::none;
        int index = 0;  // of a key, button or unlock row
    };
    struct Hit {
        int x0, y0, x1, y1;  // window pixels
        enum class What { command, tab, row } what;
        int index;
    };
    std::vector<Setting> settings_;
    Values values_;  // as last drawn
    bool open_ = false;
    bool on_commands_ = true;  // the command row has the selection, else the rows below it
    int command_ = 0, row_ = 0, top_ = 0;
    Tab tab_ = Tab::gameplay;
    Page page_ = Page::main;
    Item armed_ = Item::none;  // chosen once: the next OK does it, anything else takes it back
    bool capturing_ = false;
    std::string message_;
    bool message_failed_ = false;
    std::vector<Hit> hits_;

    std::vector<Tab> tabs() const;
    std::vector<Line> lines() const;
    const Setting *find(Item item) const;
    Line selected() const;
    void moved();  // the selection went elsewhere
    void fit(int count);
    const Hit *hit(int x, int y) const;
    std::string description(const Line &line) const;
};

}  // namespace quickmenu
