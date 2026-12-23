// SPDX-License-Identifier: GPL-3.0-only
// The Linux launcher: one program that carries the game's build sources (a ZIP after it), has the game built from the
// player's own disc image on this PC (the profile's setup worker), and starts it. Nothing of the game is in it. Where it
// keeps what, the settings, the commands and the builds come from core/ and the game's profile, as for the Windows
// launcher (windows/LauncherWin.cpp), whose window it draws (LinuxView.cpp).
//
// Where it keeps its files (docs/V2.md): Data beside the program (Portable: portable.txt beside it), the XDG data folder
// for the program installed for this user (~/.local/bin/<id>), or the folder RecompLauncher names. A downloaded program
// writes nothing until the player chooses (Install, or keep it in its folder).
//
// With no arguments it opens its window. The commands, for RecompLauncher, scripts and a terminal:
//
//   --prepare-content [--game=PATH]   RecompLauncher's setup step; the worker's lines on standard output
//   --play [options]                  RecompLauncher's Play (the options: recomplauncher.json)
//   setup IMAGE [--portable] [--no-shortcut]   set the game up from a disc image, in a terminal
//   add-disc IMAGE                    add another disc of the player's to the finished build (a game with added_disc)
//   play [options]                    start the game (a setting given here is kept)
//   rebuild, verify, check, keys, folders, shortcut [--remove], help
//   --setup-disc IMAGE, or IMAGE      open the window and set the game up from the image
//   --install                         install this program for this user, with no window
//   --version                         "<build number> <version>"
//   --screenshot PREFIX [PERCENT]     draw each page into PREFIX-<page>.png, with no window
#include "LinuxBundle.h"
#include "LinuxView.h"
#include "build.h"
#include "channel.h"
#include "command.h"
#include "game_commands.h"
#include "game_discs.h"
#include "game_linux.h"
#include "game_settings.h"
#include "layout.h"
#include "linux_assets.h"
#include "move.h"
#include "settings.h"
#include "toml.h"
#include "zip.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/file.h>
#include <tuple>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#include "imgui.h"
#include "imgui_impl_sdl3.h"

namespace fs = std::filesystem;
namespace view = linux_view;
using view::Look;
using view::Page;

