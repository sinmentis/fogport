"""Lockdown street-style sounds (docs/systems/AUDIO_AND_FEEL.md §1): physical sounds as street objects recorded straight
(direction A) and the music layer as street funk breakbeat (M4; the click keeps M1's drum-machine rim).

Authoring tool (the import and validation never run it; they check its sha256, the hashes of its inputs and of its
outputs). Physical sounds mix the repository's recorded CC0 / CC BY layers (Kenney packs, Free Modular Magic SFX by Le Binh
Son, CC BY 4.0) with seeded noise and go through one finishing chain: high-pass, a dip where impacts turn harsh, light
saturation and the tier's tail. Music-layer sounds are synthesised from seeded oscillators and noise. Every take reseeds
its own generator, so `--only` writes the same bytes as a full run.

    python SourceData/Audio/Style/build_style_audio.py               # writes every sound
    python SourceData/Audio/Style/build_style_audio.py --only swing  # the sounds whose name contains "swing"
    python SourceData/Audio/Style/build_style_audio.py --inputs      # every recorded file the recipes read

Timing follows the sync table: a swing peaks 40 ms in (its pre-roll), a hit or release has its transient at 0 ms.
Files are 48 kHz mono 16-bit with peaks at -1 dBFS; the mix level lives in the manifest (level_db, volume).
"""
import argparse
import zlib
from pathlib import Path

import numpy as np
import soundfile
from scipy.signal import butter, fftconvolve, resample_poly, sosfilt

RATE = 48000
OUT = Path(__file__).resolve().parent
ROOT = OUT.parent
READ = set()
RNG = np.random.default_rng(0)  # reseeded before every take (main)
IMP, RPG, SCI, FAB = "Kenney/ImpactSounds/", "Kenney/RpgAudio/", "Kenney/SciFiSounds/", "FabMagic/SW_"

# ---------------------------------------------------------------- basics
NOTE = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "A#": 10, "B": 11}


def hz(name):
    return 440.0 * 2 ** ((NOTE[name[:-1]] + 12 * (int(name[-1]) + 1) - 69) / 12)


def n_of(seconds):
    return int(round(seconds * RATE))


def tt(seconds):
    return np.arange(n_of(seconds)) / RATE


def noise(seconds):
    return RNG.standard_normal(n_of(seconds))


def filt(x, kind, f, order=2):
    return sosfilt(butter(order, f, kind, fs=RATE, output="sos"), x)


def lp(x, f, order=2):
    return filt(x, "lowpass", f, order)


def hp(x, f, order=2):
    return filt(x, "highpass", f, order)


def bp(x, lo, hi, order=2):
    return filt(x, "bandpass", [lo, hi], order)


def peaking(x, f0, gain_db, q=1.0):
    """An RBJ peaking EQ."""
    a = 10 ** (gain_db / 40)
    w = 2 * np.pi * f0 / RATE
    alpha = np.sin(w) / (2 * q)
    b0, b1, b2 = 1 + alpha * a, -2 * np.cos(w), 1 - alpha * a
    a0, a1, a2 = 1 + alpha / a, -2 * np.cos(w), 1 - alpha / a
    return sosfilt(np.array([[b0 / a0, b1 / a0, b2 / a0, 1.0, a1 / a0, a2 / a0]]), x)


def env(n, attack, decay):
    t = np.arange(n) / RATE
    e = np.exp(-np.maximum(t - attack, 0) / decay)
    return e * np.minimum(t / attack, 1) if attack > 0 else e


def gate(x, seconds, release=0.03):
    """Cut at seconds with a release."""
    y = x.copy()
    a, r = n_of(seconds), n_of(release)
    if a < len(y):
        y[a:a + r] *= np.linspace(1, 0, len(y[a:a + r]))
        y[a + r:] = 0
    return y


def sweep(x, cutoff, kind="lowpass", block=256, q=None):
    """A filter whose cutoff follows cutoff(t seconds); bandpass uses q around the centre."""
    y = np.zeros_like(x)
    zi = None
    for start in range(0, len(x), block):
        f = float(np.clip(cutoff(start / RATE), 30, 20000))
        sos = butter(2, [f / q, min(f * q, 22000)] if q else f, kind, fs=RATE, output="sos")
        if zi is None or zi.shape[0] != sos.shape[0]:
            zi = np.zeros((sos.shape[0], 2))
        y[start:start + block], zi = sosfilt(sos, x[start:start + block], zi=zi)
    return y


def mixdown(*parts):
    """(offset seconds, samples, gain dB) parts."""
    n = max(n_of(o) + len(s) for o, s, _ in parts)
    y = np.zeros(n)
    for o, s, g in parts:
        y[n_of(o):n_of(o) + len(s)] += s * 10 ** (g / 20)
    return y


def pitch(x, ratio):
    """Played ratio times higher (shorter) or lower (longer)."""
    return resample_poly(x, int(round(1000 / ratio)), 1000)


def room(x, seconds=0.3, wet=0.12, tone=6000):
    """A small dry street room, only where a sound needs a body behind it (the engine adds the shared reverb)."""
    t = tt(seconds)
    ir = lp(RNG.standard_normal(len(t)) * np.exp(-t / (seconds / 6.9)), tone)
    ir /= np.sqrt(np.sum(ir ** 2))
    return x + wet * fftconvolve(x, ir)[: len(x)]


