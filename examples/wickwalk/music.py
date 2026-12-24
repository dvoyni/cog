# Wickwalk's music, "Night Rounds": a quiet loop for the lamplighter's yards, synthesised here and encoded as Ogg
# Vorbis into data/music/, which data.pack carries, and as Ogg Opus for the web's, which carries it in the Vorbis's place
# (docs/architecture.md, Pack files: resource sets). It is made for Wickwalk and under cog's licence.
#
#   python music.py out.wav
#   ffmpeg -i out.wav -c:a libvorbis -q:a 2 data/music/night-rounds.ogg
#   ffmpeg -i out.wav -c:a libopus -b:a 48k data/music/night-rounds.@web.ogg
#
# Both are made from the samples, never one from the other, which would lose twice. Each has exactly their number,
# 1 280 000 frames, or the loop would click: Opus codes whole packets of 20 ms, and its file tells how many of the last
# one's frames are the sound's, which libopus's 48 kHz, the samples' own rate, keeps exact.
#
# Eight bars at 72 beats a minute, 48 kHz stereo: a soft pad of each bar's chord that never falls silent, a low bass,
# and a bell melody over them, with an echo whose tail wraps round the loop's end, so its seam cannot be heard. The
# same samples every run: nothing random but a seeded generator.

import sys
import wave

import numpy as np

RATE = 48000
BEAT = RATE * 60 // 72          # 40000 samples a beat
BAR = 4 * BEAT
BARS = 8
LENGTH = BARS * BAR             # 1 280 000 frames, 26.7 seconds

# MIDI notes. Each bar's chord: Am, F, C, G, Am, F, Dm, E.
CHORDS = [
    (57, 60, 64), (53, 57, 60), (48, 55, 64), (55, 59, 62),
    (57, 60, 64), (53, 57, 60), (50, 57, 62), (52, 56, 59),
]
BASS = [45, 41, 48, 43, 45, 41, 38, 40]

# The melody: (bar, beat, MIDI note, beats held), in A minor's pentatonic notes with the E chord's G#.
MELODY = [
    (0, 0, 76, 1.5), (0, 1.5, 74, 0.5), (0, 2, 72, 2),
    (1, 0, 69, 1), (1, 1, 72, 1), (1, 2, 74, 2),
    (2, 0, 76, 1.5), (2, 1.5, 79, 0.5), (2, 2, 76, 2),
    (3, 0, 74, 3), (3, 3, 71, 1),
    (4, 0, 72, 1.5), (4, 1.5, 74, 0.5), (4, 2, 76, 2),
    (5, 0, 81, 1), (5, 1, 79, 1), (5, 2, 76, 2),
    (6, 0, 74, 1.5), (6, 1.5, 72, 0.5), (6, 2, 69, 2),
    (7, 0, 68, 2), (7, 2, 71, 2),
]


def frequency(note):
    return 440.0 * 2 ** ((note - 69) / 12)


def loop_add(track, start, samples):
    """Adds samples into track from start, wrapping past the end to the beginning."""
    index = (start + np.arange(len(samples))) % LENGTH
    np.add.at(track, index, samples)


def pad():
    """Each bar's chord as soft detuned tones, each bar fading into the next, so the pad never stops."""
    out = np.zeros((2, LENGTH))
    fade = BEAT // 2
    span = BAR + fade
    t = np.arange(span) / RATE
    envelope = np.ones(span)
    envelope[:fade] = np.sin(np.linspace(0, np.pi / 2, fade)) ** 2
    envelope[-fade:] = np.cos(np.linspace(0, np.pi / 2, fade)) ** 2
    # A slow swell through each bar.
    envelope *= 0.85 + 0.15 * np.sin(np.pi * np.arange(span) / span)
    for bar, chord in enumerate(CHORDS):
        for side, detune in ((0, -0.12), (1, 0.12)):
            tone = np.zeros(span)
            for note in chord:
                f = frequency(note + detune)
                # A rounded tone: the fundamental, a soft octave and a faint twelfth.
                tone += np.sin(2 * np.pi * f * t) + 0.25 * np.sin(4 * np.pi * f * t) + 0.08 * np.sin(6 * np.pi * f * t)
            loop_add(out[side], bar * BAR - fade // 2, 0.07 * tone * envelope)
    return out


def bass():
    """The chord's root, two octaves down, as a sine rounded off at each end."""
    out = np.zeros(LENGTH)
    t = np.arange(BAR) / RATE
    envelope = np.minimum(1, np.arange(BAR) / 2000) * np.minimum(1, (BAR - np.arange(BAR)) / 4000)
    envelope *= np.exp(-0.25 * t)
    for bar, note in enumerate(BASS):
        f = frequency(note)
        loop_add(out, bar * BAR, 0.16 * (np.sin(2 * np.pi * f * t) + 0.2 * np.sin(4 * np.pi * f * t)) * envelope)
    return out


def bells():
    """The melody as bells: a struck tone whose partials ring off at their own rates."""
    out = np.zeros(LENGTH)
    for bar, beat, note, held in MELODY:
        length = int((held + 2) * BEAT)
        t = np.arange(length) / RATE
        f = frequency(note)
        attack = np.minimum(1, np.arange(length) / 120)
        tone = (np.sin(2 * np.pi * f * t) * np.exp(-2.2 * t)
                + 0.35 * np.sin(2 * np.pi * 2.01 * f * t) * np.exp(-4 * t)
                + 0.12 * np.sin(2 * np.pi * 3.98 * f * t) * np.exp(-7 * t))
        release = np.minimum(1, (length - np.arange(length)) / 3000)
        loop_add(out, int(bar * BAR + beat * BEAT), 0.11 * tone * attack * release)
    return out


def echo(signal, delay, feedback, rounds):
    """Echoes of signal delay samples apart, each feedback times the last, wrapping round the loop."""
    out = signal.copy()
    gain = 1.0
    for n in range(1, rounds + 1):
        gain *= feedback
        out += gain * np.roll(signal, n * delay)
    return out


def main():
    rng = np.random.default_rng(1606)
    left_right = pad()
    low = bass()
    melody = bells()
    # The bells echo at a dotted eighth, panned apart, left then right.
    dotted = BEAT * 3 // 4
    bells_left = melody + 0.45 * echo(np.roll(melody, dotted), 2 * dotted, 0.4, 6)
    bells_right = melody + 0.45 * echo(np.roll(melody, 2 * dotted), 2 * dotted, 0.4, 6)
    # A breath of noise under it all, the night's air, low-passed by a running mean.
    air = np.convolve(rng.standard_normal(LENGTH + 64), np.ones(64) / 64, mode="valid")[:LENGTH] * 0.01
    left = left_right[0] + low + 0.8 * bells_left + 0.5 * bells_right + air
    right = left_right[1] + low + 0.5 * bells_left + 0.8 * bells_right + np.roll(air, 999)
    stereo = np.stack([left, right], axis=1)
    stereo *= 0.5 / np.max(np.abs(stereo))   # peaks at -6 dBFS
    samples = np.round(stereo * 32767).astype("<i2")
    with wave.open(sys.argv[1], "wb") as out:
        out.setnchannels(2)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(samples.tobytes())


if __name__ == "__main__":
    main()
