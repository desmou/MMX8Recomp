#include "settings.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace core {
namespace {
std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}
std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
std::vector<std::string_view> rows_of(std::string_view text) {
    std::vector<std::string_view> rows;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        rows.push_back(text.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos));
        pos = end == std::string_view::npos ? text.size() : end + 1;
    }
    return rows;
}
std::vector<std::string_view> words(std::string_view list) {
    std::vector<std::string_view> out;
    while (!list.empty()) {
        auto bar = list.find('|');
        out.push_back(list.substr(0, bar));
        if (bar == std::string_view::npos) break;
        list.remove_prefix(bar + 1);
    }
    return out;
}
// A file's value as it is compared with the choices: squashed in the game's file, as written (lower case) in launcher.ini.
std::string normal(Store store, std::string_view value) { return store == Store::Keys ? squash(value) : lower(trim(value)); }
bool all_digits(std::string_view s) { return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); }

// The value a file's text gives a setting, or empty when it gives none the setting knows.
std::string value_from(const Setting& s, std::string_view found) {
    if (found.empty()) return {};
    auto v = normal(s.store, found);
    // (a unit after a number, "200 nits", is taken off before anything is compared, as the 1.1.0 launcher did)
    const auto suffix = normal(s.store, s.other.suffix);
    if (!suffix.empty() && v.size() >= suffix.size() && v.ends_with(suffix)) v.resize(v.size() - suffix.size());
    for (const auto& c : s.choices) {
        if (normal(s.store, c.value) == v) return std::string(c.value);
        for (auto w : words(c.reads))
            if (normal(s.store, w) == v) return std::string(c.value);
    }
    if (!s.other.most) return {};
    std::string_view number = v;
    int n;
    if (s.other.digits) {
        if (!all_digits(number) || number.size() > static_cast<size_t>(s.other.digits)) return {};
        n = std::atoi(std::string(number).c_str());
    } else {
        n = std::atoi(std::string(number).c_str());
    }
    if (n < s.other.least || n > s.other.most) return {};
    if (s.other.cap && n > s.other.cap) n = s.other.cap;
    auto text = std::to_string(n);
    for (const auto& c : s.choices)
        if (c.value == text) return std::string(c.value);
    return text;
}
}

std::string squash(std::string_view text) {
    std::string out;
    for (unsigned char c : text)
        if (std::isalnum(c)) out += static_cast<char>(std::tolower(c));
    return out;
}

std::string line_value(std::string_view text, std::string_view name) {
    std::string found;
    for (auto row : rows_of(text)) {
        row = trim(row);
        if (row.empty() || row[0] == '#' || row[0] == ';' || row[0] == '[') continue;
        if (auto hash = row.find(" #"); hash != std::string_view::npos) row = trim(row.substr(0, hash));
        auto eq = row.find('=');
        if (eq != std::string_view::npos && squash(row.substr(0, eq)) == name) found = std::string(trim(row.substr(eq + 1)));
    }
    return found;
}

std::string with_line(std::string_view text, std::string_view name, std::string_view line) {
    auto rows = rows_of(text);
    int found = -1;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        auto t = trim(rows[i]);
        auto eq = t.find('=');
        if (eq != std::string_view::npos && t[0] != '#' && t[0] != ';' && squash(t.substr(0, eq)) == name) found = i;
    }
    std::string out;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        if (i == found) {
            out += line;
            if (!rows[i].empty() && rows[i].back() == '\r') out += '\r';
        } else {
            out += rows[i];
        }
        out += '\n';
    }
    if (found < 0) {
        out += line;
        out += '\n';
    }
    return out;
}

int choice_of(const Setting& s, std::string_view value) {
    for (size_t i = 0; i < s.choices.size(); ++i)
        if (s.choices[i].value == value) return static_cast<int>(i);
    return -1;
}

Values defaults(std::span<const Setting> settings, const Screen& screen, int lines) {
    Values v;
    for (const auto& s : settings) {
        std::string value(s.choices[s.standard].value);
        if (s.automatic == Automatic::Scale && screen.width > 0 && screen.height > 0 && lines > 0) {
            const int fit = std::min(screen.height, screen.width * 3 / 4);
            const auto scale = std::to_string(std::clamp((fit + lines - 1) / lines, 1, 6));
            if (choice_of(s, scale) >= 0) value = scale;
        }
        if (s.automatic == Automatic::Rate && screen.hz > 0)
            for (int rate : {120, 180, 240})
                if (screen.hz >= rate - 5 && screen.hz <= rate + 5 && choice_of(s, std::to_string(rate)) >= 0)
                    value = std::to_string(rate);
        v.value.push_back(value);
    }
    return v;
}

