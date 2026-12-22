import json
import os
from pathlib import Path
import subprocess
import sys
import time

from dna_project import compile_edit, validate
from dna_signals import analyze_audio, extract_titles
from dna_vision import describe, scan


def run(request_path):
    folder = request_path.parent
    request = json.loads(request_path.read_text(encoding="utf-8"))
    quality = request.get("mode") == "Maximum Quality"

    def report(progress, message, **paths):
        while (folder / "pause").exists() and not (folder / "cancel").exists():
            time.sleep(.15)
        if (folder / "cancel").exists():
            raise RuntimeError("Montage cancelled")
        print(json.dumps(dict(progress=progress, message=message, **paths)), flush=True)

    def save(name, data):
        path = folder / name
        path.write_text(json.dumps(data, indent=2, allow_nan=False), encoding="utf-8")
        return str(path)

    def analyze(path, position, span):
        return describe(scan(path, lambda value, message: report(position + span * value, message), quality))

    reference = request.get("reference", "")
    profile = request.get("dna")
    if not profile:
        if not reference:
            raise ValueError("Choose a reference video or load an Edit DNA profile")
        profile = analyze(reference, 1, 26)
        profile.update(format="cazy-edit-dna", version=1)
        tick = lambda value, message: report(27 + 10 * value, message)
        profile["audio"] = analyze_audio(reference, request["ffmpeg"], profile["duration"], tick)
        profile["titles"] = []
        if request.get("ocr"):
            try:
                profile["titles"] = extract_titles(reference, profile["shots"], profile["duration"], tick)
            except Exception as error:
                report(38, f"Text detection unavailable: {error}")
    validate(profile)
    profile_path = save("Edit DNA.json", profile)
    report(40, "Reference analysis ready", profile=profile_path)
    if request["action"] == "analyze":
        return

    paths = list(dict.fromkeys(request.get("media", [])))
    if not paths:
        raise ValueError("Add replacement footage or images")
    library = {path: analyze(path, 41 + 19 * index / len(paths), 19 / len(paths))
               for index, path in enumerate(paths)}
    song = request.get("song") or reference
    audio = profile.get("audio", {})
    if request.get("song"):
        audio = analyze_audio(song, request["ffmpeg"], profile["duration"],
                              lambda value, message: report(60 + value * 4, message))
    count = max(1, min(8, int(request.get("iterations", 1))))
    adjustment = dict(motion=1., fx=1.)
    best = None
    results = []
    for index in range(count):
        project, matches = compile_edit(profile, library, song, audio, request, adjustment)
        path = save(f"Montage {index + 1}.cazyai", project)
        preview = str(folder / f"Preview {index + 1}.mp4")
        position = 65 + 33 * index / count
        report(position, f"Rendering review {index + 1} of {count}")
        env = dict(os.environ, QT_QPA_PLATFORM="offscreen")
        process = subprocess.Popen([request["app"], "--dna-render", path, preview, "768" if quality else "512"],
                                   env=env, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        try:
            while process.poll() is None:
                if (folder / "cancel").exists():
                    raise RuntimeError("Montage cancelled")
                time.sleep(.2)
        finally:
            if process.poll() is None:
                process.terminate()
                process.wait()
        if process.returncode:
            log = Path(preview + ".log")
            raise RuntimeError(log.read_text(encoding="utf-8", errors="replace") if log.exists()
                               else "CAI preview rendering failed")
        rendered = analyze(preview, position, 30 / count)
        target = [shot["start"] for shot in profile["shots"][1:]]
        observed = [shot["start"] for shot in rendered["shots"][1:]]
        remaining = observed[:]
        hits = 0
        for cut in target:
            if remaining:
                closest = min(remaining, key=lambda value: abs(value-cut))
                if abs(closest-cut) <= 2 / profile["fps"]:
                    hits += 1
                    remaining.remove(closest)
        cut_score = 2 * hits / (len(target) + len(observed)) if target or observed else 1.
        def exposure(data):
            return sum((shot["end"]-shot["start"])*shot["features"]["exposure"]
                       for shot in data["shots"]) / data["duration"]
        exposure_delta = exposure(profile)-exposure(rendered)
        score = .8 * cut_score + .2 * max(0, 1 - abs(exposure_delta))
        results.append(dict(iteration=index+1, score=score, matchedCuts=hits, referenceCuts=len(target),
                            previewCuts=len(observed), exposureDelta=exposure_delta, matches=matches))
        if best is None or score > best[0]:
            best = (score, path, preview)
        if score >= request.get("threshold", .95):
            break
        adjustment["brightness"] = max(-.2, min(.2, adjustment.get("brightness", 0.) + exposure_delta * .5))
    report_path = save("Comparison.json", dict(iterations=results, selectedProject=Path(best[1]).name,
                       measurement="Cut timing and exposure. This score does not measure semantic similarity."))
    report(100, "Editable montage and preview ready", profile=profile_path, project=best[1],
           preview=best[2], report=report_path)


if __name__ == "__main__":
    try:
        run(Path(sys.argv[1]))
    except Exception as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
