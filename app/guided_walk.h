// The guided walk: the landmarks one after another, with how far to the next and which way. Pure: tested without a GPU.
#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "otw.h"
#include "places.h"

namespace otw {

class GuidedWalk {
public:
    bool active() const { return active_; }
    size_t next() const { return next_; }
    size_t count() const { return count_; }

    // Begins at the first landmark. False when there are none.
    bool start(size_t count) {
        count_ = count;
        next_ = 0;
        active_ = count > 0;
        return active_;
    }
    void stop() { active_ = false; }

    // Moves on to the landmark after this one. False, with the walk over, when this was the last.
    bool skip() {
        if (!active_) return false;
        if (++next_ >= count_) {
            active_ = false;
            return false;
        }
        return true;
    }

    // Called as the player moves. Returns the landmark just come to (within kPlaceReach), and moves on to the next, or
    // ends the walk after the last. nullptr otherwise.
    const Place* update(const std::vector<Place>& places, double east, double north) {
        if (!active_ || next_ >= places.size()) return nullptr;
        const Place& here = places[next_];
        if (placeDistance(here, east, north) > kPlaceReach) return nullptr;
        skip();
        return &here;
    }

private:
    bool active_ = false;
    size_t next_ = 0, count_ = 0;
};

// Degrees to turn from facing `yawDeg` (0 north, 90 east) to face the way from here to the spot, 0 to 360: 0 straight
// ahead, 90 to the right.
inline float turnToFace(float yawDeg, double fromEast, double fromNorth, double toEast, double toNorth) {
    const double bearing = std::atan2(toEast - fromEast, toNorth - fromNorth) * 180.0 / 3.14159265358979;
    const double turn = std::fmod(bearing - static_cast<double>(yawDeg) + 720.0, 360.0);
    return static_cast<float>(turn);
}

inline const char* sideWord(float turnDeg) {
    if (turnDeg < 45 || turnDeg >= 315) return "ahead";
    if (turnDeg < 135) return "to your right";
    if (turnDeg < 225) return "behind you";
    return "to your left";
}

// "Next: Avery Block, 240 m": to the nearest ten metres, or kilometres from a thousand.
inline std::string nextText(const std::string& name, double metres) {
    char distance[24];
    if (metres >= 1000) std::snprintf(distance, sizeof distance, "%.1f km", metres / 1000.0);
    else std::snprintf(distance, sizeof distance, "%d m", static_cast<int>(std::lround(metres / 10.0)) * 10);
    return "Next: " + name + ", " + distance;
}

}  // namespace otw
