"""Generate Studio's original project-grade FFmpeg graph in the render folder."""
import json
from pathlib import Path
import sys

import quality_engine as quality


if __name__ == "__main__":
    try:
        stack = json.loads(Path("studio-fx.json").read_text(encoding="utf-8"))
        graph = quality.visual_fx_graph(stack, Path.cwd())
        Path("studio-fx.ffgraph").write_text(graph, encoding="utf-8")
    except (ValueError, TypeError, OSError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
