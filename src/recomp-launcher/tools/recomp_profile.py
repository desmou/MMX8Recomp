"""A game's profile, release/game.json: everything the shared launcher says or draws that belongs to one game.

The launcher's tools call use(<game repository>) first; the Windows launcher reads the profile as game.h (header()), the
Linux launcher as game_linux.h (linux_header()), and both read game_settings.h and game_commands.h. README.md describes
each key.
"""
import copy
import json
from pathlib import Path
import re

PROFILE = "release/game.json"
# What every game of a console shares: its settings, the files its games keep for the player (consoles/<console>.json).
CONSOLES = Path(__file__).resolve().parents[1] / "consoles"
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
CONSOLE_NAMES = ("ps2",)
# The pages settings can be on, numbered as core::Page and launcher_view::Page number them.
PAGE_NUMBERS = {"display": 1, "picture": 2, "game": 3, "controls": 4}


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
                         "build_time", "documents", "console", "discs"}
    if set(profile) - known:
        raise ValueError(f"{PROFILE}: unknown keys {sorted(set(profile) - known)}")
    for key in TEXT:
        _text(profile.get(key), key, PATTERNS[key])
    if profile.get("console", "ps2") not in CONSOLE_NAMES:
        raise ValueError(f"{PROFILE}: console is one of {sorted(CONSOLE_NAMES)}")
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
    discs(profile)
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


def discs(profile):
    """The discs the game takes, in order: the profile's "discs", or the one disc every PlayStation 2 game has. Each has a
    name (the templates' {disc:name}), a label, the products it may be (none: the chosen disc's), a Saturn header's disc
    number (0: any) and whether setup needs it. The first is the disc the player chooses."""
    given = profile.get("discs")
    if given is None:
        return [{"name": "game", "label": profile["disc"], "products": [], "number": 0, "required": True}]
    if not isinstance(given, list) or not 1 <= len(given) <= 8:
        raise ValueError(f"{PROFILE}: discs lists one to eight discs")
    out, names = [], set()
    for n, disc in enumerate(given):
        if not isinstance(disc, dict) or not {"name", "label"} <= set(disc) <= {"name", "label", "products", "number", "required"}:
            raise ValueError(f"{PROFILE}: discs[{n}] has a name and a label, and may have products, number and required")
        _text(disc["name"], f"discs[{n}].name", r"[a-z][a-z0-9_]*")
        _text(disc["label"], f"discs[{n}].label")
        if disc["name"] in names:
            raise ValueError(f"{PROFILE}: discs[{n}].name is used twice")
        names.add(disc["name"])
        products = disc.get("products", [])
        if not isinstance(products, list) or any(not isinstance(x, str) or not re.fullmatch(r"[A-Z0-9][A-Z0-9-]{2,15}", x) for x in products):
            raise ValueError(f"{PROFILE}: discs[{n}].products lists products such as T-9999G or TEST-12345")
        number = disc.get("number", 0)
        if not isinstance(number, int) or isinstance(number, bool) or not 0 <= number <= 9:
            raise ValueError(f"{PROFILE}: discs[{n}].number is 0 (any) to 9")
        required = disc.get("required", n == 0)
        if not isinstance(required, bool) or (n == 0 and not required):
            raise ValueError(f"{PROFILE}: discs[{n}].required is true or false, and the first disc is required")
        out.append({"name": disc["name"], "label": disc["label"], "products": products, "number": number, "required": required})
    return out


def cue(profile):
    """Whether setup also reads a CUE sheet with its BIN."""
    return "cue" in profile["disc_formats"]


def option_flag(option):
    return "--" + option["name"].replace("_", "-")


def iso_example(profile):
    """The disc image the Linux launcher's help names as an example."""
    return re.sub(r"[^A-Za-z0-9]+", "-", profile["disc"]).strip("-") + (".cue" if cue(profile) else ".iso")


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


