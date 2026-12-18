"""A game's profile, release/game.json: everything the shared launcher says or draws that belongs to one game.

The launcher's tools call use(<game repository>) first; the C++ launcher reads the profile as game.h (header()), and the
Windows installer and the Linux launcher are templates whose @@NAME@@ tokens it fills (render()). README.md describes
each key.
"""
import json
from pathlib import Path
import re

PROFILE = "release/game.json"
# The shared launcher inside a game's repository: a copy of one commit of desmou/recomp-launcher (scripts/update_launcher.py).
VENDOR = "src/recomp-launcher"

_root = None
_game = None

TEXT = ("app", "title", "disc", "region", "serial", "system", "repository", "files", "id", "env", "short", "names",
        "game_dir", "build_dir", "memory_card")
PATTERNS = {
    # The app's name is also its folder's and its program's, and stands in single quotes in the installer.
    "app": r"[A-Za-z0-9][A-Za-z0-9 &.-]*[A-Za-z0-9]",
    "title": r"[A-Za-z0-9][A-Za-z0-9 :&.-]*[A-Za-z0-9]",
    "disc": r"[A-Za-z0-9][A-Za-z0-9 :&.()-]*[A-Za-z0-9)]",
    "region": r"[A-Za-z]+",
    "serial": r"[A-Z]{4}-[0-9]{5}",
    "system": r"[A-Za-z0-9][A-Za-z0-9 ]*[A-Za-z0-9]",
    "repository": r"[A-Za-z0-9-]+/[A-Za-z0-9._-]+",
    "files": r"[A-Za-z0-9][A-Za-z0-9-]*[A-Za-z0-9]",
    "id": r"[a-z0-9][a-z0-9-]*[a-z0-9]",
    "env": r"[A-Z][A-Z0-9]*",
    "short": r"[a-z][a-z0-9]*",
    "names": r"[A-Za-z][A-Za-z0-9]*",
    "game_dir": r"games/[a-z0-9_]+",
    "build_dir": r"build/[a-z0-9_-]+",
    "memory_card": r"[a-z0-9_]+\.ps2",
}
# The launcher's colours. Opaque ones are #rrggbb (GDI); the drawn artwork's carry their opacity first, #aarrggbb (GDI+).
OPAQUE = ("background", "panel", "input", "white", "secondary", "accent", "action", "action_pressed", "action_hover", "ink",
          "card_rule", "frame_edge", "field_edge", "sidebar_rule", "logo_mark", "footer", "footer_rule", "disabled_text",
          "disabled_accent", "nav_current", "nav_pressed", "nav_hover", "nav_rest", "nav_rule", "button_edge")
TRANSLUCENT = ("hero_from", "hero_to", "hero_dots", "hero_grid", "hero_rows", "halo", "halo_edge", "ring", "ring_light",
               "ring_red", "tick_major", "tick_minor", "callout_line", "callout_dot", "callout_low", "sidebar_from",
               "sidebar_to", "sidebar_corner", "sidebar_stripes")
PAGES = {"Display": 1, "Controls": 2}


def use(root):
    """Read and check the profile of the game repository at root; the launcher's tools use it from then on."""
    global _root, _game
    root = Path(root).resolve()
    _game = check(json.loads((root / PROFILE).read_text(encoding="utf-8")))
    _root = root
    return _game


def root():
    if _root is None:
        raise RuntimeError("recomp_profile.use(<game repository>) comes first")
    return _root


def game():
    if _game is None:
        raise RuntimeError("recomp_profile.use(<game repository>) comes first")
    return _game


def _color(value, translucent, where):
    if not isinstance(value, str) or not re.fullmatch(r"#[0-9a-f]{8}" if translucent else r"#[0-9a-f]{6}", value):
        raise ValueError(f"{PROFILE}: {where} must be {'#aarrggbb' if translucent else '#rrggbb'} in lower case")
    return value


def _points(value, where, least, most):
    if (not isinstance(value, list) or not least <= len(value) <= most
            or any(not isinstance(p, list) or len(p) != 2 or any(not isinstance(n, (int, float)) or isinstance(n, bool) for n in p)
                   for p in value)):
        raise ValueError(f"{PROFILE}: {where} must be {least} to {most} [x, y] points")
    return value


def _number(value):
    return isinstance(value, (int, float)) and not isinstance(value, bool)


def _text(value, where, pattern=r"[^\x00-\x1f\"\\@$`]+"):
    if not isinstance(value, str) or not re.fullmatch(pattern, value):
        raise ValueError(f"{PROFILE}: {where} is missing or has characters the launcher cannot carry")
    return value


