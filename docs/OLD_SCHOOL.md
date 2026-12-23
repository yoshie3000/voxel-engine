# The old-school view

A third way of seeing the game, beside the view over the shoulder and the first person view: the land from high
above at an angle (about three quarters from above, a little over 50 degrees down), as the old role-playing games
showed it. It works for one hero and for the full party.

## Turning it on

- `V` in play goes round the three views: over the shoulder, first person, old-school.
- The menu (`Tab`), page GAME, row `VIEW:` does the same, also from the title screen before a game begins.
- `--old-school` on the command line starts in it. A saved game remembers the view it was saved in.

## How it is played

| Input | What it does |
|---|---|
| W A S D, left stick | Walk; W is up the screen |
| The mouse | Turns the land and tilts the view, as in the other two views: from 17 degrees above the ground to nearly straight down |
| The mouse with the middle button held | Slides the view over the land, up to 25 m off the hero. A step brings it back |
| Left click, right click, number keys | As in the other views (strike, bow or shield, hot bar), up the screen, where the small cross stands. The cross jumps to the nearest foe that way: within 30 degrees, or 12 degrees for one that has not noticed the hero |
| `C` | Makes the mouse a free pointer, and back again. Kept in `hud.cfg` |
| `,` and `.` | Turn the land |
| The mouse wheel, or `-` and `=` | Farther and closer (6 to 44 m from the hero; 24 m to begin with). The wheel goes a tenth of the distance a notch; in a fight in turns it moves the fight's view |
| Right stick of a gamepad | Turns the land and tilts the view; with a gamepad the hero aims the way it faces |

With the mouse as a pointer (`C`) the hero aims at what it points at, a foe under it or the ground there, the status
window can be dragged, and the middle button held turns the land and tilts the view.

A low view rises by itself over a wall right behind the hero, and comes nearer where it would stand inside a hill, a
house or a tower. Under a roof or under the ground it stays at 40 degrees or steeper. A fight in turns keeps its own tilt; there the mouse only turns the land.

What stands between the view and the hero is looked through. Under a roof or under the ground everything above the
heads is left out as wide as the picture, so houses, dungeons, caves and mines are seen as a floor plan with the
figures in it. Under a tree only a small round window opens in its crown. `--no-cutaway` and the painted renderer
keep the view under roofs instead. A party's fight in turns keeps its own fight view, which rises out of this one.

## The status window

In this view a window in the upper left corner shows each hero in play (one, or the party's four) with:

- the head of the hero,
- name and level, and how the hero fares (GOOD, POISON, STUNNED, HUNGRY, STARVING, DYING, STABLE, DEAD, or TURN in a fight),
- hit points as a bar and as numbers,
- rations and gold pieces carried.

The leader's row (in a fight, whoever has the turn) is lit. Make the mouse a pointer (`C`), press the left button anywhere on the window and drag:
it follows the pointer and stays where it is let go. The place is kept in `hud.cfg` beside the game. A click on the
window is not a blow. With the window up, the party's list of names on the left is left out.

## The heads

`assets/portraits/<knight|wizard|thief|priest>.png`, 96 pixels square. `tools/portraits.sh` makes them again from
the game's own figures (the hook `VX_PORTRAIT=<0..3>` puts the camera of the selection screen before one head).
Without the files the window shows the first letter of the hero's name.

## Test hooks

- `VX_OLD=1` prints the view's state once a second (cut-away, what the pointer is on, the window's place).
- `VX_OLD_ZOOM=N` turns the mouse wheel N notches on frame 30 (below zero: farther).
- `VX_OLD_LOOK="yaw,tilt"` (degrees) turns and tilts the view as the mouse would, `VX_OLD_SLIDE="x,y"` (pixels) slides
  it, both over the frames 30 to 60. `VX_OLD_MOUSE=look|pointer` says what the mouse does, whatever `hud.cfg` says.
- `VX_OLD_POINTER="fx,fy"` (makes the mouse a pointer) holds the pointer at that fraction of the screen.
- `VX_OLD_DRAG="x0,y0,x1,y1"` presses on the first point on frame 40 and lets go on the second on frame 70
  (units of the HUD's scale: pixels divided by 2 at 1080p and 1440p). It writes `hud.cfg`: delete it afterwards.