Values read(std::span<const Setting> settings, std::string_view keys_text, std::string_view launcher_text, const Values& base) {
    Values v = base;
    for (size_t i = 0; i < settings.size(); ++i) {
        const auto& s = settings[i];
        auto found = s.store == Store::Keys ? line_value(keys_text, squash(s.key)) : ini_value(launcher_text, s.key);
        if (auto value = value_from(s, found); !value.empty()) v.value[i] = value;
    }
    return v;
}

std::string write_keys(std::span<const Setting> settings, std::string text, const Values& was, const Values& now) {
    for (size_t i = 0; i < settings.size(); ++i) {
        const auto& s = settings[i];
        if (s.store != Store::Keys || was.value[i] == now.value[i]) continue;
        text = with_line(text, squash(s.key), std::string(s.key) + " = " + now.value[i]);
    }
    return text;
}

std::string write_launcher(std::span<const Setting> settings, std::string_view text, const Values& v, bool crlf) {
    std::string out(text);
    for (size_t i = 0; i < settings.size(); ++i)
        if (settings[i].store == Store::Launcher) out = with_ini(out, settings[i].key, v.value[i], crlf);
    return out;
}

std::string label_of(const Setting& s, std::string_view value) {
    for (const auto& c : s.choices)
        if (c.value == value) return std::string(c.label);
    std::string label(s.other.label);
    if (auto at = label.find("{}"); at != std::string::npos) label.replace(at, 2, value);
    return label;
}

std::string ini_value(std::string_view text, std::string_view key) {
    const auto wanted = lower(key);
    for (auto row : rows_of(text)) {
        row = trim(row);
        if (row.empty() || row[0] == '#' || row[0] == ';' || row[0] == '[') continue;
        auto eq = row.find('=');
        if (eq != std::string_view::npos && lower(trim(row.substr(0, eq))) == wanted) return std::string(trim(row.substr(eq + 1)));
    }
    return {};
}

std::string with_ini(std::string_view text, std::string_view key, std::string_view value, bool crlf) {
    const char* end = crlf ? "\r\n" : "\n";
    const auto wanted = lower(key);
    auto rows = rows_of(text);
    std::string out;
    bool done = false;
    for (auto row : rows) {
        auto t = trim(row);
        auto eq = t.find('=');
        const bool cr = !row.empty() && row.back() == '\r';
        if (!done && !t.empty() && t[0] != '#' && t[0] != ';' && t[0] != '[' && eq != std::string_view::npos &&
            lower(trim(t.substr(0, eq))) == wanted) {
            out += std::string(trim(t.substr(0, eq))) + "=" + std::string(value) + (cr ? "\r" : "");
            done = true;
        } else {
            out += row;
        }
        out += '\n';
    }
    if (!done) {
        if (rows.empty()) out = std::string("[Launcher]") + end;
        out += std::string(key) + "=" + std::string(value) + end;
    }
    return out;
}

std::vector<std::string> game_arguments(std::span<const Setting> settings, const Values& v) {
    std::vector<std::string> args;
    std::string features;
    for (size_t i = 0; i < settings.size(); ++i) {
        const auto& s = settings[i];
        if (s.store != Store::Launcher) continue;
        const int c = choice_of(s, v.value[i]);
        if (c < 0) continue;
        for (auto a : words(s.choices[c].args))
            if (!a.empty()) args.emplace_back(a);
        if (!s.choices[c].feature.empty()) {
            if (!features.empty()) features += ',';
            features += s.choices[c].feature;
        }
    }
    if (!features.empty()) {
        args.emplace_back("--features");
        args.push_back(features);
    }
    return args;
}

std::string apply_play(std::span<const Setting> settings, std::span<const std::string> args, Values& kept, Values& run,
                       bool linux_launcher, std::vector<std::string>& ignored) {
    for (const auto& arg : args) {
        bool known = false;
        for (size_t i = 0; i < settings.size() && !known; ++i) {
            const auto& s = settings[i];
            std::string option = "--" + std::string(s.name);
            std::replace(option.begin(), option.end(), '_', '-');
            for (const auto& c : s.choices) {
                for (auto w : words(c.play.empty() ? c.value : c.play)) {
                    const bool match = w.starts_with("--") ? arg == w : arg == option + "=" + std::string(w);
                    if (!match) continue;
                    known = true;
                    if (linux_launcher && !s.linux_too) {
                        ignored.push_back(arg);
                    } else {
                        run.value[i] = std::string(c.value);
                        if (s.play_kept) kept.value[i] = std::string(c.value);
                    }
                    break;
                }
                if (known) break;
            }
        }
        if (!known) return arg;
    }
    return {};
}
}