def check(profile):
    """The profile as read, once every key the launcher needs is there and well formed."""
    if not isinstance(profile, dict):
        raise ValueError(f"{PROFILE} must hold one object")
    known = set(TEXT) | {"scripts", "linux_scripts", "picture", "display_hint", "options", "art", "disc_formats",
                         "build_time", "documents"}
    if set(profile) - known:
        raise ValueError(f"{PROFILE}: unknown keys {sorted(set(profile) - known)}")
    for key in TEXT:
        _text(profile.get(key), key, PATTERNS[key])
    for key in ("scripts", "linux_scripts"):
        names = profile.get(key)
        if (not isinstance(names, list) or not names
                or any(not isinstance(n, str) or not re.fullmatch(r"scripts/[A-Za-z0-9_.-]+", n) for n in names)):
            raise ValueError(f"{PROFILE}: {key} must list files under scripts/")
    for name in ("scripts/prepare_windows.ps1", "scripts/build_game.sh"):
        if name not in profile["scripts"]:
            raise ValueError(f"{PROFILE}: scripts must name {name}")
    if "scripts/prepare_linux.sh" not in profile["linux_scripts"]:
        raise ValueError(f"{PROFILE}: linux_scripts must name scripts/prepare_linux.sh")
    picture = profile.get("picture")
    if (not isinstance(picture, dict) or set(picture) != {"lines", "sizes", "ultrawide"}
            or not isinstance(picture["lines"], int) or not 100 <= picture["lines"] <= 1000
            or not isinstance(picture["ultrawide"], bool)
            or not isinstance(picture["sizes"], list) or len(picture["sizes"]) != 6):
        raise ValueError(f"{PROFILE}: picture needs lines (one picture's height), ultrawide (true or false) and six sizes")
    for n, label in enumerate(picture["sizes"]):
        _text(label, f"picture.sizes[{n}]")
    _text(profile.get("display_hint"), "display_hint")
    if profile.get("disc_formats") not in (["iso"], ["cue", "bin", "iso"]):
        raise ValueError(f"{PROFILE}: disc_formats is [\"iso\"], or [\"cue\", \"bin\", \"iso\"] when setup reads a CUE and its BIN")
    _text(profile.get("build_time"), "build_time", r"[a-z][a-z ]*[a-z]")
    documents = profile.get("documents", [])
    if (not isinstance(documents, list) or len(set(documents)) != len(documents)
            or any(not isinstance(n, str) or not re.fullmatch(r"(tests/)?[A-Za-z0-9_.-]+\.(md|py|txt)", n) for n in documents)):
        raise ValueError(f"{PROFILE}: documents lists files the release archives carry beside README.md, at the top or in tests/")
    options = profile.get("options")
    if not isinstance(options, list):
        raise ValueError(f"{PROFILE}: options must be a list (empty for none)")
    seen = set()
    for n, option in enumerate(options):
        where = f"options[{n}]"
        if not isinstance(option, dict) or not {"name", "label", "page", "default", "choices"} <= set(option) <= {
                "name", "label", "page", "default", "choices", "menu"}:
            raise ValueError(f"{PROFILE}: {where} needs name, label, page, default and choices (menu is optional)")
        _text(option["name"], f"{where}.name", r"[a-z][a-z0-9]*(_[a-z0-9]+)*")
        _text(option["label"], f"{where}.label")
        if option["name"] in seen or option["page"] not in PAGES or option["default"] not in ("on", "off"):
            raise ValueError(f"{PROFILE}: {where} repeats a name, or its page or default is not one the launcher has")
        seen.add(option["name"])
        choices = option["choices"]
        if (not isinstance(choices, list) or len(choices) != 2 or any(not isinstance(c, list) or len(c) != 2 for c in choices)
                or sorted(c[0] for c in choices) != ["off", "on"]):
            raise ValueError(f"{PROFILE}: {where}.choices must be [\"on\", label] and [\"off\", label], in the order shown")
        for value, label in choices:
            _text(label, f"{where}.choices")
        if "menu" in option:
            _text(option["menu"], f"{where}.menu")
    if sum(o["page"] == "Display" for o in options) > 1 or sum(o["page"] == "Controls" for o in options) > 2:
        raise ValueError(f"{PROFILE}: the Display page has room for one option and the Controls page for two")
    art = profile.get("art")
    if not isinstance(art, dict) or set(art) != {"title", "recomp", "colors", "emblem", "hero", "icon"}:
        raise ValueError(f"{PROFILE}: art needs title, recomp, colors, emblem, hero and icon")
    if art["recomp"] not in ("large", "small"):
        raise ValueError(f"{PROFILE}: art.recomp is large (the title's third line) or small (a line in the kicker's type)")
    if not isinstance(art["title"], list) or len(art["title"]) != 2:
        raise ValueError(f"{PROFILE}: art.title is the two lines above RECOMP")
    for n, words in enumerate(art["title"]):
        _text(words, f"art.title[{n}]")
    colors = art["colors"]
    if not isinstance(colors, dict) or set(colors) != set(OPAQUE) | set(TRANSLUCENT):
        missing, extra = sorted((set(OPAQUE) | set(TRANSLUCENT)) - set(colors or {})), sorted(set(colors or {}) - set(OPAQUE) - set(TRANSLUCENT))
        raise ValueError(f"{PROFILE}: art.colors lacks {missing} or has unknown {extra}")
    for key in OPAQUE:
        _color(colors[key], False, f"art.colors.{key}")
    for key in TRANSLUCENT:
        _color(colors[key], True, f"art.colors.{key}")
    emblem = art["emblem"]
    if not isinstance(emblem, dict) or not {"shapes", "lines"} <= set(emblem) <= {"shapes", "lines", "origin"} or not emblem["shapes"]:
        raise ValueError(f"{PROFILE}: art.emblem needs shapes and lines (and may give the origin its points are drawn around)")
    if "origin" in emblem:
        _points([emblem["origin"]], "art.emblem.origin", 1, 1)
    for n, item in enumerate(emblem["shapes"]):
        if not isinstance(item, dict) or set(item) != {"color", "points"}:
            raise ValueError(f"{PROFILE}: art.emblem.shapes[{n}] needs color and points")
        _color(item["color"], True, f"art.emblem.shapes[{n}].color")
        _points(item["points"], f"art.emblem.shapes[{n}].points", 3, 8)
    for n, item in enumerate(emblem["lines"]):
        if (not isinstance(item, dict) or set(item) != {"color", "width", "points"}
                or not isinstance(item["width"], (int, float)) or not 0 < item["width"] <= 10):
            raise ValueError(f"{PROFILE}: art.emblem.lines[{n}] needs color, width and points")
        _color(item["color"], True, f"art.emblem.lines[{n}].color")
        _points(item["points"], f"art.emblem.lines[{n}].points", 2, 2)
    hero = art["hero"]
    if not isinstance(hero, dict) or set(hero) != {"angle", "emblems", "backdrop"}:
        raise ValueError(f"{PROFILE}: art.hero needs angle (of the background's gradient), emblems and backdrop")
    if not isinstance(hero["angle"], (int, float)) or isinstance(hero["angle"], bool) or not 0 <= hero["angle"] < 360:
        raise ValueError(f"{PROFILE}: art.hero.angle is in degrees, 0 to 360")
    if (not isinstance(hero["emblems"], list) or not 1 <= len(hero["emblems"]) <= 6
            or any(not isinstance(e, list) or len(e) != 4 or any(not _number(v) for v in e) or not 0 < e[2] <= 10
                   for e in hero["emblems"])):
        raise ValueError(f"{PROFILE}: art.hero.emblems lists one to six [x, y, size, angle], drawn in that order")
    if not isinstance(hero["backdrop"], list):
        raise ValueError(f"{PROFILE}: art.hero.backdrop lists shapes drawn behind the grid (empty for none)")
    for n, item in enumerate(hero["backdrop"]):
        if not isinstance(item, dict) or set(item) != {"color", "points"}:
            raise ValueError(f"{PROFILE}: art.hero.backdrop[{n}] needs color and points")
        _color(item["color"], True, f"art.hero.backdrop[{n}].color")
        _points(item["points"], f"art.hero.backdrop[{n}].points", 3, 32)
    icon = art["icon"]
    if not isinstance(icon, list) or not icon:
        raise ValueError(f"{PROFILE}: art.icon lists the icon's facets")
    for n, item in enumerate(icon):
        if not isinstance(item, dict) or set(item) != {"color", "points"}:
            raise ValueError(f"{PROFILE}: art.icon[{n}] needs color and points")
        _color(item["color"], False, f"art.icon[{n}].color")
        _points(item["points"], f"art.icon[{n}].points", 3, 16)
        if any(not 0 <= v <= 64 for p in item["points"] for v in p):
            raise ValueError(f"{PROFILE}: art.icon[{n}] lies outside the 64-unit square")
    return profile