namespace {
const std::span<const core::Setting> table(game::settings);
const char* const app = GAME_APP;

core::Facts facts;
core::Layout layout;
fs::path source, data, user, root, region, previous, log_path, pending_disc;
bool portable, standalone, managed;
pid_t child = 0;
int child_code = -1;  // (its exit code once it has ended; -1 while it runs)
bool preparing = false, cancelled = false;
bool adding = false;  // the setup running adds another disc to the finished build (added_disc)
Uint64 cancel_time = 0;
std::streamoff log_seen = 0;
core::Progress progress;

std::string env(const char* key) {
    const char* value = std::getenv(key);
    return value ? value : "";
}
std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void write_file(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    auto temp = path;
    temp += "." + std::to_string(getpid()) + ".tmp";
    std::ofstream stream(temp, std::ios::binary | std::ios::trunc);
    stream << text;
    stream.close();
    std::error_code ec;
    if (stream) fs::rename(temp, path, ec);
    if (!stream || ec) {
        fs::remove(temp, ec);
        throw std::runtime_error("Could not write " + path.string() + ".");
    }
}

core::ReadyRule ready_rule() { return {game::commands::ready_line, game::commands::ready_prefix, game::commands::ready_files_linux}; }
bool ready(const fs::path& build) { return !build.empty() && core::ready(build, ready_rule()); }
fs::path playable() { return ready(region) ? region : fs::path{}; }

// The mod a ready build is (game::art::editions, named by its ready marker's second line), or nullptr for the disc itself.
const game::art::Edition* edition_of(const fs::path& where) {
    if (!ready(where)) return nullptr;
    const auto id = core::ready_edition(where);
    for (const auto& edition : game::art::editions)
        if (id == edition.id) return &edition;
    return nullptr;
}
// Where the game keeps keys.ini and its quick saves: the player's folder, or a mod's own folder in it.
fs::path game_data(const fs::path& build) {
    const auto edition = edition_of(build);
    return edition ? user / edition->folder : user;
}
// A mod's xdelta patch, which setup applies to the disc (only with editions).
bool is_patch(const fs::path& file) {
    if (game::art::editions.empty()) return false;
    auto extension = file.extension().string();
    for (auto& c : extension) c = char(std::tolower(static_cast<unsigned char>(c)));
    return extension == ".xdelta";
}
// The disc a patch goes on: the build of the disc itself that an installation kept, else none (the player gives it).
fs::path patch_base() {
    for (const auto& where : {region, previous})
        if (ready(where) && !edition_of(where)) return where;
    return {};
}
// The edition `build` is: where its keys.ini and quick saves are, and its memory card.
void edition(core::Context& c, const fs::path& build) {
    const auto mod = edition_of(build);
    c.values["game_data"] = (mod ? user / mod->folder : user).string();
    c.values["memory_card"] = mod ? mod->memory_card : game::art::memory_card;
}

core::Context context(bool no_audio = false) {
    core::Context c;
    for (auto [name, path] : {std::pair{"source", &source}, {"root", &root}, {"region", &region}, {"user", &user},
                              {"local", &data}, {"tools", &layout.tools}, {"installations", &layout.installations}})
        c.values[name] = path->string();
    const auto bash = bundle::on_path("bash");
    c.values["bash"] = bash.empty() ? "/bin/bash" : bash.string();
    c.values["title"] = GAME_TITLE;
    c.values["env"] = GAME_ENV;
    c.values["logs"] = layout.logs.string();
    if (!previous.empty()) {
        c.values["previous"] = previous.string();
        c.flags.insert("previous");
    }
    if (managed) c.flags.insert("managed");
    if (no_audio || env(GAME_ENV "_NO_AUDIO") == "1") c.flags.insert("no_audio");
    edition(c, region);
    return c;
}
// The variables the setup worker and the game read (the console's "environment"), set in this process for its children.
void environment(bool no_audio = false) {
    const auto c = context(no_audio);
    for (const auto& v : game::commands::environment_linux) {
        if (!v.flag.empty() && !c.flags.count(v.flag)) continue;
        const auto value = core::fill(v.value, c);
        if (v.file && !fs::is_regular_file(value)) continue;
        setenv(core::fill(v.name, c).c_str(), value.c_str(), 1);
    }
}

void find_previous(const fs::path& base) {
    std::error_code ec;
    if (base.empty() || !fs::is_directory(base, ec)) return;
    auto found = core::previous_build(base, root, game::commands::region, ready_rule());
    if (!found.empty()) previous = found;
}

void paths() {
    facts = {};
    facts.windows = false;
    facts.program = bundle::executable();
    facts.app = GAME_APP;
    facts.id = GAME_ID;
    facts.support = std::string(LAUNCHER_SUPPORT_SHA).substr(0, 16);
    facts.build = std::to_string(LAUNCHER_BUILD_NUMBER);
    facts.data_home = install::data_home();
    facts.bin_home = install::bin_home();
    facts.cache_home = install::cache_home();
    const fs::path library = env("RECOMPLAUNCHER_DATA");
    facts.managed = env("RECOMPLAUNCHER") == "1" || !library.empty();
    facts.managed_data = library;
    facts.test_data = env(GAME_ENV "_DATA");
    facts.legacy_tools = game::commands::legacy_linux_tools;
    layout = core::decide(facts);
    managed = layout.mode == core::Mode::Managed;
    standalone = layout.mode == core::Mode::Standalone;
    portable = layout.mode == core::Mode::Portable;
    source = layout.source;
    data = layout.local;
    user = layout.user;
    root = standalone ? fs::path{} : layout.installations / LAUNCHER_RUNTIME_ID;
    region = standalone ? fs::path{} : root / std::string(game::commands::region);
    previous.clear();
    if (!standalone) {
        environment();
        find_previous(layout.installations);
    }
    log_path.clear();
    if (!standalone && fs::is_regular_file(layout.logs / "setup.log")) log_path = layout.logs / "setup.log";
}

bool move_layout();
// A command given in a terminal with the program not installed: it acts on the installation for this user, whose files
// are where the Linux launcher before version 2 kept them (the XDG data folder); an earlier layout's move first.
void as_standard() {
    if (!standalone) return;
    layout.mode = core::Mode::Standard;
    layout.user = layout.local = install::data_home() / GAME_ID;
    core::derive(layout, facts);
    standalone = false;
    source = layout.source;
    data = layout.local;
    user = layout.user;
    root = layout.installations / LAUNCHER_RUNTIME_ID;
    region = root / std::string(game::commands::region);
    move_layout();
    environment();
    find_previous(layout.installations);
    if (fs::is_regular_file(layout.logs / "setup.log")) log_path = layout.logs / "setup.log";
}

// The files of an earlier layout, moved to this one before anything else (core::plan); `told` once, here on stdout and in
// the window's footer. A file in use stops it: nothing is lost and the next start goes on.
std::string moved_message;
bool move_layout() {
    if (standalone || managed) return true;
    core::PlayerFiles files;
    for (auto name : game::commands::player_files) files.names.emplace_back(name);
    const auto plan = core::plan(layout, facts, files);
    const auto journal = layout.local / "moving.journal";
    std::error_code ec;
    if (plan.steps.empty() && !fs::exists(journal, ec)) return true;
    try {
        core::run(plan, journal, layout.logs / "moved.log");
    } catch (const core::Busy& busy) {
        throw std::runtime_error("Some of " GAME_APP "'s files are in use (" + busy.path.string() +
                                 "). Close the game and any program using them, then open the launcher again.");
    }
    for (const auto& line : plan.told) moved_message += (moved_message.empty() ? "" : " ") + line;
    if (!moved_message.empty()) std::fprintf(stderr, "%s\n", moved_message.c_str());
    return true;
}

// The embedded files, unpacked once into this release's own folder (source), whole or not at all.
bool have_support() {
    if (source.empty()) return false;
    std::string digest;
    std::getline(std::ifstream(source / "unpacked.txt"), digest);
    return digest == LAUNCHER_SUPPORT_SHA && fs::is_regular_file(source / "scripts/prepare_linux.sh");
}
void unpack_support() {
    if (have_support()) return;
    fs::create_directories(source.parent_path());
    auto stage = source.parent_path() / (".unpacking-" + std::to_string(getpid()));
    std::error_code ec;
    fs::remove_all(stage, ec);
    try {
        const auto zip = bundle::carried();
        core::zip::unpack(zip, stage);
        std::ofstream(stage / "unpacked.txt") << LAUNCHER_SUPPORT_SHA << "\n";
        // A ZIP keeps no modes: the shell scripts run one another by name, as the archive before version 2 let them.
        for (const auto& entry : fs::recursive_directory_iterator(stage))
            if (entry.is_regular_file() && entry.path().extension() == ".sh")
                fs::permissions(entry.path(), fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                                fs::perm_options::add);
    } catch (const core::zip::Damaged&) {
        fs::remove_all(stage, ec);
        throw std::runtime_error("This launcher's embedded files are damaged. Download it again.");
    } catch (...) {
        fs::remove_all(stage, ec);
        throw;
    }
    if (fs::exists(source)) core::retire(source);
    fs::rename(stage, source, ec);
    if (ec) {
        fs::remove_all(stage, ec);
        if (!have_support()) throw std::runtime_error("The launcher could not write its files in " + source.parent_path().string() + ".");
    }
}

// ---- Settings: keys.ini (the game's quick menu writes the same lines) and launcher.ini ----

fs::path keys_file() { return core::fill(game::commands::keys_file, context()); }
fs::path launcher_file() { return user / "launcher.ini"; }
fs::path file_path(const game::commands::File& f) { return core::fill(f.path, context()); }
constexpr bool kept_in(core::Store store) {
    for (const auto& s : game::settings)
        if (s.store == store) return true;
    return false;
}
// The settings wait for the build when the build holds them (settings_in_build), and otherwise for an installation.
bool settings_locked() { return game::commands::settings_in_build ? !ready(region) : standalone; }
// A first start picks the resolution that fills the screen, and made pictures only on a screen that refreshes at one of
// the offered rates (core::defaults).
core::Screen screen() {
    const bool started = SDL_WasInit(SDL_INIT_VIDEO) || SDL_InitSubSystem(SDL_INIT_VIDEO);
    if (!started) return {};
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
    if (!mode) return {};
    return {mode->w, mode->h, int(mode->refresh_rate + 0.5f)};
}
core::Values plain() { return core::defaults(table, {}, game::art::picture_lines); }
core::Values automatic() { return core::defaults(table, screen(), game::art::picture_lines, game::scale_least, game::scale_most); }
core::Values parse(const std::string& keys) { return core::read(table, keys, read_file(launcher_file()), plain()); }
std::string keys_text() {
    auto text = read_file(keys_file());
    if (!text.empty()) return text;
    if (game_data(region) != user) {  // a mod's first settings are the disc's, as they are
        text = read_file(user / "keys.ini");
        if (!text.empty()) {
            write_file(keys_file(), text);
            return text;
        }
    }
    unpack_support();
    text = read_file(source / std::string(game::commands::keys_template));
    if (text.empty()) throw std::runtime_error("The launcher's files are incomplete. Open the launcher again to restore them.");
    text = core::write_keys(table, text, parse(text), automatic());
    write_file(keys_file(), text);
    return text;
}
// The game's TOML files as they are, or as a missing one starts; one the console makes (create) is written once the game
// is built, with the values picked for this screen (Automatic), as the Windows launcher does.
core::Texts file_texts() {
    core::Texts texts;
    for (const auto& f : game::commands::files) {
        auto text = read_file(file_path(f));
        texts[std::string(f.name)] = text.empty() ? std::string(f.text) : text;
    }
    return texts;
}
void make_files() {
    if (game::commands::settings_in_build && !ready(region)) return;
    std::error_code ec;
    std::optional<core::Values> values;
    for (const auto& f : game::commands::files) {
        if (!f.create || fs::exists(file_path(f), ec)) continue;
        if (!values) values = automatic();
        std::string text(f.text);
        for (size_t i = 0; i < table.size(); ++i)
            if (table[i].store == core::Store::File && table[i].file == f.name && table[i].automatic != core::Automatic::None)
                text = core::file_set(f.name, text, table[i].key, core::literal_of(table[i], values->value[i]));
        write_file(file_path(f), text);
    }
}
// Settings an earlier launcher kept in launcher.ini that the game's own file holds now (moved_from): moved there once,
// the value already in the game's file kept.
void move_settings() {
    bool any = false;
    for (const auto& s : game::settings) any = any || !s.moved_from.empty();
    if (!any || standalone) return;
    auto texts = file_texts();
    texts["launcher"] = read_file(launcher_file());
    if (texts["launcher"].empty()) return;
    // (keys.ini as it is, or as its first start makes it, when a setting goes there)
    std::string keys;
    if (core::moves_to_keys(table, texts["launcher"])) texts["keys"] = keys = keys_text();
    if (!core::move_settings(table, texts)) return;
    if (texts["keys"] != keys) write_file(keys_file(), texts["keys"]);
    for (const auto& f : game::commands::files)
        if (texts[std::string(f.name)] != read_file(file_path(f))) write_file(file_path(f), texts[std::string(f.name)]);
    write_file(launcher_file(), texts["launcher"]);
}
core::Values current_settings() {
    if (game::commands::settings_in_build && !ready(region)) return plain();
    move_settings();
    make_files();
    auto texts = file_texts();
    auto keys = read_file(keys_file());
    if (keys.empty() && game_data(region) != user) keys = read_file(user / "keys.ini");
    texts["keys"] = keys;
    texts["launcher"] = read_file(launcher_file());
    return core::read(table, texts, keys.empty() && kept_in(core::Store::Keys) ? automatic() : plain());
}
void save_files(const core::Values& wanted) {
    make_files();
    auto texts = file_texts();
    auto was = core::read(table, texts, plain());
    bool changed = false;
    for (size_t i = 0; i < table.size(); ++i)
        if (table[i].store == core::Store::File && wanted.value[i] != was.value[i]) changed = true;
    if (!changed) return;
    auto out = core::write(table, texts, was, wanted);
    for (const auto& f : game::commands::files) {
        // (a TOML file as the runtime writes it; an INI file, as the game does, line by line)
        auto text = core::ini_file(f.name) ? out[std::string(f.name)] : core::toml_normal(out[std::string(f.name)]);
        if (text != read_file(file_path(f))) write_file(file_path(f), text);
    }
}
void save_settings(const core::Values& wanted) {
    if (kept_in(core::Store::Keys) || kept_in(core::Store::Launcher)) {
        // (a console with no keys.ini keeps its launcher's own settings in launcher.ini alone)
        auto text = kept_in(core::Store::Keys) ? keys_text() : std::string();
        auto was = parse(text);
        bool keys = false, launcher = false;
        for (size_t i = 0; i < table.size(); ++i)
            if (wanted.value[i] != was.value[i] && table[i].store != core::Store::File)
                (table[i].store == core::Store::Keys ? keys : launcher) = true;
        if (keys) write_file(keys_file(), core::write_keys(table, text, was, wanted));
        if (launcher) write_file(launcher_file(), core::write_launcher(table, read_file(launcher_file()), wanted));
    }
    if (kept_in(core::Store::File)) save_files(wanted);
}
// Folders an earlier release named otherwise take their new names; then the folders the game expects are made.
void player_folders() {
    std::error_code ec;
    for (const auto& r : game::commands::renamed)
        if (!fs::exists(user / std::string(r.to), ec) && fs::is_directory(user / std::string(r.from), ec))
            fs::rename(user / std::string(r.from), user / std::string(r.to), ec);
    for (auto folder : game::commands::folders_made) fs::create_directories(user / std::string(folder));
}
// ---- Discs a game reads while it runs (game_discs.h): kept in launcher.ini, or given by RecompLauncher for a run ----

constexpr bool discs_in_play = game_discs::in_play;
constexpr bool takes_added = !game::commands::added_disc.name.empty();
// Whether the finished build has what the other disc adds (added_disc).
bool disc_added() {
    std::error_code ec;
    return takes_added && ready(region) && fs::is_regular_file(core::fill(game::commands::added_disc.file, context()), ec);
}
core::disc::Chosen run_discs;
bool run_discs_given = false;
core::disc::Chosen kept_discs() { return run_discs_given ? run_discs : game_discs::kept(read_file(launcher_file())); }
void keep_discs(const core::disc::Chosen& discs) {
    if (!discs_in_play || run_discs_given || standalone) return;
    auto text = read_file(launcher_file());
    auto now = game_discs::keep(text, discs, false);
    if (now != text) write_file(launcher_file(), now);
}
bool have_disc() { return !discs_in_play || game_discs::there(kept_discs().chosen); }
core::disc::Given discs_given(const fs::path& chosen) {
    auto whole = [](const fs::path& f) { return fs::absolute(f).string(); };
    return game_discs::given(kept_discs(), chosen, whole, whole);
}
// RecompLauncher's words for discs: --game= (or the first --disc=) the image chosen, any other --disc= or --other-disc=
// one added by hand (an empty one, an optional input not given, is passed over). The rest are left for the settings.
std::vector<std::string> take_discs(const std::vector<std::string>& args) {
    std::vector<std::string> rest;
    for (const auto& arg : args) {
        const bool game = arg.rfind("--game=", 0) == 0, disc = arg.rfind("--disc=", 0) == 0, other = arg.rfind("--other-disc=", 0) == 0;
        if (!discs_in_play || !(game || disc || other)) { rest.push_back(arg); continue; }
        run_discs_given = true;
        fs::path image = arg.substr(arg.find('=') + 1);
        if (image.empty()) continue;
        image = fs::absolute(image);
        if ((game || disc) && run_discs.chosen.empty()) run_discs.chosen = image;
        else run_discs.by_hand.push_back(image);
    }
    return rest;
}
// A setup from a disc the player chose: kept as the installation's disc first (with those added by hand).
void choose_disc(const fs::path& image) {
    if (!discs_in_play) return;
    auto discs = kept_discs();
    discs.chosen = fs::absolute(image);
    keep_discs(discs);
}

int setting_index(std::string_view name) {
    for (size_t i = 0; i < table.size(); ++i)
        if (table[i].name == name) return int(i);
    return -1;
}

// ---- Programs: the setup worker and the game ----

// `added`: another disc of the player's that adds to the build (added_disc); add_only: to the finished one in `input`.
std::vector<std::string> setup(const fs::path& input, bool reuse, bool again = false, const fs::path& patch = {},
                               const fs::path& added = {}, bool add_only = false) {
    unpack_support();
    auto c = context();
    c.values["input"] = fs::absolute(input).string();
    if (!patch.empty()) {  // a mod's patch, which setup applies to that disc
        c.values["patch"] = fs::absolute(patch).string();
        c.flags.insert("patch");
    }
    if (!added.empty()) {
        c.values["added"] = fs::absolute(added).string();
        c.flags.insert("added");
        if (add_only) c.flags.insert("add_only");
    }
    if (ready(region)) c.flags.insert("built");
    if (reuse) c.flags.insert("reuse");
    if (again) c.flags.insert("again");
    if (discs_in_play) c.lists["disc_setup"] = discs_given(input).setup;
    return core::expand(game::commands::setup_linux, c);
}
std::vector<std::string> extra_arguments() {
    // For tests: more arguments for the game, separated by spaces (--frames 600 ends a PlayStation 2 game's run by itself).
    std::vector<std::string> out;
    std::istringstream words(env(GAME_ENV "_GAME_ARGS"));
    for (std::string word; words >> word;) out.push_back(word);
    return out;
}
std::vector<std::string> game_command(bool verify, const core::Values* run = nullptr) {
    const auto selected = playable();
    if (selected.empty()) throw std::runtime_error("Set the game up from your " GAME_DISC " disc image first.");
    auto c = context(verify);
    c.values["region"] = selected.string();
    edition(c, selected);
    if (!verify) {
        fs::create_directories(game_data(selected));
        player_folders();
        if (kept_in(core::Store::Keys)) keys_text();
        make_files();
    }
    c.lists["settings"] = core::game_arguments(table, run ? *run : current_settings());
    c.lists["extra"] = extra_arguments();
    if (discs_in_play) {
        const auto chosen = kept_discs().chosen;
        if (!game_discs::there(chosen))
            throw std::runtime_error("Choose the image of your " GAME_DISC " " GAME_DISC_NOUN ": the game reads it while you play.");
        auto given = discs_given(chosen);
        for (const auto& [name, value] : given.environment) {
            if (value.empty()) unsetenv(name.c_str());
            else setenv(name.c_str(), value.c_str(), 1);
        }
        c.lists["disc_play"] = given.play;
    }
    return verify ? core::expand(game::commands::verify_linux, c) : core::expand(game::commands::play_linux, c);
}
fs::path game_folder(bool verify) {
    auto c = context();
    c.values["region"] = playable().string();
    return core::fill(verify ? game::commands::verify_folder : game::commands::play_folder, c);
}

// A terminal's Ctrl+C, a kill or the terminal closing, during a command: what the command started (a setup, the game), in
// a process group of its own that the terminal does not reach, is stopped too, and the launcher then ends.
volatile std::sig_atomic_t stop_signal = 0;
void on_stop(int sig) { stop_signal = sig; }
Uint64 stop_sent = 0;

// Starts a program with its output in a log: in a process group of its own, which a cancel ends whole; a setup ends with
// this launcher.
void start(const std::vector<std::string>& args, bool install, bool verify = false) {
    if (stop_signal) throw std::runtime_error("Stopped.");
    environment(verify);
    fs::create_directories(layout.logs);
    // One setup at a time in an installation, refused before it touches the running one's log. The worker and what it starts
    // hold the lock (the descriptor goes with them) until the last of them has ended.
    int lock = -1;
    if (install) {
        lock = open((layout.logs / "setup.lock").c_str(), O_RDWR | O_CREAT, 0644);
        if (lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) != 0) {
            close(lock);
            throw std::runtime_error("Another setup is building this installation. Wait for it to finish.");
        }
        fs::create_directories(root);  // (a build was tried for this version)
    }
    log_path = layout.logs / (install ? "setup.log" : verify ? "verify.log" : "play.log");
    const int log = open(log_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (log < 0) {
        if (lock >= 0) close(lock);
        throw std::runtime_error("Cannot write the log in " + layout.logs.string() + ".");
    }
    fs::path working = install ? source : game_folder(verify);
    if (working.empty() || !fs::is_directory(working)) working = source;
    std::vector<char*> argv;
    for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid < 0) {
        close(log);
        if (lock >= 0) close(lock);
        throw std::runtime_error(install ? "Linux could not start the setup." : "Linux could not start the game.");
    }
    if (pid == 0) {
        setpgid(0, 0);
        if (install) prctl(PR_SET_PDEATHSIG, SIGTERM);
        const int null = open("/dev/null", O_RDONLY);
        if (null >= 0) dup2(null, 0);
        dup2(log, 1);
        dup2(log, 2);
        if (chdir(working.c_str()) != 0) _exit(126);
        execv(argv[0], argv.data());
        _exit(127);
    }
    close(log);
    if (lock >= 0) close(lock);  // (the worker's copy keeps it)
    setpgid(pid, pid);
    child = pid;
    child_code = -1;
    preparing = install;
    adding = false;
    cancelled = false;
    cancel_time = 0;
    log_seen = 0;
    progress = {};
}
bool running() {
    if (!child || child_code >= 0) return false;
    if (stop_signal) {
        if (!stop_sent) {
            kill(-child, SIGTERM);
            stop_sent = SDL_GetTicks();
        } else if (SDL_GetTicks() - stop_sent > 3000) {
            kill(-child, SIGKILL);
        }
    }
    int status = 0;
    const pid_t done = waitpid(child, &status, WNOHANG);
    if (done == 0) return true;
    child_code = done < 0 ? 1 : WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    return false;
}
int finish() {
    while (running()) SDL_Delay(50);
    const int code = child_code;
    child = 0;
    child_code = -1;
    return code;
}
void stop_setup(bool now) {
    if (child && preparing && child_code < 0) kill(-child, now ? SIGKILL : SIGTERM);
}
// The setup worker prints "progress <0-1> <step>" lines between the tools' own output: read on from where the last look
// ended. (out: where the new output also goes, for a command's caller.)
void follow_log(std::FILE* out = nullptr) {
    std::ifstream stream(log_path, std::ios::binary);
    if (!stream) return;
    stream.seekg(log_seen);
    std::string more{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    log_seen += std::streamoff(more.size());
    progress.feed(more);
    if (out && !more.empty()) {
        std::fwrite(more.data(), 1, more.size(), out);
        std::fflush(out);
    }
}

// Once the game is built, an installation keeps that build and the one before it; older builds and other releases'
// unpacked files go (core::tidy). Builds of a newer launcher and RecompLauncher's are left alone.
void prune() {
    if (standalone || !ready(region)) return;
    try {
        const auto base = root.parent_path();
        const auto tidy = core::tidy(base, root, game::commands::region, ready_rule(), 0, {});
        core::clear_leftovers(base);
        for (const auto& build : tidy.builds) core::retire(build);
        std::error_code ec;
        const auto parent = source.parent_path();
        core::clear_leftovers(parent);
        for (const auto& entry : fs::directory_iterator(parent, ec))
            if (entry.path() != source && core::build_name(entry.path().filename().string()) && entry.is_directory(ec))
                core::retire(entry.path());
    } catch (...) {}
}

// What the setup worker said last, for the player: the reason it stopped, or the disc it refused.
std::string setup_failure() {
    follow_log();
    progress.finish();
    if (!progress.wrong.empty()) return "That disc image can't be used. " + progress.wrong;
    return progress.last.empty() ? "Setup stopped." : "Setup stopped. " + progress.last.substr(0, 240);
}

// ---- Commands ----

int prepare_content(const std::vector<std::string>& given) {
    fs::path image, added;
    auto args = take_discs(given);
    // (an empty one is an optional input not given)
    if (takes_added) std::erase_if(args, [&](const std::string& arg) {
        if (arg.rfind("--added-disc=", 0) != 0) return false;
        added = arg.substr(arg.find('=') + 1);
        return true;
    });
    if (discs_in_play) {
        if (args.size() != 1) throw std::runtime_error("Use --prepare-content --game=PATH.");
        image = run_discs.chosen;
    } else if (args.size() == 2 && args[1].rfind("--game=", 0) == 0) image = args[1].substr(7);
    else if (args.size() != 1) throw std::runtime_error("Use --prepare-content --game=PATH.");
    const bool add_only = image.empty() && ready(region) && !added.empty();
    if (image.empty() && ready(region) && !add_only) {
        std::puts("progress 1 Already built");
        std::fflush(stdout);
        prune();
        return 0;
    }
    const auto kept = discs_in_play ? fs::path{} : fs::is_regular_file(core::fill(game::commands::kept_disc, context())) ? region : previous;
    if (image.empty() && kept.empty())
        throw std::runtime_error("Linux setup: The disc image this installation kept is gone. Choose your " GAME_DISC " disc image again.");
    fs::path patch, base = kept;
    if (is_patch(image)) {  // a mod's patch goes on the disc's own build an installation kept
        patch = image;
        image.clear();
        base = patch_base();
        if (base.empty())
            throw std::runtime_error("Linux setup: A patch goes on your " GAME_DISC " disc (" GAME_SERIAL "), and this installation keeps no "
                                     "copy of it: set up the disc first, then select the patch.");
    }
    std::puts("progress 0.01 Preparing the launcher files");
    std::fflush(stdout);
    start(setup(image.empty() ? base : image, image.empty(), false, patch, added, add_only), true);
    while (running()) {
        SDL_Delay(200);
        follow_log(stdout);
    }
    follow_log(stdout);
    const int code = finish();
    if (!code && !ready(region)) {
        std::printf("Linux setup: The build finished without a game. The whole output is in %s\n", log_path.c_str());
        return 1;
    }
    if (!code) prune();
    return code;
}

// A setup in a terminal: the steps and the reasons on the terminal, the tools' whole output in the log.
int terminal_setup(const fs::path& input, bool reuse, bool again = false, const fs::path& patch = {}, const fs::path& added = {}) {
    std::printf("Setting up %s in %s (log: %s)\n", app, root.c_str(), (layout.logs / "setup.log").c_str());
    std::fflush(stdout);
    start(setup(input, reuse, again, patch, added, !added.empty()), true);
    std::string pending;
    auto show = [&](bool all) {
        std::ifstream stream(log_path, std::ios::binary);
        stream.seekg(log_seen);
        std::string more{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
        log_seen += std::streamoff(more.size());
        pending += more;
        size_t end;
        while ((end = pending.find('\n')) != std::string::npos || (all && !pending.empty())) {
            std::string line = pending.substr(0, end == std::string::npos ? pending.size() : end);
            pending.erase(0, end == std::string::npos ? pending.size() : end + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            progress.feed(line + "\n");
            if (line.rfind("progress ", 0) == 0) {
                if (progress.fraction >= 0) std::printf("[%3d%%] %s\n", int(progress.fraction * 100), progress.step.c_str());
            } else {
                for (const char* shown : {"Linux setup: ", "The build needs", "  - ", "  sudo ", "  (", "  clang ", "Install ", "Note: ",
                                          "Copying ", "Identified "})
                    if (line.rfind(shown, 0) == 0) {
                        std::printf("%s\n", line.c_str());
                        break;
                    }
            }
        }
        std::fflush(stdout);
    };
    while (running()) {
        SDL_Delay(200);
        show(false);
    }
    show(true);
    const int code = finish();
    if (code || !ready(region)) {
        std::fprintf(stderr, "Setup did not finish. The whole output is in %s\n", log_path.c_str());
        return code ? code : 1;
    }
    prune();
    return 0;
}

int play(const std::vector<std::string>& given, bool from_launcher) {
    const auto args = take_discs(given);
    if (discs_in_play && !game_discs::there(run_discs.chosen)) run_discs_given = false;  // (none given: launcher.ini's)
    if (!ready(region)) {
        if (previous.empty())
            throw std::runtime_error(std::string("The game is not set up yet. Run: " GAME_ID " setup /path/to/") + game::art::iso_example);
        if (discs_in_play && !have_disc())
            throw std::runtime_error("The launcher was updated: run " GAME_ID " setup with your " GAME_DISC " disc image to build this version.");
        std::printf("The launcher was updated: building the game again from the disc image your installation kept.\n");
        if (const int code = discs_in_play ? terminal_setup(kept_discs().chosen, false) : terminal_setup(previous, true)) return code;
    }
    unpack_support();
    if (kept_in(core::Store::Keys)) keys_text();
    auto was = current_settings();
    auto kept = was, run = was;
    const bool big_picture = env("RECOMPLAUNCHER_MODE") == "bigpicture";
    std::vector<std::string> words, ignored;
    // (the window as RecompLauncher's mode wants it, for this run)
    if (big_picture) words.push_back("--fullscreen");
    else if (from_launcher && game::commands::window_by_mode && setting_index("window") >= 0) words.push_back("--windowed");
    words.insert(words.end(), args.begin() + 1, args.end());
    // (the Linux launcher before version 2 also took --window for --windowed)
    for (auto& word : words)
        if (word == "--window") word = "--windowed";
    if (auto unknown = core::apply_play(table, words, kept, run, true, ignored); !unknown.empty()) {
        std::fprintf(stderr, from_launcher ? "Unsupported Play option. Review your RecompLauncher launch options.\n"
                                           : "unknown setting %s (see recomplauncher.json for the choices)\n",
                     unknown.c_str());
        return from_launcher ? 1 : 2;
    }
    for (const auto& word : ignored) std::printf("HDR is not available on Linux: %s is ignored.\n", word.c_str());
    // A File setting for this run only is written with the rest, and put back after the game unless its menu changed it.
    auto written = kept;
    std::vector<size_t> for_run;
    for (size_t i = 0; i < table.size(); ++i)
        if (table[i].store == core::Store::File && run.value[i] != kept.value[i]) {
            written.value[i] = run.value[i];
            for_run.push_back(i);
        }
    if (written != was) save_settings(written);
    std::printf("Starting %s (log: %s)\n", app, (layout.logs / "play.log").c_str());
    std::fflush(stdout);
    start(game_command(false, &run), false);
    const int code = finish();
    if (!for_run.empty()) {
        auto after = current_settings();
        bool back = false;
        for (size_t i : for_run)
            if (after.value[i] == run.value[i]) { after.value[i] = kept.value[i]; back = true; }
        if (back) save_settings(after);
    }
    return code;
}

// The game's test run (as setup's last step does): what its log must show (verify_expect), in a folder it may write in.
int verify() {
    if (!ready(region)) throw std::runtime_error("The game is not set up yet.");
    std::error_code ec;
    const fs::path scratch = game::commands::verify_scratch.empty() ? fs::path{} : fs::path(core::fill(game::commands::verify_scratch, context()));
    if (!scratch.empty()) fs::create_directories(scratch, ec);
    auto args = game_command(true);
    for (const auto& v : game::commands::verify_environment_linux) setenv(std::string(v.name).c_str(), std::string(v.value).c_str(), 1);
    start(args, false, true);
    const int code = finish();
    if (!scratch.empty()) fs::remove_all(scratch, ec);
    const auto log = read_file(log_path);
    bool shown = code == 0 || game::commands::verify_exit_ignored;
    for (auto expected : game::commands::verify_expect)
        if (log.find(expected) == std::string::npos) shown = false;
    if (shown) {
        std::printf("%s\n", std::string(game::commands::verify_passed).c_str());
        return 0;
    }
    std::fprintf(stderr, "%s (exit %d). The whole output is in %s\n", std::string(game::commands::verify_failed).c_str(), code,
                 log_path.c_str());
    return code ? code : 1;
}

void usage(std::FILE* out) {
    // (check and keys only where the game has them: a setup script that checks its tools, a keys file)
    const std::string keys_line = game::commands::keys_file.empty() ? std::string()
                                  : std::string("  " GAME_ID " keys        ") + game::art::usage_keys + "\n";
    const auto& added = game::commands::added_disc;
    const std::string added_line = !takes_added ? std::string()
                                   : "  " GAME_ID " add-disc <" + std::string(added.disc) + ".iso>\n                       "
                                     + std::string(added.label) + ", from your " + std::string(added.disc) + " disc (" + std::string(added.serial) + ")\n";
    std::fprintf(out,
                 "%s for Linux\n\n"
                 "  " GAME_ID "                      open the launcher's window\n"
                 "  " GAME_ID " setup <%s> [--portable] [--no-shortcut]\n"
                 "                       check your " GAME_DISC " disc image (" GAME_SERIAL ") and build the game from it\n"
                 "%s%s"
                 "  " GAME_ID " play %s\n"
                 "                       %s\n"
                 "  " GAME_ID " rebuild     build the game again from the disc image the installation kept\n"
                 "  " GAME_ID " verify      %s\n"
                 "%s%s"
                 "  " GAME_ID " folders     show where the game, saves and logs are\n"
                 "  " GAME_ID " shortcut    add the launcher to the applications menu (shortcut --remove takes it away)\n\n"
                 "%s",
                 app, game::art::disc_arg, game::art::usage_patch, added_line.c_str(), game::art::usage_play, game::art::usage_kept,
                 game::art::usage_verify,
                 game::commands::tool_check.empty() ? ""
                                                    : "  " GAME_ID " check       check that the build's tools and libraries are installed\n",
                 keys_line.c_str(), game::art::usage_end);
}

// The commands of a terminal and of scripts. Returns -1 for none (the window opens).
int command(std::vector<std::string> args) {
    if (args.empty()) return -1;
    const auto& name = args[0];
    if (name == "--version") {
        std::printf("%d %s\n", LAUNCHER_BUILD_NUMBER, LAUNCHER_VERSION);
        return 0;
    }
    if (name == "-h" || name == "--help" || name == "help") {
        usage(stdout);
        return 0;
    }
    if (name == "--install" && args.size() == 1) {
        if (managed) {
            std::fprintf(stderr, "RecompLauncher manages this installation and its updates.\n");
            return 2;
        }
        std::printf("%s\n", install::standard().c_str());
        return 0;
    }
    if (managed && name == "--prepare-content") return prepare_content(args);
    if (managed && name == "--play") return play(args, true);
    if (name == "--prepare-content" || name == "--play") {
        as_standard();
        return name == "--play" ? play(args, true) : prepare_content(args);
    }
    if (name == "setup" || (name == "--prepare" && (args.size() == 2 || (args.size() == 3 && is_patch(args[1]))))) {
        fs::path image, patch;
        bool make_portable = false, shortcut = name == "setup";
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--portable") make_portable = true;
            else if (args[i] == "--no-shortcut") shortcut = false;
            else if (args[i].rfind("-", 0) == 0) throw std::runtime_error("unknown option " + args[i]);
            else if (image.empty() && patch.empty() && is_patch(args[i])) patch = fs::absolute(args[i]);  // a mod's patch, then its disc
            else if (!image.empty()) throw std::runtime_error(patch.empty() ? "Give one disc image." : "Give the patch, then one disc image.");
            else image = fs::absolute(args[i]);
        }
        if (image.empty() && patch.empty()) {
            usage(stderr);
            return 2;
        }
        if (make_portable && layout.mode != core::Mode::Portable) {
            write_file(layout.program_dir / core::portable_marker, LAUNCHER_BUILD);
            paths();
            move_layout();
        }
        as_standard();
        bool reuse = false;
        if (image.empty()) {  // a patch alone goes on the disc's own build the installation kept
            image = patch_base();
            if (image.empty())
                throw std::runtime_error("A patch goes on your " GAME_DISC " disc (" GAME_SERIAL "), and this installation keeps no copy of "
                                         "it: give the disc image after the patch.");
            reuse = true;
        } else
            choose_disc(image);
        const int code = terminal_setup(image, reuse, false, patch);
        if (code) return code;
        if (shortcut && layout.mode == core::Mode::Standard) std::printf("Installed: %s\n", install::standard().c_str());
        else if (shortcut) install::shortcut(bundle::executable());
        std::printf("Ready. Start the game from the launcher, or with: %s play\n",
                    (layout.mode == core::Mode::Standard ? install::standard_program() : bundle::executable()).c_str());
        return 0;
    }
    if (name == "--screenshot" || name == "--setup-disc") return -1;
    as_standard();
    if (name == "play" || (name.rfind("--", 0) == 0 && name != "--update-game" && name != "--verify" && name != "--add-disc")) {
        if (name != "play") args.insert(args.begin(), "play");
        return play(args, false);
    }
    if ((name == "add-disc" || name == "--add-disc") && takes_added && args.size() == 2) {
        if (!ready(region)) throw std::runtime_error("Set the game up first, then add this disc.");
        const int code = terminal_setup(region, true, false, {}, fs::absolute(args[1]));
        if (!code) std::printf("%s: added.\n", std::string(game::commands::added_disc.label).c_str());
        return code;
    }
    if ((name == "rebuild" || name == "--update-game") && args.size() == 1) {
        if (name == "--update-game" && ready(region)) return 0;
        if (discs_in_play) {
            if (!ready(region) && previous.empty()) throw std::runtime_error("There is no installation to rebuild. Run setup first.");
            if (!have_disc()) throw std::runtime_error("The disc image this installation was set up from is gone. Run setup with it again.");
            return terminal_setup(kept_discs().chosen, false, name == "rebuild");
        }
        const auto target = ready(region) ? region : previous;
        if (target.empty()) throw std::runtime_error("There is no installation to rebuild. Run setup first.");
        return terminal_setup(target, true);
    }
    if ((name == "verify" || name == "--verify") && args.size() == 1) return verify();
    // (with the discs for that run, as play takes them: a game that reads its discs, where none is kept)
    if ((name == "verify" || name == "--verify") && discs_in_play && take_discs({args.begin() + 1, args.end()}).empty())
        return verify();
    if (name == "check" && args.size() == 1 && !game::commands::tool_check.empty()) {
        unpack_support();
        start({context().values["bash"], (source / "scripts/prepare_linux.sh").string(), std::string(game::commands::tool_check)}, true);
        const int code = finish();
        std::fputs(read_file(log_path).c_str(), stdout);
        return code;
    }
    if (name == "keys" && args.size() == 1 && !game::commands::keys_file.empty()) {
        keys_text();
        if (bundle::on_path("xdg-open").empty()) std::printf("%s\n", keys_file().c_str());
        else bundle::open_outside(keys_file().string());
        return 0;
    }
    if (name == "folders" && args.size() == 1) {
        std::printf("%s", core::fill(game::art::folders, context()).c_str());
        return 0;
    }
    if (name == "shortcut") {
        if (args.size() == 2 && args[1] == "--remove") {
            install::remove_shortcut();
            std::printf("Removed %s from the applications menu.\n", app);
        } else {
            const auto program = layout.mode == core::Mode::Portable ? bundle::executable() : install::standard();
            if (layout.mode == core::Mode::Portable) install::shortcut(program);
            std::printf("Added %s to the applications menu (%s).\n", app, program.c_str());
        }
        return 0;
    }
    std::fprintf(stderr, "unknown command %s\n", name.c_str());
    usage(stderr);
    return 2;
}

// ---- The window ----

SDL_Window* window;
Page page = Page::Home;
std::string message;  // (in the footer in place of what the state says, until the player does something)
bool closing = false, quit = false, asking_place = false;
fs::path place_disc;  // (the disc chosen before the player said where the launcher lives)

// A setting's list on its page: the setting (its place in game::settings), its items' values and names, the one shown.
struct Field {
    size_t setting;
    std::vector<std::string> values, labels;
    int index = 0;
};
std::vector<Field> fields;

void make_fields() {
    fields.clear();
    std::vector<size_t> order;
    for (size_t i = 0; i < table.size(); ++i)
        if (table[i].linux_too) order.push_back(i);
    std::sort(order.begin(), order.end(), [](size_t a, size_t b) {
        return std::tie(table[a].page, table[a].slot, a) < std::tie(table[b].page, table[b].slot, b);
    });
    for (size_t i : order) {
        Field f{i, {}, {}, 0};
        for (const auto& choice : table[i].choices) {
            if (choice.hidden) continue;  // (listed once a file says it)
            f.values.emplace_back(choice.value);
            f.labels.emplace_back(choice.label);
        }
        fields.push_back(std::move(f));
    }
}
// The lists show each setting's value; a number that is none of the choices is added to its list, as it is read.
void read_settings() {
    // (a downloaded launcher shows what it would pick; a game that keeps its settings in its build, its defaults)
    const auto values = standalone && !game::commands::settings_in_build ? automatic() : current_settings();
    for (auto& f : fields) {
        const auto& value = values.value[f.setting];
        auto at = std::find(f.values.begin(), f.values.end(), value);
        if (at == f.values.end()) {
            f.values.push_back(value);
            f.labels.push_back(core::label_of(table[f.setting], value));
            at = f.values.end() - 1;
        }
        f.index = int(at - f.values.begin());
    }
}
// A list changed: a launcher.ini setting is written alone; a keys.ini one with every keys.ini list, as on Windows.
void store_settings(const Field& changed) {
    auto values = current_settings();
    if (table[changed.setting].store == core::Store::Launcher) {
        values.value[changed.setting] = changed.values[changed.index];
        write_file(launcher_file(), core::write_launcher(table, read_file(launcher_file()), values));
        return;
    }
    const auto store = table[changed.setting].store;
    for (const auto& f : fields)
        if (table[f.setting].store == store) values.value[f.setting] = f.values[f.index];
    save_settings(values);
    if (store == core::Store::File) read_settings();
}

std::mutex chosen_lock;
struct Chosen {
    int purpose = 0;  // (1: a disc image; 2: an installation's folder)
    std::string path, error;
};
Chosen chosen;
constexpr int choose_disc_image = 1, choose_folder = 2, choose_added_disc = 3, choose_patch_disc = 4;
fs::path pending_patch;  // (a mod's patch waiting for the disc it goes on)

void SDLCALL file_chosen(void* purpose, const char* const* files, int) {
    std::lock_guard<std::mutex> hold(chosen_lock);
    chosen = {};
    chosen.purpose = int(reinterpret_cast<intptr_t>(purpose));
    if (!files) chosen.error = SDL_GetError();
    else if (files[0]) chosen.path = files[0];
    else chosen.purpose = 0;  // (closed with nothing chosen)
}
void choose(int purpose) {
    static const SDL_DialogFileFilter filters[] = {{GAME_SYSTEM " disc images", game::art::disc_patterns}, {"All files", "*"}};
    // (a setup also takes a mod's patch when the game has editions)
    static const SDL_DialogFileFilter setup_filters[] = {{GAME_SYSTEM " disc images", game::art::setup_patterns}, {"All files", "*"}};
    // (another disc of the game: the images the game reads for its other discs)
    static const SDL_DialogFileFilter other_filters[] = {{GAME_SYSTEM " disc images", game::art::other_disc_patterns}, {"All files", "*"}};
    const std::string home = env("HOME");
    if (purpose == choose_folder)
        SDL_ShowOpenFolderDialog(file_chosen, reinterpret_cast<void*>(intptr_t(purpose)), window, home.c_str(), false);
    else
        SDL_ShowOpenFileDialog(file_chosen, reinterpret_cast<void*>(intptr_t(purpose)), window,
                               purpose == choose_disc_image ? setup_filters : purpose == choose_added_disc ? other_filters : filters,
                               2, home.c_str(), false);
}

// The window's own launcher opens: everything is shown again for the folder it now keeps its files in.
void reopen() {
    paths();
    move_layout();
    unpack_support();
    read_settings();
}

// A setup from the window: from a disc image, or (reuse) from the image an installation kept; again builds it all over.
void begin_setup(const fs::path& input, bool reuse, bool again = false) {
    if (child) return;
    if (standalone) {
        place_disc = input;
        asking_place = true;  // (the player says where the launcher lives first)
        return;
    }
    if (ready(region) && !reuse && input.empty()) return;
    unpack_support();
    fs::path patch;
    if (!reuse && is_patch(input)) {  // a mod's patch goes on the disc's own build, else on the disc chosen next
        const auto base = patch_base();
        if (base.empty()) {
            pending_patch = input;
            message = "Now choose the image of your " GAME_DISC " disc (" GAME_SERIAL ") for the patch.";
            choose(choose_patch_disc);
            return;
        }
        patch = input;
        read_settings();
        message.clear();
        start(setup(base, true, false, patch), true);
        return;
    }
    if (discs_in_play && !input.empty()) choose_disc(input);
    read_settings();
    message.clear();
    start(setup(input, reuse && !discs_in_play, again), true);
}
// The disc a waiting patch goes on, chosen by the player.
void begin_patch_setup(const fs::path& disc) {
    if (child || pending_patch.empty()) return;
    const auto patch = pending_patch;
    pending_patch.clear();
    unpack_support();
    read_settings();
    message.clear();
    start(setup(disc, false, false, patch), true);
}
// Another disc of the game, chosen by hand: kept when it is one the game takes and was not found already.
void add_disc(const fs::path& chosen) {
    auto discs = kept_discs();
    const auto image = fs::absolute(chosen);
    if (!game_discs::adds(discs, image)) {
        message = "That image is none of the game's other discs, or one was found for its place already.";
        return;
    }
    discs.by_hand.push_back(image);
    keep_discs(discs);
    message = "The disc is added: the game is given it while you play.";
}

// The other disc that adds to the finished build (added_disc), chosen by hand: the setup worker makes its file.
void add_to_build(const fs::path& image) {
    if (child || !ready(region)) return;
    message.clear();
    start(setup(region, true, false, {}, image, true), true);
    adding = true;
}

// The downloaded program, installed where the player said: for this user (the installed program opens, with the disc),
// or Portable in its own folder (it goes on as that installation).
void place_here(bool for_user) {
    asking_place = false;
    if (for_user) {
        const auto program = install::standard();
        std::vector<std::string> args;
        if (!place_disc.empty()) args = {"--setup-disc", place_disc.string()};
        bundle::open(program, args);
        quit = true;
        return;
    }
    write_file(layout.program_dir / core::portable_marker, LAUNCHER_BUILD);
    reopen();
    if (!place_disc.empty()) begin_setup(place_disc, false);
    place_disc.clear();
}

// An installation the player points to: a folder with Data or portable.txt (this program is put there, Portable), or the
// installation for this user (its files in the XDG data folder).
void use_existing(const fs::path& folder) {
    std::error_code ec;
    if (fs::is_regular_file(folder / core::portable_marker, ec) || core::legacy_portable(folder)) {
        const auto program = folder / GAME_ID;
        const auto self = bundle::executable();
        if (!fs::equivalent(program, self, ec)) {
            const auto bytes = read_file(self);
            write_file(program, bytes);
            fs::permissions(program, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read |
                                         fs::perms::others_exec);
        }
        if (!fs::is_regular_file(folder / core::portable_marker, ec)) write_file(folder / core::portable_marker, LAUNCHER_BUILD);
        bundle::open(program);
        quit = true;
    } else if (fs::is_directory(install::data_home() / GAME_ID / "Installations", ec)) {
        bundle::open(install::standard());
        quit = true;
    } else {
        message = "No installation is in that folder. Choose the folder holding the launcher and its Data folder.";
    }
}

void clicked(const std::function<void()>& action) {
    try {
        message.clear();
        action();
    } catch (const std::exception& e) {
        message = e.what();
    }
}

std::string status_line() {
    if (!message.empty()) return message;
    if (child && preparing) {
        if (progress.fraction < 0)
            return adding ? "Adding your disc. Open Log shows progress."
                          : "Checking the disc, fetching the build tools and compiling. Open Log shows progress.";
        const int percent = std::clamp(int(progress.fraction * 100 + 0.5), 0, 100);
        return (adding ? "Adding your disc  \xC2\xB7  " : "Building from your disc  \xC2\xB7  ") + std::to_string(percent) + "%\n" + progress.step.substr(0, 160);
    }
    if (child) return "Playing. Close the game to return here.";
    if (!moved_message.empty()) return moved_message;
    const bool current = ready(region), installed = current || !previous.empty(), disc = standalone || have_disc();
    if (current && disc) {
        const auto note = game_discs::note(kept_discs());
        const auto mod = edition_of(region);
        return (mod ? GAME_TITLE " (" + std::string(mod->name) + ") is installed on this PC." : std::string(GAME_TITLE " is installed on this PC."))
               + (note.empty() ? std::string() : " " + note);
    }
    if (current) return std::string("The game is built, and reads your disc while you play: click ") + game::art::choose + " and select it again.";
    if (installed && disc) return "Use Update Game to build this version from your installed disc image.";
    if (installed) return std::string("This version builds the game again from your disc: click ") + game::art::choose + " and select it.";
    if (standalone) return std::string(game::art::choose) + " for a new installation, or use an existing Standard or Portable installation.";
    return std::string("Click ") + game::art::choose + " to select " + game::art::disc_choice + " " GAME_DISC " " GAME_DISC_NOUN
           " (" GAME_SERIAL ").";
}

// Whether a tab has any of the game's settings (a tab with none is left out of the sidebar, but the first three).
bool has_settings(Page tab) {
    for (const auto& s : table)
        if (s.page == int(tab)) return true;
    return false;
}
bool shown_tab(Page tab) {
    return tab == Page::Home || tab == Page::Gameplay || tab == Page::Controls || tab == Page::Display || tab == Page::Build ||
           has_settings(tab);
}

// The settings of one page in their order, a row 42 apart from `top`. Returns the place below the last.
// A tab's settings from `top`, as the Windows launcher lays them out: one under another, 42 apart (36 for a tab of
// eight); where they would go past `bottom` (0: no such end), up to four across, each name over its list.
int settings_rows(Page shown, int top, bool enabled, int bottom = 0, bool* across = nullptr) {
    int count = 0;
    for (const auto& f : fields) count += table[f.setting].page == int(shown);
    const int step = count >= 9 ? 34 : count >= 8 ? 36 : 42;
    const bool wide_rows = bottom && top + count * step > bottom;
    const int per_row = std::min(count, 4), gap = 12, width = per_row ? (562 - (per_row - 1) * gap) / per_row : 0;
    if (across) *across = wide_rows;
    int y = top, n = 0;
    for (auto& f : fields) {
        if (table[f.setting].page != int(shown)) continue;
        std::vector<const char*> items;
        for (const auto& label : f.labels) items.push_back(label.c_str());
        const std::string name(table[f.setting].label);
        const bool changed = wide_rows ? view::field_at(name.c_str(), &f.index, items.data(), int(items.size()),
                                                        376 + n % 4 * (width + gap), top + n / 4 * 60, width, enabled)
                                       : view::field(name.c_str(), &f.index, items.data(), int(items.size()), y, enabled);
        if (changed) clicked([&] { store_settings(f); });
        y += step;
        ++n;
    }
    return wide_rows ? top + (count + 3) / 4 * 60 : y;
}

void frame(SDL_Renderer* renderer, float width, float height) {
    const bool current = ready(region), installed = current || !previous.empty();
    const bool idle = !child && !asking_place;
    // (a game that reads its disc while it runs needs it there for Play and for an update's build)
    const bool disc = standalone || have_disc();
    view::State s{installed && disc, current, standalone, portable};
    view::begin(width, height, page, s);

    if (installed && disc) {
        if (view::button("Play", 28, 204, 265, 49, Look::Primary, idle && current))
            clicked([] {
                start(game_command(false), false);
                message = "Playing. Close the game to return here.";
                SDL_MinimizeWindow(window);
            });
    } else if (view::button(game::art::choose, 28, 204, 265, 49, Look::Primary, idle))
        clicked([] { choose(choose_disc_image); });
    if (standalone || (installed && disc && !current)) {
        if (view::button(standalone ? "Use existing installation\xE2\x80\xA6" : "Update Game", 28, 261, 265, 29, Look::Side, idle && !managed))
            clicked([] {
                if (standalone) choose(choose_folder);
                else if (discs_in_play) begin_setup(kept_discs().chosen, false);
                else begin_setup(previous, true);
            });
    }
    // The sidebar: Home, the settings tabs in their shared order (a tab with nothing on it for this game is left out),
    // Build & updates; the entries share the room above the status line.
    std::vector<std::pair<Page, const char*>> nav{{Page::Home, "Home"}, {Page::Gameplay, "Gameplay"},
                                                  {Page::Controls, "Controls"}, {Page::Display, "Display"}};
    for (auto [tab, title] : {std::pair{Page::Graphics, "Graphics"}, {Page::Audio, "Audio"}, {Page::Interface, "Interface"},
                              {Page::Accessibility, "Accessibility"}})
        if (has_settings(tab)) nav.emplace_back(tab, title);
    nav.emplace_back(Page::Build, "Build & updates");
    const int step = std::min(37, (518 - 300) / static_cast<int>(nav.size()));
    for (size_t i = 0; i < nav.size(); ++i)
        if (view::button(nav[i].second, 28, 300 + step * int(i), 265, step - 3, Look::Nav, true,
                         page == nav[i].first || (page == Page::Cheats && nav[i].first == Page::Gameplay)))
            page = nav[i].first;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) && page != Page::Home && !closing && !asking_place)
        page = page == Page::Cheats ? Page::Gameplay : Page::Home;

    const bool locked = settings_locked(), fields_on = idle && !locked;
    // Each tab's settings start under its heading, one row every 42; its note fills the page below them.
    if (page == Page::Display) {
        const int hint = settings_rows(Page::Display, 125, fields_on) - 1;
        view::label(locked ? "Display settings unlock after disc setup." : game::art::display_hint, 376, hint, 562, 489 - hint);
    } else if (page == Page::Graphics) {
        const int hint = settings_rows(Page::Graphics, 125, fields_on) + 3;
        // the game's own note (graphics_hint), then the console's under it
        const bool console_note = game::art::text_graphics_note[0] != 0;
        view::label(locked ? "Graphics settings unlock after disc setup." : game::art::graphics_hint, 376, hint, 562,
                    (console_note ? 440 : 489) - hint);
        if (console_note) view::label(game::art::text_graphics_note, 376, 446, 548, 28);
    } else if (page == Page::Audio || page == Page::Interface || page == Page::Accessibility) {
        const int hint = settings_rows(page, 125, fields_on) + 3;
        if (locked)
            view::label(page == Page::Audio ? "Audio settings unlock after disc setup."
                        : page == Page::Interface ? "Interface settings unlock after disc setup."
                                                  : "Accessibility settings unlock after disc setup.", 376, hint, 562, 489 - hint);
        else if (page == Page::Audio && takes_added)
            view::label(std::string(disc_added() ? game::commands::added_disc.note : game::commands::added_disc.missing), 376, hint, 562, 489 - hint);
    } else if (page == Page::Gameplay) {
        // the game's own settings first, then its saves and the keys that belong to the program
        const int top = settings_rows(Page::Gameplay, 125, fields_on);
        view::label(game::art::text_game, 376, top + 7, 548, 62);
        if (view::button("Open saves folder", 375, top + 81, 222, 38, Look::Plain, !standalone))
            clicked([] {
                player_folders();
                const auto saves = user / std::string(game::commands::saves_folder);
                fs::create_directories(saves);
                bundle::open_outside(saves.string());
            });
        if (has_settings(Page::Cheats) && view::button("Cheats\xE2\x80\xA6", 609, top + 81, 222, 38, Look::Plain)) page = Page::Cheats;
        view::label(game::art::text_during_play, 376, top + 143, 571, 62);  // (to the rule's end: Inter is wider than Segoe UI)
        if (locked) view::label("Gameplay settings unlock after disc setup.", 376, 421, 548, 35);
    } else if (page == Page::Cheats) {
        const int hint = settings_rows(Page::Cheats, 125, fields_on) + 3;
        view::label(locked ? "Cheats unlock after disc setup." : game::art::text_cheats, 376, hint, 562, 436 - hint);
        if (view::button("Back to Gameplay", 375, 442, 222, 38, Look::Plain)) page = Page::Gameplay;
    } else if (page == Page::Controls) {
        // below the device cards, or the table of the console's buttons
        const bool keys = !game::commands::keys_file.empty();
        bool across = false;
        const int end = settings_rows(Page::Controls, view::controls_bottom() + 16, fields_on, keys ? 401 : 407, &across);
        view::label(game::art::text_controls, 376, end + 2, 562, 42);
        if (keys) {
            if (view::button("Edit keys\xE2\x80\xA6", 375, end + 52, 240, 40, Look::Plain, idle && !locked))
                clicked([] {
                    keys_text();
                    bundle::open_outside(keys_file().string());
                });
            view::label(locked ? "Complete disc setup to edit your keys." : game::art::text_controls_unlocked, 632, end + 62, 306, 24);
        } else if (locked)
            view::label("Controls settings unlock after disc setup.", 376, end + (across ? 44 : 62), 562, 24);
    } else if (page == Page::Build) {
        // (the game's own folder when it keeps its settings there, else everything the launcher keeps)
        if (view::button("Open game folder", 375, 140, 270, 38, Look::Plain, !standalone))
            clicked([] {
                const auto folder = game::commands::build_opens_game_folder && ready(region) ? game_folder(false) : data;
                fs::create_directories(folder);
                bundle::open_outside(folder.string());
            });
        // With editions, another disc or a mod's patch may replace a finished build.
        if (view::button(game::art::editions.empty() ? "Set up from disc\xE2\x80\xA6" : "Set up from disc or patch\xE2\x80\xA6", 653, 140, 285, 38,
                         Look::Plain, idle && (discs_in_play || !current || !game::art::editions.empty())))
            clicked([] { choose(choose_disc_image); });
        if (view::button(managed ? "Updated by RecompLauncher" : "Releases page", 375, 202, 270, 38, Look::Plain, !managed))
            clicked([] { bundle::open_outside("https://github.com/" GAME_REPOSITORY "/releases"); });
        if (view::button(discs_in_play ? game::art::text_build_button : "Rebuild game", 653, 202, 285, 38, Look::Plain,
                         idle && current && disc))
            clicked([] {
                if (discs_in_play) begin_setup(kept_discs().chosen, false, true);
                else begin_setup(region, true);
            });
        if (view::button("Open Log", 375, 270, 270, 38, Look::Plain, !log_path.empty()))
            clicked([] { bundle::open_outside(log_path.string()); });
        if (view::button("Setup Guide", 653, 270, 285, 38, Look::Plain))
            clicked([] {
                if (standalone)
                    message = std::string("Select ") + game::art::choose + " and open " + game::art::disc_choice + " " GAME_DISC
                              " " GAME_DISC_NOUN " (" GAME_SERIAL "). Install keeps the saves in your home folder; Keep it here keeps everything "
                              "beside this program. The first build takes " + game::art::build_time + ".";
                else {
                    unpack_support();
                    bundle::open_outside((source / "README.md").string());
                }
            });
        view::label(game::art::text_build, 376, 330, 562, 60);
        // (a game of several discs read while it runs lists them below: the note goes up to leave them room)
        // (and so does one that takes something from another disc: whether it was added)
        constexpr bool disc_list = discs_in_play && game_discs::several, disc_room = disc_list || takes_added;
        view::label(managed ? "RecompLauncher keeps this launcher up to date."
                            : "This launcher does not update itself: new versions are on the releases page.",
                    376, disc_room ? 378 : 404, 562, 28, true);
        if (takes_added) {
            const auto& d = game::commands::added_disc;
            view::label(std::string(d.label) + (disc_added() ? ": added" : ": not added\nFrom your " + std::string(d.disc) + " disc ("
                                                                           + std::string(d.serial) + ")"), 376, 412, 400, 50);
            if (view::button("Add disc\xE2\x80\xA6", 790, 414, 148, 32, Look::Plain, idle && !standalone && current))
                clicked([] { choose(choose_added_disc); });
        }
        if (disc_list && !standalone) {
            // the game's discs: where each was found, and a disc added by hand
            std::string lines;
            for (const auto& line : game_discs::listing(kept_discs(), view::text_width, 398))
                lines += (lines.empty() ? "" : "\n") + line;
            view::label(lines, 376, 410, 400, 76);
            const bool hand = idle && !managed;
            if (view::button("Add disc\xE2\x80\xA6", 790, 408, 148, 32, Look::Plain, hand && game_discs::there(kept_discs().chosen)))
                clicked([] { choose(choose_added_disc); });
            if (view::button("Forget added", 790, 448, 148, 32, Look::Plain, hand && !kept_discs().by_hand.empty()))
                clicked([] {
                    auto discs = kept_discs();
                    discs.by_hand.clear();
                    keep_discs(discs);
                });
        }
    }
    view::label(status_line(), 48, 522, 922, 43);

    if (asking_place) {
        const int answer = view::question("Install " GAME_APP " for this user (the applications menu, your saves in your home "
                                          "folder), or keep the game and saves in a Data folder beside this program?",
                                          "Install", "Keep it here");
        if (answer >= 0) clicked([&] { place_here(answer == 1); });
    } else if (closing) {
        const int answer = view::question("The game is still being built. Stop the setup and close?", "Stop and close", "Keep building");
        if (answer == 1) {
            stop_setup(true);
            quit = true;
        }
        if (answer >= 0) closing = false;
    }
    view::end(renderer);
}

