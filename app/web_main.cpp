// Old Town Walk in a browser: the same tiles, walker and stream as the desktop viewer, on Strata's
// web kit. The page (web/page.js) owns the input and the downloads and calls in here once a frame.
#define STRATA_KIT_MAIN
#include "otw.h"
#include "strata_kit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "buses.h"
#include "tile.h"
#include "bike_view.h"
#include "milestones.h"
#include "place_view.h"
#include "night_view.h"
#include "sign_view.h"
#include "tile_stream.h"
#include "walker.h"
#include "weather_view.h"

// Tells the arcade's page how far the player got (milestones.h). Nothing
// listens anywhere else, and it never reaches into the game.
EM_JS(void, arcadeReached, (const char* id), {
    try {
        window.dispatchEvent(new CustomEvent("arcade:reached", {detail: UTF8ToString(id)}));
    } catch (e) {
    }
});

namespace {

// Tiles load at most this often once the player is on the map, so one upload at a time shows as a
// small hitch and not a stall.
constexpr double kLoadGapSeconds = 0.12;
constexpr double kUploadBudgetMs = 2;  // a tile arrives over several frames, a couple of milliseconds each, not in one stall
// Metres around the start that must be on the GPU before the page shows the map.
constexpr float kReadyRadius = 150.0f;
// And around a place the player travels to, before they are set down on it.
constexpr float kArriveRadius = 60.0f;
constexpr float kViewFar = 1600.0f;  // the camera's far plane in clear air; weather brings it in (haze)

struct Game {
    otw::Manifest manifest;
    otw::TileKey origin;
    std::unique_ptr<otw::Stream> stream;
    otw::Walker walker;
    otw::Milestones milestones;
    std::map<otw::TileKey, otw::Tile> arrived;  // downloaded, not uploaded yet
    std::set<otw::TileKey> asked;
    bool placed = false, flying = false, ready = false;
    float flySpeed = otw::kFlySpeed, walkSpeed = otw::kWalkSpeed, bikeSpeed = otw::kBikeSpeed;
    double sinceLoad = 1;
    float startX = 0, startZ = 0;
    float camera[7] = {};  // the kit's six, then the bike's lean, which the page shows by turning the canvas
    std::string status, nightStatus;
    otw::SignView signs;
    otw::PlaceView places;
    int signFrames = 0;
    otw::NightView night;
    otw::Buses buses;
    float dayFraction = 0.5f;  // the page's clock, 0 midnight, 0.5 noon
    std::string busNear, busNext;
    otw::WeatherView weather;
    otw::Conditions conditions;
    int weatherChoice = 0, seasonChoice = 0;  // a WeatherChoice and a SeasonChoice: 0 is Auto, by the date
    otw::Date date = otw::today();
    int holidayChoice = 0;  // a HolidayChoice: 0 is Auto
    bool twinkle = true;
    std::string weatherStatus, holidayStatus;
    otw::Bike bike;
    bool hurrying = false;  // this frame, with Shift or a full stick
    bool arriving = false;  // travelled, and waiting for the map to load there
    float arriveHeight = 0;  // metres above the ground, when arriving in flight
};

Game* game = nullptr;

EM_JS(void, otw_request_tile, (int ix, int iy), { if (Module.onTileWanted) Module.onTileWanted(ix, iy); });

otw::TileFetch fetchTile(otw::TileKey k, otw::Tile& out, std::string*) {
    auto got = game->arrived.find(k);
    if (got != game->arrived.end()) {
        out = std::move(got->second);
        game->arrived.erase(got);
        game->asked.erase(k);
        return otw::TileFetch::Ready;
    }
    if (game->asked.insert(k).second) otw_request_tile(k.ix, k.iy);
    return otw::TileFetch::Pending;
}

// Christmas lights up or down for the choice and the date.
void applyHoliday() {
    if (game->stream)
        game->stream->setHoliday(otw::holidayPlan(otw::holidayLightsOn(static_cast<otw::HolidayChoice>(game->holidayChoice), game->date)));
}

// The sky and the season for the choices and the date: the tiles are painted for them, and the trees dressed.
void applyWeather() {
    game->conditions = otw::conditionsFor(static_cast<otw::WeatherChoice>(game->weatherChoice), static_cast<otw::SeasonChoice>(game->seasonChoice),
                                          game->date, game->manifest.latitude, otw::fortCollinsClimate());
    if (game->stream) game->stream->setConditions(game->conditions);
}

void makeStream(StrataEngine* engine, float radius) {
    otw::StreamConfig config;
    config.loadRadius = radius;
    config.unloadRadius = radius + 200;
    config.uploadBudgetMs = kUploadBudgetMs;
    config.reservedMeshes += otw::kBusMeshes;  // the buses' pool is not the ground's to take
    game->stream = std::make_unique<otw::Stream>(engine, game->manifest, game->origin, config, fetchTile);
    game->weather.create(engine);
    applyWeather();
    applyHoliday();
}

// The kit's camera orbits a target; one metre out, looking back through the target, it is an eye.
void aimCamera() {
    const otw::Walker& w = game->walker;
    float ahead[3];
    w.forward(ahead);
    game->camera[0] = std::atan2(-ahead[2], -ahead[0]);
    game->camera[1] = std::asin(std::clamp(-ahead[1], -1.0f, 1.0f));
    game->camera[2] = 1.0f;
    game->camera[3] = w.x + ahead[0];
    game->camera[4] = w.eyeY + w.hop + ahead[1];
    game->camera[5] = w.z + ahead[2];
    game->camera[6] = game->bike.lean;
}

// Everything the map has within this far of a spot.
bool loadedAround(float x, float z, float radius) {
    const otw::Stream& s = *game->stream;
    const double east = s.east(x), north = s.north(z);
    for (const otw::TileKey& k : game->manifest.tiles) {
        if (otw::tileDistance(k, east, north, game->manifest.tileSize) > radius) continue;
        const float cx = s.offsetX(k) + game->manifest.tileSize * 0.5f, cz = s.offsetZ(k) + game->manifest.tileSize * 0.5f;
        if (!s.walkable(cx, cz)) return false;
    }
    return true;
}

bool startLoaded() { return loadedAround(game->startX, game->startZ, kReadyRadius); }

}  // namespace

