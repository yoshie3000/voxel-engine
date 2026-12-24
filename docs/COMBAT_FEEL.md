# How a blow feels

Everything here is only seen. Who is hit, when and for how much is settled by the rules (docs/STATS.md); the state behind
the picture (`Feel` in `src/game/Game.h`) is never read by them. The code is `src/game/Impact.cpp`, the poses are
`strikeAt` and `meleeBlow` in `src/game/GameUtil.h`.

- **The swing** is drawn back, held a moment, and goes faster and faster until it lands, at the very moment the dice are
  rolled. Its weight then carries it past the mark. A one-handed blade alternates a cut from over the shoulder with a level
  sweep back; hammers and giants smash straight down; daggers stab with the shoulder behind them; animals lunge, and their
  teeth arrive when the wound does. The figure steps into the blow, and aims lower at something shorter than it is.
- **The pause**: when a blow lands, the pictures of striker and struck stand still for 0.04 to 0.13 s (longest for critical
  hits and kills), then catch up. The game's own clock does not stop.
- **The struck** flash, are thrown over the way the blow went, twist, and swing back. Large creatures give way less. A miss
  makes its target sway aside, with no flash and no pause.
- **The slain** fall away from the blow, gathering speed, bounce once and raise dust.
- **Blades** leave a streak along the arc they really travel.
- **The view** is jolted along the blow, harder for critical hits, kills, wounds to the hero and a giant's blow nearby.
  The hero's aim is not moved. Graphics menu: HITS JOLT THE VIEW.

Test hooks: `VX_DUEL=name,meters,seconds` puts one foe before the hero, who strikes every so many seconds;
`VX_FILM=t0,t1` with `VX_SHOTS=prefix` writes every frame between two moments; `VX_DT=0.0167` keeps a slow machine's
steps even; `VX_CAM_ORBIT=1.5` looks from the side.