// What has happened since the last frame: a file chosen, the setup's progress, a program ended.
void tick() {
    Chosen got;
    {
        std::lock_guard<std::mutex> hold(chosen_lock);
        got = chosen;
        chosen = {};
    }
    if (got.purpose && !got.error.empty())
        message = "No file chooser could be opened (" + got.error + "). Drop the disc image on this window instead.";
    else if (got.purpose == choose_disc_image) clicked([&] { begin_setup(got.path, false); });
    else if (got.purpose == choose_folder) clicked([&] { use_existing(got.path); });
    else if (got.purpose == choose_added_disc) clicked([&] { takes_added ? add_to_build(got.path) : add_disc(got.path); });
    else if (got.purpose == choose_patch_disc) clicked([&] { begin_patch_setup(got.path); });

    if (!child) return;
    if (running()) {
        if (preparing) follow_log();
        if (cancelled && cancel_time && SDL_GetTicks() - cancel_time > 3000) stop_setup(true);
        return;
    }
    const bool was_setup = preparing;
    const int code = finish();
    if (window) SDL_RestoreWindow(window);
    read_settings();
    if (was_setup) {
        if (!code && ready(region)) {
            prune();
            previous.clear();
            find_previous(layout.installations);
            message = adding ? std::string(game::commands::added_disc.label) + ": added. Audio has the setting." : "Setup complete. Select Play.";
        } else message = setup_failure() + "\nOpen Log on the Build & updates page shows the rest.";
    } else {
        message = code ? "The process stopped. Open Log for the error." : "";
    }
}