def rgb(value):
    return tuple(int(value[i:i + 2], 16) for i in range(1, len(value), 2))


def windows_exe(profile):
    return profile["files"] + "-Windows-x64.exe"


def cue(profile):
    """Whether setup also reads a CUE sheet with its BIN."""
    return "cue" in profile["disc_formats"]


def iso_example(profile):
    """The disc image the Linux launcher's help names as an example."""
    return re.sub(r"[^A-Za-z0-9]+", "-", profile["disc"]).strip("-") + (".cue" if cue(profile) else ".iso")


def option_flag(option):
    return "--" + option["name"].replace("_", "-")


def tokens(profile):
    """The @@NAME@@ values of the templates."""
    options = profile["options"]
    # the quick menu's settings after "resolution," which ends a line of the Linux launcher's help
    menu = ["frame rate", "picture look", "widescreen"] + [o["menu"] for o in options if "menu" in o] + ["keys"]
    cases = "".join(f'\n    {option_flag(o)}) case "$value" in on|off) set_key {o["name"]} "$value" ;; *) return 1 ;; esac ;;'
                    for o in options)
    values = {key.upper(): profile[key] for key in TEXT}
    values.update({
        "WINDOWS_EXE": windows_exe(profile),
        "ISO_EXAMPLE": iso_example(profile),
        "DISC_ARG": "disc.cue|.bin|.iso" if cue(profile) else "disc.iso",
        "LINES": str(profile["picture"]["lines"]),
        "ASPECTS": "4:3|16:9|ultrawide" if profile["picture"]["ultrawide"] else "4:3|16:9",
        "ULTRAWIDE_CASE": " ultrawide) set_key widescreen ultrawide ;;" if profile["picture"]["ultrawide"] else "",
        "QUICK_MENU": ", ".join(menu),
        "OPTION_CASES": cases,
        "OPTION_PATTERNS": "".join(f"|{option_flag(o)}=*" for o in options),
    })
    return values


