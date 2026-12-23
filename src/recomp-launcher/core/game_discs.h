#pragma once
// A game's discs as its profile lists them (game::commands::discs, in the generated game_commands.h), for a game that
// reads them while it runs (its console keeps no disc in the build: kept_disc is empty). Both launchers include this
// after game_commands.h; nothing in core/ includes it, so the core tests build without a game.
//
// launcher.ini keeps the image the player chose and those added by hand (core::disc::chosen_discs); the others are
// found beside the chosen one (core::disc::place). Each found disc is given to setup and to the game by its own
// arguments, or in a variable (core::disc::given).
#include "disc.h"
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace game_discs {
namespace fs = std::filesystem;

inline constexpr bool in_play = game::commands::kept_disc.empty();
inline constexpr bool several = std::size(game::commands::discs) > 1;

inline std::vector<std::string> split(std::string_view text) {
    std::vector<std::string> out;
    while (!text.empty()) {
        auto bar = text.find('|');
        out.emplace_back(text.substr(0, bar));
        if (bar == std::string_view::npos) break;
        text.remove_prefix(bar + 1);
    }
    return out;
}
// launcher.ini's names for discs in an earlier launcher (read, then written as other_disc=).
inline std::vector<std::string> legacy_keys() {
    std::vector<std::string> out;
    for (const auto& d : game::commands::discs)
        for (auto& key : split(d.legacy)) out.push_back(key);
    return out;
}
inline std::vector<core::disc::Want> wants() {
    std::vector<core::disc::Want> out;
    for (const auto& d : game::commands::discs) out.push_back({std::string(d.name), split(d.products), d.number});
    return out;
}
inline std::vector<core::disc::DiscItems> items() {
    std::vector<core::disc::DiscItems> out;
    for (const auto& d : game::commands::discs) out.push_back({d.setup, d.play, d.env});
    return out;
}
// The images looked at beside the chosen disc for the others (other_disc_formats: those the game reads for them).
inline std::vector<std::string> formats() {
    return {game::commands::other_disc_formats.begin(), game::commands::other_disc_formats.end()};
}
inline std::string text_of(const fs::path& p) {
    auto u = p.u8string();
    return {reinterpret_cast<const char*>(u.data()), u.size()};
}

inline core::disc::Chosen kept(std::string_view launcher_ini) { return core::disc::chosen_discs(launcher_ini, legacy_keys()); }
inline std::string keep(std::string_view launcher_ini, const core::disc::Chosen& discs, bool crlf) {
    return core::disc::with_chosen(launcher_ini, discs, legacy_keys(), crlf);
}
inline bool there(const fs::path& image) {
    std::error_code ec;
    return !image.empty() && fs::is_regular_file(image, ec);
}
inline std::vector<core::disc::Placed> placed(const core::disc::Chosen& discs) {
    if (!there(discs.chosen)) return {};
    return core::disc::place(discs.chosen, wants(), discs.by_hand, formats());
}
// A game whose chosen disc is the one in the drive as it starts (chosen_in_drive): that disc trades places with the
// first disc for what they are given as. The Build page's list and the status line keep where each was found.
inline std::vector<core::disc::Placed> in_drive(std::vector<core::disc::Placed> found, const fs::path& chosen) {
    if (!game::commands::chosen_in_drive) return found;
    const std::string first(game::commands::discs[0].name);
    core::disc::Placed *own = nullptr, *at_first = nullptr;
    for (auto& p : found) {
        if (p.image == chosen && !own) own = &p;
        if (p.name == first) at_first = &p;
    }
    if (!own || own == at_first) return found;
    if (at_first) std::swap(own->image, at_first->image), std::swap(own->by_hand, at_first->by_hand);
    else own->name = first;
    return found;
}
// What each disc is given as, for a setup from `chosen` (setup_path: how setup is given a path) and for the game
// (play_path); the discs added by hand go with it.
inline core::disc::Given given(core::disc::Chosen discs, const fs::path& chosen, const core::disc::PathText& setup_path,
                               const core::disc::PathText& play_path) {
    discs.chosen = chosen;
    auto out = core::disc::given(in_drive(placed(discs), chosen), wants(), items(), chosen, setup_path, play_path);
    // (an earlier launcher's variables for the discs are cleared, so the game is given only these: env_legacy)
    for (const auto& d : game::commands::discs)
        for (auto& name : split(d.env_legacy))
            if (!name.empty()) out.environment.try_emplace(name);
    return out;
}
// The status line's note: the profile's words for the disc chosen, then for the first disc the game takes that was not
// found.
inline std::string note(const core::disc::Chosen& discs) {
    if (!in_play || !several || !there(discs.chosen)) return {};
    auto found = placed(discs);
    std::string out;
    for (const auto& d : game::commands::discs)
        for (const auto& p : found)
            if (p.name == d.name && p.image == discs.chosen && out.empty()) out = std::string(d.chosen);
    for (const auto& d : game::commands::discs) {
        bool here = false;
        for (const auto& p : found) here = here || p.name == d.name;
        if (!here && !d.missing.empty()) return out + (out.empty() ? "" : " ") + std::string(d.missing);
    }
    return out;
}
// The Build page's list: each disc, and where it was found (the one chosen, one added by hand, one beside it) or not.
// Each disc's line in three parts: its label, the file found for it (or what was not), where it was found.
struct Entry {
    std::string head, name, tail;
};
inline std::vector<Entry> entries(const core::disc::Chosen& discs) {
    auto found = placed(discs);
    std::vector<Entry> out;
    for (const auto& d : game::commands::discs) {
        Entry e{std::string(d.label) + ":  ", "", ""};
        const core::disc::Placed* at = nullptr;
        for (const auto& p : found)
            if (p.name == d.name) at = &p;
        if (at) {
            e.name = text_of(at->image.filename());
            e.tail = at->image == discs.chosen ? "" : at->by_hand ? "  (added)" : "  (beside it)";
        } else
            e.head += there(discs.chosen) ? "not found" : "none chosen";
        out.push_back(std::move(e));
    }
    return out;
}
// One line for each disc, no wider than `width` by the window's `measure` (a long file name shortened in its middle).
inline std::vector<std::string> listing(const std::vector<Entry>& list, const core::disc::Measure& measure = {}, float width = 0) {
    std::vector<std::string> lines;
    for (const auto& e : list) lines.push_back(core::disc::fitted(e.head, e.name, e.tail, measure, width));
    return lines;
}
inline std::vector<std::string> listing(const core::disc::Chosen& discs, const core::disc::Measure& measure = {}, float width = 0) {
    return listing(entries(discs), measure, width);
}
// A disc chosen by hand: whether it takes a place no other disc had (then it is worth keeping).
inline bool adds(const core::disc::Chosen& discs, const fs::path& image) {
    auto before = placed(discs);
    auto more = discs;
    more.by_hand.push_back(image);
    for (const auto& p : placed(more))
        if (p.image == image && p.by_hand) {
            bool had = false;
            for (const auto& b : before) had = had || b.name == p.name;
            return !had;
        }
    return false;
}
}  // namespace game_discs