def linux_header(profile=None):
    """game_linux.h: what the Linux launcher draws and says, from the profile, with nothing of Windows in it (texts in
    UTF-8, every colour as ARGB). game.h stays the Windows launcher's."""
    p = profile or game()
    art = p["art"]
    # the quick menu's settings after "resolution,"
    menu = ["frame rate", "picture look", "widescreen"] + [o["menu"] for o in p["options"] if "menu" in o] + ["keys"]
    lines = ["// Written by the packager from release/game.json (recomp_profile.linux_header): change the profile, not this file.",
             "#pragma once", "#include <array>", ""]
    for key in TEXT:
        lines.append(f"#define GAME_{key.upper()} {_c(p[key])}")
    lines += ["", "namespace game::art {",
              f"inline constexpr const char* kicker = {_c(art['title'][0])};",
              f"inline constexpr const char* name = {_c(art['title'][1])};",
              f"inline constexpr bool recomp_small = {'true' if art['recomp'] == 'small' else 'false'};",
              f"inline constexpr const char* system_upper = {_c(p['system'].upper())};",
              f"inline constexpr const char* display_hint = {_c(p['display_hint'])};",
              f"inline constexpr const char* build_time = {_c(p['build_time'])};",
              f"inline constexpr bool cue = {'true' if cue(p) else 'false'};",
              f"inline constexpr const char* choose = {_c('Choose disc…' if cue(p) else 'Choose ISO…')};",
              f"inline constexpr const char* disc_kind = {_c('Your CUE + BIN or ISO' if cue(p) else 'ISO image of your own disc')};",
              f"inline constexpr const char* disc_patterns = {_c('cue;bin;iso' if cue(p) else 'iso')};",
              f"inline constexpr const char* disc_choice = {_c('the CUE + BIN or ISO image of your' if cue(p) else 'the image of your')};",
              f"inline constexpr int picture_lines = {p['picture']['lines']};",
              "// (the help's words: the disc a setup takes, an example, the aspect choices, the quick menu's settings)",
              f"inline constexpr const char* disc_arg = {_c('disc.cue|.bin|.iso' if cue(p) else 'disc.iso')};",
              f"inline constexpr const char* iso_example = {_c(iso_example(p))};",
              f"inline constexpr const char* aspects = {_c('4:3|16:9|ultrawide' if p['picture']['ultrawide'] else '4:3|16:9')};",
              f"inline constexpr const char* quick_menu = {_c(', '.join(menu))};",
              "", "namespace theme {"]
    colors = art["colors"]
    for key in OPAQUE + TRANSLUCENT:
        lines.append(f"inline constexpr unsigned {key} = {_argb(colors[key])};")
    lines += ["}  // namespace theme", "",
              "struct Shape { unsigned color; int count; float points[8][2]; };",
              "struct Stroke { unsigned color; float width; float points[2][2]; };"]
    origin = art["emblem"].get("origin", [0, 0])
    lines.append(f"inline constexpr float emblem_origin[2] = {{{_float(origin[0])}, {_float(origin[1])}}};")
    shapes = art["emblem"]["shapes"]
    lines.append(f"inline constexpr std::array<Shape, {len(shapes)}> emblem_shapes{{{{")
    for item in shapes:
        points = ", ".join("{" + _float(x) + ", " + _float(y) + "}" for x, y in item["points"])
        lines.append(f"    Shape{{{_argb(item['color'])}, {len(item['points'])}, {{{points}}}}},")
    lines.append("}};")
    strokes = art["emblem"]["lines"]
    lines.append(f"inline constexpr std::array<Stroke, {len(strokes)}> emblem_lines{{{{")
    for item in strokes:
        points = ", ".join("{" + _float(x) + ", " + _float(y) + "}" for x, y in item["points"])
        lines.append(f"    Stroke{{{_argb(item['color'])}, {_float(item['width'])}, {{{points}}}}},")
    lines.append("}};")
    hero = art["hero"]
    lines += [f"inline constexpr float hero_angle = {_float(hero['angle'])};",
              "struct Placement { float x, y, size, angle; };",
              f"inline constexpr std::array<Placement, {len(hero['emblems'])}> hero_emblems{{{{"]
    for x, y, size, angle in hero["emblems"]:
        lines.append(f"    Placement{{{_float(x)}, {_float(y)}, {_float(size)}, {_float(angle)}}},")
    lines += ["}};", "struct Backdrop { unsigned color; int count; float points[32][2]; };",
              f"inline constexpr std::array<Backdrop, {len(hero['backdrop'])}> hero_backdrop{{{{"]
    for item in hero["backdrop"]:
        points = ", ".join("{" + _float(x) + ", " + _float(y) + "}" for x, y in item["points"])
        lines.append(f"    Backdrop{{{_argb(item['color'])}, {len(item['points'])}, {{{points}}}}},")
    lines += ["}};", "}  // namespace game::art", ""]
    return "\n".join(lines).encode("utf-8")


