#!/usr/bin/env python3
"""Generate the game's original, dependency-free PCM sound effects.

Every effect is long enough and normalized to a per-effect target peak so it is
clearly audible on the board's small speaker. game_over keeps its original
three-note descending motif and its original (lower) level.
"""

import math
import random
import struct
import wave
from pathlib import Path


SAMPLE_RATE = 22050
OUTPUT_DIR = Path(__file__).resolve().parent
random.seed(20261225)


def envelope(index, count, decay, attack=0.003, release=0.010):
    time = index / SAMPLE_RATE
    duration = count / SAMPLE_RATE
    rise = min(1.0, time / attack) if attack > 0.0 else 1.0
    fall = min(1.0, (duration - time) / release) if release > 0.0 else 1.0
    return rise * max(0.0, fall) * math.exp(-decay * time / max(duration, 1e-6))


def tone(start_hz, end_hz, duration, waveform="sine", decay=3.0, volume=0.5,
         noise=0.0, attack=0.003, release=0.010,
         vibrato_hz=0.0, vibrato_depth=0.0):
    count = int(SAMPLE_RATE * duration)
    phase = 0.0
    samples = []
    for index in range(count):
        fraction = index / count
        frequency = start_hz + (end_hz - start_hz) * fraction
        if vibrato_depth > 0.0:
            frequency *= 1.0 + vibrato_depth * math.sin(
                2.0 * math.pi * vibrato_hz * index / SAMPLE_RATE)
        phase += 2.0 * math.pi * frequency / SAMPLE_RATE
        if waveform == "square":
            value = 1.0 if math.sin(phase) >= 0 else -1.0
        elif waveform == "saw":
            value = 2.0 * ((phase / (2.0 * math.pi)) % 1.0) - 1.0
        else:
            value = math.sin(phase)
        if noise > 0.0:
            value = value * (1.0 - noise) + random.uniform(-1.0, 1.0) * noise
        samples.append(value * volume * envelope(index, count, decay, attack, release))
    return samples


def noise_burst(duration, decay=5.0, volume=0.7, low_pass=0.0,
                attack=0.003, release=0.010):
    count = int(SAMPLE_RATE * duration)
    previous = 0.0
    samples = []
    for index in range(count):
        previous = previous * low_pass + random.uniform(-1.0, 1.0) * (1.0 - low_pass)
        samples.append(previous * volume * envelope(index, count, decay, attack, release))
    return samples


def sequence(*parts):
    """Play parts one after another."""
    return [sample for part in parts for sample in part]


def mix(*parts):
    """Play parts at the same time (summed, shorter parts padded with silence)."""
    length = max(len(part) for part in parts)
    output = [0.0] * length
    for part in parts:
        for index, sample in enumerate(part):
            output[index] += sample
    return output


def bell(hz, duration, decay=3.0, sine=0.55, square=0.28):
    """Bright two-layer note (sine body + square edge) for UI sounds."""
    return mix(
        tone(hz, hz, duration, "sine", decay, sine),
        tone(hz, hz, duration, "square", decay * 1.1, square),
    )


def write_wav(filename, samples, peak):
    current = max((abs(sample) for sample in samples), default=0.0)
    gain = peak / current if current > 1e-9 else 0.0
    scaled = [sample * gain for sample in samples]
    pcm = b"".join(
        struct.pack("<h", max(-32768, min(32767, int(sample * 32767))))
        for sample in scaled
    )
    with wave.open(str(OUTPUT_DIR / filename), "wb") as output:
        output.setnchannels(1)
        output.setsampwidth(2)
        output.setframerate(SAMPLE_RATE)
        output.writeframes(pcm)
    rms = math.sqrt(sum(sample * sample for sample in scaled) / max(len(scaled), 1))
    print(f"{filename}: {len(samples) / SAMPLE_RATE:.2f}s peak={peak:.2f} rms={rms:.2f}")