void strata_kit_configure(strata_kit::Options& o) {
    o.name = "old-town-walk";
    o.fovDegrees = 70.0f;
    o.nearPlane = 0.1f;
    o.farPlane = 1600.0f;
    o.shadowDistanceMin = 220.0f;
    o.shadowDistancePerDist = 0.0f;
    // Point lights are the lamps' nearest few; every tier has some, and the pools carry the rest.
    o.tiers[0] = {0, 1024, 3, false};
    o.tiers[1] = {1, 1024, 4, false};
    o.tiers[2] = {3, 2048, 8, false};
}

// Runs at the start and again after a lost context: nothing survives on the new one, so tiles load
// again, from the browser's cache.
void strata_kit_engine_ready(strata_kit::Host& h) {
    if (game && game->stream) {
        game->stream->restart(h.engine);
        game->weather.restart(h.engine);
    }
    if (game) game->buses.release(h.engine);
}

void strata_kit_build(strata_kit::Host& h, double) {
    if (!game || !game->stream) return;
    const otw::Walker& viewer = game->walker;
    const float above = viewer.eyeY - game->stream->groundAt(viewer.x, viewer.z);
    // A low quality tier is a weak GPU or a slow device: trees cost the most there, so fewer of them are drawn.
    const float share = h.quality == 0 ? 0.4f : h.quality == 1 ? 0.7f : 1.0f;
    const auto& trees = game->stream->treesNear(viewer.x, viewer.z, otw::treeReach(above) * share);
    h.items.insert(h.items.end(), trees.begin(), trees.end());
#if STRATA_ABI_MINOR >= 13
    const auto& branches = game->stream->branches();   // the crowns of bare trees, filled in by treesNear
    h.wideLines[STRATA_LINES_ROUND_CAPS].insert(h.wideLines[STRATA_LINES_ROUND_CAPS].end(), branches.begin(), branches.end());
#endif
    const auto& signs = game->signs.items();
    h.items.insert(h.items.end(), signs.begin(), signs.end());
    for (const otw::SignView::Label& l : game->signs.labels()) h.label(l.at[0], l.at[1], l.at[2], l.text.c_str(), otw::kSignPixels);
    for (const otw::PlaceView::Label& l : game->places.labels()) h.label(l.at[0], l.at[1], l.at[2], l.text.c_str(), otw::kPlacePixels, {1.0f, 0.85f, 0.45f});
    if (game->bike.riding) {
        const otw::Walker& w = game->walker;
        for (const otw::BikeSegment& s : otw::handlebars(game->bike, w.x, w.eyeY, w.z))
            h.wideLine(s.from[0], s.from[1], s.from[2], s.to[0], s.to[1], s.to[2], {s.grey, s.grey, s.grey}, 2.0f, s.width, 1.0f,
                       STRATA_LINES_ON_TOP | STRATA_LINES_ROUND_CAPS);
    }
    h.meshes = game->stream->meshes();
    const otw::NightView& night = game->night;
    h.items.insert(h.items.end(), night.items().begin(), night.items().end());
    h.points.insert(h.points.end(), night.points().begin(), night.points().end());
    for (const StrataPointLight& l : night.lights()) h.light(l);
    game->buses.upload(h.engine);
    h.points.insert(h.points.end(), game->buses.glow().begin(), game->buses.glow().end());
    StrataPointLight treeLight{};
    if (game->stream->holidayLight(treeLight)) h.light(treeLight);
    float moonlight[3];
    night.lift(moonlight);
    const otw::Atmosphere& air = game->weather.atmosphere();
    h.ambientLift = {moonlight[0] + air.ambientLift[0], moonlight[1] + air.ambientLift[1], moonlight[2] + air.ambientLift[2]};
    h.ambientTint = {air.ambientTint[0], air.ambientTint[1], air.ambientTint[2]};
    h.sunIntensity = air.sunIntensity;
    h.sunTint = {air.sunTint[0], air.sunTint[1], air.sunTint[2]};
    h.opts.farPlane = air.farPlane;
    h.lines.insert(h.lines.end(), game->weather.lines().begin(), game->weather.lines().end());
    h.points.insert(h.points.end(), game->weather.points().begin(), game->weather.points().end());
}

