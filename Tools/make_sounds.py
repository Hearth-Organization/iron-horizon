"""Makes Iron Horizon's sounds from scratch (no recordings, nothing to license): Assets/Sounds/*.wav.

usage: python3 Tools/make_sounds.py [OUT_DIR]   (default Assets/Sounds)

Everything is built up from noise, tones and decays the way the real sound is made:
- chuff1-4: a steam engine's exhaust beat, a puff of steam up the stack (a sharp blast of noise shaped by the stack and
  smokebox, with a thump under it). The game plays one at every beat of the drivers (four a turn, a 4-8-8-4 has two
  engines drifting in and out of step).
- whistle: a six-chime steam whistle (the Big Boy's kind): six steam tones a little out of tune with each other, breathy,
  with a slow waver. A loop.
- horn: a five-chime air horn (a modern diesel's), brassy. A loop.
- diesel_idle, diesel_run: a big two-stroke diesel at idle and working hard (the firing beat, the exhaust, the turbo
  whine). Loops, crossfaded by the throttle.
- rail: the steady rumble and hiss of steel wheels on rail. A loop, louder with speed.
- joint: wheels over a rail joint, "ka-chunk". Played as each truck crosses one (39 ft rails).
- bell: a locomotive bell ringing (two strokes). A loop.
- hiss: a standing steam engine's quiet hiss (blower, air pump). A loop.
- brakes: brake shoes squealing as the train slows to a stop. A loop.
- country: the world around: wind in the grass and trees, birds now and then. A loop.
- rain_light, rain_heavy: rain on the ground, leaves and the train: countless tiny ticks (each drop a click that rings
  briefly) over a hiss; heavy rain is denser and lower. Loops.
- wind_strong: a strong gusty wind roaring in the trees, with whistles round the train. A loop.
- thunder1-3: thunder: a crack (near) or none (far), then a long rolling rumble as the sound comes back from the hills,
  a few seconds. Played after each lightning flash, delayed by its distance (sound travels ~1,100 ft a second).

Mono, 44.1 kHz, 16 bit. Loops are crossfaded end into start so they run without a click.
"""
import os
import sys
import wave

import numpy as np
from scipy import signal

RATE = 44100
rng = np.random.default_rng(1435)


def t(seconds):
    return np.arange(int(seconds * RATE)) / RATE


def noise(seconds):
    return rng.standard_normal(int(seconds * RATE))


def band(x, lo, hi, order=2):
    sos = signal.butter(order, [lo, hi], btype="bandpass", fs=RATE, output="sos")
    return signal.sosfilt(sos, x)


def low(x, hz, order=2):
    return signal.sosfilt(signal.butter(order, hz, btype="lowpass", fs=RATE, output="sos"), x)


def high(x, hz, order=2):
    return signal.sosfilt(signal.butter(order, hz, btype="highpass", fs=RATE, output="sos"), x)


def resonator(x, hz, q):
    b, a = signal.iirpeak(hz, q, fs=RATE)
    return signal.lfilter(b, a, x)


def loop(x, fade=0.4):
    """Crossfades the last `fade` seconds into the start, so the sound runs round without a seam."""
    n = int(fade * RATE)
    head, body, tail = x[:n], x[n:-n], x[-n:]
    ramp = np.linspace(0, 1, n)
    return np.concatenate([tail * (1 - ramp) + head * ramp, body])


def norm(x, peak=0.9):
    return x / (np.max(np.abs(x)) + 1e-9) * peak


def write(path, x):
    pcm = (np.clip(x, -1, 1) * 32767).astype(np.int16)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(pcm.tobytes())
    print(f"{os.path.basename(path)}: {len(x) / RATE:.2f} s")


