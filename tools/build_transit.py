"""Builds the bus timetable: build/tiles/old-town.transit, from Transfort's GTFS feed.

    uv run python tools/build_transit.py [tiles-folder]

The feed is downloaded into build/fetched (never committed: it is Transfort's, and a timetable ends, so a file kept in the
repository would quietly go stale; this one is valid to the date in feed_info.txt) and reduced, with area.json, to the
trips that come near the map (streetkit's docs/TRANSIT.md). The game runs without the file, and shows no buses.
Needs a streetkit with `streetkit.transit`.
"""

import subprocess
import sys
import urllib.request
from pathlib import Path

FEED = "https://ridetransfort.com/wp-content/uploads/transfort_gtfs.zip"
ROOT = Path(__file__).resolve().parent.parent


def main(argv: list[str]) -> int:
    tiles = Path(argv[1]) if len(argv) > 1 else ROOT / "build" / "tiles"
    feed = ROOT / "build" / "fetched" / "transfort_gtfs.zip"
    feed.parent.mkdir(parents=True, exist_ok=True)
    request = urllib.request.Request(FEED, headers={"User-Agent": "old-town-walk build"})
    with urllib.request.urlopen(request, timeout=60) as response:  # noqa: S310 - a fixed https URL
        feed.write_bytes(response.read())
    out = tiles / "old-town.transit"
    return subprocess.call([sys.executable, "-m", "streetkit.transit", str(feed), str(ROOT / "area.json"), str(out)])


if __name__ == "__main__":
    sys.exit(main(sys.argv))
