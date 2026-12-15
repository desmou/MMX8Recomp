#pragma once

#include "cpu.hpp"
#include "fpu.hpp"
#include "memory.hpp"
#include "mmi.hpp"
#include "vu.hpp"

#include <cstdint>

namespace ps2 {

using UnitFn = void (*)(Cpu &, std::uint32_t entry, std::uint32_t depth);

// The picture shape the player chose, for instructions a patch switches with it (recomp/codegen.hpp, kToggleWidescreen): true
// for 16:9. It can change while the game runs (the quick menu).
bool widescreen_on();
// The player's motion blur setting, for instructions a patch switches with it (kToggleMotionBlurOff): true while it is off.
bool motion_blur_off();
// A float the game loads for its horizontal projection (kToggleWidescreenScale), as bits: multiplied by 4:3 over the picture shape
// wanted now (3/4 in 16:9, 1 in 4:3). The shape shown follows the last one given out (video.hpp, picture_aspect).
std::uint32_t widescreen_scale(std::uint32_t bits);
// A width the game culls its 3D by (kToggleWidescreenWiden), as bits: divided by the narrowing widescreen_scale last gave out, so that
// what is culled widens with the picture (4/3 in 16:9).
std::uint32_t widescreen_widen(std::uint32_t bits);
// The free camera on a look-at camera of the game's (recomp/codegen.hpp, kToggleLookAt): `eye` and `target` are the addresses of its eye
// and of the point it looks at, four floats each. While the player has turned it with the right stick, the eye is moved around the target
// until look_at_end() puts it back; `below` (not 0) keeps the eye no lower than that far below the target, above the floor.
void look_at(std::uint32_t eye, std::uint32_t target, std::uint32_t below);
void look_at_end();
// What the game tells the free camera (kToggleLookPlay and the rest): whether the player is in control this frame (look_play: it works
// only then); whether the game's own use of the camera stick is hidden now (look_hide: while the free camera works) and R3 (look_key: from
// a press while it is turned, which puts it back, until a little after R3 is let go); the yaw the game moves the player by, as bits, with the free camera's turn added (look_yaw); and
// whether the game turns its camera with the left stick (look_stick: the free camera then reads that one).
void look_play(bool play);
bool look_hide();
bool look_key();
std::uint32_t look_yaw(std::uint32_t bits);
void look_stick(bool left);

#ifdef __OPTIMIZE__
inline constexpr std::uint32_t kMaxDepth = 192;
#else
// Unoptimized (-O0) ee-live quick builds do not reuse stack slots across blocks,
// so large units can use tens of KiB per frame; cap call depth to avoid stack overflow.
inline constexpr std::uint32_t kMaxDepth = 16;
#endif

struct UnitInfo {
    std::uint32_t base;
    std::uint32_t size;
    UnitFn function;
    const std::uint16_t *entries;
};

struct ModuleInfo {
    const char *name;
    // Zero for relocatable modules, which are found in memory by their header.
    // A fixed base is a code window the game itself rewrites: the module is a
    // precompiled image of one content that can occupy it, and the checks say
    // whether it is the one in place now.
    std::uint32_t fixed_base;
    std::uint32_t size;
    const std::uint32_t *checks;
    std::uint32_t check_count;
    const UnitInfo *units;
    std::uint32_t count;
};

void register_units(const UnitInfo *units, std::uint32_t count);
void register_modules(const ModuleInfo *modules, std::uint32_t count);
// More modules while the game runs (runtime/src/ee_live.cpp): the table stays valid for as long as the game runs.
void add_modules(const ModuleInfo *modules, std::uint32_t count);
// True when some module of a code window is in place (its checked words are what the memory holds now) where pc is.
bool window_module_in_place(std::uint32_t pc);

void dispatch(Cpu &c, std::uint32_t entry, std::uint32_t depth);
void call(Cpu &c, std::uint32_t target, std::uint32_t depth);
void bad_entry(Cpu &c, std::uint32_t unit_base);
bool preempt(Cpu &c);

void syscall(Cpu &c, std::uint32_t pc);
void breakpoint(Cpu &c, std::uint32_t pc);
void trap(Cpu &c, std::uint32_t pc);
void stop(Cpu &c, std::uint32_t pc, const char *what);
void probe(Cpu &c, std::uint32_t pc);

std::uint32_t mfc0(Cpu &c, std::uint32_t reg, std::uint32_t sel);
void mtc0(Cpu &c, std::uint32_t reg, std::uint32_t value);
void set_interrupts(Cpu &c, bool enabled);
std::uint32_t eret(Cpu &c);
bool cpcond0(Cpu &c);

std::uint32_t cfc1(Cpu &c, std::uint32_t reg);
void ctc1(Cpu &c, std::uint32_t reg, std::uint32_t value);

std::uint32_t cfc2(Cpu &c, std::uint32_t reg);
void ctc2(Cpu &c, std::uint32_t reg, std::uint32_t value);
void vcallms(Cpu &c, std::uint32_t address);
bool vu0_busy(Cpu &c);
void vu0_wait(Cpu &c);
std::uint8_t *vu0_data();

inline void set32(Reg128 &r, std::uint32_t v) { r.sd[0] = static_cast<std::int32_t>(v); }
inline void set64(Reg128 &r, std::uint64_t v) { r.d[0] = v; }

inline void fpu_compare(Cpu &c, bool condition) {
    c.fcr31 = condition ? (c.fcr31 | kFpuCondition) : (c.fcr31 & ~kFpuCondition);
}

inline std::uint32_t vu0_addr(std::uint32_t vi) { return (vi & 0xFFu) * 16u; }

inline void lqc2_vu(Cpu &c, unsigned dest, unsigned ft, std::uint32_t vi) {
    Reg128 data;
    __builtin_memcpy(&data, vu0_data() + vu0_addr(vi), 16);
    vu::apply(c.vu0, dest, ft, [&](int i) { return data.w[i]; });
}

inline void sqc2_vu(Cpu &c, unsigned dest, unsigned fs, std::uint32_t vi) {
    std::uint8_t *p = vu0_data() + vu0_addr(vi);
    for (int i = 0; i < 4; ++i)
        if (vu::lane(dest, i)) __builtin_memcpy(p + i * 4, &c.vu0.vf[fs].w[i], 4);
}

}
