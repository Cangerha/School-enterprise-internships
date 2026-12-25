#!/usr/bin/env python3
"""Generate the game's original, dependency-free PCM sound effects."""

import math
import random
import struct
import wave
from pathlib import Path


SAMPLE_RATE = 22050
OUTPUT_DIR = Path(__file__).resolve().parent
random.seed(20261225)


def envelope(index, count, decay):
    time = index / SAMPLE_RATE
    duration = count / SAMPLE_RATE
    attack = min(1.0, time / 0.004)
    return attack * math.exp(-decay * time / duration)


def tone(start_hz, end_hz, duration, waveform="sine", decay=5.0,
         volume=0.5, noise=0.0):
    count = int(SAMPLE_RATE * duration)
    phase = 0.0
    samples = []
    for index in range(count):
        frequency = start_hz + (end_hz - start_hz) * index / count
        phase += 2.0 * math.pi * frequency / SAMPLE_RATE
        if waveform == "square":
            value = 1.0 if math.sin(phase) >= 0 else -1.0
        elif waveform == "saw":
            value = 2.0 * ((phase / (2.0 * math.pi)) % 1.0) - 1.0
        else:
            value = math.sin(phase)
        value = value * (1.0 - noise) + random.uniform(-1.0, 1.0) * noise
        samples.append(value * volume * envelope(index, count, decay))
    return samples


def noise_burst(duration, decay=7.0, volume=0.7, low_pass=0.0):
    count = int(SAMPLE_RATE * duration)
    previous = 0.0
    samples = []
    for index in range(count):
        previous = previous * low_pass + random.uniform(-1.0, 1.0) * (1.0 - low_pass)
        samples.append(previous * volume * envelope(index, count, decay))
    return samples


def sequence(*parts):
    return [sample for part in parts for sample in part]


def write_wav(filename, samples):
    peak = max((abs(sample) for sample in samples), default=1.0)
    gain = min(1.0, 0.92 / max(peak, 1e-9))
    pcm = b"".join(
        struct.pack("<h", max(-32768, min(32767, int(sample * gain * 32767))))
        for sample in samples
    )
    with wave.open(str(OUTPUT_DIR / filename), "wb") as output:
        output.setnchannels(1)
        output.setsampwidth(2)
        output.setframerate(SAMPLE_RATE)
        output.writeframes(pcm)
    print(f"{filename}: {len(samples) / SAMPLE_RATE:.2f}s")


EFFECTS = {
    "shoot.wav": lambda: tone(1450, 620, 0.065, "square", 7.0, 0.42),
    "enemy_shoot.wav": lambda: tone(520, 230, 0.11, "saw", 5.5, 0.36),
    "hit.wav": lambda: tone(1050, 580, 0.055, "square", 9.0, 0.34),
    "explode.wav": lambda: sequence(
        noise_burst(0.24, 6.5, 0.72, 0.55),
        tone(170, 55, 0.20, "sine", 5.0, 0.38),
    ),
    "explode_big.wav": lambda: sequence(
        noise_burst(0.38, 5.0, 0.76, 0.48),
        tone(125, 38, 0.34, "sine", 4.0, 0.46),
    ),
    "player_hit.wav": lambda: sequence(
        tone(360, 95, 0.28, "saw", 4.5, 0.48, 0.1),
        noise_burst(0.16, 6.0, 0.34, 0.62),
    ),
    "pickup.wav": lambda: sequence(
        tone(880, 880, 0.075, "sine", 7.0, 0.46),
        tone(1320, 1320, 0.12, "sine", 6.0, 0.46),
    ),
    "skill.wav": lambda: tone(180, 1750, 0.32, "saw", 3.0, 0.42, 0.18),
    "game_over.wav": lambda: sequence(
        tone(660, 440, 0.22, "square", 4.0, 0.38),
        tone(440, 220, 0.26, "square", 3.5, 0.38),
        tone(220, 110, 0.42, "square", 2.8, 0.38),
    ),
    "click.wav": lambda: tone(1080, 780, 0.038, "sine", 12.0, 0.32),
    "select.wav": lambda: tone(740, 740, 0.05, "sine", 11.0, 0.34),
    "move.wav": lambda: sequence(
        noise_burst(0.05, 11.0, 0.30, 0.72),
        tone(340, 230, 0.075, "sine", 12.0, 0.32),
    ),
    "blocked.wav": lambda: tone(155, 105, 0.12, "square", 6.0, 0.30),
    "undo.wav": lambda: tone(430, 690, 0.13, "sine", 7.0, 0.40),
    "win.wav": lambda: sequence(
        tone(523, 523, 0.14, "square", 3.5, 0.38),
        tone(659, 659, 0.14, "square", 3.5, 0.38),
        tone(784, 784, 0.14, "square", 3.5, 0.38),
        tone(1047, 1047, 0.46, "square", 2.2, 0.42),
    ),
}


if __name__ == "__main__":
    for name, make_samples in EFFECTS.items():
        write_wav(name, make_samples())
