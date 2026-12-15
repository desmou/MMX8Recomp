// Added for the Mega Man X8 native build; under the MIT License, as the rest of this project (LICENSE).
#pragma once

// Pictures between the game's pictures (PS2_FPS, the 'fps' line of keys.ini, the quick menu's frame rate).
//
// The game draws a new picture for every refresh of the TV, 60 a second (50 in PAL). For a screen that shows more, this makes the pictures in
// between: 120 a second is one made picture between every two of the game's, 180 two, 240 three.
//
// A made picture is not drawn again from the game's shapes: the compute programs that draw the PS2's graphics take as long for it as for a real
// one, and at a high inner resolution the graphics chip has no time left for that. It is the game's finished picture moved, each part by the way
// its shapes moved since the picture before:
//
// 1. Recording (this file, called from gs.cpp for every vertex and every shape while the drawing thread draws): the positions of the vertices
//    of every shape, in groups (one group is the vertices between two changes of the drawing state: a strip, a fan, a run of sprites).
// 2. Matching (at the end of a picture): each group is looked up in the picture before, by what it is (kind of shape, number of vertices, texture)
//    and by its texture coordinates, which stay the same for a model while its screen positions change; among several that fit, the nearest.
//    A group found again knows where each of its vertices was one picture ago.
// 3. The motion picture (gpu/framegen.inc): the shapes are drawn once more by the graphics chip's own triangle hardware, at the inner
//    resolution and with nothing but their motion and depth as colour. A shape that writes depth draws only where the game's depth buffer
//    holds its depth, so the motion of each pixel is the motion of the shape that is seen there, cut-outs included.
// 4. Moving (gpu/framegen.inc): for a picture part of the way from the last picture to the new one, each pixel takes its colour from where
//    the thing that is there at that time is in the new picture; what the new picture hides there comes from the picture before.
// 5. Showing (gpu/framegen.inc, schedule()): the made pictures and then the game's own are shown evenly over the time a picture of the game
//    stands for, timed by the clock of the game's thread. The game's own picture so comes later than without this: by that time less one
//    step, and a millisecond or two (about a hundredth of a second at 120).
//
// What is not found again (a shape that is new, one whose texture moves over it) keeps the game's own rate: it steps with the game's pictures.

#include "gs.hpp"

#include <cstdint>
#include <vector>

namespace ps2::gs::fg {

// One corner of a triangle of the motion picture: where it is in the new picture and where it was in the one before (pixels of the buffer the
// scene is drawn into), its depth as the game gave it, and what kind of shape it belongs to (kMatched, kOverlay).
struct MotionVertex {
    float x, y, px, py, z, flags;
};
inline constexpr float kMatched = 1.0f;  // found again: px, py are its place one picture ago
inline constexpr float kOverlay = 2.0f;  // drawn over everything before it without a depth test (a status bar): no look at the depth buffer
inline constexpr float kEffect = 4.0f;   // with kOverlay, a mark: something see-through in the scene (a shot, a flash); the made picture
                                         // keeps it where the new picture has it, pixel by pixel, where it changes what the scene shows

struct Run {
    std::uint32_t first, count;  // vertices
    std::uint32_t sc[4];         // scissor: x, y, width, height
    bool mark;                   // an overlay that stands still: only marks its pixels (what is under it keeps its motion, for where it is see-through)
};

// A picture's scene, ready for the motion picture.
struct Scene {
    std::uint64_t serial = 0;       // 0: none
    std::uint64_t before = 0;       // the scene its motion is measured from; 0: none (a cut, the first one)
    std::uint32_t fbp = 0, fbw = 0, fpsm = 0;  // the buffer it was drawn into (fbp in blocks, as TEX0 names it)
    std::uint32_t zbp = 0, zpsm = 0;           // its depth buffer
    bool moving = false;            // anything in it was found again somewhere else
    std::vector<MotionVertex> vertices;
    std::vector<Run> runs;
};

// What the drawing side needs at the end of a picture.
struct Boundary {
    const Scene *scene = nullptr;   // the scene drawn since the last picture (its motion picture is made now, while its depth buffer stands)
    std::uint64_t shown = 0;        // the serial of the scene the picture now shows: this one's, the one before (a game that draws into a
                                    // buffer of its own and copies it to the screen a picture later), or 0 when unknown
    std::int32_t dx = 0, dy = 0;    // where the scene's buffer lies in the picture (picture pixel = buffer pixel + this)
    bool steady = false;            // the last two scenes were drawn at the same height (XYOFFSET): a game in field mode that draws every
                                    // field at the same lines (Galerians: Ash with its steady-lines patch), whose half-height pictures can
                                    // be moved like whole ones; an interlaced game moves every second field half a line and cannot
};

extern bool g_record;               // the drawing thread records (set by set_target and the dump switch)

// The rate to show, in pictures a second: 0 or the game's own rate turns this off; 120, 180, 240 and so on make as many pictures between
// the game's as fit (for a game that draws 60 a second, one, two, three; for one that draws 30, three, five, seven). Any thread.
void set_target(int fps);
int target();
// PS2_FG_DUMP=<folder>: in a run without a window (PS2_THREADS=1), every picture, the one made for half way from the picture before and
// the motion picture are written there (a test aid, slow). PS2_FG_DUMP_AT=<first frame>,<count> writes only those.
const char *dump_dir();
bool dump_wanted(std::uint64_t frame);

// The drawing thread, from gs.cpp. `slot` is the vertex's place in the state's queue.
void add_vertex_slow(const State &s, int slot);
void add_prim_slow(std::uint32_t prim, int needed);
void rotate_slow(std::uint32_t prim);
void placed_slow(const Vertex *q, int needed);
inline void add_vertex(const State &s, int slot) {
    if (g_record) [[unlikely]] add_vertex_slow(s, slot);
}
inline void add_prim(std::uint32_t prim, int needed) {
    if (g_record) [[unlikely]] add_prim_slow(prim, needed);
}
inline void rotate(std::uint32_t prim) {
    if (g_record) [[unlikely]] rotate_slow(prim);
}
// The shape just added is drawn at `q`, not where the game put it: the 2D of a widescreen picture, made narrower or moved to an edge of the
// screen (a status bar). The recorded places follow, so the motion picture has the shape where the picture has it. Recorded where the game
// put it, a status bar moved to the edge was covered there by the scene's motion and shook with it in the made pictures.
inline void placed(const Vertex *q, int needed) {
    if (g_record) [[unlikely]] placed_slow(q, needed);
}

// The drawing thread, at the end of a picture (the kPresent message): closes the recording of the picture, matches it and says what to do.
// `fbp` (blocks), `dbx` and `dby` are what the display shows. False when nothing is recorded.
bool end_picture(std::uint32_t fbp, std::uint32_t dbx, std::uint32_t dby, std::uint32_t width, std::uint32_t height, Boundary &out);
// A reset, a loaded state: the pictures before do not belong to what comes.
void forget();

}
