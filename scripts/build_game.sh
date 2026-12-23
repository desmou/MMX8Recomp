#!/usr/bin/env bash
# Builds Mega Man X8 (USA) in one private copy of ps2-native-recomp. prepare_windows.ps1 runs it with the portable tools
# on the PATH, prepare_linux.sh with the system's own; both place the disc image at games/mmx8/disc.iso first.
#
#   build_game.sh <tree> [--no-explore]
#
# --no-explore   skip the test run: the vector programs of an earlier build are in games/mmx8/vu1 already
#
# Between the tools' own output it prints "progress <0-1> <step>" lines, which the launcher and RecompLauncher show.
set -euo pipefail
exec 2>&1

tree="${1:?usage: build_game.sh <tree> [--no-explore]}"
shift
explore=1
for option in "$@"; do
  case "$option" in
    --no-explore) explore=0 ;;
    *) echo "build_game.sh: unknown option $option"; exit 2 ;;
  esac
done
here="$(cd "$(dirname "$0")" && pwd)"
cd "$tree"
name=mmx8
game="games/$name"
runner="build/native-$name/ps2run"
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) runner="$runner.exe" ;; esac

say() { echo "progress $1 $2"; }

# The build never plays sound: the test run and the check at the end open no audio device.
export SDL_AUDIODRIVER=dummy

# Entry points the translator cannot find by reading the program alone (its table of start-up routines). They are addresses
# only; the code at them comes from the player's disc.
mkdir -p "$game"
touch "$game/entries.txt"
sort -u "$here/mmx8-entries.txt" "$game/entries.txt" | tr -d '\r' | grep -v '^$' > "$game/entries.new"
mv -f "$game/entries.new" "$game/entries.txt"
# In widescreen the status bars go to the sides of the screen: the game folder's hud.txt says which 2D they are (mmx8-hud.txt).
tr -d '\r' < "$here/mmx8-hud.txt" > "$game/hud.txt"
# The button prompts setting draws the game's button icons as another controller's: buttons.txt names them (mmx8-buttons.txt).
tr -d '\r' < "$here/mmx8-buttons.txt" > "$game/buttons.txt"
# The voices setting: voices.txt names the languages (mmx8-voices.txt). The Japanese ones are the player's voices.bin (add_voices.py).
tr -d '\r' < "$here/mmx8-voices.txt" > "$game/voices.txt"
# The quick menu leaves out the settings this game does not have: menu.txt names those it has (mmx8-menu.txt).
tr -d '\r' < "$here/mmx8-menu.txt" > "$game/menu.txt"
# The quick menu's Cheats page: cheats.txt says where the characters' health is, and has the title screen's button codes (mmx8-cheats.txt).
tr -d '\r' < "$here/mmx8-cheats.txt" > "$game/cheats.txt"

say 0.16 "Fetching the graphics and window libraries"
bash scripts/setup.sh --native-only

# The test run plays the opening by itself, so the vector programs of the menus and of a stage are recorded and compiled
# into the build: it answers the memory card question, starts a new game and moves through the first stage.
# Widescreen: the translation holds the game's own projection and the 16:9 one, and the player's picture shape picks
# (mmx8-widescreen.txt; the launcher's Widescreen setting and the quick menu switch it without a new build).
options=(--native-only --toggles "$here/mmx8-widescreen.txt")
frames=14400
if [ "$explore" = 1 ]; then
  rm -rf "$game/shots"
  options+=(--frames "$frames" --press 600:left --press 700:cross)
  for ((f = 1000; f < 7000; f += 200)); do
    if (( (f / 200) % 2 )); then options+=(--press "$f:start"); else options+=(--press "$f:cross"); fi
  done
  for ((f = 7000; f < frames; f += 300)); do
    options+=(--press "$f:right:200" --press "$((f + 60)):cross:20" --press "$((f + 120)):square:10" --press "$((f + 250)):start")
  done
else
  options+=(--no-explore)
fi

# The test run is the longest step. It saves a picture every 300 frames, and their names say how far it is.
watch_test_run() {
  local last=0 newest frame tries=0
  while (( tries++ < 2400 )) && sleep 3; do
    newest="$(ls "$game/shots" 2>/dev/null | tail -n 1 || true)"
    frame="${newest//[!0-9]/}"
    frame=$((10#${frame:-0}))
    (( frame >= frames )) && return 0
    if (( frame > last )); then
      last=$frame
      say "0.$((40 + 50 * frame / frames))" "Test run: recording the game's vector programs ($((100 * frame / frames))%)"
    fi
  done
}

bash scripts/port.sh "$name" "$game/disc.iso" "${options[@]}" | {
  ticker=
  stop_ticker() { if [ -n "$ticker" ]; then kill "$ticker" 2>/dev/null || true; ticker=; fi; }
  trap stop_ticker EXIT
  while IFS= read -r line; do
    case "$line" in "[port] testing round"*|"round "*|"== [5/6]"*) stop_ticker ;; esac
    case "$line" in
      "== [1/6]"*) say 0.20 "Reading the disc" ;;
      "== [3/6]"*) say 0.21 "Translating the game's code" ;;
      "== [4/6]"*) say 0.22 "Compiling the game" ;;
      "[port] testing round"*)
        say 0.40 "Test run: recording the game's vector programs (the longest step)"
        watch_test_run &
        ticker=$! ;;
      "== [5/6]"*) say 0.90 "Translating the vector programs" ;;
      "== [6/6]"*) say 0.92 "Compiling the finished game" ;;
    esac
    printf '%s\n' "$line"
  done
}

[ -f "$runner" ] || { echo "The build ended without $runner."; exit 1; }

say 0.97 "Testing the finished game"
log="$game/check.log"
code=0
"$runner" --disc "$game/disc.iso" --game-dir "$game" --frames 600 > "$log" 2>&1 || code=$?
if [ "$code" != 0 ] || ! grep -q 'frame limit reached' "$log"; then
  tail -n 15 "$log"
  echo "The finished game did not run its first 600 pictures (exit code $code). The whole output is in $tree/$log"
  exit 1
fi
echo "The game ran its first 600 pictures."
