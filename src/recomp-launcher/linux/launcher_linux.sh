#!/usr/bin/env bash
# @@APP@@ for Linux: sets up the game from your own disc image and starts it.
# The release archive holds this file as "@@ID@@", beside the Source folder; it also runs from a source checkout
# as release/launcher_linux.sh.
if [ -z "${BASH_VERSION:-}" ] || [ "${BASH_VERSINFO:-0}" -lt 4 ]; then
  echo "@@ID@@ needs bash 4 or newer" >&2; exit 1
fi
set -euo pipefail

app="@@APP@@"
id=@@ID@@
serial=@@SERIAL@@
self="$(realpath "$0")"
dir="$(dirname "$self")"
if [ -f "$dir/Source/scripts/prepare_linux.sh" ]; then
  source_dir="$dir/Source"
elif [ -f "$dir/../scripts/prepare_linux.sh" ]; then
  source_dir="$(dirname "$dir")"
else
  echo "The launcher files are incomplete: Source/scripts/prepare_linux.sh is missing. Unpack the release archive again." >&2
  exit 1
fi
translator="$source_dir/ps2-native-recomp"
[ -d "$translator" ] || translator="$source_dir/src/ps2-native-recomp"

# Player data: Data beside the launcher for a portable copy, otherwise the XDG data folder. @@ENV@@_DATA wins over both, and
# RecompLauncher's own data folder (RECOMPLAUNCHER_DATA, its {data}) over everything.
if [ -n "${RECOMPLAUNCHER_DATA:-}" ]; then
  data="$RECOMPLAUNCHER_DATA"
  # Under RecompLauncher everything the game makes stays in its {data}, the downloaded graphics library too ({data}/cache,
  # which its save backups leave out), as the Windows launcher keeps its tools there.
  export @@ENV@@_TOOL_CACHE="$data/cache/tools"
elif [ -n "${@@ENV@@_DATA:-}" ]; then data="$@@ENV@@_DATA"
elif [ -d "$dir/Data" ]; then data="$dir/Data"
else data="${XDG_DATA_HOME:-$HOME/.local/share}/$id"
fi

usage() {
  cat << EOF
$app for Linux

  $(basename "$0") setup <@@DISC_ARG@@> [--portable] [--no-shortcut]
                       check your @@DISC@@ disc image ($serial) and build the game from it
  $(basename "$0") [play] [--fullscreen] [--scale=1-6] [--fps=off|120|180|240] [--aspect=@@ASPECTS@@] [...]
                       start the game (the default); a setting given here is kept in keys.ini
  $(basename "$0") rebuild     build the game again from the disc image the installation kept
  $(basename "$0") verify      run the game's first 600 pictures without a window, as setup does at the end
  $(basename "$0") check       check that the build's tools and libraries are installed
  $(basename "$0") keys        open keys.ini (keys and graphics settings)
  $(basename "$0") folders     show where the game, saves and logs are
  $(basename "$0") shortcut    add the game to the applications menu ($(basename "$0") shortcut --remove takes it away)

--portable keeps the game and saves in a Data folder beside this launcher. In play, F1 opens the quick menu (resolution,
@@QUICK_MENU@@), F11 switches fullscreen, F5 and F8 quick save and load.
EOF
}

# The installation is named after the build's source, so a new launcher version builds the game again from the kept image.
# The name is the one recomplauncher.json gives RecompLauncher in prepare.done (release/package.py writes it there), so the
# Windows and Linux launchers and RecompLauncher all look in the same folder; without that file, a digest of the source.
runtime_id() {
  local manifest name
  for manifest in "$dir/recomplauncher.json" "$source_dir/recomplauncher.json"; do
    [ -f "$manifest" ] || continue
    name="$(grep -oE '\{data\}/Installations/[0-9a-f]{16}/' "$manifest" | head -n 1 | cut -d/ -f3)"
    [ -n "$name" ] && { printf '%s\n' "$name"; return 0; }
  done
  (cd "$source_dir" && find "$(realpath --relative-to=. "$translator")" scripts -type f ! -path '*/__pycache__/*' -print0 \
     | LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | cut -c1-16)
}
installations="$data/Installations"
region="$installations/$(runtime_id)/$serial"
runner="@@BUILD_DIR@@/ps2run"

ready() { [ -f "$1/ready" ] && [ -x "$1/$runner" ] && [ -f "$1/@@GAME_DIR@@/disc.iso" ]; }

