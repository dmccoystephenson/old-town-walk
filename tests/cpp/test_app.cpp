// Unit tests for everything that needs no GPU: the tile and manifest readers, streaming and walking.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <chrono>
#include <string>
#include <vector>
#include <thread>

#include "otw.h"
#include "gamepad.h"
#include "bike_view.h"
#include "exe_dir.h"
#include "guided_walk.h"
#include "map_view.h"
#include "places.h"
#include "places_panel.h"
#include "script.h"
#include "night.h"
#include "settings.h"
#include "spot_panels.h"
#include "streaming.h"
#include "tile.h"
#include "tile_reader.h"
#include "ui_scale.h"
#include "walker.h"

static int failures = 0;
static std::string tilesDir = "build/tiles";
#define CHECK(c)                                                                \
    do {                                                                        \
        if (!(c)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); \
            ++failures;                                                         \
        }                                                                       \
    } while (0)

using otw::TileKey;

static std::vector<TileKey> grid(int across) {
    std::vector<TileKey> out;
    for (int y = 0; y < across; ++y) {
        for (int x = 0; x < across; ++x) out.push_back({x, y});
    }
    return out;
}

static bool has(const std::vector<TileKey>& v, TileKey k) { return std::find(v.begin(), v.end(), k) != v.end(); }

static void testStreaming() {
    CHECK(otw::tileDistance({0, 0}, 250, 250, 500) == 0);
    CHECK(std::fabs(otw::tileDistance({1, 0}, 250, 250, 500) - 250) < 1e-9);
    CHECK(std::fabs(otw::tileDistance({1, 1}, 400, 400, 500) - std::hypot(100.0, 100.0)) < 1e-9);

    otw::StreamConfig c;
    c.loadRadius = 300;
    c.unloadRadius = 400;
    c.maxTiles = 60;
    const auto all = grid(10);
    // From nothing: the tile underfoot comes first, then only what is in range.
    auto p = otw::planStreaming(all, {}, 2250, 2250, 500, c);
    CHECK(!p.load.empty() && p.load[0] == (TileKey{4, 4}));
    CHECK(p.load.size() == 5 && p.unload.empty());  // the tile and its four sides; corners are 353 m off
    CHECK(!has(p.load, {2, 4}));

    // Loaded tiles are not asked for again.
    std::set<TileKey> loaded(p.load.begin(), p.load.end());
    CHECK(otw::planStreaming(all, loaded, 2250, 2250, 500, c).load.empty());

    // Hysteresis: a tile past the load radius but inside the unload radius stays, so an edge walk does not thrash.
    std::set<TileKey> one{{0, 0}};
    CHECK(otw::planStreaming(all, one, 850, 250, 500, c).unload.empty());
    CHECK(has(otw::planStreaming(all, one, 901, 250, 500, c).unload, {0, 0}));

    // The budget caps what loads, keeps the nearest, and counts tiles being unloaded as free.
    c.maxTiles = 2;
    p = otw::planStreaming(all, {}, 2250, 2250, 500, c);
    CHECK(p.load.size() == 2 && p.load[0] == (TileKey{4, 4}));
    std::set<TileKey> full{{9, 9}, {4, 4}};
    p = otw::planStreaming(all, full, 2250, 2250, 500, c);
    CHECK(p.unload.size() == 1 && p.load.size() == 1);

    // Off the data: nothing to load, and no crash.
    c.maxTiles = 60;
    CHECK(otw::planStreaming(all, {}, -5000, -5000, 500, c).load.empty());
}

static otw::Tile squareTile() {
    otw::Tile t;
    t.key = {3, 7};
    t.size = 20;
    t.cell = 1;
    t.samples = 21;
    for (int r = -1; r <= 21; ++r) {
        for (int c = -1; c <= 21; ++c) t.heights.push_back(static_cast<float>(c) * 0.1f);
    }
    t.footprints.push_back({{8, 8, 12, 8, 12, 12, 8, 12}});
    t.trees.push_back({4, 0, 4, 9, 3, 0, 1, 0});
    return t;
}

static void testWalking() {
    const otw::Tile t = squareTile();
    CHECK(std::fabs(t.heightAt(5, 5) - 0.5f) < 1e-5f);
    CHECK(std::fabs(t.heightAt(5.5f, 2) - 0.55f) < 1e-5f);
    otw::Solids solids;
    solids.add(t, 100, 200);
    CHECK(solids.inside(110, 210) && !solids.inside(107, 210));
    auto anywhere = [](float, float) { return true; };

    {
        // Flight: over walls, toward the view, never into the ground, and only as far as the map goes.
        auto ground = [](float x, float) { return x * 0.01f; };
        auto mapped = [](float x, float) { return x < 1000.0f; };
        otw::Walker f;
        f.x = 100;
        f.z = 210;
        f.eyeY = 50;
        f.yawDeg = 90;
        f.fly(mapped, ground, 1, 0, 0, false, 1.0f);
        CHECK(std::fabs(f.x - (100 + otw::kFlySpeed)) < 1e-3f && std::fabs(f.eyeY - 50) < 1e-3f);
        CHECK(solids.inside(110, 210));  // the flight above went straight through this building
        f.fly(mapped, ground, 1, 0, 0, true, 1.0f);
        CHECK(std::fabs(f.x - (120 + otw::kFlyFastSpeed)) < 1e-3f);
        f.fly(mapped, ground, 0, 1, 0, false, 1.0f);  // right of east is south
        CHECK(std::fabs(f.z - (210 + otw::kFlySpeed)) < 1e-3f);
        f.pitchDeg = -45;  // diving goes down as well as along
        const float before = f.eyeY;
        f.fly(mapped, ground, 1, 0, 0, false, 0.5f);
        CHECK(f.eyeY < before);
        f.pitchDeg = 0;
        f.fly(mapped, ground, 0, 0, -1, true, 100.0f);
        CHECK(std::fabs(f.eyeY - (ground(f.x, f.z) + otw::kFlyClearance)) < 1e-3f);
        f.fly(mapped, ground, 0, 0, 1, true, 100.0f);
        CHECK(std::fabs(f.eyeY - (ground(f.x, f.z) + otw::kFlyCeiling)) < 1e-3f);
        f.fly(mapped, ground, 1, 0, 0, true, 100.0f);
        CHECK(f.x < 1000);  // the edge of the map stops a flight
        const float z0 = f.z;
        f.yawDeg = 135;  // and it can be slid along
        f.fly(mapped, ground, 1, 0, 0, false, 1.0f);
        CHECK(f.z > z0 && f.x < 1000);

        {
            // A jump rises about a metre, comes down, and cannot be repeated in the air.
            otw::Walker j;
            j.jump();
            float top = 0;
            int frames = 0;
            for (; frames < 300 && (frames == 0 || j.hop > 0); ++frames) {
                if (frames == 10) j.jump();
                j.stepHop(1.0f / 60.0f);
                top = std::max(top, j.hop);
            }
            CHECK(top > 1.0f && top < 1.3f);
            CHECK(j.hop == 0 && j.hopSpeed == 0 && frames > 40 && frames < 70);
            j.jump();
            CHECK(j.hopSpeed == otw::kJumpSpeed);
        }
        otw::Walker quick;  // A chosen speed, and Shift scaling it.
        quick.x = 100;
        quick.yawDeg = 90;
        quick.fly(mapped, ground, 1, 0, 0, false, 1.0f, 200.0f);
        CHECK(std::fabs(quick.x - 300) < 1e-2f);
        quick.fly(mapped, ground, 1, 0, 0, true, 1.0f, 100.0f);
        CHECK(std::fabs(quick.x - 700) < 1e-2f);
        CHECK(otw::stepViewRadius(700, 1) == 800.0f && otw::stepViewRadius(700, -1) == 600.0f);
        CHECK(otw::stepViewRadius(1500, 1) == otw::kMaxViewRadius && otw::stepViewRadius(200, -1) == otw::kMinViewRadius);
        CHECK(otw::stepViewRadius(733, 1) == 800.0f);  // a --radius between steps lands on one
        {
            // The longest view fits Strata's mesh limit anywhere on a full map, with nothing dropped by the budget.
            std::vector<otw::TileKey> all;
            for (int y = 0; y < 40; ++y)
                for (int x = 0; x < 40; ++x) all.push_back({x, y});
            otw::StreamConfig longest;
            longest.loadRadius = otw::kMaxViewRadius;
            longest.unloadRadius = otw::kMaxViewRadius + 200;
            const auto plan = otw::planStreaming(all, {}, 10000, 10000, 500, longest);
            size_t reach = 0;
            for (const auto& k : all) reach += otw::tileDistance(k, 10000, 10000, 500) <= otw::kMaxViewRadius;
            CHECK(reach <= static_cast<size_t>(longest.maxTiles) && plan.load.size() == reach);
        }
        CHECK(otw::stepFov(70, 1) == 75.0f && otw::stepFov(110, 1) == otw::kMaxFov && otw::stepFov(40, -1) == otw::kMinFov);
        {
            // Settings come back as they went in, and a bad file cannot do harm.
            otw::Settings chosen;
            chosen.flySpeed = 152.59f;
            chosen.viewRadius = 1200;
            chosen.sensitivity = 0.075f;
            chosen.fov = 95;
            chosen.panel = false;
            chosen.invertLook = true;
            const otw::Settings back = otw::parseSettings(otw::formatSettings(chosen));
            CHECK(std::fabs(back.flySpeed - chosen.flySpeed) < 0.01f && back.viewRadius == 1200 && back.fov == 95 && !back.panel);
            CHECK(std::fabs(back.sensitivity - chosen.sensitivity) < 0.001f && back.invertLook);
            const otw::Settings bad = otw::parseSettings("fly_speed 99999\nfov banana\nmystery 3\nview_radius -5\n");
            CHECK(bad.flySpeed == otw::kMaxFlySpeed && bad.fov == 70 && bad.viewRadius == otw::kMinViewRadius);
            CHECK(otw::parseSettings("").flySpeed == 20);
            // Reduced motion is off until asked for, and the longest possible file still reaches it.
            CHECK(!otw::Settings{}.reduceMotion && !otw::parseSettings("").reduceMotion);
            CHECK(otw::parseSettings("reduce_motion 1\n").reduceMotion && !otw::parseSettings("reduce_motion 0\n").reduceMotion);
            CHECK(!otw::parseSettings("reduce_motion banana\n").reduceMotion);
            CHECK(!otw::parseSettings(otw::formatSettings(otw::Settings{})).reduceMotion);
            otw::Settings longest;
            longest.flySpeed = otw::kMaxFlySpeed;
            longest.walkSpeed = otw::kMaxWalkSpeed;
            longest.viewRadius = otw::kMaxViewRadius;
            longest.sensitivity = otw::kMaxSensitivity;
            longest.fov = otw::kMaxFov;
            longest.bikeSpeed = otw::kMaxBikeSpeed;
            longest.reduceMotion = true;
            const otw::Settings kept = otw::parseSettings(otw::formatSettings(longest));
            CHECK(kept.reduceMotion && kept.bikeSpeed == otw::kMaxBikeSpeed);
            // The spot where the player left off comes back, and a file from before it has none.
            CHECK(otw::Settings{}.map && otw::parseSettings("").map && !otw::parseSettings("map 0\n").map);
            otw::Settings hidden;
            hidden.map = false;
            CHECK(!otw::parseSettings(otw::formatSettings(hidden)).map);
            CHECK(!otw::Settings{}.spot.saved && !otw::parseSettings("fly_speed 30\nfov 80\n").spot.saved);
            otw::Settings left = longest;
            left.spot = {true, -1234.56f, 987.65f, 359.9f, -85, 2000, true, true};
            const otw::Spot placed = otw::parseSettings(otw::formatSettings(left)).spot;
            CHECK(placed.saved && std::fabs(placed.east + 1234.56f) < 0.01f && std::fabs(placed.north - 987.65f) < 0.01f);
            CHECK(std::fabs(placed.yaw - 359.9f) < 0.1f && placed.pitch == -85 && placed.height == 2000 && placed.flying && placed.riding);
            CHECK(otw::parseSettings(otw::formatSettings(left)).bikeSpeed == otw::kMaxBikeSpeed);  // the longer file is not cut off
            const otw::Spot wild = otw::parseSettings("spot_saved 1\nspot_east 1e9\nspot_north banana\nspot_pitch 400\n").spot;
            CHECK(wild.saved && wild.east == otw::kSpotLimit && wild.north == 0 && wild.pitch == 85);
        }
        CHECK(otw::frameStep(0.016f) == 0.016f && otw::frameStep(0.2f) == 0.2f && otw::frameStep(3.0f) == 0.25f);
        CHECK(std::string(otw::compass(0)) == "N" && std::string(otw::compass(359)) == "N");
        CHECK(std::string(otw::compass(90)) == "E" && std::string(otw::compass(225)) == "SW");
        const std::string panel = otw::hudText({true, 40, 700, 120, 90, 58, 11, 0, 0.5f});
        CHECK(panel.find("clock   12:00") != std::string::npos);
        CHECK(otw::hudText({true, 40, 700, 120, 90, 58, 11, 0, 0.75f}).find("clock   18:00") != std::string::npos);
        CHECK(panel.find("flying  40 m/s") != std::string::npos && panel.find("view    700 m") != std::string::npos);
        CHECK(panel.find("facing  E") != std::string::npos && panel.find("tiles   11") != std::string::npos);
        CHECK(otw::hudText({false, 1.4f, 700, 1.65f, 0, 60, 4, 0, 0.5f}).find("on foot  1.4 m/s") != std::string::npos);
        otw::HudState running{false, 5, 700, 1.65f, 0, 60, 4, 0, 0.5f};
        running.running = true;
        CHECK(otw::hudText(running).find("running  5.0 m/s") != std::string::npos);
        CHECK(otw::hudText({true, 40, 700, 120, 90, 58, 11, 3, 0.5f}).find("tiles   11 +3 loading") != std::string::npos);
        CHECK(panel.find("loading") == std::string::npos);
        CHECK(otw::stepSpeed(20, 1, 5, 800) == 25.0f);
        CHECK(std::fabs(otw::stepSpeed(25, -1, 5, 800) - 20.0f) < 1e-4f);
        CHECK(otw::stepSpeed(790, 1, 5, 800) == 800.0f && otw::stepSpeed(5, -1, 5, 800) == 5.0f);

        otw::Walker land;  // Landing on a roof steps off it.
        land.x = 110;
        land.z = 210;
        CHECK(solids.inside(land.x, land.z));
        land.clearOfBuildings(solids, anywhere);
        CHECK(!solids.inside(land.x, land.z));
    }

    otw::Walker p;
    p.x = 102;
    p.z = 210;
    p.yawDeg = 90;
    float f[3];
    p.forward(f);
    CHECK(f[0] > 0.99f);
    for (int i = 0; i < 60 * 10; ++i) p.step(solids, anywhere, 1, 0, false, 1.0f / 60.0f);
    CHECK(std::fabs(p.x - (108 - otw::kBodyRadius)) < 1e-3f);  // stopped at the wall
    p.step(solids, anywhere, 1, 1, true, 0.3f);                   // a long frame slides along it
    CHECK(p.z > 210.5f && p.x < 108 && !solids.inside(p.x, p.z));

    otw::Walker q;
    q.x = 101;
    q.z = 204;
    q.yawDeg = 90;
    for (int i = 0; i < 60 * 5; ++i) q.step(solids, anywhere, 1, 0, false, 1.0f / 60.0f);
    CHECK(std::fabs(q.x - (104 - otw::kTrunkRadius - otw::kBodyRadius)) < 1e-3f);  // a trunk

    otw::Walker e;  // Pace, and the edge of what is loaded.
    e.x = 0;
    e.yawDeg = 90;
    for (int i = 0; i < 60; ++i) e.step(solids, anywhere, 1, 0, false, 1.0f / 60.0f);
    CHECK(std::fabs(e.x - otw::kWalkSpeed) < 1e-3f);
    for (int i = 0; i < 60; ++i) e.step(solids, [](float x, float) { return x < 2.0f; }, 1, 0, true, 1.0f / 60.0f);
    CHECK(e.x < 2.0f && e.x > 1.8f);

    // A tile's walls leave with it.
    solids.remove(t.key);
    CHECK(!solids.inside(110, 210));
}