// Each page drawn into a picture file, for a test or for the documents. No window is made.
int screenshots(const std::vector<std::string>& args) {
    if (args.size() < 2 || args.size() > 3) throw std::runtime_error("Use --screenshot PREFIX [PERCENT].");
    const int percent = args.size() == 3 ? std::clamp(std::atoi(args[2].c_str()), 50, 400) : 100;
    SDL_Surface* surface = SDL_CreateSurface(view::picture_width(percent), view::picture_height(percent), SDL_PIXELFORMAT_RGBA32);
    SDL_Renderer* renderer = surface ? SDL_CreateSoftwareRenderer(surface) : nullptr;
    if (!renderer) throw std::runtime_error(std::string("Could not draw a picture: ") + SDL_GetError());
    view::initialize(nullptr, renderer);
    make_fields();
    read_settings();
    const std::pair<Page, const char*> pages[] = {{Page::Home, "home"},       {Page::Gameplay, "gameplay"}, {Page::Controls, "controls"},
                                                  {Page::Display, "display"}, {Page::Graphics, "graphics"}, {Page::Audio, "audio"},
                                                  {Page::Interface, "interface"}, {Page::Accessibility, "accessibility"},
                                                  {Page::Build, "build"}, {Page::Cheats, "cheats"}};
    int result = 0;
    for (const auto& [shown, name] : pages) {
        if (!shown_tab(shown)) continue;
        page = shown;
        for (int i = 0; i < 3; ++i) frame(renderer, float(surface->w), float(surface->h));  // (fonts settle over a frame or two)
        SDL_FlushRenderer(renderer);
        if (!SDL_SavePNG(surface, (args[1] + "-" + name + ".png").c_str())) result = 1;
    }
    view::destroy();
    SDL_DestroyRenderer(renderer);
    SDL_DestroySurface(surface);
    return result;
}

