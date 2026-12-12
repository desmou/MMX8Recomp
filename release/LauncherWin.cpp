// Public Windows launcher. The game is built on this PC from the player's own disc image.
#define WIN32_LEAN_AND_MEAN
#include "LauncherView.h"
#include "WindowsBundle.h"
#include "WindowsUpdates.h"
#include "channel.h"
#include <algorithm>
#include <cctype>
#include <commdlg.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <shellapi.h>
#include <shlobj.h>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>
#include <windows.h>

namespace fs = std::filesystem;
namespace view = launcher_view;
using view::Page;
namespace {
constexpr auto app_name = L"Mega Man X8 Recomp";
constexpr auto serial = L"SLUS-20960";
constexpr auto runner = L"build/native-mmx8/ps2run.exe";
constexpr auto disc_image = L"games/mmx8/disc.iso";

fs::path source, data, user, root, region, previous, log_path, previous_installations, pending_disc;
bool portable, standalone, managed;
HWND main_window, status, action, log_button, rebuild, choose_disc, check_update;
HWND window_mode, resolution, frame_rate, aspect_ratio, picture_look, sharp_2d, keys_button, saves_button, rebuild_game;
HWND vsync, fps_counter, dead_zone, hdr, hdr_paper, hdr_peak, button_prompts;
HWND change_folder, alternate_disc, automatic_updates;
HWND display_hint, game_hint, controls_hint;
HMENU options;
HANDLE child = nullptr, setup_job = nullptr;
bool preparing = false;
// Set while an approved launcher update installs, so nothing else starts.
bool reserved = false;
std::streamoff log_seen = 0;
std::string log_rest, log_step, log_line;

std::wstring env(const wchar_t* key) {
    DWORD size = GetEnvironmentVariableW(key, nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    DWORD used = GetEnvironmentVariableW(key, value.data(), size);
    value.resize(used);
    return value;
}

void paths() {
    auto app = bundle::executable().parent_path();
    source = app / L"Source";
    auto marker = app / L"installed.txt";
    portable = !fs::is_regular_file(marker);
    standalone = portable && !fs::is_regular_file(app / L"portable.txt") && !fs::is_regular_file(source / L"scripts/prepare_windows.ps1");
    data = (portable ? app : app.parent_path()) / L"Data";
    user = data;
    fs::path installations = env(L"MMX8_INSTALL_ROOT");
    fs::path library_data = env(L"RECOMPLAUNCHER_DATA");
    managed = env(L"RECOMPLAUNCHER") == L"1" || !library_data.empty();
    if (managed) {
        if (!library_data.empty() && !library_data.is_absolute())
            throw std::runtime_error("RecompLauncher must supply an absolute data folder.");
        data = user = library_data.empty() ? app / L"recompdata" : library_data;
        // Sixteen digits name the folder, as for the game's build, to leave room in Windows' 259-character
        // paths for a deep library folder. launcher-support.txt holds the whole digest.
        source = data / L"cache/support" / std::wstring(MMX8_SUPPORT_SHA).substr(0, 16) / L"Source";
        portable = true;
        standalone = false;
        installations = data / L"Installations";
    } else if (!installations.empty()) {
        data = user = fs::absolute(installations).parent_path();
    } else if (!portable) {
        // A Standard installation keeps the game's build beside the numbered launcher folders, and the saves and
        // settings in the Windows account. installed.txt names the build folder of an installation moved elsewhere.
        std::string prior;
        std::getline(std::ifstream(marker), prior);
        if (!prior.empty()) previous_installations = std::u8string(prior.begin(), prior.end());
        if (!previous_installations.is_absolute()) previous_installations.clear();
        wchar_t roaming[MAX_PATH];
        if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, roaming)))
            throw std::runtime_error("Windows could not locate this account's game settings.");
        user = fs::path(roaming) / app_name;
    }
    if (installations.empty()) installations = data / L"Installations";
    auto tools = data / (managed ? L"cache/tools" : L"Tools");
    if (!SetEnvironmentVariableW(L"MMX8_TOOL_CACHE", tools.c_str()))
        throw std::runtime_error("Cannot set the build tools folder.");
    // The game compiles vector programs it meets for the first time while it runs, with the compiler that built it.
    auto compiler = tools / L"portable/llvm-mingw/bin/clang++.exe";
    if (fs::is_regular_file(compiler)) SetEnvironmentVariableW(L"PS2_VU_CXX", compiler.c_str());
    SetEnvironmentVariableW(L"PS2_WINDOW_TITLE", L"Mega Man X8");
    if (env(L"MMX8_NO_AUDIO") == L"1") SetEnvironmentVariableW(L"SDL_AUDIODRIVER", L"dummy");
    updates::set_location(portable, data, managed);
    root = fs::absolute(installations) / MMX8_RUNTIME_ID;
    region = root / serial;
    auto setup_log = (managed ? data / L"logs" : root) / L"setup.log";
    if (fs::is_regular_file(setup_log)) log_path = setup_log;
}

bool ready(const fs::path& region) {
    std::string marker;
    std::ifstream file(region / L"ready");
    std::getline(file, marker);
    if (marker != "SLUS-20960") return false;
    for (auto name : {runner, L"build/native-mmx8/SDL2.dll", disc_image})
        if (!fs::is_regular_file(region / name)) return false;
    return true;
}

void find_previous(const fs::path& base, fs::path& found) {
    std::error_code ec;
    if (!fs::is_directory(base, ec)) return;
    for (const auto& entry : fs::directory_iterator(base, fs::directory_options::skip_permission_denied)) {
        auto name = entry.path().filename().wstring();
        if (name.size() != 16 || name.find_first_not_of(L"0123456789abcdef") != std::wstring::npos || entry.path() == root) continue;
        auto candidate = entry.path() / serial;
        if (ready(candidate) && (found.empty() || fs::last_write_time(candidate / L"ready") > fs::last_write_time(found / L"ready")))
            found = candidate;
    }
}

fs::path playable() { return ready(region) ? region : fs::path{}; }

using bundle::quote;

bool have_support() {
    std::string digest;
    std::getline(std::ifstream(source.parent_path() / L"launcher-support.txt"), digest);
    return std::wstring(digest.begin(), digest.end()) == MMX8_SUPPORT_SHA &&
        fs::is_regular_file(source / L"scripts/prepare_windows.ps1") && fs::is_regular_file(source / L"scripts/build_game.sh")
        && fs::is_regular_file(source / L"ps2-native-recomp/scripts/port.sh");
}

bool install_location(const fs::path& disc = {}, bool interactive = true, bool choose_again = false) {
    if (!choose_again && have_support()) return true;
    if (managed) {
        if (choose_again) return false;
        bundle::install(L"Managed", source.parent_path());
        if (!have_support()) throw std::runtime_error("Reinstall the game package from RecompLauncher.");
        return true;
    }
    auto app = source.parent_path();
    bool prompt = interactive && (standalone || choose_again);
    auto exe = prompt ? bundle::install() : bundle::install(portable ? L"Portable" : L"Standard", portable ? app : app.parent_path());
    if (exe.empty()) return false;
    if (interactive && !fs::equivalent(exe.parent_path(), app)) {
        bundle::open_launcher(exe, disc);
        DestroyWindow(main_window);
        return false;
    }
    paths();
    return true;
}