# ---------------------------------------------------------------- recorded layers
def load(relative):
    READ.add(relative)
    samples, rate = soundfile.read(ROOT / relative, dtype="float64", always_2d=True)
    samples = samples.mean(axis=1)
    if rate != RATE:
        g = np.gcd(rate, RATE)
        samples = resample_poly(samples, RATE // g, rate // g)
    return samples


def cut(x, length=None, fade_out=0.03, fade_in=0.002):
    """From the layer's attack (2 ms before it first reaches 5 % of its peak), at most length seconds."""
    peak = np.max(np.abs(x)) or 1
    a = max(0, int(np.argmax(np.abs(x) > 0.05 * peak)) - n_of(0.002))
    y = (x[a:] if length is None else x[a:a + n_of(length)]).copy()
    fi, fo = n_of(fade_in), n_of(fade_out)
    if fi:
        y[:fi] *= np.linspace(0, 1, len(y[:fi]))
    if fo and fo < len(y):
        y[-fo:] *= np.linspace(1, 0, fo)
    return y


def have(prefix, n, length=None, fade_out=0.03):
    """Take n of the repository's files whose SourceData/Audio path starts with prefix (every one of them is an input,
    so the choice stays the same while the set does)."""
    files = sorted(p.relative_to(ROOT).as_posix() for p in ROOT.glob(prefix + "*") if p.suffix in (".ogg", ".wav"))
    if not files:
        raise FileNotFoundError(f"no file starts with {prefix}")
    READ.update(files)
    return cut(load(files[n % len(files)]), length, fade_out)


# ---------------------------------------------------------------- physical palette (direction A)
def air(seconds, lo, hi, peak, decay):
    """Moving air: noise through a band that opens to hi at peak and falls back."""
    centre = lambda s: lo + (hi - lo) * (min(1, s / peak) if s < peak else np.exp(-(s - peak) / decay))
    return sweep(noise(seconds), centre, "bandpass", q=1.6) * env(n_of(seconds), peak, decay)


def sizzle(seconds):
    """Fat hitting a hot pan: bright hiss in tiny random bursts, dying away."""
    n = n_of(seconds)
    bursts = np.repeat(RNG.uniform(0.2, 1.0, n // 240 + 1), 240)[:n]
    return bp(RNG.standard_normal(n), 2500, 9500) * lp(bursts, 60) * env(n, 0.004, seconds / 3)


def crackle(seconds, per_second=9):
    n = n_of(seconds)
    x = np.zeros(n)
    hits = RNG.random(n) < per_second / RATE
    x[hits] = RNG.uniform(-1, 1, hits.sum())
    return lp(x, 6000) * 3 + 0.01 * lp(RNG.standard_normal(n), 3000)


def cloth(k, length):
    return bp(have(RPG + "cloth", k % 3, length), 500, 5000)


def thud(f0, f1, seconds, decay):
    """A body or a padded object taking a blow: a short falling sine with a little noise, no sub."""
    t = tt(seconds)
    f = f1 + (f0 - f1) * np.exp(-t / 0.02)
    x = np.sin(2 * np.pi * np.cumsum(f) / RATE) + 0.3 * lp(noise(seconds), 900)
    return hp(x * env(len(t), 0.001, decay), 60)


def paper(seconds, lo=1800, hi=8000, decay=0.012):
    """A paper or card edge snapping."""
    return bp(noise(seconds), lo, hi) * env(n_of(seconds), 0.0008, decay)


def ratio(n):
    """A take's small pitch offset, so the takes of one sound differ like repeated performances."""
    return (1.0, 0.97, 1.03, 0.985)[n % 4]


def from_peak(x, length, pre=0.004, fade_out=0.03):
    """A recorded layer from just before its loudest moment (for recordings whose main event comes late)."""
    return cut(x[max(0, int(np.argmax(np.abs(x))) - n_of(pre)):], length, fade_out)


def faded(x, part=0.25):
    """The last part of x faded out, so a layer cut mid-decay ends at silence."""
    y, k = x.copy(), max(1, int(len(x) * part))
    y[-k:] *= np.linspace(1, 0, k)
    return y


def norm(x):
    return x / (np.abs(x).max() or 1)


def even(x, db=-21):
    """x at an RMS level, for recorded layers whose files differ in shape as well as in level."""
    return x * 10 ** (db / 20) / (np.sqrt(np.mean(x ** 2)) or 1)


def smooth_noise(seconds, rate):
    """A slow random control signal of unit deviation, wandering about rate times a second."""
    w = lp(noise(seconds), rate)
    return w / (w.std() or 1)


# Struck materials as (mode ratios, mode decays in seconds): the modes of a small object knocked once.
GLASS = ((1, 2.32, 4.25, 6.63), (0.03, 0.02, 0.012, 0.008))
ICE = ((1, 1.71, 2.93), (0.012, 0.008, 0.005))
PLASTIC = ((1, 1.58, 2.37, 3.6), (0.05, 0.035, 0.02, 0.012))
WOOD = ((1, 2.14, 3.3), (0.018, 0.01, 0.006))
METAL = ((1, 2.76, 5.4, 8.93), (0.12, 0.07, 0.04, 0.025))
BUCKLE = ((1, 2.2, 3.7), (0.01, 0.006, 0.004))
CAN = ((1, 1.47, 2.09, 2.71), (0.02, 0.015, 0.01, 0.007))
RUBBER = ((1, 1.8), (0.008, 0.005))


def knock(f, material, seconds):
    """A small object struck once: its modes rung by a short click."""
    ratios, decays = material
    t = tt(seconds)
    y = sum(np.sin(2 * np.pi * f * r * t + RNG.uniform(0, 6.28)) * np.exp(-t / d) / (i + 1)
            for i, (r, d) in enumerate(zip(ratios, decays)) if f * r < 20000)
    return faded(y * np.minimum(t / 0.0004, 1) + 0.5 * hp(noise(seconds), 1000) * np.exp(-t / 0.0008))


def scatter(count, seconds, make, fall=0.0):
    """count events from make() at random times within seconds, each a little uneven and fall dB quieter per second."""
    return mixdown(*[(at, make(), RNG.uniform(-6, 0) - fall * at) for at in np.sort(RNG.uniform(0, seconds, count))])


def rattle(seconds, f, per_second=40):
    """Loose hard bits shaken together: buckles, a pencil case, keys."""
    return scatter(max(1, int(seconds * per_second)), seconds, lambda: knock(f * RNG.uniform(0.85, 1.2), BUCKLE, 0.04), 12)


def knuckles(count=3):
    """Knuckles cracked one after another: tiny dry pops with a bony knock under each."""
    parts, at = [], 0.0
    for _ in range(count):
        pop = bp(noise(0.03), 1200, 6000) * env(n_of(0.03), 0.0002, 0.002) + 0.5 * knock(RNG.uniform(550, 800), WOOD, 0.03)
        parts.append((at, pop, RNG.uniform(-3, 0)))
        at += RNG.uniform(0.032, 0.045)
    return mixdown(*parts)


def squeak(seconds, f0, f1, wobble=0.03):
    """A sneaker sole squeaking on smooth pavement: a stick-slip tone gliding from f0 to f1, rough at the edges."""
    t = tt(seconds)
    f = (f0 + (f1 - f0) * t / seconds) * (1 + wobble * smooth_noise(seconds, 30))
    phase = 2 * np.pi * np.cumsum(f) / RATE
    tone = bp(sum(np.sin(k * phase) / k for k in range(1, 7)), 700, 6000)
    rough = np.clip(0.7 + 0.3 * smooth_noise(seconds, 300), 0, None)
    return faded((tone * rough + 0.15 * bp(noise(seconds), 2000, 8000)) * env(len(t), 0.008, seconds / 2.5))


def scuff(seconds=0.09):
    """A sole dragged across grit."""
    return faded(bp(noise(seconds), 700, 4500) * env(n_of(seconds), 0.01, seconds / 2.5))


def hiss(seconds, lo, hi, attack=0.005, decay=0.3, flutter=0.0):
    """Gas rushing out of a narrow opening (a can, a nozzle), unsteady by flutter."""
    x = bp(noise(seconds), lo, hi) * env(n_of(seconds), attack, decay)
    return faded(x * np.clip(1 + flutter * smooth_noise(seconds, 40), 0, None) if flutter else x)


def bubbles(seconds, per_second, lo=300, hi=1200):
    """Bubbles bursting in something thick or fizzy: each a short sine whose pitch rises as it breaks."""
    def one():
        f, d = RNG.uniform(lo, hi), RNG.uniform(0.008, 0.025)
        t = tt(4 * d)
        return np.sin(2 * np.pi * np.cumsum(f * (1 + 0.25 * t / d)) / RATE) * np.exp(-t / d) * np.minimum(t / 0.001, 1)
    return scatter(max(1, int(per_second * seconds)), seconds, one)


def squelch(seconds, lo=200, hi=1200):
    """Something sticky squeezed: dark noise through a wandering resonance, the suction catching and letting go."""
    w = smooth_noise(seconds, 18)
    w = (w - w.min()) / (np.ptp(w) or 1)
    x = sweep(noise(seconds), lambda s: lo + (hi - lo) * w[min(n_of(s), len(w) - 1)], "bandpass", q=1.25)
    return faded(x * np.clip(0.5 + 0.4 * smooth_noise(seconds, 40), 0, None) * env(n_of(seconds), 0.01, seconds / 2.5))


def whoomp(seconds, peak=0.035, lo=180, hi=1500):
    """Fuel catching: air drawn in and lit, its band opening fast and closing slowly (a rush, not a boom)."""
    body = lp(noise(seconds), 450) * env(n_of(seconds), peak, seconds / 4)
    return hp(air(seconds, lo, hi, peak, seconds / 3) + 0.6 * body, 90)


def flint(r=1.0):
    """A lighter's wheel dragged over the flint: a dense rasp and the click of the metal hood."""
    rasp = faded(hp(crackle(0.025, 1500), 1500) * env(n_of(0.025), 0.001, 0.008))
    return mixdown((0, rasp, 0), (0, knock(2600 * r, METAL, 0.06), -9), (0.004, hiss(0.06, 3000, 9000, 0.004, 0.02), -14))


def spark(seconds=0.06):
    """A plug arcing: one sharp snap and a short fizz of crackle behind it."""
    t = tt(seconds)
    snap = hp(noise(seconds), 1500) * np.exp(-t / 0.0015)
    fizz = bp(crackle(seconds, 900), 1500, 9000) * np.exp(-t / (seconds / 3))
    return faded(snap + 0.6 * norm(fizz))


def hum(seconds, f=100, decay=0.5, sag=0.0):
    """Mains buzz from a damaged wire, fading and sagging in pitch by sag as it dies."""
    t = tt(seconds)
    phase = 2 * np.pi * np.cumsum(f * (1 - sag * (1 - np.exp(-t / decay)))) / RATE
    return faded(np.tanh(2 * sum(np.sin(k * phase) / k ** 0.8 for k in range(1, 16))) * env(len(t), 0.01, decay))


def whizz(seconds, hi=3000, lo=900, spin=0.0):
    """Something thrown going past: a band of air sliding down as it passes, loudest at the pass, spin flutters it."""
    t = tt(seconds)
    x = sweep(noise(seconds), lambda s: hi * (lo / hi) ** (s / seconds), "bandpass", q=1.4)
    x *= np.exp(-((t - 0.45 * seconds) / (0.2 * seconds)) ** 2)
    return x * (0.6 + 0.4 * np.sin(2 * np.pi * spin * t)) if spin else x


def finish_a(y, tail, release=0.04):
    """The shared finishing chain: high-pass, a gentle dip where impacts turn harsh, light saturation, the tier's tail."""
    y = peaking(hp(y, 45), 3800, -3.0, 1.0)
    y = y / (np.abs(y).max() or 1)
    y = np.tanh(1.3 * y) / np.tanh(1.3)
    y = gate(y, tail, release)[: n_of(tail + release)]
    return y * 0.89 / (np.abs(y).max() or 1)


def on_frame(y):
    """A hit or release plays on its frame: the lead-in before the sound first reaches half its peak is trimmed to 5 ms."""
    a = max(0, int(np.argmax(np.abs(y) > 0.5 * (np.max(np.abs(y)) or 1))) - n_of(0.005))
    y = y[a:].copy()
    y[: n_of(0.002)] *= np.linspace(0, 1, n_of(0.002))
    return y


# ---------------------------------------------------------------- music palette (M4 street funk breakbeat, 111 BPM, A dorian)
BPM = 111
BEAT = 60 / BPM


def partials(f, cap=40):
    return range(1, max(1, min(cap, int(17000 / f))) + 1)


def rhodes(f, seconds=1.6, vel=0.8):
    """A tine electric piano: two-operator FM with a bell-like tine strike."""
    t = tt(seconds)
    index = vel * (2.0 * np.exp(-t / 0.16) + 0.25)
    tone = np.sin(2 * np.pi * f * t + index * np.sin(2 * np.pi * f * t))
    tine = np.sin(2 * np.pi * f * 7.0 * t) * np.exp(-t / 0.012) * 0.3 * vel
    return np.tanh(1.3 * (0.8 * tone + tine)) * env(len(t), 0.002, 1.5 * (196 / f) ** 0.35) * vel


def pluck(f, seconds=0.45, bright=1.0, decay=0.25):
    t = tt(seconds)
    y = np.zeros(len(t))
    for gain, cents in ((1.0, 0), (0.55, 9)):
        ff = f * 2 ** (cents / 1200)
        for k in partials(ff, 30):
            y += gain * np.sin(2 * np.pi * k * ff * t + k) / k * np.exp(-t / decay * (1 + 0.4 * (k - 1) / bright))
    return y * np.minimum(t / 0.002, 1) * 0.6


def chord(fn, notes, strum=0.0, **kw):
    parts = [fn(hz(n), **kw) for n in notes]
    y = np.zeros(max(len(p) for p in parts) + n_of(strum * len(notes)))
    for i, p in enumerate(parts):
        y[n_of(strum * i):n_of(strum * i) + len(p)] += p
    return y / np.sqrt(len(notes))


def stab(notes, seconds=0.13):
    """A short muted chord stab: a clav-like pluck over a little Rhodes body, gated and darkened."""
    y = chord(lambda f, **k: pluck(f, 0.3, 1.1, 0.07) + 0.5 * rhodes(f, 0.3, 0.6), notes)
    return lp(gate(y, seconds, 0.02), 3200)


def bongo(f=420, seconds=0.18, slap=0.5):
    t = tt(seconds)
    ff = f * (1 + 0.25 * np.exp(-t / 0.008))
    skin = np.sin(2 * np.pi * np.cumsum(ff) / RATE) * np.exp(-t / 0.05)
    return np.tanh(1.2 * (skin + slap * bp(noise(seconds), 1500, 5000) * np.exp(-t / 0.006)))


def shaker(seconds=0.07):
    return bp(noise(seconds), 5000, 11000) * np.minimum(tt(seconds) / 0.012, 1) * np.exp(-tt(seconds) / 0.02)


def dry_kick():
    """Punchy and round, little sub: the body sits around 60-100 Hz with a short click."""
    t = tt(0.32)
    f = 58 + 95 * np.exp(-t / 0.025)
    x = np.sin(2 * np.pi * np.cumsum(f) / RATE) * np.exp(-t / 0.13) + 0.4 * hp(noise(0.32), 2500) * np.exp(-t / 0.0015)
    return hp(np.tanh(1.8 * x), 36)


def break_snare(decay=0.09):
    t = tt(0.25)
    crack = bp(noise(0.25), 1800, 7000) * np.exp(-t / decay) * 1.5
    body = np.sin(2 * np.pi * 210 * t) * np.exp(-t / 0.035) + 0.4 * np.sin(2 * np.pi * 340 * t) * np.exp(-t / 0.02)
    return np.tanh(1.5 * (crack + body))


def hat(open_=False, seconds=None):
    seconds = seconds or (0.35 if open_ else 0.09)
    t = tt(seconds)
    metal = sum(np.sign(np.sin(2 * np.pi * f * t + RNG.uniform(0, 6.28))) for f in (263, 400, 421, 474, 587, 845))
    return (bp(metal, 7000, 12000) * 0.5 + hp(noise(seconds), 8000) * 0.6) * env(len(t), 0.0005, 0.2 if open_ else 0.028)


def clipped_hat():
    return hat(seconds=0.05) * np.exp(-tt(0.05) / 0.012) * 1.6


def rim(seconds=0.08):
    t = tt(seconds)
    return np.sin(2 * np.pi * 1700 * t) * np.exp(-t / 0.007) + 0.6 * np.sin(2 * np.pi * 430 * t) * np.exp(-t / 0.018) \
        + 0.5 * hp(noise(seconds), 2500) * np.exp(-t / 0.002)


def crush(x, bits=12, hold=2):
    q = 2 ** (bits - 1)
    y = np.round(x * q) / q
    return np.repeat(y[::hold], hold)[: len(y)]


def funk_bass(f, seconds, slide_from=None, glide=0.05):
    """Warm and round: a sine and a soft saw under a quick envelope filter, so each note has a small 'pluck'."""
    t = tt(seconds + 0.03)
    ff = f + (slide_from - f) * np.exp(-t / glide) if slide_from else np.full(len(t), f)
    phase = 2 * np.pi * np.cumsum(ff) / RATE
    saw = sum(np.sin(k * phase) / k for k in range(1, 9))
    y = np.sin(phase) + 0.9 * sweep(saw, lambda s: 500 + 1800 * np.exp(-s / 0.06))
    return lp(np.tanh(1.3 * gate(y * env(len(t), 0.004, 0.6), seconds, 0.02)), 2200)


VOWELS = {"ah": (730, 1090, 2440), "eh": (530, 1840, 2480), "oh": (570, 840, 2410)}


def voice(f, seconds, start="ah", end=None):
    """A sung syllable: a saw through three formants, gliding from one vowel to another (the scratch source)."""
    t = tt(seconds)
    phase = 2 * np.pi * f * (1 + 0.01 * np.sin(2 * np.pi * 5.5 * t)) * t
    src = sum(np.sin(k * phase) / k for k in partials(f, 60))
    a, b = VOWELS[start], VOWELS[end or start]
    y = np.zeros(len(t))
    for i, gain in enumerate((1.0, 0.6, 0.3)):
        y += gain * sweep(src, lambda s, i=i: a[i] + (b[i] - a[i]) * min(1, s / seconds), "bandpass", q=1.12)
    return y * env(len(t), 0.01, seconds * 0.6)


def scratch(moves, f="A3"):
    """A record scratch: moves are (seconds, from, to) positions in the source in seconds, each eased."""
    src = voice(hz(f), 0.6, "ah")
    pos = np.concatenate([a + (b - a) * (1 - np.cos(np.pi * np.linspace(0, 1, n_of(d)))) / 2 for d, a, b in moves])
    speed = np.abs(np.gradient(pos)) * RATE
    return hp(np.interp(pos * RATE, np.arange(len(src)), src) * np.clip(speed, 0, 1.2), 150)


def riser(seconds, lo=300, hi=7000):
    t = tt(seconds)
    swish = sweep(noise(seconds), lambda s: lo * (hi / lo) ** (s / seconds), "bandpass", q=1.5)
    return (swish + np.sin(2 * np.pi * np.cumsum(220 * 4 ** (t / seconds)) / RATE) * 0.15) * (t / seconds) ** 2


def tape_stop(x, seconds=0.8):
    """The playback slowing to a halt over seconds."""
    n = n_of(seconds)
    pos = np.cumsum((1 - np.arange(n) / n) ** 1.6)
    return np.interp(pos[pos < len(x) - 1], np.arange(len(x)), x)


def seq(length, *parts):
    """(start seconds, samples, gain) parts on a canvas of length seconds."""
    y = np.zeros(n_of(length))
    for at, part, g in parts:
        s = n_of(at)
        if s < len(y):
            y[s:s + len(part)] += part[: len(y) - s] * g
    return y


def finish_m(y, fade=0.02):
    """Music-layer finish: high-pass, the silent tail dropped, peaks at the shared level."""
    y = hp(y, 40)
    loud = np.nonzero(np.abs(y) > 1e-4 * (np.abs(y).max() or 1) * 1e2)[0]
    y = y[: min(len(y), (loud[-1] if len(loud) else 0) + n_of(0.05))].copy()
    y[-n_of(fade):] *= np.linspace(1, 0, n_of(fade))
    return y * 0.89 / (np.abs(y).max() or 1)


# ================================================================ recipes
# Each recipe makes take n (0-based). SOUNDS maps the file stem to (recipe, takes); files are <stem>_<n + 1>.wav.

# ---- the basic combo and the water release (direction A, listening round 1)
def swing_light(n):  # a coat sleeve cutting the air: cloth swish over a short air rush peaking at the release frame (40 ms)
    return finish_a(mixdown((0.02, cloth(n, 0.16), 0), (0, air(0.26, 500, 2200, 0.04, 0.06), -2)), 0.26)


def swing_finisher(n):  # the whole arm and shoulder, lower and longer, a belt creak riding on it
    return finish_a(mixdown((0.02, pitch(cloth(n + 1, 0.24), 0.85), 0), (0, air(0.38, 280, 1300, 0.04, 0.1), -1),
                            (0.06, bp(have(RPG + "clothBelt", n, 0.15), 600, 4000), -10)), 0.38)


def hit_basic(n):  # a palm landing on a padded jacket: a muffled body thump, the contact slap, a cloth flap after it
    return finish_a(mixdown((0, lp(have(IMP + "impactSoft_medium_", n, 0.18), 2500), 0),
                            (0, lp(have(IMP + "impactPunch_medium_", n + 2, 0.12), 1800), -6),
                            (0, lp(have(IMP + "impactSoft_heavy_", n, 0.15), 400), -9),
                            (0.015, cloth(n + 2, 0.12), -13)), 0.3)


def skill_water(n):  # a hose valve wrenched open: the metal click and creak, then the jet and its spray
    return on_frame(finish_a(mixdown((0, have(RPG + "metalClick", 0, 0.08), -2), (0.005, have(RPG + "creak", n, 0.12), -8),
                                     (0.04, bp(have(FAB + "MagicCast_Liquid_Water_", n, 0.45, 0.2), 700, 8000), 0),
                                     (0.04, lp(have(FAB + "MagicBeam_Water1_", n, 0.45, 0.2), 1200), -3),
                                     (0.05, air(0.4, 1500, 6000, 0.03, 0.2), -8)), 0.5))


def wound_splat(n):  # the basic-attack blood under HitBasic: short and wet at the front, the drops let to fall away
    wet = bp(have(FAB + "MagicCast_Liquid_Gore_", n, 0.42, 0.25), 300, 5000)
    drops = bp(have(FAB + "MagicCast_Liquid_Gore_", n + 2, 0.3, 0.2), 900, 4500) * env(n_of(0.3), 0.01, 0.09)
    return finish_a(mixdown((0, wet * env(len(wet), 0.001, 0.12), 0), (0.05, drops, -9)), 0.4, 0.18)


# ---- interface and music layer, listening round 1
def ui_click(n):  # M1: a crushed drum-machine rim with a breath of vinyl crackle
    return finish_m(crush(rim() * 0.9, 12, 2) + crackle(0.08, 40) * 0.05, 0.005)


def ui_choose(n):  # a playing card flipped face up onto a table: the edge flick, the card turning, the slap down
    flick = paper(0.02, 2500, 9000, 0.004)
    turn = air(0.07, 1200, 5000, 0.03, 0.02) * 0.5
    slap = mixdown((0, paper(0.06, 1200, 7000, 0.009), 0), (0, cut(load(RPG + "bookFlip2.ogg"), 0.05, 0.03), -10),
                   (0, thud(420, 260, 0.06, 0.012), -12))
    return finish_a(mixdown((0, flick, -6), (0.008, turn, -10), (0.055, slap, 0)), 0.14, 0.03)


def level_up(n):  # M4: an electric-piano ninth rolled, a break snare, the bass sliding E to A, a bongo on the off-beat
    return finish_m(seq(1.5, (0, chord(rhodes, ["A3", "C4", "E4", "G4", "B4"], strum=0.016, seconds=1.4, vel=0.9), 1),
                        (0, break_snare(), 0.5), (0, funk_bass(hz("A2"), 0.45, slide_from=hz("E2")), 0.6), (BEAT / 2, bongo(460), 0.25)))


def match_victory(n):  # M4: a short rise, then everything opens: A major ninth, arpeggio, bass slide and the break together
    hit = 0.4
    arp = ("A4", "C#5", "E5", "G#5", "B5", "C#6", "E6") if n == 0 else ("E5", "A4", "C#5", "B5", "G#5", "E6", "C#6")
    return finish_m(seq(2.4, (0, riser(0.4, 500, 6000), 0.4), (hit, dry_kick(), 0.9), (hit + BEAT, break_snare(), 0.7),
                        (hit, hat(True, 0.5), 0.2), (hit, chord(rhodes, ["A3", "C#4", "E4", "G#4", "B4"], strum=0.01, seconds=1.8, vel=0.95), 0.8),
                        (hit, funk_bass(hz("A2"), 0.9, slide_from=hz("E2")), 0.7), (hit, stab(["E4", "A4", "C#5"], 0.2), 0.4),
                        *[(hit + 0.12 + 0.068 * i, pluck(hz(f), 0.3, 1.3, 0.1), 0.28) for i, f in enumerate(arp)]))


# ---- combat: skill releases (what the hand does, then the material)
def skill_self(n):  # squaring up: feet planted on the pavement, the jacket pulled tight across the back, knuckles cracked
    r = ratio(n)
    plant = mixdown((0, norm(lp(have(RPG + "footstep", n, 0.07), 3500)), 0), (0, thud(150 * r, 90, 0.16, 0.045), -5),
                    (0.004, norm(lp(have(IMP + "impactSoft_medium_", n + 1, 0.12), 1500)), -6))
    return on_frame(finish_a(mixdown((0, plant, 0), (0.035, pitch(even(cloth(n, 0.2)), 0.88 * r), -8),
                                     (0.07, bp(have(RPG + "clothBelt2", 0, 0.12), 900, 5000), -12), (0.2, norm(knuckles(3)), -5)), 0.42))


def skill_unit(n):  # lunging at a target: the sneaker pushing off with a squeak, the body's air, the sleeve snapping straight
    r = ratio(n)
    push = mixdown((0, lp(have(RPG + "footstep", n + 1, 0.1), 4000), 0), (0, thud(190 * r, 110, 0.08, 0.025), -6),
                   (0.006, squeak(0.07, 1500 * r, 1900 * r), -9))
    return on_frame(finish_a(mixdown((0, push, 0), (0.02, air(0.3, 400, 2400, 0.06, 0.07), -4),
                                     (0.05, pitch(cloth(n + 2, 0.12), 1.15 * r), -5), (0.09, paper(0.03, 900, 5000, 0.006), -11)), 0.28, 0.05))


def skill_flight(n):  # a piece of chalk flicked off the fingers: the wrist snap, the chalk leaving the hand, a short spinning whizz
    r = ratio(n)
    flick = mixdown((0, paper(0.02, 2000, 9000, 0.003), 0), (0, knock(1300 * r, WOOD, 0.03), -6), (0.003, pitch(cloth(n, 0.08), 1.3), -8))
    return on_frame(finish_a(mixdown((0, flick, 0), (0.012, whizz(0.24, 3200 * r, 1400 * r, spin=22), -5)), 0.26))


def skill_landing(n):  # a schoolbag lobbed overarm: the strap jerked tight, the buckles rattling, the arm hauling it up through the air
    r = ratio(n)
    heave = mixdown((0, bp(from_peak(have(RPG + "handleSmallLeather", n), 0.14), 300, 6000), 0), (0, thud(140 * r, 85, 0.14, 0.04), -4),
                    (0.01, rattle(0.18, 1600 * r), -10))
    return on_frame(finish_a(mixdown((0, heave, 0), (0.02, pitch(cloth(n + 1, 0.25), 0.8 * r), -5),
                                     (0.03, air(0.45, 250, 1400, 0.2, 0.12), -5)), 0.42, 0.06))


def skill_fire(n):  # a lighter flicked: the flint wheel, the flame catching with a soft whoomp, oil starting to sizzle
    r = ratio(n)
    fuel = bp(have(FAB + "MagicCast_FireBall1_", n, 0.5, 0.25), 150, 1600)
    return on_frame(finish_a(mixdown((0, flint(r), 0), (0.004, whoomp(0.5, 0.014, 180, 1500 * r), -5),
                                     (0.02, fuel * env(len(fuel), 0.02, 0.15), -9), (0.06, sizzle(0.45), -10)), 0.55, 0.08))


def skill_chill(n):  # a cola can cracked open: the tab's pop, the fizz rushing out, ice cubes knocking in a cup
    r = ratio(n)
    pop = mixdown((0, knock(2400 * r, CAN, 0.06), 0), (0, paper(0.015, 1500, 9000, 0.002), -2), (0, thud(520 * r, 300, 0.05, 0.01), -8))
    fizz = mixdown((0, hiss(0.5, 3000, 11000, 0.004, 0.18, flutter=0.6), 0), (0, bubbles(0.45, 60, 1800, 4500), -8))
    ice = scatter(3, 0.16, lambda: mixdown((0, knock(RNG.uniform(1800, 3000), ICE, 0.05), 0), (0, lp(knock(RNG.uniform(500, 800), WOOD, 0.03), 2000), -10)))
    return on_frame(finish_a(mixdown((0, pop, 0), (0.008, fizz, -7), (0.17, ice, -6)), 0.55, 0.08))


def skill_rot(n):  # a takeout box squeezed: the foam lid creaking and giving, a sticky squelch, bubbles popping in the sauce
    r = ratio(n)
    give = mixdown((0, bp(pitch(from_peak(have(RPG + "creak", n), 0.12), 1.6 * r), 800, 6000), -2),
                   (0, paper(0.02, 700, 4000, 0.005), 0), (0, thud(260 * r, 160, 0.06, 0.015), -5))
    goo = lp(have(SCI + "slime", n, 0.4, 0.15), 2500)
    return on_frame(finish_a(mixdown((0, give, 0), (0.02, squelch(0.35), -4), (0.03, goo, -9),
                                     (0.1, bubbles(0.3, 25, 250, 800), -9)), 0.45, 0.06))


# ---- combat: skill hits (the delivery landing on a body)
def hit_unit(n):  # an elbow driven into the ribs: a hard bony knock on top of a short body thump
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, lp(from_peak(have(IMP + "impactPunch_heavy_", n), 0.2, 0.006), 2800), 0),
                                     (0, pitch(bp(have(IMP + "impactWood_heavy_", n, 0.1), 300, 3500), 1.25 * r), -5),
                                     (0, thud(230 * r, 120, 0.14, 0.035), -7), (0.012, cloth(n, 0.08), -15)), 0.24))