static void testShownSpeed() {
    otw::Bike bike;
    CHECK(otw::shownSpeed(false, bike, 1.4f, false) == 1.4f);
    CHECK(std::fabs(otw::shownSpeed(false, bike, 1.4f, true) - 5.0f) < 1e-4f);
    CHECK(otw::shownSpeed(true, bike, 20, true) == 80.0f);
    bike.riding = true;
    bike.speed = -1.5f;
    CHECK(otw::shownSpeed(false, bike, 12, true) == 1.5f);
}

static void testTravelDirection() {
    otw::Walker w;
    w.yawDeg = 90;  // looking east
    otw::Bike bike;
    float dx = 0, dz = 0;
    otw::travelDirection(w, bike, 1, 0, dx, dz);
    CHECK(std::fabs(dx - 1) < 1e-4f && std::fabs(dz) < 1e-4f);
    bike.mount(w);
    bike.heading = 0;  // riding north, still looking east
    otw::travelDirection(w, bike, 1, 1, dx, dz);
    CHECK(dx == 0 && dz == 0);  // nothing rolling, whatever is held
    bike.speed = 5;
    otw::travelDirection(w, bike, 0, 0, dx, dz);
    CHECK(std::fabs(dx) < 1e-4f && std::fabs(dz + 1) < 1e-4f);  // north, coasting
    bike.speed = -1;
    otw::travelDirection(w, bike, 0, 0, dx, dz);
    CHECK(std::fabs(dz - 1) < 1e-4f);
}

static void testBike() {
    otw::Solids none;
    auto open = [](float, float) { return true; };
    otw::Walker w;
    otw::Bike b;
    b.mount(w);
    CHECK(b.riding);
    for (int i = 0; i < 60; ++i) b.ride(w, none, open, 1, 0, false, 0.05f);
    CHECK(b.speed > 4 && b.speed <= otw::kBikeSpeed + 0.01f);
    CHECK(std::abs(w.x) < 0.01f && w.z < -8);  // north, straight ahead
    const float rolling = b.speed;
    b.ride(w, none, open, 0, 0, false, 0.5f);
    CHECK(b.speed < rolling && b.speed > 0);  // coasts
    for (int i = 0; i < 40; ++i) b.ride(w, none, open, 1, 0, true, 0.05f);
    CHECK(b.speed > otw::kBikeSpeed);  // Shift goes faster
    otw::Walker turning;
    otw::Bike t;
    t.mount(turning);
    t.ride(turning, none, open, 0, 1, false, 1);
    CHECK(t.heading == 0);  // a stopped bike does not turn on the spot
    for (int i = 0; i < 40; ++i) t.ride(turning, none, open, 1, 1, false, 0.05f);
    CHECK(t.heading > 20 && t.heading < 180 && t.lean > 0);  // an arc to the right, leaning into it
    CHECK(turning.x > 0.1f);
    for (int i = 0; i < 60; ++i) b.ride(w, none, open, -1, 0, false, 0.05f);
    CHECK(b.speed < 0 && b.speed >= -otw::kBikeReverse);  // brakes, then a slow reverse
    otw::Walker looking;
    otw::Bike v;
    v.mount(looking);
    looking.look(30, 0);
    for (int i = 0; i < 40; ++i) v.ride(looking, none, open, 1, 0, false, 0.05f);
    CHECK(std::abs(looking.yawDeg - 30) < 0.01f);  // only the rider moves the view
    for (int i = 0; i < 20; ++i) v.ride(looking, none, open, 1, 1, false, 0.05f);
    CHECK(std::abs(std::remainder(looking.yawDeg - v.heading, 360.0f) - 30) < 0.01f);  // and it turns with the bike
    otw::Walker atEdge;
    otw::Bike e;
    e.mount(atEdge);
    e.speed = 5;
    e.ride(atEdge, none, [](float, float) { return false; }, 1, 0, false, 0.1f);
    CHECK(e.speed == 0);  // a wall stops it
    CHECK(otw::hudText({false, 4.2f, 700, 1.75f, 0, 60, 4, 0, 0.5f, "", true}).find("riding  4.2 m/s") != std::string::npos);
    CHECK(otw::handlebars(b, 0, 2, 0).size() == 4);
    otw::Settings saved;
    saved.bikeSpeed = 8;
    CHECK(otw::parseSettings(otw::formatSettings(saved)).bikeSpeed == 8);
}

