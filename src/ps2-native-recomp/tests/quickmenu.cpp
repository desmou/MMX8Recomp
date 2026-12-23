// The quick menu without a game or a window (host/quickmenu.cpp, quickmenu_table.inc): moving, changing, asking twice, a game's menu.txt,
// the mouse, the font, the panel's size, and that every choice is a value keys.ini knows. ninja ps2menutest
//   ps2menutest [folder]    also writes the panel's pictures there (PPM)
#include "../host/keymap.hpp"
#include "../host/quickmenu.hpp"

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include <cstdarg>
#include <cstdio>
#include <set>

using namespace quickmenu;

namespace {
int g_checks = 0, g_failed = 0;
void check(bool good, const char *format, ...) {
    ++g_checks;
    if (good) return;
    ++g_failed;
    va_list args;
    va_start(args, format);
    std::printf("FAILED: ");
    std::vprintf(format, args);
    std::printf("\n");
    va_end(args);
}

// what the window would show: every setting at its default, two languages for the voices
Values standard_values(Menu &menu) {
    Values v;
    for (const Setting &s : menu.settings()) v[s.item].value = s.standard;
    const keymap::Config keys = keymap::defaults();
    for (int a = 0; a < keymap::kChangeableCount; ++a) v.key_rows.push_back({keymap::action_label(a), keymap::keys_text(keys, a)});
    for (const char *name : {"Cross", "Circle", "Start"}) v.button_rows.push_back({name, "A"});
    return v;
}
void add_voices(Menu &menu) {
    Setting &voices = menu.setting(Item::voices);
    voices.choices = {{"English", "english"}, {"Japanese", "japanese"}};
    voices.standard = "english";
    voices.offered = true;
}

struct Screen {
    Menu &menu;
    Values values;
    int w = 1280, h = 720;
    Picture picture;
    void draw() { menu.draw(w, h, values, picture); }
    // as the window does it: what the menu asks for is done, and it is drawn again
    Action done(Action a) {
        if (a.does == Does::set) values[a.item].value = a.value;
        draw();
        return a;
    }
    void write(const std::string &path) {
        std::FILE *f = std::fopen(path.c_str(), "wb");
        if (!f) return;
        std::fprintf(f, "P6\n%d %d\n255\n", w, h);
        std::vector<unsigned char> row(static_cast<std::size_t>(w) * 3);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                // a chequered stand-in for the game, to see the panel's and the window's darkening
                double c[3] = {(x / 40 + y / 40) % 2 ? 150.0 : 90.0, 130.0, (x / 40) % 2 ? 190.0 : 120.0};
                for (double &v : c) v *= 1.0 - picture.dim;
                const int px = x - picture.x, py = y - picture.y;
                if (px >= 0 && py >= 0 && px < picture.width && py < picture.height) {
                    const std::uint32_t p = picture.rgba[static_cast<std::size_t>(py) * picture.width + px];
                    const double a = (p >> 24) / 255.0;
                    for (int i = 0; i < 3; ++i) c[i] = ((p >> (8 * i)) & 255) * a + c[i] * (1 - a);
                }
                for (int i = 0; i < 3; ++i) row[static_cast<std::size_t>(x) * 3 + i] = static_cast<unsigned char>(c[i]);
            }
            std::fwrite(row.data(), 1, row.size(), f);
        }
        std::fclose(f);
    }
};

void table() {
    Menu menu;
    add_voices(menu);
    std::set<std::string> keys;
    for (Setting &s : menu.settings()) {
        check(keys.insert(s.key).second, "%s: two settings with one line in keys.ini", s.key.c_str());
        check(s.choice(s.standard) != nullptr, "%s: its default is one of its choices", s.name.c_str());
        check(Menu::can_draw(s.name) && Menu::can_draw(s.about) && Menu::can_draw(s.other), "%s: a character the font lacks", s.name.c_str());
        for (const bool half : {false, true}) {
            s.use_half = half;
            std::set<std::string> values, labels;
            for (const Choice &c : s.shown()) {
                check(values.insert(c.value).second && labels.insert(c.label).second, "%s: %s is there twice", s.name.c_str(), c.label.c_str());
                check(Menu::can_draw(c.label), "%s: a character the font lacks in %s", s.name.c_str(), c.label.c_str());
                std::vector<std::string> problems;
                keymap::Config config = keymap::defaults();
                keymap::parse(s.key + " = " + c.value, config, problems);
                check(problems.empty(), "%s = %s is refused by keys.ini's reader: %s", s.key.c_str(), c.value.c_str(), problems.empty() ? "" : problems[0].c_str());
            }
        }
        s.use_half = false;
        // a line that is there is changed in place, a missing one is added; the rest stays
        const std::string before = "# a comment\n" + s.key + " = old\nl1 = F\n", after = keymap::with_setting(before, s.key, s.standard);
        check(after == "# a comment\n" + s.key + " = " + s.standard + "\nl1 = F\n", "%s: its line is not changed in place", s.key.c_str());
        check(keymap::with_setting("l1 = F\n", s.key, s.standard) == "l1 = F\n" + s.key + " = " + s.standard + "\n", "%s: its line is not added", s.key.c_str());
    }
    check(!Menu::can_draw("\xE2\x80\x94"), "a dash the font lacks is noticed");
}

