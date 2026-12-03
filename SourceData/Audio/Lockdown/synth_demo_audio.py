"""Generate Lockdown's synthesised sounds into SourceData/Audio/Lockdown/*.wav: match events, the owner's accents, the
approved zap release and the #86 placeholders (field events, turf rush, milestones, build page, body and world
moments) that recorded sounds will replace (combat, element and skill sounds are layered recordings: SourceData/Audio/Layered).

Authoring tool (the import and validation never run it; they check its sha256 and the hashes of its outputs).
    python -m pip install numpy scipy soundfile
    python SourceData/Audio/Lockdown/synth_demo_audio.py            # writes every sound
    python SourceData/Audio/Lockdown/synth_demo_audio.py --only zap # writes the sounds whose name contains "zap"

Every sound is synthesised from seeded noise and oscillators. Same script + same seed = same bytes.
Design rules (docs/systems/AUDIO_AND_FEEL.md): the transient sits where the sync table puts the event (a swing peaks at
40 ms = its pre-roll, a hit at 0 ms), tails fade out within the table's dissipation, and weight comes from low-mid body
and length, not from level. Files are 48 kHz mono 16-bit, peak-normalised to -1 dBFS; the mix lives in the manifest.
"""

import argparse
from pathlib import Path

import numpy as np
import soundfile
from scipy.signal import butter, resample_poly, sosfilt

RATE = 48000
OUT = Path(__file__).resolve().parent
PEAK = 10 ** (-1 / 20)


def t_axis(seconds):
    return np.arange(int(seconds * RATE)) / RATE


def noise(rng, seconds):
    return rng.standard_normal(int(seconds * RATE))


def band(x, lo, hi, order=2):
    return sosfilt(butter(order, [lo, hi], btype="bandpass", fs=RATE, output="sos"), x)


def low(x, fc, order=2):
    return sosfilt(butter(order, fc, btype="lowpass", fs=RATE, output="sos"), x)


def high(x, fc, order=2):
    return sosfilt(butter(order, fc, btype="highpass", fs=RATE, output="sos"), x)


