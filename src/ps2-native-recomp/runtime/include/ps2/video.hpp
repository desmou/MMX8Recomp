#pragma once
#include <cstdint>

namespace ps2 {
// Display-only options, independent of emulated GS state and save states.
// bit 0: edge antialiasing.
// bit 2: sharp enlargement (cubic plus light contrast-adaptive sharpening), the other two bits are not used with it.
// bit 1: soft enlargement (a smooth blend everywhere) instead of the sharp one (hard pixels, only their borders blend).
void set_video_options(std::uint32_t options);
std::uint32_t video_options();
// The largest inner resolution: 6 times the console's (640 x 448 becomes 3840 x 2688, enough for a 4K screen in 4:3 and 16:9).
inline constexpr std::uint32_t kMaxVideoScale = 6;
void set_video_scale(std::uint32_t scale);
std::uint32_t video_scale();
// The rate to show, in pictures a second. 0 (or anything up to the game's own 60) shows the game's pictures as they come; 120, 180 and 240
// show pictures made between them as well (runtime/src/gs/framegen.hpp). PS2_FPS sets it at the start.
inline constexpr std::uint32_t kMaxVideoFps = 480;
void set_video_fps(std::uint32_t fps);
std::uint32_t video_fps();
// The shape of the shown picture. 16:9 when the player chose widescreen (g_options.widescreen), except while a film plays: a film
// is made 4:3 and is shown that shape, with black bars at the sides. set_film_playing is fed once a refresh (kernel.cpp).
void set_film_playing(bool on);
double field_rate(); // fields per second for the current video mode and movie timebase
bool film_playing();
// In widescreen the 2D the game draws over its 3D (status bars, text, menus, portraits) keeps its own shape in the middle 4:3 of the
// picture (runtime/src/gs/gs.cpp, wide2d), and a picture with no 3D at all (the title, a menu screen) is shown 4:3 like a film.
// set_flat_picture is fed by the drawing side once a frame.
void set_flat_picture(bool on);
bool picture_wide();
// 16/9 or 4/3; for a game that scales its projection by the shape (generated.hpp, widescreen_scale), the shape its 3D was last set up
// for, so that the 3D is never shown stretched: a new shape (another window size, the quick menu) is shown from the game's next
// camera set-up on.
float picture_aspect();
// While the picture is wider than 4:3 (film and 2D screens aside): how much narrower the 2D is drawn so that it keeps its shape, 4:3
// over the shape (3/4 in 16:9); and whether the game's 3D is set up wider now. 1 and false in 4:3.
float picture_narrowing();
bool picture_widened();
// The game scales its projection by the shape (it has given out widescreen_scale): it can fill an ultrawide screen.
bool ultrawide_possible();
// Motion blur off (g_options.motion_blur): a game that draws half-height fields (interlaced) has each shown as it is, not blended with
// the one before; that blend hides a game's half-line shake between fields, and blurs whatever moves.
bool motion_blur_off();
// The game shows half-height pictures (field mode, SMODE2): one picture for each half of an interlaced TV picture, 224 lines
// (NTSC) where the TV shows 448. Each step of the inner resolution then adds half as many lines (the quick menu says so).
bool half_height_picture();
// The pictures given to the screen since the start: the game's own and the ones made between them (the window's title shows their rate).
void count_picture_shown();
std::uint64_t pictures_shown();
// The on-screen frame counter (g_options.fps_counter): the times between the last `max` shown pictures, or between the last `max`
// frames of the game (its refreshes), in milliseconds, the oldest first. Returns how many there are. rate_now is how many of them
// came in the last second.
int frame_intervals(bool shown, float *ms, int max);
double rate_now(bool shown);
// How the window waits for the screen (g_options.vsync): 0 fast (no tearing, no waiting), 1 on (waits for the screen's refresh), 2 off
// (tearing allowed). Takes effect at once; called on the window's thread.
void set_vsync(int mode);
}
