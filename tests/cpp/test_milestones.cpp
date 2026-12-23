// The play milestones the browser game announces: each one once, at the moment it is reached and not before.
#include <cstdio>
#include <string>
#include <vector>

#include "milestones.h"

static int failures = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            ++failures;                                                                \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                              \
    } while (0)

int main() {
    using L = std::vector<std::string>;
    std::vector<otw::Place> places(6);
    for (size_t i = 0; i < places.size(); ++i) places[i].east = 1000.0 * static_cast<double>(i + 1);

    otw::Milestones milestones;
    L said;
    const auto watch = [&](double east, double moved, bool flying) {
        milestones.watch(places, east, 0, moved, flying, [&](const char* id) { said.push_back(id); });
    };

    watch(0, 0, false);
    watch(0, otw::kWalkedMetres - 1, false);
    CHECK(said.empty());
    watch(0, 1, false);
    CHECK(said == L{"walked-50m"});
    watch(1000 - otw::kPlaceReach - 1, 0, false);
    CHECK(said.size() == 1);
    watch(1000, 0, false);
    CHECK(said == (L{"walked-50m", "first-landmark"}));
    watch(1000, 0, false);  // the same one again is not another
    for (int i = 2; i <= 4; ++i) watch(1000.0 * i, 0, false);
    CHECK(said.size() == 2);
    watch(5000, 0, false);
    CHECK(said.back() == "five-landmarks");
    watch(6000, 0, true);  // flown over, not come to
    CHECK(said == (L{"walked-50m", "first-landmark", "five-landmarks", "flew"}));
    watch(6000, 0, false);
    CHECK(said.back() == "every-landmark" && said.size() == 5);
    for (int i = 0; i <= 6; ++i) watch(1000.0 * i, 100, i % 2 == 0);
    CHECK(said.size() == 5);
    return failures == 0 ? 0 : 1;
}
