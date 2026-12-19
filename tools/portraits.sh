#!/bin/sh
# Makes the heads of the old-school status window (assets/portraits/*.png) from the game's own hero figures.
# Run from the build folder, with a generated world for the seed:  ../tools/portraits.sh [seed]
# Needs python3 with Pillow. On a machine without a screen, put xvfb-run -a before the game (RUN="xvfb-run -a").
set -e
SEED=${1:-1337}
OUT="$(dirname "$0")/../assets/portraits"
mkdir -p "$OUT"
k=0
for name in knight wizard thief priest; do
    other=knight; [ "$k" = 0 ] && other=wizard          # the chosen hero steps forward and swings: choose another
    VX_PORTRAIT=$k $RUN ./voxelgame --seed "$SEED" --no-title --no-audio --choose --hero $other --no-hud \
        --res 960x960 --window 960x960 --screenshot "/tmp/portrait_$name.png" --frame 60
    python3 -c "
from PIL import Image
im = Image.open('/tmp/portrait_$name.png').convert('RGB')
w, h = im.size; m = int(w * 0.06)
im.crop((m, m, w - m, h - m)).resize((96, 96), Image.LANCZOS).save('$OUT/$name.png')"
    k=$((k + 1))
done
