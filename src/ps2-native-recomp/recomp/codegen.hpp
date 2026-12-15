#pragma once

#include "analysis.hpp"
#include "elf.hpp"
#include "snr2.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace recomp {

// An instruction the game's patch file (PCSX2 .pnach) switches at run time: the translation holds both versions, and the one
// that runs depends on a 16-bit game variable (see scripts/pnach.py, "toggle"). `word` is the version used while the
// variable at `cond_addr` equals `value`; the other version is the instruction in the ELF. A `cond_addr` of kToggleWidescreen
// switches on the player's picture shape instead (ps2::widescreen_on(): a 16:9 patch that can be turned on and off while playing),
// one of kToggleMotionBlurOff on the player's motion blur setting (ps2::motion_blur_off(): `word` runs while it is off), and one of
// kToggleAlways is not switched at all: only `word` is translated (a patch to the game's code that is always wanted). One of
// kToggleWidescreenScale keeps the instruction (`word` is the ELF's own, an mtc1 or lwc1) and multiplies the float it puts in its
// register by the picture shape's narrowing, 4:3 over the shape (ps2::widescreen_scale: 3/4 in 16:9, less in ultrawide, 1 in 4:3):
// a game's horizontal projection factor, so that its 3D can fill any shape and not only 16:9. kToggleWidescreenWiden is the same but
// divides by that narrowing (ps2::widescreen_widen: 4/3 in 16:9): a screen width the game culls by, so that the culling widens with
// the picture. kToggleLookAt keeps the instruction (`word` is the ELF's own) and after it lets the player's free camera (the right stick,
// ps2::look_at) move a look-at camera of the game's: `value` names the registers that hold the addresses of its eye and of the point it
// looks at (eye | target << 8), four floats each, and `values` may hold how far below the target the eye may go (none: no floor).
// kToggleLookAtEnd keeps the instruction and after it puts the eye back (ps2::look_at_end): the game's own camera is only moved while
// the game builds its view from it. The other look kinds keep the instruction too and tell the free camera about the game, after it:
// kToggleLookPlay that register `value` holds the game's mode, and the free camera works only in the modes `values` lists (the player in
// control, not in the game's own scenes, ps2::look_play); kToggleLookHide that register `value` is a test of the game's own camera stick
// (or a key mask for it), made 0 while the free camera works (ps2::look_hide), so the two do not turn the view at once; kToggleLookKey
// that register `value` holds the game's held buttons, whose bit `values[0]` (its R3) is cleared while R3 is the free camera's: pressed
// while it is turned, to put it back (ps2::look_key); kToggleLookYaw that
// float register `value` holds the yaw the game moves the player by (radians, atan2 of x and z of where the camera looks), which gets
// the free camera's turn (ps2::look_yaw), so the controls follow the turned view; kToggleLookStick that register `value` is not 0 when
// the game turns its camera with the left stick (sticks swapped), so the free camera reads that stick (ps2::look_stick).
inline constexpr std::uint32_t kToggleWidescreen = 0xFFFFFFFFu;
inline constexpr std::uint32_t kToggleMotionBlurOff = 0xFFFFFFFEu;
inline constexpr std::uint32_t kToggleAlways = 0xFFFFFFFDu;
inline constexpr std::uint32_t kToggleWidescreenScale = 0xFFFFFFFCu;
inline constexpr std::uint32_t kToggleWidescreenWiden = 0xFFFFFFFBu;
inline constexpr std::uint32_t kToggleLookAt = 0xFFFFFFFAu;
inline constexpr std::uint32_t kToggleLookAtEnd = 0xFFFFFFF9u;
inline constexpr std::uint32_t kToggleLookPlay = 0xFFFFFFF8u;
inline constexpr std::uint32_t kToggleLookHide = 0xFFFFFFF7u;
inline constexpr std::uint32_t kToggleLookKey = 0xFFFFFFF6u;
inline constexpr std::uint32_t kToggleLookYaw = 0xFFFFFFF5u;
inline constexpr std::uint32_t kToggleLookStick = 0xFFFFFFF4u;
struct Toggle {
    std::uint32_t word{};
    std::uint32_t cond_addr{};
    std::uint16_t value{};
    std::vector<std::uint32_t> values{};  // kToggleLookPlay: the modes; kToggleLookAt: how far below the target the eye may go; kToggleLookKey: R3's bit
};

struct CodegenOptions {
    std::string output;
    std::uint32_t unit_bits = 14;
    std::set<std::uint32_t> probes;
    std::map<std::uint32_t, Toggle> toggles;
    // Not 0: the translation becomes a loadable library of the runner (runtime/src/ee_live.cpp) and table.cpp exports its
    // ps2_ee_live_stamp() and ps2_ee_live_init() instead of register_generated_code().
    std::uint64_t live_stamp = 0;
    bool quiet = false;  // no line on stdout
};

struct Translation {
    const Image *image{};
    Program *program{};
    const Links *links{};
    std::string prefix;
    bool relocatable{};
    std::string name;
    std::uint32_t size{};
    std::vector<std::pair<std::uint32_t, std::uint32_t>> checks;
    // A translation of a code window the game itself rewrites. It is emitted
    // into the module table like a relocatable module's, but its addresses are
    // absolute: every image of that window is precompiled for the one base it
    // occupies.
    bool fixed_module{};
    std::uint32_t fixed_base{};
    // Live libraries only: checks of the entries that only a guess made (Program::weak). They do not decide whether the module is in
    // place; the runner looks at the ones of an entry when that entry is called, and a changed one only takes that entry out. Groups of
    // {entry offset, n, n * {offset, word}} (runtime/src/dispatch.cpp, ps2_ee_live_soft).
    std::vector<std::uint32_t> soft;
};

void generate(const std::vector<Translation> &translations, const CodegenOptions &options);

}
