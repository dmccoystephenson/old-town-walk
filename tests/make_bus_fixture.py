"""Writes tests/script/buses.transit: one test bus a few metres from where every walk begins, so that a render or a script
test sees a bus without the Transfort feed (which is not in this repository). Needs streetkit with `streetkit.transit`.

    uv run python tests/make_bus_fixture.py [out]

The bus runs east along a 120 m line 10 m north of the usual start's square, every day of 2026 and 2027, in 60 s trips
that start at 11:59:30 and 12:00:30 (so two are on the road at 12:00) and every hour from 06:00 to 22:00.
"""

import sys
from pathlib import Path

import numpy as np
from streetkit.transit.build import Service, TransitData, Trip
from streetkit.transit.writer import write_transit

ORIGIN = (493000.0, 4492500.0)   # UTM 13N; shapes are metres from here
LINE = np.array([[564.0, 543.0], [684.0, 543.0]])   # the start is at (493624, 4493033), i.e. (624, 533) from the origin


def fixture() -> TransitData:
    data = TransitData(origin=ORIGIN)
    data.routes.append(("TEST", (200, 30, 30)))
    data.shapes.append(LINE)
    data.stop_names = ["Test Stop A", "Test Stop B"]
    data.services.append(Service(mask=0b1111111, start=20260101, end=20271231))
    starts = [43170, 43230] + [h * 3600 for h in range(6, 23) if h != 12]
    for start in starts:
        data.trips.append(Trip(0, 0, 0, [(start, start, 0.0), (start + 60, start + 60, 120.0)], [0, 1]))
    return data


if __name__ == "__main__":
    out = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).parent / "script" / "buses.transit")
    write_transit(fixture(), out)
    print(out)
