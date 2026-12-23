# The in-game menu, the keys the program keeps, and messages

Read this before changing the in-game menu, the keys the program keeps for itself, or the messages it shows over the
game, in any project. The menu is one of the three places every setting appears (`RULES.md`), so it follows
`SETTINGS.md` for its tabs and names.

## Its name

It is the **quick menu** in every text that names it: the launcher's help, the keys page, the README, the settings
file's comments ("F1 opens the quick menu"). The panel itself need not show a title.

## Opening and closing

| | Opens and closes it |
| --- | --- |
| Keyboard | **F1**. **Esc** too, unless Esc is one of the game's default keys. |
| Controller | **Guide** (Home), and **Select + Start** pressed together (Back + Start, View + Menu, − + +). On a console whose controller had no stick clicks, the left-stick click may open it too. |
| Touch | The project's menu button, and the system's Back. |

It also closes with **Resume**, and with **Back** at the top level. It opens on the row where it was last closed, and on
Resume the first time.

While it is open:

- The game stops: no frames, no sound, no rumble. When it closes, the game's time does not catch up.
- A key or button held when it closes does not reach the game until it is released.
- The mouse pointer shows. In fullscreen it hides again when the menu closes.
- Where the game cannot stop (online play), the menu says "The game keeps running" at the top.

## What is in it

**The command row**, at the top:

**Resume** · **Quick save** · **Quick load** · **Slot < n >** · **Reset game** · **Quit game**

Leave out what the project cannot do. Without save states there is no Quick save, Quick load or Slot. Without a reset
there is no Reset game. The row shows each command's key (F5, F8) in a dim colour at its end.

**The tabs**, below it: the tabs of `SETTINGS.md`, in that order. Each tab holds the same settings as the launcher's tab
of that name, in the same order, with the same names and choice words. A tab with nothing on it is left out. Home and
the launcher's build page are not in the menu.

- Show only settings the project has. A setting for some games only (a free camera, motion blur) appears only in the
  games that have it.
- Every setting is in all three places (`RULES.md`). The menu never offers a setting the launcher and
  `recomplauncher.json` lack, and it offers every one they have.
- Never in the menu: installation choices that need a rebuild (`SETTINGS.md`), and options for developers and tests.
- A setting that takes effect only when the game next starts says so in its description, and the message says
  "used when the game next starts".