static void testStreets() {
    otw::Manifest m;
    CHECK(otw::parseManifest("old-town-walk-manifest 1\ntile_size 500\ntile 1 2 3 abc\nstreet 0 Linden St\nstreet 1 E Mountain Ave\n"
                             "road 0 0 0 100 0\nroad 1 50 -40 50 40\nsign 54.0 6.0 0 1\n", "x", m));
    const otw::Streets& s = m.streets;
    CHECK(s.names.size() == 2 && s.roads.size() == 2 && s.signs.size() == 1);
    CHECK(s.names[1] == "E Mountain Ave");
    CHECK(s.streetAt(10, 5, 35) == 0);
    CHECK(s.streetAt(52, 30, 35) == 1);
    CHECK(s.streetAt(10, 100, 35) == -1);
    CHECK(s.signText(s.signs[0]) == "LINDEN ST / E MOUNTAIN AVE");
    auto always = [](const otw::StreetSign&) { return true; };
    auto never = [](const otw::StreetSign&) { return false; };
    CHECK(s.signsNear(50, 0, 20, 6, always).size() == 1);
    CHECK(s.signsNear(500, 0, 20, 6, always).empty());
    CHECK(s.signsNear(50, 0, 20, 6, never).empty());
    CHECK(otw::hudText({false, 1.4f, 700, 1.65f, 0, 60, 4, 0, 0.5f, "Linden St"}).find("street  Linden St") != std::string::npos);
    CHECK(otw::hudText({false, 1.4f, 700, 1.65f, 0, 60, 4, 0, 0.5f}).find("street  -") != std::string::npos);
}

static void testPlaces() {
    otw::Manifest m;
    CHECK(otw::parseManifest("old-town-walk-manifest 1\ntile_size 500\ntile 1 2 3 abc\n"
                             "place 100.0 0.0 Old Town Square|Once a street, it became a plaza.\n"
                             "place 170.5 0.0 Avery Block|A corner block.\n"
                             "place 900.0 0.0 No sentence\nplace broken\nsomething new the viewer has not met\n", "x", m));
    CHECK(m.places.size() == 2);
    CHECK(m.tiles.size() == 1);
    const otw::Place& square = m.places[0];
    CHECK(square.name == "Old Town Square" && square.sentence == "Once a street, it became a plaza.");
    CHECK(m.places[1].east == 170.5);

    const auto close = otw::placesNear(m.places, 150, 0, 60, 5);
    CHECK(close.size() == 2 && close[0]->name == "Avery Block");
    CHECK(otw::placesNear(m.places, 150, 0, 60, 1).size() == 1);
    CHECK(otw::placesNear(m.places, 0, 900, 60, 5).empty());

    otw::PlaceWatch beginning;  // starting in a place is not arriving at it, and it stays the place you are at
    CHECK(beginning.update(m.places, 100, 5) == nullptr);
    CHECK(beginning.here() == &m.places[0] && beginning.arrivals() == 0);

    otw::PlaceWatch watch;
    CHECK(watch.update(m.places, -500, 0) == nullptr);  // nowhere in particular
    CHECK(watch.here() == nullptr);
    CHECK(watch.update(m.places, 85, 0) == &m.places[0]);  // arrives once,
    CHECK(watch.update(m.places, 85, 0) == nullptr);       // and says nothing more while standing there
    CHECK(watch.update(m.places, 100, 10) == nullptr);
    CHECK(watch.update(m.places, 65, 0) == nullptr);  // just out of reach, and back: still the same visit
    CHECK(watch.here() == &m.places[0]);
    CHECK(watch.update(m.places, 85, 0) == nullptr);
    CHECK(watch.update(m.places, 170, 0) == &m.places[1]);  // on to the next
    CHECK(watch.here() == &m.places[1]);
    CHECK(watch.update(m.places, 400, 0) == nullptr);  // away
    CHECK(watch.here() == nullptr);
    CHECK(watch.update(m.places, 170, 0) == &m.places[1]);  // a second visit counts
    CHECK(watch.arrivals() == 3);

    CHECK(otw::wrapped("one two three", 7) == "one two\nthree");
    CHECK(otw::wrapped("one two three", 40) == "one two three");
    CHECK(otw::wrapped("unbreakable word", 4) == "unbreakable\nword");
    CHECK(otw::wrapped("", 8).empty());
    CHECK(otw::widest("one two\nthree") == 7);
    CHECK(otw::widest("") == 0);
}

static otw::Streets straightRoad(double length) {
    otw::Streets s;
    s.addName(0, "Linden St");
    s.roads.push_back({0, {0, 0, length, 0}});
    return s;
}

// A wall of a building, as old_town_walk/mesh.py writes one: a quad, then the roof that ends the building.
static void addBuilding(otw::TileMesh& m, float x, float z) {
    const uint32_t base = static_cast<uint32_t>(m.positions.size() / 3);
    const float wall[12] = {x, 0, z, x + 30, 0, z, x + 30, 7, z, x, 7, z}, roof[12] = {x, 7, z, x + 30, 7, z, x + 30, 7, z + 9, x, 7, z + 9};
    m.positions.insert(m.positions.end(), wall, wall + 12);
    m.positions.insert(m.positions.end(), roof, roof + 12);
    for (int i = 0; i < 4; ++i) m.normals.insert(m.normals.end(), {0, 0, -127, 0});
    for (int i = 0; i < 4; ++i) m.normals.insert(m.normals.end(), {0, 127, 0, 0});
    for (uint32_t face : {base, base + 4}) m.indices.insert(m.indices.end(), {face, face + 1, face + 2, face, face + 2, face + 3});
}

static void testNight() {
    // The sun: Strata's, which has no seasons, so noon stands 90 degrees less the latitude.
    CHECK(std::fabs(otw::sunElevation(0.5f, 40) - 50) < 0.01f);
    CHECK(std::fabs(otw::sunElevation(0.0f, 40) + 50) < 0.01f);
    CHECK(std::fabs(otw::sunElevation(0.25f, 40)) < 0.01f);
    CHECK(std::fabs(otw::sunElevation(0.75f, 40)) < 0.01f);
    CHECK(std::fabs(otw::sunElevation(1.25f, 40)) < 0.01f);  // a time past midnight wraps

    // The fade: nothing by day, everything at night, and no jump between.
    CHECK(otw::nightLevel(50) == 0 && otw::nightLevel(6) == 0);
    CHECK(otw::nightLevel(-6) == 1 && otw::nightLevel(-50) == 1);
    CHECK(std::fabs(otw::nightLevel(0) - 0.5f) < 0.001f);
    float last = 0;
    for (float t = 0.5f; t <= 1.0f; t += 0.0005f) {  // noon to midnight
        const float level = otw::nightLevel(otw::sunElevation(t, 40.6f));
        CHECK(level >= last && level - last < 0.02f);
        last = level;
    }
    CHECK(last == 1);
    CHECK(otw::nightLevel(otw::sunElevation(0.3f, 40)) == otw::nightLevel(otw::sunElevation(0.7f, 40)));  // as it set, it rises

    // Lamps stand beside a road, evenly, on alternate sides.
    const otw::Streets road = straightRoad(1000);
    const auto lamps = otw::placeLamps(road);
    const size_t expected = static_cast<size_t>(1000 / otw::kLampSpacing) + 1;
    CHECK(lamps.size() == expected);
    for (size_t i = 0; i < lamps.size(); ++i) {
        CHECK(std::fabs(std::fabs(lamps[i].north) - otw::kLampSide) < 0.01);
        if (i == 0) continue;
        CHECK(std::fabs(lamps[i].east - lamps[i - 1].east - otw::kLampSpacing) < 0.01);
        CHECK(lamps[i].north * lamps[i - 1].north < 0);
    }
    // One that would land on a road crossing nearby goes to the other side, and none stands on either.
    otw::Streets crossed = road;
    crossed.roads.push_back({0, {0, 7, 1000, 7}});
    for (const otw::Lamp& l : otw::placeLamps(crossed)) CHECK(crossed.streetAt(l.east, l.north, otw::kLampKerb) < 0);
    // The same road twice gets no second row, and nothing without a name gets lamps.
    otw::Streets twice = road;
    twice.roads.push_back(road.roads[0]);
    CHECK(otw::placeLamps(twice).size() == lamps.size());
    otw::Streets unnamed;
    unnamed.roads.push_back({5, {0, 0, 500, 0}});
    CHECK(otw::placeLamps(unnamed).empty());
    // However much road there is, the count stops at the bound. Far enough apart that no road is near another.
    otw::Streets sprawl;
    sprawl.addName(0, "Long Rd");
    for (int i = 0; i < 50; ++i) sprawl.roads.push_back({0, {0, i * 40.0, 2000, i * 40.0}});
    const auto many = otw::placeLamps(sprawl);
    CHECK(many.size() == otw::kMostLamps);
    for (size_t i = 0; i + 1 < many.size(); i += 97) CHECK(std::hypot(many[i].east - many[i + 1].east, many[i].north - many[i + 1].north) >= otw::kLampGap);

    // A pool is a patch of ground; its strength dies away to its edge.
    otw::GlowMesh pool;
    otw::addPool(pool, 10, 20, [](float x, float) { return x * 0.1f; });
    CHECK(pool.vertices() == static_cast<size_t>(otw::kPoolGrid * otw::kPoolGrid) && pool.uvs.size() == pool.vertices() * 2);
    CHECK(std::fabs(pool.positions[1] - ((10 - otw::kPoolRadius) * 0.1f + otw::kPoolLift)) < 0.001f);
    CHECK(otw::poolShape(0) == 1 && otw::poolShape(1) == 0 && otw::poolShape(1.4f) == 0 && otw::poolShape(0.5f) < 1);

    // Windows: the same building lights the same way every time, on the wall itself, and not every building lights.
    otw::TileMesh town;
    for (int i = 0; i < 200; ++i) addBuilding(town, static_cast<float>(i % 20) * 40, static_cast<float>(i / 20) * 30);
    const otw::GlowMesh windows = otw::litWindows(town, 500, 1000), again = otw::litWindows(town, 500, 1000);
    CHECK(windows.positions == again.positions && windows.uvs == again.uvs);
    const size_t quads = windows.indices.size() / 6;
    // 200 buildings of 8 bays on 2 floors, a share of buildings by a share of windows.
    CHECK(quads > 200 * 16 * otw::kLitBuildings * otw::kLitWindows / 10000 / 2 && quads < 200 * 16 * otw::kLitBuildings * otw::kLitWindows / 10000 * 2);
    size_t lit = 0;
    for (int i = 0; i < 200; ++i) {
        otw::TileMesh one;
        addBuilding(one, static_cast<float>(i % 20) * 40, static_cast<float>(i / 20) * 30);
        lit += otw::litWindows(one, 0, 0).empty() ? 0 : 1;
    }
    CHECK(lit > 40 && lit < 160);
    for (size_t i = 0; i < windows.vertices(); ++i) {
        CHECK(std::fabs(std::fmod(windows.positions[i * 3 + 2] - 1000 + otw::kWindowLift, 30.0f)) < 0.01f);  // just out from the wall
        CHECK(windows.positions[i * 3 + 1] >= otw::kWindowSill && windows.positions[i * 3 + 1] <= 7);        // and within it
    }
    otw::TileMesh shed;  // too low to live in
    addBuilding(shed, 0, 0);
    for (size_t i = 7; i < 24; i += 3) shed.positions[i] *= 0.3f;
    CHECK(otw::litWindows(shed, 0, 0).empty());
    otw::TileMesh crowded;
    for (int i = 0; i < 4000; ++i) addBuilding(crowded, static_cast<float>(i), static_cast<float>(i) * 0.5f);
    CHECK(otw::litWindows(crowded, 0, 0).indices.size() / 6 <= otw::kMostWindows);
    CHECK(otw::windowStageLevel(0, 0) == 0 && otw::windowStageLevel(0, 1) == 1 && otw::windowStageLevel(otw::kWindowStages - 1, 1) == 1);
    CHECK(otw::windowStageLevel(otw::kWindowStages - 1, 0.3f) < otw::windowStageLevel(0, 0.3f));

    // Real lights: within budget, and handed on by fading, never by snapping.
    otw::LightSlots slots;
    slots.choose({1, 2, 3}, 2);
    CHECK(slots.slots().size() == 2);
    slots.settle();
    CHECK(slots.slots()[0].lamp == 1 && slots.slots()[0].level == 1 && slots.slots()[1].lamp == 2);
    std::vector<int> wanted = {7, 2};
    float seven = 0;
    for (int frame = 0; frame < 300; ++frame) {
        if (frame % 15 == 0) slots.choose(wanted, 2);
        const auto before = slots.slots();
        slots.tick(1.0f / 60.0f);
        for (size_t i = 0; i < 2; ++i) {
            if (slots.slots()[i].lamp == before[i].lamp) CHECK(std::fabs(slots.slots()[i].level - before[i].level) <= 1.0f / 60.0f / otw::LightSlots::kFadeSeconds + 0.0001f);
            else CHECK(before[i].level < 0.02f && slots.slots()[i].level < 0.02f);  // a slot only changes hands dark
            if (slots.slots()[i].lamp == 7) seven = slots.slots()[i].level;
        }
    }
    CHECK(seven == 1);
    CHECK(slots.slots()[1].lamp == 2 && slots.slots()[1].level == 1);  // and the one that stayed wanted never flickered
}

