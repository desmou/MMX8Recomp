#include "quickmenu.hpp"

#include <algorithm>
#include <cstdlib>

namespace quickmenu {
namespace {

// The font: 5 x 8 pixels per letter, printable ASCII (32 to 126), drawn for this project (no font file, no licence to carry). One letter a
// line, its 8 rows from the top separated by spaces, '#' a lit pixel. Capitals and digits use rows 0 to 6; row 7 is for the tails of
// g, j, p, q, y and the comma. Letters are set by their own width (Glyphs), the digits all by the same.
constexpr const char *kFont[95] = {
    "..... ..... ..... ..... ..... ..... ..... .....",  // space
    "..#.. ..#.. ..#.. ..#.. ..#.. ..... ..#.. .....",  // !
    ".#.#. .#.#. ..... ..... ..... ..... ..... .....",  // "
    ".#.#. .#.#. ##### .#.#. ##### .#.#. .#.#. .....",  // #
    "..#.. .#### #.#.. .###. ..#.# ####. ..#.. .....",  // $
    "##... ##..# ...#. ..#.. .#... #..## ...## .....",  // %
    ".##.. #..#. #.#.. .#... #.#.# #..#. .##.# .....",  // &
    "..#.. ..#.. ..... ..... ..... ..... ..... .....",  // '
    "...#. ..#.. .#... .#... .#... ..#.. ...#. .....",  // (
    ".#... ..#.. ...#. ...#. ...#. ..#.. .#... .....",  // )
    "..... ..#.. #.#.# .###. #.#.# ..#.. ..... .....",  // *
    "..... ..#.. ..#.. ##### ..#.. ..#.. ..... .....",  // +
    "..... ..... ..... ..... ..... .##.. ..#.. .#...",  // ,
    "..... ..... ..... ##### ..... ..... ..... .....",  // -
    "..... ..... ..... ..... ..... .##.. .##.. .....",  // .
    "..... ....# ...#. ..#.. .#... #.... ..... .....",  // /
    ".###. #...# #..## #.#.# ##..# #...# .###. .....",  // 0
    "..#.. .##.. ..#.. ..#.. ..#.. ..#.. .###. .....",  // 1
    ".###. #...# ....# ...#. ..#.. .#... ##### .....",  // 2
    "##### ...#. ..#.. ...#. ....# #...# .###. .....",  // 3
    "...#. ..##. .#.#. #..#. ##### ...#. ...#. .....",  // 4
    "##### #.... ####. ....# ....# #...# .###. .....",  // 5
    "..##. .#... #.... ####. #...# #...# .###. .....",  // 6
    "##### ....# ...#. ..#.. .#... .#... .#... .....",  // 7
    ".###. #...# #...# .###. #...# #...# .###. .....",  // 8
    ".###. #...# #...# .#### ....# ...#. .##.. .....",  // 9
    "..... .##.. .##.. ..... .##.. .##.. ..... .....",  // :
    "..... .##.. .##.. ..... .##.. ..#.. .#... .....",  // ;
    "...#. ..#.. .#... #.... .#... ..#.. ...#. .....",  // <
    "..... ..... ##### ..... ##### ..... ..... .....",  // =
    ".#... ..#.. ...#. ....# ...#. ..#.. .#... .....",  // >
    ".###. #...# ....# ...#. ..#.. ..... ..#.. .....",  // ?
    ".###. #...# ....# .##.# #.#.# #.#.# .###. .....",  // @
    ".###. #...# #...# ##### #...# #...# #...# .....",  // A
    "####. #...# #...# ####. #...# #...# ####. .....",  // B
    ".###. #...# #.... #.... #.... #...# .###. .....",  // C
    "####. #...# #...# #...# #...# #...# ####. .....",  // D
    "##### #.... #.... ####. #.... #.... ##### .....",  // E
    "##### #.... #.... ####. #.... #.... #.... .....",  // F
    ".###. #...# #.... #.### #...# #...# .#### .....",  // G
    "#...# #...# #...# ##### #...# #...# #...# .....",  // H
    ".###. ..#.. ..#.. ..#.. ..#.. ..#.. .###. .....",  // I
    "..### ...#. ...#. ...#. ...#. #..#. .##.. .....",  // J
    "#...# #..#. #.#.. ##... #.#.. #..#. #...# .....",  // K
    "#.... #.... #.... #.... #.... #.... ##### .....",  // L
    "#...# ##.## #.#.# #.#.# #...# #...# #...# .....",  // M
    "#...# #...# ##..# #.#.# #..## #...# #...# .....",  // N
    ".###. #...# #...# #...# #...# #...# .###. .....",  // O
    "####. #...# #...# ####. #.... #.... #.... .....",  // P
    ".###. #...# #...# #...# #.#.# #..#. .##.# .....",  // Q
    "####. #...# #...# ####. #.#.. #..#. #...# .....",  // R
    ".#### #.... #.... .###. ....# ....# ####. .....",  // S
    "##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#.. .....",  // T
    "#...# #...# #...# #...# #...# #...# .###. .....",  // U
    "#...# #...# #...# #...# #...# .#.#. ..#.. .....",  // V
    "#...# #...# #...# #.#.# #.#.# #.#.# .#.#. .....",  // W
    "#...# #...# .#.#. ..#.. .#.#. #...# #...# .....",  // X
    "#...# #...# .#.#. ..#.. ..#.. ..#.. ..#.. .....",  // Y
    "##### ....# ...#. ..#.. .#... #.... ##### .....",  // Z
    ".###. .#... .#... .#... .#... .#... .###. .....",  // [
    "..... #.... .#... ..#.. ...#. ....# ..... .....",  // backslash
    ".###. ...#. ...#. ...#. ...#. ...#. .###. .....",  // ]
    "..#.. .#.#. #...# ..... ..... ..... ..... .....",  // ^
    "..... ..... ..... ..... ..... ..... ##### .....",  // _
    ".#... ..#.. ..... ..... ..... ..... ..... .....",  // `
    "..... ..... .###. ....# .#### #...# .#### .....",  // a
    "#.... #.... #.##. ##..# #...# #...# ####. .....",  // b
    "..... ..... .###. #.... #.... #...# .###. .....",  // c
    "....# ....# .##.# #..## #...# #...# .#### .....",  // d
    "..... ..... .###. #...# ##### #.... .###. .....",  // e
    "..##. .#..# .#... ###.. .#... .#... .#... .....",  // f
    "..... ..... .#### #...# #...# .#### ....# .###.",  // g
    "#.... #.... #.##. ##..# #...# #...# #...# .....",  // h
    "..#.. ..... .##.. ..#.. ..#.. ..#.. .###. .....",  // i
    "...#. ..... ..##. ...#. ...#. ...#. #..#. .##..",  // j
    "#.... #.... #..#. #.#.. ##... #.#.. #..#. .....",  // k
    ".##.. ..#.. ..#.. ..#.. ..#.. ..#.. .###. .....",  // l
    "..... ..... ##.#. #.#.# #.#.# #.#.# #.#.# .....",  // m
    "..... ..... #.##. ##..# #...# #...# #...# .....",  // n
    "..... ..... .###. #...# #...# #...# .###. .....",  // o
    "..... ..... ####. #...# #...# ####. #.... #....",  // p
    "..... ..... .#### #...# #...# .#### ....# ....#",  // q
    "..... ..... #.##. ##..# #.... #.... #.... .....",  // r
    "..... ..... .###. #.... .###. ....# ####. .....",  // s
    ".#... .#... ###.. .#... .#... .#..# ..##. .....",  // t
    "..... ..... #...# #...# #...# #..## .##.# .....",  // u
    "..... ..... #...# #...# #...# .#.#. ..#.. .....",  // v
    "..... ..... #...# #...# #.#.# #.#.# .#.#. .....",  // w
    "..... ..... #...# .#.#. ..#.. .#.#. #...# .....",  // x
    "..... ..... #...# #...# #...# .#### ....# .###.",  // y
    "..... ..... ##### ...#. ..#.. .#... ##### .....",  // z
    "...#. ..#.. ..#.. .#... ..#.. ..#.. ...#. .....",  // {
    "..#.. ..#.. ..#.. ..#.. ..#.. ..#.. ..#.. .....",  // |
    ".#... ..#.. ..#.. ...#. ..#.. ..#.. .#... .....",  // }
    "..... ..... .#... #.#.# ...#. ..... ..... .....",  // ~
};

constexpr const char *kTimes = "..... #...# .#.#. ..#.. .#.#. #...# ..... .....";  // the multiplication sign, for "2×"

constexpr std::uint32_t rgba(int r, int g, int b, int a) {
    return static_cast<std::uint32_t>(r) | static_cast<std::uint32_t>(g) << 8 | static_cast<std::uint32_t>(b) << 16 | static_cast<std::uint32_t>(a) << 24;
}
constexpr std::uint32_t kPanel = rgba(12, 14, 20, 225), kFrame = rgba(96, 104, 124, 255), kTitle = rgba(240, 200, 110, 255),
                        kText = rgba(226, 229, 236, 255), kBar = rgba(236, 190, 88, 248), kBarText = rgba(16, 16, 20, 255),
                        kDim = rgba(140, 146, 162, 255), kBarDim = rgba(84, 62, 24, 255), kWarning = rgba(255, 128, 108, 255),
                        kWarningBar = rgba(214, 72, 56, 250), kWarningBarText = rgba(255, 244, 240, 255), kWarningBarDim = rgba(255, 196, 186, 255);
constexpr float kBehind = 2.0f / 3.0f;  // the game behind the menu keeps a third of its light

// The panel's measures in font pixels; one of them is `s` window pixels. 456 x 308 fits twice into 1280 x 720 (and a 4:3 window of 960 x
// 720), four times into 2560 x 1440 and six times into 3840 x 2160.
constexpr int kWidth = 456, kHeight = 308, kPad = 10, kRowHeight = 14, kRows = 12, kTextLine = 10, kTextLines = 4;

// the next character of UTF-8 text, 0 at its end
char32_t next_char(const std::string &text, std::size_t &at) {
    if (at >= text.size()) return 0;
    const auto byte = [&](std::size_t i) { return i < text.size() ? static_cast<unsigned char>(text[i]) : 0u; };
    const unsigned first = byte(at);
    const int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    char32_t c = more ? first & (0x3Fu >> more) : first;
    ++at;
    for (int i = 0; i < more && (byte(at) & 0xC0) == 0x80; ++i) c = c << 6 | (byte(at++) & 0x3F);
    return c;
}

const char *picture_of(char32_t c) { return c >= 32 && c <= 126 ? kFont[c - 32] : c == U'\u00D7' ? kTimes : nullptr; }

struct Glyph {
    const char *rows;
    int left, width;  // the columns with something in them
};
Glyph glyph_of(char32_t c) {
    const char *rows = picture_of(c);
    if (!rows) rows = kFont['?' - 32];
    if (c == ' ') return {rows, 0, 2};
    if (c >= '0' && c <= '9') return {rows, 0, 5};  // (figures under one another)
    int first = 5, last = -1;
    for (int row = 0; row < 8; ++row)
        for (int col = 0; col < 5; ++col)
            if (rows[row * 6 + col] == '#') first = std::min(first, col), last = std::max(last, col);
    return last < 0 ? Glyph{rows, 0, 2} : Glyph{rows, first, last - first + 1};
}

// how wide a line of text is, in font pixels (each letter has a gap of one after it, which the last one does not count)
int width_of(const std::string &text) {
    int w = 0;
    for (std::size_t at = 0; const char32_t c = next_char(text, at);) w += glyph_of(c).width + 1;
    return std::max(0, w - 1);
}

std::string cut_to(const std::string &text, int width) {
    if (width_of(text) <= width) return text;
    std::string kept;
    for (std::size_t at = 0; next_char(text, at);) {
        if (width_of(text.substr(0, at) + "...") > width) break;
        kept = text.substr(0, at);
    }
    return kept + "...";
}

std::vector<std::string> wrapped(const std::string &text, int width) {
    std::vector<std::string> out;
    std::string line;
    for (std::size_t from = 0; from < text.size();) {
        const std::size_t end = std::min(text.find(' ', from), text.size());
        const std::string word = text.substr(from, end - from);
        from = end + 1;
        if (word.empty()) continue;
        if (!line.empty() && width_of(line + " " + word) > width) out.push_back(line), line.clear();
        line += (line.empty() ? "" : " ") + word;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

// Draws in font pixels, `s` window pixels each.
struct Canvas {
    Picture &p;
    int s;
    void fill(int x, int y, int w, int h, std::uint32_t color) { pixels(x * s, y * s, w * s, h * s, color); }
    void pixels(int x, int y, int w, int h, std::uint32_t color) {
        const int x0 = std::max(0, x), y0 = std::max(0, y), x1 = std::min(p.width, x + w), y1 = std::min(p.height, y + h);
        for (int j = y0; j < y1; ++j)
            if (x0 < x1) std::fill(p.rgba.begin() + j * p.width + x0, p.rgba.begin() + j * p.width + x1, color);
    }
    void rule(int y) { pixels(kPad * s, y * s, p.width - 2 * kPad * s, std::max(1, s / 2), kFrame); }
    int text(int x, int y, const std::string &line, std::uint32_t color) {
        for (std::size_t at = 0; const char32_t c = next_char(line, at);) {
            const Glyph g = glyph_of(c);
            for (int row = 0; row < 8; ++row)
                for (int col = 0; col < g.width; ++col)
                    if (g.rows[row * 6 + g.left + col] == '#') fill(x + col, y + row, 1, 1, color);
            x += g.width + 1;
        }
        return x;
    }
    void text_right(int right, int y, const std::string &line, std::uint32_t color) { text(right - width_of(line), y, line, color); }
    void frame() {
        const int t = std::max(1, s / 2);
        pixels(0, 0, p.width, t, kFrame);
        pixels(0, p.height - t, p.width, t, kFrame);
        pixels(0, 0, t, p.height, kFrame);
        pixels(p.width - t, 0, t, p.height, kFrame);
    }
};

void start_picture(Picture &out, int window_width, int window_height, int width, int height, int s, float dim) {
    out.width = width * s;
    out.height = height * s;
    out.x = std::max(0, (window_width - out.width) / 2);
    out.y = std::max(0, (window_height - out.height) / 2);
    out.dim = dim;
    out.rgba.assign(static_cast<std::size_t>(out.width) * out.height, kPanel);
}

struct CommandRow {
    Item item;
    const char *name, *sure, *key, *about;
};
constexpr CommandRow kCommands[] = {
    {Item::resume, "Resume", "", "F1", "Back to the game."},
    {Item::save, "Quick save", "", "F5", "Saves the whole game as it is now."},
    {Item::load, "Quick load", "", "F8", "Puts the game back to the newest quick save."},
    {Item::quit, "Quit game", "Quit game? Press again", "", "Writes the memory card and ends the game."},
};
constexpr int kCommandCount = static_cast<int>(sizeof kCommands / sizeof *kCommands);

std::vector<Setting> all_settings() {
    std::vector<Setting> list;
#define SETTING(item_, tab_, name_, key_, standard_, about_) \
    {                                                        \
        Setting s;                                           \
        s.item = Item::item_;                                \
        s.tab = Tab::tab_;                                   \
        s.name = name_;                                      \
        s.key = key_;                                        \
        s.standard = standard_;                              \
        s.about = about_;                                    \
        list.push_back(s);                                   \
    }
#define CHOICE(label_, value_) list.back().choices.push_back({label_, value_});
#define HALF_CHOICE(label_, value_) list.back().half.push_back({label_, value_});
#define OTHER(label_) list.back().other = label_;
#ifdef _WIN32
#define WINDOWS_ONLY()
#else
#define WINDOWS_ONLY() list.back().offered = false;
#endif
#define GAME_SETTING() list.back().game_only = true;
#define CHEAT() list.back().cheat = true;
#include "quickmenu_table.inc"
#undef SETTING
#undef CHOICE
#undef HALF_CHOICE
#undef OTHER
#undef WINDOWS_ONLY
#undef GAME_SETTING
#undef CHEAT
    for (Setting &s : list) s.offered = s.offered && !s.choices.empty();  // (the voices' languages are the game's: the window adds them)
    return list;
}

std::string trimmed(const std::string &text) {
    const std::size_t a = text.find_first_not_of(" \t\r\n"), b = text.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : text.substr(a, b - a + 1);
}

}  // namespace

const char *tab_name(Tab tab) {
    static const char *const kNames[] = {"Gameplay", "Controls", "Display", "Graphics", "Audio", "Interface", "Accessibility", ""};
    return kNames[static_cast<int>(tab)];
}

const Choice *Setting::choice(const std::string &value) const {
    for (const Choice &c : shown())
        if (c.value == value) return &c;
    return nullptr;
}

std::string Setting::label(const std::string &value) const {
    if (const Choice *c = choice(value)) return c->label;
    std::string text = other.empty() ? "{}" : other;
    if (const std::size_t at = text.find("{}"); at != std::string::npos) text.replace(at, 2, value);
    return text;
}

std::string Setting::stepped(const std::string &value, int step, bool round) const {
    const std::vector<Choice> &list = shown();
    const int n = static_cast<int>(list.size());
    if (!n) return value;
    int at = -1;
    for (int i = 0; i < n; ++i)
        if (list[i].value == value) at = i;
    if (at < 0) {  // between two choices (or before the first): one step goes to the choice below or above it
        const int number = std::atoi(value.c_str());
        int below = -1;
        for (int i = 0; i < n; ++i)
            if (std::atoi(list[i].value.c_str()) <= number) below = i;
        at = step > 0 ? below : below + 1;
    }
    at += step;
    return list[round ? (at % n + n) % n : std::clamp(at, 0, n - 1)].value;
}

Menu::Menu() : settings_(all_settings()) {}

Setting &Menu::setting(Item item) {
    for (Setting &s : settings_)
        if (s.item == item) return s;
    return settings_.front();  // (every setting's item is in the table)
}

const Setting *Menu::find(Item item) const {
    for (const Setting &s : settings_)
        if (s.item == item) return &s;
    return nullptr;
}

void Menu::read_game_settings(const std::string &text, std::vector<std::string> &problems) {
    for (Setting &s : settings_)
        if (s.game_only) s.offered = false;
    int number = 0;
    for (std::size_t from = 0; from < text.size();) {
        const std::size_t end = std::min(text.find('\n', from), text.size());
        const std::string row = trimmed(text.substr(from, end - from));
        from = end + 1;
        ++number;
        if (row.empty() || row[0] == '#') continue;
        std::vector<std::string> parts;
        for (std::size_t at = 0; at <= row.size();) {
            const std::size_t bar = std::min(row.find('|', at), row.size());
            parts.push_back(trimmed(row.substr(at, bar - at)));
            at = bar + 1;
        }
        Setting *found = nullptr;
        for (Setting &s : settings_)
            if (s.game_only && s.key == parts[0]) found = &s;
        std::vector<Choice> choices;
        bool good = found && parts.size() >= 4 && !parts[1].empty();
        for (std::size_t i = 2; good && i < parts.size(); ++i) {
            const std::size_t eq = parts[i].find('=');
            if (eq == std::string::npos) good = false;
            else choices.push_back({trimmed(parts[i].substr(eq + 1)), trimmed(parts[i].substr(0, eq))});
            // the values are the runtime's: the game only gives them its launcher's words, in its order
            good = good && !choices.back().label.empty() && found->choice(choices.back().value) != nullptr;
        }
        if (!good || choices.size() != found->choices.size()) {
            problems.push_back("line " + std::to_string(number) + " is not understood, left out: " + row);
            continue;
        }
        found->name = parts[1];
        found->choices = choices;
        found->offered = true;
    }
}

std::vector<Tab> Menu::tabs() const {
    std::vector<Tab> list;
    for (int t = 0; t < static_cast<int>(Tab::count); ++t) {
        const Tab tab = static_cast<Tab>(t);
        // Gameplay has "Reset all options", Controls the keys
        const bool any = tab == Tab::gameplay || tab == Tab::controls ||
                         std::any_of(settings_.begin(), settings_.end(), [&](const Setting &s) { return s.offered && s.tab == tab; });
        if (any) list.push_back(tab);
    }
    return list;
}

std::vector<Menu::Line> Menu::lines() const {
    std::vector<Line> list;
    if (page_ == Page::keyboard) {
        for (int i = 0; i < static_cast<int>(values_.key_rows.size()); ++i) list.push_back({Item::key, i});
        list.push_back({Item::default_keys, 0});
        return list;
    }
    if (page_ == Page::controller) {
        for (int i = 0; i < static_cast<int>(values_.button_rows.size()); ++i) list.push_back({Item::button, i});
        return list;
    }
    if (page_ == Page::cheats) {
        for (const Setting &s : settings_)
            if (s.offered && s.cheat) list.push_back({s.item, 0});
        for (int i = 0; i < static_cast<int>(unlocks.size()); ++i) list.push_back({Item::unlock, i});
        return list;
    }
    if (tab_ == Tab::controls) list.push_back({Item::keyboard_keys, 0}), list.push_back({Item::controller_buttons, 0});
    for (const Setting &s : settings_)
        if (s.offered && s.tab == tab_ && !s.cheat) list.push_back({s.item, 0});
    if (tab_ == Tab::gameplay) {
        if (!unlocks.empty() || std::any_of(settings_.begin(), settings_.end(), [](const Setting &s) { return s.offered && s.cheat; })) list.push_back({Item::cheats, 0});
        list.push_back({Item::reset_all, 0});
    }
    return list;
}

Menu::Line Menu::selected() const {
    if (on_commands_) return {kCommands[command_].item, 0};
    const std::vector<Line> list = lines();
    return list.empty() ? Line{} : list[std::clamp(row_, 0, static_cast<int>(list.size()) - 1)];
}

void Menu::moved() {
    armed_ = Item::none;
    message_.clear();
}

void Menu::fit(int count) {
    row_ = std::clamp(row_, 0, std::max(0, count - 1));
    if (row_ < top_) top_ = row_;
    if (row_ >= top_ + kRows) top_ = row_ - kRows + 1;
    top_ = std::clamp(top_, 0, std::max(0, count - kRows));
}

void Menu::open() {
    open_ = true;
    capturing_ = false;
    moved();
}

void Menu::close() {
    open_ = false;
    capturing_ = false;
    armed_ = Item::none;
}

void Menu::say(const std::string &text, bool failed) {
    message_ = text;
    message_failed_ = failed;
}

Action Menu::move(int dx, int dy) {
    if (dy) {
        moved();
        // the command row and the rows below it are one ring
        const int n = static_cast<int>(lines().size());
        int at = (on_commands_ ? 0 : row_ + 1) + dy;
        at = (at % (n + 1) + n + 1) % (n + 1);
        on_commands_ = at == 0;
        if (!on_commands_) row_ = at - 1;
        fit(n);
        return {};
    }
    if (on_commands_) {
        moved();
        command_ = std::clamp(command_ + dx, 0, kCommandCount - 1);
        return {};
    }
    const Setting *s = find(selected().item);
    if (!s || !dx) return {};
    moved();
    const std::string &now = values_[s->item].value, next = s->stepped(now, dx, false);
    return next == now ? Action{} : Action{Does::set, s->item, next};
}

Action Menu::ok() {
    const Line line = selected();
    const bool sure = armed_ == line.item;
    moved();
    switch (line.item) {
    case Item::resume: return {Does::resume, line.item, ""};
    case Item::save: return {Does::save, line.item, ""};
    case Item::load: return {Does::load, line.item, ""};
    case Item::quit:
    case Item::reset_all:
        if (sure) return {line.item == Item::quit ? Does::quit : Does::reset_all, line.item, ""};
        armed_ = line.item;  // asks once
        return {};
    case Item::keyboard_keys:
    case Item::controller_buttons:
    case Item::cheats:
        page_ = line.item == Item::keyboard_keys ? Page::keyboard : line.item == Item::cheats ? Page::cheats : Page::controller;
        row_ = top_ = 0;
        return {};
    case Item::key: capturing_ = true; return {Does::key_edit, line.item, ""};
    case Item::default_keys: return {Does::keys_standard, line.item, ""};
    case Item::unlock:
        if (!values_.unlock_reason.empty()) return {};  // (the description says why not)
        return {Does::unlock, line.item, std::to_string(line.index)};
    default: break;
    }
    const Setting *s = find(line.item);
    if (!s) return {};
    return {Does::set, s->item, s->stepped(values_[s->item].value, 1, true)};
}

Action Menu::back() {
    const bool asked = armed_ != Item::none;
    moved();
    if (asked) return {};
    if (page_ == Page::main) return {Does::resume, Item::none, ""};
    on_commands_ = false;
    const Item opened = page_ == Page::keyboard ? Item::keyboard_keys : page_ == Page::cheats ? Item::cheats : Item::controller_buttons;
    page_ = Page::main;
    row_ = top_ = 0;
    const std::vector<Line> list = lines();
    for (int i = 0; i < static_cast<int>(list.size()); ++i)
        if (list[i].item == opened) row_ = i;  // the row that opened it
    fit(static_cast<int>(list.size()));
    return {};
}

Action Menu::standard() {
    const Line line = selected();
    moved();
    if (line.item == Item::key) return {Does::key_standard, line.item, ""};
    const Setting *s = find(line.item);
    if (!s || values_[s->item].value == s->standard) return {};
    return {Does::set, s->item, s->standard};
}

void Menu::tab(int step) {
    if (page_ != Page::main) return;
    moved();
    const std::vector<Tab> list = tabs();
    const int n = static_cast<int>(list.size()), at = static_cast<int>(std::find(list.begin(), list.end(), tab_) - list.begin());
    tab_ = list[((at + step) % n + n) % n];
    row_ = top_ = 0;
}

const Menu::Hit *Menu::hit(int x, int y) const {
    for (const Hit &h : hits_)
        if (x >= h.x0 && x < h.x1 && y >= h.y0 && y < h.y1) return &h;
    return nullptr;
}

bool Menu::point(int x, int y) {
    const Hit *h = capturing_ ? nullptr : hit(x, y);
    if (!h || h->what == Hit::What::tab) return false;
    const bool command = h->what == Hit::What::command;
    if (command == on_commands_ && h->index == (command ? command_ : row_)) return true;
    moved();
    on_commands_ = command;
    (command ? command_ : row_) = h->index;
    return true;
}

Action Menu::click(int x, int y) {
    const Hit *h = hit(x, y);
    if (h && h->what == Hit::What::tab) {
        const std::vector<Tab> list = tabs();
        moved();
        tab_ = list[std::clamp(h->index, 0, static_cast<int>(list.size()) - 1)];
        on_commands_ = false;
        row_ = top_ = 0;
        return {};
    }
    return point(x, y) ? ok() : Action{};
}

Action Menu::wheel(int x, int y, int step) {
    const Hit *h = hit(x, y);
    if (!h || h->what != Hit::What::tab) return move(0, step);
    tab(step);
    return {};
}

std::string Menu::description(const Line &line) const {
    for (const CommandRow &c : kCommands)
        if (c.item == line.item) return c.about;
    switch (line.item) {
    case Item::keyboard_keys: return "Which key or mouse button works which button of the game's controller.";
    case Item::controller_buttons: return "Which button of your controller works which button of the game's own.";
    case Item::cheats: return "What makes the game easier, and what it unlocks for its secret button codes.";
    case Item::unlock: return line.index < static_cast<int>(unlocks.size()) ? unlocks[line.index].about : std::string();
    case Item::reset_all: return "Every setting in this menu back to its default. The keys stay as they are.";
    case Item::key: return "OK, then press the new key or mouse button. Del puts back this button's default keys.";
    case Item::default_keys: return "Every button of this page back to its default keys.";
    case Item::button: return "Your controller works as the console's own, button for button in the same places. This cannot be changed here.";
    default: break;
    }
    const Setting *s = find(line.item);
    if (!s) return "";
    const State &now = values_[s->item];
    std::string text = s->about;
    if (!now.note.empty()) text += " " + now.note;
    if (!s->standard.empty()) text += " Default: " + s->label(s->standard) + ".";
    return text;
}

void Menu::draw(int window_width, int window_height, const Values &values, Picture &out) {
    values_ = values;
    hits_.clear();
    const std::vector<Tab> all = tabs();
    if (std::find(all.begin(), all.end(), tab_) == all.end()) tab_ = all.front();
    const std::vector<Line> list = lines();
    fit(static_cast<int>(list.size()));

    const int s = std::clamp(std::min(window_height * 97 / 100 / kHeight, window_width / kWidth), 1, 12);
    start_picture(out, window_width, window_height, kWidth, kHeight, s, kBehind);
    Canvas c{out, s};
    c.frame();
    const int inner = kWidth - 2 * kPad;
    const auto target = [&](Hit::What what, int index, int x, int y, int w, int h) {
        hits_.push_back({out.x + x * s, out.y + y * s, out.x + (x + w) * s, out.y + (y + h) * s, what, index});
    };

    // the command row
    int y = kPad;
    int x = kPad;
    for (int i = 0; i < kCommandCount; ++i) {
        const CommandRow &row = kCommands[i];
        const bool lit = on_commands_ && i == command_, warning = row.sure[0] != 0;
        const std::string name = armed_ == row.item ? row.sure : row.name;
        const int width = width_of(name) + (row.key[0] ? 6 + width_of(row.key) : 0) + 12;
        if (lit) c.fill(x, y, width, kRowHeight, warning ? kWarningBar : kBar);
        const int after = c.text(x + 6, y + 3, name, lit ? (warning ? kWarningBarText : kBarText) : warning ? kWarning : kText);
        c.text(after + 5, y + 3, row.key, lit ? (warning ? kWarningBarDim : kBarDim) : kDim);
        target(Hit::What::command, i, x, y, width, kRowHeight);
        x += width + 8;
    }
    y += kRowHeight + 6;

    // the tabs, or where the page is
    if (page_ == Page::main) {
        x = kPad;
        for (int i = 0; i < static_cast<int>(all.size()); ++i) {
            const std::string name = tab_name(all[i]);
            const int width = width_of(name) + 12;
            const bool lit = all[i] == tab_;
            c.text(x + 6, y + 2, name, lit ? kTitle : kDim);
            if (lit) c.fill(x, y + 13, width, 2, kTitle);
            target(Hit::What::tab, i, x, y, width, 15);
            x += width + 4;
        }
    } else {
        const std::string where = page_ == Page::cheats ? "Cheats" : page_ == Page::keyboard ? "Keyboard keys" : "Controller buttons";
        c.text(kPad + 6, y + 2, std::string(tab_name(tab_)) + " > " + where, kTitle);
    }
    y += 15;
    c.rule(y);
    y += 5;

    // the rows
    const int rows_y = y;
    for (int i = top_; i < std::min(static_cast<int>(list.size()), top_ + kRows); ++i, y += kRowHeight) {
        const Line &line = list[i];
        const bool lit = !on_commands_ && i == row_, armed = lit && armed_ == line.item;
        std::string name, value;
        bool dim = false, changed = false, warning = false;
        const Setting *setting = find(line.item);
        switch (line.item) {
        case Item::keyboard_keys: name = "Keyboard keys", value = ">"; break;
        case Item::controller_buttons: name = "Controller buttons", value = ">"; break;
        case Item::cheats:
            name = "Cheats", value = ">";
            for (const Setting &cheat : settings_) changed = changed || (cheat.offered && cheat.cheat && values[cheat.item].value != cheat.standard);
            break;
        case Item::unlock: {
            const bool done = line.index < static_cast<int>(values.unlocked.size()) && values.unlocked[line.index];
            name = "Unlock " + unlocks[line.index].name;
            value = done ? "Unlocked" : "";
            dim = !values.unlock_reason.empty();
            break;
        }
        case Item::reset_all: name = armed ? "Reset all options? Press again" : "Reset all options", warning = true; break;
        case Item::default_keys: name = "Put back the default keys"; break;
        case Item::key:
        case Item::button: {
            const Values::Row &row = (line.item == Item::key ? values.key_rows : values.button_rows)[line.index];
            name = row.label;
            value = row.keys;
            changed = row.changed;
            if (lit && capturing_) value = "Press a key or mouse button (Esc: cancel)";
            break;
        }
        default:
            if (!setting) break;
            name = setting->name;
            value = setting->label(values[line.item].value);
            changed = values[line.item].value != setting->standard;
            dim = !values[line.item].reason.empty();
            break;
        }
        if (lit) {
            c.fill(kPad, y, inner, kRowHeight, warning ? kWarningBar : kBar);
            if (setting) value = "< " + value + " >";
        }
        const std::uint32_t color = lit ? (warning ? kWarningBarText : dim ? kBarDim : kBarText) : warning ? kWarning : dim ? kDim : kText;
        if (changed) c.fill(kPad + 3, y + 6, 2, 2, lit ? kBarText : kTitle);
        const int after = c.text(kPad + 10, y + 3, name, color);
        c.text_right(kPad + inner - 8, y + 3, cut_to(value, kPad + inner - 8 - after - 10), color);
        target(Hit::What::row, i, kPad, y, inner, kRowHeight);
    }
    // more above or below: a mark at the right edge
    const auto arrow = [&](int top, bool up) {
        for (int i = 0; i < 3; ++i) c.fill(kWidth - kPad + 5 - i, top + (up ? i : 2 - i), 2 * i + 1, 1, kTitle);
    };
    if (top_ > 0) arrow(rows_y + 1, true);
    if (top_ + kRows < static_cast<int>(list.size())) arrow(rows_y + kRows * kRowHeight - 4, false);
    y = rows_y + kRows * kRowHeight + 4;
    c.rule(y);
    y += 6;

    // what the selection does, or a message
    const Line line = selected();
    const State &now = values[line.item];
    std::vector<std::string> text = wrapped(message_.empty() ? description(line) : message_, inner - 12);
    const std::size_t about = text.size();
    if (message_.empty())
        for (const std::string &more : wrapped(line.item == Item::unlock ? values.unlock_reason : now.reason, inner - 12)) text.push_back(more);
    for (std::size_t i = 0; i < text.size() && i < static_cast<std::size_t>(kTextLines); ++i)
        c.text(kPad + 6, y + static_cast<int>(i) * kTextLine, text[i], !message_.empty() ? (message_failed_ ? kWarning : kTitle) : i >= about ? kTitle : kText);
    y += kTextLines * kTextLine + 2;
    c.rule(y);
    y += 6;

    // the keys, on the keyboard and on the controller
    struct Key {
        std::string key, does;
    };
    const auto footer = [&](const std::vector<Key> &keys) {
        // a page is left with Back first, and the controller's page only shows what is
        const auto works = [&](const Key &k) {
            return page_ == Page::main || (k.does != "tabs" && (page_ != Page::controller || (k.does != "OK" && k.does != "default")));
        };
        int used = 0;
        for (const Key &k : keys)
            if (works(k)) used += width_of(k.key) + 4 + width_of(k.does);
        const int gap = std::clamp((inner - 12 - used) / std::max(1, static_cast<int>(keys.size()) - 1), 5, 14);
        int at = kPad + 6;
        for (const Key &k : keys) {
            if (!works(k)) continue;
            at = c.text(at, y, k.key, kText) + 3;
            at = c.text(at, y, k.does, kDim) - 1 + gap;
        }
        y += 11;
    };
    const bool xbox = values.pad_family == 3, nintendo = values.pad_family == 4;
    const char *const change = page_ == Page::main || page_ == Page::cheats ? "move, change" : "move";
    footer({{"Arrows", change}, {"Enter", "OK"}, {"Q E", "tabs"}, {"Del", "default"}, {"Backspace", "back"}, {"F1", "close"}});
    footer({{"D-pad", change},
            {xbox ? "A" : nintendo ? "B" : "Cross", "OK"},
            {xbox ? "LB RB" : nintendo ? "L R" : "L1 R1", "tabs"},
            {xbox ? "X" : nintendo ? "Y" : "Square", "default"},
            {xbox ? "B" : nintendo ? "A" : "Circle", "back"},
            {nintendo ? "Home" : "Guide", "close"}});
}

void Menu::draw_note(int window_width, int window_height, const std::string &text, bool failed, Picture &out) {
    const int s = std::clamp(std::min(window_height * 97 / 100 / kHeight, window_width / kWidth), 1, 12);
    const std::string line = cut_to(text, std::max(40, window_width * 9 / 10 / s - 12));
    start_picture(out, window_width, window_height, width_of(line) + 12, 18, s, 0.0f);
    out.y = std::max(0, window_height / 20);
    Canvas c{out, s};
    c.frame();
    c.text(6, 5, line, failed ? kWarning : kTitle);
}

bool Menu::can_draw(const std::string &text) {
    for (std::size_t at = 0; const char32_t c = next_char(text, at);)
        if (!picture_of(c)) return false;
    return true;
}

}  // namespace quickmenu