# An installation an earlier launcher version built, whose disc image and recorded vector programs a new build can reuse.
previous_installation() {
  local candidate
  for candidate in "$installations"/*/"$serial"; do
    [ "$candidate" != "$region" ] && [ -f "$candidate/@@GAME_DIR@@/disc.iso" ] && { printf '%s\n' "$candidate"; return 0; }
  done
  return 1
}

run_setup() {
  mkdir -p "$data/logs"
  local log="$data/logs/setup.log"
  echo "Setting up $app in $(dirname "$region") (log: $log)"
  # The terminal shows the steps and the reasons; the log keeps the tools' whole output.
  if bash "$source_dir/scripts/prepare_linux.sh" --build-root "$(dirname "$region")" "$@" 2>&1 | tee "$log" \
      | while IFS= read -r line; do
          case "$line" in
            "progress "*) line="${line#progress }"; printf '[%3d%%] %s\n' "$(awk -v f="${line%% *}" 'BEGIN { printf "%d", f * 100 }')" "${line#* }" ;;
            "Linux setup: "*|"The build needs"*|"  - "*|"  sudo "*|"  ("*|"  clang "*|"Install "*|"Note: "*|"Copying "*|"Identified "*) printf '%s\n' "$line" ;;
          esac
        done && ready "$region"; then
    return 0
  fi
  echo "Setup did not finish. The whole output is in $log" >&2
  return 1
}

# RecompLauncher's setup step (recomplauncher.json's prepare): it reads the worker's own progress and wrong-input lines, so
# they go to it unfiltered, with the whole output also in the log. Without --game (the launcher no longer has the image),
# a finished build is kept as it is, and otherwise the build is made again from the image an installation kept.
managed_prepare() {
  local image= arg target code=0
  for arg in "$@"; do
    case "$arg" in
      --game=*) image="${arg#--game=}" ;;
      *) echo "Linux setup: unknown option $arg. Use --prepare-content --game=PATH." >&2; return 2 ;;
    esac
  done
  if [ -z "$image" ] && ready "$region"; then echo "progress 1 Already built"; return 0; fi
  mkdir -p "$data/logs"
  local args=()
  if [ -n "$image" ]; then
    args=(--image "$(realpath -m "$image")")
    ! ready "$region" || args+=(--built)
  elif [ -f "$region/@@GAME_DIR@@/disc.iso" ]; then
    rm -f "$region/ready"; args=(--reuse "$region")
  elif target="$(previous_installation)"; then
    args=(--reuse "$target")
  else
    echo "Linux setup: The disc image this installation kept is gone. Choose your @@DISC@@ disc image again."
    return 1
  fi
  bash "$source_dir/scripts/prepare_linux.sh" --build-root "$(dirname "$region")" "${args[@]}" 2>&1 | tee "$data/logs/setup.log" \
    || code=${PIPESTATUS[0]}
  [ "$code" = 0 ] || return "$code"
  ready "$region" || { echo "Linux setup: The build finished without a game. The whole output is in $data/logs/setup.log"; return 1; }
  forget_previous
}

# Removes installations earlier launcher versions built, once this version's own is ready.
forget_previous() {
  local candidate
  for candidate in "$installations"/*/; do
    [ "${candidate%/}" != "$(dirname "$region")" ] || continue
    [ -d "$candidate$serial" ] && rm -rf "${candidate%/}"
  done
}

# The first start picks the resolution that fills the screen, and made pictures only on a screen that refreshes at one of
# the offered rates, as the Windows launcher does; afterwards the quick menu (F1) changes them in keys.ini. Each step of
# the resolution adds the height of one of the game's pictures (@@LINES@@ lines).
first_keys() {
  local keys="$data/keys.ini" mode height=1080 width=1920 rate=60 scale fps=off lines
  [ ! -f "$keys" ] || return 0
  if command -v xrandr > /dev/null && mode="$(xrandr --current 2> /dev/null | grep -m 1 -E '^ +[0-9]+x[0-9]+ .*\*')"; then
    width="$(sed -E 's/^ +([0-9]+)x.*/\1/' <<< "$mode")"
    height="$(sed -E 's/^ +[0-9]+x([0-9]+).*/\1/' <<< "$mode")"
    rate="$(grep -oE '[0-9]+(\.[0-9]+)?\*' <<< "$mode" | tr -d '*' | cut -d. -f1)"
  fi
  lines=$(( height < width * 3 / 4 ? height : width * 3 / 4 ))
  scale=$(( (lines + @@LINES@@ - 1) / @@LINES@@ ))
  (( scale < 1 )) && scale=1
  (( scale > 6 )) && scale=6
  for wanted in 120 180 240; do (( rate >= wanted - 5 && rate <= wanted + 5 )) && fps=$wanted; done
  sed -E -e "s/^(# )?scale = [0-9]+\$/scale = $scale/" -e "s/^# fps = off\$/fps = $fps/" "$source_dir/scripts/keys.ini" > "$keys.tmp"
  mv -f "$keys.tmp" "$keys"
}