def hit_flight(n):  # a thrown slipper smacking a body: the flat rubber slap, then the slipper bouncing off onto the ground
    r = ratio(n)
    slap = mixdown((0, paper(0.06, 700, 6000, 0.008), 0), (0, lp(from_peak(have(IMP + "impactPunch_medium_", n), 0.12, 0.006), 3000), -3),
                   (0, thud(300 * r, 170, 0.06, 0.015), -8))
    bounce = lambda: paper(0.03, 400, 3000, 0.005) + 0.5 * knock(620 * r * RNG.uniform(0.95, 1.05), RUBBER, 0.03)
    return on_frame(finish_a(mixdown((0, slap, 0), (0.17 + 0.02 * n, bounce(), -12), (0.26 + 0.02 * n, bounce(), -19)), 0.36))


def hit_landing(n):  # a heavy schoolbag landing on someone: a deep padded thump, the books shifting, the pencil case rattling
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, lp(have(IMP + "impactSoft_heavy_", n, 0.3), 1800), 0),
                                     (0, lp(from_peak(have(IMP + "impactPunch_heavy_", n + 1), 0.2, 0.006), 2000), -4),
                                     (0.004, bp(from_peak(have(RPG + "dropLeather", 0), 0.2), 300, 5000), -8),
                                     (0.03, bp(have(RPG + "bookFlip", n, 0.12), 600, 6000), -14), (0.03, rattle(0.22, 2200 * r), -9)), 0.42))


def hit_heavy(n):  # a full shoulder charge: the body slammed, the coat crushed, the feet scuffing back to keep balance
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, lp(from_peak(have(IMP + "impactPunch_heavy_", n + 2), 0.35, 0.006), 2200), 0),
                                     (0, lp(have(IMP + "impactSoft_heavy_", n + 1, 0.45), 900), -2), (0, thud(150 * r, 72, 0.4, 0.11), -4),
                                     (0.01, pitch(cloth(n + 1, 0.2), 0.8), -10), (0.2, lp(have(RPG + "footstep", n, 0.12), 2500), -10),
                                     (0.21, scuff(0.12), -15), (0.34, lp(have(RPG + "footstep", n + 1, 0.1), 2200), -14)), 0.6, 0.08))


# ---- own feedback (2D, the player's own body)
def self_dash(n):  # the player's dash: a sneaker squeaking on the push, the body's air rush, the jacket flapping
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, lp(have(RPG + "footstep", n, 0.08), 4000), -3), (0, squeak(0.09, 1700 * r, 2300 * r), -5),
                                     (0.01, air(0.3, 350, 2600, 0.06, 0.08), -1), (0.04, pitch(cloth(n, 0.16), 1.1 * r), -5)), 0.26, 0.05))


def self_parry(n):  # a forearm thrown up to catch a blow: a firm leather-on-bone smack, over at once
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, hp(from_peak(have(IMP + "impactPunch_medium_", n), 0.12, 0.006), 150), 0),
                                     (0, pitch(lp(have(IMP + "impactPlank_medium_", n, 0.08), 3000), 1.2 * r), -5),
                                     (0, paper(0.04, 900, 6000, 0.006), -6), (0, knock(520 * r, WOOD, 0.05), -8)), 0.16, 0.03))


def self_dealt_impact(n):  # the meat of the player's own landed hit: a short low-mid punch into a body
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, lp(from_peak(have(IMP + "impactPunch_heavy_", n + 1), 0.13, 0.006), 1600), 0),
                                     (0, lp(have(IMP + "impactSoft_medium_", n + 2, 0.12), 1200), -3),
                                     (0, thud(200 * r, 105, 0.12, 0.03), -5)), 0.12, 0.025))