extern "C" {

// The manifest's text, once the engine exists. Returns 0 when it cannot be read.
EMSCRIPTEN_KEEPALIVE int otw_start(const char* manifestText, float radius) {
    game = new Game;
    if (!otw::parseManifest(manifestText, "tiles", game->manifest)) return 0;
    const otw::Manifest& m = game->manifest;
    const double east = m.startEast + otw::kStartEast, north = m.startNorth + otw::kStartNorth;
    game->origin = {static_cast<int>(std::floor(east / m.tileSize)), static_cast<int>(std::floor(north / m.tileSize))};
    game->startX = static_cast<float>(east - game->origin.ix * static_cast<double>(m.tileSize));
    game->startZ = static_cast<float>((game->origin.iy + 1) * static_cast<double>(m.tileSize) - north);
    game->walker.x = game->startX;
    game->walker.z = game->startZ;
    game->walker.yawDeg = otw::kStartYaw;
    makeStream(strata_kit::host().engine, radius);
    return 1;
}

// A tile's bytes, downloaded and unpacked by the page. Returns 0 when they are not a tile.
EMSCRIPTEN_KEEPALIVE int otw_tile(int ix, int iy, const uint8_t* bytes, int size) {
    if (!game) return 0;
    otw::Tile tile;
    std::string why;
    if (!otw::parseTile(bytes, static_cast<size_t>(size), tile, &why)) {
        std::fprintf(stderr, "old-town-walk: tile %d %d: %s\n", ix, iy, why.c_str());
        return 0;
    }
    game->arrived[{ix, iy}] = std::move(tile);
    return 1;
}

// The bus timetable (the transit file, unpacked by the page) and today's date there, yyyymmdd. Returns 0 when it is not one.
EMSCRIPTEN_KEEPALIVE int otw_load_transit(const uint8_t* bytes, int size, int date) {
    if (!game) return 0;
    try {
        game->buses.use(otw::Transit::parse(std::vector<char>(reinterpret_cast<const char*>(bytes), reinterpret_cast<const char*>(bytes) + size)));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "old-town-walk: bus timetable: %s\n", e.what());
        return 0;
    }
    game->buses.setDate(date);
    return 1;
}

