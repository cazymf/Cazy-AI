"""Generate Studio's original project-grade FFmpeg graph in the render folder."""
import json
from pathlib import Path
import sys

import quality_engine as quality
from install_ai_addons import verified_media_tool


if __name__ == "__main__":
    try:
        if len(sys.argv) != 2 or not verified_media_tool(sys.argv[1]):
            raise ValueError("FFmpeg 7.1 verification failed. Open Quality Lab → Advanced → Media tools to repair it.")
        stack = json.loads(Path("studio-fx.json").read_text(encoding="utf-8"))
        graph = quality.visual_fx_graph(stack, Path.cwd())
        Path("studio-fx.ffgraph").write_text(graph, encoding="utf-8")
    except (ValueError, TypeError, OSError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