- A setting that cannot work now (HDR on a screen in SDR) stays in its place, dimmed, with the reason.
- A long list (keys, discs, save slots) is a page: a row ending in **>**. The page shows where it is ("Controls >
  Keyboard keys"), and Back returns from it. The Cheats page is the only other one.
- The keys pages are on Controls: **Keyboard keys >** and **Controller buttons >**.
- **Cheats >** is on Gameplay, just before Reset all options, in a game that has any. Its page ("Gameplay > Cheats")
  holds the cheat settings of `SETTINGS.md`, then a row for each thing the game unlocks for its own secret button code
  ("Unlock Black Zero"): OK enters the code for the player.
- **Reset all options** is the last row of Gameplay. It turns every cheat off too.

**An unlock** is done once and is not a setting, so only the menu has it:

- Where the game takes no code now, the row is dimmed, with the reason ("Only while the title screen says Press Start").
- The program looks whether the game took the code, and the message says so: "Black Zero: unlocked", or why not. The row
  then shows "Unlocked".
- The game may keep what it unlocked in the player's save, so the memory card (or save file) is copied before the first
  one, and nothing is entered if the copy fails.
- The description says what the game gives, and where it does not (a difficulty that has none of it).

**Each row**: the name at the left and the value at the right. The selected row shows its value as **< value >**. A dot
marks a value changed from its default. A description area says what the selected setting does, and names its default.

## Moving and choosing

| Action | Keyboard | Controller |
| --- | --- | --- |
| Move | Arrows | D-pad, left stick |
| Change the value | Left / Right (stops at the first and last choice) | D-pad or stick left / right |
| OK: run a command, open a page, step a value forward (round to the first) | Enter, keypad Enter, Space | Bottom face button (Cross, A) |
| Back: leave a page; at the top, close | Backspace | Right face button (Circle, B) |
| Close | Esc, F1 | Guide, Select + Start |
| Previous / next tab | Q / E | L1 / R1 (LB / RB) |
| Back to the default | Delete | Left face button (Square, X) |

- Face buttons go by place, not by letter: on a controller with Nintendo's layout, OK is still the bottom button.
- A held direction repeats after about 0.3 s, then about 12 times a second.
- Alt+Enter is fullscreen, never OK.
- With a mouse, where the project supports one: hovering selects, a click is OK, a right-click is Back, and the wheel
  moves through the rows (or the tabs, over the tab strip).
- Every action works from the keyboard alone and from the controller alone.

**Asked twice:** Quit game, Reset game and Reset all options. The first OK changes the row to "Quit game? Press again".
The second OK does it, and moving away or Back cancels. Nothing else asks: saving over a slot and loading a slot do not.

## How it looks

- It is drawn over the game, which stays visible behind it, dimmed to about a third.
- It uses upper and lower case, in a font that can draw every character the menu's words use. A test checks that, so
  no "?" appears in place of a dash.
- It is scaled to the window: readable from 1280×720 to 3840×2160, never past the window's edges. A list too long for
  the panel scrolls, with marks showing there is more above or below.
- The footer names the keys for moving, changing, tabs, Back and closing, for both the keyboard and the controller. It
  names the controller's buttons as the Button prompts setting draws them.
- The project's own colours are allowed. The selected row must stand out clearly, rows that cannot work now are dimmed,
  and Quit game and Reset game have a warning colour.

## Messages over the game

- One line at the top centre of the game picture, on a dark band. It shows for about 2 seconds, and for 5 seconds when
  something failed.
- While the menu is open, messages show in its description area instead.
- A setting changed by a key: "Scaling filter: Sharp", "Aspect ratio: Widescreen (16:9)". Use the setting's name and
  the choice's words from `SETTINGS.md`.
- Saves: "Quick save: slot 1", "Quick load: slot 1", "Slot 2 is empty", "Could not save to slot 1: <reason>". Slots
  are counted from 1.
- Every key the program keeps shows a message when it acts, and a failure is always shown on screen, not only in a log.

## Saving the settings

- A change takes effect at once, unless its row says it is used when the game next starts.
- It is saved under the same key, in the same file the launcher reads, at once or when the menu closes. Write the file
  through a temporary file and a rename.
- The launcher reads the file again when the game exits.
- An option given on the command line for one run is not written back to the file unless the player changes that setting
  in the menu.
- Only the save slot's number may be kept for one run only.

## The keys the program keeps

| Key | Does |
| --- | --- |
| F1 | Opens and closes the quick menu |
| F2 | Next scaling filter (where the project has more than one) |
| F5 | Quick save |
| F6 / F7 | Previous / next save slot (where the project has slots) |
| F8 | Quick load |
| F9 | Problem report (where the project has one) |
| F11, Alt+Enter | Fullscreen on and off |
| F12 | Screenshot (where the project has one) |

- None of these keys can be one of the game's keys. The keys page refuses them with a message ("F1 is kept for the quick
  menu").
- F3, F4 and F10 are kept free for later standards.
- A project's own extra actions (rewind, frame step, pause, game speed, a reset point, a developer tool) go on Ctrl+ or
  Shift+ keys. List them on the keys page and in the launcher's line of keys for play.
- On a controller, only Guide and Select + Start are kept. A project's own controller shortcut must not use a combination
  the game uses.
- The launcher's line of keys for play lists exactly the keys the project has.

## Bringing a runtime to this standard

- **The PS2 runtime** (the fork of `ps2-native-recomp`, MIT): rewrite its quick menu (`host/quickmenu.cpp`) into this
  layout in the runtime's own code. Use recomp-common's menu as a model only. It is GPL-3.0-only and someone else's, so
  copying it into the fork would make the fork's code partly GPL.
- **recomp-common** (Tommy McLeroy's tabbed menu, GPL-3.0-only; satrecomp and the WonderSwan recomp carry copies made by
  `tools/sync-common.sh`): it already does most of this. What differs is its tab names, its keys (F2, F3, F4, F8, F9),
  and the left-stick click opening the menu by default. Change recomp-common itself, upstream or in a fork of it, never
  the copies. Ask the owner before carrying changes to someone else's library.
- **Every other runtime**: bring it to this standard when its project next needs work. A survey of where each project
  stood on 2026-12-19 is kept beside the projects, outside this repository, since it names them.
- A project that follows this standard checks it in a test: the menu's tabs, names and choices equal the launcher's and
  `recomplauncher.json`'s, and every string draws in the menu's font.