void stepping() {
    Menu menu;
    const Setting &fps = menu.setting(Item::fps), &zone = menu.setting(Item::stick_deadzone), &paper = menu.setting(Item::hdr_paper);
    check(fps.stepped("off", 1, false) == "120" && fps.stepped("240", 1, false) == "240" && fps.stepped("off", -1, false) == "off", "left and right stop at the ends");
    check(fps.stepped("240", 1, true) == "off", "OK goes round to the first");
    check(fps.label("144") == "144 fps" && fps.stepped("144", 1, false) == "180" && fps.stepped("144", -1, false) == "120", "a rate between two choices");
    check(zone.label("12") == "12%" && zone.stepped("12", 1, false) == "15" && zone.stepped("12", -1, false) == "10", "a dead zone between two choices");
    check(zone.stepped("50", 1, false) == "30" && zone.stepped("50", -1, false) == "30", "a dead zone above every choice");
    check(paper.label("60") == "60 nits" && paper.stepped("60", 1, false) == "80" && paper.stepped("60", -1, false) == "windows", "a paper white below the first number");
}

void moving() {
    Menu menu;
    Screen s{menu, standard_values(menu)};
    menu.open();
    s.draw();
    check(menu.ok().does == Does::resume, "it opens on Resume the first time");
    check(s.done(menu.move(1, 0)).does == Does::nothing && menu.ok().does == Does::save, "right goes along the commands");
    s.done(menu.move(1, 0));
    check(menu.ok().does == Does::load, "Quick load is the third");
    s.done(menu.move(1, 0));
    s.done(menu.move(1, 0));  // (the last one: it stays there)
    check(menu.ok().does == Does::nothing && menu.ok().does == Does::quit, "Quit game asks once");
    menu.ok();
    s.done(menu.move(-1, 0));
    s.done(menu.move(1, 0));
    check(menu.ok().does == Does::nothing, "moving away takes the question back");
    check(menu.back().does == Does::nothing && menu.ok().does == Does::nothing, "so does Back, which leaves the menu open");
    check(menu.back().does == Does::nothing && menu.back().does == Does::resume, "Back at the top closes");

    // Display: Q and E, from Gameplay
    menu.tab(1);
    menu.tab(1);
    s.done(menu.move(0, 1));
    check(menu.ok().item == Item::window, "Display's first row is Window mode");
    s.done(menu.move(0, 1));
    Action a = s.done(menu.move(1, 0));
    check(a.does == Does::set && a.item == Item::fps && a.value == "120", "right changes the value");
    a = s.done(menu.standard());
    check(a.does == Does::set && a.value == "off" && menu.standard().does == Does::nothing, "Del puts the default back, once");
    check(menu.move(-1, 0).does == Does::nothing, "left at the first choice does nothing");
    a = s.done(menu.ok());
    check(a.does == Does::set && a.value == "120", "OK steps forward");
    menu.close();
    menu.open();
    s.draw();
    check(menu.ok().item == Item::fps, "it opens on the row where it was closed");
    // the ring: up from the first row the commands, up from there the last row
    s.done(menu.move(0, -1));
    s.done(menu.move(0, -1));
    check(menu.ok().does != Does::set, "above the first row are the commands");
    menu.back();
    s.done(menu.move(0, -1));
    const Action last = menu.ok();
#ifdef _WIN32
    check(last.item == Item::hdr_peak, "above the commands is the last row");
#else
    check(last.item == Item::vsync, "above the commands is the last row (no HDR here)");
#endif

    // Gameplay's last row
    menu.tab(-1);
    menu.tab(-1);
    s.done(menu.move(0, -1));
    s.done(menu.move(0, -1));
    check(menu.ok().does == Does::nothing && menu.ok().does == Does::reset_all, "Reset all options is Gameplay's last row and asks once");
}

