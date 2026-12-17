#!/usr/bin/env python3
"""Synthesizes the placeholder sounds and music in assets/audio (run from the repo root).

Every file is made from sine waves, plucked strings and filtered noise by the recipes below: nothing is sampled, so the
files are the project's own. They are stand-ins that show every action and area working; replace them in the game's
editor (F10) with recorded or composed ones.

    python3 tools/audio/make_placeholders.py            # everything
    python3 tools/audio/make_placeholders.py sounds     # only assets/audio/sounds
    python3 tools/audio/make_placeholders.py music      # only assets/audio/music (needs ffmpeg for .ogg)
    python3 tools/audio/make_placeholders.py config     # write assets/audio/audio.cfg afresh: every placeholder given to its
                                                        # action or area. This throws away what the editor has saved there.

Needs numpy and scipy. The same seed gives the same files.
"""
import os, subprocess, sys, wave
import numpy as np
from scipy import signal

SR = 44100
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "audio")
rng = np.random.default_rng(7)


# ---------------------------------------------------------------- building blocks
def t_(d): return np.arange(int(d * SR)) / SR
def noise(d): return rng.uniform(-1, 1, int(d * SR))
def env(d, a=0.005, r=None, curve=4.0):
    """fast attack, exponential fall over the whole length"""
    t = t_(d); r = d if r is None else r
    return np.minimum(t / max(a, 1e-4), 1.0) * np.exp(-curve * t / r)
def lp(x, f, order=2): return signal.sosfilt(signal.butter(order, min(f, SR * 0.45), "low", fs=SR, output="sos"), x)
def hp(x, f, order=2): return signal.sosfilt(signal.butter(order, f, "high", fs=SR, output="sos"), x)
def bp(x, lo, hi, order=2): return signal.sosfilt(signal.butter(order, [lo, min(hi, SR * 0.45)], "band", fs=SR, output="sos"), x)
def sine(f, d, ph=0.0): return np.sin(2 * np.pi * f * t_(d) + ph)
def sweep(f0, f1, d, shape="exp"):
    t = t_(d)
    f = f0 * (f1 / f0) ** (t / d) if shape == "exp" else f0 + (f1 - f0) * t / d
    return np.sin(2 * np.pi * np.cumsum(f) / SR)
def saw_sweep(f0, f1, d):
    t = t_(d); f = f0 * (f1 / f0) ** (t / d)
    ph = np.cumsum(f) / SR
    return 2 * (ph % 1.0) - 1
def norm(x, peak=0.85): return x * (peak / max(np.max(np.abs(x)), 1e-9))
def pad(x, d): return np.concatenate([x, np.zeros(max(0, int(d * SR) - len(x)))])
def mix(*parts):
    n = max(len(p) for p in parts); out = np.zeros(n)
    for p in parts: out[:len(p)] += p
    return out
def at(x, when, total=None):
    """x placed `when` seconds in"""
    out = np.concatenate([np.zeros(int(when * SR)), x])
    return pad(out, total) if total else out
def fade(x, a=0.003, r=0.02):
    n = len(x); e = np.ones(n)
    na, nr = min(n, int(a * SR)), min(n, int(r * SR))
    e[:na] *= np.linspace(0, 1, na); e[n - nr:] *= np.linspace(1, 0, nr)
    return x * e
def seamless(x, overlap=0.5):
    """the end is folded over the start, so the loop has no seam"""
    n = int(overlap * SR); body = x[:-n].copy()
    k = np.linspace(0, 1, n)
    body[:n] = body[:n] * np.sqrt(k) + x[-n:] * np.sqrt(1 - k)
    return body
def bell(f, d, partials=((1, 1), (2.0, 0.6), (2.76, 0.45), (5.4, 0.25), (8.9, 0.12)), fall=5.0):
    return sum(a * sine(f * m, d, rng.uniform(0, 6)) * env(d, 0.002, d / (1 + 0.5 * i), fall) for i, (m, a) in enumerate(partials))
def clang(d=0.6, base=520, fall=6.0):
    return bell(base, d, ((1, 1), (2.27, 0.8), (3.31, 0.7), (4.61, 0.5), (6.35, 0.4), (8.1, 0.25)), fall) + 0.3 * hp(noise(d), 3000) * env(d, 0.001, 0.03)