def console(profile=None):
    """consoles/<console>.json for the profile's console."""
    p = profile or game()
    return json.loads((CONSOLES / (p.get("console", "ps2") + ".json")).read_text(encoding="utf-8"))


def _resolve(text, profile):
    """A label that names a value of the profile (@picture.sizes.2) is that value."""
    if not text.startswith("@"):
        return text
    value = profile
    for part in text[1:].split("."):
        value = value[int(part)] if isinstance(value, list) else value[part]
    return value


def settings(profile=None):
    """Every setting the launcher offers for the game: the console's, then the game's own (its options), each with its
    choices as the game has them (a choice "when" a profile value is false is left out)."""
    p = profile or game()
    c = console(p)
    out = []
    for s in c["settings"]:
        s = copy.deepcopy(s)
        s["choices"] = [dict(ch, label=_resolve(ch["label"], p)) for ch in s["choices"]
                        if "when" not in ch or _resolve("@" + ch["when"], p)]
        for ch in s["choices"]:
            ch.pop("when", None)
        out.append(s)
    own = c["game_settings"]
    for o in p["options"]:
        page = o["page"].lower()
        slot = 1 + max([s["slot"] for s in out if s["page"] == page], default=-1)
        out.append({"name": o["name"], "label": o["label"], "page": page, "slot": slot, "store": own["store"],
                    "key": o["name"], "default": o["default"],
                    "choices": [{"label": label, "value": value, "reads": own["reads"][value]} for value, label in o["choices"]]})
    for s in out:
        if not any(ch["value"] == s["default"] for ch in s["choices"]):
            raise ValueError(f"setting {s['name']}: its default {s['default']!r} is not one of its choices")
    return out


def _c(text):
    """A C++ string literal of UTF-8 text, other characters as octal escapes."""
    out = []
    for byte in text.encode("utf-8"):
        ch = chr(byte)
        if ch in '"\\':
            out.append("\\" + ch)
        elif 32 <= byte < 127:
            out.append(ch)
        else:
            out.append(f"\\{byte:03o}")
    return '"' + "".join(out) + '"'


def settings_header(profile=None):
    """game_settings.h: the settings table (core/settings.h) for the game."""
    p = profile or game()
    table = settings(p)
    lines = ["// Written by the packager from release/game.json and consoles/<console>.json (recomp_profile.settings_header).",
             "#pragma once", '#include "settings.h"', "", "namespace game {"]
    for n, s in enumerate(table):
        rows = []
        for ch in s["choices"]:
            rows.append("    core::Choice{" + ", ".join(_c(ch.get(k, "")) for k in ("label", "value", "reads", "args", "feature", "play")) + "},")
        lines += [f"inline constexpr core::Choice choices_{n}[] = {{", *rows, "};"]
    lines.append("inline constexpr core::Setting settings[] = {")
    for n, s in enumerate(table):
        other = s.get("other")
        other_text = ("core::Other{" + ", ".join([str(other.get("least", 0)), str(other["most"]), str(other.get("cap", 0)),
                                                str(other.get("digits", 0)), _c(other.get("suffix", "")), _c(other["label"])]) + "}"
                      if other else "core::Other{}")
        automatic = {"scale": "Scale", "rate": "Rate"}.get(s.get("automatic"), "None")
        standard = [ch["value"] for ch in s["choices"]].index(s["default"])
        lines.append("    core::Setting{" + ", ".join([
            _c(s["name"]), _c(s["label"]), f"core::Page({PAGE_NUMBERS[s['page']]})", str(s["slot"]),
            "core::Store::Keys" if s["store"] == "keys" else "core::Store::Launcher", _c(s["key"]), f"choices_{n}",
            str(standard), other_text, f"core::Automatic::{automatic}", "true" if s.get("linux", True) else "false",
            "true" if s.get("play_kept", True) else "false"]) + "},")
    lines += ["};", "}  // namespace game", ""]
    return "\n".join(lines).encode("utf-8")


# The values a command template takes when the launcher runs; every other {name} is the profile's, put in here.
RUNTIME = {"source", "root", "region", "user", "local", "tools", "installations", "input", "system32", "bash", "settings",
           "extra"}