def chuff(variant):
    d = 0.42
    tt = t(d)
    # the blast: broad noise through the stack's resonances, a fast attack and a decay with a long breathy tail
    blast = band(noise(d), 90, 2400)
    for hz, q in ((180 + variant * 12, 3), (420 - variant * 15, 4), (950 + variant * 30, 5)):
        blast += resonator(noise(d), hz, q) * 0.6
    env = (1 - np.exp(-tt / 0.006)) * (0.75 * np.exp(-tt / (0.055 + variant * 0.008)) + 0.25 * np.exp(-tt / 0.18))
    # the thump of the exhaust leaving the nozzle, felt more than heard
    thump = np.sin(2 * np.pi * (48 + variant * 4) * tt) * np.exp(-tt / 0.04)
    hiss = high(noise(d), 3500) * np.exp(-tt / 0.03) * 0.15
    return norm(blast * env + thump * 0.9 + hiss, 0.95)


def chime(freqs, seconds, breath, brass):
    tt = t(seconds)
    out = np.zeros_like(tt)
    for i, f in enumerate(freqs):
        # each chime wavers a little on its own (steam or air pressure), slightly out of tune with its neighbours
        wob = 1 + 0.004 * np.sin(2 * np.pi * (0.7 + 0.23 * i) * tt + i) + 0.0015 * low(noise(seconds), 3) * 20
        phase = 2 * np.pi * np.cumsum(f * wob) / RATE
        tone = np.zeros_like(tt)
        for h in range(1, 9):
            tone += np.sin(h * phase) * (brass ** (h - 1)) / h ** 0.6
        out += tone * (1.0 - 0.06 * i)
    out = low(out, 4200)
    out += band(noise(seconds), 600, 5000) * breath * np.std(out)
    return out


def whistle():
    # a six-chime whistle: a big low chord, steam-breathy
    return norm(loop(chime([233.1, 277.2, 311.1, 349.2, 392.0, 466.2], 4.0, 0.9, 0.42), 0.5), 0.85)


def horn():
    # a five-chime air horn: brighter and brassier than the whistle
    return norm(loop(chime([311.1, 370.0, 415.3, 493.9, 554.4], 4.0, 0.15, 0.7), 0.5), 0.85)


def diesel(rpm, load):
    seconds = 4.0
    tt = t(seconds)
    cylinders = 16
    fire = rpm / 60 * cylinders / 2   # a two-stroke fires each cylinder once a turn... in pairs by the beat you hear
    beat = fire / 4
    phase = (tt * beat) % 1
    pulses = np.exp(-phase / 0.12) * (1 + 0.15 * np.sin(2 * np.pi * tt * rpm / 60))
    rumble = band(noise(seconds), 25, 260) * pulses * 2 + np.sin(2 * np.pi * beat * tt) * 0.6
    rumble += np.sin(2 * np.pi * fire * tt) * 0.25 + np.sin(2 * np.pi * fire * 2 * tt) * 0.1
    exhaust = band(noise(seconds), 200, 1600) * (0.3 + 0.7 * pulses) * (0.3 + load)
    whine = np.sin(2 * np.pi * (1800 + 1600 * load) * tt + 0.3 * np.sin(2 * np.pi * 0.5 * tt)) * 0.05 * load
    mech = high(noise(seconds), 2500) * 0.04
    return norm(loop(rumble + exhaust * 0.6 + whine + mech, 0.5), 0.8)


def rail():
    seconds = 6.0
    tt = t(seconds)
    roar = low(np.cumsum(noise(seconds)) * 0.02, 320, 3)   # deep rolling rumble
    roar = high(roar, 30)
    sing = sum(resonator(noise(seconds), f, 60) * 0.15 for f in (740, 1180, 1960))   # the rails' own ringing
    grit = band(noise(seconds), 2000, 7000) * 0.05
    flutter = 1 + 0.2 * np.sin(2 * np.pi * 3.1 * tt) * np.sin(2 * np.pi * 0.37 * tt)
    return norm(loop((norm(roar) + sing + grit) * flutter, 0.6), 0.8)


def joint():
    d = 0.6
    tt = t(d)
    out = np.zeros_like(tt)
    for at, strength in ((0.0, 1.0), (0.11, 0.8)):   # the leading axle, then the trailing one: ka-chunk
        n = int(at * RATE)
        seg = tt[: len(tt) - n]
        hit = band(noise(len(seg) / RATE), 60, 3000) * np.exp(-seg / 0.018)
        ring = sum(np.sin(2 * np.pi * f * seg) * np.exp(-seg / dec) * a for f, dec, a in
                   ((92, 0.06, 1.0), (880, 0.05, 0.25), (1440, 0.04, 0.18), (2310, 0.03, 0.1)))
        out[n:] += (hit * 0.8 + ring) * strength
    return norm(out, 0.9)


