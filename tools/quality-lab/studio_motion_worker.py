"""Run Studio's exact Vector Motion foreground renderer for visible clip ranges."""
import json
from pathlib import Path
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
    project = SimpleNamespace(fps=request["fps"], vector_motion=request["settings"])
    for job in request["clips"]:
        clip = SimpleNamespace(path=job["path"], start=job["start"], end=job["end"], speed=job["speed"])
        info = SimpleNamespace(width=job["width"], height=job["height"])
        quality.render_vector_motion_clip(request["ffmpeg"], project, clip, info,
                                          job["output"], job["frames"], cancelled)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, RuntimeError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
