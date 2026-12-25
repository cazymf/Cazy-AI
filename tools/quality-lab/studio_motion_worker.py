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


def main():
    tempfile.tempdir = str(Path.cwd())
    request = json.loads(Path("studio-motion.json").read_text(encoding="utf-8"))
    cancelled = Cancellation()
    jobs = request["clips"]
    # Report actual frame progress from both the retiming and vector passes.
    # Work is weighted by frame count; the C++ caller reserves a share for composition.
    total = max(1, sum(job["frames"] * (2 if "retimeFilter" in job or job.get("vector") else 1) for job in jobs))
    done = 0
    def report(value):
        print(f"motion_progress={min(10000, int(10000 * value / total))}", flush=True)
    try:
        import cv2
        cv2.setNumThreads(4)
    except ImportError:
        pass
    for job in jobs:
        project = SimpleNamespace(fps=request["fps"], vector_motion=job.get("motion", request["settings"]))
        clip = SimpleNamespace(path=job["path"], start=job["start"], end=job["end"], speed=job["speed"])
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
        if "retimeFilter" not in job:
            print("motion_stage=Vector motion blur", flush=True)
            quality.render_vector_motion_clip(ffmpeg, project, clip, info, job["output"], job["frames"], cancelled,
                progress=lambda fraction: report(done + fraction * job["frames"]))
            done += job["frames"]
            report(done)
            continue
        with tempfile.TemporaryDirectory(prefix="retimed-") as folder:
            normalized = str(Path(folder) / "frames.mkv")
            progress_file = Path(folder) / "progress.txt"
            print("motion_stage=Optical flow / retiming", flush=True)
            command = [ffmpeg, "-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                       "-filter_threads", "2", "-threads", "4", "-progress", str(progress_file),
                       "-ss", job["retimeSeek"], "-noaccurate_seek", "-protocol_whitelist", "file",
                       "-i", clip.path, "-map", f"0:{job['retimeStream']}", "-an", "-sn", "-dn",
                       "-vf", job["retimeFilter"], "-frames:v", str(job["frames"]),
                       "-fps_mode", "passthrough", "-c:v", "ffv1", "-threads", "4", normalized]
            flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
            with tempfile.TemporaryFile() as diagnostics:
                with subprocess.Popen(command, stdin=subprocess.DEVNULL, stderr=diagnostics, creationflags=flags) as process:
                    try:
                        while process.poll() is None:
                            if cancelled.is_set():
                                raise RuntimeError("Cancelled by user.")
                            try:
                                if progress_file.is_file():
                                    with progress_file.open("rb") as stream:
                                        stream.seek(max(0, progress_file.stat().st_size - 8192))
                                        rows = stream.read().decode(errors="ignore").splitlines()
                                    frames = [int(line[6:].strip()) for line in rows if line.startswith("frame=") and line[6:].strip().isdigit()]
                                    if frames:
                                        report(done + min(job["frames"], max(frames)))
                            except OSError:
                                pass
                            try:
                                process.wait(timeout=.2)
                            except subprocess.TimeoutExpired:
                                continue
                        if process.returncode:
                            diagnostics.seek(0)
                            raise RuntimeError("Motion retiming failed: " + diagnostics.read().decode(errors="replace")[-1200:])
                    finally:
                        if process.poll() is None:
                            process.kill()
            done += job["frames"]
            report(done)
            print("motion_stage=Vector motion blur", flush=True)
            clip = SimpleNamespace(path=normalized, start=0, end=job["frames"] / project.fps, speed=1)
            quality.render_vector_motion_clip(ffmpeg, project, clip, info, job["output"], job["frames"], cancelled,
                progress=lambda fraction: report(done + fraction * job["frames"]))
            done += job["frames"]
            report(done)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, RuntimeError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