def _template_text(text, profile, where):
    def fill(match):
        name = match[1]
        if name in RUNTIME:
            return match[0]
        if name.startswith("disc:"):
            if name[5:] not in {d["name"] for d in discs(profile)}:
                raise ValueError(f"{where}: {{{name}}} names no disc of the profile")
            return match[0]
        if name in profile and isinstance(profile[name], str):
            return profile[name]
        raise ValueError(f"{where}: {{{name}}} is neither the profile's nor one the launcher fills in")
    return re.sub(r"\{([a-z0-9_:]+)\}", fill, text)


def template(items, profile, where):
    """A template's items, flat, as core/command.h reads them, with the profile's values put in."""
    out = []
    for item in items:
        if isinstance(item, str):
            out.append(_template_text(item, profile, where))
        elif isinstance(item, dict) and set(item) <= {"if", "then", "else"} and "if" in item and "then" in item:
            flag = item["if"].lstrip("!")
            if flag.startswith("disc:") and flag[5:] not in {d["name"] for d in discs(profile)}:
                raise ValueError(f"{where}: the condition {item['if']} names no disc of the profile")
            out.append("\x01?" + item["if"])
            out += template(item["then"], profile, where)
            if "else" in item:
                out.append("\x01:")
                out += template(item["else"], profile, where)
            out.append("\x01.")
        else:
            raise ValueError(f"{where}: an item is text or {{\"if\", \"then\", \"else\"}}")
    return out


def commands_header(profile=None):
    """game_commands.h: the console's command templates, environment and ready rule, for the game."""
    p = profile or game()
    c = console(p)
    lines = ["// Written by the packager from consoles/<console>.json (recomp_profile.commands_header).",
             "#pragma once", "#include <string_view>", "", "namespace game::commands {",
             "struct Variable { std::string_view name, value, flag; bool file, keep; };",
             "struct Disc { std::string_view name, label, products; int number; bool required; };  // products: '|' between"]

    def items(name, values):
        lines.append(f"inline constexpr std::string_view {name}[] = {{" + ", ".join(_c(v) for v in values) + "};")

    for system in ("windows", "linux"):
        for key in ("setup", "play", "verify"):
            items(f"{key}_{system}", template(c[key][system], p, f"{key}.{system}"))
        variables = [v for v in c["environment"] if v.get("os", system) == system]
        lines.append(f"inline constexpr Variable environment_{system}[] = {{")
        for v in variables:
            lines.append("    Variable{" + ", ".join([_c(_template_text(v["name"], p, "environment")),
                                                    _c(_template_text(v["value"], p, "environment")), _c(v.get("if", "")),
                                                    "true" if v.get("file") else "false", "true" if v.get("keep") else "false"]) + "},")
        lines.append("};")
        items(f"ready_files_{system}", [_template_text(f, p, "ready") for f in c["ready"][system]])
    lines.append("inline constexpr Disc discs[] = {")
    for d in discs(p):
        lines.append("    Disc{" + ", ".join([_c(d["name"]), _c(d["label"]), _c("|".join(d["products"])), str(d["number"]),
                                             "true" if d["required"] else "false"]) + "},")
    lines.append("};")
    lines += [f"inline constexpr std::string_view play_folder = {_c(_template_text(c['play']['folder'], p, 'play.folder'))};",
              f"inline constexpr std::string_view verify_folder = {_c(_template_text(c['verify']['folder'], p, 'verify.folder'))};",
              f"inline constexpr std::string_view region = {_c(_template_text(c['region'], p, 'region'))};",
              f"inline constexpr std::string_view ready_line = {_c(_template_text(c['ready']['line'], p, 'ready'))};",
              f"inline constexpr bool ready_prefix = {'true' if c['ready']['prefix'] else 'false'};",
              f"inline constexpr std::string_view keys_file = {_c(c['keys_file'])};",
              f"inline constexpr std::string_view keys_template = {_c(c['keys_template'])};",
              "// The player's files below {user}, which an earlier layout's are moved by; the folders the game expects there.",
              "inline constexpr std::string_view player_files[] = {" + ", ".join(_c(n) for n in c["player_files"]) + "};",
              "inline constexpr std::string_view folders_made[] = {" + ", ".join(_c(n) for n in c["folders_made"]) + "};",
              "}  // namespace game::commands", ""]
    return "\n".join(lines).encode("utf-8")
