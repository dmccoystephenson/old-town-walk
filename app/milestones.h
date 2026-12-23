// Play milestones: how far a visitor has got with the walk, in the order they are usually met. The browser game
// (app/web_main.cpp) watches the walker and tells the arcade's page about each one once. Pure: tested without a GPU.
#pragma once

#include <cstddef>
#include <set>
#include <vector>

#include "otw.h"
#include "places.h"

namespace otw {

constexpr const char* kMilestoneIds[] = {"walked-50m", "first-landmark", "five-landmarks", "every-landmark", "flew"};
constexpr double kWalkedMetres = 50;

class Milestones {
public:
    // One frame at (east, north): `moved` metres covered on foot or by bike in it (not travelled to), `flying` whether
    // in flight. Landmarks count only from the ground. Calls announce(id) for each milestone reached for the first time.
    template <class Announce>
    void watch(const std::vector<Place>& places, double east, double north, double moved, bool flying, Announce announce) {
        walked_ += moved;
        if (!flying) {
            for (size_t i = 0; i < places.size(); ++i) {
                if (placeDistance(places[i], east, north) <= kPlaceReach) seen_.insert(i);
            }
        }
        const bool reached[] = {walked_ >= kWalkedMetres, !seen_.empty(), seen_.size() >= 5,
                                !places.empty() && seen_.size() == places.size(), flying};
        unsigned bit = 1;
        for (size_t i = 0; i < sizeof reached / sizeof reached[0]; ++i, bit <<= 1) {
            if (!reached[i] || (announced_ & bit)) continue;
            announced_ |= bit;
            announce(kMilestoneIds[i]);
        }
    }

private:
    double walked_ = 0;
    std::set<size_t> seen_;
    unsigned announced_ = 0;
};

}  // namespace otw