def self_dealt_accent(n):  # the crisp contact of the player's own landed hit: knuckles snapping on a jacket
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, paper(0.05, 1500, 8000, 0.005), 0), (0, hp(from_peak(have(IMP + "impactPunch_medium_", n + 1), 0.06, 0.006), 1200), -3),
                                     (0, knock(1800 * r, WOOD, 0.03), -9)), 0.06, 0.015))


def self_dealt_crit(n):  # a crit on top of the player's hit: a crunchy crack like a knuckle on cartilage, one bongo slap answering
    r = ratio(n)
    grit = bp(crackle(0.04, 1200), 1500, 8000) * env(n_of(0.04), 0.0005, 0.01)
    crack = mixdown((0, bp(have(IMP + "impactMining_", n, 0.12), 400, 7000), 0), (0, norm(grit), -6),
                    (0, pitch(hp(have(IMP + "impactWood_heavy_", n, 0.08), 400), 1.3 * r), -4))
    return on_frame(finish_a(mixdown((0, crack, 0), (0.03, faded(bongo(470 * r, 0.12, 0.9)), -14)), 0.2, 0.04))


def self_hit(n):  # the player's own body taking a blow, heard from inside: a muffled thump, ribs and coat both dulled
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, lp(have(IMP + "impactSoft_heavy_", n, 0.3), 600), 0),
                                     (0, lp(from_peak(have(IMP + "impactPunch_heavy_", n + 1), 0.2, 0.006), 900), -3),
                                     (0, thud(125 * r, 78, 0.28, 0.08), -3), (0.01, lp(cloth(n, 0.1), 1500), -14)), 0.3, 0.05))


def self_shield_hit(n):  # a blow caught on a plastic riot shield: the hollow knock of the board, the fist behind it dulled
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, knock(290 * r, PLASTIC, 0.3), 0), (0, knock(610 * r, PLASTIC, 0.2), -6),
                                     (0, lp(from_peak(have(IMP + "impactPunch_medium_", n), 0.12, 0.006), 1500), -6),
                                     (0, bp(have(IMP + "impactPlank_medium_", n, 0.15), 300, 3000), -8)), 0.26))


def self_shield_break(n):  # a pane of glass shattering: the sharp crack, the sheet bursting, a shower of shards tinkling down
    r = ratio(n)
    crack = hp(noise(0.03), 2500) * env(n_of(0.03), 0.0003, 0.004)
    burst = bp(noise(0.35), 1800, 11000) * env(n_of(0.35), 0.001, 0.07)
    shards = scatter(26, 0.75, lambda: knock(RNG.uniform(2600, 6200) * r, GLASS, 0.06), 9)
    tinkle = scatter(14, 0.5, lambda: knock(RNG.uniform(3500, 7500) * r, GLASS, 0.04), 18)
    return on_frame(finish_a(mixdown((0, have(IMP + "impactGlass_heavy_", n, 0.6), 0), (0, norm(crack), -3),
                                     (0.002, burst, -8), (0.02, knock(1400 * r, GLASS, 0.12), -9),
                                     (0.05, shards, -9), (0.3, tinkle, -15)), 1.0, 0.12))


def self_respawn(n):  # M4: the bass sliding up into the groove, two Rhodes notes answering, a shaker carrying it in
    vel = (0.75, 0.7)[n]
    return finish_m(seq(1.5, (0, funk_bass(hz("A2"), 0.5, slide_from=hz("E2"), glide=0.12), 0.7),
                        (BEAT / 2, rhodes(hz("E4"), 0.8, vel), 0.5), (BEAT, rhodes(hz("A4"), 1.0, vel + 0.05), 0.55),
                        *[(BEAT / 4 * i, shaker(), 0.25 - 0.03 * i) for i in range(6)]))


def self_pickup(n):  # picking up a recovery orb: a soft pop like a cap coming off, one Rhodes note
    t = tt(0.05)
    pop = thud(700 * ratio(n), 380, 0.05, 0.01) + 0.4 * bp(noise(0.05), 800, 3000) * np.exp(-t / 0.003)
    return finish_m(seq(0.7, (0, pop, 0.8), (0.02, rhodes(hz("E5"), 0.6, 0.6), 0.6)))


# ---- match flow and public cues
def capture_opened(n):  # M4: an arena opening: a record scratched forward and back, a stab and the bass answering on the off-beat
    moves = ([(0.07, 0.1, 0.22), (0.06, 0.22, 0.12)], [(0.06, 0.11, 0.24), (0.07, 0.24, 0.12)])[n]
    hit = BEAT / 2
    return finish_m(seq(1.0, (0, scratch(moves), 0.8), (hit, stab(["A3", "C4", "E4", "G4"], 0.14), 0.7),
                        (hit, funk_bass(hz("A2"), 0.25), 0.6), (hit, dry_kick(), 0.5), (hit, clipped_hat(), 0.3)))


def capture_started(n):  # a spray-paint can shaken, the mixing ball clacking, then the first hiss on the wall
    r = ratio(n)
    clack = lambda: knock(1800 * r * RNG.uniform(0.96, 1.04), ((1, 2.4, 3.9), (0.015, 0.01, 0.006)), 0.05) \
        + 0.3 * lp(noise(0.05), 1500) * env(n_of(0.05), 0.001, 0.01)
    shake = mixdown(*[(0.085 * i + RNG.uniform(0, 0.008), clack(), -1.5 * (i % 2)) for i in range(5)])
    return finish_a(mixdown((0, shake, 0), (0.02, cloth(n, 0.4), -14), (0.47, hiss(0.6, 2500, 12000, 0.01, 1.0, 0.2), -3),
                            (0.47, paper(0.01, 2000, 9000, 0.002), -10)), 0.92, 0.1)


def capture_contested(n):  # two spray cans hissing against each other, one low funk_bass note holding the tension
    r = ratio(n)
    t = tt(1.0)
    pull = 0.5 + 0.5 * np.sin(2 * np.pi * 3.2 * t)
    cans = hiss(1.0, 2500, 11000, 0.01, 1.0, 0.3) * pull + hiss(1.0, 1800, 7000, 0.01, 1.0, 0.3) * (1 - pull)
    bass = funk_bass(hz("E2") * r, 0.7, slide_from=hz("F2") * r, glide=0.08)
    return finish_a(mixdown((0, faded(bass, 0.3), 0), (0, cans, -6), (0, knock(1800 * r, ((1, 2.4, 3.9), (0.015, 0.01, 0.006)), 0.05), -12)), 1.0, 0.12)


def groove_bar(beats=4):
    """The M4 groove for beats: break kick and snare, clipped hats, the Am7 / G bass line and two muted stabs."""
    b = BEAT
    bass = [(0, "A2", 0.3), (0.75, "C3", 0.15), (1.5, "A2", 0.3), (2, "G2", 0.45), (2.75, "B2", 0.15), (3.5, "G2", 0.3)]
    return seq(beats * b, (0, dry_kick(), 0.9), (b, break_snare(), 0.7), (1.5 * b, dry_kick(), 0.6), (2 * b, dry_kick(), 0.8),
               (3 * b, break_snare(), 0.7), *[(i * b / 2, clipped_hat(), 0.25) for i in range(2 * beats)],
               *[(at * b, funk_bass(hz(f), d), 0.7) for at, f, d in bass],
               (0.5 * b, stab(["G3", "C4", "E4"], 0.12), 0.45), (2.5 * b, stab(["F#3", "B3", "D4"], 0.12), 0.45))


def match_defeat(n):  # M4: half a bar of the groove, then the tape grinding to a stop on the held chord
    hold = seq(1.0, (0, dry_kick(), 0.8), (0, funk_bass(hz("A2"), 0.8), 0.8), (0, stab(["G3", "C4", "E4"], 0.6), 0.6))
    return finish_m(np.concatenate([groove_bar(2), hp(tape_stop(hold, (1.0, 0.85)[n]), 70)]), 0.05)


def match_ended_no_winner(n):  # M4: a bar of bass and hand drums only, left hanging on an unresolved quartal stab
    b = BEAT
    bass = [(0, "A2", 0.3), (0.75, "C3", 0.15), (1.5, "G2", 0.3), (2.5, "E2", 0.2), (3, "D2", 0.35)]
    return finish_m(seq(2.2, *[(at * b, funk_bass(hz(f), d), 0.7) for at, f, d in bass],
                        *[(at * b, bongo(f, 0.18, 0.5), g) for at, f, g in ((0.5, 460, 0.3), (1.25, 420, 0.25), (1.5, 460, 0.3), (2.5, 460, 0.3),
                                                                 (2.75 if n else 1.75, 420, 0.18))],
                        *[(at * b, bongo(230, 0.25, 0.3), 0.35) for at in (0, 1, 2)],
                        *[(i * b / 2, shaker(), 0.2 + 0.05 * (i % 2)) for i in range(6)],
                        (3 * b, stab(["D4", "G4", "C5"], 0.2), 0.7)))


def objective_announced(n):  # M4: a heads-up: one bass note, then two muted stabs climbing to a question
    return finish_m(seq(1.0, (0, funk_bass(hz("A2"), 0.22, slide_from=hz("G2") if n else None), 0.8),
                        (BEAT / 2, stab(["C4", "E4", "G4"], 0.1), 0.6), (BEAT / 2, clipped_hat(), 0.25),
                        (BEAT, stab(["D4", "F#4", "B4"], 0.13), 0.65), (BEAT, clipped_hat(), 0.25)))


def ui_net_back(n):  # M4: a player back on the line: two muted stabs rising
    return finish_m(seq(0.3, (0, stab(["A3", "C4", "E4"], 0.07), 0.7), (0.11, stab(["C4", "E4", "G4"], 0.08), 0.8)), 0.01)


# ---- effect moments
def death_splat(n):  # another player going down: a heavy wet burst, spatter falling, the body hitting the ground under it
    r = ratio(n)
    wet = bp(have(FAB + "MagicCast_Liquid_Gore_", n + 3, 0.55, 0.25), 200, 5000)
    drops = bp(have(FAB + "MagicCast_Liquid_Gore_", n + 1, 0.4, 0.2), 900, 4500) * env(n_of(0.4), 0.01, 0.12)
    return on_frame(finish_a(mixdown((0, wet * env(len(wet), 0.001, 0.16), 0), (0, lp(have(IMP + "impactSoft_heavy_", n, 0.3), 700), -3),
                                     (0.08, drops, -9), (0.2, lp(have(IMP + "impactSoft_heavy_", n + 1, 0.35), 1500), -4),
                                     (0.2, cloth(n, 0.2), -11), (0.2, thud(120 * r, 72, 0.3, 0.08), -7)), 0.75, 0.12))


def cleanse(n):  # a spray bottle spritzed twice, then a towel wiped quickly across
    r = ratio(n)
    spritz = lambda: mixdown((0, knock(2600 * r, PLASTIC, 0.04), -8), (0.006, hiss(0.11, 2500, 10000, 0.004, 0.04), 0))
    return finish_a(mixdown((0, spritz(), 0), (0.13, spritz(), -2), (0.3, air(0.22, 900, 4000, 0.08, 0.06), -5),
                            (0.3, cloth(n, 0.2), -4)), 0.48, 0.04)


def crit_taken(n):  # a crit landing on a body: a hard flat slap with a crunch in it, the coat flapping
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, paper(0.07, 600, 7000, 0.01), 0), (0, lp(from_peak(have(IMP + "impactPunch_heavy_", n), 0.25, 0.006), 2500), -1),
                                     (0, bp(have(IMP + "impactMining_", n + 1, 0.12), 500, 6000), -5),
                                     (0, thud(170 * r, 90, 0.2, 0.06), -6), (0.02, cloth(n + 2, 0.12), -12)), 0.32))


def swap_arrive(n):  # a body suddenly planted somewhere else: both soles skidding to a stop, the coat settling
    r = ratio(n)
    return on_frame(finish_a(mixdown((0, lp(have(RPG + "footstep", n, 0.1), 3500), 0), (0, thud(170 * r, 100, 0.1, 0.03), -6),
                                     (0.01, squeak(0.16, 1900 * r, 1300 * r), -7), (0.01, scuff(0.16), -8),
                                     (0.05, cloth(n + 1, 0.2), -6)), 0.36))


def tape_catch(n):  # running into packing tape stretched across the way: the body hits it, it stretches creaking, then snaps
    r = ratio(n)
    stretch = mixdown((0, bp(pitch(from_peak(have(RPG + "creak", n + 1), 0.17), 1.4 * r), 700, 6000), 0),
                      (0, squeak(0.16, 900 * r, 1300 * r, 0.06), -8), (0, faded(bp(crackle(0.16, 600), 1500, 8000)), -12))
    snap = mixdown((0, paper(0.03, 1000, 9000, 0.004), 0), (0, knock(800 * r, RUBBER, 0.04), -6))
    return on_frame(finish_a(mixdown((0, lp(cloth(n, 0.1), 3000), -4), (0, thud(200 * r, 120, 0.08, 0.02), -6), (0.02, stretch, -2),
                                     (0.17, snap, 0), (0.18, air(0.12, 600, 3000, 0.01, 0.03), -10)), 0.36))