# An argument of a desktop entry's Exec line: quoted, with \ " ` $ escaped, and every backslash doubled again for the
# entry's string escapes (Desktop Entry Specification, "The Exec key").
# Writes "name = value" into keys.ini in place of its line, or of the commented line the game's own file has, or at the end.
set_key() {
  local keys="$data/keys.ini" name="$1" value="$2"
  if grep -qE "^#? *$name *=" "$keys"; then
    sed -i -E "0,/^#? *$name *=.*/s//$name = $value/" "$keys"
  else
    printf '%s = %s\n' "$name" "$value" >> "$keys"
  fi
}

# The Windows launcher's and RecompLauncher's settings arguments (recomplauncher.json), kept in keys.ini as they are there.
setting() {
  local name="${1%%=*}" value="${1#*=}"
  [[ "$value" =~ ^[a-z0-9_:]+$ ]] || return 1
  case "$name" in
    --scale) [[ "$value" =~ ^[1-6]$ ]] && set_key scale "$value" ;;
    --fps) case "$value" in off|60) set_key fps off ;; 120|180|240) set_key fps "$value" ;; *) return 1 ;; esac ;;
    --aspect) case "$value" in 4:3) set_key widescreen off ;; 16:9) set_key widescreen on ;;@@ULTRAWIDE_CASE@@ *) return 1 ;; esac ;;
    --look) set_key look "$value" ;;
    --sharp-2d) set_key sharp_2d "$value" ;;
    --vsync) set_key vsync "$value" ;;
    --fps-counter) set_key show_fps "$value" ;;
    --stick-deadzone) [[ "$value" =~ ^[0-9]+$ ]] && set_key stick_deadzone "$value" ;;
    --button-prompts) set_key button_prompts "$value" ;;@@OPTION_CASES@@
    --hdr|--hdr-paper-white|--hdr-peak) echo "HDR is not available on Linux: $1 is ignored." ;;
    *) return 1 ;;
  esac
}

