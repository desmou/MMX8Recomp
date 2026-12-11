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
bool film_playing();
// In widescreen the 2D the game draws over its 3D (status bars, text, menus, portraits) keeps its own shape in the middle 4:3 of the
// picture (runtime/src/gs/gs.cpp, wide2d), and a picture with no 3D at all (the title, a menu screen) is shown 4:3 like a film.
// set_flat_picture is fed by the drawing side once a frame.
void set_flat_picture(bool on);
bool picture_wide();
float picture_aspect();  // 16/9 or 4/3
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