void open_text(HWND owner, const fs::path& path) {
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(owner, L"open", path.c_str(), nullptr, nullptr, SW_SHOW)) > 32) return;
    wchar_t system[MAX_PATH];
    UINT length = GetSystemDirectoryW(system, MAX_PATH);
    if (length && length < MAX_PATH) {
        fs::path editor = fs::path(system) / L"notepad.exe";
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(owner, L"open", editor.c_str(),
                quote(path.wstring()).c_str(), nullptr, SW_SHOW)) > 32) return;
    }
    throw std::runtime_error("Windows could not open the text file. Install Notepad or choose a default text editor.");
}

fs::path choose(HWND owner, const wchar_t* title, const wchar_t* filter) {
    wchar_t path[32768]{};
    OPENFILENAMEW dlg{sizeof(dlg)};
    dlg.hwndOwner = owner;
    dlg.lpstrTitle = title;
    dlg.lpstrFilter = filter;
    dlg.lpstrFile = path;
    dlg.nMaxFile = 32768;
    dlg.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (portable) dlg.Flags |= OFN_DONTADDTORECENT;
    return GetOpenFileNameW(&dlg) ? fs::path(path) : fs::path{};
}

// The setup worker: checks the disc image, fetches the build tools and builds the game below `root`.
// `reuse` builds from the disc image that the installation in `input` kept.
std::vector<std::wstring> setup(const fs::path& input, bool reuse = false) {
    if (!have_support()) install_location({}, false);
    wchar_t system[MAX_PATH];
    UINT length = GetSystemDirectoryW(system, MAX_PATH);
    if (!length || length >= MAX_PATH) throw std::runtime_error("Cannot locate Windows PowerShell.");
    auto worker = source / L"scripts/prepare_windows.ps1";
    std::vector<std::wstring> command{(fs::path(system) / L"WindowsPowerShell/v1.0/powershell.exe").wstring(),
        L"-NoLogo", L"-NoProfile", L"-NonInteractive", L"-ExecutionPolicy", L"Bypass", L"-File", worker.wstring(),
        L"-BuildRoot", root.wstring()};
    if (managed) {
        command.push_back(L"-Managed");
        if (ready(region)) command.push_back(L"-Built");
    }
    command.insert(command.end(), {reuse ? L"-Reuse" : L"-Image", fs::absolute(input).wstring()});
    return command;
}

void write_setting(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    auto temp = path;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    std::ofstream stream(temp, std::ios::binary | std::ios::trunc);
    stream << text;
    stream.close();
    DWORD failure = stream ? ERROR_SUCCESS : ERROR_WRITE_FAULT;
    if (stream) {
        for (int i = 0; i < 6; ++i) {
            if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return;
            failure = GetLastError();
            if (failure != ERROR_SHARING_VIOLATION && failure != ERROR_ACCESS_DENIED) break;
            Sleep(20);
        }
    }
    if (failure != ERROR_SUCCESS) {
        std::error_code ec;
        fs::remove(temp, ec);
        throw std::system_error(failure, std::system_category(), "Windows could not save the setting to the game folder");
    }
}

// keys.ini is the game's own settings file: the quick menu (F1) writes the same lines. The launcher changes single
// lines and leaves the rest, comments included, as it is.
struct Settings {
    int scale = 1, fps = 0, look = 5, sharp = 1, wide = 0;  // wide: the picture shape, 1 for 16:9
    int sync = 0, counter = 0, zone = 0;                      // VSync (fast, on, off), the FPS counter (off, on, graph), the stick dead zone (%)
    int hdr = 0, paper = 0, peak = 600;                       // HDR (off, on), its paper white (nits, 0: Windows'), its highlights (nits, 0: not raised)
    int prompts = 0;                                          // the game's button icons: automatic, original, PlayStation, Xbox, Nintendo Switch
    bool operator==(const Settings&) const = default;
};
const char* const look_words[] = {"crisp", "crisp_edges", "soft", "soft_edges", "sharp", "sharp_edges"};
const char* const sharp_words[] = {"soft", "sharp", "sharpest"};
const char* const sync_words[] = {"fast", "on", "off"};
const char* const counter_words[] = {"off", "on", "graph"};
const int zones[] = {0, 5, 10, 15, 20, 25, 30};
const int papers[] = {0, 80, 100, 120, 160, 200, 240, 280, 320, 400};  // as the quick menu steps them
const int peaks[] = {0, 400, 600, 800, 1000, 1500, 2000};
const char* const prompt_words[] = {"auto", "original", "playstation", "xbox", "switch"};