def thump(f=80, d=0.25, drop=0.5): return sweep(f, f * drop, d) * env(d, 0.003, d, 5)
def thock(f=700, d=0.12): return bp(noise(d), f * 0.7, f * 1.4, 2) * env(d, 0.001, d, 7) * 3 + 0.6 * thump(f / 5, d)
def whoosh(d, f0, f1, width=0.6):
    n = noise(d); t = t_(d); out = np.zeros(len(n)); steps = 12
    for i in range(steps):          # a band that travels: twelve fixed bands, each heard in its turn
        f = f0 * (f1 / f0) ** (i / (steps - 1))
        w = np.exp(-((t / d - i / (steps - 1)) * steps / 2.2) ** 2)
        out += bp(n, f * (1 - width / 2), f * (1 + width / 2)) * w
    return out * np.sin(np.pi * t / d) ** 1.5
def pluck(f, d, bright=0.5):
    """a plucked string (Karplus-Strong)"""
    n = int(SR / f); buf = rng.uniform(-1, 1, n); buf = lp(buf, 1500 + 6000 * bright)
    out = np.empty(int(d * SR)); k = 0.996 - 0.002 * (1 - bright)
    for i in range(len(out)):
        j = i % n; out[i] = buf[j]; buf[j] = k * 0.5 * (buf[j] + buf[(j + 1) % n])
    return out
def voice(f0, f1, d, formants=((700, 1100),), rough=0.0):
    src = saw_sweep(f0, f1, d) * (1 + rough * lp(noise(d), 60) * 6)
    return sum(bp(src, lo, hi) for lo, hi in formants) * np.sin(np.pi * np.minimum(t_(d) / d * 1.15, 1.0)) ** 0.6
def coins(d, n, f=3200):
    out = np.zeros(int(d * SR))
    for _ in range(n):
        p = bell(f * rng.uniform(0.8, 1.5), 0.12, ((1, 1), (1.51, 0.7), (2.33, 0.5), (3.9, 0.3)), 9) * rng.uniform(0.5, 1)
        s = int(rng.uniform(0, d - 0.13) * SR); out[s:s + len(p)] += p
    return out
def rustle(d, f=2500, grains=14):
    out = np.zeros(int(d * SR))
    for _ in range(grains):
        g = hp(noise(0.05), f * rng.uniform(0.6, 1.4)) * env(0.05, 0.004, 0.05, 5) * rng.uniform(0.4, 1)
        s = int(rng.uniform(0, d - 0.06) * SR); out[s:s + len(g)] += g
    return out
def tone(f, d, kind="flute"):
    t = t_(d)
    if kind == "flute": return (np.sin(2 * np.pi * f * t + 0.25 * np.sin(2 * np.pi * 5 * t)) + 0.25 * np.sin(4 * np.pi * f * t)) * np.minimum(t / 0.06, 1) * np.minimum((d - t) / 0.08, 1) + 0.03 * hp(noise(d), 4000)
    if kind == "brass": return lp(saw_sweep(f, f, d), 1400) * np.minimum(t / 0.05, 1) * np.minimum((d - t) / 0.1, 1)
    if kind == "box": return bell(f, d, ((1, 1), (3.0, 0.3), (5.1, 0.1)), 5)
    return sine(f, d)
def note(name):
    """'A4' or 'C#3' or 'Bb2' as Hz"""
    semis = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}[name[0]]
    rest = name[1:]
    if rest[0] == "#": semis += 1; rest = rest[1:]
    elif rest[0] == "b": semis -= 1; rest = rest[1:]
    return 440.0 * 2 ** ((semis - 9 + 12 * (int(rest) - 4)) / 12)


def write_wav(path, x, channels=1):
    x = np.clip(x, -1, 1)
    with wave.open(path, "wb") as w:
        w.setnchannels(channels); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((x * 32767).astype("<i2").tobytes())


