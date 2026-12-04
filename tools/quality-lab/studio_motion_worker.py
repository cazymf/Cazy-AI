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
    for job in request["clips"]:
        project = SimpleNamespace(fps=request["fps"], vector_motion=job.get("motion", request["settings"]))
        clip = SimpleNamespace(path=job["path"], start=job["start"], end=job["end"], speed=job["speed"])
        info = SimpleNamespace(width=job["width"], height=job["height"])
        ffmpeg = request["ffmpeg"]
        if "retimeFilter" not in job:
            quality.render_vector_motion_clip(ffmpeg, project, clip, info, job["output"], job["frames"], cancelled)
            continue
        with tempfile.TemporaryDirectory(prefix="retimed-") as folder:
            normalized = str(Path(folder) / "frames.mkv")
            command = [ffmpeg, "-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                       "-ss", job["retimeSeek"], "-noaccurate_seek", "-protocol_whitelist", "file",
                       "-i", clip.path, "-map", f"0:{job['retimeStream']}", "-an", "-sn", "-dn",
                       "-vf", job["retimeFilter"], "-frames:v", str(job["frames"]),
                       "-fps_mode", "passthrough", "-c:v", "ffv1", normalized]
            flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
            with tempfile.TemporaryFile() as diagnostics:
                with subprocess.Popen(command, stdin=subprocess.DEVNULL, stderr=diagnostics, creationflags=flags) as process:
                    try:
                        while process.poll() is None:
                            if cancelled.is_set():
                                raise RuntimeError("Cancelled by user.")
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
            clip = SimpleNamespace(path=normalized, start=0, end=job["frames"] / project.fps, speed=1)
            quality.render_vector_motion_clip(ffmpeg, project, clip, info, job["output"], job["frames"], cancelled)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, RuntimeError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