def render(template, profile=None):
    """A template (bytes) with its @@NAME@@ tokens filled; an unknown or unfilled token stops the build."""
    values = tokens(profile or game())
    text = template.decode("utf-8")

    def fill(match):
        if match[1] not in values:
            raise ValueError(f"Unknown template token @@{match[1]}@@")
        return values[match[1]]

    text = re.sub(r"@@([A-Z_]+)@@", fill, text)
    if "@@" in text:
        raise ValueError("A template token was left unfilled")
    return text.encode("utf-8")


def _wide(text):
    return 'L"' + text + '"'


def _narrow(text):
    if not text.isascii():
        raise ValueError(f"{PROFILE}: {text!r} must be ASCII here")
    return '"' + text + '"'


def _float(n):
    return f"{float(n)!r}f"


def _argb(value):
    return "0x" + (value[1:] if len(value) == 9 else "ff" + value[1:]).upper() + "u"


def header(profile=None):
    """game.h: the profile as the C++ launcher reads it."""
    p = profile or game()
    picture, art = p["picture"], p["art"]
    lines = ["// Written by the packager from release/game.json (recomp_profile.header): change the profile, not this file.",
             "#pragma once", "#include <array>", "#include \"LauncherView.h\"", ""]
    for key in TEXT:
        lines.append(f"#define GAME_{key.upper()} {_narrow(p[key])}")
        lines.append(f"#define GAME_{key.upper()}_W {_wide(p[key])}")
    lines += [
        f"#define GAME_SYSTEM_UPPER_W {_wide(p['system'].upper())}",
        f"#define GAME_KICKER_W {_wide(art['title'][0])}",
        f"#define GAME_NAME_W {_wide(art['title'][1])}",
        f"#define GAME_DISPLAY_HINT_W {_wide(p['display_hint'])}",
        f"#define GAME_BUILD_TIME_W {_wide(p['build_time'])}",
        "// The disc images setup reads (disc_formats): the button, the Home line, the file chooser's types and the guide.",
        "#define GAME_CHOOSE_W " + ('L"Choose disc…"' if cue(p) else 'L"Choose ISO…"'),
        "#define GAME_DISC_KIND_W " + ('L"Your CUE + BIN or ISO"' if cue(p) else 'L"ISO image of your own disc"'),
        "#define GAME_DISC_PATTERN_W " + ('L" (*.cue, *.bin, *.iso)\\0*.cue;*.bin;*.iso\\0"' if cue(p)
                                          else 'L" (*.iso)\\0*.iso\\0"'),
        "#define GAME_DISC_CHOICE_W " + ('L"the CUE + BIN or ISO image of your"' if cue(p) else 'L"the image of your"'),
        "#define GAME_DISC_OPEN_W " + ('L"the CUE beside its BIN, or an ISO made from your own"' if cue(p)
                                       else 'L"the .iso image made from your own"'),
        "",
        "namespace game {",
        f"inline constexpr int picture_lines = {picture['lines']};",
        f"inline constexpr bool ultrawide = {'true' if picture['ultrawide'] else 'false'};",
        f"inline constexpr bool recomp_small = {'true' if art['recomp'] == 'small' else 'false'};  // RECOMP under the title in the kicker's type",
        "inline constexpr const wchar_t* picture_sizes[6] = {" + ", ".join(_wide(s) for s in picture["sizes"]) + "};",
        "",
        "// A setting of the game's own, kept in keys.ini as \"name = on\" or \"name = off\".",
        "struct Option {",
        "    const char* key;         // the name as keys.ini lines are matched: letters and digits only",
        "    const char* name;        // the name as the launcher writes it",
        "    const wchar_t* flag;     // the Play option (--name=on|off)",
        "    const wchar_t* label;",
        "    launcher_view::Page page;",
        "    int standard;            // 1 on, 0 off",
        "    const wchar_t* labels[2];",
        "    int values[2];           // the choices in the order the list shows them",
        "};",
    ]
    rows = []
    for o in p["options"]:
        rows.append("    Option{" + ", ".join([
            _narrow(o["name"].replace("_", "")), _narrow(o["name"]), _wide(option_flag(o)), _wide(o["label"]),
            "launcher_view::Page::" + o["page"], "1" if o["default"] == "on" else "0",
            "{" + ", ".join(_wide(label) for _, label in o["choices"]) + "}",
            "{" + ", ".join("1" if value == "on" else "0" for value, _ in o["choices"]) + "}"]) + "},")
    lines.append(f"inline constexpr std::array<Option, {len(rows)}> options{{{{")
    lines += rows
    lines += ["}};", "", "namespace theme {"]
    colors = art["colors"]
    for key in OPAQUE:
        r, g, b = rgb(colors[key])
        lines.append(f"inline constexpr COLORREF {key} = RGB({r}, {g}, {b});")
    for key in TRANSLUCENT:
        lines.append(f"inline constexpr unsigned {key} = {_argb(colors[key])};  // ARGB")
    lines += ["}  // namespace theme", "",
              "// The emblem drawn on Home, around (0, 0): its faces, then the lines over them.",
              "struct Shape { unsigned color; int count; float points[8][2]; };",
              "struct Stroke { unsigned color; float width; float points[2][2]; };"]
    origin = art["emblem"].get("origin", [0, 0])
    lines.append(f"inline constexpr float emblem_origin[2] = {{{_float(origin[0])}, {_float(origin[1])}}};")
    shapes = art["emblem"]["shapes"]
    lines.append(f"inline constexpr std::array<Shape, {len(shapes)}> emblem_shapes{{{{")
    for s in shapes:
        points = ", ".join("{" + _float(x) + ", " + _float(y) + "}" for x, y in s["points"])
        lines.append(f"    Shape{{{_argb(s['color'])}, {len(s['points'])}, {{{points}}}}},")
    lines.append("}};")
    strokes = art["emblem"]["lines"]
    lines.append(f"inline constexpr std::array<Stroke, {len(strokes)}> emblem_lines{{{{")
    for s in strokes:
        points = ", ".join("{" + _float(x) + ", " + _float(y) + "}" for x, y in s["points"])
        lines.append(f"    Stroke{{{_argb(s['color'])}, {_float(s['width'])}, {{{points}}}}},")
    lines.append("}};")
    hero = art["hero"]
    lines += ["", "// Home's picture: the gradient's angle, the emblems placed on it (x, y, size, angle) and shapes behind its grid.",
              f"inline constexpr float hero_angle = {_float(hero['angle'])};",
              "struct Placement { float x, y, size, angle; };",
              f"inline constexpr std::array<Placement, {len(hero['emblems'])}> hero_emblems{{{{"]
    for x, y, size, angle in hero["emblems"]:
        lines.append(f"    Placement{{{_float(x)}, {_float(y)}, {_float(size)}, {_float(angle)}}},")
    lines += ["}};", "struct Backdrop { unsigned color; int count; float points[32][2]; };",
              f"inline constexpr std::array<Backdrop, {len(hero['backdrop'])}> hero_backdrop{{{{"]
    for s in hero["backdrop"]:
        points = ", ".join("{" + _float(x) + ", " + _float(y) + "}" for x, y in s["points"])
        lines.append(f"    Backdrop{{{_argb(s['color'])}, {len(s['points'])}, {{{points}}}}},")
    lines += ["}};", "}  // namespace game", ""]
    return "\n".join(lines).encode("utf-8")
