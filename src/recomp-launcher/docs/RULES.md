# Rules every recomp keeps

These hold for every recomp, whether or not it uses the shared launcher yet. The standards are kept once, in the shared
launcher's `docs/`: this file, `SETTINGS.md` and `IN_GAME_MENU.md`. Every game that takes the launcher carries a copy in
`src/recomp-launcher/docs/`; the launcher's own repository holds the current one.

## Every setting in three places

Every setting a player can change must be available in all three places: the in-game settings menu, the project's own
launcher, and the RecompLauncher settings (the `settings` list in `recomplauncher.json`). This applies to every recomp,
with no exceptions.

- A setting is finished only when all three places offer it, with the same name, choices and default, all controlling
  the same value.
- No hidden settings: nothing a player can change only by editing a file, setting an environment variable or passing a
  command-line option. Options that only developers and automated tests use (logs, dumps, input replays) are not
  settings.
- Add, rename or remove a setting in all three places in the same change.
- If one of the three places cannot offer a setting, or the project does not have that place yet, ask the owner before
  going on. Never ship a setting in fewer than three places.
- A choice that only a new build can give (a mod, another edition) is an installation choice, not a setting: see
  `SETTINGS.md`.

## Read the standard before changing what it covers

- Before adding, moving, renaming or removing a setting: `SETTINGS.md` (the tabs, where each setting goes, the names,
  and what needs a rebuild).
- Before changing the in-game menu, the keys the program keeps for itself, or the messages it shows over the game:
  `IN_GAME_MENU.md`.
- Where a project's notes and the standard differ, the standard wins: tell the owner about the difference.

## Changing a standard

- The owner decides the standards. Ask before changing one.
- Change it in the shared launcher first, on its `main` and `v2` branches alike, and commit it. Then bring the projects to
  it.
- A project is brought to a standard when it next needs work or a release, unless the owner asks for a round of all of
  them.
- A project that cannot follow a rule yet says so in its own notes, with the reason, and the owner is asked.