# ---------------------------------------------------------------- the sounds
def sounds():
    S = {}
    # --- combat
    for i in (1, 2): S[f"swing_{i}"] = norm(whoosh(0.28, 500 * i ** 0.3, 2600), 0.6)
    for i in (1, 2): S[f"hit_{i}"] = norm(mix(thump(110, 0.2), lp(noise(0.15), 1800) * env(0.15, 0.001, 0.15, 6), 0.4 * clang(0.2, 900 + 200 * i, 10)))
    S["miss"] = norm(mix(whoosh(0.2, 1500, 700), at(0.3 * thock(1800, 0.04), 0.12)), 0.45)
    S["bow_shot"] = norm(mix(sweep(260, 190, 0.3) * env(0.3, 0.002, 0.3, 9) * (1 + 0.5 * sine(38, 0.3)), 0.5 * whoosh(0.22, 3000, 900)), 0.7)
    S["arrow_hit"] = norm(mix(thump(160, 0.12), bp(noise(0.1), 800, 2500) * env(0.1, 0.001, 0.1, 8)), 0.8)
    S["arrow_stick"] = norm(mix(thock(950, 0.1), at(sine(180, 0.25) * env(0.25, 0.002, 0.25, 6) * sine(24, 0.25) * 0.5, 0.01)), 0.7)
    S["shield_block"] = norm(mix(clang(0.7, 430, 5), thump(140, 0.1)), 0.85)
    S["dodge"] = norm(mix(lp(rustle(0.35, 1200, 18), 3500), 0.5 * whoosh(0.35, 400, 900)), 0.5)
    for i in (1, 2): S[f"hero_hurt_{i}"] = norm(voice(190 - 20 * i, 120, 0.28, ((500, 900), (1000, 1500)), 0.3), 0.7)
    S["hero_down"] = norm(mix(voice(180, 70, 0.8, ((400, 800), (900, 1300)), 0.3), at(thump(70, 0.35), 0.7)), 0.8)
    for i in (1, 2): S[f"foe_attack_{i}"] = norm(voice(95 + 25 * i, 140 + 30 * i, 0.4, ((300, 700), (1400, 2200)), 1.2), 0.7)
    for i in (1, 2): S[f"foe_hurt_{i}"] = norm(voice(330 + 60 * i, 210, 0.22, ((700, 1300), (1800, 2800)), 0.8), 0.65)
    S["foe_dies"] = norm(voice(240, 55, 1.0, ((300, 800), (1200, 2000)), 1.0) * env(1.0, 0.01, 1.0, 2.5), 0.75)
    arp = [note(n) for n in ("E5", "G#5", "B5", "E6", "G#6")]
    S["spell_cast"] = norm(mix(*[at(bell(f, 0.7, ((1, 1), (2, 0.4), (3.01, 0.2)), 5), 0.06 * i) for i, f in enumerate(arp)], 0.25 * whoosh(0.6, 1500, 7000)), 0.7)
    S["spell_fail"] = norm(mix(saw_sweep(520, 110, 0.5) * sine(31, 0.5) * env(0.5, 0.005, 0.5, 3) * 0.5, hp(noise(0.5), 3500) * env(0.5, 0.01, 0.5, 6) * 0.5), 0.6)
    S["spell_hit"] = norm(mix(sweep(2400, 240, 0.25) * env(0.25, 0.001, 0.25, 5), bp(noise(0.3), 1500, 6000) * env(0.3, 0.001, 0.3, 8), thump(120, 0.2)), 0.8)
    S["explosion"] = norm(mix(lp(noise(1.8), 500) * env(1.8, 0.004, 1.8, 3.5) * 2, thump(70, 0.9, 0.4) * 1.2, lp(noise(0.25), 4000) * env(0.25, 0.001, 0.25, 6)), 0.95)
    S["heal"] = norm(mix(*[tone(note(n), 1.4, "flute") * np.sin(np.pi * t_(1.4) / 1.4) for n in ("C5", "E5", "G5", "C6")], at(bell(note("C6"), 1.0), 0.3) * 0.6), 0.6)
    S["fight_start"] = norm(mix(tone(note("D4"), 0.35, "brass"), at(tone(note("A4"), 0.9, "brass"), 0.35), at(thump(90, 0.3), 0.0), at(thump(90, 0.3), 0.35)), 0.75)
    S["fight_won"] = norm(mix(*[at(tone(note(n), d, "brass"), w) for n, w, d in (("G4", 0, 0.2), ("C5", 0.2, 0.2), ("E5", 0.4, 0.2), ("G5", 0.6, 0.8))]), 0.7)
    S["level_up"] = norm(mix(*[at(bell(note(n), 0.9, ((1, 1), (2, 0.5), (3, 0.25)), 4), 0.09 * i) for i, n in enumerate(("C5", "E5", "G5", "C6", "E6", "G6"))], at(0.2 * coins(0.6, 10, 5000), 0.4)), 0.7)
    # --- the town
    S["town_enter"] = norm(mix(bell(note("A3"), 2.4, fall=3), at(bell(note("A3"), 2.0, fall=3) * 0.8, 1.0)), 0.6)
    S["keeper_greet"] = norm(mix(bell(note("E6"), 0.5, fall=6), at(bell(note("C6"), 0.7, fall=5), 0.16)), 0.55)
    S["buy"] = norm(coins(0.4, 7), 0.6)
    S["sell"] = norm(mix(coins(0.6, 12, 2800), at(thock(500, 0.08) * 0.5, 0.5)), 0.6)
    S["refused"] = norm(mix(lp(saw_sweep(150, 140, 0.14), 900) * fade(np.ones(int(0.14 * SR))), at(lp(saw_sweep(118, 108, 0.2), 900) * fade(np.ones(int(0.2 * SR))), 0.19)), 0.5)
    S["inn_rest"] = norm(mix(*[at(tone(note(n), 1.0, "box"), 0.3 * i) for i, n in enumerate(("A5", "F5", "D5", "A4"))]), 0.55)
    S["temple"] = norm(mix(*[lp(saw_sweep(note(n), note(n), 2.2), 900) * np.sin(np.pi * t_(2.2) / 2.2) for n in ("D3", "A3", "D4", "F#4")], at(bell(note("D5"), 1.6, fall=3) * 2, 0.5)), 0.6)
    S["smith"] = norm(mix(*[at(mix(clang(0.5, 780 + 40 * i, 7), thump(180, 0.06)), w) for i, w in enumerate((0.0, 0.32, 0.5))]), 0.8)
    S["lesson"] = norm(mix(*[at(thock(650 + 120 * i, 0.1), w) for i, w in enumerate((0.0, 0.22, 0.36))], at(0.3 * whoosh(0.2, 800, 2200), 0.05)), 0.7)
    S["carouse"] = norm(mix(clang(0.35, 1500, 9) * 0.5, *[at(pluck(note(n), 0.5, 0.7), 0.3 + 0.13 * i) for i, n in enumerate(("G4", "B4", "D5", "G5", "D5", "B4", "G4"))]), 0.65)
    # --- the land
    for i in (1, 2, 3): S[f"chop_wood_{i}"] = norm(mix(thock(520 + 90 * i, 0.14), 0.5 * hp(noise(0.05), 2500) * env(0.05, 0.001, 0.05, 6), thump(95, 0.12)), 0.85)
    for i in (1, 2): S[f"cut_grass_{i}"] = norm(mix(hp(whoosh(0.22, 2500 + 500 * i, 6500), 1800), 0.5 * rustle(0.22, 3500, 8)), 0.4)
    for i in (1, 2): S[f"stone_spark_{i}"] = norm(mix(clang(0.3, 1900 + 350 * i, 11), 0.5 * hp(noise(0.06), 5000) * env(0.06, 0.001, 0.06, 5)), 0.6)
    for i in (1, 2): S[f"break_stone_{i}"] = norm(mix(thump(85, 0.2), lp(rustle(0.45, 600 + 200 * i, 22), 2800) * env(0.45, 0.002, 0.45, 3) * 2, 0.3 * clang(0.15, 1200, 14)), 0.9)
    S["dig_earth"] = norm(mix(lp(noise(0.2), 700) * env(0.2, 0.004, 0.2, 5) * 2, thump(75, 0.18), at(0.3 * lp(rustle(0.2, 900, 8), 2500), 0.05)), 0.7)
    creak = bp(saw_sweep(70, 46, 1.6) * (1 + 0.8 * lp(noise(1.6), 25) * 8), 350, 1800) * np.sin(np.pi * t_(1.6) / 1.6)
    S["tree_fall"] = norm(mix(creak * 2, *[at(thock(800 + 300 * rng.random(), 0.07) * 0.6, w) for w in (0.2, 0.55, 0.8, 0.95, 1.2, 1.3)], at(0.6 * lp(rustle(0.9, 1800, 40), 5000), 0.9)), 0.8)
    for i in (1, 2): S[f"debris_land_{i}"] = norm(mix(thump(60 + 8 * i, 0.4, 0.45) * 1.5, lp(noise(0.5), 900) * env(0.5, 0.003, 0.5, 5), at(0.4 * lp(rustle(0.5, 1500, 20), 4500), 0.05)), 0.9)
    S["fire_catch"] = norm(mix(lp(whoosh(0.8, 250, 2400, 1.0), 5000), 0.3 * rustle(0.8, 3000, 14) * np.linspace(0.2, 1, int(0.8 * SR))), 0.6)
    fire = lp(noise(6.5), 420) * 1.5 * (1 + 0.4 * lp(noise(6.5), 3) * 12)
    for _ in range(90):
        c = hp(noise(0.012), 1500) * env(0.012, 0.0005, 0.012, 4) * rng.uniform(0.3, 1.2); s = int(rng.uniform(0, 6.4) * SR); fire[s:s + len(c)] += c
    S["fire_loop"] = norm(seamless(fire), 0.6)
    S["torch_lit"] = norm(mix(clang(0.05, 4200, 20) * 0.5, at(clang(0.05, 4600, 20) * 0.5, 0.16), at(lp(whoosh(0.55, 300, 2200, 1.0), 4500), 0.22)), 0.55)
    S["torch_out"] = norm(hp(noise(0.5), 2800) * env(0.5, 0.01, 0.5, 5), 0.4)
    S["campfire"] = norm(mix(thock(380, 0.12), at(thock(460, 0.12), 0.22), at(thock(330, 0.14), 0.4), at(clang(0.05, 4400, 20) * 0.4, 0.7), at(lp(whoosh(0.8, 250, 2000, 1.0), 4500), 0.78)), 0.65)
    for i in (1, 2, 3, 4): S[f"footstep_{i}"] = norm(mix(lp(noise(0.09), 500 + 120 * i) * env(0.09, 0.004, 0.09, 6), 0.5 * thump(90 + 6 * i, 0.07), 0.15 * rustle(0.09, 2500, 3)), 0.35)
    S["landing"] = norm(mix(thump(80, 0.22, 0.45), lp(noise(0.16), 700) * env(0.16, 0.003, 0.16, 5), 0.2 * rustle(0.2, 2000, 6)), 0.7)
    for i in (1, 2):
        d = 0.4
        drops = sum(at(sweep(500 + 300 * rng.random(), 1400 + 600 * rng.random(), 0.05) * env(0.05, 0.003, 0.05, 4) * 0.4, rng.uniform(0.02, 0.3), d + 0.1) for _ in range(5))
        S[f"splash_{i}"] = norm(mix(bp(noise(d), 500, 5000) * env(d, 0.01, d, 5), drops), 0.5)
    S["pickup"] = norm(mix(bell(note("B5"), 0.3, ((1, 1), (2.4, 0.4), (4.1, 0.2)), 7), at(bell(note("E6"), 0.5, ((1, 1), (2.4, 0.4), (4.1, 0.2)), 6), 0.08), 0.3 * coins(0.3, 4)), 0.55)
    S["pack"] = norm(mix(lp(rustle(0.3, 900, 14), 3000), at(clang(0.04, 3000, 25) * 0.25, 0.24)), 0.4)
    S["forage"] = norm(mix(rustle(0.9, 2800, 30), at(thock(1200, 0.03) * 0.3, 0.35), at(thock(1500, 0.03) * 0.3, 0.7)), 0.45)
    S["trap"] = norm(mix(clang(0.06, 2600, 22) * 0.6, at(sweep(180, 420, 0.25) * env(0.25, 0.002, 0.25, 7) * (1 + 0.6 * sine(46, 0.25)), 0.07), at(thock(420, 0.14), 0.3), at(clang(0.5, 640, 7) * 0.5, 0.3)), 0.85)
    rain = bp(noise(8.5), 1200, 9000) * 0.5 * (1 + 0.15 * lp(noise(8.5), 1.5) * 15) + lp(noise(8.5), 400) * 0.25
    for _ in range(260):
        c = bp(noise(0.008), 2500, 8000) * env(0.008, 0.0005, 0.008, 4) * rng.uniform(0.2, 0.8); s = int(rng.uniform(0, 8.4) * SR); rain[s:s + len(c)] += c
    S["rain_loop"] = norm(seamless(rain), 0.5)
    n = noise(10.5); t = t_(10.5)
    wind = sum(bp(n, f * 0.75, f * 1.3) * (0.5 + 0.5 * np.sin(2 * np.pi * t / 10 * k + ph)) for f, k, ph in ((260, 1, 0), (420, 2, 1.3), (700, 1, 2.6), (1100, 3, 4.0)))
    S["wind_loop"] = norm(seamless(wind), 0.5)
    S["thunder"] = norm(mix(lp(noise(0.12), 5000) * env(0.12, 0.001, 0.12, 4), at(lp(noise(4.2), 220) * env(4.2, 0.05, 4.2, 3) * (1 + lp(noise(4.2), 4) * 10) * 3, 0.05), at(thump(55, 1.2, 0.5), 0.08)), 0.95)

    out = os.path.join(ROOT, "sounds"); os.makedirs(out, exist_ok=True)
    for name, x in S.items(): write_wav(os.path.join(out, name + ".wav"), fade(x, 0.001, 0.01) if not name.endswith("_loop") else x)
    print(f"{len(S)} sounds in {os.path.normpath(out)}")
    return sorted(S)