fs::path keys_file() { return user / L"keys.ini"; }
fs::path launcher_file() { return user / L"launcher.ini"; }

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
std::string squash(const std::string& text) {
    std::string out;
    for (unsigned char c : text)
        if (std::isalnum(c)) out += static_cast<char>(std::tolower(c));
    return out;
}
std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}
// The value of a name as the game reads it: the last line that sets it wins, a line that starts with # does not count.
std::string line_value(const std::string& text, const std::string& name) {
    std::string found;
    std::istringstream rows(text);
    for (std::string row; std::getline(rows, row);) {
        row = trim(row);
        if (row.empty() || row[0] == '#' || row[0] == ';' || row[0] == '[') continue;
        if (auto hash = row.find(" #"); hash != std::string::npos) row = trim(row.substr(0, hash));
        auto eq = row.find('=');
        if (eq != std::string::npos && squash(row.substr(0, eq)) == name) found = squash(row.substr(eq + 1));
    }
    return found;
}
// The text with the name's line set (the last one when there are several); a missing line is added at the end.
std::string with_line(const std::string& text, const std::string& name, const std::string& line) {
    std::vector<std::string> rows;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        rows.push_back(text.substr(pos, end == std::string::npos ? std::string::npos : end - pos));
        pos = end == std::string::npos ? text.size() : end + 1;
    }
    int found = -1;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        auto t = trim(rows[i]);
        auto eq = t.find('=');
        if (eq != std::string::npos && t[0] != '#' && t[0] != ';' && squash(t.substr(0, eq)) == name) found = i;
    }
    if (found >= 0) rows[found] = line + (!rows[found].empty() && rows[found].back() == '\r' ? "\r" : "");
    else rows.push_back(line);
    std::string out;
    for (const auto& row : rows) out += row + "\n";
    return out;
}
Settings parse_settings(const std::string& text) {
    Settings s;
    if (auto v = line_value(text, "scale"); v.size() == 1 && v[0] >= '1' && v[0] <= '6') s.scale = v[0] - '0';
    if (auto v = line_value(text, "fps"); !v.empty()) {
        int n = std::atoi(v.c_str());
        if (n >= 70 && n <= 480) s.fps = n;
    }
    auto look = line_value(text, "look"), sharp = line_value(text, "sharp2d");
    for (int i = 0; i < 6; ++i) if (look == squash(look_words[i]) || look == std::to_string(i)) s.look = i;
    for (int i = 0; i < 3; ++i) if (sharp == sharp_words[i] || sharp == std::to_string(i)) s.sharp = i;
    auto wide = line_value(text, "widescreen");
    if (wide == "on" || wide == "1" || wide == "yes" || wide == "169") s.wide = 1;
    auto sync = line_value(text, "vsync"), counter = line_value(text, "showfps"), zone = line_value(text, "stickdeadzone");
    for (int i = 0; i < 3; ++i) if (sync == sync_words[i]) s.sync = i;
    if (sync == "1" || sync == "yes") s.sync = 1;
    if (sync == "0" || sync == "no") s.sync = 2;
    for (int i = 0; i < 3; ++i) if (counter == counter_words[i] || counter == std::to_string(i)) s.counter = i;
    if (!zone.empty() && zone.back() == '%') zone.pop_back();
    if (zone.size() && zone.size() <= 2 && std::all_of(zone.begin(), zone.end(), ::isdigit)) s.zone = std::min(std::stoi(zone), 50);
    auto hdr = line_value(text, "hdr"), paper = line_value(text, "hdrpaperwhite"), peak = line_value(text, "hdrpeak");
    if (hdr == "on" || hdr == "1" || hdr == "yes" || hdr == "auto") s.hdr = 1;
    if (paper.ends_with("nits")) paper.resize(paper.size() - 4);
    if (paper == "windows" || paper == "auto" || paper == "0") s.paper = 0;
    else if (paper.size() && paper.size() <= 4 && std::all_of(paper.begin(), paper.end(), ::isdigit) && std::stoi(paper) >= 40 && std::stoi(paper) <= 1000)
        s.paper = std::stoi(paper);
    if (peak.ends_with("nits")) peak.resize(peak.size() - 4);
    if (peak == "off" || peak == "0" || peak == "no") s.peak = 0;
    else if (peak.size() && peak.size() <= 5 && std::all_of(peak.begin(), peak.end(), ::isdigit) && std::stoi(peak) >= 100 && std::stoi(peak) <= 10000)
        s.peak = std::stoi(peak);
    auto prompts = line_value(text, "buttonprompts");
    for (int i = 0; i < 5; ++i) if (prompts == prompt_words[i]) s.prompts = i;
    if (prompts == "automatic") s.prompts = 0;
    if (prompts == "game" || prompts == "ps2") s.prompts = 1;
    if (prompts == "ps" || prompts == "psx") s.prompts = 2;
    if (prompts == "nintendo" || prompts == "nintendoswitch") s.prompts = 4;
    return s;
}
std::string settings_text(std::string text, const Settings& was, const Settings& now) {
    if (now.scale != was.scale) text = with_line(text, "scale", "scale = " + std::to_string(now.scale));
    if (now.fps != was.fps) text = with_line(text, "fps", "fps = " + (now.fps ? std::to_string(now.fps) : std::string("off")));
    if (now.look != was.look) text = with_line(text, "look", std::string("look = ") + look_words[now.look]);
    if (now.sharp != was.sharp) text = with_line(text, "sharp2d", std::string("sharp_2d = ") + sharp_words[now.sharp]);
    if (now.wide != was.wide) text = with_line(text, "widescreen", now.wide ? "widescreen = on" : "widescreen = off");
    if (now.sync != was.sync) text = with_line(text, "vsync", std::string("vsync = ") + sync_words[now.sync]);
    if (now.counter != was.counter) text = with_line(text, "showfps", std::string("show_fps = ") + counter_words[now.counter]);
    if (now.zone != was.zone) text = with_line(text, "stickdeadzone", "stick_deadzone = " + std::to_string(now.zone));
    if (now.hdr != was.hdr) text = with_line(text, "hdr", now.hdr ? "hdr = on" : "hdr = off");
    if (now.paper != was.paper)
        text = with_line(text, "hdrpaperwhite", "hdr_paper_white = " + (now.paper ? std::to_string(now.paper) : std::string("windows")));
    if (now.peak != was.peak) text = with_line(text, "hdrpeak", "hdr_peak = " + (now.peak ? std::to_string(now.peak) : std::string("off")));
    if (now.prompts != was.prompts) text = with_line(text, "buttonprompts", std::string("button_prompts = ") + prompt_words[now.prompts]);
    return text;
}
// A first start picks the resolution that fills this PC's screen, and made pictures only on a screen that refreshes
// at one of the offered rates.
Settings automatic_settings() {
    Settings s;
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode)) {
        const int lines = static_cast<int>(std::min<DWORD>(mode.dmPelsHeight, mode.dmPelsWidth * 3 / 4));
        s.scale = std::clamp((lines + 447) / 448, 1, 6);
        const int hz = static_cast<int>(mode.dmDisplayFrequency);
        for (int rate : {120, 180, 240})
            if (hz >= rate - 5 && hz <= rate + 5) s.fps = rate;
    }
    return s;
}
// The game writes its default keys.ini only when there is none, so the launcher starts the file from the same text.
std::string keys_text() {
    auto text = read_file(keys_file());
    if (!text.empty()) return text;
    text = read_file(source / L"scripts/keys.ini");
    if (text.empty()) throw std::runtime_error("The launcher files are incomplete. Open the launcher again to restore them.");
    text = settings_text(text, parse_settings(text), automatic_settings());
    write_setting(keys_file(), text);
    return text;
}
Settings current_settings() {
    auto text = read_file(keys_file());
    return text.empty() ? automatic_settings() : parse_settings(text);
}
void save_settings(const Settings& wanted) {
    auto text = keys_text();
    auto was = parse_settings(text);
    if (wanted != was) write_setting(keys_file(), settings_text(text, was, wanted));
}
bool fullscreen_setting() { return GetPrivateProfileIntW(L"Launcher", L"Fullscreen", 0, launcher_file().c_str()) != 0; }

std::vector<std::wstring> game(bool verify, bool fullscreen = false) {
    auto selected = playable();
    if (selected.empty()) throw std::runtime_error("Choose the image of your Mega Man X8 (USA) disc to complete setup first.");
    std::vector<std::wstring> args{(selected / runner).wstring(), L"--disc", disc_image, L"--game-dir", L"games/mmx8"};
    if (verify) {
        args.insert(args.end(), {L"--frames", L"600"});
        return args;
    }
    fs::create_directories(user / L"Memory Cards");
    keys_text();
    args.insert(args.end(), {fullscreen ? L"--fullscreen" : L"--window", L"--quick-dir", user.wstring(),
                             L"--memcard", (user / L"Memory Cards/mmx8.ps2").wstring()});
    // For tests: more ps2run arguments, separated by spaces (--frames 600 ends the run by itself).
    std::wistringstream extra(env(L"MMX8_GAME_ARGS"));
    for (std::wstring word; extra >> word;) args.push_back(word);
    return args;
}

void start(const std::vector<std::wstring>& args, bool install, bool verify = false, const wchar_t* run_log = L"play.log") {
    updates::cancel();
    auto logs = managed ? data / L"logs" : root;
    fs::create_directories(logs);
    log_path = logs / (install ? L"setup.log" : verify ? L"verify.log" : run_log);
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE log = CreateFileW(log_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (log == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot write the log in the game data folder.");
    HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = input;
    si.hStdOutput = si.hStdError = log;
    std::wstring line;
    for (const auto& arg : args) { if (!line.empty()) line += L' '; line += quote(arg); }
    PROCESS_INFORMATION pi{};
    auto working = install ? source : playable();
    if (working.empty()) working = source;
    BOOL ok = CreateProcessW(args[0].c_str(), line.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, working.c_str(), &si, &pi);
    CloseHandle(log);
    if (input != INVALID_HANDLE_VALUE) CloseHandle(input);
    if (!ok) throw std::runtime_error("Windows could not start the program. Check the selected game folder and its log.");
    if (install) {
        setup_job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!setup_job || !SetInformationJobObject(setup_job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))
            || !AssignProcessToJobObject(setup_job, pi.hProcess)) {
            TerminateProcess(pi.hProcess, 1);
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            if (setup_job) CloseHandle(setup_job);
            setup_job = nullptr;
            throw std::runtime_error("Windows could not start a cancellable setup process.");
        }
    }
    child = pi.hProcess;
    preparing = install;
    log_seen = 0;
    log_rest.clear(); log_step.clear(); log_line.clear();
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
}