void pages() {
    Menu menu;
    Screen s{menu, standard_values(menu)};
    menu.open();
    s.draw();
    menu.tab(1);
    s.done(menu.move(0, 1));
    s.done(menu.ok());
    check(menu.ok().does == Does::key_edit && menu.capturing() && menu.key_row() == 0, "Keyboard keys: OK waits for the first button's key");
    menu.stop_capture();
    check(menu.standard().does == Does::key_standard, "Del puts one button's keys back");
    for (int i = 0; i < 20; ++i) s.done(menu.move(0, 1));
    check(menu.key_row() == 20, "the page scrolls");
    menu.tab(1);
    check(menu.ok().does == Does::key_edit, "the tab keys do not leave a page");
    menu.stop_capture();
    s.done(menu.move(0, -1));
    for (int i = 0; i < 20; ++i) s.done(menu.move(0, -1));
    s.done(menu.move(0, -1));
    check(menu.ok().does == Does::keys_standard, "the last line puts all keys back");
    check(menu.back().does == Does::nothing, "Back leaves the page");
    s.draw();
    s.done(menu.move(0, 1));
    s.done(menu.ok());
    check(menu.ok().does == Does::nothing && menu.move(1, 0).does == Does::nothing, "a controller's button cannot be changed");
    s.done(menu.back());
    s.done(menu.move(0, 1));
    check(menu.ok().item == Item::stick_deadzone, "Back returns to the row that opened the page");
}

// Gameplay's Cheats page: a switch and the game's unlocks
void cheats() {
    Menu menu;
    Screen s{menu, standard_values(menu)};
    menu.unlocks = {{"Black Zero", "Zero's black armor."}, {"White Axl", "Axl's white armor."}};
    s.values.unlocked = {false, true};
    s.values.unlock_reason = "Only while the title screen says Press Start.";
    menu.open();
    s.draw();
    s.done(menu.move(0, 1));
    check(menu.ok().item == Item::free_camera, "Gameplay's first row");
    s.done(menu.move(0, 1));
    check(s.done(menu.ok()).does == Does::nothing, "Cheats opens a page");
    Action a = s.done(menu.move(1, 0));
    check(a.does == Does::set && a.item == Item::infinite_health && a.value == "on", "its first row is Infinite health");
    a = s.done(menu.standard());
    check(a.does == Does::set && a.value == "off", "Del turns it off");
    s.done(menu.move(0, 1));
    check(menu.ok().does == Does::nothing, "an unlock that cannot be had now does nothing");
    s.values.unlock_reason.clear();
    s.draw();
    a = menu.ok();
    check(a.does == Does::unlock && a.value == "0", "on the title screen it asks for the first unlock");
    s.done(menu.move(0, 1));
    a = menu.ok();
    check(a.does == Does::unlock && a.value == "1", "and for the second");
    check(menu.standard().does == Does::nothing && menu.move(1, 0).does == Does::nothing, "an unlock has no value to change");
    menu.close();
    menu.open();
    s.draw();
    check(menu.ok().value == "1", "the menu opens again on the same row of the page");
    check(menu.back().does == Does::nothing, "Back leaves the page");
    s.draw();
    check(menu.ok().does == Does::nothing && s.done(menu.move(0, 0)).does == Does::nothing, "to the row that opened it");
    a = s.done(menu.move(1, 0));
    check(a.item == Item::infinite_health, "which opens it again, at its top");
    s.done(menu.back());
    s.done(menu.move(0, 1));
    check(menu.ok().does == Does::nothing && menu.ok().does == Does::reset_all, "Reset all options stays the last row of Gameplay");

    // a game with neither has no such row
    Menu plain;
    std::vector<std::string> problems;
    plain.read_game_settings("free_camera | Free camera | off = Off | on = On\n", problems);
    Screen p{plain, standard_values(plain)};
    plain.open();
    p.draw();
    p.done(plain.move(0, 1));
    p.done(plain.move(0, 1));
    check(plain.ok().does == Does::nothing && plain.ok().does == Does::reset_all, "no cheats: no Cheats row");
}