# ---------------------------------------------------------------- the music
class Loop:
    """A stereo loop: whatever rings past the end comes round to the start, so it repeats without a seam."""
    def __init__(self, seconds): self.n = int(seconds * SR); self.buf = np.zeros((self.n, 2))
    def add(self, x, when, gain=1.0, pan=0.0):
        s = int(when * SR) % self.n; l, r = gain * np.cos((pan + 1) * np.pi / 4), gain * np.sin((pan + 1) * np.pi / 4)
        while len(x):
            k = min(len(x), self.n - s)
            self.buf[s:s + k, 0] += x[:k] * l; self.buf[s:s + k, 1] += x[:k] * r
            x = x[k:]; s = 0
    def echo(self, delay, amount):
        d = int(delay * SR); self.buf += amount * np.roll(self.buf, d, axis=0)[:, ::-1] + amount * 0.5 * np.roll(self.buf, 2 * d, axis=0)

def padnote(f, d, bright=700):
    t = t_(d)
    x = sum(saw_sweep(f * k, f * k, d) for k in (0.996, 1.0, 1.005)) / 3
    return lp(x, bright) * np.minimum(t / (0.25 * d), 1) * np.minimum((d - t) / (0.3 * d), 1)

SCALES = {"major": (0, 2, 4, 5, 7, 9, 11), "minor": (0, 2, 3, 5, 7, 8, 10), "dorian": (0, 2, 3, 5, 7, 9, 10), "phrygian": (0, 1, 3, 5, 7, 8, 10),
          "pentatonic": (0, 2, 4, 7, 9), "whole": (0, 2, 4, 6, 8, 10)}