desktop_quote() { printf '"%s"' "$(printf '%s' "$1" | sed -e 's/\\/\\\\\\\\/g' -e 's/["`$]/\\\\&/g')"; }

shortcut() {
  local apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications" icons="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/256x256/apps"
  if [ "${1:-}" = --remove ]; then
    rm -f "$apps/$id.desktop" "$icons/$id.png"
    echo "Removed $app from the applications menu."
    return 0
  fi
  mkdir -p "$apps"
  local icon=
  if [ -f "$dir/icon.png" ]; then mkdir -p "$icons"; cp -f "$dir/icon.png" "$icons/$id.png"; icon="Icon=$id"; fi
  local exec
  exec="$(desktop_quote "$self")"
  [ "$data" = "${XDG_DATA_HOME:-$HOME/.local/share}/$id" ] || exec="env @@ENV@@_DATA=$(desktop_quote "$data") $exec"
  cat > "$apps/$id.desktop.tmp" << EOF
[Desktop Entry]
Type=Application
Name=$app
Comment=@@TITLE@@, built from your own @@SYSTEM@@ disc
Exec=$exec play
${icon}
Terminal=false
Categories=Game;ActionGame;
StartupWMClass=ps2run
EOF
  mv -f "$apps/$id.desktop.tmp" "$apps/$id.desktop"
  command -v update-desktop-database > /dev/null && update-desktop-database "$apps" 2> /dev/null || true
  echo "Added $app to the applications menu."
}

play() {
  if ! ready "$region"; then
    local previous
    if previous="$(previous_installation)"; then
      echo "The launcher was updated: building the game again from the disc image your installation kept."
      run_setup --reuse "$previous" || exit 1
      forget_previous
    else
      echo "The game is not set up yet. Run: $0 setup /path/to/@@ISO_EXAMPLE@@" >&2
      exit 1
    fi
  fi
  mkdir -p "$data/Memory Cards" "$data/logs"
  first_keys
  local window=--window args=()
  [ "${RECOMPLAUNCHER_MODE:-}" != bigpicture ] || window=--fullscreen
  for arg in "$@"; do
    case "$arg" in
      --fullscreen) window=--fullscreen ;;
      --window|--windowed) window=--window ;;
      --scale=*|--fps=*|--aspect=*|--look=*|--sharp-2d=*|--vsync=*|--fps-counter=*|--stick-deadzone=*|--button-prompts=*@@OPTION_PATTERNS@@|--hdr*=*)
        setting "$arg" || { echo "unknown setting $arg (see recomplauncher.json for the choices)" >&2; exit 2; } ;;
      *) args+=("$arg") ;;
    esac
  done
  # For tests: more ps2run arguments, separated by spaces (--frames 600 ends the run by itself).
  read -r -a extra <<< "${@@ENV@@_GAME_ARGS:-}"
  # The window's title, as the Windows launcher sets it; @@ENV@@_NO_AUDIO=1 plays without sound (tests).
  export PS2_WINDOW_TITLE="@@TITLE@@"
  [ "${@@ENV@@_NO_AUDIO:-}" != 1 ] || export SDL_AUDIODRIVER=dummy
  cd "$region"
  echo "Starting $app (log: $data/logs/play.log)"
  exec "./$runner" --disc @@GAME_DIR@@/disc.iso --game-dir @@GAME_DIR@@ "$window" --quick-dir "$data" \
    --memcard "$data/Memory Cards/@@MEMORY_CARD@@" "${args[@]}" "${extra[@]}" > "$data/logs/play.log" 2>&1
}

command="${1:-play}"
[ $# -eq 0 ] || shift
case "$command" in
  setup)
    image= portable=0 make_shortcut=1
    for arg in "$@"; do
      case "$arg" in
        --portable) portable=1 ;;
        --no-shortcut) make_shortcut=0 ;;
        -*) echo "unknown option $arg" >&2; exit 2 ;;
        *) [ -z "$image" ] || { echo "Give one disc image." >&2; exit 2; }; image="$arg" ;;
      esac
    done
    [ -n "$image" ] || { usage >&2; exit 2; }
    image="$(realpath "$image")"
    if [ "$portable" = 1 ]; then
      mkdir -p "$dir/Data"
      data="$dir/Data"; installations="$data/Installations"; region="$installations/$(runtime_id)/$serial"
    fi
    built=()
    ! ready "$region" || built=(--built)
    run_setup --image "$image" "${built[@]}" || exit 1
    forget_previous
    [ "$make_shortcut" = 0 ] || shortcut
    echo "Ready. Start the game from the applications menu, or with: $self"
    ;;
  # RecompLauncher's commands (recomplauncher.json): the same as the Windows launcher's.
  --prepare-content) managed_prepare "$@" ;;
  --play) play "$@" ;;
  play|--*=*|--fullscreen|--window|--windowed)
    [ "$command" = play ] || set -- "$command" "$@"
    play "$@" ;;
  rebuild)
    target="$region"
    ready "$region" || target="$(previous_installation)" || { echo "There is no installation to rebuild. Run setup first." >&2; exit 1; }
    rm -f "$region/ready"
    run_setup --reuse "$target" || exit 1
    forget_previous ;;
  verify)
    ready "$region" || { echo "The game is not set up yet." >&2; exit 1; }
    cd "$region"
    SDL_AUDIODRIVER=dummy "./$runner" --disc @@GAME_DIR@@/disc.iso --game-dir @@GAME_DIR@@ --frames 600 > "$data/logs/verify.log" 2>&1 || true
    if grep -q 'frame limit reached' "$data/logs/verify.log"; then echo "The game ran its first 600 pictures."
    else tail -n 15 "$data/logs/verify.log"; echo "The game did not run its first 600 pictures. The whole output is in $data/logs/verify.log" >&2; exit 1
    fi ;;
  check) bash "$source_dir/scripts/prepare_linux.sh" --check-tools ;;
  keys)
    mkdir -p "$data"
    first_keys
    if command -v xdg-open > /dev/null; then xdg-open "$data/keys.ini" > /dev/null 2>&1 & else echo "$data/keys.ini"; fi ;;
  folders)
    echo "Game:          $region"
    echo "Memory card:   $data/Memory Cards/@@MEMORY_CARD@@"
    echo "Settings:      $data/keys.ini"
    echo "Quick saves:   $data/states"
    echo "Logs:          $data/logs" ;;
  shortcut) shortcut "$@" ;;
  -h|--help|help) usage ;;
  *) echo "unknown command $command" >&2; usage >&2; exit 2 ;;
esac