void game_file() {
    Menu menu;
    std::vector<std::string> problems;
    menu.read_game_settings("# a comment\n\nmotion_blur | Motion blur | on = On (blended, as on a TV) | off = Off (sharp motion)\r\n", problems);
    check(problems.empty(), "menu.txt is understood");
    check(menu.setting(Item::motion_blur).offered && menu.setting(Item::motion_blur).label("on") == "On (blended, as on a TV)", "its words are used");
    check(!menu.setting(Item::texture_pack).offered && !menu.setting(Item::free_camera).offered, "what it does not name is left out");
    check(menu.setting(Item::fps).offered, "the settings of every game stay");
    for (const char *bad : {"nothing", "fps | Frame rate | off = Off | 120 = 120", "motion_blur | Motion blur | on = On", "motion_blur || on = On | off = Off",
                            "motion_blur | Motion blur | on = On | maybe = Maybe", "motion_blur | Motion blur | on | off", "motion_blur | Motion blur | on = | off = Off"}) {
        Menu other;
        problems.clear();
        other.read_game_settings(bad, problems);
        check(problems.size() == 1 && !other.setting(Item::motion_blur).offered, "refused: %s", bad);
    }
}

void mouse() {
    Menu menu;
    add_voices(menu);
    Screen s{menu, standard_values(menu)};
    menu.open();
    s.draw();
    // every place of the panel: hovering selects a command or a row, a click on a tab opens it
    std::set<int> tabs_seen;
    int commands = 0, rows = 0;
    const int left = s.picture.x + 20, right = s.picture.x + s.picture.width - 20;
    for (int y = s.picture.y; y < s.picture.y + s.picture.height; y += 3)
        for (int x = left; x < right; x += 60) {
            if (!menu.point(x, y)) continue;
            menu.back();
            const Does does = menu.ok().does;
            (does == Does::resume || does == Does::save || does == Does::load ? commands : rows) += 1;
            menu.back();
        }
    check(commands > 0 && rows > 0, "the pointer reaches the commands and the rows");
    check(!menu.point(2, 2) && menu.click(2, 2).does == Does::nothing, "outside the panel is nothing");
    const int strip = s.picture.y + 40 * (s.picture.height / 308);
    s.done(menu.click(s.picture.x + 60 * (s.picture.width / 456) + 60, strip));
    menu.wheel(s.picture.x + 40, strip, 1);
    s.draw();
}

void sizes() {
    Menu menu;
    add_voices(menu);
    Screen s{menu, standard_values(menu)};
    menu.open();
    const int windows[][3] = {{960, 720, 2}, {1280, 720, 2}, {1280, 800, 2}, {1366, 768, 2}, {1600, 900, 2}, {1920, 1080, 3}, {2560, 1080, 3}, {2560, 1440, 4}, {3440, 1440, 4}, {3840, 2160, 6}};
    for (const auto &w : windows) {
        s.w = w[0];
        s.h = w[1];
        s.draw();
        const Picture &p = s.picture;
        check(p.x >= 0 && p.y >= 0 && p.x + p.width <= s.w && p.y + p.height <= s.h && p.width == 456 * w[2], "%d x %d: the panel is %d x %d at %d, %d", s.w, s.h, p.width,
              p.height, p.x, p.y);
        Menu::draw_note(s.w, s.h, "Voices: Japanese, used when the game next starts", false, s.picture);
        check(p.x > 0 && p.x + p.width <= s.w && p.dim == 0.0f, "%d x %d: the message is %d wide", s.w, s.h, p.width);
        Menu::draw_note(s.w, s.h, std::string(600, 'W'), true, s.picture);
        check(p.x >= 0 && p.x + p.width <= s.w, "%d x %d: a message that is too long is cut (%d wide)", s.w, s.h, p.width);
    }
}