def field_bite(n):  # an electric field biting someone: one light spark snap, gone at once
    return on_frame(finish_a(mixdown((0, norm(spark(0.07)), 0), (0.02 + 0.006 * n, norm(spark(0.04)), -9 - n)), 0.11, 0.02))


def buff_on(n):  # squaring up: the jacket yanked tight at the collar, then the knuckles cracked
    r = ratio(n)
    return finish_a(mixdown((0, pitch(even(cloth(n + 1, 0.18)), 0.9 * r), -3), (0.02, bp(have(RPG + "clothBelt2", 0, 0.12), 900, 5000), -10),
                            (0.17, norm(knuckles(3)), -1)), 0.4)


def debuff_on(n):  # going slack: air sighing out of something deflating, the coat drooping, the bass sagging a step
    r = ratio(n)
    sigh = sweep(noise(0.5), lambda s: 1800 * r * 0.25 ** (s / 0.5), "bandpass", q=1.5) * env(n_of(0.5), 0.03, 0.2)
    sag = faded(lp(funk_bass(hz("C3"), 0.4, slide_from=hz("E3"), glide=0.12), 900), 0.3)
    return finish_a(mixdown((0, sigh, -2), (0.02, lp(pitch(cloth(n, 0.25), 0.75), 2500), -4), (0.05, sag, -5)), 0.46, 0.06)


def lockout_on(n):  # cuffed: a handcuff's ratchet clicking shut, the leather strap pulled through
    r = ratio(n)
    teeth = mixdown(*[(0.022 * i + RNG.uniform(0, 0.003), knock(3400 * r * RNG.uniform(0.97, 1.03), BUCKLE, 0.05), -2 * i) for i in range(5)])
    return on_frame(finish_a(mixdown((0, have(RPG + "metalClick", 0, 0.12), 0), (0, knock(1900 * r, METAL, 0.2), -10), (0.03, teeth, -4),
                                     (0.14, bp(from_peak(have(RPG + "handleSmallLeather", n), 0.18), 400, 6000), -6)), 0.45))


def taunt_on(n):  # M4: taunted: two mocking muted stabs, the second a minor third lower
    return finish_m(seq(0.7, (0, stab(["E4", "A4", "C5"], 0.1), 0.7), (0, rim(), 0.2),
                        (BEAT / 2 + 0.012 * n, stab(["C#4", "F#4", "A4"], 0.14), 0.7), (BEAT / 2 + 0.012 * n, bongo(380, 0.16, 0.6), 0.25)))


def shard_burst(n):  # a glass bottle bursting: the crack and pop of the bottle, then the shards skittering over the pavement
    r = ratio(n)
    shards = scatter(16, 0.45, lambda: knock(RNG.uniform(2800, 8000), GLASS, 0.12), 10)
    return on_frame(finish_a(mixdown((0, pitch(have(IMP + "impactGlass_heavy_", n, 0.35), r), 0), (0, have(IMP + "impactGlass_light_", n, 0.2), -3),
                                     (0, thud(420 * r, 250, 0.05, 0.012), -8), (0.03, shards, -6)), 0.6, 0.08))


def area_ignite(n):  # a patch of lighter fluid catching: one big soft whoomp running along the ground, then crackle and sizzle
    r = ratio(n)
    fuel = bp(have(FAB + "MagicImpact_Fire_", n, 0.8, 0.3), 150, 2500)
    return finish_a(mixdown((0, whoomp(0.8, 0.05, 160, 1300 * r), 0), (0.01, fuel * env(len(fuel), 0.01, 0.3), -7),
                            (0.1, crackle(0.8, 14), -9), (0.12, sizzle(0.7), -13)), 0.95, 0.12)


def bag_land(n):  # a full schoolbag flopping onto pavement: the canvas slapping flat, the books inside landing a beat later
    r = ratio(n)
    flop = lp(bp(noise(0.12), 250, 2600) * env(n_of(0.12), 0.002, 0.035), 3000)
    return on_frame(finish_a(mixdown((0, bp(from_peak(have(RPG + "dropLeather", 0), 0.3), 120, 4000), 0),
                                     (0, thud(120 * r, 70, 0.22, 0.06), -3), (0.004, norm(flop), -7),
                                     (0.045 + 0.01 * n, thud(95 * r, 60, 0.15, 0.04), -8),
                                     (0.05, lp(cloth(n, 0.18), 2500), -16)), 0.4))


def drop_land(n):  # a thrown chalk stick or slipper landing on pavement: the first knock, two smaller bounces, a skid
    r = ratio(n)
    hit = lambda: mixdown((0, pitch(have(IMP + "impactGeneric_light_", 0, 0.1), 1.3 * r), 0), (0, knock(900 * r * RNG.uniform(0.95, 1.05), WOOD, 0.05), -4))
    t1, t2 = RNG.uniform(0.11, 0.15), RNG.uniform(0.2, 0.26)
    return on_frame(finish_a(mixdown((0, hit(), 0), (0, pitch(have(IMP + "impactPlank_medium_", n, 0.2), 1.6 * r), -5), (t1, hit(), -8),
                                     (t2, hit(), -14), (t2 + 0.03, scuff(0.08), -16)), 0.45))


def flyer_armed(n):  # a stack of flyers slapped down on the ground: the flat paper slap, the top sheets fluttering loose
    r = ratio(n)
    t = tt(0.4)
    flutter = bp(noise(0.4), 2000, 8000) * (0.5 + 0.5 * np.sin(2 * np.pi * RNG.uniform(17, 23) * t)) ** 2 * env(len(t), 0.02, 0.12)
    slap = mixdown((0, paper(0.07, 600, 7000, 0.012), 0), (0, thud(330 * r, 200, 0.07, 0.018), -6))
    return on_frame(finish_a(mixdown((0, slap, 0), (0.04, flutter, -9), (0.06, bp(have(RPG + "bookFlip", n, 0.3), 1000, 9000), -10)), 0.5))


def flight_pass(n):  # a thrown slipper whizzing past the ear, tumbling as it goes
    r = ratio(n)
    return finish_a(whizz(0.38, 3400 * r, 800 * r, spin=RNG.uniform(14, 20)) + 0.3 * whizz(0.38, 1500 * r, 400 * r), 0.38, 0.03)


def prop_blast(n):  # a parked car wrecked: panels crumpling, the windscreen giving, a dull low-mid boom, bits raining down
    r = ratio(n)
    boom = hp(lp(noise(1.0), 300), 70) * env(n_of(1.0), 0.004, 0.18)
    crunch = mixdown((0, pitch(have(IMP + "impactPlate_heavy_", n, 0.5), 0.6 * r), 0), (0.01, pitch(have(IMP + "impactMetal_light_", n, 0.45), 0.55), -3),
                     (0.02, bp(have(SCI + "explosionCrunch_", n, 0.9, 0.4), 200, 6000), -5))
    glass = mixdown((0.03, have(IMP + "impactGlass_heavy_", n, 0.4), 0), (0.08, scatter(12, 0.6, lambda: knock(RNG.uniform(2500, 7000), GLASS, 0.1), 6), -6))
    debris = scatter(8, 0.6, lambda: knock(RNG.uniform(400, 1400), BUCKLE, 0.05), 8)
    return on_frame(finish_a(mixdown((0, crunch, 0), (0, norm(boom), -3), (0, thud(110 * r, 62, 0.8, 0.22), -5),
                                     (0, glass, -6), (0.25, debris, -12)), 1.1, 0.1))


def prop_sparks(n):  # the wrecked car's wiring shorting: a mains buzz sagging away, sparse snaps and crackle over it
    r = ratio(n)
    return finish_a(mixdown((0, spark(0.08), 0), (0, hum(1.2, 100 * r, 0.5, 0.06), -14), (0.04, scatter(6, 1.0, lambda: spark(0.05), 4), -4),
                            (0, bp(crackle(1.2, 14), 1500, 8000), -10)), 1.15, 0.1)


def hydrant_burst(n):  # a hydrant cap blown off: the iron clank, then the jet roaring out and spattering the street
    r = ratio(n)
    cap = mixdown((0, pitch(have(IMP + "impactMetal_light_", n + 1, 0.3), 0.7 * r), 0), (0, thud(200 * r, 120, 0.1, 0.03), -6),
                  (0.005, have(RPG + "metalClick", 0, 0.06), -10))
    roar = bp(noise(1.2), 300, 3000) * env(n_of(1.2), 0.03, 0.8) * np.clip(1 + 0.25 * smooth_noise(1.2, 12), 0, None)
    return finish_a(mixdown((0, cap, 0), (0.02, bp(have(FAB + "MagicBeam_Water1_", n, 1.2, 0.3), 400, 7000), -2), (0.02, roar, -6),
                            (0.1, bp(have(FAB + "MagicCast_Liquid_Water_", n + 1, 1.0, 0.3), 800, 7000), -8)), 1.15, 0.1)


def prop_break(n):  # a wooden crate kicked to pieces: the boards cracking, a splintering tear, slats clattering down
    r = ratio(n)
    grit = bp(crackle(0.12, 1500), 1200, 7000) * env(n_of(0.12), 0.002, 0.03)
    slats = scatter(7, 0.4, lambda: knock(RNG.uniform(280, 700), WOOD, 0.08), 10)
    return on_frame(finish_a(mixdown((0, pitch(have(IMP + "impactWood_heavy_", n, 0.3), r), 0), (0, have(IMP + "impactPlank_medium_", n, 0.4), -3),
                                     (0.006, norm(grit), -5), (0.07, slats, -7)), 0.6, 0.08))


def footstep(n):  # a sneaker step on pavement: the rubber heel, a faint grit, nothing more
    return finish_a(mixdown((0, pitch(lp(have(RPG + "footstep", n, 0.1), 3500), ratio(n)), 0), (0, thud(170, 110, 0.06, 0.018), -9),
                            (0.01, scuff(0.05), -18)), 0.1, 0.02)


# ---- rune pickups: what the rune does, said by the M4 groove over one physical layer (one take each)
def rune_speed(n):  # speed: a sneaker squeak kicking off, the air rushing up, a hat roll and the bass jumping a fifth
    return finish_m(seq(0.8, (0, squeak(0.09, 1800, 2600), 0.35), (0, riser(0.22, 600, 9000), 0.45),
                        *[(0.02 + 0.033 * i, clipped_hat(), 0.3 + 0.05 * i) for i in range(6)],
                        (0, funk_bass(hz("A2"), 0.12), 0.55), (0.12, funk_bass(hz("E3"), 0.3, slide_from=hz("A2"), glide=0.03), 0.6),
                        (0.22, rhodes(hz("E5"), 0.5, 0.7), 0.4)))


def rune_arcane(n):  # arcane (shorter cooldowns): a Rhodes ninth rolled fast up the keys, the top note left ringing over a shaker
    notes = ["A3", "E4", "G4", "B4", "E5"]
    return finish_m(seq(1.1, *[(0.04 * i, rhodes(hz(x), 0.9 - 0.1 * i, 0.6 + 0.05 * i), 0.45) for i, x in enumerate(notes)],
                        (0.2, rhodes(hz("B5"), 0.9, 0.5), 0.3), *[(0.055 * i, shaker(), 0.15) for i in range(6)]))


def rune_stealth(n):  # stealth: a long hush falling away, one muted stab sinking a semitone under it, then nothing
    hush = sweep(noise(0.6), lambda s: 6000 * 0.15 ** (s / 0.6), "bandpass", q=1.2) * env(n_of(0.6), 0.03, 0.25)
    return finish_m(seq(0.9, (0, hush, 0.6), (0.03, stab(["E4", "G4", "B4"], 0.12), 0.45),
                        (0.03 + BEAT / 2, stab(["D#4", "F#4", "A#4"], 0.16), 0.3)))


def rune_shield(n):  # shield: a riot shield strapped on, its hollow plastic knock and the strap ripped tight, a low bass note holding
    rip = bp(crackle(0.22, 600), 1500, 8000) * env(n_of(0.22), 0.01, 0.1)
    return finish_m(seq(0.9, (0, knock(300, PLASTIC, 0.25), 0.7), (0, thud(180, 110, 0.15, 0.05), 0.4), (0.08, norm(rip), 0.35),
                        (0, funk_bass(hz("A1"), 0.5), 0.55), (0.18, rhodes(hz("A4"), 0.6, 0.6), 0.35)))


def rune_damage(n):  # damage: knuckles cracked, then a dry kick, a crushed octave stab and the bass slamming up an octave
    return finish_m(seq(0.8, (0, knuckles(3), 0.5), (0.12, dry_kick(), 0.8), (0.12, crush(stab(["A3", "E4", "A4"], 0.18), 6, 3), 0.55),
                        (0.12, funk_bass(hz("A2"), 0.3, slide_from=hz("A1"), glide=0.02), 0.6), (0.12, break_snare(0.07), 0.35)))


# ---- moments that had only lab candidates
def ui_recipe(n):  # M4: a recipe coming together in the workshop: four Rhodes notes climbing to the octave, a rim closing it
    notes = ["A4", "C#5", "E5", "A5"]
    return finish_m(seq(0.9, *[(0.06 * i, rhodes(hz(x), 0.6, 0.6 + 0.05 * i), 0.45) for i, x in enumerate(notes)], (0.18, rim(), 0.25)))


