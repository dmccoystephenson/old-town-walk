// Old Town Walk on streetkit: the game's own names (otw::Settings and the rest of settings.h) live beside the
// library's, so otw::Walker, otw::Stream and friends are streetkit's, and otw::SdlPad, otw::TileReader and the rest of
// streetkit's app layer.
#pragma once

#include "holiday_lights.h"

namespace streetkit::app {}
namespace otw {
using namespace streetkit;
using namespace streetkit::app;
}

namespace otw {
// Where every walk begins, in metres from the map's centre: the open crossing at the north-east end of Old Town
// Square, facing south-west down the square to the bandstand. tests/python/test_start.py keeps it clear of buildings.
constexpr double kStartEast = 64, kStartNorth = 41;
constexpr float kStartYaw = 225;

constexpr double kBigTreeEast = 493579, kBigTreeNorth = 4492993;

// The Christmas lights, as Old Town Fort Collins hangs them: strings along the eaves and wraps up the street trees of the
// blocks around Old Town Square, and a big tree in the square itself, down it from where the walk begins. UTM metres.
inline HolidayPlan holidayPlan(bool on) {
    HolidayPlan p;
    p.on = on;
    p.east = 493565;
    p.north = 4492985;
    p.eaveRadius = 240;
    p.treeRadius = 130;
    p.bigTree = true;
    p.treeEast = kBigTreeEast;
    p.treeNorth = kBigTreeNorth;
    p.treeHeight = 13;
    return p;
}
}  // namespace otw
