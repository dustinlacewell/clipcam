"""Convert the toolbar's lucide-static 1.87.0 SVGs to native GDI+ path data.

Usage: uv run --with fonttools tools/import_lucide.py <extracted npm package>
The generated data and the upstream license ship with ClipCam.
"""
import json
from pathlib import Path
import shutil
import sys

from fontTools.pens.recordingPen import RecordingPen
from fontTools.svgLib.path import SVGPath

icons = ("scan", "app-window", "monitor", "mouse-pointer-2", "pencil", "square",
         "circle", "slash", "arrow-up-right", "pen-line", "paint-bucket",
         "undo-2", "save", "copy", "video", "x", "timer", "circle-stop",
         "hard-drive", "scissors", "folder-open", "power", "log-out", "check",
         "mic", "mic-off", "volume-2", "volume-x", "play", "pause", "minus", "panels-top-left")
package = Path(sys.argv[1])
if json.loads((package / "package.json").read_text())["version"] != "1.87.0":
    raise SystemExit("Expected lucide-static 1.87.0")
output = Path(__file__).resolve().parents[1] / "assets" / "lucide"
output.mkdir(parents=True, exist_ok=True)
shutil.copyfile(package / "LICENSE", output / "LICENSE")
with (output / "paths.inc").open("w", encoding="utf-8", newline="\n") as file:
    file.write("// Generated from lucide-static 1.87.0. See LICENSE and tools/import_lucide.py.\n")
    for name in icons:
        pen = RecordingPen()
        SVGPath(str(package / "icons" / f"{name}.svg")).draw(pen)
        points, types = [], []
        for op, coords in pen.value:
            if op == "closePath":
                types[-1] |= 0x80
            elif op != "endPath":
                types.extend([{"moveTo": 0, "lineTo": 1, "curveTo": 3}[op]] * len(coords))
                points.extend(f"{{{x:.4f}f,{y:.4f}f}}" for x, y in coords)
        symbol = name.replace("-", "_")
        file.write(f"static const PointF {symbol}_points[] = {{\n")
        for i in range(0, len(points), 5):
            file.write("    " + ",".join(points[i:i+5]) + ",\n")
        file.write("};\n")
        file.write(f"static constexpr BYTE {symbol}_types[] = {{{','.join(map(str, types))}}};\n")
        file.write(f"static const Outline {symbol}{{{symbol}_points, {symbol}_types, {len(types)}}};\n")
