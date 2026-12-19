# The menu, the title screen, controls and saved games

## The title screen

A person who starts the game sees the title screen first, over the four heroes standing at the start:

| Row | What it does |
| --- | --- |
| CONTINUE | loads the newest saved game (the autosave counts) |
| NEW GAME | the hero selection screen, then day 1 in the town |
| LOAD GAME | the list of saved games |
| CONTROLS, GRAPHICS, MUSIC AND SOUND | the menu's pages |
| KEY HELP ON SCREEN: ON / OFF | shows or hides the lines of keys at the bottom of the screen |
| QUIT | leaves |

Runs that name what they want (`--hero`, `--bot`, `--benchmark`, `--screenshot`, `--cam`, `--choose` and the
like) skip it, as does `--no-title`; `--title` shows it even then.

## The menu

**Tab** opens and closes it; Esc opens it too. The game stands still while it is open. Four pages:

| Page | Holds |
| --- | --- |
| THE GAME | resume, save game, load game, restart, new game, key help on screen on or off, quit to the title screen, quit the game |
| CONTROLS | every action of play with its key, mouse button and gamepad button; look speed and swapped up/down for mouse and gamepad |
| GRAPHICS | what F2 used to open: resolution, fullscreen and the picture's switches (`graphics.cfg`) |
| MUSIC AND SOUND | what F10 used to open: the three volumes, music by area, sounds by action (`docs/AUDIO.md`) |

F2 and F10 still work: they open the menu on their page.

**Key help on screen.** The lines of keys at the bottom of the screen (the five lines of play, the line of keys
in a party's turn fight, and "H: the next hero leads" under the party list) can be switched off, since the
controls page lists every key. The row KEY HELP ON SCREEN on the game page does it, as does **F1** during play
(the action "key help on screen on / off" on the controls page). The choice is kept in `controls.cfg` (line
`key_help`) and holds until it is changed; it starts on. `--no-help` hides the lines for one run without
changing the choice.

| Input | In the menu |
| --- | --- |
| Q / E (or Page Up / Page Down) | the page before / after |
| Up / Down or W / S | choose a row |
| Left / Right or A / D | change a value; on the controls page, the device |
| Enter or Space | take the row |
| Esc | back; from a page, close the menu |
| Mouse | pointing chooses, a click takes; the page names at the top can be clicked |
| Gamepad | cross or left stick choose, A takes, B back, shoulders change the page, Start closes |

## Controls

The CONTROLS page lists the actions in groups (moving, fighting, the hot bar, the hero, a fight in turns,
other). Each has three cells: keyboard, mouse, gamepad. Enter or a click on a cell, then the new key or button,
binds it; Backspace or a right click clears it; Esc leaves it as it is. A key that two actions share is shown
in orange and named below the list (E is both "talk" and "next target" as the game comes). The last row puts
everything back. Changes are written to `controls.cfg` beside the game at once.

A gamepad is found when it is plugged in (GLFW's gamepad mappings: Xbox, PlayStation, Switch Pro and most
others). The left stick walks and the right stick looks; those two are fixed. The triggers can be bound like
buttons.

Not changeable: the keys inside screens (arrows, Enter, Esc, and the backpack's R F G L X), the F keys
(F2 graphics, F10 sound, F3 statistics, F4 debug view, F5 shadows, F6 ambient occlusion, F7/F8 ray scale,
F9 respawn foes) and R to rise after death (the "talk" button does that too).

## Saved games

Files in `saves/` beside the game, two to a slot: `slotN.sav` (where the adventure stands) and
`slotN.heroes` (the four sheets, in the format of `heroes.sav`).

* Six slots are the player's (SAVE GAME, LOAD GAME).
* `auto` is written when the game is left through the menu (to the title screen or out) or the window is closed.
* `start` is written when the hero sets out and when a game is loaded; RESTART goes back to it.

A saved game holds: the four heroes with all they own, who is played and whether the party is out, where each
hero stands and their hit points, the view, the day and the hour, the weather, the light in hand, the campfire,
what lies on the ground, which encounter places are cleared, and which rooms of the sites were entered, sprung
and looted.

It does not hold the land, which comes from its seed: felled trees, cut grass and broken walls are not kept
(they also stay as they are until the game is closed, whatever is loaded). Creatures are not kept one by one: a
place that was not cleared is full again. Spells in effect, ailments and cooldowns end with a load.

A game cannot be saved during a fight in turns, while the hero is down or asleep. A saved game belongs to its
land: one from another seed or an older world version is listed in red and is not loaded.

Loading replaces the heroes in `heroes.sav` with the saved ones.

## Testing

* `VX_KEYS="TAB wait DOWN ENTER shot ..."` presses keys from a script: key names (`TAB ESC ENTER UP DOWN LEFT
  RIGHT SPACE BACKSPACE PGUP PGDN F2`, a letter or a digit), `+W` (the key held for 45 frames), `wait` (30 frames) and `shot` (a numbered picture
  with `VX_SHOTS=prefix`). It also lets unattended runs write saved games.
* `--title` with `--screenshot` takes a picture of the title screen.
* `VX_GFX_MENU=1`, `VX_AUDIO_EDITOR=...` still open their pages.