# filename -> (samples factory, target peak). UI sounds stay slightly softer
# than gameplay sounds, but every effect is far louder than the old blips.
EFFECTS = {
    "shoot.wav": (
        lambda: mix(
            tone(1250, 320, 0.11, "square", 2.6, 0.55),
            tone(900, 240, 0.11, "saw", 2.6, 0.40),
            noise_burst(0.03, 9.0, 0.35, 0.25),
        ), 0.95),
    "enemy_shoot.wav": (
        lambda: mix(
            tone(620, 170, 0.18, "saw", 2.4, 0.60),
            tone(420, 110, 0.18, "square", 2.2, 0.28),
            noise_burst(0.05, 7.0, 0.30, 0.40),
        ), 0.92),
    "hit.wav": (
        lambda: mix(
            tone(1600, 700, 0.075, "square", 4.0, 0.65),
            noise_burst(0.065, 6.0, 0.55, 0.35),
        ), 0.95),
    "explode.wav": (
        lambda: mix(
            noise_burst(0.42, 3.2, 0.80, 0.30),
            tone(720, 220, 0.30, "saw", 2.4, 0.55),
            tone(360, 120, 0.38, "sine", 2.2, 0.55),
        ), 0.95),
    "explode_big.wav": (
        lambda: mix(
            noise_burst(0.70, 2.4, 0.85, 0.22),
            tone(640, 150, 0.50, "saw", 2.0, 0.60),
            tone(300, 80, 0.62, "sine", 1.8, 0.60),
        ), 0.98),
    "player_hit.wav": (
        lambda: mix(
            tone(640, 170, 0.40, "saw", 2.2, 0.70, vibrato_hz=18, vibrato_depth=0.05),
            tone(480, 130, 0.40, "square", 2.0, 0.32),
            noise_burst(0.20, 4.5, 0.42, 0.45),
        ), 0.95),
    "pickup.wav": (
        lambda: sequence(
            bell(784, 0.11, 3.0),
            bell(1046, 0.11, 3.0),
            bell(1568, 0.20, 2.2),
        ), 0.90),
    "skill.wav": (
        lambda: mix(
            tone(240, 1900, 0.50, "saw", 1.6, 0.60, attack=0.030,
                 vibrato_hz=26, vibrato_depth=0.03),
            tone(480, 2400, 0.50, "square", 1.8, 0.22, attack=0.030),
            noise_burst(0.50, 1.8, 0.28, 0.25, attack=0.030),
        ), 0.95),
    # Already clearly audible on the board: keep the original motif and level.
    "game_over.wav": (
        lambda: sequence(
            tone(660, 440, 0.22, "square", 4.0, 0.38,
                 attack=0.004, release=0.0),
            tone(440, 220, 0.26, "square", 3.5, 0.38,
                 attack=0.004, release=0.0),
            tone(220, 110, 0.42, "square", 2.8, 0.38,
                 attack=0.004, release=0.0),
        ), 0.36988),
    "click.wav": (
        lambda: bell(1200, 0.065, 4.5), 0.80),
    "select.wav": (
        lambda: bell(1000, 0.085, 4.0), 0.82),
    "move.wav": (
        lambda: sequence(
            noise_burst(0.05, 8.0, 0.45, 0.50),
            mix(
                tone(620, 380, 0.11, "sine", 3.5, 0.60),
                tone(620, 380, 0.11, "square", 3.8, 0.28),
            ),
        ), 0.85),
    "blocked.wav": (
        lambda: sequence(
            tone(392, 330, 0.085, "square", 2.2, 0.62),
            tone(330, 262, 0.14, "square", 1.8, 0.62),
        ), 0.85),
    "undo.wav": (
        lambda: mix(
            tone(520, 900, 0.16, "sine", 3.0, 0.58),
            tone(520, 900, 0.16, "square", 3.2, 0.26),
        ), 0.85),
    "win.wav": (
        lambda: sequence(
            bell(523, 0.17, 1.8),
            bell(659, 0.17, 1.8),
            bell(784, 0.17, 1.8),
            bell(1047, 0.50, 1.2),
        ), 0.88),
}


if __name__ == "__main__":
    for name, (make_samples, target_peak) in EFFECTS.items():
        write_wav(name, make_samples(), target_peak)