static void testTreesNear() {
    struct Item { float position[3]; };
    std::vector<Item> all, out;
    for (int i = 0; i < 300; ++i) all.push_back({{static_cast<float>(i * 3), 0, 0}});   // a row of trees, 3 m apart
    otw::nearItems(all, 0, 0, 180, 600, out);
    int inner = 0, outer = 0;   // not near and far: Windows headers define those
    for (const Item& item : out) (item.position[0] <= 180 ? inner : outer)++;
    CHECK(inner == 61);                    // every tree out to 180 m
    CHECK(outer > 30 && outer < 110);          // about one in three of the 140 between 180 and 600 m
    for (const Item& item : out) CHECK(item.position[0] <= 600);
    otw::nearItems(all, 0, 0, 180, 600, out);
    CHECK(static_cast<int>(out.size()) == inner + outer);   // the same trees every frame
    CHECK(otw::treeReach(0) == 300 && otw::treeReach(1000) == 800);
}

static void testFiles() {
    otw::Manifest m;
    std::string err;
    CHECK(!otw::loadManifest("no-such-dir", m, &err) && !err.empty());
    otw::Tile t;
    CHECK(!otw::loadTile("no-such.tile", t, &err));

    const std::string dir = tilesDir;
    if (!otw::loadManifest(dir, m, &err)) {
        std::puts("build/tiles not built; skipping the real-tile checks");
        return;
    }
    CHECK(m.tileSize == 500 && m.tiles.size() == 16 && std::fabs(m.latitude - 40.6) < 1);
    const TileKey k = m.tiles[5];
    CHECK(otw::loadTile(m.path(k), t, &err));
    CHECK(t.key == k && t.samples == 251 && t.meshes.size() >= 1);
    CHECK(t.heights.size() == 253u * 253u && t.colors.size() == 251u * 251u * 3);

    // A truncated copy is refused.
    std::FILE* in = std::fopen(m.path(k).c_str(), "rb");
    std::fseek(in, 0, SEEK_END);
    std::string bytes(static_cast<size_t>(std::ftell(in)), '\0');
    std::fseek(in, 0, SEEK_SET);
    CHECK(std::fread(&bytes[0], 1, bytes.size(), in) == bytes.size());
    std::fclose(in);
    std::FILE* out = std::fopen("truncated.tile", "wb");
    std::fwrite(bytes.data(), 1, bytes.size() / 2, out);
    std::fclose(out);
    otw::Tile bad;
    CHECK(!otw::loadTile("truncated.tile", bad, &err));
    // The browser reads the same bytes from memory: whole, they parse; cut short or foreign, they do not.
    otw::Tile fromMemory;
    CHECK(otw::parseTile(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), fromMemory, &err));
    CHECK(fromMemory.key == k && fromMemory.samples == t.samples && fromMemory.trees.size() == t.trees.size());
    CHECK(!otw::parseTile(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size() / 2, fromMemory, &err));
    CHECK(!otw::parseTile(reinterpret_cast<const uint8_t*>("not a tile at all"), 17, fromMemory, &err));
    otw::Manifest none;
    CHECK(!otw::parseManifest("nothing here", "tiles", none));
    CHECK(otw::parseManifest("old-town-walk-manifest 1\ntile_size 500\ntile 1 2\n", "tiles", none));
    CHECK(none.tiles.size() == 1 && none.path({1, 2}) == "tiles/1_2.tile");
    std::remove("truncated.tile");

    // Neighbours agree along their shared edge, where a seam would show.
    if (m.has({k.ix + 1, k.iy})) {
        otw::Tile east;
        CHECK(otw::loadTile(m.path({k.ix + 1, k.iy}), east, &err));
        float worst = 0;
        for (int r = 0; r < t.samples; ++r) worst = std::max(worst, std::fabs(t.height(t.samples - 1, r) - east.height(0, r)));
        CHECK(worst == 0);
    }
}

static void testFindTiles() {
    namespace fs = std::filesystem;
    const fs::path top = fs::temp_directory_path() / "old_town_walk_find_tiles";
    fs::remove_all(top);
    fs::create_directories(top / "unzipped" / "tiles");
    fs::create_directories(top / "build" / "app" / "Release");
    fs::create_directories(top / "build" / "tiles");
    std::ofstream(top / "unzipped" / "tiles" / "manifest.txt") << "x";
    std::ofstream(top / "build" / "tiles" / "manifest.txt") << "x";
    CHECK(fs::path(otw::tilesNear(top / "unzipped" / "old-town-walk.exe")) == top / "unzipped" / "tiles");
    CHECK(fs::path(otw::tilesNear(top / "build" / "app" / "old-town-walk")) == top / "build" / "tiles");
    CHECK(fs::path(otw::tilesNear(top / "build" / "app" / "Release" / "old-town-walk.exe")) == top / "build" / "tiles");
    fs::create_directories(top / "empty" / "a" / "b" / "c");
    CHECK(otw::tilesNear(top / "empty" / "a" / "b" / "c" / "old-town-walk").empty());
    fs::remove_all(top);
}

// The help pages fit the panel: 20 lines at most, each 33 characters at most.
static void testHelpFits() {
    for (const char* page : {otw::kHelpText, otw::kHelpMore}) {
        int lines = 1;
        size_t run = 0;
        for (const char* c = page; *c; ++c) {
            if (*c == '\n') {
                ++lines;
                run = 0;
            } else {
                CHECK(++run <= 33);
            }
        }
        CHECK(lines <= 20);
    }
}

// The README's Controls table is the help panel, word for word (both pages, without the page-2 footer): a key renamed in
// one place fails here until the other follows.
static void testReadmeControlsMatchHelp() {
    std::ifstream in(std::string(OTW_SOURCE_DIR) + "/README.md");
    CHECK(in.good());
    std::vector<std::string> readme, help;
    bool inside = false;
    for (std::string line; std::getline(in, line);) {
        if (line.find("<!-- controls:end -->") != std::string::npos) inside = false;
        if (inside && line.rfind("| ", 0) == 0 && line != "| Key | What it does |") readme.push_back(line);
        if (line.find("<!-- controls:begin -->") != std::string::npos) inside = true;
    }
    for (const char* page : {otw::kHelpText, otw::kHelpMore}) {
        std::istringstream text(page);
        for (std::string line; std::getline(text, line);) {
            if (line.empty()) break;  // page 2 ends its keys with a blank line, then repeats H and Esc
            const size_t gap = line.find("  ");  // the key column ends at the first double space
            CHECK(gap != std::string::npos);
            if (gap == std::string::npos) continue;
            help.push_back("| " + line.substr(0, gap) + " | " + line.substr(line.find_first_not_of(' ', gap)) + " |");
        }
    }
    CHECK(readme.size() == help.size());
    for (size_t i = 0; i < std::min(readme.size(), help.size()); ++i) {
        if (readme[i] != help[i]) std::fprintf(stderr, "README controls row %zu: \"%s\" but the help says \"%s\"\n", i + 1, readme[i].c_str(), help[i].c_str());
        CHECK(readme[i] == help[i]);
    }
}

static void testTimePresets() {
    CHECK(otw::timePresetForKey(30) == 0 && otw::timePresetForKey(33) == 3 && otw::timePresetForKey(29) == -1 && otw::timePresetForKey(34) == -1);
    CHECK(std::string(otw::kTimePresets[0].name) == "Dawn" && std::string(otw::kTimePresets[1].name) == "Noon");
    CHECK(std::string(otw::kTimePresets[2].name) == "Dusk" && std::string(otw::kTimePresets[3].name) == "Night");
    for (const otw::TimePreset& p : otw::kTimePresets) CHECK(p.time >= 0 && p.time < 1);
    CHECK(otw::kTimePresets[1].time == 0.5f && otw::kTimePresets[0].time < otw::kTimePresets[1].time && otw::kTimePresets[2].time > otw::kTimePresets[1].time);
    CHECK(otw::timePresetText(1) == "Noon, 12:00" && otw::timePresetText(0) == "Dawn, 06:29" && otw::timePresetText(3) == "Night, 22:05");
}

