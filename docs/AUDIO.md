# Music and sound

The game plays background music by where the hero is, and a sound for what happens. Which files are heard is not in
the code: it is a table edited inside the game and kept in `assets/audio/audio.cfg`.

## The editor (the menu's MUSIC AND SOUND page, F10)

Tab opens the menu, and Q or E leads to its MUSIC AND SOUND page; F10 goes straight there. The game stands still while it is open. The page has two tabs (T switches; the mouse can press tabs, rows, files and the volume bars, and a right click lets a row or a file be heard):

* **Music by area**: one row per biome (plains, forest, mountains, swamp, rivers and lakes, town) and per kind of
  encounter area (dungeon, castle, tower, caves, mines), and one for combat. Combat music takes over from the area's
  music while a fight is on (a fight in turns, or a creature that has noticed the hero within 32 m) and holds for
  five seconds after it. With no file given to combat, the area's music simply plays on.
* **Sounds by action**: one row per action, in three groups: combat, in town, the land (chopping wood, breaking
  stone, fire catching, footsteps, weather and so on). The line under the lists says exactly when the chosen action is
  heard.

| Key | Does |
|---|---|
| Up / Down | choose a row (hold to run through the list) |
| Right or Enter | go to the files that can be given to the row |
| Enter (on a file) | give the file to the row, or take it away. A row can hold several |
| Space | hear it: the file under the cursor, or the row as the game would play it. Space again stops music |
| - / = | the row's volume, in steps of 5% (0 to 200%) |
| Backspace | clear the row |
| R | read the folders again (after copying files in while the game runs) |
| Left or Esc | back; Esc on the left list, Tab or F10 closes the menu |

The first rows of each tab are the volumes of everything, of all music and of all sounds.

Every change is saved at once. `audio.cfg` is plain text and can be edited by hand too:

```
volume music 0.60
music forest 1.00 | my_forest_theme.ogg | another_forest_piece.ogg
sound chop_wood 0.80 | axe1.wav | axe2.wav | axe3.wav
```

## Adding files

Copy `.wav`, `.mp3`, `.flac` or `.ogg` files into

* `assets/audio/music/` for music,
* `assets/audio/sounds/` for sounds,

then press R in the editor (or start the game). The editor shows the full path of the folder it reads.

* An area with several music files plays them in turn; with one file it loops. An area with none is silent.
* An action with several files picks one each time, and every play is pitched a few percent up or down, so repeated
  sounds (footsteps, chops) do not sound stamped out.
* Sounds that happen at a place in the land (a blow, a falling tree) are heard from there: quieter with distance, left
  or right of the camera. **Use mono files for those**; a stereo file is played but cannot be placed as well.
* The three loops (fire burning, rain, wind) should be files that loop without a seam.
* Music turns over about two seconds after the hero has been in a new area for a second and a half, so a walk along a
  border does not make it flicker.

## The placeholders

`tools/audio/make_placeholders.py` synthesizes one or more stand-in sounds for every action and a short piece of
music for every area (sine waves, plucked strings and filtered noise; nothing sampled). They exist so that every row
does something out of the box. They are not meant to stay: replace them in the editor.

```
python3 tools/audio/make_placeholders.py            # sounds and music (needs numpy, scipy, ffmpeg)
python3 tools/audio/make_placeholders.py config     # audio.cfg afresh, every placeholder assigned (overwrites it)
```

## How the area is decided

`Game::musicArea()` (`src/game/AudioEditor.cpp`): inside the town walls it is the town; inside a rolled site, or near
an encounter place underground, in the castle or in the dwarven city, it is that kind of encounter area; otherwise it
is the terrain of the travel hex the hero stands in. The dwarven city is the "mines".

## For developers

* `src/audio/Audio.h` is the whole interface. The game calls `audio::play(action)` for things that sound the same
  wherever they happen, `audio::playAt(action, position)` for things with a place, `audio::loop(action, gain)` every
  frame for the beds, and `audio::setArea(area)`.
* **A new action**: a name in `enum Action` and its line in `kActions` (`Audio.cpp`: id, label, group, loop, note), in
  the same place in both lists; then call it where it happens. It appears in the editor by itself.
* **A new area**: `audio::addArea("id", "LABEL", isEncounterArea, "note")` at start-up returns its index (or the
  index it already has). It appears in the editor, and `audio.cfg` keeps its music under the id. `musicArea()` has to
  return it where it applies. Lines in `audio.cfg` for ids the running build does not know are kept as they are.
* Playback is [miniaudio](https://miniaud.io) (`external/miniaudio`, public domain or MIT-0; CoreAudio on the Mac)
  with stb_vorbis for `.ogg`. Sounds are decoded once and kept; music is streamed.
* No device (or `--no-audio`): the game runs silent and the editor still edits. Benchmarks and `--screenshot` runs
  open no device.

Test hooks:

* `VX_AUDIO=1` prints every sound, loop and change of music as it is asked for (also what has nothing assigned).
* `VX_AUDIO_DUMP=file.wav` opens no device and writes what would be heard to a file, at the game's own clock.
* `VX_AUDIO_EDITOR="odds..."` presses the editor's keys, one every four frames: `o` opens or closes the page, `t` T, `u` `d` `l` `r`
  the arrows, `e` Enter, `s` Space, `+` `-` volume, `x` Backspace, `n` R, `q` Esc.