void keys() {
    keymap::Config c = keymap::defaults();
    std::vector<int> changed;
    std::string message;
    check(!keymap::assign_input(c, keymap::Cross, SDL_SCANCODE_F1, changed, message) && message.find("F1 is kept for the quick menu") == 0, "F1: %s", message.c_str());
    // Cross takes Square's key; Square's default comes back and Cross loses it
    const int click = keymap::kMouseLeft;
    check(keymap::assign_input(c, keymap::Cross, click, changed, message) && c.inputs[keymap::Cross] == std::vector<int>{click}, "Cross: %s", message.c_str());
    keymap::restore_default_inputs(c, keymap::Square, changed);
    check(c.inputs[keymap::Square] == keymap::defaults().inputs[keymap::Square] && c.inputs[keymap::Cross].empty() && changed.size() == 2, "one button's keys back");
    keymap::restore_default_inputs(c, -1, changed);
    for (int a = 0; a < keymap::kChangeableCount; ++a) check(c.inputs[a] == keymap::defaults().inputs[a], "all keys back: %s", keymap::action_label(a));
    std::vector<std::string> problems;
    keymap::parse(keymap::default_file_text(), c, problems);
    check(problems.empty(), "the file written on the first start is read without a problem");
}

void pictures(const std::string &folder) {
    Menu menu;
    add_voices(menu);
    std::vector<std::string> problems;
    menu.read_game_settings("texture_pack | Texture pack | off = Off | on = On\ninfinite_health | Infinite health | off = Off | on = On\n", problems);
    menu.unlocks = {{"Ultimate Armor X", "X's Ultimate Armor, for the game you start or load next, in Normal or Hard (not Easy)."}, {"Black Zero", ""}, {"White Axl", ""}};
    Screen s{menu, standard_values(menu)};
    s.values[Item::fps].value = "120";
    s.values[Item::scale].value = "3";
    s.values[Item::hdr].value = "on";
    s.values[Item::hdr].reason = s.values[Item::hdr_paper].reason = s.values[Item::hdr_peak].reason = "This screen is in SDR. Turn on Use HDR for it in Windows' display settings.";
    s.values[Item::texture_pack].reason = "There is no texture pack in the textures folder.";
    s.values[Item::voices].value = "japanese";
    s.values[Item::voices].reason = "Japanese comes from another disc of yours, which was not added yet: Build & updates in the launcher.";
    s.values[Item::button_prompts].note = "Now: Xbox.";
    menu.open();
    s.draw();
    s.write(folder + "/0-commands.ppm");
    s.done(menu.move(0, 1));
    for (int t = 0; t < 6; ++t) {
        for (int i = 0; i < (t == 2 ? 4 : t == 3 ? 3 : 0); ++i) s.done(menu.move(0, 1));
        s.values.pad_family = 2 + t % 3;
        s.draw();
        s.write(folder + "/" + std::to_string(t + 1) + "-tab.ppm");
        menu.tab(1);
        s.done(menu.move(0, 0));
    }
    menu.tab(1);  // Controls: the keyboard page
    s.draw();
    s.done(menu.ok());
    for (int i = 0; i < 14; ++i) s.done(menu.move(0, 1));
    s.values.key_rows[14].changed = true;
    s.done(menu.ok());
    s.write(folder + "/7-keys.ppm");
    menu.stop_capture();
    s.done(menu.back());
    menu.say("Could not write keys.ini: Scaling filter changes for this run only", true);
    s.draw();
    s.write(folder + "/8-message.ppm");
    s.done(menu.move(0, -1));
    for (int i = 0; i < 3; ++i) s.done(menu.move(1, 0));
    s.done(menu.ok());
    s.write(folder + "/9-quit.ppm");
    s.done(menu.back());
    menu.tab(-1);  // Gameplay: the Cheats row and its page
    s.values[Item::infinite_health].value = "on";
    s.values.unlocked = {false, true, false};
    s.values.unlock_reason = "Only while the title screen says Press Start.";
    s.done(menu.move(0, 1));
    s.write(folder + "/a-gameplay.ppm");
    s.done(menu.ok());
    s.write(folder + "/b-cheats.ppm");
    s.done(menu.move(0, 1));
    s.write(folder + "/c-unlock-dimmed.ppm");
    s.values.unlock_reason.clear();
    s.draw();
    s.write(folder + "/d-unlock.ppm");
}
}  // namespace

int main(int argc, char **argv) {
    table();
    stepping();
    moving();
    pages();
    cheats();
    game_file();
    mouse();
    sizes();
    keys();
    if (argc > 1) pictures(argv[1]);
    std::printf("%s: %d checks, %d failed\n", g_failed ? "FAIL" : "PASS", g_checks, g_failed);
    return g_failed != 0;
}
