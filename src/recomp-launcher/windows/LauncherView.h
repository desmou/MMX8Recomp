#pragma once
#include <windows.h>
#include <string_view>

namespace launcher_view {
// The sidebar's pages in order: Home, the settings tabs every recomp shares (a tab with nothing on it for a game is
// left out), then Build & updates; then Cheats, which a button on Gameplay opens. Each page's command is Home + its place.
enum class Page { Home, Gameplay, Controls, Display, Graphics, Audio, Interface, Accessibility, Build, Cheats, All };
enum Command { Home = 210, Gameplay, Controls, Display, Graphics, Audio, Interface, Accessibility, Build, Cheats };
// The Controls page draws two device cards from y 132 to here; its settings start below them.
inline constexpr int device_cards_bottom = 236;
// Where the top of the Controls page ends: below the device cards, or below a game's table of its console's buttons.
int controls_bottom();

RECT initial_bounds(DWORD style);
void enable_dpi();
int window_dpi(HWND window);
void initialize(HWND window);
void destroy();
void layout();
void change_page(Page page);
Page current_page();
void set_install_state(bool installed, bool current, bool standalone, bool portable);
void theme_changed();

HWND button(Page page, const wchar_t* title, int id, int x, int y, int w, int h);
HWND label(Page page, const wchar_t* title, int x, int y, int w, int h);
// How wide a label's text (UTF-8) is, in the page's units.
float text_width(std::string_view text);
HWND field(Page page, const wchar_t* title, int id, int y);
// The same at any place and width, its name above it (a tab whose settings go across).
HWND field_at(Page page, const wchar_t* title, int id, int x, int y, int w);
HWND checkbox(Page page, const wchar_t* title, int id, int x, int y, int w);
void paint(HDC supplied = nullptr);
bool draw_item(const DRAWITEMSTRUCT& item);
LRESULT colors(HDC dc, HWND control);
} // namespace launcher_view