bool ask(const std::string& text);
// A downloaded program opened by hand, with the program installed for this user: that one opens instead, at once if it
// is this version or newer, after asking if it is older (this program replaces it, keeping the player's files). The Linux
// launcher before version 2 installed no program of its own: its installation for this user is the XDG data folder
// alone, updated the same way (the program goes to ~/.local/bin, and the applications menu entry is written for it).
bool hand_over() {
    const auto installed = install::standard_program();
    std::error_code ec;
    if (!standalone) return false;
    std::vector<std::string> args;
    if (!pending_disc.empty()) args = {"--setup-disc", pending_disc.string()};
    if (!fs::is_regular_file(installed, ec)) {
        const auto earlier = install::data_home() / GAME_ID;
        if (!core::has_installation(earlier)) return false;
        if (!ask(GAME_APP " is set up for this user by an earlier version, with its game and saves in\n" + earlier.string() +
                 "\n\nUpdate it to " LAUNCHER_VERSION "? Your saves and settings are kept. If this version changes the game "
                 "itself, it is built again once from the disc image your installation kept.\n\nChoose No to keep this one "
                 "apart."))
            return false;
        bundle::open(install::standard(), args);
        return true;
    }
    if (fs::equivalent(installed, bundle::executable(), ec)) return false;
    int their = 0;
    if (std::FILE* pipe = popen(("'" + installed.string() + "' --version 2>/dev/null").c_str(), "r")) {
        if (std::fscanf(pipe, "%d", &their) != 1) their = 0;
        pclose(pipe);
    }
    if (their >= LAUNCHER_BUILD_NUMBER) {
        bundle::open(installed, args);
        return true;
    }
    if (!ask("An earlier version of " GAME_APP " is installed for this user, in\n" + installed.string() + "\n\nUpdate it to "
             LAUNCHER_VERSION "? Your saves and settings are kept. If this version changes the game itself, it is built again "
             "once from the disc image your installation kept.\n\nChoose No to keep this one apart."))
        return false;
    bundle::open(install::standard(), args);
    return true;
}