def bell():
    seconds = 1.8
    tt = t(seconds)
    out = np.zeros_like(tt)
    for at in (0.0, 0.9):   # a stroke each swing
        n = int(at * RATE)
        seg = tt[: len(tt) - n]
        partials = ((540, 1.6, 1.0), (1075, 1.2, 0.6), (1460, 0.9, 0.45), (2120, 0.6, 0.3), (2870, 0.4, 0.18), (3610, 0.3, 0.1))
        strike = sum(np.sin(2 * np.pi * f * seg) * np.exp(-seg / dec) * a for f, dec, a in partials)
        strike += band(noise(len(seg) / RATE), 2000, 6000) * np.exp(-seg / 0.004) * 0.5
        out[n:] += strike
    # the end of the second stroke rings into the first: wrap it round
    tail = np.zeros_like(tt)
    for f, dec, a in ((540, 1.6, 1.0), (1075, 1.2, 0.6), (1460, 0.9, 0.45)):
        tail += np.sin(2 * np.pi * f * (tt + 0.9)) * np.exp(-(tt + 0.9) / dec) * a
    return norm(out + tail, 0.8)


def hiss():
    seconds = 5.0
    tt = t(seconds)
    blower = band(noise(seconds), 1500, 9000) * (0.8 + 0.2 * np.sin(2 * np.pi * 0.3 * tt))
    # an air pump thumping now and then (the cross-compound compressor: chug-ah)
    pump = np.zeros_like(tt)
    for at in (0.6, 1.5, 2.4, 3.3, 4.2):
        n = int(at * RATE)
        seg = tt[: len(tt) - n]
        pump[n:] += band(noise(len(seg) / RATE), 80, 900) * np.exp(-seg / 0.08) * 0.7
    return norm(loop(blower * 0.6 + pump, 0.5), 0.6)


def brakes():
    seconds = 4.0
    tt = t(seconds)
    squeal = np.zeros_like(tt)
    for f, a in ((2650, 1.0), (3900, 0.4), (5300, 0.2)):
        wob = 1 + 0.01 * np.sin(2 * np.pi * 0.9 * tt) + 0.004 * np.sin(2 * np.pi * 7.3 * tt)
        squeal += np.sin(2 * np.pi * np.cumsum(f * wob) / RATE) * a
    squeal *= 0.5 + 0.5 * (0.5 + 0.5 * np.sin(2 * np.pi * 0.6 * tt)) ** 2
    scrape = band(noise(seconds), 300, 4000) * 0.4
    return norm(loop(squeal * 0.5 + scrape, 0.5), 0.6)


def bird(seconds, kind):
    tt = t(seconds)
    if kind == 0:   # a robin-ish warble: a few quick rising and falling notes
        f = 2600 + 900 * np.sin(2 * np.pi * 9 * tt) * np.sin(np.pi * tt / seconds)
    elif kind == 1:   # a two-note call (a chickadee's "fee-bee")
        f = np.where(tt < seconds / 2, 3900, 3300)
    else:   # a short chirp falling
        f = 4800 - 2200 * tt / seconds
    tone = np.sin(2 * np.pi * np.cumsum(f) / RATE)
    env = np.sin(np.pi * np.clip(tt / seconds, 0, 1)) ** 2
    if kind == 1:
        env *= np.where(np.abs(tt - seconds / 2) < 0.03, 0.2, 1.0)
    return tone * env