def sweep_band(x, centres, q=1.6, block=256):
    """Band-pass x with a centre frequency that follows centres (one value per sample), block by block."""
    out = np.zeros_like(x)
    zi = None
    for start in range(0, len(x), block):
        c = float(np.clip(centres[min(start + block // 2, len(centres) - 1)], 60, RATE / 2.4))
        bw = c / q
        sos = butter(2, [max(c - bw / 2, 30), min(c + bw / 2, RATE / 2.1)], btype="bandpass", fs=RATE, output="sos")
        if zi is None or zi.shape[0] != sos.shape[0]:
            zi = np.zeros((sos.shape[0], 2))
        out[start:start + block], zi = sosfilt(sos, x[start:start + block], zi=zi)
    return out


def env_ad(n, attack, decay, curve=3.0):
    """Attack (s) rising with a smooth curve, then exponential decay with time constant decay (s)."""
    t = np.arange(n) / RATE
    a = np.clip(t / max(attack, 1e-4), 0, 1) ** 1.6
    d = np.exp(-np.clip(t - attack, 0, None) / max(decay, 1e-4))
    return a * d


def fade_tail(x, seconds=0.02):
    n = min(len(x), int(seconds * RATE))
    if n > 0:
        x[-n:] *= np.linspace(1, 0, n) ** 2
    return x


def chirp(f0, f1, seconds, shape=1.0):
    t = t_axis(seconds)
    f = f0 + (f1 - f0) * (t / seconds) ** shape
    return np.sin(2 * np.pi * np.cumsum(f) / RATE)


def pad(x, n):
    return np.pad(x, (0, max(0, n - len(x))))[:n]


def mix(length, *layers):
    out = np.zeros(int(round(length * RATE)))
    for offset, layer, gain in layers:
        start = int(round(offset * RATE))
        # Every layer ends with a short fade so no truncated oscillator clicks.
        seg = fade_tail(np.array(layer[: max(0, len(out) - start)], dtype=np.float64), 0.006)
        out[start:start + len(seg)] += gain * seg
    return out


def soft_clip(x, drive=1.5):
    return np.tanh(drive * x) / np.tanh(drive)


def finish(x, tail=0.015):
    x = x - np.mean(x[: min(len(x), 64)]) * 0  # keep DC handling explicit: the high-pass below removes it
    x = high(x, 30, 2)
    x = fade_tail(x, tail)
    peak = np.max(np.abs(x))
    return x * (PEAK / peak) if peak > 0 else x


# ---------------------------------------------------------------- electric (warm, crackling; approved chain A+ timing)

def crackle(rng, seconds, rate_start, rate_end, lo=1800, hi=6500, decay=None):
    """Sparse random impulses (Poisson rate falling from rate_start to rate_end per second) through a resonant band."""
    n = int(seconds * RATE)
    t = np.arange(n) / RATE
    rate = rate_start + (rate_end - rate_start) * (t / seconds)
    hits = rng.random(n) < rate / RATE
    impulses = hits * rng.uniform(0.3, 1.0, n) * rng.choice([-1, 1], n)
    body = band(impulses, lo, hi, 2) * 6
    if decay:
        body *= np.exp(-t / decay)
    return body


def buzz(f, seconds, rng):
    t = t_axis(seconds)
    jitter = 1 + 0.02 * low(rng.standard_normal(len(t)), 40) * 20
    phase = 2 * np.pi * np.cumsum(f * jitter) / RATE
    wave = np.sign(np.sin(phase)) * 0.5 + 0.5 * np.sin(2 * phase)
    return low(wave, 2400)


def zap_release(seed):
    rng = np.random.default_rng(seed)
    length = 0.26
    n = int(length * RATE)
    t = np.arange(n) / RATE
    snap = high(noise(rng, 0.008), 3000) * np.exp(-np.arange(int(0.008 * RATE)) / (0.002 * RATE))
    zip_ = chirp(700, 2600, 0.07, 0.6) * env_ad(int(0.07 * RATE), 0.003, 0.03)
    crack = crackle(rng, length, 700, 80, 2200, 7000) * np.exp(-t / 0.07)
    hum = buzz(120, length, rng) * env_ad(n, 0.002, 0.05)
    return finish(low(mix(length, (0, snap, 0.9), (0, zip_, 0.35), (0, crack, 0.55), (0, hum, 0.25)), 9500))


# ---------------------------------------------------------------- the owner's confirmation accents

def dealt_crit(seed):
    rng = np.random.default_rng(seed)
    length = 0.42
    t = t_axis(length)
    ring = sum(np.sin(2 * np.pi * 1180 * r * t) * np.exp(-t / d) * g for r, d, g in ((1, 0.16, 1), (2.76, 0.08, 0.6), (5.4, 0.04, 0.35)))
    click = high(noise(rng, 0.004), 3000) * np.linspace(1, 0, int(0.004 * RATE))
    return finish(mix(length, (0, ring, 0.6), (0, click, 0.8)))


def dealt_kill(seed):
    rng = np.random.default_rng(seed)
    length = 0.7
    n = int(length * RATE)
    t = np.arange(n) / RATE
    boom = chirp(75, 34, 0.5, 0.5) * env_ad(int(0.5 * RATE), 0.003, 0.16)
    crack = band(noise(rng, 0.06), 1200, 5000) * env_ad(int(0.06 * RATE), 0.001, 0.015)
    ring = (np.sin(2 * np.pi * 660 * t) + 0.7 * np.sin(2 * np.pi * 990 * t)) * np.exp(-t / 0.22) * np.clip(t / 0.01, 0, 1)
    return finish(soft_clip(mix(length, (0, boom, 1.0), (0, crack, 0.6), (0.01, ring, 0.22)), 1.4))


# ---------------------------------------------------------------- building blocks of the remaining sounds

def whoosh(rng, seconds, lo, hi, peak=0.02, q=1.3, decay=0.06):
    n = int(seconds * RATE)
    t = np.arange(n) / RATE
    centres = np.where(t < peak, lo + (hi - lo) * (t / max(peak, 1e-3)), hi * np.exp(-(t - peak) / (decay * 1.5)) + lo * 0.8)
    return sweep_band(noise(rng, seconds), centres, q=q) * env_ad(n, peak, decay)


def thud(f0, f1, seconds, decay):
    return chirp(f0, f1, seconds, 0.5) * env_ad(int(seconds * RATE), 0.002, decay)


def click(rng, seconds=0.004, lo=2500):
    n = int(seconds * RATE)
    return high(noise(rng, seconds), lo) * np.linspace(1, 0, n) ** 2


def cloth(rng, seconds, decay):
    return band(noise(rng, seconds), 300, 2200) * env_ad(int(seconds * RATE), 0.004, decay)


def ring(freqs, seconds, decays, gains):
    t = t_axis(seconds)
    return sum(np.sin(2 * np.pi * f * t) * np.exp(-t / d) * g for f, d, g in zip(freqs, decays, gains))


SOUNDS = {
    "dealt_crit": (dealt_crit, 111),
    "dealt_kill": (dealt_kill, 121),
    "skill_zap_1": (zap_release, 131), "skill_zap_2": (zap_release, 132),
}


def body(rng, weight=1.0):
    """The approved body-hit core: click + low thud + short tail."""
    return mix(0.3, (0, click(rng), 0.5), (0, thud(130 - 30 * weight, 50, 0.11 + 0.05 * weight, 0.03 + 0.02 * weight), 0.9),
               (0.002, low(noise(rng, 0.2), 900) * env_ad(int(0.2 * RATE), 0.004, 0.04), 0.3))


# ---------------------------------------------------------------- match start

def match_start(seed):  # the field opening: a crowd-less starting whistle with a deep hit
    rng = np.random.default_rng(seed)
    n = int(0.9 * RATE)
    t = np.arange(n) / RATE
    whistle = np.sin(2 * np.pi * np.cumsum(2900 + 120 * np.sin(2 * np.pi * 32 * t)) / RATE) * np.clip(t / 0.02, 0, 1) * np.exp(-np.clip(t - 0.35, 0, None) / 0.08)
    whistle = band(whistle + 0.15 * band(noise(rng, 0.9), 2500, 4000), 1500, 6000)
    return mix(0.95, (0, thud(70, 40, 0.4, 0.12), 0.9), (0.02, whistle, 0.45))


for _name, _make, _seed in (("match_start", match_start, 3201),):
    SOUNDS[_name] = ((lambda make: lambda seed: finish(low(make(seed), 9000, 4)))(_make), _seed)


# ---------------------------------------------------------------- match events and own moments (street, not beeps)

def spray(rng, seconds, rattle=True):
    """A spray can: a bead rattle then a pressurised hiss."""
    n = int(seconds * RATE)
    t = np.arange(n) / RATE
    hiss = band(noise(rng, seconds), 2500, 8000) * np.clip((t - 0.12) / 0.03, 0, 1) * np.exp(-np.clip(t - 0.4, 0, None) / 0.15)
    clack = np.zeros(n)
    if rattle:
        for i in range(4):
            start = int((0.02 + i * 0.028) * RATE)
            hit = ring([2400 + 300 * i, 3900], 0.03, [0.008, 0.006], [0.6, 0.3])
            clack[start:start + len(hit)] += hit[: n - start]
    return clack + 0.7 * hiss


def capture_opened(seed):  # the flagpole opening: a deep bell-iron hit and a rising crowd-less swell
    rng = np.random.default_rng(seed)
    n = int(1.2 * RATE)
    t = np.arange(n) / RATE
    bell = ring([196, 392, 588, 951], 1.2, [0.5, 0.35, 0.2, 0.12], [0.8, 0.5, 0.3, 0.2])
    swell = sweep_band(noise(rng, 1.2), 400 + 1600 * np.clip(t / 0.8, 0, 1), q=1.5) * np.clip(t / 0.6, 0, 1) * np.exp(-np.clip(t - 0.8, 0, None) / 0.15)
    return mix(1.2, (0, thud(80, 45, 0.4, 0.12), 0.8), (0, bell, 0.6), (0, swell, 0.35))


def capture_started(seed):  # someone starts spraying the flag: a can rattle and a spray burst
    rng = np.random.default_rng(seed)
    return mix(0.7, (0, spray(rng, 0.7), 1.0))


def capture_contested(seed):  # the flag contested: two tense low knocks and a broken spray
    rng = np.random.default_rng(seed)
    knock = lambda: thud(150, 80, 0.12, 0.03) + pad(click(rng, 0.004, 1500), int(0.12 * RATE))
    hiss = band(noise(rng, 0.4), 2500, 7000) * (rng.random(int(0.4 * RATE)) < 0.5) * env_ad(int(0.4 * RATE), 0.01, 0.08)
    return mix(0.6, (0, knock(), 1.0), (0.16, knock(), 0.9), (0.2, hiss, 0.4))


def level_up(seed):  # growing stronger: a warm rising major chord swell with a light sparkle on top
    rng = np.random.default_rng(seed)
    n = int(0.9 * RATE)
    t = np.arange(n) / RATE
    chord = sum(np.sin(2 * np.pi * f * t * (1 + 0.04 * np.clip(t / 0.3, 0, 1))) * g for f, g in ((262, 0.6), (330, 0.45), (392, 0.4), (523, 0.3)))
    chord *= np.clip(t / 0.18, 0, 1) * np.exp(-np.clip(t - 0.35, 0, None) / 0.2)
    sparkle = crackle(rng, 0.9, 30, 120, 4000, 9000) * np.clip((t - 0.2) / 0.2, 0, 1) * np.exp(-np.clip(t - 0.4, 0, None) / 0.2)
    return mix(0.95, (0, low(chord, 3000), 0.7), (0, sparkle, 0.25), (0, thud(110, 70, 0.15, 0.05), 0.4))


def self_death(seed):  # going down: a heavy body drop and a falling low tone
    rng = np.random.default_rng(seed)
    n = int(0.9 * RATE)
    t = np.arange(n) / RATE
    fall = np.sin(2 * np.pi * np.cumsum(180 * np.exp(-t / 0.4) + 50) / RATE) * np.clip(t / 0.02, 0, 1) * np.exp(-t / 0.35)
    return mix(0.95, (0, body(rng, 2.0), 0.9), (0, low(fall, 1200), 0.6), (0.05, cloth(rng, 0.3, 0.08), 0.4))


def self_dash(seed):  # the innate dash: a fast low rush with a sneaker squeak
    rng = np.random.default_rng(seed)
    squeak = band(chirp(1800, 2600, 0.05, 1.0) + 0.2 * np.sign(chirp(1800, 2600, 0.05, 1.0)), 1500, 5000) * env_ad(int(0.05 * RATE), 0.003, 0.012)
    return mix(0.36, (0, whoosh(rng, 0.32, 300, 1800, 0.03, 1.1, 0.07), 1.0), (0, squeak, 0.5))


for _name, _make, _seed in (("capture_opened", capture_opened, 4001), ("capture_started", capture_started, 4002),
                            ("capture_contested", capture_contested, 4003), ("level_up", level_up, 4004),
                            ("self_death", self_death, 4005), ("self_dash", self_dash, 4006)):
    SOUNDS[_name] = ((lambda make: lambda seed: finish(low(make(seed), 9000, 4)))(_make), _seed)


# ---------------------------------------------------------------- #86 placeholders: match flow, field events, turf rush,
# milestones and the build page. Synthesised stand-ins until recorded Foley and stingers replace them (same cue names).

def tick(rng, f=1900, decay=0.012):
    """A dry wood-block tick."""
    return ring([f, f * 1.63], 0.09, [decay, decay * 0.6], [1.0, 0.4]) + pad(click(rng, 0.003, 2000), int(0.09 * RATE)) * 0.5


def metal(freqs, seconds, decay):
    """A struck small metal object (coin, badge, latch): inharmonic partials."""
    return ring(freqs, seconds, [decay * (1 - 0.15 * i) for i in range(len(freqs))], [1.0 / (1 + i) for i in range(len(freqs))])


def chord(freqs, seconds, attack, release_at, release):
    t = t_axis(seconds)
    tone = sum(np.sin(2 * np.pi * f * t) * (0.6 / (1 + i)) for i, f in enumerate(freqs))
    return tone * np.clip(t / attack, 0, 1) * np.exp(-np.clip(t - release_at, 0, None) / release)


def brass(f, seconds, rng, attack=0.08, release=0.25):
    t = t_axis(seconds)
    saw = sum(np.sin(2 * np.pi * f * k * t * (1 + 0.002 * rng.standard_normal())) / k for k in range(1, 8))
    return low(saw, 1400) * np.clip(t / attack, 0, 1) * np.exp(-np.clip(t - (seconds - release), 0, None) / (release / 3))


def rustle(rng, seconds, decay, lo=1500, hi=7000):
    n = int(seconds * RATE)
    grains = band(noise(rng, seconds), lo, hi) * (rng.random(n) < 0.35)
    return low(grains, hi) * env_ad(n, 0.01, decay)


def field_start(seed):  # a later segment or the final field: two short whistle blasts over a hit
    rng = np.random.default_rng(seed)
    blast = lambda length: band(np.sin(2 * np.pi * np.cumsum(2950 + 100 * np.sin(2 * np.pi * 30 * t_axis(length))) / RATE)
                                * env_ad(int(length * RATE), 0.01, length / 2), 1500, 6000)
    return mix(0.8, (0, thud(75, 42, 0.35, 0.1), 0.9), (0.02, blast(0.14), 0.4), (0.22, blast(0.22), 0.45))


def field_ending(seed):  # the last seconds: three tightening metal taps over a rising low swell
    rng = np.random.default_rng(seed)
    t = t_axis(0.9)
    swell = low(noise(rng, 0.9), 300) * np.clip(t / 0.8, 0, 1) * 0.6
    return mix(0.95, (0, swell, 0.5), (0, metal([1400, 2240, 3700], 0.2, 0.05), 0.6),
               (0.22, metal([1500, 2400, 3900], 0.2, 0.05), 0.65), (0.4, metal([1650, 2640, 4300], 0.25, 0.06), 0.75))


def rest_start(seed):  # a rest begins: a soft falling bell triad and a breath of air
    rng = np.random.default_rng(seed)
    bell = lambda f: ring([f, f * 2.01, f * 3.2], 0.9, [0.4, 0.2, 0.1], [0.6, 0.3, 0.15])
    return mix(1.1, (0, bell(784), 0.5), (0.14, bell(659), 0.5), (0.28, bell(523), 0.55),
               (0, whoosh(rng, 0.6, 300, 1200, 0.2, 1.2, 0.2), 0.2))


def countdown_tick(seed):
    return tick(np.random.default_rng(seed))


def airdrop_announce(seed):  # 天降外卖 announced: a delivery bicycle bell, twice
    ding = lambda: metal([2150, 2930, 5200], 0.35, 0.12)
    return mix(0.6, (0, ding(), 0.8), (0.16, ding(), 0.8))


def airdrop_land(seed):  # the drop lands: a heavy box thump and a bag settling
    rng = np.random.default_rng(seed)
    return mix(0.6, (0, body(rng, 1.6), 1.0), (0.02, rustle(rng, 0.4, 0.1), 0.5))


def airdrop_claim(seed):  # the drop claimed: a bag snatched and a bright pluck
    rng = np.random.default_rng(seed)
    return mix(0.45, (0, rustle(rng, 0.25, 0.05), 0.8), (0.05, metal([1320, 1980], 0.3, 0.08), 0.5))


def camp_marked(seed):  # a camp marked: a low marker thunk with a rising air
    rng = np.random.default_rng(seed)
    return mix(0.6, (0, thud(160, 90, 0.2, 0.05), 0.9), (0.03, whoosh(rng, 0.5, 300, 2500, 0.3, 1.4, 0.08), 0.4))


def camp_first_clear(seed):  # a marked camp cleared first: a short two-note brass lift
    rng = np.random.default_rng(seed)
    return mix(0.7, (0, brass(196, 0.22, rng), 0.7), (0.16, brass(294, 0.45, rng), 0.8))


def capture_done(seed):  # a mini flag or arena won: a long spray burst capped by an iron bell
    rng = np.random.default_rng(seed)
    return mix(1.1, (0, spray(rng, 0.6), 0.8), (0.45, ring([196, 392, 588], 0.6, [0.35, 0.22, 0.12], [0.8, 0.5, 0.3]), 0.6))


def locker_open(seed):  # a delivery locker opened: a latch clack and a short metal door swing
    rng = np.random.default_rng(seed)
    creak = band(np.sign(chirp(220, 160, 0.25, 1.0)) * 0.3 + noise(rng, 0.25) * 0.05, 400, 2500) * env_ad(int(0.25 * RATE), 0.02, 0.08)
    return mix(0.45, (0, metal([900, 2300, 3800], 0.1, 0.02), 0.9), (0.05, creak, 0.5), (0.02, thud(200, 120, 0.1, 0.03), 0.4))


def hot_search(seed, self_named):  # 上热搜: a social buzz of two muffled chimes; the own naming adds a low warning thud
    rng = np.random.default_rng(seed)
    chime = lambda f: low(ring([f, f * 1.5], 0.3, [0.09, 0.06], [0.8, 0.4]), 4000)
    layers = [(0, chime(1046), 0.6), (0.11, chime(1318), 0.6), (0, crackle(rng, 0.5, 200, 20, 3000, 8000), 0.15)]
    if self_named:
        layers.append((0.0, thud(90, 50, 0.4, 0.12), 0.8))
    return mix(0.55, *layers)


def boss_appear(seed):  # 画饼老板 appears: a low brass swell over a heavy step
    rng = np.random.default_rng(seed)
    return mix(1.2, (0, thud(65, 38, 0.5, 0.15), 0.9), (0.05, brass(98, 1.1, rng, 0.25, 0.3), 0.7), (0.05, brass(147, 1.1, rng, 0.3, 0.3), 0.4))


def boss_down(seed):  # the boss killed: a big falling boom and a broken brass note
    rng = np.random.default_rng(seed)
    t = t_axis(1.0)
    fall = np.sin(2 * np.pi * np.cumsum(140 * np.exp(-t / 0.3) + 35) / RATE) * np.exp(-t / 0.4)
    return mix(1.05, (0, body(rng, 2.5), 0.9), (0, low(fall, 900), 0.7), (0.05, brass(147, 0.4, rng, 0.02, 0.3), 0.4))


def boss_leave(seed):  # the boss leaves: a receding whoosh and a fading low note
    rng = np.random.default_rng(seed)
    return mix(1.0, (0, whoosh(rng, 0.9, 1500, 300, 0.05, 1.2, 0.35), 0.7), (0, brass(110, 0.9, rng, 0.05, 0.7), 0.4))


def turf_unlock(seed):  # the first turf opens: a metal shutter rolling up and a hit
    rng = np.random.default_rng(seed)
    t = t_axis(0.8)
    roll = band(crackle(rng, 0.8, 260, 420, 700, 3500), 500, 4000) * np.clip(t / 0.05, 0, 1) * np.exp(-np.clip(t - 0.6, 0, None) / 0.05)
    return mix(0.95, (0, roll, 0.6), (0.65, thud(110, 60, 0.3, 0.08), 0.9), (0.65, metal([700, 1150, 1900], 0.3, 0.08), 0.4))


def turf_captured(seed):  # a turf changes owner: a fresh spray burst and an iron hit
    rng = np.random.default_rng(seed)
    return mix(0.9, (0, spray(rng, 0.45, rattle=False), 0.8), (0.3, ring([233, 466, 700], 0.55, [0.3, 0.18, 0.1], [0.8, 0.5, 0.3]), 0.6),
               (0.3, thud(90, 50, 0.3, 0.08), 0.6))


def badge_produced(seed):  # an emblem minted: a coin clink and a rising shimmer
    rng = np.random.default_rng(seed)
    t = t_axis(0.7)
    shimmer = crackle(rng, 0.7, 40, 200, 5000, 10000) * np.clip(t / 0.4, 0, 1) * np.exp(-np.clip(t - 0.45, 0, None) / 0.1)
    return mix(0.75, (0, metal([3200, 4700, 7100], 0.4, 0.12), 0.7), (0, shimmer, 0.3), (0, chord([523, 784], 0.7, 0.2, 0.4, 0.1), 0.25))


def badge_pickup(seed):  # an emblem picked up: a quick double clink
    return mix(0.35, (0, metal([3000, 4500, 6900], 0.2, 0.06), 0.8), (0.05, metal([3400, 5100], 0.25, 0.07), 0.6))


def badge_drop(seed):  # an emblem dropped: bounces on the street
    out = [(0.0, metal([2600, 3900, 6100], 0.25, 0.05), 0.9)]
    for i, at in enumerate((0.13, 0.22, 0.28, 0.32)):
        out.append((at, metal([2600 + 80 * i, 3900], 0.12, 0.025), 0.6 * 0.7 ** i))
    return mix(0.5, *out)


def deliver_start(seed):  # a delivery read starts: a soft rising sweep
    t = t_axis(0.45)
    sweep = np.sin(2 * np.pi * np.cumsum(330 + 330 * (t / 0.45) ** 1.5) / RATE) * env_ad(len(t), 0.05, 0.2)
    return mix(0.5, (0, low(sweep, 3000), 0.7), (0, tick(np.random.default_rng(seed), 1500), 0.3))


def deliver_break(seed):  # a delivery read broken: a falling chirp and a dull knock
    t = t_axis(0.3)
    fall = np.sin(2 * np.pi * np.cumsum(700 * np.exp(-t / 0.12) + 150) / RATE) * env_ad(len(t), 0.005, 0.08)
    return mix(0.35, (0, fall, 0.7), (0, thud(180, 90, 0.12, 0.03), 0.6))


def delivered(seed):  # a point delivered: a register-bell ding over a thump
    return mix(0.8, (0, metal([1760, 2640, 4400], 0.7, 0.25), 0.7), (0, thud(100, 55, 0.3, 0.08), 0.7),
               (0.05, chord([523, 659, 784], 0.6, 0.02, 0.2, 0.15), 0.3))


def match_point(seed):  # 赛点: a heavy hit, a high ring and a tense rising air
    rng = np.random.default_rng(seed)
    return mix(1.2, (0, thud(60, 35, 0.6, 0.18), 1.0), (0, ring([880, 1320, 2200], 1.0, [0.5, 0.3, 0.15], [0.6, 0.35, 0.2]), 0.4),
               (0, whoosh(rng, 1.1, 400, 3000, 0.9, 1.3, 0.1), 0.35))


def self_assist(seed):  # the own assist: a single clap and a small ring
    rng = np.random.default_rng(seed)
    clap = band(noise(rng, 0.05), 900, 4000) * env_ad(int(0.05 * RATE), 0.001, 0.012)
    return mix(0.35, (0, clap, 0.9), (0.01, metal([1568, 2350], 0.3, 0.08), 0.35))


def milestone(seed, tier):  # a stat milestone tier opened: a wider, higher chord for each tier
    rng = np.random.default_rng(seed)
    root = (262, 330, 392)[tier - 1]
    freqs = [root, root * 1.25, root * 1.5] + ([root * 2] if tier >= 2 else []) + ([root * 2.5] if tier >= 3 else [])
    length = 0.7 + 0.15 * tier
    t = t_axis(length)
    sparkle = crackle(rng, length, 20 + 40 * tier, 120, 4000, 9000) * np.clip((t - 0.15) / 0.2, 0, 1) * np.exp(-np.clip(t - 0.4, 0, None) / 0.2)
    return mix(length + 0.05, (0, low(chord(freqs, length, 0.12, 0.35, 0.2), 3500), 0.7), (0, sparkle, 0.2 + 0.05 * tier),
               (0, thud(120, 70, 0.15, 0.05), 0.4))


def milestone_lost(seed):  # a tier lost: a short falling minor third
    return mix(0.6, (0, low(chord([392, 466], 0.3, 0.02, 0.15, 0.08), 2500), 0.7), (0.15, low(chord([330, 392], 0.4, 0.02, 0.2, 0.1), 2500), 0.7))


def card_flick(rng, seconds=0.06):
    return band(noise(rng, seconds), 1200, 6000) * env_ad(int(seconds * RATE), 0.002, seconds / 4)


def ui_stash(seed):  # an offer set aside: a card slid along the table
    rng = np.random.default_rng(seed)
    return mix(0.22, (0, whoosh(rng, 0.2, 1500, 5000, 0.04, 1.2, 0.05), 0.8), (0.15, click(rng, 0.003, 2500), 0.3))


def ui_sell(seed):  # cards sold for points: a card flick and two coins
    rng = np.random.default_rng(seed)
    return mix(0.35, (0, card_flick(rng), 0.7), (0.06, metal([3300, 4900], 0.2, 0.05), 0.5), (0.13, metal([3600, 5300], 0.2, 0.05), 0.45))


def ui_trade_in(seed):  # three cards traded: a quick riffle
    rng = np.random.default_rng(seed)
    return mix(0.3, *[(0.035 * i, card_flick(rng, 0.04), 0.7) for i in range(5)])


def ui_buy(seed):  # a shop buy: a coin dropped on the counter and a click
    rng = np.random.default_rng(seed)
    return mix(0.3, (0, metal([2900, 4300, 6600], 0.25, 0.06), 0.8), (0.02, click(rng, 0.004, 1800), 0.4))


def ui_shop_refresh(seed):  # the shelf refreshed: a short shutter rattle
    rng = np.random.default_rng(seed)
    return mix(0.3, (0, band(crackle(rng, 0.25, 300, 250, 800, 3500), 600, 4000) * env_ad(int(0.25 * RATE), 0.01, 0.07), 0.8))


def ui_undo(seed):  # an undo: a reversed swish
    rng = np.random.default_rng(seed)
    return mix(0.22, (0, whoosh(rng, 0.2, 800, 4000, 0.04, 1.3, 0.05)[::-1].copy(), 0.8))


def ui_wash(seed):  # points washed back: a falling airy sweep
    rng = np.random.default_rng(seed)
    return mix(0.4, (0, whoosh(rng, 0.38, 4000, 600, 0.03, 1.2, 0.12), 0.8))


def ui_swap_card(seed):  # a delivery card face swapped: a card flipped over
    rng = np.random.default_rng(seed)
    return mix(0.15, (0, card_flick(rng, 0.04), 0.7), (0.05, click(rng, 0.003, 2200), 0.5), (0.07, card_flick(rng, 0.05), 0.5))


def ui_toggle_attack(seed):  # the attack toggle: a heavy switch clack
    rng = np.random.default_rng(seed)
    return mix(0.12, (0, thud(320, 180, 0.06, 0.015), 0.7), (0, click(rng, 0.003, 1500), 0.6))


def ui_radial(seed, opening):  # the hold-C ring: a short soft sweep up (open) or down (close)
    rng = np.random.default_rng(seed)
    lo, hi = (900, 3200) if opening else (3200, 900)
    return mix(0.14, (0, whoosh(rng, 0.12, lo, hi, 0.04, 1.6, 0.03), 0.6))


def ui_tab(seed):  # a page tab: a dry paper tick
    rng = np.random.default_rng(seed)
    return mix(0.05, (0, card_flick(rng, 0.03), 0.7), (0, click(rng, 0.002, 3000), 0.4))


def ui_ready(seed):  # ready confirmed: a two-tone snap
    return mix(0.22, (0, metal([1320, 1980], 0.1, 0.03), 0.6), (0.06, metal([1760, 2640], 0.15, 0.04), 0.6))


def ui_scoreboard(seed):  # the scoreboard shown: a board flipping up
    rng = np.random.default_rng(seed)
    return mix(0.18, (0, whoosh(rng, 0.15, 600, 2500, 0.05, 1.3, 0.04), 0.6), (0.1, thud(260, 160, 0.06, 0.015), 0.4))


def ui_menu_open(seed):  # the in-match menu: a soft paper whoosh
    rng = np.random.default_rng(seed)
    return mix(0.25, (0, whoosh(rng, 0.22, 500, 2000, 0.06, 1.2, 0.07), 0.6))


def ui_lobby(seed, joining):  # someone joins (rising) or leaves (falling) the room: a soft two-note door chime
    first, second = (659, 880) if joining else (880, 659)
    return mix(0.5, (0, ring([first, first * 2], 0.4, [0.15, 0.08], [0.6, 0.2]), 0.6), (0.12, ring([second, second * 2], 0.4, [0.18, 0.09], [0.6, 0.2]), 0.6))


for _name, _make, _seed in (
        ("field_start", field_start, 5001), ("field_ending", field_ending, 5002), ("rest_start", rest_start, 5003),
        ("countdown_tick", countdown_tick, 5004), ("airdrop_announce", airdrop_announce, 5005), ("airdrop_land", airdrop_land, 5006),
        ("airdrop_claim", airdrop_claim, 5007), ("camp_marked", camp_marked, 5008), ("camp_first_clear", camp_first_clear, 5009),
        ("capture_done", capture_done, 5010), ("locker_open", locker_open, 5011),
        ("hot_search_new", lambda s: hot_search(s, False), 5012), ("hot_search_self", lambda s: hot_search(s, True), 5013),
        ("boss_appear", boss_appear, 5014), ("boss_down", boss_down, 5015), ("boss_leave", boss_leave, 5016),
        ("turf_unlock", turf_unlock, 5101), ("turf_captured", turf_captured, 5102), ("badge_produced", badge_produced, 5103),
        ("badge_pickup", badge_pickup, 5104), ("badge_drop", badge_drop, 5105), ("deliver_start", deliver_start, 5106),
        ("deliver_break", deliver_break, 5107), ("delivered", delivered, 5108), ("match_point", match_point, 5109),
        ("self_assist", self_assist, 5110),
        ("milestone_tier1", lambda s: milestone(s, 1), 5201), ("milestone_tier2", lambda s: milestone(s, 2), 5202),
        ("milestone_tier3", lambda s: milestone(s, 3), 5203), ("milestone_lost", milestone_lost, 5204),
        ("ui_stash", ui_stash, 5301), ("ui_sell", ui_sell, 5302), ("ui_trade_in", ui_trade_in, 5303), ("ui_buy", ui_buy, 5304),
        ("ui_shop_refresh", ui_shop_refresh, 5305), ("ui_undo", ui_undo, 5306), ("ui_wash", ui_wash, 5307),
        ("ui_swap_card", ui_swap_card, 5308), ("ui_toggle_attack", ui_toggle_attack, 5309),
        ("ui_radial_open", lambda s: ui_radial(s, True), 5310), ("ui_radial_close", lambda s: ui_radial(s, False), 5311),
        ("ui_tab", ui_tab, 5312), ("ui_ready", ui_ready, 5313), ("ui_scoreboard", ui_scoreboard, 5314),
        ("ui_menu_open", ui_menu_open, 5315), ("ui_lobby_join", lambda s: ui_lobby(s, True), 5316),
        ("ui_lobby_leave", lambda s: ui_lobby(s, False), 5317)):
    SOUNDS[_name] = ((lambda make: lambda seed: finish(low(make(seed), 9000, 4)))(_make), _seed)


# ---------------------------------------------------------------- #86 placeholders: body and world moments, ground state
# edges, growth and field moments, camp members, own pickups, Turf Rush notices and the seat feed.

def rising(f0, f1, seconds):
    """A sine gliding linearly from f0 to f1."""
    t = t_axis(seconds)
    return np.sin(2 * np.pi * np.cumsum(f0 + (f1 - f0) * t / seconds) / RATE)


def hit_chill(seed):  # a chill hit: a body blow cracking ice, a glassy ring and a cold hiss
    rng = np.random.default_rng(seed)
    hiss = band(noise(rng, 0.3), 4000, 11000) * env_ad(int(0.3 * RATE), 0.004, 0.08)
    return mix(0.4, (0, body(rng, 0.8), 0.8), (0, crackle(rng, 0.12, 900, 300, 3000, 9000, 0.04), 0.5),
               (0.003, metal([2900 * rng.uniform(0.95, 1.05), 4300, 6100, 8200], 0.35, 0.06), 0.35), (0, hiss, 0.3))


def hit_rot(seed):  # a rot hit: a body blow into a wet squelch and two small bubbles
    rng = np.random.default_rng(seed)
    n = int(0.25 * RATE)
    squelch = sweep_band(noise(rng, 0.25), 1300 * np.exp(-np.arange(n) / (0.05 * RATE)) + 250, q=2.2) * env_ad(n, 0.004, 0.07)
    pops = [(0.06 + 0.07 * i, rising(300 + 120 * i, 700 + 150 * i, 0.04) * env_ad(int(0.04 * RATE), 0.002, 0.01), 0.35) for i in range(2)]
    return mix(0.4, (0, body(rng, 1.0), 0.8), (0.004, squelch, 0.9), *pops)


def dash_other(seed):  # another body's dash: a low rush with a cloth flap
    rng = np.random.default_rng(seed)
    return mix(0.36, (0, whoosh(rng, 0.32, 250, 1500, 0.03, 1.1, 0.07), 1.0), (0.01, cloth(rng, 0.1, 0.025), 0.4))


def control_applied(seed):  # a hard control: a chain clank, a dull lock and a short low buzz
    rng = np.random.default_rng(seed)
    hum = buzz(110 * rng.uniform(0.97, 1.03), 0.3, rng) * env_ad(int(0.3 * RATE), 0.01, 0.09)
    return mix(0.4, (0, metal([620, 930, 1460, 2210], 0.3, 0.06), 0.7), (0, thud(95, 50, 0.2, 0.05), 0.7), (0.02, hum, 0.35))


def shield_gain(seed):  # a shield up: a rising air into a bright fifth and a light clink
    rng = np.random.default_rng(seed)
    return mix(0.6, (0, whoosh(rng, 0.3, 800, 4000, 0.25, 1.4, 0.05), 0.5), (0.18, chord([523, 784, 1046], 0.4, 0.04, 0.15, 0.1), 0.45),
               (0.2, metal([2600, 3900], 0.25, 0.06), 0.3))


def heal_burst(seed):  # a heal: a warm rising triad with a sparkle
    rng = np.random.default_rng(seed)
    t = t_axis(0.7)
    sparkle = crackle(rng, 0.7, 60, 150, 4000, 9000) * np.clip(t / 0.25, 0, 1) * np.exp(-np.clip(t - 0.3, 0, None) / 0.12)
    return mix(0.75, (0, low(chord([392, 494, 587, 784], 0.7, 0.1, 0.3, 0.15), 3500), 0.6), (0, sparkle, 0.25))


def protection_end(seed):  # the respawn protection ends: a bubble popping and its air falling away
    rng = np.random.default_rng(seed)
    pop = chirp(1500, 500, 0.12, 0.6) * env_ad(int(0.12 * RATE), 0.002, 0.04)
    return mix(0.4, (0, click(rng, 0.003, 3000), 0.5), (0, pop, 0.6), (0.02, whoosh(rng, 0.3, 2500, 600, 0.02, 1.3, 0.08), 0.35))


def ui_slot_ready(seed):  # a skill slot ready again: a short bright glint
    return mix(0.2, (0, metal([2093, 3136, 4186], 0.18, 0.04), 0.7))


def drip(f):
    return ring([f, f * 1.5], 0.08, [0.02, 0.01], [1.0, 0.4])


def ground_start(seed, kind):  # a ground state freshly laid, told by what it is made of
    rng = np.random.default_rng(seed)
    if kind == "puddle":  # a splash and two drips
        splash = band(noise(rng, 0.3), 500, 3500) * env_ad(int(0.3 * RATE), 0.004, 0.07)
        return mix(0.5, (0, splash, 0.8), (0.18, drip(1400), 0.3), (0.3, drip(1250), 0.25))
    if kind == "ice":  # ice spreading: a growing crackle and a tinkle
        return mix(0.55, (0, crackle(rng, 0.45, 300, 900, 2500, 9000), 0.5), (0.3, metal([3500, 5200, 7400], 0.25, 0.05), 0.3))
    if kind == "fire":  # catching: a low whoomph and crackle
        return mix(0.6, (0, whoosh(rng, 0.45, 150, 900, 0.08, 1.0, 0.12), 1.0), (0.05, crackle(rng, 0.5, 120, 30, 1500, 6000, 0.2), 0.4))
    if kind == "miasma":  # gas let out: a low hiss swelling and a bubble
        gas = band(noise(rng, 0.55), 90, 700) * env_ad(int(0.55 * RATE), 0.12, 0.15)
        return mix(0.6, (0, gas, 1.0), (0.2, rising(180, 360, 0.05) * env_ad(int(0.05 * RATE), 0.003, 0.012), 0.4))
    t = t_axis(0.4)  # field: powering up, a rising buzz with sparks
    rise = np.sign(np.sin(2 * np.pi * np.cumsum(70 + 110 * (t / 0.4)) / RATE)) * env_ad(len(t), 0.25, 0.08)
    return mix(0.45, (0, low(rise, 2200), 0.6), (0.05, crackle(rng, 0.35, 100, 400, 2000, 8000), 0.4))


def ground_stop(seed, kind):  # a ground state running out
    rng = np.random.default_rng(seed)
    if kind == "puddle":  # draining: a falling gurgle
        n = int(0.35 * RATE)
        return mix(0.4, (0, sweep_band(noise(rng, 0.35), 900 * np.exp(-np.arange(n) / (0.15 * RATE)) + 200, q=3.0) * env_ad(n, 0.02, 0.1), 1.0))
    if kind == "ice":  # thawing: a thin last crack and a drip
        return mix(0.4, (0, crackle(rng, 0.15, 200, 40, 3000, 8000, 0.05), 0.5), (0.18, drip(1300), 0.3))
    if kind == "fire":  # going out: a hiss and a fizz
        return mix(0.5, (0, band(noise(rng, 0.45), 2500, 9000) * env_ad(int(0.45 * RATE), 0.01, 0.12), 0.6),
                   (0, crackle(rng, 0.3, 80, 5, 1500, 5000, 0.1), 0.3))
    if kind == "miasma":  # dispersing: a falling soft air
        return mix(0.5, (0, whoosh(rng, 0.45, 1200, 200, 0.02, 1.2, 0.14), 0.6))
    t = t_axis(0.35)  # field: powering down, a falling buzz
    fall = np.sign(np.sin(2 * np.pi * np.cumsum(180 * np.exp(-t / 0.15) + 40) / RATE)) * env_ad(len(t), 0.005, 0.1)
    return mix(0.4, (0, low(fall, 2000), 0.6))


def ui_point_gain(seed):  # +N points fly in: two quick rising ticks
    rng = np.random.default_rng(seed)
    return mix(0.15, (0, tick(rng, 1500, 0.01), 0.6), (0.05, tick(rng, 2200, 0.01), 0.6))


def ui_slot_unlock(seed):  # a Q/W/E slot opening: a latch released and a small rising fifth
    rng = np.random.default_rng(seed)
    return mix(0.55, (0, metal([1900, 2850], 0.12, 0.02), 0.6), (0.03, click(rng, 0.004, 2000), 0.4),
               (0.08, chord([659, 988], 0.45, 0.02, 0.15, 0.12), 0.45))


def vendor_use(seed):  # the peddler's deal: a counter bell, a drawer and two coins
    rng = np.random.default_rng(seed)
    bell = 2200 * rng.uniform(0.96, 1.04)
    return mix(0.7, (0, metal([bell, bell * 1.5, bell * 2.32], 0.5, 0.18), 0.6), (0.12, thud(160, 90, 0.12, 0.03), 0.5),
               (0.25, metal([3300, 4900], 0.2, 0.05), 0.4), (0.32, metal([3600, 5300], 0.2, 0.05), 0.35))


def bounty_claim(seed):  # a bounty claimed: a heavy hit and a two-note brass lift
    rng = np.random.default_rng(seed)
    return mix(1.0, (0, thud(70, 40, 0.4, 0.12), 0.8), (0.03, brass(392, 0.25, rng, 0.03, 0.1), 0.45), (0.25, brass(523, 0.6, rng, 0.03, 0.3), 0.5))


def growl(rng, seconds, f):
    t = t_axis(seconds)
    vib = 1 + 0.05 * np.sin(2 * np.pi * 7 * t) + 0.6 * low(rng.standard_normal(len(t)), 30)
    return low(np.sign(np.sin(2 * np.pi * np.cumsum(f * vib) / RATE)) * 0.6 + band(noise(rng, seconds), 200, 1200) * 0.6, 1600)


def mob_aggro(seed):  # a camp member turns on the player: a rising growl and a stamp
    rng = np.random.default_rng(seed)
    t = t_axis(0.5)
    roar = growl(rng, 0.5, 85 * rng.uniform(0.9, 1.1)) * np.clip(t / 0.2, 0, 1) * np.exp(-np.clip(t - 0.35, 0, None) / 0.05)
    return mix(0.55, (0, roar, 0.7), (0.02, thud(110, 55, 0.2, 0.05), 0.6))


def mob_death(seed):  # a camp member knocked out: a falling grunt and a heavy body drop
    rng = np.random.default_rng(seed)
    t = t_axis(0.35)
    grunt = low(np.sign(np.sin(2 * np.pi * np.cumsum(140 * rng.uniform(0.9, 1.1) * np.exp(-t / 0.2) + 60) / RATE)), 1200) * env_ad(len(t), 0.01, 0.1)
    return mix(0.7, (0, grunt, 0.5), (0.2, body(rng, 1.4), 0.9), (0.22, low(noise(rng, 0.3), 500) * env_ad(int(0.3 * RATE), 0.01, 0.08), 0.4))


def mob_reset(seed):  # a camp member walks home: a short huff and two steps
    rng = np.random.default_rng(seed)
    huff = band(noise(rng, 0.2), 300, 1800) * env_ad(int(0.2 * RATE), 0.02, 0.05)
    return mix(0.6, (0, huff, 0.6), (0.2, thud(140, 80, 0.08, 0.02), 0.5), (0.4, thud(150, 85, 0.08, 0.02), 0.45))


def pickup_pack(seed):  # a health pack picked up: a bag grabbed and a bright pop
    rng = np.random.default_rng(seed)
    pop = rising(500, 1300, 0.06) * env_ad(int(0.06 * RATE), 0.002, 0.02)
    return mix(0.4, (0, cloth(rng, 0.12, 0.03), 0.6), (0.06, pop, 0.5), (0.1, ring([1568, 2350], 0.25, [0.08, 0.04], [0.6, 0.3]), 0.3))


def milestone_takeover(seed):  # 接盘: a swipe and a rising chord
    rng = np.random.default_rng(seed)
    return mix(0.7, (0, whoosh(rng, 0.25, 600, 3500, 0.12, 1.3, 0.05), 0.6), (0.15, low(chord([440, 554, 659], 0.5, 0.03, 0.2, 0.12), 3000), 0.5))


def milestone_pick_knock(seed):  # 掏兜: a knock and an emblem popping loose
    rng = np.random.default_rng(seed)
    return mix(0.5, (0, body(rng, 0.6), 0.7), (0.05, metal([2800, 4200, 6500], 0.3, 0.07), 0.5), (0.18, metal([2600, 3900], 0.15, 0.03), 0.3))


def milestone_shield_break(seed):  # the hold shield broken: a glassy shatter falling away
    rng = np.random.default_rng(seed)
    return mix(0.5, (0, crackle(rng, 0.35, 1500, 100, 3000, 10000, 0.1), 0.6), (0, metal([3100, 4700, 6900, 9100], 0.35, 0.05), 0.4),
               (0, thud(220, 110, 0.1, 0.03), 0.4))


def ui_net_drop(seed):  # a seat left or dropped: a falling two-tone
    return mix(0.4, (0, ring([880, 1760], 0.2, [0.06, 0.03], [0.6, 0.2]), 0.6), (0.12, ring([587, 1174], 0.25, [0.08, 0.04], [0.6, 0.2]), 0.6))


GROUND_KINDS = ("puddle", "ice", "fire", "miasma", "field")
for _name, _make, _seed in (
        ("hit_chill", hit_chill, 5401), ("hit_rot", hit_rot, 5402), ("dash_other", dash_other, 5403),
        ("control_applied", control_applied, 5404), ("shield_gain", shield_gain, 5405), ("heal_burst", heal_burst, 5406),
        ("protection_end", protection_end, 5407), ("ui_slot_ready", ui_slot_ready, 5408),
        *[(f"ground_{kind}_start", (lambda kind: lambda s: ground_start(s, kind))(kind), 5410 + 2 * i) for i, kind in enumerate(GROUND_KINDS)],
        *[(f"ground_{kind}_stop", (lambda kind: lambda s: ground_stop(s, kind))(kind), 5411 + 2 * i) for i, kind in enumerate(GROUND_KINDS)],
        ("ui_point_gain", ui_point_gain, 5421), ("ui_slot_unlock", ui_slot_unlock, 5422), ("vendor_use", vendor_use, 5423),
        ("bounty_claim", bounty_claim, 5424), ("mob_aggro", mob_aggro, 5425), ("mob_death", mob_death, 5426),
        ("mob_reset", mob_reset, 5427), ("pickup_pack", pickup_pack, 5428), ("milestone_takeover", milestone_takeover, 5429),
        ("milestone_pick_knock", milestone_pick_knock, 5430), ("milestone_shield_break", milestone_shield_break, 5431),
        ("ui_net_drop", ui_net_drop, 5432)):
    SOUNDS[_name] = ((lambda make: lambda seed: finish(low(make(seed), 9000, 4)))(_make), _seed)


# Further takes of the #86 placeholders (the audio list's take count per trigger): take k is the same recipe at another
# seed, resampled a little higher or lower so repeats do not read as one sample. Written as <name>_<k>.wav; take 1 keeps
# its name.
TAKE_RATIOS = {2: 1.04, 3: 0.96}
EXTRA_TAKES = {
    **{name: 2 for name in ("field_start", "field_ending", "rest_start", "airdrop_announce", "airdrop_land", "airdrop_claim",
                            "camp_marked", "camp_first_clear", "capture_done", "locker_open", "hot_search_new", "hot_search_self",
                            "boss_appear", "boss_down", "boss_leave", "turf_unlock", "badge_produced", "deliver_break",
                            "match_point", "self_assist", "shield_gain", "heal_burst", "protection_end", "vendor_use",
                            "bounty_claim", "mob_reset", "pickup_pack", "milestone_takeover", "milestone_pick_knock",
                            "milestone_shield_break")},
    **{name: 3 for name in ("turf_captured", "badge_pickup", "badge_drop", "delivered", "hit_chill", "hit_rot", "dash_other",
                            "control_applied", "mob_aggro", "mob_death")},
}


def retake(make, ratio):
    return lambda seed: finish(resample_poly(make(seed), int(round(1000 / ratio)), 1000))


for _name, _count in EXTRA_TAKES.items():
    _make, _seed = SOUNDS[_name]
    for _take in range(2, _count + 1):
        SOUNDS[f"{_name}_{_take}"] = (retake(_make, TAKE_RATIOS[_take]), _seed + 1000 * (_take - 1))


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--only", default="", help="write only the sounds whose name contains this text")
    args = parser.parse_args()
    for name, (make, seed) in SOUNDS.items():
        if args.only and args.only not in name:
            continue
        samples = make(seed)
        soundfile.write(OUT / f"{name}.wav", samples.astype(np.float64), RATE, subtype="PCM_16")
        print(f"{name:<20} {len(samples) / RATE * 1000:6.0f} ms")


if __name__ == "__main__":
    main()