// ---- For tests: steps the window takes as if the player took them ----
// <ENV>_TEST_SCRIPT names a file of steps, one a line (points are the canvas's, 1000 by 570):
//   click X Y         a click there              key NAME     a key (Escape, Return, Tab, Up, Down, Space)
//   drop FILE         a file dropped on it       wait N       N frames
//   until TEXT        until the footer says TEXT (30 seconds at most)
//   capture FILE      the window's picture as a PNG             close       the window's close button
//   answer yes|no     the answer to a question asked before the window opens (it must be asked)
// The window closes after the last step; a step that cannot be taken ends the program with code 3. What the window
// starts does not get the variable.
struct Steps {
    std::vector<std::string> lines;
    size_t next = 0;
    int wait = 0;
    Uint64 since = 0;
    std::string dropped, capture;
    bool failed = false;
};
Steps steps;

// A question asked before the window opens: a message box, or the test steps' next "answer yes|no".
bool ask(const std::string& text) {
    if (steps.next < steps.lines.size() && steps.lines[steps.next].rfind("answer ", 0) == 0) {
        std::fprintf(stderr, "question: %s\n", text.c_str());
        return steps.lines[steps.next++] == "answer yes";
    }
    const SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Yes"},
                                                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "No"}};
    const SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION, nullptr, app, text.c_str(), 2, buttons, nullptr};
    int answer = 0;
    return SDL_ShowMessageBox(&box, &answer) && answer == 1;
}

