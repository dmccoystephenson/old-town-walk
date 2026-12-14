"""Compare a headless render with its golden screenshot, or refresh the golden.

    python tests/golden.py run NAME --out DIR -- old-town-walk --headless ... --screenshot DIR/NAME.png

`run` renders with the command after `--`, which must write DIR/NAME.png, then compares it with the golden. With
OTW_UPDATE_GOLDENS=1 in the environment it replaces the golden with the render instead (`cmake --build build/app
--target update_goldens` does that for every view; see docs/visual-tests.md).

Goldens live in tests/golden/NAME.png. A pixel differs when any channel is off by more than PIXEL_TOLERANCE
(out of 255); the render passes while at most MAX_DIFFERING_FRACTION of the pixels differ. The two numbers
let a different Mesa or llvmpipe through (edge pixels, shadow filtering) and still fail a broken scene (a
missing layer of buildings, no sky, a panel that is not drawn). On a failure the actual frame, the golden and a
diff (differing pixels in red over a dim copy of the golden) are written to DIR, for CI to upload.
"""
import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageChops

PIXEL_TOLERANCE = 24
MAX_DIFFERING_FRACTION = 0.02
GOLDEN_DIR = Path(__file__).resolve().parent / "golden"


def differing(actual: Image.Image, golden: Image.Image):
    """The mask of pixels off by more than PIXEL_TOLERANCE, and how many there are."""
    delta = ImageChops.difference(actual, golden)
    r, g, b = delta.split()
    worst = ImageChops.lighter(ImageChops.lighter(r, g), b)
    mask = worst.point(lambda v: 255 if v > PIXEL_TOLERANCE else 0)
    return mask, mask.histogram()[255]


def compare(name: str, actual_path: Path, out: Path) -> int:
    golden_path = GOLDEN_DIR / f"{name}.png"
    if not golden_path.exists():
        print(f"{name}: no golden at {golden_path} (python tests/golden.py update {name} {actual_path})")
        return 1
    actual = Image.open(actual_path).convert("RGB")
    golden = Image.open(golden_path).convert("RGB")
    if actual.size != golden.size:
        print(f"{name}: size {actual.size} but the golden is {golden.size}")
        _write(out, name, actual, golden, None)
        return 1
    mask, count = differing(actual, golden)
    fraction = count / (actual.width * actual.height)
    print(f"{name}: {count} pixels differ by more than {PIXEL_TOLERANCE} ({fraction:.2%}, limit {MAX_DIFFERING_FRACTION:.2%})")
    if fraction <= MAX_DIFFERING_FRACTION:
        return 0
    _write(out, name, actual, golden, mask)
    print(f"{name}: failed; actual, golden and diff are in {out}")
    return 1


def _write(out: Path, name: str, actual: Image.Image, golden: Image.Image, mask) -> None:
    out.mkdir(parents=True, exist_ok=True)
    actual.save(out / f"{name}-actual.png")
    shutil.copyfile(GOLDEN_DIR / f"{name}.png", out / f"{name}-golden.png")
    if mask is not None:
        dim = golden.point(lambda v: v // 3)
        dim.paste(Image.new("RGB", golden.size, (255, 0, 0)), mask=mask)
        dim.save(out / f"{name}-diff.png")


def main() -> int:
    p = argparse.ArgumentParser()
    p.add_argument("mode", choices=["run"])
    p.add_argument("name")
    p.add_argument("--out", type=Path, required=True)
    split = sys.argv.index("--")
    a = p.parse_args(sys.argv[1:split])
    command = sys.argv[split + 1 :]
    a.out.mkdir(parents=True, exist_ok=True)
    actual_path = a.out / f"{a.name}.png"
    actual_path.unlink(missing_ok=True)
    if subprocess.run(command).returncode != 0 or not actual_path.exists():
        print(f"{a.name}: the render failed")
        return 1
    if os.environ.get("OTW_UPDATE_GOLDENS") == "1":
        GOLDEN_DIR.mkdir(exist_ok=True)
        Image.open(actual_path).convert("RGB").save(GOLDEN_DIR / f"{a.name}.png", optimize=True)
        print(f"{a.name}: golden updated")
        return 0
    return compare(a.name, actual_path, a.out)


if __name__ == "__main__":
    sys.exit(main())