// The page's clock, as a fraction of the day: the buses run on it.
EMSCRIPTEN_KEEPALIVE void otw_set_clock(float dayFraction) {
    if (game) game->dayFraction = dayFraction;
}

// V: -1 when the map has no bus timetable, else 1 for buses shown and 0 for hidden.
EMSCRIPTEN_KEEPALIVE int otw_toggle_buses() {
    if (!game || !game->buses.available()) return -1;
    game->buses.setOn(!game->buses.on());
    return game->buses.on() ? 1 : 0;
}

// One frame of play. Returns the six floats the kit's camera takes.
EMSCRIPTEN_KEEPALIVE const float* otw_step(float dt, float ahead, float right, float up, int run, float dyaw, float dpitch) {
    if (!game || !game->stream) return nullptr;
    otw::Stream& s = *game->stream;
    otw::Walker& w = game->walker;
    game->sinceLoad += dt;
    // Nothing to see yet (or nothing to stand on, as after a lost context): a stall costs nothing, so tiles come whole.
    const bool hurry = !game->ready || game->arriving || !s.walkable(w.x, w.z);
    if (hurry || game->sinceLoad >= kLoadGapSeconds) {
        const int before = s.loads();
        if (!s.update(w.x, w.z, 1, hurry ? 0 : -1)) return nullptr;  // hurrying: whole tiles; else the configured budget
        if (s.loads() != before) game->sinceLoad = 0;
    }
    if (!game->placed && s.walkable(w.x, w.z) && startLoaded()) {
        // Only once everything nearby has loaded: a building in a tile still on its way cannot be stepped out of.
        w.clearOfBuildings(s.solids(), [&](float x, float z) { return s.walkable(x, z); });
        w.eyeY = s.groundAt(w.x, w.z) + otw::kEyeHeight;
        game->startX = w.x;  // R comes back here
        game->startZ = w.z;
        game->placed = true;
    }
    if (!game->ready && game->placed && startLoaded()) game->ready = true;
    if (game->arriving && s.walkable(w.x, w.z) && loadedAround(w.x, w.z, kArriveRadius)) {
        if (!game->flying) w.clearOfBuildings(s.solids(), [&](float x, float z) { return s.walkable(x, z); });
        const float ground = s.groundAt(w.x, w.z);
        w.eyeY = ground + (game->flying ? std::clamp(game->arriveHeight, otw::kFlyClearance, otw::kFlyCeiling) : game->bike.riding ? otw::kBikeEye : otw::kEyeHeight);
        game->arriving = false;
    }
    game->hurrying = run != 0 && (ahead != 0 || right != 0 || (game->flying && up != 0));
    w.look(dyaw, dpitch);
    const float fromX = w.x, fromZ = w.z;
    if (s.walkable(w.x, w.z) && !game->arriving) {  // false for a moment after a lost context, while tiles come back
        auto walkable = [&](float x, float z) { return s.walkable(x, z); };
        if (game->flying) {
            w.fly(walkable, [&](float x, float z) { return s.groundAt(x, z); }, ahead, right, up, run != 0, dt, game->flySpeed);
        } else if (game->bike.riding) {
            game->bike.ride(w, s.solids(), walkable, ahead, right, run != 0, dt, game->bikeSpeed);
            const float seat = s.groundAt(w.x, w.z) + otw::kBikeEye;
            w.eyeY += (seat - w.eyeY) * std::min(1.0f, dt * 10.0f);
        } else {
            w.step(s.solids(), walkable, ahead, right, run != 0, dt, game->walkSpeed);
            const float target = s.groundAt(w.x, w.z) + otw::kEyeHeight;
            w.eyeY += (target - w.eyeY) * std::min(1.0f, dt * 10.0f);
            w.stepHop(dt);
        }
    }
    // Only the ground covered by walking or riding counts, not flight or being set down somewhere.
    if (game->placed && !game->arriving) {
        const double moved = game->flying ? 0.0 : std::hypot(w.x - fromX, w.z - fromZ);
        game->milestones.watch(game->manifest.places, s.east(w.x), s.north(w.z), moved, game->flying,
                               [](const char* id) { arcadeReached(id); });
    }
    if (game->placed && game->signFrames % otw::kNightLooks == 0) {
        const strata_kit::Host& h = strata_kit::host();
        game->night.setSun(h.sunElevation);  // the page moves the sun through the kit
        game->night.update(s, w, game->flying, static_cast<size_t>(h.tier().maxLights));
    }
    game->night.tick(dt);
    s.tickHoliday(dt, game->twinkle);
    game->weather.aim(game->conditions.sky, strata_kit::host().sunElevation, kViewFar, w.eyeY - s.groundAt(w.x, w.z));
    const float eye[3] = {w.x, w.eyeY + w.hop, w.z};
    game->weather.update(dt, eye);
    if (game->placed && game->signFrames++ % 15 == 0) game->signs.update(game->manifest.streets, s, w, game->flying);
    if (game->placed && !game->arriving && game->signFrames % 15 == 1) game->places.update(game->manifest.places, s, w, game->flying);
    if (game->placed) game->buses.update(s, w, game->dayFraction, game->night.level());
    game->busNear = game->buses.nearText();
    game->busNext = game->buses.nextText();
    aimCamera();
    return game->camera;
}