void load_steps() {
    const auto file = env(GAME_ENV "_TEST_SCRIPT");
    if (file.empty()) return;
    unsetenv(GAME_ENV "_TEST_SCRIPT");
    std::istringstream in(read_file(file));
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line[0] != '#') steps.lines.push_back(line);
    }
    steps.lines.push_back("wait 2");
}
void push(SDL_Event& e) {
    if (!SDL_PushEvent(&e)) throw std::runtime_error(std::string("A test step could not be taken: ") + SDL_GetError());
}
void take_step() {
    if (steps.wait > 0) {
        --steps.wait;
        return;
    }
    if (steps.next >= steps.lines.size()) {
        quit = true;
        return;
    }
    const std::string& line = steps.lines[steps.next];
    const auto space = line.find(' ');
    const std::string verb = line.substr(0, space), rest = space == std::string::npos ? "" : line.substr(space + 1);
    if (!steps.since) steps.since = SDL_GetTicks();
    const SDL_WindowID id = SDL_GetWindowID(window);
    bool done = true;
    SDL_Event e{};
    if (verb == "click") {
        float x = 0, y = 0;
        std::istringstream(rest) >> x >> y;
        const view::Point at = view::to_window(x, y);
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.windowID = id;
        e.motion.x = at.x;
        e.motion.y = at.y;
        push(e);
        e = {};
        e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        e.button.windowID = id;
        e.button.button = SDL_BUTTON_LEFT;
        e.button.down = true;
        e.button.clicks = 1;
        e.button.x = at.x;
        e.button.y = at.y;
        push(e);
        e.type = SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.down = false;
        push(e);
        steps.wait = 4;
    } else if (verb == "key") {
        const SDL_Scancode code = SDL_GetScancodeFromName(rest.c_str());
        if (code == SDL_SCANCODE_UNKNOWN) done = false, steps.failed = true;
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.windowID = id;
        e.key.scancode = code;
        e.key.key = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
        e.key.down = true;
        push(e);
        e.type = SDL_EVENT_KEY_UP;
        e.key.down = false;
        push(e);
        steps.wait = 4;
    } else if (verb == "drop") {
        steps.dropped = rest;
        e.type = SDL_EVENT_DROP_FILE;
        e.drop.windowID = id;
        e.drop.data = steps.dropped.c_str();
        push(e);
        steps.wait = 2;
    } else if (verb == "wait") {
        steps.wait = std::atoi(rest.c_str());
    } else if (verb == "until") {
        done = status_line().find(rest) != std::string::npos;
        if (!done && SDL_GetTicks() - steps.since > 30000) steps.failed = true;
    } else if (verb == "capture") {
        steps.capture = rest;
    } else if (verb == "answer") {
        steps.failed = true;  // (a question that was not asked)
    } else if (verb == "close") {
        e.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        e.window.windowID = id;
        push(e);
        steps.wait = 4;
    } else {
        steps.failed = true;
    }
    if (steps.failed) {
        std::fprintf(stderr, "test step %zu could not be taken: %s (the footer says: %s)\n", steps.next + 1, line.c_str(),
                     status_line().c_str());
        quit = true;
    } else if (done) {
        ++steps.next;
        steps.since = 0;
    }
}
void save_capture(SDL_Renderer* renderer) {
    SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr);
    if (!shot || !SDL_SavePNG(shot, steps.capture.c_str())) {
        std::fprintf(stderr, "test capture %s: %s\n", steps.capture.c_str(), SDL_GetError());
        steps.failed = true;
        quit = true;
    }
    SDL_DestroySurface(shot);
    steps.capture.clear();
}