static void testGuidedWalk() {
    std::vector<otw::Place> places = {{0, 0, "A", "a"}, {300, 0, "B", "b"}, {300, 400, "C", "c"}};
    otw::GuidedWalk walk;
    CHECK(!walk.active() && !walk.start(0) && !walk.active() && walk.update(places, 0, 0) == nullptr);
    CHECK(walk.start(places.size()) && walk.active() && walk.next() == 0 && walk.count() == 3);
    // Far from the first landmark nothing happens; within its reach it is told once, and the walk moves on.
    CHECK(walk.update(places, 100, 0) == nullptr && walk.next() == 0);
    const otw::Place* came = walk.update(places, 10, 10);
    CHECK(came == &places[0] && walk.next() == 1 && walk.active());
    CHECK(walk.update(places, 10, 10) == nullptr);  // standing at A again is not B
    CHECK(walk.skip() && walk.next() == 2);
    came = walk.update(places, 300, 390);  // the last one: told, and the walk is over
    CHECK(came == &places[2] && !walk.active());
    CHECK(!walk.skip() && walk.update(places, 300, 400) == nullptr);
    CHECK(walk.start(places.size()) && walk.skip() && walk.skip() && !walk.skip() && !walk.active());  // skipping past the last ends it
    walk.start(places.size());
    walk.stop();
    CHECK(!walk.active());
    // Which way to turn: 0 ahead, 90 right. Facing north, a spot to the east is to the right.
    CHECK(std::fabs(otw::turnToFace(0, 0, 0, 100, 0) - 90) < 0.01f && std::fabs(otw::turnToFace(0, 0, 0, 0, 100)) < 0.01f);
    CHECK(std::fabs(otw::turnToFace(90, 0, 0, 100, 0)) < 0.01f && std::fabs(otw::turnToFace(350, 0, 0, 0, 100) - 10) < 0.01f);
    CHECK(std::fabs(otw::turnToFace(10, 0, 0, 0, 100) - 350) < 0.01f);
    // One way of facing reads as one bearing: 270, never -90.
    CHECK(otw::wrapDegrees(-90) == 270 && otw::wrapDegrees(270) == 270 && otw::wrapDegrees(450) == 90);
    CHECK(otw::wrapDegrees(0) == 0 && otw::wrapDegrees(360) == 0 && otw::wrapDegrees(-360) == 0 && std::fabs(otw::wrapDegrees(-89.7f) - 270.3f) < 0.01f);
    CHECK(otw::wrapDegrees(-1e-9f) >= 0 && otw::wrapDegrees(-1e-9f) < 360.0f);
    CHECK(std::string(otw::sideWord(0)) == "ahead" && std::string(otw::sideWord(350)) == "ahead" && std::string(otw::sideWord(90)) == "to your right");
    CHECK(std::string(otw::sideWord(180)) == "behind you" && std::string(otw::sideWord(270)) == "to your left");
    CHECK(otw::nextText("Avery Block", 243) == "Next: Avery Block, 240 m" && otw::nextText("X", 1250) == "Next: X, 1.2 km" && otw::nextText("X", 36) == "Next: X, 40 m");
}

static void testMap() {
    otw::Manifest m;
    m.tileSize = 500;
    m.tiles = {{10, 20}, {11, 20}, {10, 21}};  // an L: the tile at (11, 21) is missing
    const otw::MapLand land = otw::landOf(m);
    CHECK(land.west == 5000 && land.east == 6000 && land.south == 10000 && land.north == 11000);
    CHECK(otw::landOf(otw::Manifest{}).empty());
    // 1000 m fitted into a 400 x 200 box is 0.2 px a metre, centred across.
    const otw::MapLayout l = otw::fitMap(land, 100, 50, 400, 200);
    CHECK(l.valid() && std::fabs(l.scale - 0.2f) < 1e-6f && std::fabs(l.width - 200) < 0.01f && std::fabs(l.left - 200) < 0.01f && l.top == 50);
    CHECK(std::fabs(l.x(5000) - 200) < 0.01f && std::fabs(l.y(11000) - 50) < 0.01f && std::fabs(l.x(6000) - 400) < 0.01f && std::fabs(l.y(10000) - 250) < 0.01f);
    // A click turns back into the spot under it.
    CHECK(std::fabs(l.east(l.x(5432.5)) - 5432.5) < 0.01 && std::fabs(l.northing(l.y(10321.5)) - 10321.5) < 0.01);
    CHECK(l.contains(200, 50) && l.contains(399, 249) && !l.contains(199, 100) && !l.contains(400, 100) && !l.valid() == false);
    CHECK(!otw::fitMap(land, 0, 0, 0, 100).valid() && !otw::fitMap(otw::MapLand{}, 0, 0, 100, 100).valid());
    CHECK(otw::mapTiles(m, l).size() == 3);
    // Roads show on the tiles and stay off the missing one.
    otw::StreetRoad road;
    road.en = {5100, 10100, 5900, 10100,   5700, 10900, 5900, 10600};  // one on a tile, one across the gap
    m.streets.roads.push_back(road);
    otw::StreetRoad bite;
    bite.en = {5600, 10600, 5900, 10900};  // wholly inside the missing tile
    m.streets.roads.push_back(bite);
    const std::vector<otw::MapRect> roads = otw::mapRoads(m, l, 1);
    CHECK(!roads.empty());
    bool lowest = false, gap = false;
    for (const otw::MapRect& r : roads) {
        lowest = lowest || (std::fabs(r.y - l.y(10100)) < 1.5f && r.w > 100);
        const float cx = r.x + r.w / 2, cy = r.y + r.h / 2;  // the missing tile: east 5500..6000, north 10500..11000
        gap = gap || (l.east(cx) > 5600 && l.northing(cy) > 10650);
    }
    CHECK(lowest && !gap);
    CHECK(otw::mapRoads(m, otw::MapLayout{}, 1).empty() && otw::mapRoads(m, l, 0).empty());
    // The arrow is one filled shape that points where the yaw does.
    for (float yaw : {0.0f, 90.0f, 225.0f}) {
        const std::vector<otw::MapRect> arrow = otw::mapArrow(100, 100, yaw, 12);
        CHECK(!arrow.empty());
        const float rad = yaw * 3.14159265f / 180.0f;
        float ahead = -100, behind = -100;  // how far the shape reaches along the heading, and against it
        for (const otw::MapRect& r : arrow) {
            for (float x : {r.x, r.x + r.w}) {
                const float along = (x - 100) * std::sin(rad) + (100 - r.y - 0.5f) * std::cos(rad);
                ahead = std::max(ahead, along);
                behind = std::max(behind, -along);
            }
        }
        CHECK(ahead >= 10.5f && ahead < 13.5f && behind > 8.5f && behind < 11 && ahead > behind);  // the tip is 12 ahead and the wings 9.6 behind, to the pixel
    }
}

// The text size follows the window and the panels keep clear of each other and inside it, from a small window to 4K.
static void testUiScale() {
    CHECK(otw::autoUiScale(1280, 720) == 1.0f && otw::autoUiScale(640, 360) == otw::kMinUiScale && otw::autoUiScale(3840, 2160) == otw::kMaxUiScale);
    CHECK(otw::autoUiScale(1920, 1080) == 1.5f && otw::autoUiScale(400, 2000) == otw::kMinUiScale);  // a tall, thin window follows its width
    CHECK(otw::uiScaleFor(0, 3840, 2160) == 2.0f && otw::uiScaleFor(1.25f, 1280, 720) == 1.25f && otw::uiScaleFor(9, 3840, 2160) == 2.0f && otw::uiScaleFor(0.1f, 1280, 720) == otw::kMinUiScale);
    CHECK(otw::uiScaleFor(2, 800, 600) == 1.25f && otw::uiScaleFor(2, 640, 360) < 1 && otw::uiScaleFor(2, 320, 480) == 0.5f);  // too large for the window: held to what fits
    CHECK(otw::uiMetrics(0.75f).glyph == 12 && otw::uiMetrics(1).glyph == 16 && otw::uiMetrics(2).glyph == 32 && otw::uiMetrics(2).lineGap == 44);
    // The saved setting: 0 follows the window, anything else is held to the range, and it is written back.
    CHECK(otw::parseSettings("").uiScale == 0 && otw::parseSettings("ui_scale 1.5\n").uiScale == 1.5f && otw::parseSettings("ui_scale 9\n").uiScale == 2.0f);
    CHECK(otw::parseSettings("ui_scale 0.2\n").uiScale == otw::kMinUiScale && otw::parseSettings("ui_scale -1\n").uiScale == 0);
    otw::Settings saved;
    saved.uiScale = 1.25f;
    CHECK(otw::parseSettings(otw::formatSettings(saved)).uiScale == 1.25f);

    CHECK(otw::fitText("abcdef", 6) == "abcdef" && otw::fitText("abcdefg", 6) == "abcde~" && otw::fitText("abc", 1) == "a");
    const std::string wrapped = otw::wrapText("Continuing where you left off. R goes to the usual start", 20);
    CHECK(otw::longestLine(wrapped) <= 20 && otw::lineCount(wrapped) == 3 && otw::wrapText("short", 20) == "short");
    CHECK(otw::longestLine(otw::wrapText("aaaaaaaaaaaa", 5)) == 5);

    const int sizes[][2] = {{640, 360}, {800, 600}, {1024, 768}, {1280, 720}, {1920, 1080}, {3840, 2160}, {320, 480}};
    const char* pages[] = {otw::kHelpText, otw::kHelpMore};
    for (const auto& size : sizes) {
        const float W = static_cast<float>(size[0]), H = static_cast<float>(size[1]);
        for (const float setting : {0.0f, 0.75f, 1.0f, 2.0f}) {
            const float scale = otw::uiScaleFor(setting, size[0], size[1]);
            for (const char* page : pages) {
                for (const bool help : {false, true}) {
                    otw::HudWants want;
                    want.status = want.walk = want.minimap = true;
                    want.help = help;
                    want.statusRows = 8;
                    want.helpCols = otw::longestLine(page);
                    want.helpRows = otw::lineCount(page);
                    want.walkChars = 50;  // a long landmark name
                    want.hintChars = 41;
                    const otw::HudLayout l = otw::hudLayout(size[0], size[1], scale, want);
                    const otw::Rect* panels[] = {&l.status, &l.walk, &l.help, &l.minimap, &l.hint};
                    for (const otw::Rect* r : panels) {
                        if (r->empty()) continue;
                        CHECK(r->x >= 0 && r->y >= 0 && r->right() <= W && r->bottom() <= H);  // inside the window
                    }
                    for (size_t i = 0; i < 5; ++i)
                        for (size_t j = i + 1; j < 5; ++j) CHECK(!otw::overlaps(*panels[i], *panels[j]));
                    if (!help) CHECK(!l.status.empty() && !l.walk.empty() && !l.minimap.empty());  // nothing gives way when nothing is in the way
                    CHECK(help == !l.help.empty());  // the help is always there when it is asked for, whole
                    CHECK(!help == !l.minimap.empty());  // and the minimap gives its corner up to it
                    CHECK(!l.walk.empty() == (l.walkCols > 0));
                    if (!help && setting == 0) CHECK(!l.hint.empty());  // at the window's own size there is room for it, unless the help fills the window
                    CHECK(l.hintCols >= 0 && l.noteCols >= 1 && l.creditY < H && l.noteBottom < H);
                    if (help) CHECK(l.help.w >= static_cast<float>(want.helpCols) * l.helpMetrics.glyph);
                    // The size is the window's: larger on a larger window, and no larger than asked for.
                    CHECK(l.m.glyph == otw::uiMetrics(scale).glyph && l.helpMetrics.scale <= scale);
                }
            }
        }
    }
    // Whole 4K text is larger than the same window at 720p, and a 640x360 window gets the smallest.
    otw::HudWants want;
    want.status = true;
    CHECK(otw::hudLayout(3840, 2160, otw::autoUiScale(3840, 2160), want).status.w > 2 * otw::hudLayout(1280, 720, 1.0f, want).status.w - 20);
    CHECK(otw::hudLayout(640, 360, otw::autoUiScale(640, 360), want).m.glyph == 12);
    // In a window too narrow for the status panel beside the help, the status gives way: the help is the one that was asked for.
    otw::HudWants both;
    both.status = both.help = true;
    both.helpCols = 33;
    both.helpRows = 20;
    CHECK(otw::hudLayout(640, 360, 0.75f, both).status.empty() && !otw::hudLayout(640, 360, 0.75f, both).help.empty());
    CHECK(!otw::hudLayout(1920, 1080, 1.5f, both).status.empty());
}