DWORD finish() {
    DWORD code = 1;
    GetExitCodeProcess(child, &code);
    CloseHandle(child);
    child = nullptr;
    if (setup_job) { CloseHandle(setup_job); setup_job = nullptr; }
    return code;
}

// RecompLauncher captures the prepare process's standard output and tracks Play until exit.
int managed_prepare(const std::vector<std::wstring>& args) {
    fs::path image;
    if (args.size() == 2 && args[1].starts_with(L"--game=")) image = args[1].substr(7);
    else if (args.size() != 1) throw std::runtime_error("Use --prepare-content --game=PATH.");
    if (image.empty() && ready(region)) {
        std::puts("progress 1 Already built");
        return 0;
    }
    // Without the image the build starts again from the copy an installation kept.
    auto retained = fs::is_regular_file(region / disc_image) ? region : previous;
    if (image.empty() && retained.empty()) throw std::runtime_error("Select the image of your Mega Man X8 (USA) disc (SLUS-20960) to build.");
    std::puts("progress 0.01 Preparing the launcher files");
    std::fflush(stdout);
    start(setup(image.empty() ? retained : image, image.empty()), true);
    std::ifstream log(log_path, std::ios::binary);
    if (!log) throw std::runtime_error("Could not read the setup log.");
    char buffer[8192];
    DWORD state;
    do {
        state = WaitForSingleObject(child, 200);
        log.clear();
        while (log.read(buffer, sizeof(buffer)) || log.gcount()) {
            std::fwrite(buffer, 1, log.gcount(), stdout);
        }
        std::fflush(stdout);
    } while (state == WAIT_TIMEOUT);
    if (state != WAIT_OBJECT_0) throw std::runtime_error("Could not wait for disc setup.");
    return int(finish());
}

int managed_play(const std::vector<std::wstring>& args) {
    if (!ready(region)) throw std::runtime_error("Set up your Mega Man X8 (USA) disc before pressing Play.");
    if (!have_support()) install_location({}, false);
    bool fullscreen = env(L"RECOMPLAUNCHER_MODE") == L"bigpicture";
    auto was = parse_settings(keys_text());
    auto settings = was;
    auto word = [](const std::wstring& arg, size_t from) {
        std::string out;
        for (wchar_t c : arg.substr(from)) out += c < 128 ? static_cast<char>(c) : '?';
        return out;
    };
    for (size_t i = 1; i < args.size(); ++i) {
        const auto& arg = args[i];
        bool known = false;
        if (arg == L"--fullscreen" || arg == L"--windowed") { fullscreen = arg == L"--fullscreen"; known = true; }
        else if (arg.starts_with(L"--scale=") && arg.size() == 9 && arg[8] >= L'1' && arg[8] <= L'6') { settings.scale = arg[8] - L'0'; known = true; }
        else if (arg == L"--fps=off" || arg == L"--fps=60") { settings.fps = 0; known = true; }
        else if (arg == L"--fps=120" || arg == L"--fps=180" || arg == L"--fps=240") { settings.fps = std::stoi(arg.substr(6)); known = true; }
        else if (arg.starts_with(L"--look=")) {
            for (int n = 0; n < 6; ++n) if (word(arg, 7) == look_words[n]) { settings.look = n; known = true; }
        } else if (arg.starts_with(L"--sharp-2d=")) {
            for (int n = 0; n < 3; ++n) if (word(arg, 11) == sharp_words[n]) { settings.sharp = n; known = true; }
        } else if (arg == L"--aspect=4:3" || arg == L"--aspect=16:9") { settings.wide = arg == L"--aspect=16:9"; known = true; }
        else if (arg.starts_with(L"--vsync=")) {
            for (int n = 0; n < 3; ++n) if (word(arg, 8) == sync_words[n]) { settings.sync = n; known = true; }
        } else if (arg.starts_with(L"--fps-counter=")) {
            for (int n = 0; n < 3; ++n) if (word(arg, 14) == counter_words[n]) { settings.counter = n; known = true; }
        } else if (arg.starts_with(L"--stick-deadzone=")) {
            for (int z : zones) if (word(arg, 17) == std::to_string(z)) { settings.zone = z; known = true; }
        } else if (arg == L"--hdr=off" || arg == L"--hdr=on") { settings.hdr = arg == L"--hdr=on"; known = true; }
        else if (arg.starts_with(L"--hdr-paper-white=")) {
            for (int n : papers) if (word(arg, 18) == (n ? std::to_string(n) : "windows")) { settings.paper = n; known = true; }
        } else if (arg.starts_with(L"--hdr-peak=")) {
            for (int n : peaks) if (word(arg, 11) == (n ? std::to_string(n) : "off")) { settings.peak = n; known = true; }
        } else if (arg.starts_with(L"--button-prompts=")) {
            for (int n = 0; n < 5; ++n) if (word(arg, 17) == prompt_words[n]) { settings.prompts = n; known = true; }
        }
        if (!known) throw std::runtime_error("Unsupported Play option. Review your RecompLauncher launch options.");
    }
    if (settings != was) save_settings(settings);
    start(game(false, fullscreen), false);
    WaitForSingleObject(child, INFINITE);
    return int(finish());
}

// An older launcher opened by hand hands over to the newest Standard installation.
bool open_installed_version() {
    constexpr auto prefs = L"Software\\Mega Man X8 Recomp";
    DWORD build = 0, size = sizeof(build);
    if (RegGetValueW(HKEY_CURRENT_USER, prefs, L"InstalledBuild", RRF_RT_REG_DWORD, nullptr, &build, &size) != ERROR_SUCCESS
        || build <= MMX8_BUILD_NUMBER) return false;
    wchar_t base[32768];
    DWORD bytes = sizeof(base);
    if (RegGetValueW(HKEY_CURRENT_USER, prefs, L"InstallDir", RRF_RT_REG_SZ, nullptr, base, &bytes) != ERROR_SUCCESS) return false;
    auto exe = fs::path(base) / std::to_wstring(build) / (std::wstring(app_name) + L".exe");
    if (!fs::path(base).is_absolute() || !fs::is_regular_file(exe)) return false;
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, nullptr, SW_SHOW)) > 32;
}

