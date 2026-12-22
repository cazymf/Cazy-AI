"""Local spectral analysis and optional PP-OCRv4 ONNX inference for Edit DNA.

Marker times are seconds from the start of the media. Percussion, vocal-range
activity and downbeats are evidence from the mix, not separated stems.
"""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

import cv2
import numpy as np
from scipy import signal
from scipy.ndimage import gaussian_filter1d

RATE, HOP, BLOCK = 16000, 160, 1024
PACK = Path(os.getenv("CAI_MONTAGE_PACK", Path(sys.prefix).parent / "montage-pack"))
WHEEL = "rapidocr_onnxruntime-1.4.4-py3-none-any.whl"
URL = ("https://files.pythonhosted.org/packages/ba/12/1e5497183bdbe782dbb91bad1d0d2297dba4d2831b2652657f7517bfc6df/"
       + WHEEL)
SHA = "971d7d5f223a7a808662229df1ef69893809d8457d834e6373d3854bc1782cbf"


def _features(path, ffmpeg, duration, tick):
    # Bound the amount of PCM in memory regardless of the length of the edit.
    cmd = [str(ffmpeg), "-v", "error", "-nostdin", "-i", str(path),
           "-map", "0:a:0?", "-t", str(duration), "-vn", "-ac", "1", "-ar", str(RATE),
           "-f", "f32le", "pipe:1"]
    chunks, seen = [], 0
    carry = np.zeros(BLOCK // 2, dtype=np.float32)
    window = np.hanning(BLOCK).astype(np.float32)
    last = np.zeros(BLOCK // 2 + 1)
    bands = (slice(2, 10), slice(10, 24), slice(24, 190), slice(190, 500))
    with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)) as proc:
        try:
            while True:
                data = proc.stdout.read(RATE * 4 * 2)
                if not data:
                    break
                seen += len(data) // 4
                tick(min(0.93, seen / (RATE * duration)), "Measuring frequency bands and transients")
                pcm = np.concatenate([carry, np.frombuffer(data, dtype="<f4")])
                if len(pcm) < BLOCK:
                    break
                frames = np.lib.stride_tricks.sliding_window_view(pcm, BLOCK)[::HOP]
                carry = pcm[len(frames) * HOP:].copy()
                mag = np.abs(np.fft.rfft(frames * window))
                spectrum = np.log1p(mag)
                flux = np.maximum(0, np.diff(spectrum, axis=0, prepend=last[None, :]))
                last = spectrum[-1]
                chunks.append(np.stack([*[flux[:, b].mean(axis=1) for b in bands],
                                        *[np.linalg.norm(mag[:, b], axis=1) for b in bands]], axis=1))
        finally:
            if proc.poll() is None:
                proc.kill()
    return np.concatenate(chunks) if chunks else np.empty((0, 8))