def deg(root, scale, i):
    s = SCALES[scale]; return note(root) * 2 ** ((s[i % len(s)] + 12 * (i // len(s))) / 12)

def piece(seed, root, scale, bpm, bars, chords, lead, lead_gain=0.5, pad_gain=0.3, pad_bright=700, arp=None, drum=None, drone=0.0, density=0.75, echo=(0.33, 0.25), extra=None):
    """chords: scale degrees of each bar's chord root. lead: 'pluck', 'flute', 'box', 'brass' or None."""
    r = np.random.default_rng(seed); beat = 60.0 / bpm; bar = 4 * beat
    L = Loop(bars * bar)
    for b in range(bars):
        c = chords[b % len(chords)]
        for k, j in enumerate((c, c + 2, c + 4)): L.add(padnote(deg(root, scale, j) / 2, bar * 1.1, pad_bright), b * bar, pad_gain, (-0.5, 0.5, 0)[k])
        if drone: L.add(padnote(note(root) / 4, bar * 1.1, 260), b * bar, drone)
        if arp:
            for i in range(arp):
                j = c + (0, 2, 4, 7, 4, 2, 9, 4)[i % 8]
                L.add(pluck(deg(root, scale, j), min(1.2, bar / arp * 3), 0.6), b * bar + i * bar / arp, 0.3, 0.6 * np.sin(i))
        if drum:
            for i, hit in enumerate(drum):
                if hit == "x": L.add(thump(70, 0.3), b * bar + i * bar / len(drum), 0.6)
                elif hit == "o": L.add(hp(noise(0.08), 3000) * env(0.08, 0.001, 0.08, 5), b * bar + i * bar / len(drum), 0.12, 0.3)
                elif hit == "k": L.add(clang(0.3, 900, 10), b * bar + i * bar / len(drum), 0.16, -0.4)
    if lead:
        j = 7; when = 0.0; total = bars * bar
        while when < total - 1e-6:
            dur = beat * r.choice((0.5, 1, 1, 2), p=(0.25, 0.4, 0.2, 0.15))
            c = chords[int(when / bar) % len(chords)]
            if r.random() < density:
                j = int(np.clip(j + r.choice((-2, -1, -1, 1, 1, 2)), 3, 14))
                if r.random() < 0.4: j = c + 7 + r.choice((0, 2, 4))      # lean on the chord
                f = deg(root, scale, j)
                x = pluck(f, max(dur * 2.0, 0.6), 0.75) if lead == "pluck" else tone(f, dur * (1.6 if lead == "box" else 0.95), lead)
                L.add(x, when, lead_gain, 0.25 * np.sin(when))
            when += dur
    if extra: extra(L, r, bar, bars)
    if echo: L.echo(*echo)
    return L.buf / max(np.max(np.abs(L.buf)), 1e-9) * 0.7

def drips(L, r, bar, bars):
    for _ in range(int(bars * 2.5)):
        f = r.uniform(900, 2600)
        L.add(sweep(f, f * 1.5, 0.06) * env(0.06, 0.002, 0.06, 4), r.uniform(0, bars * bar), r.uniform(0.15, 0.4), r.uniform(-0.9, 0.9))
def far_bells(L, r, bar, bars):
    for b in range(0, bars, 2): L.add(bell(deg("C3", "phrygian", int(r.integers(0, 5))) , 3.0, fall=2.5), b * bar + r.uniform(0, bar), 0.35, r.uniform(-0.7, 0.7))
def anvils(L, r, bar, bars):
    for b in range(bars):
        for w in (0.0, 0.5, 0.625): L.add(clang(0.4, 700 + 60 * (b % 3), 8), (b + w) * bar, 0.14, 0.5 if w else -0.5)

MUSIC = {
    "plains":    dict(seed=1, root="D4", scale="major", bpm=84, bars=12, chords=(0, 3, 4, 0, 5, 3), lead="pluck", arp=8, pad_gain=0.22),
    "forest":    dict(seed=2, root="A3", scale="dorian", bpm=72, bars=12, chords=(0, 3, 0, 6, 0, 4), lead="flute", lead_gain=0.4, arp=4, pad_gain=0.25),
    "mountains": dict(seed=3, root="E3", scale="minor", bpm=60, bars=10, chords=(0, 5, 3, 4, 0), lead="brass", lead_gain=0.35, density=0.5, drum="x.......", drone=0.25, pad_bright=900, echo=(0.5, 0.35)),
    "swamp":     dict(seed=4, root="C3", scale="phrygian", bpm=54, bars=8, chords=(0, 1, 0, 6), lead="flute", lead_gain=0.22, density=0.35, drone=0.35, pad_bright=450, extra=far_bells, echo=(0.6, 0.4)),
    "river":     dict(seed=5, root="G3", scale="pentatonic", bpm=92, bars=12, chords=(0, 2, 3, 0, 4, 2), lead="box", lead_gain=0.3, density=0.6, arp=16, pad_gain=0.2),
    "town":      dict(seed=6, root="F3", scale="major", bpm=108, bars=16, chords=(0, 3, 4, 0, 5, 3, 4, 0), lead="pluck", lead_gain=0.55, density=0.9, arp=8, drum="x.o.x.o.", pad_gain=0.15),
    "dungeon":   dict(seed=7, root="D3", scale="minor", bpm=50, bars=8, chords=(0, 5, 0, 1), lead="box", lead_gain=0.25, density=0.3, drum="x..x....", drone=0.4, pad_bright=380, echo=(0.7, 0.45)),
    "castle":    dict(seed=8, root="C3", scale="minor", bpm=66, bars=12, chords=(0, 5, 3, 4, 0, 6), lead="brass", lead_gain=0.4, density=0.7, drum="x..ox.o.", pad_bright=1000),
    "tower":     dict(seed=9, root="B3", scale="whole", bpm=58, bars=8, chords=(0, 2, 1, 3), lead="box", lead_gain=0.35, density=0.6, arp=6, pad_gain=0.2, pad_bright=600, echo=(0.45, 0.45)),
    "cave":      dict(seed=10, root="E3", scale="phrygian", bpm=48, bars=8, chords=(0, 0, 1, 0), lead=None, drone=0.45, pad_gain=0.18, pad_bright=350, extra=drips, echo=(0.8, 0.5)),
    "combat":    dict(seed=12, root="D3", scale="minor", bpm=132, bars=16, chords=(0, 0, 5, 6, 0, 0, 3, 4), lead="brass", lead_gain=0.4, density=0.85, arp=8, drum="x.oxx.o.", drone=0.2, pad_bright=1100, echo=(0.23, 0.15)),
    "mine":      dict(seed=11, root="E3", scale="minor", bpm=76, bars=12, chords=(0, 0, 5, 4, 0, 3), lead="brass", lead_gain=0.25, density=0.4, drum="x...x...", drone=0.35, pad_bright=500, extra=anvils),
}

def music():
    out = os.path.join(ROOT, "music"); os.makedirs(out, exist_ok=True)
    for name, spec in MUSIC.items():
        if len(sys.argv) > 2 and name not in sys.argv[2:]: continue      # music NAME ...: only those pieces
        x = piece(**spec)
        wav = os.path.join(out, f"placeholder_{name}.wav"); ogg = wav[:-4] + ".ogg"
        write_wav(wav, x.reshape(-1), 2)
        try:
            subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", wav, "-c:a", "libvorbis", "-q:a", "4", ogg], check=True)
            os.remove(wav)
        except (OSError, subprocess.CalledProcessError):
            print(f"  ffmpeg could not make {ogg}: left as wav")
        print(f"  {name}: {len(x) / SR:.0f} s")
    print(f"music in {os.path.normpath(out)}")


def config():
    import re
    path = os.path.join(ROOT, "audio.cfg")
    by = {}
    for f in sorted(os.listdir(os.path.join(ROOT, "sounds"))):
        if f.endswith(".wav"): by.setdefault(re.sub(r"_\d+$", "", f[:-4]), []).append(f)
    with open(path, "w") as out:
        out.write("# What is heard where and when. Written by the game's music and sound editor (F10); it can be edited by hand too.\n"
                  "# music AREA VOLUME | file | file ...     files in assets/audio/music, played in turn\n"
                  "# sound ACTION VOLUME | file | file ...   files in assets/audio/sounds, one picked each time\n"
                  "volume master 1.00\nvolume music 0.60\nvolume sound 1.00\n")
        for name in MUSIC:
            f = next((n for n in sorted(os.listdir(os.path.join(ROOT, "music"))) if n.startswith(f"placeholder_{name}.")), None)
            if f: out.write(f"music {name} 1.00 | {f}\n")
        for action, files in by.items(): out.write(f"sound {action} 1.00 | " + " | ".join(files) + "\n")
    print("wrote", os.path.normpath(path))


if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else "all"
    if what in ("all", "sounds"): sounds()
    if what in ("all", "music"): music()
    if what == "config": config()