int window_main() {
    load_steps();
    if (hand_over()) return 0;
    // (one window for each data folder)
    const std::string runtime = env("XDG_RUNTIME_DIR").empty() ? "/tmp" : env("XDG_RUNTIME_DIR");
    const auto where = standalone ? layout.program_dir : data;
    const std::string lock_name = runtime + "/" GAME_ID "-" + std::to_string(std::hash<std::string>{}(fs::absolute(where).lexically_normal().string())) + ".lock";
    const int single = open(lock_name.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (single >= 0 && flock(single, LOCK_EX | LOCK_NB) != 0) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, app, GAME_APP " is already open.", nullptr);
        return 0;
    }
    SDL_SetHint(SDL_HINT_APP_ID, GAME_ID);
    SDL_SetHint(SDL_HINT_APP_NAME, GAME_APP);
    // (closing the window is its own event, which may ask a question; SDL_EVENT_QUIT is then only a signal or the session ending)
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) throw std::runtime_error(std::string("No window could be opened: ") + SDL_GetError());
    float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (scale <= 0) scale = 1;
    SDL_Rect usable{0, 0, 1920, 1080};
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable);
    scale = std::min({scale, (usable.w - 24.0f) / 1000, (usable.h - 72.0f) / 570});
    window = SDL_CreateWindow(GAME_APP " " LAUNCHER_VERSION, int(1000 * scale), int(570 * scale),
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    if (!window) throw std::runtime_error(std::string("No window could be opened: ") + SDL_GetError());
    SDL_SetWindowMinimumSize(window, std::min(740, usable.w), std::min(455, usable.h));
    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) throw std::runtime_error(std::string("No window could be drawn: ") + SDL_GetError());
    SDL_SetRenderVSync(renderer, 1);
    if (SDL_Surface* icon = SDL_LoadPNG_IO(SDL_IOFromConstMem(launcher_icon_png, launcher_icon_png_size), true)) {
        SDL_SetWindowIcon(window, icon);
        SDL_DestroySurface(icon);
    }
    view::initialize(window, renderer);
    make_fields();
    if (!standalone) clicked([] { unpack_support(); });
    read_settings();
    SDL_ShowWindow(window);
    // A disc given to the window, or a build of an earlier version to make again (once: root marks the attempt).
    if (!pending_disc.empty()) clicked([] { begin_setup(pending_disc, false); });
    else if (!managed && !standalone && !ready(region) && !previous.empty() && !fs::exists(root))
        clicked([] { begin_setup(previous, true); });
    else if (!standalone) prune();
    int busy_frames = 2;
    while (!quit) {
        if (!steps.lines.empty()) {
            take_step();
            busy_frames = std::max(busy_frames, 2);
        }
        SDL_Event event;
        bool any = busy_frames > 0 ? SDL_PollEvent(&event) : SDL_WaitEventTimeout(&event, child ? 300 : 500);
        while (any) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT) {
                quit = true;  // (SIGTERM, SIGINT or the session ending: a setup is stopped below, a game goes on)
            } else if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(window)) {
                if (child && !preparing) SDL_MinimizeWindow(window);  // (the game is running: the launcher waits for it)
                else if (child) closing = true;
                else quit = true;
            } else if (event.type == SDL_EVENT_DROP_FILE && event.drop.data && !child) {
                const fs::path file = event.drop.data;
                clicked([&] { begin_setup(file, false); });
            }
            busy_frames = 3;
            any = SDL_PollEvent(&event);
        }
        tick();
        int w = 0, h = 0;
        SDL_GetWindowSize(window, &w, &h);
        frame(renderer, float(w), float(h));
        if (!steps.capture.empty()) save_capture(renderer);
        SDL_RenderPresent(renderer);
        if (busy_frames > 0) --busy_frames;
    }
    stop_setup(true);
    view::destroy();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return steps.failed ? 3 : 0;
}
} // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    const bool is_command = !args.empty() && !(args.size() == 1 && args[0].rfind("-", 0) != 0 && fs::is_regular_file(args[0]));
    signal(SIGPIPE, SIG_IGN);
    try {
        paths();
        if (args.empty() || args[0] != "--version") move_layout();
        if (is_command) {
            for (int sig : {SIGINT, SIGTERM, SIGHUP}) signal(sig, on_stop);
            if (const int code = command(args); code >= 0) return stop_signal ? 128 + stop_signal : code;
            for (int sig : {SIGINT, SIGTERM, SIGHUP}) signal(sig, SIG_DFL);  // (the window: SDL's own)
            if (args[0] == "--screenshot") return screenshots(args);
            if (args.size() != 2) throw std::runtime_error("Use --setup-disc IMAGE.");
            pending_disc = fs::absolute(args[1]);
        } else if (!args.empty()) {
            pending_disc = fs::absolute(args[0]);
        }
        return window_main();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        if (!is_command) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, app, e.what(), window);
        return stop_signal ? 128 + stop_signal : 1;
    }
}