// For the page's messages: 1 when a move by (ahead, right) would leave the map, 2 at the flight ceiling, 0 otherwise.
EMSCRIPTEN_KEEPALIVE int otw_limit(float ahead, float right, float rise, float reach) {
    if (!game || !game->stream) return 0;
    const otw::Stream& s = *game->stream;
    const otw::Walker& w = game->walker;
    if (game->flying && rise > 0 && w.eyeY - s.groundAt(w.x, w.z) >= otw::kFlyCeiling - 0.5f) return 2;
    float dx, dz;
    otw::travelDirection(w, game->bike, ahead, right, dx, dz);
    if (dx == 0 && dz == 0) return 0;
    return s.overTile(w.x + dx * reach, w.z + dz * reach) ? 0 : 1;
}

EMSCRIPTEN_KEEPALIVE void otw_jump() {
    if (game && !game->flying && !game->bike.riding) game->walker.jump();
}

EMSCRIPTEN_KEEPALIVE void otw_set_speeds(float fly, float walk) {
    if (!game) return;
    game->flySpeed = fly;
    game->walkSpeed = walk;
}

EMSCRIPTEN_KEEPALIVE void otw_go_to_start() {
    if (!game || !game->stream) return;
    otw::Walker& w = game->walker;
    w.x = game->startX;
    w.z = game->startZ;
    w.yawDeg = otw::kStartYaw;
    w.pitchDeg = 0;
    w.hop = w.hopSpeed = 0;
    game->flying = false;
    game->arriving = false;
    game->bike.dismount();
    w.eyeY = game->stream->groundAt(w.x, w.z) + otw::kEyeHeight;
}

// Moves the player to a spot, in manifest eastings and northings, for the map, landmarks and shared links. mode is 0 on
// foot, 1 on the bike, 2 flying, height metres above the ground. Returns 0 for a spot off the map. The map may have to
// load first, so the player is set down, clear of any building, a few frames later; the status says "arriving" until then.
EMSCRIPTEN_KEEPALIVE int otw_travel(double east, double north, float yaw, float pitch, int mode, float height) {
    if (!game || !game->stream) return 0;
    const otw::Stream& s = *game->stream;
    const float x = static_cast<float>(east - s.east(0)), z = static_cast<float>(s.north(0) - north);
    if (!s.overTile(x, z)) return 0;
    otw::Walker& w = game->walker;
    w.x = x;
    w.z = z;
    w.yawDeg = std::fmod(std::fmod(yaw, 360.0f) + 360.0f, 360.0f);
    w.pitchDeg = std::clamp(pitch, -85.0f, 85.0f);
    w.hop = w.hopSpeed = 0;
    game->flying = mode == 2;
    game->bike.dismount();
    if (mode == 1) game->bike.mount(w);
    game->arriveHeight = height;
    game->arriving = true;
    return 1;
}