def daily_reveal(n):  # M4: today's modifiers revealed: a record pulled back, two brass-bright stabs and the bass answering
    top = (["E4", "A4", "C#5"], ["F#4", "A4", "D5"])[n]
    return finish_m(seq(1.3, (0, scratch([(0.12, 0.2, 0.05), (0.1, 0.05, 0.25)]), 0.35),
                        (0.24, stab(["A3", "C#4", "E4"], 0.16), 0.6), (0.24 + BEAT / 2, stab(top, 0.3), 0.65),
                        (0.24 + BEAT / 2, funk_bass(hz("A2"), 0.4, slide_from=hz("E2"), glide=0.04), 0.6), (0.24, rim(), 0.25)))


def boss_tell(n):  # the boss winding up: a leather office chair creaking as he leans in, then his palm slapping the desk
    r = ratio(n)
    creak = squeak(0.32, 260 * r, 190 * r, 0.06)
    slap = mixdown((0, thud(150 * r, 85, 0.25, 0.07), 0), (0, knock(420 * r, WOOD, 0.15), -6),
                   (0, bp(noise(0.05), 900, 5000) * env(n_of(0.05), 0.0005, 0.008), -8))
    return finish_a(mixdown((0, lp(creak, 2500), -4), (0.34, slap, 0)), 0.75)  # the creak is the warning: no on_frame trim


def milestone_pick_stack(n):  # one more hand in the carrier's pocket: coins jingling and a zip pulled a notch, higher each take
    r = (1.0, 1.12, 1.25)[n]
    coins = scatter(5, 0.12, lambda: knock(RNG.uniform(2800, 4200) * r, METAL, 0.06), 10)
    teeth = mixdown(*[(0.012 * i, knock(3000 * r, BUCKLE, 0.02), -3 * i) for i in range(4)])
    return on_frame(finish_a(mixdown((0, coins, 0), (0.05, teeth, -6), (0, lp(cloth(n, 0.12), 3000), -14)), 0.3))


def turf_spray_loop(n):  # a spray can held down on a wall: the steady hiss with the nozzle's flutter, seamless over its length
    m = n_of(2.0)
    y = loop_noise(m, 2500, 9000) * (1 + 0.12 * loop_wander(m, 18))
    return y * 0.89 / (np.abs(y).max() or 1)


def turf_paused(n):  # the spray cut off by a rival: the nozzle sputtering, choking and the can rattled once
    t = tt(0.4)
    gate_ = (smooth_noise(0.4, 40) > 0.2) * np.exp(-t / 0.12)
    sputter = bp(noise(0.4), 2500, 10000) * gate_
    return on_frame(finish_a(mixdown((0, sputter, 0), (0.25, rattle(0.1, 2400), -10)), 0.4))


def carrier_ping(n):  # the carrier's position going public again: a phone's location ping, two glassy blips a fifth apart
    tick = knock(5200, METAL, 0.03)
    # Rendered 12 dB down: it repeats all through the final, and at full scale the import's volume floor would keep it loud.
    return on_frame(finish_m(seq(0.6, (0, rhodes(hz("E6"), 0.3, 0.55), 0.5), (0, tick, 0.12),
                                 (0.11, rhodes(hz("B6"), 0.45, 0.5), 0.45)))) * 10 ** (-12 / 20)

# ---- ambience beds: one seamless loop each, stereo. Built circularly: noise shaped in the frequency domain, slow controls
# made of whole cycles per loop, and every event that runs past the end wrapping onto the start, so the end flows into the
# beginning. Activity comes in waves with long quieter stretches between them.
AMB_SECONDS = 64.0


def loop_noise(m, lo, hi):
    """Noise between lo and hi Hz that is exactly periodic over m samples."""
    spec = np.fft.rfft(RNG.standard_normal(m))
    f = np.fft.rfftfreq(m, 1 / RATE) + 1e-9
    spec *= 1 / np.sqrt(1 + (lo / f) ** 4) / np.sqrt(1 + (f / hi) ** 4)
    y = np.fft.irfft(spec, m)
    return y / (y.std() or 1)


