"""Analyze an FFmpeg-normalized mono WAV with the local librosa runtime."""

import json
import sys

import librosa
import numpy as np

HOP = 128
RATE = 22050
MAX_MARKERS = 8192


def times(frames):
    millis = np.rint(librosa.frames_to_time(frames, sr=RATE, hop_length=HOP) * 1000)
    return sorted(set(map(int, millis)))[:MAX_MARKERS]


audio, _ = librosa.load(sys.argv[1], sr=RATE, mono=True)
onset = librosa.onset.onset_strength(y=audio, sr=RATE, hop_length=HOP)
tempo, beats = librosa.beat.beat_track(
    onset_envelope=onset, sr=RATE, hop_length=HOP, trim=False
)
transients = librosa.onset.onset_detect(
    onset_envelope=onset, sr=RATE, hop_length=HOP
)
bass_spectrum = librosa.feature.melspectrogram(
    y=audio, sr=RATE, hop_length=HOP, fmin=30, fmax=180, n_mels=24
)
bass_onset = librosa.onset.onset_strength(
    S=librosa.power_to_db(bass_spectrum), sr=RATE, hop_length=HOP
)
bass_hits = librosa.onset.onset_detect(
    onset_envelope=bass_onset, sr=RATE, hop_length=HOP, delta=0.15
)
print(json.dumps({
    "bpm": float(np.asarray(tempo).item()),
    "beats": times(beats),
    "transients": times(transients),
    "bassHits": times(bass_hits),
}, allow_nan=False))