def country():
    seconds = 24.0
    tt = t(seconds)
    gust = 0.55 + 0.45 * low(noise(seconds), 0.15, 1) / 0.02
    gust = np.clip(gust, 0.15, 1.6)
    wind = band(noise(seconds), 120, 1400) * gust * 0.5 + band(noise(seconds), 1500, 6000) * gust * 0.12   # leaves
    birds = np.zeros_like(tt)
    for i in range(16):
        at = rng.uniform(0.5, seconds - 2.0)
        kind = int(rng.integers(0, 3))
        length = (0.45, 0.6, 0.12)[kind]
        for rep in range(int(rng.integers(1, 4))):
            n = int((at + rep * (length + 0.12)) * RATE)
            b = bird(length, kind) * rng.uniform(0.04, 0.12)
            m = min(len(b), len(birds) - n)
            if m > 0:
                birds[n:n + m] += b[:m]
    return norm(loop(norm(wind, 0.5) + birds, 1.0), 0.6)


def rain(density, lo, hi):
    seconds = 12.0
    tt = t(seconds)
    n = len(tt)
    ticks = np.zeros(n)
    count = int(density * seconds)
    idx = rng.integers(0, n - 400, count)
    amp = rng.uniform(0.2, 1.0, count) ** 2
    for i, a in zip(idx, amp):
        ticks[i] += a
    # each drop rings briefly (a leaf, a puddle, the ballast): a short decaying band
    ring = np.exp(-np.arange(300) / 40.0) * np.sin(np.arange(300) * 2 * np.pi * 2400 / RATE)
    ticks = np.convolve(ticks, ring, mode="same")
    bed = band(noise(seconds), lo, hi) * 0.6
    return norm(loop(band(ticks, 600, 9000) * 0.5 + bed, 1.0), 0.7)


def wind_strong():
    seconds = 20.0
    tt = t(seconds)
    gust = np.clip(0.6 + 0.6 * low(noise(seconds), 0.2, 1) / 0.02, 0.25, 1.8)
    roar = band(noise(seconds), 60, 700) * gust
    leaves = band(noise(seconds), 1200, 7000) * gust * 0.35
    whistle = np.sin(2 * np.pi * np.cumsum(520 + 180 * gust) / RATE) * 0.05 * np.clip(gust - 0.9, 0, 1)
    return norm(loop(roar + leaves + whistle, 1.5), 0.75)


def thunder(variant):
    seconds = 7.0
    tt = t(seconds)
    near = variant == 0
    crack = band(noise(seconds), 800, 9000) * np.exp(-tt / 0.06) * (1.2 if near else 0.0)
    # the rumble: low noise in rolls as echoes come back from the hills
    rolls = np.zeros_like(tt)
    for k in range(6 + variant * 2):
        at = rng.uniform(0.05, 3.5)
        width = rng.uniform(0.4, 1.4)
        rolls += np.exp(-((tt - at) / width) ** 2) * rng.uniform(0.4, 1.0)
    rumble = low(noise(seconds), 140, 2) * rolls * np.exp(-tt / (2.2 + variant))
    return norm(crack + rumble * 6.0, 0.9)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "Assets", "Sounds")
    os.makedirs(out, exist_ok=True)
    for v in range(4):
        write(os.path.join(out, f"chuff{v + 1}.wav"), chuff(v))
    write(os.path.join(out, "whistle.wav"), whistle())
    write(os.path.join(out, "horn.wav"), horn())
    write(os.path.join(out, "diesel_idle.wav"), diesel(270, 0.0))
    write(os.path.join(out, "diesel_run.wav"), diesel(900, 1.0))
    write(os.path.join(out, "rail.wav"), rail())
    write(os.path.join(out, "joint.wav"), joint())
    write(os.path.join(out, "bell.wav"), bell())
    write(os.path.join(out, "hiss.wav"), hiss())
    write(os.path.join(out, "brakes.wav"), brakes())
    write(os.path.join(out, "country.wav"), country())
    write(os.path.join(out, "rain_light.wav"), rain(900, 2000, 8000))
    write(os.path.join(out, "rain_heavy.wav"), rain(6000, 400, 6000))
    write(os.path.join(out, "wind_strong.wav"), wind_strong())
    for v in range(3):
        write(os.path.join(out, f"thunder{v + 1}.wav"), thunder(v))


if __name__ == "__main__":
    main()