def loop_wander(m, per_loop):
    """A slow periodic control of unit deviation that swings about per_loop times over m samples."""
    spec = np.zeros(m // 2 + 1, complex)
    k = np.arange(1, min(len(spec), 3 * per_loop + 1))
    spec[k] = (RNG.standard_normal(len(k)) + 1j * RNG.standard_normal(len(k))) * np.exp(-(k / per_loop) ** 2)
    y = np.fft.irfft(spec, m)
    return y / (y.std() or 1)


def loop_room(y, seconds=1.2, wet=0.25, tone=4000):
    """A wide outdoor tail applied circularly (decorrelated per side), so the reverb of the end lands on the start."""
    m = len(y)
    out = y.copy()
    for side in range(2):
        t = tt(seconds)
        ir = lp(RNG.standard_normal(len(t)) * np.exp(-t / (seconds / 6.9)), tone)
        ir /= np.sqrt(np.sum(ir ** 2))
        out[:, side] += wet * np.fft.irfft(np.fft.rfft(y[:, side]) * np.fft.rfft(ir, m), m)
    return out


def loop_lp(y, hi):
    """A gentle circular low-pass over both sides (a distance filter that keeps the loop seamless)."""
    m = len(y)
    f = np.fft.rfftfreq(m, 1 / RATE)
    shape = 1 / np.sqrt(1 + (f / hi) ** 4)
    return np.column_stack([np.fft.irfft(np.fft.rfft(y[:, k]) * shape, m) for k in range(2)])


def place(canvas, at, part, gain_db, pan=0.0):
    """A mono part added at at seconds, panned -1..1 with equal power; what runs past the end wraps to the start."""
    idx = (n_of(at) + np.arange(len(part))) % len(canvas)
    a = (pan + 1) * np.pi / 4
    g = 10 ** (gain_db / 20)
    np.add.at(canvas, (idx, 0), part * g * np.cos(a))
    np.add.at(canvas, (idx, 1), part * g * np.sin(a))


def waves(m, per_loop, floor):
    """Activity over the loop, 0..1: per_loop swells with quiet stretches (near floor) between them."""
    w = loop_wander(m, per_loop)
    return floor + (1 - floor) * np.clip((w + 0.3) / 2.0, 0, 1) ** 1.6


def events(act, per_loop, spacing):
    """Event times thinned by the activity, at least spacing seconds apart."""
    times, last = [], -1e9
    for at in np.sort(RNG.uniform(0, AMB_SECONDS, per_loop * 3)):
        if at - last >= spacing and RNG.random() < act[n_of(at) % len(act)]:
            times.append(at)
            last = at
    return times


def bed(m, lo, hi, act, db, spread=0.6):
    """A continuous wash, its two sides partly independent, following act."""
    a, b, c = loop_noise(m, lo, hi), loop_noise(m, lo, hi), loop_noise(m, lo, hi)
    g = 10 ** (db / 20) * act
    return np.column_stack([(a * (1 - spread) + b * spread) * g, (a * (1 - spread) + c * spread) * g])


def finish_bed(y, peak_db=-16.0):
    """Edges kept continuous (no fades: the loop is circular), the peak low enough that the import's play volume can put
    the busiest moment well under the cues (the loudness tool never plays a sound below volume 0.1)."""
    y = y - y.mean(axis=0)
    return y * 10 ** (peak_db / 20) / (np.abs(y).max() or 1)


def car_pass(seconds):
    """A car going by: tyre roar and a low engine swelling up and fading, the engine's pitch dropping as it passes."""
    t = tt(seconds)
    shape = np.exp(-((t - seconds / 2) / (seconds / 5)) ** 2)
    f = RNG.uniform(45, 70) * (1.04 - 0.08 / (1 + np.exp(-(t - seconds / 2) / 0.3)))
    phase = 2 * np.pi * np.cumsum(f) / RATE
    engine = lp(sum(np.sin(k * phase) / k for k in range(1, 12)), 600)
    roar = sweep(noise(seconds), lambda s: 600 + 1600 * np.exp(-((s - seconds / 2) / (seconds / 5)) ** 2), "lowpass")
    return (0.5 * engine + roar) * shape


def ambience_street(n):  # the town around the fight: a low city hum, cars passing in bunches, a far horn, a bike bell, people walking by
    m = n_of(AMB_SECONDS)
    act = waves(m, 5, 0.12)
    y = bed(m, 40, 500, 0.5 + 0.5 * act, -34) + bed(m, 120, 2500, act, -38)
    for at in events(act, 9, 3.5):
        place(y, at, car_pass(RNG.uniform(4, 7)), RNG.uniform(-22, -14), RNG.uniform(-0.8, 0.8))
    for at in events(act, 2, 20):
        honk = lp(np.sign(np.sin(2 * np.pi * 415 * tt(0.28))) + np.sign(np.sin(2 * np.pi * 494 * tt(0.28))), 1800) * env(n_of(0.28), 0.01, 0.2)
        place(y, at, honk, -34, RNG.uniform(-0.9, 0.9))
    for at in events(act, 1, 30):
        bell = knock(3200, METAL, 0.6) + 0.6 * knock(4500, METAL, 0.6)
        place(y, at, bell, -32, RNG.uniform(-0.6, 0.6))
        place(y, at + 0.22, bell, -34, RNG.uniform(-0.6, 0.6))
    for at in events(act, 3, 12):
        pan0 = RNG.uniform(-0.9, 0.9)
        for k in range(10):
            place(y, at + 0.52 * k, lp(have(RPG + "footstep", k, 0.1), 2500), -36 - abs(k - 5), pan0 * (1 - k / 9) - pan0 * k / 9 * 0.5)
    return finish_bed(loop_room(y, 1.4, 0.2))


def wave_crash(seconds):
    """One wave: the swell, the break and the wash running up the sand and hissing away."""
    t = tt(seconds)
    swell = np.clip(t / 1.4, 0, 1) ** 2
    after = np.exp(-np.clip(t - 1.4, 0, None) / (seconds / 3.5))
    cutoff = lambda s: 300 + 4200 * (min(s, 1.4) / 1.4) * np.exp(-max(0.0, s - 1.4) / (seconds / 3))
    body = sweep(noise(seconds), cutoff, "lowpass")
    foam = bp(crackle(seconds, 900), 3000, 10000) * np.clip(t - 1.3, 0, 1) * after
    return body * swell * after + 0.5 * foam


def gull(seconds=0.45):
    """A far gull: a nasal cry gliding down, harsh at the top."""
    t = tt(seconds)
    f = 1500 - 700 * (t / seconds) ** 0.7
    phase = 2 * np.pi * np.cumsum(f) / RATE
    cry = bp(sum(np.sin(k * phase) / k for k in range(1, 8)), 900, 4500)
    return cry * env(len(t), 0.03, seconds / 2.5)


def ambience_coast(n):  # the beach and the harbour: waves breaking in sets with calm lulls between, a sea wind, a far gull
    m = n_of(AMB_SECONDS)
    act = waves(m, 3, 0.12)
    y = bed(m, 30, 300, 0.6 + 0.4 * act, -30) + bed(m, 300, 2000, act, -40)
    at = 0.0
    while at < AMB_SECONDS:
        a = act[n_of(at) % m]
        place(y, at, wave_crash(RNG.uniform(5, 8)), -10 - 12 * (1 - a) + RNG.uniform(-2, 0), RNG.uniform(-0.5, 0.5))
        at += RNG.uniform(7, 11) + 4 * (1 - a)
    for at in events(act, 3, 15):
        for k in range(RNG.integers(2, 4)):
            place(y, at + 0.55 * k, gull(RNG.uniform(0.35, 0.5)), -30 - 2 * k, RNG.uniform(-0.8, 0.8))
    return finish_bed(loop_room(y, 1.6, 0.18))


def chirp_phrase():
    """One small bird's phrase: a few quick up-slurred chirps."""
    parts, at, base = [], 0.0, RNG.uniform(2800, 4200)
    for _ in range(RNG.integers(3, 7)):
        d = RNG.uniform(0.04, 0.08)
        t = tt(d)
        f = base * (1 + RNG.uniform(0.2, 0.5) * t / d)
        parts.append((at, np.sin(2 * np.pi * np.cumsum(f) / RATE) * env(len(t), 0.004, d / 2.5), RNG.uniform(-4, 0)))
        at += d + RNG.uniform(0.04, 0.12)
    return mixdown(*parts)


def whistle_phrase():
    """A larger bird's two-note whistle, falling, with a little vibrato."""
    hi = RNG.uniform(2000, 2600)
    lo = hi * RNG.uniform(0.75, 0.85)
    out = []
    for i, f0 in enumerate((hi, lo)):
        t = tt(0.22)
        f = f0 * (1 + 0.015 * np.sin(2 * np.pi * 9 * t))
        out.append((0.3 * i, np.sin(2 * np.pi * np.cumsum(f) / RATE) * env(len(t), 0.02, 0.09), 0))
    return mixdown(*out)


def trill(seconds=0.6):
    t = tt(seconds)
    f = RNG.uniform(3800, 5000)
    return np.sin(2 * np.pi * f * t) * (0.5 + 0.5 * np.sin(2 * np.pi * 24 * t)) ** 2 * env(len(t), 0.03, seconds / 2)


def ambience_mountain(n):  # the hill parks: wind moving through the trees in gusts, birds calling in bursts, long still stretches
    m = n_of(AMB_SECONDS)
    act = waves(m, 4, 0.1)
    gust = waves(m, 6, 0.15)
    y = bed(m, 200, 2500, gust, -34) + bed(m, 2500, 9000, gust ** 2, -46)
    for at in events(act, 14, 1.2):
        make = (chirp_phrase, whistle_phrase, trill)[RNG.integers(0, 3)]
        place(y, at, make(), RNG.uniform(-30, -22), RNG.uniform(-0.9, 0.9))
    return finish_bed(loop_room(y, 1.0, 0.22, 6000))


VOWEL_SET = ((730, 1090, 2440), (530, 1840, 2480), (570, 840, 2410), (300, 2300, 3000), (440, 1020, 2240))


def chatter(seconds, f0):
    """One student talking: a pulse voice through switching vowel formants, in syllables, unintelligible at a distance."""
    t = tt(seconds)
    f = f0 * (1 + 0.08 * smooth_noise(seconds, 3)) * (1.1 - 0.15 * t / seconds)
    phase = 2 * np.pi * np.cumsum(f) / RATE
    src = sum(np.sin(k * phase) / k for k in range(1, int(4000 / f0)))
    syll = RNG.uniform(0.12, 0.22)
    count = int(seconds / syll) + 1
    choice = RNG.integers(0, len(VOWEL_SET), count)
    y = np.zeros(len(t))
    for v, formants in enumerate(VOWEL_SET):
        w = np.repeat((choice == v).astype(float), n_of(syll))[: len(t)]
        if len(w) < len(t):
            w = np.pad(w, (0, len(t) - len(w)))
        voiced = sum(g * bp(src, fm / 1.15, fm * 1.15) for g, fm in zip((1.0, 0.5, 0.25), formants))
        y += voiced * lp(w, 30)
    beats = np.abs(np.sin(np.pi * t / syll)) ** 0.7
    return y * beats * env(len(t), 0.02, seconds / 3)


def ambience_school(n):  # the school: students chattering across the yard in swells with quieter spells, a ball bounced, a far whistle
    m = n_of(AMB_SECONDS)
    act = waves(m, 4, 0.04)
    y = bed(m, 60, 600, 0.3 + 0.7 * act, -40)
    for at in np.sort(RNG.uniform(0, AMB_SECONDS, 200)):
        if RNG.random() < act[n_of(at) % m]:
            place(y, at, chatter(RNG.uniform(0.7, 2.6), RNG.uniform(170, 320)), RNG.uniform(-34, -24), RNG.uniform(-1, 1))
    for at in events(act, 2, 18):
        pan = RNG.uniform(-0.8, 0.8)
        for k in range(RNG.integers(5, 10)):
            ball = thud(140, 95, 0.12, 0.03) + 0.5 * knock(620, RUBBER, 0.12)
            place(y, at + 0.48 * k, ball, -30, pan)
    for at in events(act, 1, 40):
        t = tt(0.5)
        place(y, at, np.sin(2 * np.pi * 2900 * t) * (0.6 + 0.4 * np.sin(2 * np.pi * 32 * t)) * env(len(t), 0.01, 0.2), -34, RNG.uniform(-0.7, 0.7))
    return finish_bed(loop_lp(loop_room(y, 1.8, 0.35, 3500), 3200))


# ---- weather beds: one per weather daily modifier, layered over the area bed for the whole match. Built circularly like
# the area beds (every event wraps around the loop end), so the loop point needs no fade: the end runs into the start.


def drip(f0):
    """A drop falling into a puddle: a short plink gliding up."""
    t = tt(0.09)
    f = f0 * (1 + 0.9 * (1 - np.exp(-t / 0.015)))
    return np.sin(2 * np.pi * np.cumsum(f) / RATE) * env(len(t), 0.002, 0.025)


def thunder(seconds, near):
    """Thunder rolling: a crack when it is near, then a low rumble rolling in a few swells as it dies away."""
    t = tt(seconds)
    rolls = 0.55 + 0.45 * np.clip(smooth_noise(seconds, 2.5), -1, 1)
    body = sweep(noise(seconds), lambda s: 120 + 900 * np.exp(-s / (seconds / 4)), "lowpass") * rolls
    y = body * np.minimum(t / 0.25, 1) * np.exp(-t / (seconds / 2.8))
    if near:
        y[: n_of(0.4)] += bp(noise(0.4), 800, 6000) * env(n_of(0.4), 0.002, 0.08) * 0.8
    return y


def howl(seconds, f0):
    """Wind whistling through a gap: two near tones gliding with the gust, breathy, swelling in and out."""
    t = tt(seconds)
    f = f0 * (1 + 0.12 * smooth_noise(seconds, 0.8))
    phase = 2 * np.pi * np.cumsum(f) / RATE
    tone = np.sin(phase) + 0.6 * np.sin(1.007 * phase) + 0.3 * bp(noise(seconds), f0 * 0.8, f0 * 1.3)
    return tone * (0.6 + 0.4 * np.clip(smooth_noise(seconds, 1.5), -1, 1)) * np.sin(np.pi * t / seconds) ** 1.5


def weather_rain(n):  # 暴雨: a downpour on the street in heavier and lighter spells, drips into puddles, thunder far off
    m = n_of(AMB_SECONDS)
    act = waves(m, 3, 0.15)
    y = (bed(m, 1500, 12000, 0.3 + 0.7 * act, -28) + bed(m, 300, 3000, 0.3 + 0.7 * act, -32)
         + bed(m, 50, 400, 0.6 + 0.4 * act, -36))
    for at in RNG.uniform(0, AMB_SECONDS, 260):
        place(y, at, drip(RNG.uniform(700, 1500)), RNG.uniform(-44, -34), RNG.uniform(-0.9, 0.9))
    for at in events(act, 2, 24):
        near = RNG.random() < 0.4
        place(y, at, thunder(RNG.uniform(5, 8), near), -16 if near else -22, RNG.uniform(-0.5, 0.5))
    return finish_bed(loop_room(y, 1.2, 0.2))


def weather_cold(n):  # 寒潮: a cold wind in gusts, whistling through gaps, a window rattling at the peaks, ice crackling underfoot
    m = n_of(AMB_SECONDS)
    gust = waves(m, 5, 0.1)
    y = bed(m, 80, 700, 0.2 + 0.8 * gust, -30) + bed(m, 1500, 6000, gust ** 2, -42)
    for at in events(gust, 6, 6):
        place(y, at, howl(RNG.uniform(3, 6), RNG.uniform(500, 900)), RNG.uniform(-34, -28), RNG.uniform(-0.8, 0.8))
    for at in events(gust ** 2, 4, 9):
        place(y, at, lp(rattle(RNG.uniform(0.3, 0.7), RNG.uniform(1400, 2200), 25), 5000), -36, RNG.uniform(-0.7, 0.7))
    for at in events(1 - 0.7 * gust, 3, 12):
        place(y, at, bp(crackle(0.5, 60), 2500, 9000) * env(n_of(0.5), 0.01, 0.15), -38, RNG.uniform(-0.6, 0.6))
    return finish_bed(loop_room(y, 1.5, 0.25, 5000))


def weather_typhoon(n):  # 台风: a roaring storm wind in huge gusts, rain lashing sideways, signs rattling, a can tumbling past
    m = n_of(AMB_SECONDS)
    gust = waves(m, 6, 0.3)
    y = (bed(m, 40, 500, 0.3 + 0.7 * gust, -24) + bed(m, 500, 4000, gust ** 1.5, -30)
         + bed(m, 2000, 12000, 0.3 + 0.7 * gust, -33))
    for at in events(gust, 5, 7):
        place(y, at, howl(RNG.uniform(3, 7), RNG.uniform(350, 650)), RNG.uniform(-30, -24), RNG.uniform(-0.8, 0.8))
    for at in events(gust, 6, 6):
        place(y, at, rattle(RNG.uniform(0.4, 1.2), RNG.uniform(1200, 3000)), RNG.uniform(-34, -28), RNG.uniform(-0.9, 0.9))
    for at in events(gust, 2, 20):
        pan, step = RNG.uniform(-0.9, 0.2), 0.0
        for k in range(RNG.integers(5, 9)):
            place(y, at + step, knock(RNG.uniform(1500, 2500), CAN, 0.1), -30 - 1.5 * k, pan + 0.1 * k)
            step += RNG.uniform(0.15, 0.45)
    return finish_bed(loop_room(y, 1.2, 0.2))


def weather_heat(n):  # 高温: cicadas swelling and dropping away in the trees, an air conditioner droning, the street hazy and slow
    m = n_of(AMB_SECONDS)
    act = waves(m, 4, 0.1)
    t = np.arange(m) / RATE
    hum = sum(np.sin(2 * np.pi * 50 * k * t) / k for k in (1, 2, 3))  # whole cycles over the loop
    y = bed(m, 200, 1500, np.ones(m), -46) + bed(m, 40, 300, np.ones(m), -44) + np.column_stack([hum, hum]) * 10 ** (-50 / 20)
    for at in events(act, 20, 1.5):
        seconds, fc = RNG.uniform(5, 10), RNG.uniform(3600, 5600)
        s = tt(seconds)
        pulse = (0.5 + 0.5 * np.sin(2 * np.pi * RNG.uniform(70, 120) * s)) ** 3
        voice = bp(noise(seconds), fc * 0.85, fc * 1.15) * pulse
        voice = voice / (voice.std() or 1) * np.sin(np.pi * s / seconds) ** 0.8
        place(y, at, voice, RNG.uniform(-34, -27), RNG.uniform(-0.9, 0.9))
    return finish_bed(loop_room(y, 0.9, 0.18, 7000))


# ---- 淫人王 (docs/systems/BRAWL_UI.md): the back-street night court. Music-layer stingers in the same A dorian funk; the
# ball's bell is a real thing struck (a length of steel scaffold pipe hung by the ring), the crown is the north wall's neon
# tube switching on.
def brawl_reveal(n):  # M4: the next opponent steps up: a record dragged back, a low kick and bass hit, two stabs climbing
    hit = 0.2
    return finish_m(seq(1.4, (0, scratch([(0.09, 0.24, 0.08), (0.08, 0.08, 0.2)]), 0.55),
                        (hit, dry_kick(), 0.9), (hit, funk_bass(hz("A1") * 2, 0.5, slide_from=hz("G2"), glide=0.03), 0.75),
                        (hit, stab(["A3", "C4", "E4", "G4"], 0.12), 0.55), (hit + BEAT / 2, stab(["B3", "D4", "F#4", "A4"], 0.2), 0.6),
                        (hit, clipped_hat(), 0.3), (hit + BEAT / 2, clipped_hat(), 0.25)))


def brawl_final_intro(n):  # M4: the championship called: a long rise, one heavy hit with the bass sliding down to A, a dark ninth held
    hit = 0.75
    return finish_m(seq(2.8, (0, riser(0.75, 250, 5000), 0.45), (0.5, scratch([(0.12, 0.3, 0.06)]), 0.4),
                        (hit, dry_kick(), 1.0), (hit, break_snare(0.14), 0.6), (hit, hat(True, 0.6), 0.22),
                        (hit, funk_bass(hz("A2"), 1.3, slide_from=hz("E3"), glide=0.12), 0.8),
                        (hit, chord(rhodes, ["A3", "C4", "E4", "G4", "B4"], strum=0.02, seconds=1.9, vel=0.85), 0.75),
                        (hit + BEAT, stab(["A3", "D4", "G4"], 0.18), 0.4), (hit + 1.5 * BEAT, dry_kick(), 0.6)))


def brawl_bell(n):  # the ball goes live: a steel scaffold pipe hung by the ring struck twice with a wrench, ringing out
    pipe = lambda f: knock(f, ((1, 2.76, 5.4, 8.93), (0.5, 0.3, 0.14, 0.07)), 1.2)
    clank = lambda: knock(2600, METAL, 0.05) * 0.6
    strike = lambda f, g: mixdown((0, pipe(f), 0), (0, clank(), -4), (0, pipe(f * 1.007), -6))
    return on_frame(finish_a(mixdown((0, strike(740, 0), -1), (0.17, strike(740, 0), 0), (0.17, lp(dry_kick(), 400), -14)), 1.3, 0.2))


def brawl_score_for(n):  # M4: a ball taken: the kick and a bass slide up, a bright stab answered on the off-beat
    return finish_m(seq(1.1, (0, dry_kick(), 0.95), (0, break_snare(), 0.45), (0, funk_bass(hz("A2"), 0.35, slide_from=hz("E2"), glide=0.04), 0.7),
                        (0, stab(["E4", "A4", "C#5"], 0.12), 0.6), (BEAT / 2, stab(["G4", "B4", "E5"], 0.22), 0.6),
                        (BEAT / 2, clipped_hat(), 0.3), (BEAT / 2, bongo(460), 0.3)))


def brawl_score_against(n):  # M4: a ball lost: a muted stab and the bass dropping a fourth, cut dry
    return finish_m(seq(0.9, (0, dry_kick(), 0.7), (0, stab(["C4", "E4", "G4"], 0.1), 0.55),
                        (0, funk_bass(hz("A2"), 0.45, slide_from=hz("D3"), glide=0.09), 0.75),
                        (BEAT / 2, stab(["B3", "D4", "F4"], 0.14), 0.45)), 0.03)


def brawl_duel_won(n):  # M4: a duel won: one bar of the groove, then everything opens on A major nine with the arpeggio going up
    bar = groove_bar(4)
    hit = len(bar) / RATE
    arp = ("A4", "C#5", "E5", "G#5", "B5", "E6")
    return finish_m(seq(hit + 1.9, (0, bar, 0.8), (hit, dry_kick(), 0.9), (hit, hat(True, 0.5), 0.2),
                        (hit, chord(rhodes, ["A3", "C#4", "E4", "G#4", "B4"], strum=0.012, seconds=1.7, vel=0.9), 0.8),
                        (hit, funk_bass(hz("A2"), 0.9, slide_from=hz("E2")), 0.7),
                        *[(hit + 0.1 + 0.07 * i, pluck(hz(f), 0.3, 1.3, 0.1), 0.26) for i, f in enumerate(arp)]))


def brawl_duel_lost(n):  # M4: a duel lost: two beats of the groove, then the tape slowing down on the held chord
    hold = seq(1.0, (0, dry_kick(), 0.8), (0, funk_bass(hz("A2"), 0.8), 0.8), (0, stab(["G3", "C4", "E4"], 0.6), 0.55))
    return finish_m(np.concatenate([groove_bar(2), hp(tape_stop(hold, 0.75), 70)]), 0.05)


def neon_on(seconds=1.4):
    """A neon tube switching on: the transformer's click, two stuttering arcs, then the steady 100 Hz buzz with its hiss."""
    t = tt(seconds)
    lit = np.zeros(len(t))
    for a, b, g in ((0.0, 0.06, 1.0), (0.16, 0.21, 0.8), (0.38, seconds, 0.75)):
        lit[n_of(a):n_of(b)] = g
    lit = np.convolve(lit, np.ones(n_of(0.004)) / n_of(0.004), "same")
    buzz = hum(seconds, 100, 2.5) * lit
    hiss = lp(hp(noise(seconds), 6000), 9000) * 0.03 * lit
    clicks = mixdown((0, knock(3400, BUCKLE, 0.03), 0), (0.16, knock(3200, BUCKLE, 0.03), -4), (0.38, spark(0.05), -6))
    return mixdown((0, lp(buzz, 3500), -6), (0, hiss, -8), (0, clicks, -2))


def brawl_crowned(n):  # someone crowned: the 淫人王 sign on the north wall flickering on, one low stab under it as it catches
    return finish_m(seq(1.9, (0, neon_on(1.6), 0.9), (0.38, stab(["A2", "E3", "A3", "C4"], 0.4), 0.5), (0.38, dry_kick(), 0.45)), 0.2)


def brawl_champion(n):  # M4: the local player crowned: the sign catches, a record cut back, then two bars of the groove fully open
    sign = neon_on(1.2)
    hit = 0.62
    arp = ("A4", "C#5", "E5", "G#5", "B5", "C#6", "E6", "G#6")
    groove = np.concatenate([groove_bar(4), groove_bar(4)])
    return finish_m(seq(hit + 2 * 4 * BEAT + 2.0, (0, sign, 0.6), (0.3, scratch([(0.1, 0.24, 0.06), (0.08, 0.06, 0.24), (0.1, 0.24, 0.1)]), 0.45),
                        (hit, groove, 0.65), (hit, hat(True, 0.5), 0.2),
                        (hit, chord(rhodes, ["A3", "C#4", "E4", "G#4", "B4"], strum=0.012, seconds=2.0, vel=0.9), 0.65),
                        *[(hit + 0.1 + 0.08 * i, pluck(hz(f), 0.3, 1.3, 0.1), 0.24) for i, f in enumerate(arp)],
                        (hit + 8 * BEAT, dry_kick(), 0.9), (hit + 8 * BEAT, hat(True, 0.7), 0.22),
                        (hit + 8 * BEAT, chord(rhodes, ["A3", "C#4", "E4", "G#4", "B4", "F#5"], strum=0.02, seconds=1.9, vel=0.95), 0.8),
                        (hit + 8 * BEAT, funk_bass(hz("A2"), 1.2, slide_from=hz("E2")), 0.75)), 0.3)


SOUNDS = {
    "swing_light": (swing_light, 3), "swing_finisher": (swing_finisher, 3), "hit_basic": (hit_basic, 3),
    "skill_water": (skill_water, 3), "wound_splat": (wound_splat, 3),
    "ui_click": (ui_click, 1), "ui_choose": (ui_choose, 1), "level_up": (level_up, 1), "match_victory": (match_victory, 2),
    "skill_self": (skill_self, 3), "skill_unit": (skill_unit, 3), "skill_flight": (skill_flight, 3), "skill_landing": (skill_landing, 3),
    "skill_fire": (skill_fire, 3), "skill_chill": (skill_chill, 3), "skill_rot": (skill_rot, 3),
    "hit_unit": (hit_unit, 3), "hit_flight": (hit_flight, 3), "hit_landing": (hit_landing, 3), "hit_heavy": (hit_heavy, 3),
    "self_dash": (self_dash, 3), "self_parry": (self_parry, 3), "self_dealt_impact": (self_dealt_impact, 3),
    "self_dealt_accent": (self_dealt_accent, 3), "self_dealt_crit": (self_dealt_crit, 3),
    "self_hit": (self_hit, 3), "self_shield_hit": (self_shield_hit, 3), "self_shield_break": (self_shield_break, 2),
    "self_respawn": (self_respawn, 2), "self_pickup": (self_pickup, 2),
    "capture_opened": (capture_opened, 2), "capture_started": (capture_started, 3), "capture_contested": (capture_contested, 3),
    "match_defeat": (match_defeat, 2), "match_ended_no_winner": (match_ended_no_winner, 2),
    "objective_announced": (objective_announced, 2), "ui_net_back": (ui_net_back, 1),
    "death_splat": (death_splat, 3), "cleanse": (cleanse, 2), "crit_taken": (crit_taken, 2),
    "swap_arrive": (swap_arrive, 2), "tape_catch": (tape_catch, 2), "field_bite": (field_bite, 3), "buff_on": (buff_on, 3),
    "debuff_on": (debuff_on, 2), "lockout_on": (lockout_on, 2), "taunt_on": (taunt_on, 2), "shard_burst": (shard_burst, 3),
    "area_ignite": (area_ignite, 2), "bag_land": (bag_land, 3), "drop_land": (drop_land, 3), "flyer_armed": (flyer_armed, 2),
    "flight_pass": (flight_pass, 3), "prop_blast": (prop_blast, 3), "prop_sparks": (prop_sparks, 2), "hydrant_burst": (hydrant_burst, 2),
    "prop_break": (prop_break, 3), "footstep": (footstep, 3),
    "rune_speed": (rune_speed, 1), "rune_arcane": (rune_arcane, 1), "rune_stealth": (rune_stealth, 1),
    "rune_shield": (rune_shield, 1), "rune_damage": (rune_damage, 1),
    "ui_recipe": (ui_recipe, 1), "daily_reveal": (daily_reveal, 2), "boss_tell": (boss_tell, 3),
    "milestone_pick_stack": (milestone_pick_stack, 3), "turf_spray_loop": (turf_spray_loop, 1), "turf_paused": (turf_paused, 1),
    "carrier_ping": (carrier_ping, 1),
    "brawl_reveal": (brawl_reveal, 1), "brawl_final_intro": (brawl_final_intro, 1), "brawl_bell": (brawl_bell, 1),
    "brawl_score_for": (brawl_score_for, 1), "brawl_score_against": (brawl_score_against, 1), "brawl_duel_won": (brawl_duel_won, 1),
    "brawl_duel_lost": (brawl_duel_lost, 1), "brawl_champion": (brawl_champion, 1), "brawl_crowned": (brawl_crowned, 1),
}
# The ambience and weather beds: one stereo Ogg Vorbis loop each (Style/<stem>.ogg), long enough that the waves do not repeat audibly.
AMBIENCE = {"ambience_street": ambience_street, "ambience_coast": ambience_coast,
            "ambience_mountain": ambience_mountain, "ambience_school": ambience_school,
            "weather_rain": weather_rain, "weather_cold": weather_cold, "weather_typhoon": weather_typhoon,
            "weather_heat": weather_heat}
# The manifest sound each stem's takes belong to: a cue id, "skill:<voice>" or "hit:<voice>".
CUES = {
    "swing_light": "SwingLight", "swing_finisher": "SwingFinisher", "hit_basic": "HitBasic", "skill_water": "skill:Water",
    "wound_splat": "WoundSplat", "ui_click": "UIClick", "ui_choose": "UIChoose", "level_up": "LevelUp", "match_victory": "MatchVictory",
    "skill_self": "skill:Self", "skill_unit": "skill:Unit", "skill_flight": "skill:Flight", "skill_landing": "skill:Landing",
    "skill_fire": "skill:Fire", "skill_chill": "skill:Chill", "skill_rot": "skill:Rot",
    "hit_unit": "hit:Unit", "hit_flight": "hit:Flight", "hit_landing": "hit:Landing", "hit_heavy": "hit:Heavy",
    "self_dash": "SelfDash", "self_parry": "SelfParry", "self_dealt_impact": "SelfDealtImpact", "self_dealt_accent": "SelfDealtAccent",
    "self_dealt_crit": "SelfDealtCrit", "self_hit": "SelfHit", "self_shield_hit": "SelfShieldHit",
    "self_shield_break": "SelfShieldBreak", "self_respawn": "SelfRespawn", "self_pickup": "SelfPickup",
    "capture_opened": "CaptureOpened", "capture_started": "CaptureStarted", "capture_contested": "CaptureContested",
    "match_defeat": "MatchDefeat", "match_ended_no_winner": "MatchEndedNoWinner",
    "objective_announced": "ObjectiveAnnounced", "ui_net_back": "UINetBack",
    "death_splat": "DeathSplat", "cleanse": "Cleanse", "crit_taken": "CritTaken",
    "swap_arrive": "SwapArrive", "tape_catch": "TapeCatch", "field_bite": "FieldBite", "buff_on": "BuffOn", "debuff_on": "DebuffOn",
    "lockout_on": "LockoutOn", "taunt_on": "TauntOn", "shard_burst": "ShardBurst", "area_ignite": "AreaIgnite", "bag_land": "BagLand",
    "drop_land": "DropLand", "flyer_armed": "FlyerArmed", "flight_pass": "FlightPass", "prop_blast": "PropBlast",
    "prop_sparks": "PropSparks", "hydrant_burst": "HydrantBurst", "prop_break": "PropBreak", "footstep": "Footstep",
    "rune_speed": "RuneSpeed", "rune_arcane": "RuneArcane", "rune_stealth": "RuneStealth", "rune_shield": "RuneShield",
    "rune_damage": "RuneDamage", "ui_recipe": "UIRecipe", "daily_reveal": "DailyReveal", "boss_tell": "BossTell",
    "milestone_pick_stack": "MilestonePickStack", "turf_spray_loop": "TurfSprayLoop", "turf_paused": "TurfPaused", "carrier_ping": "CarrierPing",
    "ambience_street": "AmbienceStreet", "ambience_coast": "AmbienceCoast", "ambience_mountain": "AmbienceMountain",
    "ambience_school": "AmbienceSchool",
    "weather_rain": "WeatherRain", "weather_cold": "WeatherCold", "weather_typhoon": "WeatherTyphoon",
    "weather_heat": "WeatherHeat",
    "brawl_reveal": "BrawlReveal", "brawl_final_intro": "BrawlFinalIntro", "brawl_bell": "BrawlBell", "brawl_score_for": "BrawlScoreFor",
    "brawl_score_against": "BrawlScoreAgainst", "brawl_duel_won": "BrawlDuelWon", "brawl_duel_lost": "BrawlDuelLost",
    "brawl_champion": "BrawlChampion", "brawl_crowned": "BrawlCrowned",
}


def main():
    global RNG
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--only", default="", help="write only the sounds whose name contains this text")
    parser.add_argument("--inputs", action="store_true", help="list every input file the recipes read, write nothing")
    args = parser.parse_args()
    for name, (make, takes) in SOUNDS.items():
        if args.only and args.only not in name:
            continue
        for n in range(takes):
            RNG = np.random.default_rng(zlib.crc32(f"{name}/{n}".encode()))
            samples = make(n)
            if not args.inputs:
                soundfile.write(OUT / f"{name}_{n + 1}.wav", samples.astype(np.float64), RATE, subtype="PCM_16")
                print(f"{name}_{n + 1:<24} {len(samples) / RATE * 1000:6.0f} ms")
    for name, make in AMBIENCE.items():
        if args.only and args.only not in name:
            continue
        RNG = np.random.default_rng(zlib.crc32(name.encode()))
        samples = make(0)
        if not args.inputs:
            # libsndfile's Vorbis encoder fails on one large write: the loop goes in one-second blocks.
            with soundfile.SoundFile(OUT / f"{name}.ogg", "w", RATE, 2, format="OGG", subtype="VORBIS", compression_level=0.3) as f:
                for start in range(0, len(samples), RATE):
                    f.write(samples[start:start + RATE])
            print(f"{name:<26} {len(samples) / RATE:6.1f} s loop")
    if args.inputs:
        print("\n".join(sorted(READ)))


if __name__ == "__main__":
    main()