// Gets on or off the bike, landing first if need be. Returns 1 when riding.
EMSCRIPTEN_KEEPALIVE int otw_toggle_bike() {
    if (!game || !game->stream) return 0;
    otw::Stream& s = *game->stream;
    if (game->flying) {
        game->flying = false;
        game->walker.clearOfBuildings(s.solids(), [&](float x, float z) { return s.walkable(x, z); });
    }
    if (game->bike.riding) game->bike.dismount();
    else game->bike.mount(game->walker);
    return game->bike.riding ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE void otw_set_bike_speed(float speed) {
    if (game) game->bikeSpeed = speed;
}

// Vertical degrees, as on the desktop. The kit reads its options afresh every frame and keeps them through a lost
// context, so this is all a field of view that changes in play needs. The page calls it once a frame.
EMSCRIPTEN_KEEPALIVE void otw_set_fov(float degrees) {
    strata_kit::host().opts.fovDegrees = degrees;
}

// The lamps and lit windows, off for a comparison. Takes effect at the next look, a few frames on.
EMSCRIPTEN_KEEPALIVE void otw_set_lamps(int on) {
    if (game) game->night.setOn(on != 0);
}

// The weather and the season, as the numbers of otw::WeatherChoice and otw::SeasonChoice (0 is Auto: by the date).
EMSCRIPTEN_KEEPALIVE void otw_set_weather(int weather, int season) {
    if (!game) return;
    game->weatherChoice = std::clamp(weather, 0, otw::kWeatherChoices - 1);
    game->seasonChoice = std::clamp(season, 0, otw::kSeasonChoices - 1);
    applyWeather();
}

// The day Auto goes by, for the page's tests and for a shared link; the page's own clock otherwise.
EMSCRIPTEN_KEEPALIVE void otw_set_date(int year, int month, int day) {
    if (!game) return;
    const otw::Date date{year, month, day};
    if (otw::civilFromDays(otw::daysFromCivil(date)) == date) game->date = date;
    applyWeather();
    applyHoliday();
}

// The Christmas lights, as the number of otw::HolidayChoice (0 is Auto); twinkle off for a visitor who asks for less motion.
EMSCRIPTEN_KEEPALIVE void otw_set_holiday(int choice, int twinkle) {
    if (!game) return;
    game->holidayChoice = std::clamp(choice, 0, otw::kHolidayChoices - 1);
    game->twinkle = twinkle != 0;
    applyHoliday();
}

// For the page and its tests: whether the lights are up, and how many bulbs the tiles in memory carry.
EMSCRIPTEN_KEEPALIVE const char* otw_holiday() {
    if (!game || !game->stream) return "{}";
    char text[120];
    std::snprintf(text, sizeof text, "{\"up\":%s,\"bulbs\":%d,\"meshes\":%d,\"repainting\":%d}", game->stream->holiday().on ? "true" : "false",
                  static_cast<int>(game->stream->holidayBulbs()), game->stream->meshes(), game->stream->repainting());
    game->holidayStatus = text;
    return game->holidayStatus.c_str();
}

// For the page and its tests: what the sky is, what lies on the ground, and what the weather puts in a frame.
EMSCRIPTEN_KEEPALIVE const char* otw_weather() {
    if (!game || !game->stream) return "{}";
    const otw::Atmosphere& air = game->weather.atmosphere();
    char text[260];
    std::snprintf(text, sizeof text, "{\"sky\":\"%s\",\"snow\":%.2f,\"day\":%.0f,\"far\":%.0f,\"veil\":%.2f,\"lines\":%d,\"points\":%d,\"repainting\":%d}",
                  otw::skyName(game->conditions.sky), static_cast<double>(game->conditions.snowCover), static_cast<double>(game->conditions.day),
                  static_cast<double>(air.farPlane), static_cast<double>(air.veil[3]), static_cast<int>(game->weather.lines().size()),
                  static_cast<int>(game->weather.points().size()), game->stream->repainting());
    game->weatherStatus = text;
    return game->weatherStatus.c_str();
}

// For the page's tests: how far night has come, and what the lamps put in a frame.
EMSCRIPTEN_KEEPALIVE const char* otw_night() {
    if (!game || !game->stream) return "{}";
    char text[120];
    std::snprintf(text, sizeof text, "{\"level\":%.3f,\"lamps\":%d,\"posts\":%d,\"points\":%d,\"lights\":%d}", static_cast<double>(game->night.level()),
                  static_cast<int>(game->stream->lamps().size()), static_cast<int>(game->night.items().size()),
                  static_cast<int>(game->night.points().size()), static_cast<int>(game->night.lights().size()));
    game->nightStatus = text;
    return game->nightStatus.c_str();
}

EMSCRIPTEN_KEEPALIVE int otw_toggle_fly() {
    if (!game || !game->stream) return 0;
    otw::Stream& s = *game->stream;
    game->flying = !game->flying;
    game->bike.dismount();
    if (game->flying) {
        game->walker.hop = game->walker.hopSpeed = 0;
        game->walker.eyeY += otw::kFlyClearance;  // lift off at once
    } else {
        game->walker.clearOfBuildings(s.solids(), [&](float x, float z) { return s.walkable(x, z); });
    }
    return game->flying ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE void otw_set_radius(float radius) {
    if (game && game->stream) game->stream->setLoadRadius(radius);
}

// For the page and its tests: where the player is and what is loaded.
EMSCRIPTEN_KEEPALIVE const char* otw_status() {
    if (!game || !game->stream) return "{}";
    const otw::Stream& s = *game->stream;
    const otw::Walker& w = game->walker;
    char text[640];
    std::snprintf(text, sizeof text,
                  "{\"ready\":%d,\"x\":%.2f,\"y\":%.2f,\"z\":%.2f,\"yaw\":%.1f,\"pitch\":%.1f,\"flying\":%d,\"tiles\":%d,"
                  "\"meshes\":%d,\"peak\":%d,\"loads\":%d,\"unloads\":%d,\"worstMs\":%.1f,\"waiting\":%d,\"height\":%.1f,\"street\":\"%s\",\"signs\":%d,\"riding\":%d,\"speed\":%.1f,\"pace\":%.2f,\"hurrying\":%d,\"fov\":%.1f,\"east\":%.2f,\"north\":%.2f,\"arriving\":%d}",
                  game->ready ? 1 : 0, static_cast<double>(w.x), static_cast<double>(w.eyeY), static_cast<double>(w.z),
                  static_cast<double>(w.yawDeg), static_cast<double>(w.pitchDeg), game->flying ? 1 : 0, s.tileCount(), s.meshes(),
                  s.peakMeshes(), s.loads(), s.unloads(), s.worstLoadMs(), s.waiting(), static_cast<double>(w.eyeY + w.hop - s.groundAt(w.x, w.z)),
                  game->signs.street().c_str(), static_cast<int>(game->signs.labels().size()), game->bike.riding ? 1 : 0, static_cast<double>(game->bike.speed),
                  static_cast<double>(otw::shownSpeed(game->flying, game->bike, game->flying ? game->flySpeed : game->walkSpeed, game->hurrying)), game->hurrying ? 1 : 0,
                  static_cast<double>(strata_kit::host().opts.fovDegrees), s.east(w.x), s.north(w.z), game->arriving ? 1 : 0);
    game->status = text;
    game->status.pop_back();  // the closing brace: a place's name has no set length
    auto plain = [](std::string text) {
        for (char& c : text) if (c == '"' || c == '\\') c = '\'';
        return text;
    };
    game->status += ",\"place\":\"" + game->places.here() + "\",\"arrivals\":" + std::to_string(game->places.arrivals()) + ",\"buses\":" +
                    std::to_string(game->buses.shown()) + ",\"bus\":\"" + plain(game->busNear) + "\",\"busNext\":\"" + plain(game->busNext) + "\"}";
    return game->status.c_str();
}

}  // extern "C"
