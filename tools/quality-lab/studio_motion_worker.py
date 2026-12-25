"""Run Studio's exact Vector Motion foreground renderer for visible clip ranges."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace

import quality_engine as quality


class Cancellation:
    def is_set(self):
        return Path("studio-motion.cancel").exists()


def stream_vector_motion(job, project, ffmpeg, cancelled, progress):
    """Run Studio's optical-flow blur on the editor's exact frame clock.

    Seeking to the next source frame and resetting PTS moves duplicates at
    fractional seeks. Apply CAI's normal timeline filter before processing
    and stream frames through RAM instead of staging another full FFV1.
    """
    import numpy as np
    from rife_retime import _process

    w, h, frames = job["width"], job["height"], job["frames"]
    graph = job["retimeFilter"] + f",scale={w}:{h}:flags=lanczos,format=rgb24"
    base = [ffmpeg, "-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-filter_threads", "2"]
    decode = base + ["-threads", "4", "-ss", job["retimeSeek"], "-noaccurate_seek",
                     "-protocol_whitelist", "file", "-i", job["path"], "-map", f"0:{job['retimeStream']}",
                     "-an", "-sn", "-dn", "-vf", graph, "-frames:v", str(frames),
                     "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "rgb24", "-"]
    encode = base + ["-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", f"{w}x{h}",
                     "-framerate", str(project.fps), "-i", "-", "-an", "-c:v", "ffv1", "-level", "3",
                     "-threads", "4", "-pix_fmt", "bgr0", job["output"]]
    with tempfile.TemporaryFile() as diagnostics:
        # The common process wrapper also interrupts blocked pipe I/O on Cancel.
        with _process(decode, cancelled, stdout=subprocess.PIPE, stderr=diagnostics) as reader, \
                _process(encode, cancelled, stdin=subprocess.PIPE, stderr=diagnostics) as writer:
            previous = None
            try:
                for i in range(frames):
                    if cancelled.is_set():
                        raise RuntimeError("Cancelled by user.")
                    raw = reader.stdout.read(w * h * 3)
                    if len(raw) != w * h * 3:
                        raise RuntimeError(f"Incomplete Vector Motion input at frame {i + 1} of {frames}.")
                    current = np.frombuffer(raw, dtype=np.uint8).reshape(h, w, 3)
                    blurred = quality.vector_motion_frame(previous, current, project.vector_motion)
                    writer.stdin.write(blurred.tobytes())
                    previous = current
                    progress((i + 1) / frames)
                writer.stdin.close()
                if reader.wait() or writer.wait():
                    raise RuntimeError("Vector Motion decode or lossless encoding failed.")
            except (BrokenPipeError, RuntimeError) as error:
                diagnostics.seek(max(0, diagnostics.tell() - 1200))
                raise RuntimeError(f"{error} {diagnostics.read().decode(errors='replace')}") from error


def main():
    tempfile.tempdir = str(Path.cwd())
    request = json.loads(Path("studio-motion.json").read_text(encoding="utf-8"))
    cancelled = Cancellation()
    jobs = request["clips"]
    # Report actual frame progress from both the retiming and vector passes.
    # Work is weighted by frame count; the C++ caller reserves a share for composition.
    total = max(1, sum(job["frames"] * (2 if job.get("vector") else 1) for job in jobs))
    done = 0
    def report(value):
        print(f"motion_progress={min(10000, int(10000 * value / total))}", flush=True)
    try:
        import cv2
        cv2.setNumThreads(4)
    except ImportError as exc:
        raise RuntimeError("Vector Motion and RIFE require OpenCV and NumPy.") from exc
    for job in jobs:
        project = SimpleNamespace(fps=request["fps"], vector_motion=job.get("motion", request["settings"]))
        info = SimpleNamespace(width=job["width"], height=job["height"])
        ffmpeg = request["ffmpeg"]
        if "rifeClock" in job or "rifeTimes" in job:
            from rife_retime import render_rife
            print("motion_stage=RIFE frame generation", flush=True)
            with tempfile.TemporaryDirectory(prefix="interpolation-") as folder:
                normalized = str(Path(folder) / "frames.mkv") if job["vector"] else job["output"]
                render_rife(job, request, normalized, cancelled,
                            progress=lambda fraction: report(done + fraction * job["frames"]))
                done += job["frames"]
                report(done)
                if job["vector"]:
                    print("motion_stage=Vector motion blur", flush=True)
                    clip = SimpleNamespace(path=normalized, start=0, end=job["frames"] / project.fps, speed=1)
                    quality.render_vector_motion_clip(ffmpeg, project, clip, info, job["output"], job["frames"], cancelled,
                        progress=lambda fraction: report(done + fraction * job["frames"]))
                    done += job["frames"]
                    report(done)
            continue
        stage = "Optical flow / retiming + " if job.get("retimeFirst") else ""
        print(f"motion_stage={stage}Vector motion blur", flush=True)
        stream_vector_motion(job, project, ffmpeg, cancelled,
                             progress=lambda fraction: report(done + fraction * job["frames"]))
        done += job["frames"]
        report(done)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, RuntimeError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