static void testPlacesPanel() {
    std::vector<otw::Place> places;
    for (int i = 0; i < 13; ++i) places.push_back({0, 0, "Place " + std::to_string(i + 1), "A sentence long enough to need a second line when the panel is narrow, and a third."});
    const otw::PlacesPanel wide = otw::placesPanel(1280, 720, places), narrow = otw::placesPanel(500, 720, places);
    CHECK(wide.count == 13 && wide.columns == 64 && wide.glyph == 16 && wide.x > 0 && wide.x + wide.w <= 1280);
    CHECK(narrow.columns < wide.columns && narrow.sentenceRows > wide.sentenceRows && narrow.x >= 0 && narrow.x + narrow.w <= 500);
    CHECK(wide.y + wide.h <= 720 && otw::placesPanel(1280, 400, places).glyph == 12);
    for (const auto& size : {std::pair<int, int>{640, 360}, {800, 600}, {1024, 768}, {1920, 1080}, {3840, 2160}}) {  // the whole panel fits each window
        const otw::PlacesPanel p = otw::placesPanel(static_cast<float>(size.first), static_cast<float>(size.second), places);
        CHECK(p.x >= 0 && p.x + p.w <= static_cast<float>(size.first) && p.y + p.h <= static_cast<float>(size.second));
        const otw::ListPanel lp = otw::listPanel(static_cast<float>(size.first), static_cast<float>(size.second), 12);
        CHECK(lp.x >= 0 && lp.x + lp.w <= static_cast<float>(size.first) && lp.y + lp.h <= static_cast<float>(size.second));
    }
    CHECK(otw::placesPanel(3840, 2160, places).glyph == 32 && otw::placesPanel(1280, 720, places, 1.5f).glyph == 24);
    // A row is found by where it is drawn, and nothing else is a row.
    for (int i = 0; i < 13; ++i) CHECK(otw::placeRowAt(wide, wide.x + 20, wide.rowsTop + static_cast<float>(i) * wide.rowHeight + 3) == i);
    CHECK(otw::placeRowAt(wide, wide.x + 20, wide.rowsTop - 1) == -1 && otw::placeRowAt(wide, wide.x - 1, wide.rowsTop + 3) == -1);
    CHECK(otw::placeRowAt(wide, wide.x + 20, wide.rowsTop + 13 * wide.rowHeight + 1) == -1);
    // The number keys: 1 to 9, then 0 for the tenth, and none past the last landmark.
    CHECK(otw::placeForKey(30, 13) == 0 && otw::placeForKey(38, 13) == 8 && otw::placeForKey(39, 13) == 9 && otw::placeForKey(29, 13) == -1 && otw::placeForKey(40, 13) == -1);
    CHECK(otw::placeForKey(34, 3) == -1 && otw::placeForKey(32, 3) == 2 && otw::placeForKey(39, 9) == -1);
    CHECK(otw::placeRow(0, "Old Town Square") == "1  Old Town Square" && otw::placeRow(9, "X") == "10 X");
}

static void testScript() {
    std::vector<otw::ScriptStep> steps;
    std::string err;
    CHECK(otw::parseScript("# a comment\n0 key m\n  key shift+m  # same frame\n+30 expect panel bigmap\n2000ms click place 3\n"
                           "130 click map 0.5 0.25\n130 click 10 20 1\ndump\n", steps, &err));
    CHECK(steps.size() == 7);
    CHECK(steps[0].frame == 0 && steps[1].frame == 0 && steps[1].verb == "key" && steps[1].args[0] == "shift+m");
    CHECK(steps[2].frame == 30 && steps[2].line == 4);
    CHECK(steps[3].frame == 120);  // 2000 ms at 60 a second
    CHECK(steps[6].verb == "dump" && steps[6].frame == 130);
    for (const char* bad : {"key nonsense", "0 key", "10 key a\n5 key b", "frobnicate", "10", "click 1", "expect panel", "key a+zz"}) {
        std::vector<otw::ScriptStep> none;
        CHECK(!otw::parseScript(bad, none, &err));
        CHECK(err.rfind("line ", 0) == 0);
    }
    CHECK(otw::scancodeForName("a") == 4 && otw::scancodeForName("Z") == 29 && otw::scancodeForName("1") == 30 && otw::scancodeForName("0") == 39);
    CHECK(otw::scancodeForName("shift") == 225 && otw::scancodeForName("backspace") == 42 && otw::scancodeForName("nope") == -1);
    CHECK(otw::expectHolds("12.0", {"12"}) && !otw::expectHolds("12.5", {"12"}));
    CHECK(otw::expectHolds("Back at the start: R", {"Back", "at", "the", "start:", "R"}));
    CHECK(otw::expectHolds("Back at the start", {"~", "at", "the"}) && !otw::expectHolds("Back", {"~", "at"}));
    CHECK(otw::expectHolds("3", {"!=", "4"}) && !otw::expectHolds("4", {"!=", "4"}));
    CHECK(otw::expectHolds("5", {">", "4"}) && otw::expectHolds("5", {"<", "6"}) && !otw::expectHolds("x", {"<", "6"}));
    CHECK(otw::expectHolds("100.4", {"near", "100", "0.5"}) && !otw::expectHolds("101", {"near", "100", "0.5"}));
}