def _rhythm(env, peaks):
    if len(peaks) < 3 or len(env) < 100:
        return 0, [], 0
    y = gaussian_filter1d(env, 1.6)
    y -= y.mean()
    ac = signal.correlate(y, y, method="fft")[len(y) - 1:]
    ac /= max(1e-9, ac[0])
    lags = np.arange(30, min(101, len(y) // 2))
    score = ac[lags] + .3 * ac[lags * 2]
    period = int(lags[np.argmax(score)])
    confidence = round(float(np.clip(ac[period], 0, 1)), 3)
    if confidence < .09:
        return 0, [], confidence
    phase = int(np.argmax(np.bincount(np.arange(len(y)) % period, weights=y)))
    # Re-lock each prediction to a nearby actual onset. Keep interpolated grid
    # points across rests, with bounded drift for gradually changing tempos.
    beats = []
    t = phase
    while t < len(y):
        j = np.searchsorted(peaks, t)
        near = peaks[max(0, j - 1):j + 1]
        p = int(near[np.argmin(abs(near - t))])
        t = p if abs(p - t) <= period * .18 else t
        beats.append(t)
        t += period
    return round(6000 / np.median(np.diff(beats)), 2) if len(beats) > 1 else 0, beats, confidence


def analyze_audio(path, ffmpeg, duration, tick):
    empty = dict(bpm=0, beats=[], transients=[], bassHits=[], kicks=[], snares=[],
                 percussion=[], downbeats=[], subdivisions=[], drops=[], sections=[],
                 confidence=0, status="No decoded audio or audio too short")
    f = _features(path, ffmpeg, duration, tick)
    if len(f) < 8 or f[:, 4:].max() < .0001:
        return empty
    norm = f / np.maximum(np.percentile(f, 97, axis=0), f.max(axis=0) * .1 + 1e-6)
    bass, low, mid, high = norm[:, :4].T
    # Suppress spectral splatter from abrupt offsets when energy is falling.
    energy = np.linalg.norm(f[:, 4:], axis=1)
    future = np.pad(energy[5:], (0, 5), mode='edge')
    gate = np.where(future < .045 * energy, .15, 1.)
    env = norm[:, :4].mean(axis=1) * gate
    def events(v, distance=9):
        return signal.find_peaks(v, distance=distance, prominence=.15,
                                 height=max(.20, float(v.mean() + v.std() * .58)))[0]
    def seconds(indices):
        return [int(i) / 100 for i in indices]
    peaks = events(env)
    bpm, grid, conf = _rhythm(env, peaks)
    accent = [float((env[i:i+3] + bass[i:i+3]).max()) for i in grid]
    bar = int(np.argmax([sum(accent[i::4]) for i in range(4)])) if len(grid) >= 8 else None
    power = np.linalg.norm(norm[:, 4:], axis=1)
    curve = gaussian_filter1d(power, 22)
    lift = curve - np.roll(curve, 60)
    lift[:60] = 0
    sections = []
    for i in range(0, len(norm), 100):
        part = f[i:i+100, 4:].mean(axis=0)
        sections.append({"start": i / 100, "energy": round(float(curve[i] / curve.max()), 3),
                         "vocalBandRatio": round(float(part[2] / max(1e-7, part.sum())), 3)})
    tick(1., "Measured audio rhythm")
    return dict(bpm=float(bpm), beats=seconds(grid), confidence=conf,
                transients=seconds(peaks), bassHits=seconds(events(bass)),
                kicks=seconds(events(.8 * bass + .2 * low, 15)),
                snares=seconds(events(.5 * low + .5 * mid - .3 * bass, 13)),
                percussion=seconds(events(high, 6)),
                downbeats=[] if bar is None else seconds(grid[bar::4]),
                subdivisions=[(a + b) / 200 for a, b in zip(grid, grid[1:])],
                drops=seconds(events(lift, 180)), climax=int(curve.argmax()) / 100,
                sections=sections, status="Mixed-audio estimates; assumes 4/4 for downbeats")


def install_ocr():
    """Fetch pinned model bytes without installing or importing wheel code."""
    PACK.mkdir(parents=True, exist_ok=True)
    target = PACK / WHEEL
    if target.is_file() and hashlib.sha256(target.read_bytes()).hexdigest() == SHA:
        return target
    with urllib.request.urlopen(URL, timeout=45) as response:
        data = response.read(17_000_000)
    if hashlib.sha256(data).hexdigest() != SHA:
        raise RuntimeError("RapidOCR model bundle did not pass SHA-256 verification")
    with tempfile.NamedTemporaryFile(dir=PACK, delete=False) as f:
        f.write(data)
    Path(f.name).replace(target)
    return target


class _Reader:
    def __init__(self):
        import onnxruntime as ort
        opt = ort.SessionOptions()
        opt.intra_op_num_threads = 3
        opt.inter_op_num_threads = 1
        with zipfile.ZipFile(install_ocr()) as archive:
            def model(kind):
                raw = archive.read(f"rapidocr_onnxruntime/models/ch_PP-OCRv4_{kind}_infer.onnx")
                return ort.InferenceSession(raw, opt, providers=["CPUExecutionProvider"])
            self.det = model("det")
            self.rec = model("rec")
        self.table = [""] + self.rec.get_modelmeta().custom_metadata_map["character"].splitlines() + [" "]

    @staticmethod
    def predict(model, bgr):
        feed = bgr.astype(np.float32).transpose(2, 0, 1)[None, ...] / 127.5 - 1.
        return model.run(None, {model.get_inputs()[0].name: feed})[0][0]

    def titles(self, frame):
        h, w = frame.shape[:2]
        scale = min(1.75, 992 / max(h, w))
        width, height = (max(32, int(round(n * scale / 32)) * 32) for n in (w, h))
        view = cv2.resize(frame, (width, height))
        prob = self.predict(self.det, view)[0]
        bitmap = cv2.dilate((prob > .32).astype(np.uint8), np.ones((2, 2), np.uint8))
        contours, _ = cv2.findContours(bitmap, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
        for poly in sorted(contours, key=cv2.contourArea, reverse=True)[:32]:
            (x, y), (a, b), angle = cv2.minAreaRect(poly)
            if b > a:
                a, b, angle = b, a, angle - 90
            if b < max(6, height * .012) or a < 14 or abs(angle) > 55:
                continue
            if (y < height * .13 or y > height * .87) and (x < .22 * width or x > .78 * width):
                continue  # small corner bugs and watermarks
            matrix = cv2.getRotationMatrix2D((x, y), angle, 1)
            cw, ch = int(a + b * 1.25), int(b * 2.05)
            matrix[:, 2] += (cw / 2 - x, ch / 2 - y)
            crop = cv2.warpAffine(view, matrix, (cw, ch), borderMode=cv2.BORDER_REPLICATE)
            target = min(1024, max(24, int(cw / ch * 48)))
            rec = np.full((48, max(320, target), 3), 127, np.uint8)
            rec[:, :target] = cv2.resize(crop, (target, 48))
            logits = self.predict(self.rec, rec)
            ids = np.argmax(logits, axis=1)
            keep = (ids != 0) & (ids != np.roll(ids, 1))
            keep[0] = ids[0] != 0
            content = "".join(self.table[n] for n in ids[keep]).strip()
            if len(content) < 2 or not any(c.isalnum() for c in content):
                continue
            score = float(logits.max(axis=1)[keep].mean())
            if score < .88 or 'tiktok' in content.casefold().replace(' ', '') or content.startswith('@'):
                continue
            # Pick the foreground cluster relative to the borders.
            bg = np.median(crop[[0, -1]].reshape(-1, 3), axis=0)
            diff = np.linalg.norm(crop - bg, axis=2)
            color = np.median(crop[diff >= np.percentile(diff, 90)], axis=0).astype(int)
            yield dict(text=content[:300], x=round(x / width, 5), y=round(y / height, 5),
                       size=round(b * 1.55 / height, 5), rotation=round(angle, 2),
                       width=round(a / width, 5), color="#%02x%02x%02x" % tuple(color[::-1]),
                       bold=bool(np.mean(diff > 85) > .23), confidence=round(score, 3))


def extract_titles(path, shots, duration, tick):
    tick(0., "Loading local OCR models (first use downloads 15 MB)")
    reader = _Reader()
    cap = cv2.VideoCapture(str(path))
    found = []
    active = {}
    try:
        if not cap.isOpened():
            raise ValueError("OCR could not open the selected video")
        fps = float(cap.get(cv2.CAP_PROP_FPS)) or 30
        for shot in shots or [{"start": 0, "end": duration}]:
            lo, hi = shot["start"], min(duration, shot["end"])
            bins = max(1, int(np.ceil((hi - lo) * 3)))
            for k in range(bins):
                start = lo + k * (hi - lo) / bins
                end = lo + (k + 1) * (hi - lo) / bins
                tick(start / duration, "Reading editable titles")
                cap.set(cv2.CAP_PROP_POS_FRAMES, int(fps * (start + end) / 2))
                ok, frame = cap.read()
                if not ok:
                    continue
                for title in reader.titles(frame):
                    name = "".join(title["text"].casefold().split())
                    prev = active.get(name)
                    key = dict(time=round((start + end) / 2, 4),
                               **{k: title[k] for k in ("x", "y", "size", "rotation")})
                    if (prev and abs(prev["end"] - start) < .01 and
                            abs(prev["y"] - title["y"]) < .18):
                        prev["end"] = round(end, 4)
                        prev["samples"].append(key)
                    else:
                        title.update(start=round(start, 4), end=round(end, 4), samples=[key])
                        found.append(title)
                        active[name] = title
    finally:
        cap.release()
    tick(1., f"Found {len(found)} title spans")
    return found


if __name__ == "__main__" and sys.argv[1:] == ["--install-ocr"]:
    print(install_ocr())
