// Old Town Walk on streetkit: the game's own names (otw::Settings and the rest of settings.h) live beside the
// library's, so otw::Walker, otw::Stream and friends are streetkit's.
#pragma once

#include <cmath>

namespace streetkit {}
namespace otw {
using namespace streetkit;
}

namespace otw {
// Where every walk begins, in metres from the map's centre: the open crossing at the north-east end of Old Town
// Square, facing south-west down the square to the bandstand. tests/python/test_start.py keeps it clear of buildings.
constexpr double kStartEast = 64, kStartNorth = 41;
constexpr float kStartYaw = 225;
}  // namespace otw

namespace otw {
// A heading as a compass bearing, 0 up to but not including 360: one way of facing always reads the same (270, not -90).
inline float wrapDegrees(float degrees) {
    float d = std::fmod(degrees, 360.0f);
    if (d < 0) d += 360.0f;
    if (d >= 360.0f) d = 0;  // a tiny negative angle rounds up to 360 in a float
    return d;
}
}  // namespace otw