// A walk's tiles are read on a worker thread: Pending until the file is read, then handed over once. A blocking
// ask reads on the spot, and a tile that cannot be read says why instead of staying Pending forever.
static void testTileReader() {
    const auto wait = [](otw::TileReader& r, TileKey k, otw::Tile& t, std::string* why) {
        otw::TileFetch got = otw::TileFetch::Pending;
        for (int i = 0; i < 2000 && got == otw::TileFetch::Pending; ++i) {
            got = r.fetch(k, t, why, false);
            if (got == otw::TileFetch::Pending) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return got;
    };
    otw::Manifest none;
    none.dir = "no-such-dir";
    {
        otw::TileReader r(none);
        otw::Tile t;
        std::string why;
        CHECK(r.fetch({1, 2}, t, &why, true) == otw::TileFetch::Failed && !why.empty());
        why.clear();
        CHECK(wait(r, {1, 2}, t, &why) == otw::TileFetch::Failed && !why.empty());
        CHECK(r.held() == 0 && r.queued() == 0);  // the answer was handed over once
    }
    otw::Manifest m;
    std::string err;
    if (!otw::loadManifest(tilesDir, m, &err)) return;
    otw::TileReader r(m);
    const TileKey k = m.tiles[5];
    otw::Tile blocking, later;
    CHECK(r.fetch(k, blocking, &err, true) == otw::TileFetch::Ready);
    CHECK(r.fetch(k, later, &err, false) == otw::TileFetch::Pending);  // asked, not here yet
    CHECK(wait(r, k, later, &err) == otw::TileFetch::Ready);
    CHECK(later.key == k && later.heights == blocking.heights && later.meshes.size() == blocking.meshes.size());
    CHECK(r.held() == 0);
}

// A small map: tile (0,0) only, so a street whose roads lie elsewhere is not on it.
static otw::Manifest searchMap() {
    otw::Manifest m;
    CHECK(otw::parseManifest("old-town-walk-manifest 1\ntile_size 500\ntile 0 0 3 abc\n"
                             "street 0 Linden St\nstreet 1 E Mountain Ave\nstreet 2 W Mountain Ave\nstreet 3 Mountain Vista Dr\nstreet 4 College Ave\n"
                             "road 0 0 0 100 0\nroad 0 100 0 200 0\nroad 1 50 40 50 -40\nroad 2 300 100 400 100\nroad 3 2600 10 2700 10\n"
                             "road 4 10 10 10 90\nroad 4 10 90 10 400\n", "x", m));
    return m;
}

static void testStreetSearch() {
    const otw::Manifest m = searchMap();
    auto names = [&](const std::string& q) {
        std::string out;
        for (const otw::StreetHit& h : otw::findStreets(m, q)) out += (out.empty() ? "" : ", ") + h.name;
        return out;
    };
    CHECK(names("") == "" && names("   ") == "");
    CHECK(names("mountain") == "E Mountain Ave, W Mountain Ave");  // Mountain Vista Dr has no road on the map
    CHECK(names("MOUNTAIN av") == "E Mountain Ave, W Mountain Ave");
    CHECK(names("college ave") == "College Ave");
    CHECK(names("ave college") == "College Ave");  // any order
    CHECK(names("ountain") == "");                  // each word has to begin a word of the name
    CHECK(names("l") == "Linden St");
    CHECK(names("zzz") == "");
    CHECK(otw::findStreets(m, "ave", 2).size() == 2);

    // Standing on the street nearest the player, facing along it.
    otw::StreetSpot spot;
    CHECK(otw::streetSpotNear(m, 0, 95, 5, spot));
    CHECK(spot.east == 100 && spot.north == 0 && std::fabs(spot.yaw - 90) < 0.01f);  // Linden runs east
    CHECK(otw::streetSpotNear(m, 0, 5, 5, spot) && spot.east == 0 && std::fabs(spot.yaw - 90) < 0.01f);
    CHECK(otw::streetSpotNear(m, 1, 0, 0, spot) && spot.east == 50 && spot.north == 40 && std::fabs(spot.yaw - 180) < 0.01f);  // runs south
    CHECK(otw::streetSpotNear(m, 4, 10, 380, spot) && spot.north == 400 && std::fabs(spot.yaw) < 0.01f);  // last point, facing as the road ends: north
    CHECK(!otw::streetSpotNear(m, 3, 0, 0, spot));  // off the map
    CHECK(!otw::streetSpotNear(m, 9, 0, 0, spot));  // no such street

    std::string q;
    otw::addToQuery(q, "Mt. Ave<>/");
    CHECK(q == "Mt. Ave");
    otw::addToQuery(q, std::string(60, 'a').c_str());
    CHECK(q.size() == otw::kMaxQuery);
}

static void testBookmarkList() {
    otw::BookmarkList list;
    otw::Bookmark a, b, c;
    a.name = "A";
    b.name = "B";
    c.name = "C";
    CHECK(list.add(a) && list.add(b) && list.add(c) && list.items().size() == 3);
    list.remove(1);
    CHECK(list.items().size() == 2 && list.canUndo() && list.deleted() == b);
    CHECK(list.undo() && list.items().size() == 3 && list.items()[1] == b && !list.canUndo());  // back where it was
    CHECK(!list.undo());
    list.remove(0);
    CHECK(list.add(a) && !list.canUndo());  // saving settles the delete
    list.remove(2);
    list.settle();
    CHECK(!list.undo() && list.items().size() == 2);  // the panel closed: the delete stands

    // The cap: 20, and an Undo that no longer fits is refused.
    otw::BookmarkList full;
    for (size_t i = 0; i < otw::kMaxBookmarks; ++i) CHECK(full.add(a));
    CHECK(full.full() && !full.add(a) && full.items().size() == otw::kMaxBookmarks);
    full.remove(0);
    CHECK(full.add(b) && full.full() && !full.canUndo());
    full.remove(3);
    CHECK(full.add(c) && !full.undo());

    // Names: the browser's "near <street>", a number no bookmark carries, and a clean name.
    CHECK(otw::bookmarkName({}, "Mountain Avenue") == "Bookmark 1 near Mountain Avenue");
    CHECK(otw::bookmarkName({}, "") == "Bookmark 1");
    std::vector<otw::Bookmark> two(2);
    two[0].name = "Bookmark 1";
    two[1].name = "Bookmark 3";
    CHECK(otw::bookmarkName(two, "") == "Bookmark 2" || otw::bookmarkName(two, "") == "Bookmark 4");
    CHECK(otw::bookmarkName(two, "") != two[0].name && otw::bookmarkName(two, "") != two[1].name);
    CHECK(otw::cleanBookmarkName("  a  |b\n\tc  ") == "a b c");
    CHECK(otw::cleanBookmarkName(std::string(100, 'x')).size() == otw::kMaxBookmarkName);
    CHECK(otw::cleanBookmarkName(" | ").empty());
}

static void testBookmarkSettings() {
    otw::Settings s;
    s.fov = 90;
    s.spot = {true, 12.5f, -30.25f, 100, 5, 0, false, false};
    otw::Bookmark a{"Bookmark 1 near Linden St", 100.5f, -20.25f, 225, -10, 1.7f, 0};
    otw::Bookmark b{"Up high", -300, 450, 10, 40, 80, 2};
    s.bookmarks = {a, b};
    const std::string text = otw::formatSettings(s);
    const otw::Settings back = otw::parseSettings(text);
    CHECK(back.bookmarks.size() == 2 && back.bookmarks[0] == a && back.bookmarks[1] == b);  // the round trip, in order
    CHECK(back.fov == 90 && back.spot.saved && back.spot.east == 12.5f);                    // the numbers still come through
    CHECK(otw::formatSettings(back) == text);

    // An older file, with no bookmarks, still loads and has none.
    const otw::Settings old = otw::parseSettings("fly_speed 33.00\nwalk_speed 2.00\nfov 80\nspot_saved 1\nspot_east 5.00\n");
    CHECK(old.bookmarks.empty() && old.flySpeed == 33 && old.fov == 80 && old.spot.saved && old.spot.east == 5);
    CHECK(otw::parseSettings("").bookmarks.empty());

    // Bad lines are skipped, good ones kept, values held to their ranges, and a file never holds more than the cap.
    const otw::Settings odd = otw::parseSettings("bookmark nothing here\nbookmark |1|2|3|4|5|0\nbookmark Far|99999999|-99999999|900|99|-5|7\n"
                                                 "bookmark Bad|x|2|3|4|5|0\nbookmark Nan|nan|2|3|4|5|0\nfov 77\nbookmark Fine|1|2|3|4|5|1\n");
    CHECK(odd.fov == 77 && odd.bookmarks.size() == 2);
    CHECK(odd.bookmarks[0].name == "Far" && odd.bookmarks[0].east == otw::kBookmarkLimit && odd.bookmarks[0].north == -otw::kBookmarkLimit &&
          odd.bookmarks[0].yaw == 360 && odd.bookmarks[0].pitch == 85 && odd.bookmarks[0].height == 0 && odd.bookmarks[0].mode == 2);
    CHECK(odd.bookmarks[1].name == "Fine" && odd.bookmarks[1].mode == 1);
    std::string many;
    for (int i = 0; i < 30; ++i) many += "bookmark Spot " + std::to_string(i) + "|1|2|3|4|5|0\n";
    CHECK(otw::parseSettings(many).bookmarks.size() == otw::kMaxBookmarks);

    // An older build reads a newer file: it ignores the bookmark lines and still gets the numbers. Its loop is "name value".
    otw::Settings fromNew = otw::parseSettings("fly_speed 44.00\nbookmark 5th Street|1|2|3|4|5|0\nfov 60\n");
    CHECK(fromNew.flySpeed == 44 && fromNew.fov == 60 && fromNew.bookmarks.size() == 1 && fromNew.bookmarks[0].name == "5th Street");
}

static void testBigMapTitle() {
    // The pins carry numbers; the title says how to learn what they are, when the window is wide enough to hold it.
    CHECK(otw::bigMapTitle(1280, 16).find("Point at a number") != std::string::npos);
    CHECK(otw::bigMapTitle(1280, 16).size() * 16 + 16 <= 1280);
    CHECK(otw::bigMapTitle(640, 16) == "Click a spot to go there. Esc or M closes the map");
}

static void testSpotPanels() {
    const otw::Manifest m = searchMap();
    otw::SpotPanels p;
    CHECK(p.open() == otw::PanelKind::None);

    // Street search: type, choose, go.
    p.openStreets(&m);
    CHECK(p.open() == otw::PanelKind::Streets && p.rows().size() == 1 && p.rows()[0].kind == otw::PanelRow::Message);
    p.text("moun");
    CHECK(p.rows().size() == 2 && p.rows()[0].text == "E Mountain Ave" && p.title() == "Street: moun_");
    p.text("/");  // the key that opened the panel is not a letter
    CHECK(p.query() == "moun");
    p.text("tain w");
    CHECK(p.rows().size() == 1 && p.rows()[0].text == "W Mountain Ave");
    otw::PanelAction act = p.key(otw::kKeyEnter, false);
    CHECK(act.kind == otw::PanelAction::GoStreet && act.street == 2 && act.name == "W Mountain Ave");
    for (int i = 0; i < 2; ++i) p.key(otw::kKeyBackspace, true);  // backspace repeats
    CHECK(p.query() == "mountain" && p.rows().size() == 2);
    CHECK(p.key(otw::kKeyDown, false).kind == otw::PanelAction::None && p.selected() == 1);
    CHECK(p.key(otw::kKeyEnter, false).street == 2);
    p.key(otw::kKeyDown, false);
    CHECK(p.selected() == 0);  // wraps
    p.setQuery("zzz");
    CHECK(p.key(otw::kKeyEnter, false).kind == otw::PanelAction::None && p.rows()[0].text == "No street on the map has that name");
    // More matches than rows: the panel lists the first few and the hint says how many there are.
    std::string crowded = "old-town-walk-manifest 1\ntile_size 500\ntile 0 0 3 abc\n";
    for (int i = 0; i < 9; ++i) crowded += "street " + std::to_string(i) + " Pine " + std::string(1, static_cast<char>('A' + i)) + " St\nroad " + std::to_string(i) + " 10 " + std::to_string(10 * i) + " 90 " + std::to_string(10 * i) + "\n";
    otw::Manifest many9;
    CHECK(otw::parseManifest(crowded, "x", many9));
    otw::SpotPanels q;
    q.openStreets(&many9);
    q.setQuery("pine");
    CHECK(q.rows().size() == otw::kStreetResults && q.hint() == "6 of 9 match: type more. Enter goes");
    q.setQuery("pine a");
    CHECK(q.rows().size() == 1 && q.hint() == "Type a name. Enter goes. Esc closes");
    // A click on a result row goes there.
    p.setQuery("college");
    const otw::ListPanel lp = otw::listPanel(800, 600, p.roomFor());
    act = p.click(lp.x + 20, lp.rowsTop + 3, 800, 600);
    CHECK(act.kind == otw::PanelAction::GoStreet && act.street == 4);
    CHECK(p.click(lp.x + 20, lp.rowsTop + 3 * lp.rowHeight, 800, 600).kind == otw::PanelAction::None);  // no row there
    CHECK(p.key(otw::kKeyEscape, false).kind == otw::PanelAction::Close && p.open() == otw::PanelKind::None);
    p.text("x");
    CHECK(p.query() == "college");  // closed: typing goes nowhere

    // Bookmarks: save, go, delete and undo, by key and by click.
    p.openBookmarks();
    CHECK(p.rows().size() == 1 && p.rows()[0].kind == otw::PanelRow::Save && p.title() == "Bookmarks: 0 of 20");
    CHECK(p.hint() == "Enter saves this spot. Esc closes");  // nothing to go to, delete or undo yet
    CHECK(p.key(otw::kKeyEnter, false).kind == otw::PanelAction::Save);
    otw::Bookmark one{"One", 1, 2, 3, 4, 5, 0}, two{"Two", 6, 7, 8, 9, 10, 1};
    CHECK(p.save(one) && p.save(two) && p.rows().size() == 3 && p.selected() == 2);
    CHECK(p.hint() == "Enter goes, X deletes, U undoes");  // on a bookmark
    p.hover(lp.x + 20, lp.rowsTop + 3, 800, 600);  // the Save row, with bookmarks below it
    CHECK(p.hint() == "Enter saves this spot. Down: your bookmarks");
    p.hover(lp.x + 20, lp.rowsTop + 2 * lp.rowHeight + 3, 800, 600);  // back on the last bookmark, as the checks below expect
    CHECK(p.key(otw::kKeyEnter, false).kind == otw::PanelAction::GoBookmark);
    act = p.key(otw::kKeyEnter, false);
    CHECK(act.index == 1 && act.name == "Two");
    act = p.key(otw::kKeyX, false);  // delete the chosen one
    CHECK(act.kind == otw::PanelAction::Deleted && act.name == "Two" && p.bookmarks().items().size() == 1);
    CHECK(p.rows().back().kind == otw::PanelRow::Undo && p.rows().back().text == "Undo: put back Two");
    act = p.key(otw::kKeyU, false);
    CHECK(act.kind == otw::PanelAction::Undone && p.bookmarks().items().size() == 2 && p.bookmarks().items()[1] == two);
    CHECK(p.rows().back().kind == otw::PanelRow::Go);  // the Undo row is gone
    CHECK(p.key(otw::kKeyU, false).kind == otw::PanelAction::None);
    CHECK(p.key(otw::kKeyS, false).kind == otw::PanelAction::Save);
    // Deleting the Save row, or with nothing chosen, does nothing.
    const otw::ListPanel hp = otw::listPanel(800, 600, p.roomFor());
    p.hover(hp.x + 10, hp.rowsTop + 2, 800, 600);  // the Save row
    CHECK(p.selected() == 0 && p.key(otw::kKeyDelete, false).kind == otw::PanelAction::None && p.bookmarks().items().size() == 2);
    // The x strip at the right of a row deletes; the rest of the row goes.
    const otw::ListPanel bp = otw::listPanel(800, 600, p.roomFor());
    act = p.click(bp.x + bp.w - bp.glyph, bp.rowsTop + bp.rowHeight + 2, 800, 600);
    CHECK(act.kind == otw::PanelAction::Deleted && act.name == "One" && p.bookmarks().items().size() == 1);
    const otw::ListPanel up = otw::listPanel(800, 600, p.roomFor());
    act = p.click(up.x + up.w / 2, up.rowsTop + 2 * up.rowHeight + 2, 800, 600);  // the Undo row, below Save and "Two"
    CHECK(act.kind == otw::PanelAction::Undone && p.bookmarks().items()[0] == one);
    act = p.click(up.x + up.w / 2, up.rowsTop + up.rowHeight + 2, 800, 600);
    CHECK(act.kind == otw::PanelAction::GoBookmark && act.index == 0);
    // Closing settles a delete: reopening has no Undo row.
    p.key(otw::kKeyX, false);
    CHECK(p.rows().back().kind == otw::PanelRow::Undo || p.bookmarks().items().size() == 2);
    p.key(otw::kKeyEscape, false);
    p.openBookmarks();
    CHECK(p.rows().back().kind != otw::PanelRow::Undo);
    CHECK(p.key(otw::kKeyK, false).kind == otw::PanelAction::Close);
    // The cap: the Save row says so and saves nothing.
    p.openBookmarks();
    while (!p.bookmarks().full()) p.save(one);
    CHECK(p.key(otw::kKeyS, false).kind == otw::PanelAction::Full && !p.save(one));
    CHECK(p.title() == "Bookmarks: 20 of 20");
}

// A game controller: the stick maths, the buttons-to-keys table, and the script steps.
static void testGamepad() {
    using namespace otw;
    // The dead zone: nothing inside it, and the speed starts from zero at its edge (no jump when the stick leaves it).
    CHECK(shapeStick(0.15f, 0.1f).x == 0 && shapeStick(0.15f, 0.1f).y == 0);
    CHECK(shapeStick(0.2f, 0).x == 0);
    CHECK(shapeStick(0.21f, 0).x > 0 && shapeStick(0.21f, 0).x < 0.01f);
    // Full deflection is full speed, in any direction, and a diagonal is never longer than 1 (a square gate's corner).
    CHECK(std::fabs(shapeStick(1, 0).x - 1) < 1e-5f);
    CHECK(std::fabs(shapeStick(0, -1).y + 1) < 1e-5f);
    const Stick corner = shapeStick(1, 1);
    CHECK(std::fabs(std::hypot(corner.x, corner.y) - 1) < 1e-5f);
    // The direction survives the curve.
    const Stick diagonal = shapeStick(0.6f, -0.6f);
    CHECK(std::fabs(diagonal.x + diagonal.y) < 1e-6f && diagonal.x > 0);
    // The curve is gentler than linear in the middle and rises with the stick.
    CHECK(shapeStick(0.6f, 0).x < (0.6f - kStickDeadZone) / (1 - kStickDeadZone));
    CHECK(shapeStick(0.5f, 0).x < shapeStick(0.7f, 0).x);
    // Left stick up is ahead; right is right; a trigger or the stick click runs; A jumps; the shoulders climb and descend.
    PadState s;
    s.leftY = -1;
    CHECK(padFrame(s, 0.15f, false).ahead > 0.99f);
    s = {};
    s.leftX = 0.8f;
    CHECK(padFrame(s, 0.15f, false).right > 0.5f && padFrame(s, 0.15f, false).ahead == 0);
    s = {};
    CHECK(!padFrame(s, 0.15f, false).run);
    s.rightTrigger = 0.9f;
    CHECK(padFrame(s, 0.15f, false).run);
    s = {};
    s.buttons = kPadLeftStick | kPadA | kPadRightShoulder;
    PadFrame f = padFrame(s, 0.15f, false);
    CHECK(f.run && f.jump && f.climb && !f.descend);
    // Look: right turns right, stick up looks up, invert flips the pitch only; the sensitivity setting scales both.
    s = {};
    s.rightX = 1, s.rightY = -1;
    f = padFrame(s, 0.15f, false);
    CHECK(f.yawRate > 90 && f.pitchRate > 50);
    CHECK(padFrame(s, 0.15f, true).pitchRate < -50 && std::fabs(padFrame(s, 0.15f, true).yawRate - f.yawRate) < 1e-4f);
    CHECK(std::fabs(padFrame(s, 0.30f, false).yawRate - 2 * f.yawRate) < 1e-3f);
    // A menu reads the stick as the d-pad.
    s = {};
    s.leftY = 0.9f;
    CHECK((menuButtons(s) & kPadDown) && !(menuButtons(s) & kPadUp));
    s.leftY = 0.3f;
    CHECK(menuButtons(s) == 0);
    // A press is reported once; the d-pad repeats after a pause, other buttons do not.
    PadEdges edges;
    CHECK(edges.pressed(kPadA | kPadDown, 0.016f) == (kPadA | kPadDown));
    CHECK(edges.pressed(kPadA | kPadDown, 0.016f) == 0);
    uint32_t seen = 0;
    int repeats = 0;
    for (int i = 0; i < 90; ++i) {  // 1.5 s more
        const uint32_t p = edges.pressed(kPadA | kPadDown, 1.0f / 60);
        seen |= p;
        repeats += (p & kPadDown) ? 1 : 0;
    }
    CHECK(!(seen & kPadA) && repeats >= 6 && repeats <= 11);
    CHECK(edges.pressed(0, 0.016f) == 0);
    CHECK(edges.pressed(kPadDown, 0.016f) == kPadDown);  // let go and press again: a fresh press
    // Which key a button is, on each screen.
    PadKey key;
    CHECK(padKeyFor(PadScreen::Places, kPadA, key) && key.scancode == kPkEnter);
    CHECK(padKeyFor(PadScreen::Places, kPadB, key) && key.scancode == kPkEscape);
    CHECK(padKeyFor(PadScreen::Places, kPadDown, key) && key.scancode == kPkDown);
    CHECK(padKeyFor(PadScreen::Places, kPadY, key) && key.scancode == kPkT);
    CHECK(padKeyFor(PadScreen::Streets, kPadA, key) && key.scancode == kPkEnter);
    CHECK(padKeyFor(PadScreen::Streets, kPadB, key) && key.scancode == kPkEscape);
    CHECK(!padKeyFor(PadScreen::Streets, kPadX, key));
    CHECK(padKeyFor(PadScreen::Bookmarks, kPadX, key) && key.scancode == kPkX);
    CHECK(padKeyFor(PadScreen::Bookmarks, kPadY, key) && key.scancode == kPkU);
    CHECK(padKeyFor(PadScreen::Play, kPadY, key) && key.scancode == kPkF && !key.shift);
    CHECK(padKeyFor(PadScreen::Play, kPadX, key) && key.scancode == kPkG);
    CHECK(padKeyFor(PadScreen::Play, kPadB, key) && key.scancode == kPkB);  // the bike, never Esc (that frees the mouse)
    CHECK(padKeyFor(PadScreen::Play, kPadLeft, key) && key.scancode == kPkSlash);
    CHECK(padKeyFor(PadScreen::Play, kPadRight, key) && key.scancode == kPkK);
    CHECK(padKeyFor(PadScreen::Play, kPadRightStick, key) && key.scancode == kPkT);
    CHECK(padKeyFor(PadScreen::Play, kPadUp, key) && key.scancode == kPkPageUp);
    CHECK(padKeyFor(PadScreen::Play, kPadBack, key) && key.scancode == kPkM && key.shift);
    CHECK(padKeyFor(PadScreen::Play, kPadStart, key) && key.scancode == kPkH);
    CHECK(padKeyFor(PadScreen::PlayHelp, kPadB, key) && key.scancode == kPkEscape);
    CHECK(padKeyFor(PadScreen::PlayHelp, kPadStart, key) && key.scancode == kPkH);
    CHECK(padKeyFor(PadScreen::BigMap, kPadBack, key) && key.scancode == kPkEscape);
    CHECK(padKeyFor(PadScreen::BigMap, kPadB, key) && key.scancode == kPkEscape);
    CHECK(!padKeyFor(PadScreen::BigMap, kPadLeft, key));
    // Script names.
    CHECK(padButtonForName("a") == kPadA && padButtonForName("dpdown") == kPadDown && padButtonForName("nope") == 0);
    PadState named;
    CHECK(padAxisForName(named, "righty") == &named.rightY && padAxisForName(named, "nope") == nullptr);
    std::vector<ScriptStep> steps;
    std::string err;
    CHECK(parseScript("5 pad axis leftx 0.8\npad button a\n+3 pad down rb\npad up rb\npad connect Pro Controller\npad disconnect\n", steps, &err) && steps.size() == 6);
    for (const char* bad : {"pad axis leftx\n", "pad button zzz\n", "pad axis nothing 1\n", "pad\n", "pad axis leftx lots\n"}) {
        std::vector<ScriptStep> none;
        CHECK(!parseScript(bad, none, &err));
    }
}

int main(int argc, char** argv) {
    if (argc > 1) tilesDir = argv[1];
    testGamepad();
    testFindTiles();
    testStreaming();
    testWalking();
    testFiles();
    testStreets();
    testPlaces();
    testNight();
    testBike();
    testTreesNear();
    testShownSpeed();
    testTravelDirection();
    testHelpFits();
    testReadmeControlsMatchHelp();
    testMap();
    testGuidedWalk();
    testTimePresets();
    testPlacesPanel();
    testUiScale();
    testScript();
    testStreetSearch();
    testBookmarkList();
    testBookmarkSettings();
    testSpotPanels();
    testBigMapTitle();
    testTileReader();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::puts("test_app: all checks passed");
    return failures ? 1 : 0;
}