void item(HWND box, int value, const wchar_t* label) {
    LRESULT index = SendMessageW(box, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendMessageW(box, CB_SETITEMDATA, index, value);
}
int index_of(HWND box, int value) {
    int count = static_cast<int>(SendMessageW(box, CB_GETCOUNT, 0, 0));
    for (int i = 0; i < count; ++i)
        if (static_cast<int>(SendMessageW(box, CB_GETITEMDATA, i, 0)) == value) return i;
    return -1;
}
int selected(HWND box) {
    return static_cast<int>(SendMessageW(box, CB_GETITEMDATA, SendMessageW(box, CB_GETCURSEL, 0, 0), 0));
}
void read_settings() {
    auto s = current_settings();
    SendMessageW(window_mode, CB_SETCURSEL, fullscreen_setting() ? 1 : 0, 0);
    SendMessageW(resolution, CB_SETCURSEL, index_of(resolution, s.scale), 0);
    if (index_of(frame_rate, s.fps) == -1) item(frame_rate, s.fps, (std::to_wstring(s.fps) + L" fps").c_str());
    SendMessageW(frame_rate, CB_SETCURSEL, index_of(frame_rate, s.fps), 0);
    SendMessageW(picture_look, CB_SETCURSEL, index_of(picture_look, s.look), 0);
    SendMessageW(sharp_2d, CB_SETCURSEL, index_of(sharp_2d, s.sharp), 0);
    SendMessageW(aspect_ratio, CB_SETCURSEL, index_of(aspect_ratio, s.wide), 0);
    SendMessageW(vsync, CB_SETCURSEL, index_of(vsync, s.sync), 0);
    SendMessageW(fps_counter, CB_SETCURSEL, index_of(fps_counter, s.counter), 0);
    if (index_of(dead_zone, s.zone) == -1) item(dead_zone, s.zone, (std::to_wstring(s.zone) + L"%").c_str());
    SendMessageW(dead_zone, CB_SETCURSEL, index_of(dead_zone, s.zone), 0);
    SendMessageW(hdr, CB_SETCURSEL, index_of(hdr, s.hdr), 0);
    if (index_of(hdr_paper, s.paper) == -1) item(hdr_paper, s.paper, (std::to_wstring(s.paper) + L" nits").c_str());
    SendMessageW(hdr_paper, CB_SETCURSEL, index_of(hdr_paper, s.paper), 0);
    if (index_of(hdr_peak, s.peak) == -1) item(hdr_peak, s.peak, (L"Up to " + std::to_wstring(s.peak) + L" nits").c_str());
    SendMessageW(hdr_peak, CB_SETCURSEL, index_of(hdr_peak, s.peak), 0);
    SendMessageW(button_prompts, CB_SETCURSEL, index_of(button_prompts, s.prompts), 0);
}
void store_settings() {
    Settings s{selected(resolution), selected(frame_rate), selected(picture_look), selected(sharp_2d), selected(aspect_ratio),
               selected(vsync), selected(fps_counter), selected(dead_zone), selected(hdr), selected(hdr_paper), selected(hdr_peak),
               selected(button_prompts)};
    save_settings(s);
}

void refresh(const wchar_t* message = nullptr) {
    bool current = ready(region);
    bool installed = current || !previous.empty();
    SetWindowTextW(status, message ? message : current ? L"Mega Man X8 is installed on this PC."
        : installed ? L"Use Update Game to build this version from your installed disc image."
        : standalone ? L"Choose ISO… for a new installation, or use an existing Standard or Portable installation."
        : L"Click Choose ISO… to select the image of your Mega Man X8 (USA) disc (SLUS-20960).");
    bool idle = !child && !reserved;
    EnableWindow(action, current && idle);
    EnableWindow(choose_disc, idle && !current);
    EnableWindow(check_update, idle && !managed);
    if (managed) SetWindowTextW(check_update, L"Updated by RecompLauncher");
    SetWindowTextW(rebuild, standalone ? L"Use existing installation…" : L"Update Game");
    EnableWindow(change_folder, idle && !managed);
    EnableWindow(alternate_disc, idle && !current);
    EnableWindow(automatic_updates, idle && updates::configured());
    SendMessageW(automatic_updates, BM_SETCHECK, updates::automatic() ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(rebuild, idle && !managed);
    EnableWindow(rebuild_game, idle && current);
    EnableMenuItem(options, 104, MF_BYCOMMAND | (idle && !managed ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(options, 105, MF_BYCOMMAND | (updates::configured() ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(options, 106, MF_BYCOMMAND | (idle && !current ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(options, 107, MF_BYCOMMAND | (idle && !managed ? MF_ENABLED : MF_GRAYED));
    CheckMenuItem(options, 105, MF_BYCOMMAND | (updates::automatic() ? MF_CHECKED : MF_UNCHECKED));
    for (auto control : {window_mode, resolution, frame_rate, aspect_ratio, picture_look, sharp_2d, vsync, fps_counter, dead_zone, hdr, hdr_paper,
                         hdr_peak, button_prompts})
        EnableWindow(control, idle && !standalone);
    EnableWindow(log_button, !log_path.empty());
    EnableWindow(keys_button, idle && !standalone);
    EnableWindow(saves_button, !standalone);
    SetWindowTextW(display_hint, standalone ? L"Graphics settings unlock after disc setup."
        : L"120 fps and above show pictures made between the game's own 60. Widescreen shows more of each stage at the sides; "
          L"the status bars move out to the edges, text and menus keep their shape, and films and menu screens stay 4:3.");
    SetWindowTextW(game_hint, standalone ? L"Game settings unlock after disc setup." : L"");
    SetWindowTextW(controls_hint, standalone ? L"Complete disc setup to edit your keys."
                                             : L"During play, press F1 and choose Keys to see or change them.");
    view::set_install_state(installed, current, standalone, portable);
}

void click(bool disc = false, bool reuse = false, fs::path input = {}) {
    if (child) return;
    if (!disc && !reuse) {
        if (playable().empty()) return;
        start(game(false, fullscreen_setting()), false);
        refresh(L"Playing. Close the game to return here.");
        ShowWindow(main_window, SW_MINIMIZE);
    } else {
        if (ready(region) && input != region) { refresh(); return; }
        if (input.empty()) input = reuse ? previous : choose(main_window, L"Choose the image of your Mega Man X8 (USA) disc",
                                                             L"PlayStation 2 disc images (*.iso)\0*.iso\0All files\0*.*\0");
        if (input.empty()) return;
        if (!install_location(input)) return;
        read_settings();
        start(setup(input, reuse), true);
        refresh(L"Checking the disc, fetching the build tools and compiling. Open Log shows progress.");
    }
    SetTimer(main_window, 1, 300, nullptr);
}

// The setup worker prints "progress <0-1> <step>" lines between the tools' own output. The status line shows the
// latest step; the log is read on from where the last look ended.
void build_progress(bool failed = false) {
    std::ifstream stream(log_path, std::ios::binary);
    if (!stream) return;
    stream.seekg(log_seen);
    std::string more{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    log_seen += static_cast<std::streamoff>(more.size());
    log_rest += more;
    size_t from = 0;
    for (size_t end; (end = log_rest.find('\n', from)) != std::string::npos; from = end + 1) {
        auto line = log_rest.substr(from, end - from);
        while (!line.empty() && line.back() == '\r') line.pop_back();
        // A download meter rewrites its line: what stands after the last carriage return is what a console shows.
        if (auto cr = line.rfind('\r'); cr != std::string::npos) line.erase(0, cr + 1);
        line = trim(line);
        if (line.starts_with("progress ")) log_step = line.substr(9);
        else if (!line.empty()) log_line = line;
    }
    log_rest.erase(0, from);
    auto wide = [](const std::string& text) {
        wchar_t label[512]{};
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(std::min<size_t>(text.size(), 160)), label, 511);
        return std::wstring(label);
    };
    if (failed) {
        if (!log_line.empty()) SetWindowTextW(status, (L"Setup stopped. Open Log for details.\r\n" + wide(log_line)).c_str());
        return;
    }
    if (log_step.empty()) return;
    char* label = nullptr;
    const double done = std::strtod(log_step.c_str(), &label);
    const int percent = std::clamp(static_cast<int>(done * 100 + 0.5), 0, 100);
    SetWindowTextW(status, (L"Building from your disc  ·  " + std::to_wstring(percent) + L"%\r\n" + wide(trim(label))).c_str());
}

void show_page(int command) {
    switch (command) {
    case view::Home:
        view::change_page(Page::Home);
        break;
    case view::Graphics:
    case view::Display:
        view::change_page(Page::Display);
        break;
    case view::Picture:
        view::change_page(Page::Picture);
        break;
    case view::Game:
        view::change_page(Page::Game);
        break;
    case view::Controls:
        view::change_page(Page::Controls);
        break;
    case view::Build:
        view::change_page(Page::Build);
        break;
    }
}
LRESULT CALLBACK window_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    try {
        switch (msg) {
        case WM_CREATE: {
            main_window = h;
            view::initialize(h);
            options = CreatePopupMenu();
            AppendMenuW(options, MF_STRING, 104, L"Check for Updates…");
            AppendMenuW(options, MF_STRING, 105, L"Check Automatically");
            AppendMenuW(options, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(options, MF_STRING, 106, L"Set Up from Disc…");
            AppendMenuW(options, MF_STRING, 107, L"Choose Installation Folder…");

            action = view::button(Page::All, L"Play", IDOK, 28, 204, 265, 49);
            choose_disc = view::button(Page::All, L"Choose ISO…", 106, 28, 204, 265, 49);
            rebuild = view::button(Page::All, L"Use existing installation…", 103, 28, 261, 265, 29);
            view::button(Page::All, L"Home", view::Home, 28, 306, 265, 34);
            view::button(Page::All, L"Graphics", view::Graphics, 28, 343, 265, 34);
            view::button(Page::All, L"Game settings", view::Game, 28, 380, 265, 34);
            view::button(Page::All, L"Controls", view::Controls, 28, 417, 265, 34);
            view::button(Page::All, L"Build & updates", view::Build, 28, 454, 265, 34);
            status = view::label(Page::All, L"", 48, 522, 922, 43);
            SetWindowLongPtrW(status, GWLP_ID, 150);

            view::button(Page::Display, L"Display", view::Display, 375, 118, 143, 33);
            view::button(Page::Display, L"Picture", view::Picture, 526, 118, 143, 33);
            window_mode = view::field(Page::Display, L"Window mode", 110, 177);
            item(window_mode, 0, L"Windowed");
            item(window_mode, 1, L"Fullscreen");
            resolution = view::field(Page::Display, L"Resolution", 111, 222);
            const wchar_t* sizes[] = {L"1× (original)", L"2× (720p)", L"3× (1080p)", L"4× (1440p)", L"5× (4K)", L"6×"};
            for (int scale = 1; scale <= 6; ++scale) item(resolution, scale, sizes[scale - 1]);
            frame_rate = view::field(Page::Display, L"Frame rate", 113, 267);
            item(frame_rate, 0, L"Original (60 fps)");
            for (int rate : {120, 180, 240})
                item(frame_rate, rate, (std::to_wstring(rate) + L" fps").c_str());
            aspect_ratio = view::field(Page::Display, L"Aspect ratio", 118, 312);
            item(aspect_ratio, 0, L"Original (4:3)");
            item(aspect_ratio, 1, L"Widescreen (16:9)");
            vsync = view::field(Page::Display, L"VSync", 119, 357);
            item(vsync, 0, L"Fast (no tearing, no waiting)");
            item(vsync, 1, L"On (waits for the screen)");
            item(vsync, 2, L"Off (tearing allowed)");
            display_hint = view::label(Page::Display, L"", 376, 405, 548, 80);

            picture_look = view::field(Page::Picture, L"Picture look", 112, 177);
            item(picture_look, 5, L"Sharp + smooth edges");
            item(picture_look, 4, L"Sharp");
            item(picture_look, 0, L"Crisp");
            item(picture_look, 1, L"Crisp + smooth edges");
            item(picture_look, 2, L"Soft");
            item(picture_look, 3, L"Soft + smooth edges");
            sharp_2d = view::field(Page::Picture, L"Text and menus", 117, 222);
            item(sharp_2d, 0, L"Soft");
            item(sharp_2d, 1, L"Sharp");
            item(sharp_2d, 2, L"Sharpest");
            fps_counter = view::field(Page::Picture, L"FPS counter", 120, 267);
            item(fps_counter, 0, L"Off");
            item(fps_counter, 1, L"Frame rates");
            item(fps_counter, 2, L"Rates and frame times");
            hdr = view::field(Page::Picture, L"HDR", 124, 312);
            item(hdr, 0, L"Off");
            item(hdr, 1, L"On (needs Windows' Use HDR)");
            hdr_paper = view::field(Page::Picture, L"HDR paper white", 125, 357);
            item(hdr_paper, 0, L"Windows' SDR brightness");
            for (int n : papers) if (n) item(hdr_paper, n, (std::to_wstring(n) + L" nits").c_str());
            hdr_peak = view::field(Page::Picture, L"HDR highlights", 126, 402);
            item(hdr_peak, 0, L"Not raised");
            for (int n : peaks) if (n) item(hdr_peak, n, (L"Up to " + std::to_wstring(n) + L" nits").c_str());
            view::label(Page::Picture, L"During play, F1 opens the quick menu with the same settings.", 376, 446, 548, 28);

            view::label(Page::Game,
                        L"The game saves to a PlayStation 2 memory card file. F5 makes a quick save of the "
                        L"whole game and F8 loads it.",
                        376, 132, 548, 62);
            saves_button = view::button(Page::Game, L"Open saves folder", 123, 375, 206, 222, 38);
            view::label(Page::Game,
                        L"During play:  F1 quick menu  ·  F2 picture look  ·  F5 quick save  ·  F8 quick load  ·  "
                        L"F9 problem report  ·  F11 or Alt+Enter full screen",
                        376, 268, 548, 62);
            game_hint = view::label(Page::Game, L"", 376, 421, 548, 35);

            dead_zone = view::field(Page::Controls, L"Stick dead zone", 121, 177);
            item(dead_zone, 0, L"The game's own");
            for (int z : zones)
                if (z) item(dead_zone, z, (std::to_wstring(z) + L"%").c_str());
            button_prompts = view::field(Page::Controls, L"Button prompts", 127, 222);
            item(button_prompts, 0, L"Automatic (as your controller)");
            item(button_prompts, 1, L"The game's own");
            item(button_prompts, 2, L"PlayStation");
            item(button_prompts, 3, L"Xbox");
            item(button_prompts, 4, L"Nintendo Switch");
            view::label(Page::Controls,
                        L"A controller works as soon as it is plugged in. The keys and mouse buttons for each "
                        L"button of the game's controller are lines in keys.ini.",
                        376, 274, 544, 62);
            keys_button = view::button(Page::Controls, L"Edit keys…", 108, 375, 344, 240, 44);
            controls_hint = view::label(Page::Controls, L"", 376, 406, 543, 56);

            change_folder = view::button(Page::Build, L"Choose installation folder…", 107, 375, 140, 270, 38);
            alternate_disc = view::button(Page::Build, L"Set up from disc…", 151, 653, 140, 285, 38);
            check_update = view::button(Page::Build, L"Check for Updates…", 104, 375, 202, 270, 38);
            rebuild_game = view::button(Page::Build, L"Rebuild game", 109, 653, 202, 285, 38);
            log_button = view::button(Page::Build, L"Open Log", 102, 375, 270, 270, 38);
            view::button(Page::Build, L"Setup Guide", 101, 653, 270, 285, 38);
            view::label(Page::Build,
                        L"Rebuild game compiles the vector programs recorded while you played into the game, "
                        L"which makes those scenes run faster.",
                        376, 330, 562, 60);
            automatic_updates = view::checkbox(Page::Build, L"Check for launcher updates automatically", 105, 376, 404, 562);
            read_settings();
            view::layout();
            refresh();
            return 0;
        }
        case WM_SIZE:
            view::layout();
            return 0;
        case WM_PAINT:
            view::paint();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINTCLIENT:
            view::paint(reinterpret_cast<HDC>(wp));
            return 0;
        case WM_DRAWITEM:
            if (lp && view::draw_item(*reinterpret_cast<DRAWITEMSTRUCT *>(lp)))
                return TRUE;
            break;
        case WM_MEASUREITEM: {
            auto m = reinterpret_cast<MEASUREITEMSTRUCT *>(lp);
            if (m && m->CtlType == ODT_COMBOBOX) {
                m->itemHeight = 25;
                return TRUE;
            }
            break;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORLISTBOX:
            return view::colors(reinterpret_cast<HDC>(wp), reinterpret_cast<HWND>(lp));
        case WM_DPICHANGED: {
            const RECT &r = *reinterpret_cast<const RECT *>(lp);
            SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto limits = reinterpret_cast<MINMAXINFO *>(lp);
            MONITORINFO m{sizeof(m)};
            GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &m);
            const int dpi = view::window_dpi(h);
            limits->ptMinTrackSize.x = std::min<LONG>(MulDiv(740, dpi, 96), m.rcWork.right - m.rcWork.left);
            limits->ptMinTrackSize.y = std::min<LONG>(MulDiv(455, dpi, 96), m.rcWork.bottom - m.rcWork.top);
            return 0;
        }
        case WM_SETTINGCHANGE:
            if (main_window)
                view::theme_changed();
            break;
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU && (lp == 'o' || lp == 'O')) {
                POINT p{0, 0};
                ClientToScreen(h, &p);
                TrackPopupMenu(options, TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0, h, nullptr);
                return 0;
            }
            break;
        case WM_COMMAND:
            if (LOWORD(wp) >= view::Home && LOWORD(wp) <= view::Picture) {
                show_page(LOWORD(wp));
                return 0;
            }
            if (LOWORD(wp) == IDCANCEL && view::current_page() != Page::Home) {
                view::change_page(Page::Home);
                SetFocus(IsWindowEnabled(action) ? action : choose_disc);
                return 0;
            }
            if (LOWORD(wp) == IDOK) click();
            if (LOWORD(wp) == 101) {
                if (standalone)
                    MessageBoxW(h,
                                L"Select Choose ISO… and open the .iso image made from your own Mega Man X8 (USA) "
                                L"disc (SLUS-20960).\n\n"
                                L"Choose a writable folder. Portable keeps the game and saves together. Standard "
                                L"adds a Start menu shortcut and stores your saves in your Windows profile.\n\n"
                                L"Allow about 2 GB beyond the disc image and internet access for the first build, "
                                L"which takes around ten minutes. "
                                L"If the game is already installed, select Use existing installation… on Home.",
                                L"Setup Guide", MB_OK | MB_ICONINFORMATION);
                else
                    open_text(h, source / L"README.md");
            }
            if (LOWORD(wp) == 102) open_text(h, log_path);
            if (LOWORD(wp) == 123 && !standalone) {
                fs::create_directories(user / L"Memory Cards");
                ShellExecuteW(h, L"open", user.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            if (LOWORD(wp) == 108 && !standalone && !child && !reserved) {
                keys_text();
                open_text(h, keys_file());
            }
            if (LOWORD(wp) == 109 && !child && !reserved && ready(region)) click(false, true, region);
            if (LOWORD(wp) == 103 && !managed && !child && !reserved) {
                if (standalone) {
                    auto installed = bundle::install(L"Existing");
                    if (!installed.empty()) {
                        bundle::open_launcher(installed);
                        DestroyWindow(h);
                    }
                } else click(false, true);
            }
            if (LOWORD(wp) == 104 && !managed && !child && !reserved) {
                if (!updates::configured()) {
                    if (reinterpret_cast<INT_PTR>(ShellExecuteW(h, L"open", MMX8_RELEASES_W, nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
                        refresh(L"Open the project's Releases page on GitHub in a browser to check for updates.");
                }
                else if (install_location()) updates::check(h, true);
            }
            if (LOWORD(wp) == 105 && updates::configured()) {
                updates::set_automatic(!updates::automatic());
                if (!updates::automatic()) updates::cancel();
                refresh();
            }
            if (LOWORD(wp) == 106 || LOWORD(wp) == 151)
                click(true);
            if (LOWORD(wp) == 107 && !child && !reserved && install_location({}, true, true)) {
                read_settings();
                refresh();
            }
            if (HIWORD(wp) == CBN_SELCHANGE && !child && !standalone) {
                if (LOWORD(wp) == 110) {
                    fs::create_directories(user);
                    if (!WritePrivateProfileStringW(L"Launcher", L"Fullscreen", selected(window_mode) ? L"1" : L"0", launcher_file().c_str()))
                        throw std::runtime_error("Windows could not save the setting to the game folder.");
                }
                if (LOWORD(wp) == 111 || LOWORD(wp) == 112 || LOWORD(wp) == 113 || LOWORD(wp) == 117 || LOWORD(wp) == 118 ||
                    (LOWORD(wp) >= 119 && LOWORD(wp) <= 121) || (LOWORD(wp) >= 124 && LOWORD(wp) <= 127)) store_settings();
            }
            return 0;
        case WM_APP + 1:
            if (!standalone && !install_location()) return 0;
            if (!pending_disc.empty()) click(true, false, pending_disc);
            else if (!managed && !standalone && !ready(region) && !previous.empty() && !fs::exists(root / L"setup.log"))
                click(false, true);
            if (IsWindow(h) && !child && !standalone) updates::check(h, false);
            return 0;
        case WM_COPYDATA: {
            auto packet = reinterpret_cast<const COPYDATASTRUCT*>(lp);
            if (packet->dwData != 1 || !packet->lpData || packet->cbData > 65536 || packet->cbData < sizeof(wchar_t) ||
                packet->cbData % sizeof(wchar_t) || child || reserved) return FALSE;
            auto str = static_cast<const wchar_t*>(packet->lpData);
            std::wstring path(str, packet->cbData / sizeof(wchar_t));
            if (path.back() != L'\0') return FALSE;
            path.pop_back();
            if (path.find(L'\0') != std::wstring::npos || !fs::path(path).is_absolute() || !fs::is_regular_file(path)) return FALSE;
            pending_disc = path;
            PostMessageW(h, WM_APP + 2, 0, 0);
            return TRUE;
        }
        case WM_APP + 2:
            click(true, false, pending_disc);
            return 0;
        case updates::reserve_install:
            if (child || !updates::owns_check(static_cast<DWORD>(wp))) return FALSE;
            reserved = true;
            refresh(L"Installing the launcher update…");
            SetTimer(h, 2, 500, nullptr);
            return TRUE;
        case updates::installer_started:
            if (reserved && updates::owns_check(static_cast<DWORD>(wp))) DestroyWindow(h);
            return 0;
        case WM_TIMER:
            if (wp == 2) {
                if (!updates::running()) { KillTimer(h, 2); reserved = false; refresh(); }
                return 0;
            }
            if (child && WaitForSingleObject(child, 0) == WAIT_OBJECT_0) {
                DWORD code = finish();
                KillTimer(h, 1);
                ShowWindow(h, SW_RESTORE);
                read_settings();
                refresh(code ? L"The process stopped. Open Log for the error." :
                        preparing ? L"Setup complete. Select Play." : nullptr);
                if (code && preparing) build_progress(true);
                updates::check(h, false);
            } else if (child && preparing) build_progress();
            return 0;
        case WM_CLOSE:
            if (child && !preparing) { ShowWindow(h, SW_MINIMIZE); return 0; }
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            if (options)
                DestroyMenu(options);
            view::destroy();
            updates::cancel();
            if (setup_job) { CloseHandle(setup_job); setup_job = nullptr; }
            PostQuitMessage(0);
            return 0;
        }
    } catch (const std::exception& e) { MessageBoxA(h, e.what(), "Mega Man X8 Recomp", MB_ICONERROR); }
    return DefWindowProcW(h, msg, wp, lp);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    int n = 0;
    auto raw = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!raw) return 1;
    std::vector<std::wstring> args(raw + 1, raw + n);
    LocalFree(raw);
    try {
        paths();
        if (managed && !args.empty() && (args[0] == L"--apply-update" || args[0] == L"--install" ||
                args[0] == L"--check-release" || args[0] == L"/S")) {
            std::fprintf(stderr, "RecompLauncher manages this installation and its updates.\n");
            return 2;
        }
        if (args.size() == 5 && args[0] == L"--apply-update" && (args[1] == L"Portable" || args[1] == L"Standard") &&
            fs::path(args[2]).is_absolute()) {
            // The portable launcher and the updater DLL may both be locked until these processes exit.
            for (size_t i : {3, 4}) {
                DWORD pid = std::stoul(args[i]);
                HANDLE old = OpenProcess(SYNCHRONIZE, FALSE, pid);
                if (!old && GetLastError() == ERROR_INVALID_PARAMETER) continue;
                if (!old) throw std::runtime_error("Windows could not wait for the open launcher to exit.");
                DWORD result = WaitForSingleObject(old, 30000);
                CloseHandle(old);
                if (result != WAIT_OBJECT_0) throw std::runtime_error("Close the running launcher and retry the update.");
            }
            bundle::open_launcher(bundle::install(args[1], args[2]));
            return 0;
        }
        if (args.size() == 4 && args[0] == L"--check-release")
            return updates::worker(reinterpret_cast<HWND>(std::stoull(args[1])), args[2] == L"manual", std::stoul(args[3]));
        if (args.size() == 3 && args[0] == L"--install" && (args[1] == L"Portable" || args[1] == L"Standard") &&
            fs::path(args[2]).is_absolute())
            return bundle::install(args[1], args[2]).empty() ? 1 : 0;
        find_previous(root.parent_path(), previous);
        if (!previous_installations.empty() && previous_installations != root.parent_path())
            find_previous(previous_installations, previous);
        if (managed && !args.empty() && args[0] == L"--prepare-content") return managed_prepare(args);
        if (managed && !args.empty() && args[0] == L"--play") return managed_play(args);
        if (args.size() == 2 && args[0] == L"--setup-disc") pending_disc = fs::absolute(args[1]);
        else if (!args.empty()) {
            if (args[0] == L"--prepare" && args.size() == 2) start(setup(args[1]), true);
            else if (args[0] == L"--update-game" && ready(region) && args.size() == 1) return 0;
            else if (args[0] == L"--update-game" && !previous.empty() && args.size() == 1) start(setup(previous, true), true);
            else if (args[0] == L"--verify" && args.size() == 1) start(game(true), false, true);
            else throw std::runtime_error("Use --prepare IMAGE for first setup, --update-game to rebuild an installation, or --verify.");
            WaitForSingleObject(child, INFINITE);
            return int(finish());
        }
        if (pending_disc.empty() && !portable && open_installed_version()) return 0;
        std::wstring window_class = L"MegaManX8RecompLauncher";
        if (portable) {
            auto folder = source.parent_path().wstring();
            CharLowerBuffW(folder.data(), static_cast<DWORD>(folder.size()));
            window_class += L".Portable." + std::to_wstring(std::hash<std::wstring>{}(folder));
        }
        HANDLE single = CreateMutexW(nullptr, FALSE, (L"Local\\" + window_class).c_str());
        if (!single || GetLastError() == ERROR_ALREADY_EXISTS) {
            if (auto other = FindWindowW(window_class.c_str(), nullptr)) {
                ShowWindow(other, SW_RESTORE); SetForegroundWindow(other);
                if (!pending_disc.empty()) {
                    auto path = pending_disc.wstring();
                    COPYDATASTRUCT packet{1, static_cast<DWORD>((path.size()+1)*sizeof(wchar_t)), path.data()};
                    SendMessageTimeoutW(other, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&packet), SMTO_ABORTIFHUNG, 2000, nullptr);
                }
            }
            return 0;
        }
        view::enable_dpi();
        WNDCLASSEXW wc{sizeof(wc)};
        wc.lpfnWndProc = window_proc;
        wc.hInstance = instance;
        auto window_icon = [&](int width, int height) {
            return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                 GetSystemMetrics(width), GetSystemMetrics(height), LR_SHARED));
        };
        wc.hIcon = window_icon(SM_CXICON, SM_CYICON);
        wc.hIconSm = window_icon(SM_CXSMICON, SM_CYSMICON);
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hbrBackground = nullptr;
        wc.lpszClassName = window_class.c_str();
        if (!RegisterClassExW(&wc)) return 1;
        const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
        const RECT r = view::initial_bounds(style);
        auto h = CreateWindowW(wc.lpszClassName, L"Mega Man X8 Recomp " MMX8_VERSION_W, style, r.left, r.top,
                               r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance, nullptr);
        if (!h) return 1;
        ShowWindow(h, show);
        PostMessageW(h, WM_APP + 1, 0, 0);
        SetFocus(IsWindowEnabled(action) ? action : choose_disc);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && msg.hwnd) {
                wchar_t cls[16]{};
                GetClassNameW(msg.hwnd, cls, 16);
                if (_wcsicmp(cls, L"BUTTON") == 0) {
                    SendMessageW(msg.hwnd, BM_CLICK, 0, 0);
                    continue;
                }
            }
            if (!IsDialogMessageW(h, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        }
        return 0;
    } catch (const std::exception& e) {
        if (args.empty() || (!managed && (args[0] == L"--setup-disc" || args[0] == L"--apply-update" || args[0] == L"/S")))
            MessageBoxA(nullptr, e.what(), "Mega Man X8 Recomp", MB_ICONERROR);
        else std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
