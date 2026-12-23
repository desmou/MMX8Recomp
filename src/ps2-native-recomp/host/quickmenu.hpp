#pragma once

// The quick menu (F1, or Select then Start / Guide on a controller): a panel drawn over the game picture in the window, while the game
// waits. This file only knows the entries, the highlight and how the panel looks; host/window.cpp opens it, holds the game, feeds it the
// keys and does what an entry asks for. The panel is a picture made here on the CPU (a built-in 5 x 8 pixel font, our own), which the
// window lays over the game's picture: the WebGPU present pass (runtime/src/gs/gpu/overlay.hpp) or the SDL renderer. The game itself,
// its saved pictures and its save states never see it.

#include <cstdint>
#include <string>
#include <vector>

namespace quickmenu {

enum class Command {
    none, resume, save, load, look, scale, fps, sharp_2d, overscan, fullscreen, keys, quit,
    change_keys,   // the main menu's entry that opens the keys page (the menu switches page by itself)
    key_edit,      // keys page: the highlighted line waits for a key (capturing() is true from now on)
    key_defaults,  // keys page: put back the default keys (asked once, like Quit)
    aspect,        // the aspect ratio, 4:3, 16:9 or ultrawide (switched while the game runs)
    motion_blur,   // motion blur on or off (switched while the game runs)
    free_camera,   // the right stick's free camera on or off
    texture_pack,  // the pictures of the textures folder on or off (switched while the game runs)
    voices,        // the language of the voices, for the next start (only in a game that has two: show_voices)
    vsync,         // how pictures wait for the screen: fast, on, off
    counter,       // the frame counter on the screen: off, on, with a graph
    deadzone,      // the controller sticks' dead zone
    hdr,           // HDR output on or off
    hdr_paper,     // HDR: how bright ordinary white is
    hdr_peak,      // HDR: how bright the brightest parts may be
    buttons        // the button icons the game shows: automatic, the game's own, PlayStation, Xbox, Nintendo Switch
};

// What the entries show; the window fills it in before each drawing.
struct Values {
    std::string look;       // "Sharp + smooth edges"
    int scale_now = 1;      // the inner resolution the game runs at
    int scale_next = 1;     // the one written in keys.ini for the next start
    bool scale_locked = false;  // PS2_SCALE is set: keys.ini does not count
    bool half_height = false;   // the game shows half-height pictures (224 lines): each step of the resolution adds 224 lines, not 448
    int fps = 0;            // the rate shown: 0 the game's own, else 120, 180, 240 (pictures made between the game's)
    bool widescreen = false;  // the aspect ratio: 16:9 (or ultrawide), else 4:3
    bool ultrawide = false;   // ... ultrawide: the window's own shape, up to 32:9
    bool motion_blur = true;  // a game's own blur, and fields blended with the one before
    bool free_camera = true;  // the right stick turns the game's camera (where its build hooks it)
    bool texture_pack = true;  // the pictures of the textures folder in place of the game's textures
    int texture_files = 0;     // how many of them were found when the game started
    std::string voices_now, voices_next;  // the language of the voices in this run, and at the next start
    bool voices_missing = false;          // the second disc that language comes from was not added
    int vsync = 0;            // 0 fast, 1 on, 2 off
    int counter = 0;          // 0 off, 1 the rates, 2 the rates and a graph
    int deadzone = 0;         // percent
    int hdr = 0;              // HDR output asked for
    int hdr_status = 0;       // 0 off, 1 needs Direct3D 12, 2 the screen is in SDR, 3 failed, 4 shown in HDR (ps2::g_options.hdr_status)
    int hdr_paper = 0;        // nits; 0: Windows'
    int hdr_windows_white = 0;  // nits of Windows' SDR content brightness, 0 when not known
    int hdr_peak = 600;       // nits; 0: not raised
    int buttons = 0;          // 0 automatic, 1 the game's own, 2 PlayStation, 3 Xbox, 4 Nintendo Switch
    int pad_family = 0;       // the controller in port 1 for automatic: 0 another kind or none, else as above
    int sharp_now = 1, sharp_next = 1;  // the 2D art filter (0 soft, 1 sharp, 2 sharpest): this run's, and keys.ini's for the next start
    bool sharp_locked = false;  // PS2_SHARP_2D is set
    int overscan = 0;           // overscan crop preset (0 off, 1 3%, 2 5%, 3 7%, 4 10%)
    bool fullscreen = false;
    // the keys page: one row per button (label and its keys, in the order of keys.ini) and a message line (what the last change did)
    struct KeyRow {
        std::string label, keys;
    };
    std::vector<KeyRow> key_rows;
    std::string key_note;
};

// The panel: straight (not premultiplied) RGBA, one std::uint32_t per pixel with red in the low byte, placed at x, y in window pixels.
struct Picture {
    std::vector<std::uint32_t> rgba;
    int width = 0, height = 0, x = 0, y = 0;
};

class Menu {
public:
    bool is_open() const { return open_; }
    void open();
    void close() { open_ = false; }
    void show_voices(bool on) { voices_ = on; }  // the Voices line, for a game whose voices come in two languages
    void move(int delta);                      // up (-1) and down (+1), round at the ends
    Command choose();                          // Enter, Cross, a click: what the highlighted entry does (Quit asks once: the first time it only arms itself)
    Command side() const;                      // left and right: the entries that go through values (look, resolution), else none
    bool quit_armed() const { return quit_armed_; }
    bool select_at(int x, int y);
    // --- the keys page (Change keys): the same panel, one line per button ---
    bool on_keys_page() const { return page_ == Page::keys; }
    void set_key_rows(int count) { key_rows_ = count; }  // how many lines the page has (the window knows)
    bool capturing() const { return capturing_; }        // a line waits for the next key or mouse button
    int key_row() const { return selected_; }            // the highlighted line (a button of the controller, in the order of keys.ini)
    void stop_capture() { capturing_ = false; }
    bool back();                                         // from the keys page to the main page; false when already there              // the mouse: highlight the entry under the pointer (window pixels); false when none is
    void draw(int window_width, int window_height, const Values &values, Picture &out);
    // A small panel with one line of text at the top of the window (for a few seconds after the menu is closed: "Saved", "Loaded")
    static void draw_note(int window_width, int window_height, const std::string &text, Picture &out);

private:
    bool open_ = false;
    int selected_ = 0;
    bool quit_armed_ = false;  // Quit was chosen once; the next Enter ends the game, anything else takes it back
    enum class Page { main, keys } page_ = Page::main;
    int main_selected_ = 0;    // the main page's highlight while the keys page is shown
    int key_rows_ = 0, top_ = 0;  // keys page: number of lines, first line shown
    int keys_shown_ = 0;       // lines the last drawing showed
    bool capturing_ = false;
    bool defaults_armed_ = false;  // "Put back the default keys" was chosen once
    void fit();                // scrolls the keys page so that the highlighted line is shown
    int count() const;         // lines that can be highlighted on the current page
    int entries() const;       // lines of the main page
    int entry(int line) const;  // the main page's line, as its place in the list of all of them
    bool voices_ = false;
    void draw_keys(int window_width, int window_height, const Values &values, Picture &out);
    int rows_y_ = 0, footer_y_ = 0;
    // where the last drawing put the entries, for the mouse
    int entry_x_ = 0, entry_y_ = 0, entry_w_ = 0, entry_h_ = 0;
};

}  // namespace quickmenu
