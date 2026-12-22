// old-town-walk: walk or fly a streamed map of Old Town Fort Collins.
// `old-town-walk --help` lists the options, and H in the window lists the controls.
#include <algorithm>
#include <numeric>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "otw.h"
#include "buses.h"
#include "label_clash.h"
#include "gamepad.h"
#include "streetkit/app/gamepad_sdl.h"
#include "exe_dir.h"
#include "settings.h"
#include "spot_panels.h"
#include "streaming.h"
#include "strata/strata.h"
#include "tile.h"
#include "streetkit/app/tile_reader.h"
#include "bike_view.h"
#include "map_view.h"
#include "guided_walk.h"
#include "place_view.h"
#include "places_panel.h"
#include "streetkit/app/script.h"
#include "night_view.h"
#include "sign_view.h"
#include "tile_stream.h"
#include "walker.h"
#include "weather_view.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {

using otw::check;
using otw::Clock;
using otw::Stream;
double ms(Clock::time_point from) { return otw::msSince(from); }

constexpr int kA = 4, kB = 5, kD = 7, kE = 8, kF = 9, kH = 11, kI = 12, kR = 21, kZ = 29, k9 = 38, k0 = 39, kBackspace = 42, kTab = 43, kMinus = 45, kEquals = 46, kComma = 54, kPeriod = 55, kPageUp = 75, kPageDown = 78, kP = 19, kQ = 20, kSpace = 44, kLeftCtrl = 224, kS = 22, kW = 26, kEscape = 41, kLeftBracket = 47, kRightBracket = 48, kM = 16, kG = 10, kT = 23, kEnter = 40, kSlash = 56, kK = 14, kC = 6, kV = 25, kX = 27,
              kRight = 79, kLeft = 80, kDown = 81, kUp = 82;

constexpr size_t kPointLights = 8;
constexpr float kViewFar = 1600.0f;  // the camera's far plane in clear air; weather brings it in (haze)

constexpr const char* kUsage =
    "old-town-walk: walk or fly through Old Town Fort Collins\n"
    "\n"
    "  --tiles DIR        the tiles to open (default: the tiles folder beside the program)\n"
    "  --radius M         how far detailed tiles load (default 700, or your saved view)\n"
    "  --bike             start on the bike\n"
    "  --fly              start in the air, --altitude M above the ground (default 60)\n"
    "  --east M --north M start this far from the usual start\n"
    "  --yaw D --pitch D  start facing this way; yaw 0 is north, 90 is east\n"
    "  --time T           time of day, 0 to 1 (default 0.45)\n"
    "  --buses            draw the buses in a --headless render (a window draws them)\n"
    "  --transit FILE     the bus timetable (default: old-town.transit in the tiles folder)\n"
    "  --weather W        auto, clear, overcast, rain, snow or fog (default: your saved choice; auto follows the date)\n"
    "  --season S         auto, spring, summer, autumn or winter (default: your saved choice; auto follows the date)\n"
    "  --date YYYY-MM-DD  the day that auto weather, seasons, the bus timetable and Christmas lights go by (default: today)\n"
    "  --holiday-lights L auto (25 November to 6 January), on or off (default: your saved choice)\n"
    "  --help-panel       draw the help (--help-more: its second page) in a --headless render\n"
    "  --ui-scale S       text and panel size, 0.75 to 2 (default: follows the window; or ui_scale in the settings)\n"
    "  --map, --big-map   draw the corner map, or the large one, in a --headless render\n"
    "  --places           draw the Places panel in a --headless render\n"
    "  --streets TEXT     draw the street search with TEXT typed, in a --headless render\n"
    "  --bookmarks        draw the bookmarks panel (from --settings) in a --headless render\n"
    "  --guided           begin the guided walk (in a render, to see its panel)\n"
    "  --settings FILE    keep settings, and where you left off, in FILE (a render reads it too)\n"
    "  --width W --height H  window size\n"
    "  --help             this list\n"
    "\n"
    "Rendering without a window:\n"
    "  --cascades N       shadow cascades, 0 to 4 (default 4; 0 turns shadows off, for timing the rest)\n"
    "  --upload-budget MS milliseconds of tile upload a frame may spend (default 2; 0 uploads a whole tile at once)\n"
    "  --sync-tiles       read tiles on the frame thread, as before (to compare with --bench-walk)\n"
    "  --bench N          after a --headless render, time N frames turning once round (--bench-walk also walks ahead) and print frame stats\n"
    "  --headless         render and exit; saved settings are ignored\n"
    "  --screenshot FILE  write the frame to a PNG; --hud draws the status panel on it\n"
    "  --walk-ahead S     walk forward first, --run to run\n"
    "  --pass-east M --pass-north M  move in a straight line; fails if no tile unloaded\n"
    "\n"
    "Scripted input, for tests (docs/scripted-input.md):\n"
    "  --script FILE      play key presses and clicks from FILE into the real event loop with no window,\n"
    "                     check its expect lines, print the final state as JSON; needs --settings FILE\n"
    "\n"
    "Press H in the window for the controls.\n";

struct Args {
    std::string tiles, screenshot, settings, script;  // tiles: from --tiles, or found beside the program
    bool bike = false, fly = false;
    float altitude = 60;  // metres above the ground when --fly starts
    int weather = -1, season = -1;  // --weather and --season as a WeatherChoice and SeasonChoice; -1: the saved one
    otw::Date date = otw::today();
    int holiday = -1;  // --holiday-lights as a HolidayChoice; -1: the saved one
    float time = 0.45f, yaw = otw::kStartYaw, pitch = 0, radius = 700, walkAhead = 0, east = 0, north = 0, passEast = 0, passNorth = 0;
    int width = 1280, height = 720, bench = 0, cascades = 4;
    bool headless = false, run = false, hud = false, radiusGiven = false, map = false, bigMap = false, placesPanel = false, guided = false, bookmarksPanel = false;
    std::string streetQuery;  // a street search to draw in a render
    bool streetsPanel = false;
    bool buses = false;  // --buses: a headless render draws them (they depend on the date, so a render has to ask)
    int busDate = 0;     // --date as yyyymmdd, the timetable day; 0 is today in Colorado
    std::string transit;
    bool helpPanel = false, helpMore = false;  // the help page in a --headless render (its second page for --help-more)
    float uiScale = 0;  // --ui-scale: text and panel size, 0.75 to 2 (0: follow the window, or the saved setting)
    bool benchWalk = false, syncTiles = false;
    double uploadBudget = 2;  // ms of a tile's upload one frame may spend; a tile arrives over several frames
    bool placed = false;  // a --east, --north, --yaw, --pitch, --fly or --bike: start there, not where the last walk ended
};

// %APPDATA%/old-town-walk, or the XDG config folder. Outside the program's own folder, so an update cannot lose it.
std::filesystem::path settingsPath(const std::string& given = {}) {
    if (!given.empty()) return given;
    if (const char* d = std::getenv("APPDATA")) return std::filesystem::path(d) / "old-town-walk" / "settings.txt";
    if (const char* d = std::getenv("XDG_CONFIG_HOME")) return std::filesystem::path(d) / "old-town-walk" / "settings.txt";
    if (const char* d = std::getenv("HOME")) return std::filesystem::path(d) / ".config" / "old-town-walk" / "settings.txt";
    return {};
}

otw::Settings loadSettings(const std::string& given) {
    std::ifstream in(settingsPath(given));
    std::ostringstream text;
    text << in.rdbuf();
    return otw::parseSettings(text.str());
}

void saveSettings(const otw::Settings& s, const std::string& given) {
    const std::filesystem::path path = settingsPath(given);
    if (path.empty()) return;
    std::error_code ignored;  // settings are a convenience: failing to keep them must not stop anything
    std::filesystem::create_directories(path.parent_path(), ignored);
    std::ofstream(path) << otw::formatSettings(s);
}

bool parse(int argc, char** argv, Args& a) {
    for (int i = 1; i < argc; ++i) {
        const std::string k = argv[i];
        if (k == "--help" || k == "-h") {
            std::fputs(kUsage, stdout);
            std::exit(0);
        }
        const bool flag = k == "--bike" || k == "--fly" || k == "--headless" || k == "--run" || k == "--hud" || k == "--map" || k == "--big-map" || k == "--places" || k == "--guided" || k == "--bookmarks" || k == "--help-panel" || k == "--help-more" || k == "--bench-walk" || k == "--sync-tiles" || k == "--buses";
        if (!flag && k.rfind("--", 0) == 0 && i + 1 >= argc) {
            std::fprintf(stderr, "old-town-walk: %s needs a value (--help lists the options)\n", k.c_str());
            return false;
        }
        auto val = [&]() -> const char* { return argv[++i]; };
        if (k == "--tiles") a.tiles = val();
        else if (k == "--buses") a.buses = true;
        else if (k == "--transit") a.transit = val();
        else if (k == "--time") a.time = static_cast<float>(std::atof(val()));
        else if (k == "--weather" || k == "--season") {
            const bool weather = k == "--weather";
            const int found = otw::choiceNamed(val(), weather ? otw::kWeatherChoices : otw::kSeasonChoices,
                                               [&](int c) { return weather ? otw::weatherName(static_cast<otw::WeatherChoice>(c)) : otw::seasonName(static_cast<otw::SeasonChoice>(c)); });
            if (found < 0) {
                std::fprintf(stderr, "old-town-walk: %s takes %s (--help lists the options)\n", k.c_str(),
                             weather ? "auto, clear, overcast, rain, snow or fog" : "auto, spring, summer, autumn or winter");
                return false;
            }
            (weather ? a.weather : a.season) = found;
        }
        else if (k == "--date") {
            std::string day = val();
            if (day.size() == 8 && day.find('-') == std::string::npos) day = day.substr(0, 4) + "-" + day.substr(4, 2) + "-" + day.substr(6);
            if (!otw::parseDate(day.c_str(), a.date)) {
                std::fprintf(stderr, "old-town-walk: --date takes a day like 2026-10-15\n");
                return false;
            }
            a.busDate = a.date.year * 10000 + a.date.month * 100 + a.date.day;
        }
        else if (k == "--yaw") a.yaw = static_cast<float>(std::atof(val())), a.placed = true;
        else if (k == "--pitch") a.pitch = static_cast<float>(std::atof(val())), a.placed = true;
        else if (k == "--fly") a.fly = a.placed = true;
        else if (k == "--bike") a.bike = a.placed = true;
        else if (k == "--altitude") a.altitude = static_cast<float>(std::atof(val()));
        else if (k == "--radius") {
            a.radius = static_cast<float>(std::atof(val()));
            a.radiusGiven = true;
        }
        else if (k == "--east") a.east = static_cast<float>(std::atof(val())), a.placed = true;
        else if (k == "--north") a.north = static_cast<float>(std::atof(val())), a.placed = true;
        else if (k == "--pass-east") a.passEast = static_cast<float>(std::atof(val()));
        else if (k == "--pass-north") a.passNorth = static_cast<float>(std::atof(val()));
        else if (k == "--walk-ahead") a.walkAhead = static_cast<float>(std::atof(val()));
        else if (k == "--width") a.width = std::atoi(val());
        else if (k == "--height") a.height = std::atoi(val());
        else if (k == "--cascades") a.cascades = std::clamp(std::atoi(val()), 0, 4);
        else if (k == "--bench") a.bench = std::atoi(val());
        else if (k == "--bench-walk") a.benchWalk = true;
        else if (k == "--sync-tiles") a.syncTiles = true;
        else if (k == "--upload-budget") a.uploadBudget = std::max(0.0, std::atof(val()));
        else if (k == "--headless") a.headless = true;
        else if (k == "--run") a.run = true;
        else if (k == "--hud") a.hud = true;
        else if (k == "--map") a.map = true;
        else if (k == "--big-map") a.bigMap = true;
        else if (k == "--places") a.placesPanel = true;
        else if (k == "--holiday-lights") {
            a.holiday = otw::choiceNamed(val(), otw::kHolidayChoices, [](int c) { return otw::holidayName(static_cast<otw::HolidayChoice>(c)); });
            if (a.holiday < 0) {
                std::fprintf(stderr, "old-town-walk: --holiday-lights takes auto, on or off (--help lists the options)\n");
                return false;
            }
        }
        else if (k == "--help-panel") a.helpPanel = true;
        else if (k == "--help-more") a.helpPanel = a.helpMore = true;
        else if (k == "--ui-scale") a.uiScale = static_cast<float>(std::atof(val()));
        else if (k == "--guided") a.guided = true;
        else if (k == "--bookmarks") a.bookmarksPanel = true;
        else if (k == "--streets") a.streetQuery = val(), a.streetsPanel = true;
        else if (k == "--screenshot") a.screenshot = val();
        else if (k == "--settings") a.settings = val();
        else if (k == "--script") a.script = val();
        else {
            std::fprintf(stderr, "old-town-walk: unknown option %s (--help lists the options)\n", k.c_str());
            return false;
        }
    }
    if (!a.script.empty() && (a.settings.empty() || a.headless)) {
        std::fprintf(stderr, "old-town-walk: --script needs --settings FILE (so your own settings stay as they are) and replaces --headless\n");
        return false;
    }
    return a.width > 0 && a.height > 0;
}

// Says why the program cannot go on. On Windows a window that was double-clicked has no console to read, so a window
// that was asked for gets a message box too.
void fatal(const std::string& what, bool popup) {
    std::fprintf(stderr, "old-town-walk: %s\n", what.c_str());
#ifdef _WIN32
    if (popup) MessageBoxA(nullptr, what.c_str(), "Old Town Walk", MB_OK | MB_ICONERROR);
#else
    (void)popup;
#endif
}

}  // namespace

int main(int argc, char** argv) {
    Args a;
    if (!parse(argc, argv, a)) return 2;
    const bool scripted = !a.script.empty();  // no window, but the interactive loop, a frame at a time
    std::vector<otw::ScriptStep> steps;
    if (scripted) {
        std::ifstream in(a.script);
        std::ostringstream text;
        text << in.rdbuf();
        std::string why;
        if (!in || !otw::parseScript(text.str(), steps, &why)) {
            std::fprintf(stderr, "old-town-walk: %s: %s\n", a.script.c_str(), in ? why.c_str() : "cannot read it");
            return 2;
        }
    }
    otw::Manifest manifest;
    if (a.tiles.empty()) a.tiles = otw::findTiles(argc > 0 ? argv[0] : "");
    if (a.tiles.empty()) {
        fatal("There is no map beside the program. Unzip the whole download, or pass --tiles DIR.", !a.headless && a.script.empty());
        return 1;
    }
    std::string err;
    if (!otw::loadManifest(a.tiles, manifest, &err)) {
        fatal(err + " (unzip the whole download again, or pass --tiles DIR)", !a.headless && a.script.empty());
        return 1;
    }
    if (strata_abi_version() != STRATA_ABI_VERSION || strata_abi_minor() < 11) {
        std::fprintf(stderr, "old-town-walk: Strata %s is too old (needs ABI 1.11 for the status panel)\n", strata_version_string());
        return 1;
    }
    StrataEngineDesc desc{};
    desc.struct_size = sizeof desc;
    desc.abi_version = STRATA_ABI_VERSION;
    desc.surface = a.headless || scripted ? STRATA_SURFACE_HEADLESS : STRATA_SURFACE_WINDOW;
    desc.width = a.width;
    desc.height = a.height;
    desc.flags = a.headless || scripted ? 0u : static_cast<uint32_t>(STRATA_FLAG_VSYNC);
    desc.title = "Old Town Walk";
    StrataEngine* engine = nullptr;
    const StrataStatus created = strata_create(&desc, &engine);
    if (created != STRATA_OK) {
        // A PC with no OpenGL 4.5 (an old card or driver, a remote desktop) would otherwise close the window of a double-clicked program without a word.
        fatal(std::string("The graphics could not be started: ") + strata_status_string(created) + " (" + strata_last_error() +
              "). Old Town Walk needs a graphics card with OpenGL 4.5; updating its driver often helps.", !a.headless && !scripted);
        return 1;
    }
    std::printf("Strata %s on %s\n", strata_version_string(), strata_gpu_description(engine));

    // A render has to come out the same for everyone, so only a window reads or writes saved settings, unless --settings names a file.
    const bool useSaved = !a.headless || !a.settings.empty();
    const otw::Settings saved = useSaved ? loadSettings(a.settings) : otw::Settings{};
    if (!a.radiusGiven && useSaved) a.radius = saved.viewRadius;
    // The usual start, which R returns to. A walk that ended elsewhere on the map begins there instead, unless the command line says where.
    const double homeEast = manifest.startEast + otw::kStartEast, homeNorth = manifest.startNorth + otw::kStartNorth;
    double startEast = homeEast + a.east, startNorth = homeNorth + a.north;
    const float homeYaw = a.yaw, homePitch = a.pitch;
    const double resetEast = homeEast + a.east, resetNorth = homeNorth + a.north;  // where R goes
    const otw::Spot& left = saved.spot;
    bool resumed = false;  // said once the window is up, or the player is left wondering why this is not the usual start
    if (useSaved && !a.placed && left.saved && manifest.has({static_cast<int>(std::floor((homeEast + left.east) / manifest.tileSize)),
                                                                static_cast<int>(std::floor((homeNorth + left.north) / manifest.tileSize))})) {
        startEast = homeEast + left.east;
        startNorth = homeNorth + left.north;
        a.yaw = left.yaw;
        a.pitch = left.pitch;
        a.fly = left.flying;
        a.bike = left.riding && !left.flying;
        if (left.flying) a.altitude = std::max(left.height, otw::kFlyClearance);
        resumed = true;
    }
    const otw::TileKey origin{static_cast<int>(std::floor(startEast / manifest.tileSize)),
                                static_cast<int>(std::floor(startNorth / manifest.tileSize))};
    otw::StreamConfig config;
    config.loadRadius = a.radius;
    config.unloadRadius = a.radius + 200;
    config.uploadBudgetMs = a.uploadBudget;
    config.reservedMeshes += otw::kBusMeshes;  // the buses' pool is not the ground's to take
    // Tiles are read on a worker thread once the walk begins. Until then (the first screen, a jump, a headless render) the
    // ground has to be there when update returns, so the read happens on the spot.
    otw::TileReader reader(manifest);
    bool blockingReads = true;
    Stream stream(engine, manifest, origin, config, [&](otw::TileKey k, otw::Tile& t, std::string* why) {
        return reader.fetch(k, t, why, blockingReads);
    });

    // A render with no settings file has to come out the same on every day, so it is a clear summer day unless it says otherwise.
    const bool plainRender = a.headless && a.settings.empty();
    int weatherChoice = a.weather >= 0 ? a.weather : plainRender ? static_cast<int>(otw::WeatherChoice::Clear) : saved.weather;
    int seasonChoice = a.season >= 0 ? a.season : plainRender ? static_cast<int>(otw::SeasonChoice::Summer) : saved.season;
    otw::Conditions conditions;
    otw::WeatherView weather;
    if (!weather.create(engine)) std::fprintf(stderr, "old-town-walk: no sky veil: weather draws without one\n");
    auto setWeather = [&] {
        conditions = otw::conditionsFor(static_cast<otw::WeatherChoice>(weatherChoice), static_cast<otw::SeasonChoice>(seasonChoice), a.date,
                                        manifest.latitude, otw::fortCollinsClimate());
        stream.setConditions(conditions);
    };
    setWeather();
    int holidayChoice = a.holiday >= 0 ? a.holiday : plainRender ? static_cast<int>(otw::HolidayChoice::Off) : saved.holiday;
    auto setHoliday = [&] {
        stream.setHoliday(otw::holidayPlan(otw::holidayLightsOn(static_cast<otw::HolidayChoice>(holidayChoice), a.date)));
    };
    setHoliday();

    otw::Walker walker;
    walker.x = static_cast<float>(startEast - origin.ix * static_cast<double>(manifest.tileSize));
    walker.z = static_cast<float>((origin.iy + 1) * static_cast<double>(manifest.tileSize) - startNorth);
    walker.yawDeg = otw::wrapDegrees(a.yaw);
    walker.pitchDeg = a.pitch;
    bool ok = stream.update(walker.x, walker.z, 1000, 0);  // no budget: every tile whole before the first frame
    if (ok) {
        walker.clearOfBuildings(stream.solids(), [&](float x, float z) { return stream.walkable(x, z); });
        walker.eyeY = stream.groundAt(walker.x, walker.z) + otw::kEyeHeight;
    }

    StrataLighting light{};
    strata_lighting_defaults(STRATA_LIGHTING_SUN, &light);
    light.latitude_degrees = static_cast<float>(manifest.latitude);
    light.time_of_day = a.time;
    light.cascade_count = a.cascades;
    light.shadow_map_size = 2048;
    light.shadow_distance = 300.0f;
    light.split_lambda = 0.8f;
    light.fog = 1;

    int w = a.width, h = a.height;
    const float uiSetting = a.uiScale > 0 ? std::clamp(a.uiScale, otw::kMinUiScale, otw::kMaxUiScale) : saved.uiScale;  // 0: follow the window
    otw::UiMetrics ui = otw::uiMetrics(otw::uiScaleFor(uiSetting, w, h));
    bool flying = a.fly, hud = a.hud || (!a.headless && saved.panel), invertLook = saved.invertLook, reduceMotion = saved.reduceMotion;
    float flySpeed = saved.flySpeed, walkSpeed = saved.walkSpeed, sensitivity = saved.sensitivity, fov = saved.fov, zoom = 1, fps = 60;
    bool helpOpen = !a.headless || a.helpPanel, helpAtStart = helpOpen, mouseHeld = false, hurrying = false;
    int helpPage = a.helpMore ? 1 : 0;  // 0 the keys, 1 the map and what goes with it
    bool mapOn = a.map || (!a.headless && saved.map), bigMap = a.bigMap, placesOpen = a.placesPanel, mapMouseWas = false;
    otw::GuidedWalk walk;
    otw::SpotPanels panels;  // street search (/) and bookmarks (K)
    panels.bookmarks().set(saved.bookmarks);
    panels.setScale(ui.scale);
    size_t placeSel = 0;  // the highlighted row of the Places panel
    float mouseX = 0, mouseY = 0;  // the cursor, in drawable pixels, while the large map has it free
    const float mouseScale = [&] {  // SDL reports the mouse in window points, and the screen is drawn in pixels
        int dw = 0, dh = 0;
        strata_get_drawable_size(engine, &dw, &dh);
        return dw > 0 && a.width > 0 ? static_cast<float>(dw) / static_cast<float>(a.width) : 1.0f;
    }();
    std::string note;  // a passing message: what just happened, or why it did not
    float noteLeft = 0;
    auto say = [&](const std::string& text) {
        std::puts(text.c_str());
        note = text;
        noteLeft = 3;
    };
    if (resumed && !a.headless) {
        say("Continuing where you left off. R goes to the usual start");
        noteLeft = 6;
    }
    // One StrataText a line, because a '\n' inside one leaves no gap between lines.
    otw::SignView signs;
    otw::PlaceView places;
    std::string placeNote;  // waits for the message before it to finish
    int signFrames = 0;
    otw::NightView night;
    otw::Buses buses;
    {
        std::string why;
        if (buses.load(a.tiles, a.transit, &why)) std::printf("Bus timetable: %zu trips on %d\n", buses.tripsToday(), a.busDate ? a.busDate : buses.date());
        else if (!a.transit.empty()) std::fprintf(stderr, "old-town-walk: %s\n", why.c_str());
        buses.setDate(a.busDate);
        buses.setOn(!a.headless || scripted ? !scripted : a.buses);  // a render draws them when asked; a script starts without
    }
    float frameDt = 1.0f / 60.0f;  // the last frame's length, for what falls and fades
    otw::Bike bike;
    float bikeSpeed = saved.bikeSpeed;
    auto writeLines = [&](float x, float y, const std::string& text, const float color[4]) -> bool {
        std::vector<std::string> lines(1);
        for (char c : text) {
            if (c == '\n') lines.emplace_back();
            else lines.back() += c;
        }
        std::vector<StrataText> labels;
        for (size_t i = 0; i < lines.size(); ++i)
            labels.push_back({x, y + static_cast<float>(i) * ui.lineGap, ui.glyph, STRATA_TEXT_SHADOW, {color[0], color[1], color[2], color[3]}, lines[i].c_str()});
        return check(strata_submit_text(engine, labels.data(), static_cast<int32_t>(labels.size())), "text");
    };
    auto centre = [&](size_t chars) { return (static_cast<float>(w) - static_cast<float>(chars) * ui.glyph) / 2; };  // where a line of that many characters starts, centred
    // The map: the land, its roads, the landmarks, and the arrow that is you. Small in the corner, or large over the view.
    struct MapCache {
        int w = 0, h = 0;
        float scale = 0;
        bool big = false;
        otw::MapLayout layout;
        std::vector<otw::MapRect> tiles, roads;
    } mapCache;
    const otw::MapLand land = otw::landOf(manifest);
    auto mapLayout = [&](bool big) -> const MapCache& {
        if (mapCache.w != w || mapCache.h != h || mapCache.scale != ui.scale || mapCache.big != big || !mapCache.layout.valid()) {
            const float side = otw::cornerMapSide(w, h, ui.scale), top = std::round(40 * ui.scale), bottom = std::round(76 * ui.scale);
            mapCache.layout = big ? otw::fitMap(land, ui.pad * 2, top, static_cast<float>(w) - ui.pad * 4, static_cast<float>(h) - top - bottom)
                                  : otw::fitMap(land, static_cast<float>(w) - side - ui.pad, ui.pad, side, side);  // top right, clear of the messages along the bottom
            mapCache.tiles = otw::mapTiles(manifest, mapCache.layout);
            mapCache.roads = otw::mapRoads(manifest, mapCache.layout, (big ? 2.0f : 1.0f) * std::max(1.0f, std::round(ui.scale)));
            mapCache.w = w;
            mapCache.scale = ui.scale;
            mapCache.h = h;
            mapCache.big = big;
        }
        return mapCache;
    };
    // The landmark nearest a screen point on the large map, within a few pixels, or -1.
    auto landmarkAt = [&](float px, float py) -> int {
        const otw::MapLayout& l = mapLayout(true).layout;
        int best = -1;
        float nearest = 14;
        for (size_t i = 0; i < manifest.places.size(); ++i) {
            const float d = std::hypot(l.x(manifest.places[i].east) - px, l.y(manifest.places[i].north) - py);
            if (d <= nearest) {
                nearest = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    };
    auto drawMap = [&](bool big) -> bool {
        const MapCache& m = mapLayout(big);
        if (!m.layout.valid()) return true;
        const float dim[4] = {0, 0, 0, 0.6f}, backing[4] = {0, 0, 0, 0.55f}, ground[4] = {0.16f, 0.2f, 0.17f, 1}, road[4] = {0.62f, 0.64f, 0.6f, 1};
        const float white[4] = {1, 1, 1, 1}, gold[4] = {1, 0.85f, 0.35f, 1}, ink[4] = {0.05f, 0.05f, 0.05f, 1}, you[4] = {1, 0.35f, 0.25f, 1};
        std::vector<StrataRect> rects;
        auto add = [&](const otw::MapRect& r, const float color[4]) { rects.push_back({r.x, r.y, r.w, r.h, {color[0], color[1], color[2], color[3]}}); };
        if (big) rects.push_back({0, 0, static_cast<float>(w), static_cast<float>(h), {dim[0], dim[1], dim[2], dim[3]}});
        else add({m.layout.left - 4, m.layout.top - 4, m.layout.width + 8, m.layout.height + 8}, backing);
        for (const otw::MapRect& r : m.tiles) add(r, ground);
        for (const otw::MapRect& r : m.roads) add(r, road);
        const float dot = (big ? 8.0f : 4.0f) * ui.scale;
        for (size_t i = 0; i < manifest.places.size(); ++i) {
            const otw::Place& p = manifest.places[i];
            const bool target = walk.active() && i == walk.next();  // the guided walk's next landmark is bigger and white
            const float d = target ? dot + 4 : dot;
            add({m.layout.x(p.east) - d / 2, m.layout.y(p.north) - d / 2, d, d}, target ? white : gold);
        }
        const float cx = m.layout.x(stream.east(walker.x)), cy = m.layout.y(stream.north(walker.z)), size = (big ? 12.0f : 7.0f) * ui.scale;
        for (const otw::MapRect& r : otw::mapArrow(cx, cy, walker.yawDeg, size + 2)) add(r, ink);
        for (const otw::MapRect& r : otw::mapArrow(cx, cy, walker.yawDeg, size)) add(r, you);
        if (!check(strata_submit_rects(engine, rects.data(), static_cast<int32_t>(rects.size())), "map")) return false;
        if (!big) return true;
        const std::string title = otw::fitText(otw::bigMapTitle(static_cast<float>(w), ui.glyph), ui.cols(static_cast<float>(w)));
        if (!writeLines(centre(title.size()), ui.pad + 4 * ui.scale, title, white)) return false;
        for (size_t i = 0; i < manifest.places.size(); ++i) {
            const std::string number = std::to_string(i + 1);
            const StrataText label{m.layout.x(manifest.places[i].east) + 6 * ui.scale, m.layout.y(manifest.places[i].north) - 14 * ui.scale, ui.small, STRATA_TEXT_SHADOW, {gold[0], gold[1], gold[2], 1}, number.c_str()};
            if (!check(strata_submit_text(engine, &label, 1), "map number")) return false;
        }
        const int hover = landmarkAt(mouseX, mouseY);
        if (hover >= 0) {
            const std::string name = otw::fitText(std::to_string(hover + 1) + "  " + manifest.places[static_cast<size_t>(hover)].name, ui.cols(static_cast<float>(w)));
            if (!writeLines(centre(name.size()), static_cast<float>(h) - std::round(74 * ui.scale), name, gold)) return false;
        }
        return true;
    };
    // The Places panel: the landmarks in a list, the highlighted one's sentence beneath.
    auto drawPlacesPanel = [&]() -> bool {
        const otw::PlacesPanel panel = otw::placesPanel(static_cast<float>(w), static_cast<float>(h), manifest.places, ui.scale);
        const float white[4] = {1, 1, 1, 1}, gold[4] = {1, 0.85f, 0.35f, 1};
        std::vector<StrataRect> rects = {{0, 0, static_cast<float>(w), static_cast<float>(h), {0, 0, 0, 0.6f}},
                                         {panel.x, panel.y, panel.w, panel.h, {0, 0, 0, 0.75f}}};
        if (placeSel < manifest.places.size()) rects.push_back({panel.x + 4, panel.rowsTop + static_cast<float>(placeSel) * panel.rowHeight - 2, panel.w - 8, panel.rowHeight, {1, 0.85f, 0.35f, 0.3f}});
        if (!check(strata_submit_rects(engine, rects.data(), static_cast<int32_t>(rects.size())), "places panel")) return false;
        std::vector<StrataText> texts;
        const std::string title = "Go to: a number key (0 is 10), a click or Enter. Esc closes";
        const std::string heading = title.size() <= panel.columns ? title : "Go to: a click or Enter. Esc closes";
        texts.push_back({panel.x + 8, panel.y + 8, panel.glyph, STRATA_TEXT_SHADOW, {gold[0], gold[1], gold[2], 1}, heading.c_str()});
        // The row under the title says how to see them all, which the panel would otherwise keep quiet about.
        const std::string tour = walk.active() ? "T skips to the next stop of the guided walk" : "T starts a guided walk through them all, in order";
        if (tour.size() <= panel.columns) texts.push_back({panel.x + 8, panel.y + 8 + panel.rowHeight, panel.glyph, STRATA_TEXT_SHADOW, {white[0], white[1], white[2], 0.7f}, tour.c_str()});
        std::vector<std::string> rows;
        for (size_t i = 0; i < manifest.places.size(); ++i) rows.push_back(otw::placeRow(i, manifest.places[i].name));
        for (size_t i = 0; i < rows.size(); ++i)
            texts.push_back({panel.x + 8, panel.rowsTop + static_cast<float>(i) * panel.rowHeight, panel.glyph, STRATA_TEXT_SHADOW,
                             {white[0], white[1], white[2], i == placeSel ? 1.0f : 0.85f}, rows[i].c_str()});
        std::vector<std::string> sentence;
        if (placeSel < manifest.places.size()) {
            const std::string wrappedText = otw::wrapped(manifest.places[placeSel].sentence, panel.columns);
            std::string line;
            for (char c : wrappedText + "\n") {
                if (c == '\n') {
                    sentence.push_back(line);
                    line.clear();
                } else {
                    line += c;
                }
            }
        }
        for (size_t i = 0; i < sentence.size(); ++i)
            texts.push_back({panel.x + 8, panel.sentenceTop + static_cast<float>(i) * panel.rowHeight, panel.glyph, STRATA_TEXT_SHADOW, {gold[0], gold[1], gold[2], 1}, sentence[i].c_str()});
        return check(strata_submit_text(engine, texts.data(), static_cast<int32_t>(texts.size())), "places text");
    };
    // The street search and the bookmarks: a title, a hint, then the rows, the chosen one lit.
    auto drawSpotPanel = [&]() -> bool {
        const otw::ListPanel panel = otw::listPanel(static_cast<float>(w), static_cast<float>(h), panels.roomFor(), ui.scale);
        const std::vector<otw::PanelRow> rows = panels.rows();
        const float white[4] = {1, 1, 1, 1}, gold[4] = {1, 0.85f, 0.35f, 1};
        std::vector<StrataRect> rects = {{0, 0, static_cast<float>(w), static_cast<float>(h), {0, 0, 0, 0.6f}},
                                         {panel.x, panel.y, panel.w, panel.h, {0, 0, 0, 0.75f}}};
        if (panels.selected() < rows.size()) rects.push_back({panel.x + 4, panel.rowsTop + static_cast<float>(panels.selected()) * panel.rowHeight - 2, panel.w - 8, panel.rowHeight, {1, 0.85f, 0.35f, 0.3f}});
        if (!check(strata_submit_rects(engine, rects.data(), static_cast<int32_t>(rects.size())), "spot panel")) return false;
        const std::string title = panels.title(), hint = panels.hint(), shortHint = "Enter goes. Esc closes";
        const std::string shownHint = hint.size() <= panel.columns ? hint : shortHint;
        std::vector<std::string> keep;  // the text must outlive the submit
        keep.reserve(rows.size() * 2 + 4);
        std::vector<StrataText> texts;
        auto put = [&](float x, float y, const std::string& text, const float* color, float alpha) {
            keep.push_back(text);
            texts.push_back({x, y, panel.glyph, STRATA_TEXT_SHADOW, {color[0], color[1], color[2], alpha}, keep.back().c_str()});
        };
        put(panel.x + 8, panel.y + 8, title.size() <= panel.columns ? title : title.substr(title.size() - panel.columns), gold, 1);
        put(panel.x + 8, panel.y + 8 + panel.rowHeight, shownHint, white, 0.7f);
        for (size_t i = 0; i < rows.size(); ++i) {
            const bool kept = rows[i].kind == otw::PanelRow::Go;
            std::string text = rows[i].text;
            const size_t room = panel.columns - (kept ? 4 : 0);
            if (text.size() > room) text = text.substr(0, room - 1) + "~";
            const float y = panel.rowsTop + static_cast<float>(i) * panel.rowHeight;
            put(panel.x + 8, y, text, rows[i].kind == otw::PanelRow::Undo || rows[i].kind == otw::PanelRow::Save ? gold : white, i == panels.selected() ? 1.0f : 0.85f);
            if (kept) put(panel.x + panel.w - 2.5f * panel.glyph, y, "x", white, i == panels.selected() ? 1.0f : 0.5f);  // click to delete
        }
        return check(strata_submit_text(engine, texts.data(), static_cast<int32_t>(texts.size())), "spot panel text");
    };
    auto overlay = [&]() -> bool {
        const float white[4] = {1, 1, 1, 1}, yellow[4] = {1, 0.9f, 0.5f, 1};
        const bool menu = bigMap || placesOpen || panels.open() != otw::PanelKind::None;  // a full-screen panel
        // What there is to draw, and so where each panel goes: the layout keeps them clear of each other at any window size.
        const char* page = helpPage == 0 ? otw::kHelpText : otw::kHelpMore;
        std::string status, walkLine1, walkLine2;
        float walkTurn = 0;
        if (hud) {
            const otw::HudState state{flying, otw::shownSpeed(flying, bike, flying ? flySpeed : walkSpeed, hurrying), stream.viewRadius(),
                                      walker.eyeY + walker.hop - stream.groundAt(walker.x, walker.z), walker.yawDeg, fps,
                                      stream.tileCount(), stream.waiting(), light.time_of_day, signs.street(), bike.riding, hurrying && !flying && !bike.riding, buses.nearText(), buses.nextText()};
            status = otw::hudText(state);
        }
        const bool walking = walk.active() && walk.next() < manifest.places.size();
        if (walking) {
            const otw::Place& target = manifest.places[walk.next()];
            const double east = stream.east(walker.x), north = stream.north(walker.z);
            walkLine1 = otw::nextText(target.name, otw::placeDistance(target, east, north));
            walkTurn = otw::turnToFace(walker.yawDeg, east, north, target.east, target.north);
            walkLine2 = otw::sideWord(walkTurn);  // the keys are in the message that starts the walk, and on the help's second page
            walkLine2[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(walkLine2[0])));
        }
        const std::string freed = helpOpen ? "Click to look around. Esc closes the help." : "Click to look around. Esc again quits.";
        otw::HudWants want;
        want.status = hud && !menu;
        want.help = helpOpen && !menu;
        want.minimap = mapOn && !menu;
        want.walk = walking && !menu;
        want.statusRows = otw::lineCount(status);
        want.statusCols = std::max<size_t>(26, otw::longestLine(status));
        want.helpCols = otw::longestLine(page);
        want.helpRows = otw::lineCount(page);
        want.walkChars = std::max(walkLine1.size(), walkLine2.size());
        want.hintChars = !a.headless && !mouseHeld && !menu ? freed.size() : 0;
        const otw::HudLayout lay = otw::hudLayout(w, h, ui.scale, want);
        if (!a.headless) {  // the map's credit stays on screen whatever else is hidden
            const StrataText credit{ui.pad + 4 * ui.scale, lay.creditY, ui.small, STRATA_TEXT_SHADOW, {1, 1, 1, 0.8f},
                                    "Map data (c) OpenStreetMap contributors, ODbL. Elevation: USGS."};
            if (!check(strata_submit_text(engine, &credit, 1), "credit")) return false;
        }
        if (noteLeft > 0) {
            const std::string shown = otw::wrapText(note, lay.noteCols);
            const float rows = static_cast<float>(otw::lineCount(shown));
            if (!writeLines(centre(otw::longestLine(shown)), lay.noteBottom - rows * ui.lineGap, shown, yellow)) return false;
        }
        if (!lay.hint.empty()) {
            const std::string shown = otw::wrapText(freed, lay.hintCols);
            if (!writeLines(lay.hint.x, lay.hint.y, shown, yellow)) return false;
        }
        if (bigMap) return drawMap(true);
        if (placesOpen) return drawPlacesPanel();
        if (panels.open() != otw::PanelKind::None) return drawSpotPanel();
        if (helpOpen) {
            const StrataRect panel{lay.help.x, lay.help.y, lay.help.w, lay.help.h, {0, 0, 0, 0.5f}};
            const otw::UiMetrics& hm = lay.helpMetrics;
            std::vector<std::string> lines(1);
            for (const char* c = page; *c; ++c) {
                if (*c == '\n') lines.emplace_back();
                else lines.back().push_back(*c);
            }
            std::vector<StrataText> labels;
            for (size_t i = 0; i < lines.size(); ++i)
                labels.push_back({panel.x + hm.pad, panel.y + 6 * hm.scale + static_cast<float>(i) * hm.lineGap, hm.glyph, STRATA_TEXT_SHADOW, {1, 1, 1, 1}, lines[i].c_str()});
            if (!check(strata_submit_rects(engine, &panel, 1), "help panel") || !check(strata_submit_text(engine, labels.data(), static_cast<int32_t>(labels.size())), "help text")) return false;
        }
        if (mapOn && !helpOpen && !drawMap(false)) return false;  // the help takes its corner
        if (!lay.walk.empty()) {
            std::vector<StrataRect> rects = {{lay.walk.x, lay.walk.y, lay.walk.w, lay.walk.h, {0, 0, 0, 0.5f}}};
            const float ink[4] = {0.05f, 0.05f, 0.05f, 1}, gold[4] = {1, 0.85f, 0.35f, 1};
            const float ax = lay.walk.x + 22 * ui.scale, ay = lay.walk.y + ui.lineGap + 5 * ui.scale;
            for (const otw::MapRect& r : otw::mapArrow(ax, ay, walkTurn, 15 * ui.scale)) rects.push_back({r.x, r.y, r.w, r.h, {ink[0], ink[1], ink[2], 1}});
            for (const otw::MapRect& r : otw::mapArrow(ax, ay, walkTurn, 13 * ui.scale)) rects.push_back({r.x, r.y, r.w, r.h, {gold[0], gold[1], gold[2], 1}});
            if (!check(strata_submit_rects(engine, rects.data(), static_cast<int32_t>(rects.size())), "walk panel") ||
                !writeLines(lay.walk.x + 44 * ui.scale, lay.walk.y + 6 * ui.scale, otw::fitText(walkLine1, lay.walkCols) + "\n" + otw::fitText(walkLine2, lay.walkCols), white))
                return false;
        }
        if (lay.status.empty()) return true;
        const StrataRect panel{lay.status.x, lay.status.y, lay.status.w, lay.status.h, {0, 0, 0, 0.5f}};
        return check(strata_submit_rects(engine, &panel, 1), "status panel") && writeLines(panel.x + ui.pad, panel.y + 6 * ui.scale, status, white);
    };
    auto drawBike = [&]() -> bool {
        if (!bike.riding) return true;
        std::vector<StrataWideLineVertex> lines;
        for (const otw::BikeSegment& s : otw::handlebars(bike, walker.x, walker.eyeY, walker.z)) {
            lines.push_back({{s.from[0], s.from[1], s.from[2]}, {s.grey, s.grey, s.grey, 1}, 2, s.width});
            lines.push_back({{s.to[0], s.to[1], s.to[2]}, {s.grey, s.grey, s.grey, 1}, 2, s.width});
        }
        return check(strata_submit_wide_lines(engine, lines.data(), static_cast<int32_t>(lines.size()), STRATA_LINES_ON_TOP | STRATA_LINES_ROUND_CAPS), "handlebars");
    };
    auto drawSigns = [&]() -> bool {
        const auto& items = signs.items();
        if (items.empty()) return true;
        std::vector<StrataText> texts;
        std::vector<float> anchors;
        for (const otw::SignView::Label& l : signs.labels()) {
            texts.push_back({-static_cast<float>(l.text.size()) * otw::kSignPixels / 2, -otw::kSignPixels, otw::kSignPixels,
                             STRATA_TEXT_SHADOW, {1, 1, 1, 1}, l.text.c_str()});
            anchors.insert(anchors.end(), l.at, l.at + 3);
        }
        return check(strata_submit_primitives(engine, items.data(), static_cast<int32_t>(items.size())), "signs") &&
               check(strata_submit_world_text(engine, texts.data(), anchors.data(), static_cast<int32_t>(texts.size())), "sign text");
    };
    StrataCamera camera{};  // the frame's, for putting labels where they do not overlap
    // Where a sign's label falls on the screen, for a landmark's to keep clear of.
    auto signBoxes = [&] {
        std::vector<otw::LabelBox> boxes;
        for (const otw::SignView::Label& l : signs.labels()) {
            float x, y;
            if (otw::screenPoint(camera.view, camera.projection, l.at, static_cast<float>(w), static_cast<float>(h), x, y))
                boxes.push_back({x, y, static_cast<float>(l.text.size()) * otw::kSignPixels, otw::kSignPixels});
        }
        return boxes;
    };
    auto drawPlaces = [&]() -> bool {
        if (places.labels().empty()) return true;
        std::vector<StrataText> texts;
        std::vector<float> anchors;
        const std::vector<otw::LabelBox> clear = signBoxes();
        for (const otw::PlaceView::Label& l : places.labels()) {
            // A landmark's name that would sit on a street sign stands one line higher, above the sign.
            float x, y, lift = 0;
            if (otw::screenPoint(camera.view, camera.projection, l.at, static_cast<float>(w), static_cast<float>(h), x, y)) {
                const otw::LabelBox box{x, y, static_cast<float>(l.text.size()) * otw::kPlacePixels, otw::kPlacePixels};
                for (const otw::LabelBox& sign : clear)
                    if (otw::overlap(box, sign)) lift = std::max(lift, otw::kPlacePixels + 8);
            }
            texts.push_back({-static_cast<float>(l.text.size()) * otw::kPlacePixels / 2, -otw::kPlacePixels - lift, otw::kPlacePixels,
                             STRATA_TEXT_SHADOW, {1, 0.85f, 0.45f, 1}, l.text.c_str()});
            anchors.insert(anchors.end(), l.at, l.at + 3);
        }
        return check(strata_submit_world_text(engine, texts.data(), anchors.data(), static_cast<int32_t>(texts.size())), "place text");
    };
    auto drawLamps = [&]() -> bool {
        const auto& items = night.items();
        const auto& points = night.points();
        return (items.empty() || check(strata_submit_primitives(engine, items.data(), static_cast<int32_t>(items.size())), "lamp posts")) &&
               (points.empty() || check(strata_submit_points(engine, points.data(), static_cast<int32_t>(points.size())), "lamps")) &&
               (buses.glow().empty() || check(strata_submit_points(engine, buses.glow().data(), static_cast<int32_t>(buses.glow().size())), "bus lights"));
    };
    auto drawBranches = [&]() -> bool {  // the crowns of the bare trees: the stream filled these in with the trees it handed out
        const auto& branches = stream.branches();
        return branches.empty() || check(strata_submit_wide_lines(engine, branches.data(), static_cast<int32_t>(branches.size()), STRATA_LINES_ROUND_CAPS), "branches");
    };
    auto drawWeather = [&]() -> bool {
        const auto& lines = weather.lines();
        const auto& points = weather.points();
        return (lines.empty() || check(strata_submit_lines(engine, lines.data(), static_cast<int32_t>(lines.size())), "rain")) &&
               (points.empty() || check(strata_submit_points(engine, points.data(), static_cast<int32_t>(points.size())), "snow"));
    };
    auto startOrSkipWalk = [&] {
        if (!walk.active()) {
            if (walk.start(manifest.places.size())) say("Guided walk: " + std::to_string(manifest.places.size()) + " landmarks. T skips one, Shift+T stops");
            else say("There are no landmarks to walk to");
        } else if (walk.skip()) {
            say("Skipped to " + manifest.places[walk.next()].name);
        } else {
            say("That was the last landmark: the guided walk is over");
        }
    };
    auto menuOpen = [&] { return bigMap || placesOpen || helpOpen || panels.open() != otw::PanelKind::None; };  // a full-screen panel, or the help: the labels in the world stay out of it, so none runs under the text
    // What a frame does besides drawing: the lamps, signs and landmarks near, and the guided walk's arrival.
    auto updateViews = [&] {
        if (signFrames % otw::kNightLooks == 0) {
            night.setSun(otw::sunElevation(light.time_of_day, light.latitude_degrees));
            night.update(stream, walker, flying, kPointLights);
        }
        if (signFrames++ % 15 == 0) signs.update(manifest.streets, stream, walker, flying);
        buses.update(stream, walker, light.time_of_day, night.level());
        if (signFrames % 15 == 1) {
            if (const otw::Place* arrived = places.update(manifest.places, stream, walker, flying)) placeNote = arrived->name + ": " + arrived->sentence;
            // Coming to the walk's landmark tells its sentence, also when the player was already standing there.
            if (const otw::Place* came = walk.update(manifest.places, stream.east(walker.x), stream.north(walker.z))) {
                placeNote = came->name + ": " + came->sentence;
                if (!walk.active()) placeNote += " That was the last landmark: the guided walk is over.";
            }
        }
        if (!placeNote.empty() && noteLeft <= 0) {
            say(otw::wrapped(placeNote, static_cast<size_t>(std::max(20, w - 32)) / static_cast<size_t>(ui.glyph)));
            noteLeft = otw::kPlaceNoteSeconds;
            placeNote.clear();
        }
    };
    auto draw = [&]() -> bool {
        updateViews();
        float ahead[3];
        walker.forward(ahead);
        const float eye[3] = {walker.x, walker.eyeY + walker.hop, walker.z};
        const float look[3] = {eye[0] + ahead[0], eye[1] + ahead[1], eye[2] + ahead[2]};
        // A rider leans into a turn. Tilting the camera's up shows it, unless the player asked for less motion.
        const float tilt = (reduceMotion ? 0.0f : bike.lean) * 3.14159265f / 180.0f, side = walker.yawDeg * 3.14159265f / 180.0f;
        const float up[3] = {std::cos(side) * std::sin(tilt), std::cos(tilt), std::sin(side) * std::sin(tilt)};
        StrataCamera c{};
        weather.aim(conditions.sky, otw::sunElevation(light.time_of_day, light.latitude_degrees), kViewFar,
                     walker.eyeY - stream.groundAt(walker.x, walker.z));
        weather.update(frameDt, eye);
        const otw::Atmosphere& air = weather.atmosphere();
        strata_camera_look_at(eye, look, up, fov * zoom, static_cast<float>(w) / static_cast<float>(std::max(1, h)), 0.1f, air.farPlane, &c);
        camera = c;
        StrataFrameDesc fd{};
        fd.clear_flags = STRATA_CLEAR_COLOR | STRATA_CLEAR_DEPTH | STRATA_CLEAR_SKY;
        const auto& trees = stream.treesNear(walker.x, walker.z, otw::treeReach(walker.eyeY - stream.groundAt(walker.x, walker.z)));
        stream.tickHoliday(frameDt, !reduceMotion && !a.headless);
        std::vector<StrataPointLight> lamps = night.lights();
        StrataPointLight treeLight{};
        if (stream.holidayLight(treeLight)) lamps.push_back(treeLight);
        float moonlight[3];
        night.lift(moonlight);
        buses.upload(engine);  // a mesh Strata has no room for just leaves that bus out
        for (int i = 0; i < 3; ++i) moonlight[i] += air.ambientLift[i];
        return check(strata_set_camera(engine, &c), "camera") && check(strata_set_lighting(engine, &light), "lighting") &&
               check(strata_set_ambient(engine, air.ambientTint, moonlight), "ambient") &&
               check(strata_set_sun_intensity(engine, air.sunIntensity, air.sunTint), "sun") &&
               check(strata_set_point_lights(engine, lamps.data(), static_cast<int32_t>(lamps.size())), "lamp lights") &&
               check(strata_begin_frame(engine, &fd), "begin_frame") &&
               check(strata_submit_primitives(engine, trees.data(), static_cast<int32_t>(trees.size())), "trees") &&
               drawBranches() && drawLamps() && drawWeather() && (menuOpen() || (drawSigns() && drawPlaces())) && drawBike() && overlay() &&
               check(strata_end_frame(engine), "end_frame");
    };
    auto walkableHere = [&](float x, float z) { return stream.walkable(x, z); };
    auto groundHere = [&](float x, float z) { return stream.groundAt(x, z); };
    if (flying) walker.eyeY = stream.groundAt(walker.x, walker.z) + a.altitude;
    auto toggleFlight = [&] {
        flying = !flying;
        bike.dismount();
        walker.hop = walker.hopSpeed = 0;
        if (flying) walker.eyeY += otw::kFlyClearance;  // lift off at once
        else walker.clearOfBuildings(stream.solids(), walkableHere);
        say(flying ? "Flying: E climbs, Q descends, F lands" : "Landed");
    };
    auto stepWalker = [&](float ahead, float right, bool run, float dt, float up = 0) {
        if (flying) {
            walker.fly(walkableHere, groundHere, ahead, right, up, run, dt, flySpeed);
            return;
        }
        if (bike.riding) {
            bike.ride(walker, stream.solids(), walkableHere, ahead, right, run, dt, bikeSpeed);
            const float seat = stream.groundAt(walker.x, walker.z) + otw::kBikeEye;
            walker.eyeY += (seat - walker.eyeY) * std::min(1.0f, dt * 10.0f);
            return;
        }
        walker.step(stream.solids(), [&](float x, float z) { return stream.walkable(x, z); }, ahead, right, run, dt, walkSpeed);
        const float target = stream.groundAt(walker.x, walker.z) + otw::kEyeHeight;
        walker.eyeY += (target - walker.eyeY) * std::min(1.0f, dt * 10.0f);
        walker.stepHop(dt);
    };

    if (a.bike && !flying) bike.mount(walker);
    if (a.guided) walk.start(manifest.places.size());
    if (a.streetsPanel) {
        panels.openStreets(&manifest);
        panels.setQuery(a.streetQuery);
    } else if (a.bookmarksPanel) {
        panels.openBookmarks();
    }
    if (a.headless) {
        const float dt = 1.0f / 60.0f;
        for (int i = 0, steps = static_cast<int>(a.walkAhead * 60.0f); ok && i < steps; ++i) {
            stepWalker(1, 0, a.run, dt);
            ok = stream.update(walker.x, walker.z, 1, 0);  // untimed: whole tiles, as a screenshot expects
        }
        const float passLength = std::hypot(a.passEast, a.passNorth);
        if (ok && passLength > 0) {
            const int steps = static_cast<int>(passLength * 2);  // half a metre at a time, a tile at most per step
            const float x0 = walker.x, z0 = walker.z;
            for (int i = 1; ok && i <= steps; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(steps);
                walker.x = x0 + a.passEast * u;
                walker.z = z0 - a.passNorth * u;
                ok = stream.update(walker.x, walker.z, 1, 0);
            }
            walker.eyeY = stream.groundAt(walker.x, walker.z) + otw::kEyeHeight;
            if (stream.unloads() == 0 || stream.peakMeshes() > STRATA_MAX_MESHES) {
                std::fprintf(stderr, "old-town-walk: the pass did not stream (%d unloads, peak %d meshes)\n", stream.unloads(), stream.peakMeshes());
                ok = false;
            }
        }
        if (ok && a.bench > 0) {
            // Each frame does what the window's loop does: move, stream one tile at most, build the frame.
            blockingReads = a.syncTiles || !a.benchWalk;
            std::vector<double> frame, update, cpu;
            double draws = 0, instances = 0, shadow = 0, opaque = 0;
            const auto t0 = Clock::now();
            for (int i = 0; ok && i < a.bench; ++i) {
                const auto f0 = Clock::now();
                walker.look(360.0f / static_cast<float>(a.bench), 0);
                if (a.benchWalk) stepWalker(1, 0, a.run, 0.2f);  // a long stride a frame, so a short run crosses several tiles
                ok = stream.update(walker.x, walker.z, 1);
                update.push_back(ms(f0));
                ok = ok && draw();
                StrataFrameStats fs{};
                strata_get_frame_stats(engine, &fs);
                draws += fs.draw_calls;
                instances += fs.instances;
                shadow += fs.cpu_ms_shadow;
                opaque += fs.cpu_ms_opaque;
                cpu.push_back(fs.cpu_ms_frame);
                frame.push_back(ms(f0));
            }
            auto pct = [](std::vector<double> v, double q) {
                if (v.empty()) return 0.0;
                std::sort(v.begin(), v.end());
                return v[std::min(v.size() - 1, static_cast<size_t>(q * static_cast<double>(v.size())))];
            };
            auto mean = [](const std::vector<double>& v) { return v.empty() ? 0.0 : std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size()); };
            const double n = a.bench;
            std::printf("bench: %.1f ms a frame over %d frames, a full turn%s\n", ms(t0) / n, a.bench, a.benchWalk ? " walking ahead" : "");
            std::printf("bench: frame ms mean %.2f p50 %.2f p95 %.2f max %.2f; stream+move mean %.2f max %.2f; Strata end_frame cpu mean %.2f p95 %.2f "
                        "(shadow %.2f, opaque %.2f); %.0f draw calls and %.0f instances a frame; %d loads, %d unloads, worst load %.1f ms in a frame (longest step %.1f ms)\n",
                        mean(frame), pct(frame, 0.5), pct(frame, 0.95), pct(frame, 1.0), mean(update), pct(update, 1.0), mean(cpu), pct(cpu, 0.95),
                        shadow / n, opaque / n, draws / n, instances / n, stream.loads(), stream.unloads(), stream.worstLoadMs(), stream.worstStepMs());
        }
        if (ok && !a.screenshot.empty()) ok = draw() && check(strata_save_screenshot_png(engine, a.screenshot.c_str()), "screenshot");
        StrataFrameStats st{};
        strata_get_frame_stats(engine, &st);
        std::printf("at %.1f, %.1f (tile %d %d); %d tiles held, %d meshes, peak %d of %d; %d loads, %d unloads, read %.1f ms, upload "
                    "%.1f ms each, worst %.1f ms (longest step %.1f ms); %d draw calls\n",
                    static_cast<double>(walker.x), static_cast<double>(walker.z), stream.keyAt(walker.x, walker.z).ix,
                    stream.keyAt(walker.x, walker.z).iy, stream.tileCount(), stream.meshes(), stream.peakMeshes(),
                    STRATA_MAX_MESHES, stream.loads(), stream.unloads(), stream.readMs() / std::max(1, stream.loads()),
                    stream.uploadMs() / std::max(1, stream.loads()), stream.worstLoadMs(), stream.worstStepMs(), st.draw_calls);
        strata_destroy(engine);
        return ok ? 0 : 1;
    }

    blockingReads = a.syncTiles;
    std::puts("H shows the controls");
    bool running = ok;
    // Sets the player down at a spot (UTM) with the map around it loaded, clear of any building. False off the map.
    auto goTo = [&](double east, double north, float yaw, float pitch) -> bool {
        const float x = static_cast<float>(east - stream.east(0)), z = static_cast<float>(stream.north(0) - north);
        if (!stream.overTile(x, z)) return false;
        bike.dismount();
        walker.x = x;
        walker.z = z;
        walker.yawDeg = otw::wrapDegrees(yaw);
        walker.pitchDeg = pitch;
        walker.hop = walker.hopSpeed = 0;
        flying = false;
        blockingReads = true;
        stream.update(x, z, 1000, 0);  // all of it now, so the ground is there to stand on
        blockingReads = a.syncTiles;
        walker.clearOfBuildings(stream.solids(), walkableHere);
        walker.eyeY = stream.groundAt(walker.x, walker.z) + otw::kEyeHeight;
        return true;
    };
    auto changeSpeed = [&](int notches) {
        float& speed = flying ? flySpeed : bike.riding ? bikeSpeed : walkSpeed;
        const float before = speed;
        if (flying) speed = otw::stepSpeed(speed, notches, otw::kMinFlySpeed, otw::kMaxFlySpeed);
        else if (bike.riding) speed = otw::stepSpeed(speed, notches, otw::kMinBikeSpeed, otw::kMaxBikeSpeed);
        else speed = otw::stepSpeed(speed, notches, otw::kMinWalkSpeed, otw::kMaxWalkSpeed);
        if (speed == before) {
            say(notches > 0 ? "That is the top speed" : "That is the lowest speed");
            return;
        }
        char text[48];
        std::snprintf(text, sizeof text, "%s speed %.*f m/s", flying ? "Flying" : bike.riding ? "Bike top" : "Walking", speed < 10 ? 1 : 0, static_cast<double>(speed));
        say(text);
    };
    auto changeView = [&](int steps) {
        const float before = stream.viewRadius(), radius = otw::stepViewRadius(before, steps);
        stream.setLoadRadius(radius);
        if (radius == before) say(steps > 0 ? "That is the longest view" : "That is the shortest view");
        else say("View " + std::to_string(static_cast<int>(radius)) + " m");
    };
    // A scripted run has no window to capture the mouse, so it only keeps the flag the loop reads.
    auto holdMouse = [&](bool hold) { mouseHeld = (scripted || check(strata_set_relative_mouse_mode(engine, hold ? 1 : 0), "mouse look")) && hold; };
    holdMouse(true);
    // The large map needs the cursor, so it takes the mouse and gives it back, and nothing moves while it is open.
    auto openBigMap = [&] {
        mapMouseWas = mouseHeld;
        holdMouse(false);
        bigMap = true;
        helpOpen = helpAtStart = false;
    };
    auto closeBigMap = [&] {
        bigMap = false;
        if (mapMouseWas) holdMouse(true);
    };
    auto openPlaces = [&] {
        mapMouseWas = mouseHeld;
        holdMouse(false);
        placesOpen = true;
        helpOpen = helpAtStart = false;
    };
    auto closePlaces = [&] {
        placesOpen = false;
        if (mapMouseWas) holdMouse(true);
    };
    auto openSpotPanel = [&](bool streets) {
        if (streets && manifest.streets.names.empty()) {
            say("This map has no street names to search");
            return;
        }
        mapMouseWas = mouseHeld;
        holdMouse(false);
        if (streets) panels.openStreets(&manifest);
        else panels.openBookmarks();
        helpOpen = helpAtStart = false;
    };
    auto closeSpotPanel = [&] {
        if (panels.open() != otw::PanelKind::None) panels.close();
        if (mapMouseWas) holdMouse(true);
    };
    auto whereBookmark = [&]() -> otw::Bookmark {
        const int onStreet = manifest.streets.streetAt(stream.east(walker.x), stream.north(walker.z), 40);  // the browser's reach
        const std::string street = manifest.streets.named(onStreet) ? manifest.streets.names[static_cast<size_t>(onStreet)] : std::string();
        otw::Bookmark b;
        b.name = otw::bookmarkName(panels.bookmarks().items(), street);
        b.east = static_cast<float>(stream.east(walker.x) - homeEast);
        b.north = static_cast<float>(stream.north(walker.z) - homeNorth);
        b.yaw = std::fmod(std::fmod(walker.yawDeg, 360.0f) + 360.0f, 360.0f);
        b.pitch = walker.pitchDeg;
        b.height = std::max(0.0f, walker.eyeY - stream.groundAt(walker.x, walker.z));
        b.mode = bike.riding ? 1 : flying ? 2 : 0;
        return b;
    };
    // Carries out what a key or click in the street search or the bookmarks meant.
    auto spotAction = [&](const otw::PanelAction& act) {
        switch (act.kind) {
        case otw::PanelAction::Close: closeSpotPanel(); break;
        case otw::PanelAction::GoStreet: {
            otw::StreetSpot spot;
            if (otw::streetSpotNear(manifest, act.street, stream.east(walker.x), stream.north(walker.z), spot) && goTo(spot.east, spot.north, spot.yaw, walker.pitchDeg)) {
                closeSpotPanel();
                say("Going to " + act.name);
            } else {
                say(act.name + " is not on the map");
            }
            break;
        }
        case otw::PanelAction::GoBookmark: {
            const otw::Bookmark b = panels.bookmarks().items()[act.index];
            if (goTo(homeEast + b.east, homeNorth + b.north, b.yaw, b.pitch)) {
                if (b.mode == 2) {
                    flying = true;
                    walker.eyeY = stream.groundAt(walker.x, walker.z) + std::max(b.height, otw::kFlyClearance);
                } else if (b.mode == 1) {
                    bike.mount(walker);
                }
                closeSpotPanel();
                say("Back at " + b.name);
            } else {
                say("That spot is not on the map");
            }
            break;
        }
        case otw::PanelAction::Save: {
            const otw::Bookmark b = whereBookmark();
            if (panels.save(b)) say("Saved " + b.name);
            break;
        }
        case otw::PanelAction::Deleted: say("Deleted " + act.name + ". U puts it back"); break;
        case otw::PanelAction::Undone: say("Put back " + act.name); break;
        case otw::PanelAction::Full: say(std::to_string(otw::kMaxBookmarks) + " bookmarks is the most: delete one to make room"); break;
        case otw::PanelAction::None: break;
        }
    };
    // Goes to a landmark and tells its sentence, as coming to it on foot does.
    auto goToPlace = [&](size_t i) -> bool {
        const otw::Place& p = manifest.places[i];
        if (!goTo(p.east, p.north, walker.yawDeg, walker.pitchDeg)) {
            say("That place is not on the map");
            return false;
        }
        places.update(manifest.places, stream, walker, false);  // so arriving is not told a second time
        placeNote.clear();
        say(otw::wrapped(p.name + ": " + p.sentence, static_cast<size_t>(std::max(20, w - 32)) / static_cast<size_t>(ui.glyph)));
        noteLeft = otw::kPlaceNoteSeconds;
        return true;
    };
    auto whereAmI = [&]() -> otw::Spot {
        return {true, static_cast<float>(stream.east(walker.x) - homeEast), static_cast<float>(stream.north(walker.z) - homeNorth), walker.yawDeg, walker.pitchDeg,
                std::max(0.0f, walker.eyeY - stream.groundAt(walker.x, walker.z)), flying, bike.riding};
    };
    auto current = [&]() -> otw::Settings {
        const otw::ViewSettings view = {flySpeed, walkSpeed, stream.viewRadius(), sensitivity, fov, hud, invertLook, saved.uiScale, weatherChoice, seasonChoice};
        return {view, bikeSpeed, reduceMotion, mapOn, holidayChoice, whereAmI(), panels.bookmarks().items()};
    };
    otw::Settings beforeReset;
    float undoLeft = 0;  // seconds a second Backspace still undoes the first
    struct Spot { float x, z, yaw, pitch, eyeY; bool flying, riding; } beforeStart{};
    float startUndoLeft = 0;  // and a second R the first
    bool held[256] = {};
    // A game controller: the real one (not in a script), or what a script's `pad` steps set. See gamepad.h.
    std::unique_ptr<otw::SdlPad> padDevice;
    if (!scripted && !a.headless) padDevice = std::make_unique<otw::SdlPad>();
    otw::PadState scriptPad;
    uint32_t scriptTapped = 0;
    std::string scriptPadNote, scriptPadName;
    otw::PadEdges padEdges;
    bool padJumpHeldOver = false;  // A that picked a row must not also jump when the panel closes under it
    int shots = 0;
    auto last = Clock::now();
    long frame = 0;  // a scripted run counts frames, 60 a second, in place of the clock
    int failures = 0;
    size_t nextStep = 0;
    using Fields = std::vector<std::pair<std::string, std::string>>;
    // Everything a script can check, and what --script prints. Strings that are numbers or true/false print bare.
    auto stateFields = [&]() -> Fields {
        const double east = stream.east(walker.x) - homeEast, north = stream.north(walker.z) - homeNorth;
        char buf[32];
        auto f = [&](double v) { std::snprintf(buf, sizeof buf, "%.2f", v); return std::string(buf); };
        auto yes = [](bool b) { return std::string(b ? "true" : "false"); };
        int nearest = 0;
        double nearestM = 0;
        for (size_t i = 0; i < manifest.places.size(); ++i) {
            const double d = otw::placeDistance(manifest.places[i], stream.east(walker.x), stream.north(walker.z));
            if (i == 0 || d < nearestM) nearestM = d, nearest = static_cast<int>(i) + 1;
        }
        const char* panel = bigMap ? "bigmap" : placesOpen ? "places" : panels.open() == otw::PanelKind::Streets ? "streets"
                            : panels.open() == otw::PanelKind::Bookmarks ? "bookmarks" : helpOpen ? "help" : "none";
        std::string kept;  // the saved spots' names, in order
        for (const otw::Bookmark& b : panels.bookmarks().items()) kept += (kept.empty() ? "" : "; ") + b.name;
        const int onStreet = manifest.streets.streetAt(stream.east(walker.x), stream.north(walker.z), 40);
        return {{"frame", std::to_string(frame)},
                {"east", f(east)}, {"north", f(north)}, {"yaw", f(walker.yawDeg)}, {"pitch", f(walker.pitchDeg)},
                {"height", f(std::max(0.0f, walker.eyeY - stream.groundAt(walker.x, walker.z)))},
                {"from_start_m", f(std::hypot(stream.east(walker.x) - resetEast, stream.north(walker.z) - resetNorth))},
                {"mode", flying ? "fly" : bike.riding ? "bike" : "walk"},
                {"buses", !buses.available() ? "none" : buses.on() ? "on" : "off"}, {"buses_shown", std::to_string(buses.shown())}, {"bus_near", buses.nearText()}, {"bus_next", buses.nextText()},
                {"time", f(light.time_of_day)}, {"weather", otw::weatherName(static_cast<otw::WeatherChoice>(weatherChoice))},
                {"season", otw::seasonName(static_cast<otw::SeasonChoice>(seasonChoice))}, {"sky", otw::skyName(conditions.sky)},
                {"snow_cover", f(conditions.snowCover)}, {"panel", panel},
                {"holiday_lights", otw::holidayName(static_cast<otw::HolidayChoice>(holidayChoice))}, {"lights_up", yes(stream.holiday().on)}, {"help_page", std::to_string(helpPage)},
                {"map_corner", yes(mapOn)}, {"hud", yes(hud)}, {"mouse_held", yes(mouseHeld)},
                {"walk_active", yes(walk.active())}, {"walk_next", std::to_string(walk.active() ? static_cast<int>(walk.next()) : -1)},
                {"walk_count", std::to_string(walk.count())}, {"place_sel", std::to_string(placeSel)},
                {"nearest_place", std::to_string(nearest)}, {"nearest_place_m", f(nearestM)},
                {"status", note}, {"status_visible", yes(noteLeft > 0)},
                {"settings_undo", yes(undoLeft > 0)}, {"start_undo", yes(startUndoLeft > 0)},
                {"walk_speed", f(walkSpeed)}, {"fly_speed", f(flySpeed)}, {"bike_speed", f(bikeSpeed)},
                {"view_radius", f(stream.viewRadius())}, {"fov", f(fov)}, {"sensitivity", f(sensitivity)},
                {"invert_look", yes(invertLook)}, {"reduce_motion", yes(reduceMotion)}, {"pad", scriptPadName},
                {"query", panels.query()}, {"bookmark_count", std::to_string(panels.bookmarks().items().size())}, {"bookmarks", kept},
                {"undo_row", yes(panels.bookmarks().canUndo())}, {"panel_row", std::to_string(panels.selected())},
                {"street_here", manifest.streets.named(onStreet) ? manifest.streets.names[static_cast<size_t>(onStreet)] : std::string()}};
    };
    auto dumpJson = [&]() {
        std::string out = "{";
        for (const auto& [k, v] : stateFields()) {
            double n;
            std::string value = v;
            if (!(otw::asNumber(v, n) || v == "true" || v == "false")) {
                value = "\"";
                for (char c : v) {
                    if (c == '"' || c == '\\') value += '\\', value += c;
                    else if (c == '\n') value += "\\n";
                    else value += c;
                }
                value += '"';
            }
            out += (out.size() > 1 ? ",\"" : "\"") + k + "\":" + value;
        }
        std::puts((out + "}").c_str());
    };
    auto make = [](int32_t type, int32_t scancode = 0, int32_t button = 0) {
        StrataEvent ev{};
        ev.type = type, ev.scancode = scancode, ev.button = button;
        return ev;
    };
    auto push = [&](const StrataEvent& ev) { check(strata_push_event(engine, &ev), "scripted input"); };
    auto pushKey = [&](const std::string& names, bool down, bool up) {  // "shift+m": every key down, then up in reverse
        std::vector<int> codes;
        for (size_t from = 0, plus = 0; plus != std::string::npos; from = plus + 1) {
            plus = names.find('+', from);
            codes.push_back(otw::scancodeForName(names.substr(from, plus == std::string::npos ? plus : plus - from)));
        }
        for (size_t i = 0; down && i < codes.size(); ++i) push(make(STRATA_EVENT_KEY_DOWN, codes[i]));
        for (size_t i = codes.size(); up && i-- > 0;) push(make(STRATA_EVENT_KEY_UP, codes[i]));
    };
    float lastMouseX = 0, lastMouseY = 0;  // where a script's mouse is, so a `move` can report its distance
    bool haveMouse = false;
    auto runStep = [&](const otw::ScriptStep& st) {
        const std::string& v = st.verb;
        if (v == "key" || v == "down" || v == "up") {
            pushKey(st.args[0], v != "up", v != "down");
        } else if (v == "click" || v == "move") {
            float x = 0, y = 0;
            int button = 1;
            if (v == "click" && st.args[0] == "place") {
                const size_t i = static_cast<size_t>(std::atoi(st.args[1].c_str()));
                const otw::MapLayout& l = mapLayout(true).layout;
                if (i < 1 || i > manifest.places.size()) std::fprintf(stderr, "script line %d: no place %zu\n", st.line, i), ++failures;
                else x = l.x(manifest.places[i - 1].east), y = l.y(manifest.places[i - 1].north);
            } else if (v == "click" && st.args[0] == "map") {
                const otw::MapLayout& l = mapLayout(true).layout;
                x = l.left + static_cast<float>(std::atof(st.args[1].c_str())) * l.width;
                y = l.top + static_cast<float>(std::atof(st.args[2].c_str())) * l.height;
            } else {
                x = static_cast<float>(std::atof(st.args[0].c_str()));
                y = static_cast<float>(std::atof(st.args[1].c_str()));
                if (st.args.size() > 2) button = std::atoi(st.args[2].c_str());
            }
            x /= mouseScale, y /= mouseScale;  // events carry window points, the screen is in pixels
            StrataEvent motion = make(STRATA_EVENT_MOUSE_MOTION);
            motion.x = x, motion.y = y;
            if (v == "move" && haveMouse) motion.dx = x - lastMouseX, motion.dy = y - lastMouseY;  // a real mouse reports how far it moved
            haveMouse = true, lastMouseX = x, lastMouseY = y;
            push(motion);
            if (v == "click") {
                StrataEvent down = make(STRATA_EVENT_MOUSE_BUTTON_DOWN, 0, button);
                down.x = x, down.y = y;
                push(down);
                StrataEvent up = down;
                up.type = STRATA_EVENT_MOUSE_BUTTON_UP;
                push(up);
            }
        } else if (v == "type") {  // typed text, as the keyboard sends it after the key presses
            std::string text;
            for (const std::string& word : st.args) text += (text.empty() ? "" : " ") + word;
            StrataEvent typed = make(STRATA_EVENT_TEXT_INPUT);
            std::snprintf(typed.text, sizeof typed.text, "%s", text.c_str());
            push(typed);
        } else if (v == "wheel") {
            StrataEvent wheel = make(STRATA_EVENT_MOUSE_WHEEL);
            wheel.y = static_cast<float>(std::atof(st.args[0].c_str()));
            push(wheel);
        } else if (v == "pad") {
            const std::string& what = st.args[0];
            if (what == "axis") {
                *otw::padAxisForName(scriptPad, otw::lower(st.args[1])) = static_cast<float>(std::atof(st.args[2].c_str()));
            } else if (what == "connect" || what == "disconnect") {
                std::string name;
                for (size_t i = 1; i < st.args.size(); ++i) name += (name.empty() ? "" : " ") + st.args[i];
                scriptPadName = what == "connect" ? (name.empty() ? "gamepad" : name) : "";
                scriptPadNote = what == "connect" ? "Controller connected: " + scriptPadName : "Controller disconnected";
                if (what == "disconnect") scriptPad = {};
            } else {
                const uint32_t bit = otw::padButtonForName(otw::lower(st.args[1]));
                if (what == "up") scriptPad.buttons &= ~bit;
                else scriptPad.buttons |= bit;
                if (what == "button") scriptTapped |= bit;  // let go after the frame has seen it
            }
        } else if (v == "quit") {
            push(make(STRATA_EVENT_QUIT));
        } else if (v == "dump") {
            dumpJson();
        } else if (v == "expect") {  // the events before it are all handled by now: this is called only with the queue empty
            std::string got, why;
            bool known = false;
            for (const auto& [k, value] : stateFields())
                if (k == st.args[0]) got = value, known = true;
            if (!known) why = "no such field";
            const std::vector<std::string> want(st.args.begin() + 1, st.args.end());
            if (known && otw::expectHolds(got, want, &why)) return;
            std::string wanted;
            for (const std::string& x : want) wanted += (wanted.empty() ? "" : " ") + x;
            std::fprintf(stderr, "script line %d, frame %ld: expected %s %s, got \"%s\" (%s)\n", st.line, frame, st.args[0].c_str(), wanted.c_str(), got.c_str(), why.c_str());
            ++failures;
        }
    };
    // The next event: the engine's own, then (in a script) the steps that are due, each after everything before it was handled.
    auto nextEvent = [&](StrataEvent& ev) -> bool {
        for (;;) {
            if (strata_poll_event(engine, &ev)) return true;
            if (!scripted || nextStep >= steps.size() || steps[nextStep].frame > frame) return false;
            runStep(steps[nextStep++]);
        }
    };
    while (running) {
        StrataEvent e;
        while (nextEvent(e)) {
            switch (e.type) {
            case STRATA_EVENT_QUIT: running = false; break;
            case STRATA_EVENT_RESIZED:
                strata_get_drawable_size(engine, &w, &h);
                ui = otw::uiMetrics(otw::uiScaleFor(uiSetting, w, h));
                panels.setScale(ui.scale);
                break;
            case STRATA_EVENT_KEY_DOWN:
                if (e.scancode >= 0 && e.scancode < 256) held[e.scancode] = true;
                if (bigMap) {
                    const int numbered = otw::placeForKey(e.scancode, manifest.places.size());
                    if (!e.repeat && (e.scancode == kEscape || e.scancode == kM)) closeBigMap();
                    else if (!e.repeat && numbered >= 0 && goToPlace(static_cast<size_t>(numbered))) closeBigMap();  // the numbers on the map
                    break;
                }
                if (panels.open() != otw::PanelKind::None) {
                    spotAction(panels.key(e.scancode, e.repeat));
                    break;
                }
                if (placesOpen) {
                    const size_t count = manifest.places.size();
                    const int numbered = otw::placeForKey(e.scancode, count);
                    if (e.scancode == kDown && count > 0) placeSel = (placeSel + 1) % count;
                    else if (e.scancode == kUp && count > 0) placeSel = (placeSel + count - 1) % count;
                    else if (e.repeat) break;
                    else if (e.scancode == kEscape || e.scancode == kG) closePlaces();
                    else if (e.scancode == kT && !held[225] && !held[229]) {
                        closePlaces();
                        startOrSkipWalk();  // as T does outside, which the panel's second row offers
                    }
                    else if (numbered >= 0 || ((e.scancode == kEnter || e.scancode == kSpace) && placeSel < count)) {
                        if (goToPlace(numbered >= 0 ? static_cast<size_t>(numbered) : placeSel)) closePlaces();
                    }
                    break;
                }
                if (e.scancode == kPageUp) changeSpeed(1);
                else if (e.scancode == kPageDown) changeSpeed(-1);
                else if (e.scancode == kComma || e.scancode == kPeriod) {
                    const float before = sensitivity;
                    sensitivity = otw::stepSpeed(sensitivity, e.scancode == kPeriod ? 1 : -1, otw::kMinSensitivity, otw::kMaxSensitivity);
                    char text[40];
                    std::snprintf(text, sizeof text, "Mouse sensitivity %.2f", static_cast<double>(sensitivity));
                    if (sensitivity == before) say(e.scancode == kPeriod ? "That is the most sensitive" : "That is the least sensitive");
                    else say(text);
                } else if (e.scancode == k9 || e.scancode == k0) {
                    const float before = fov;
                    fov = otw::stepFov(fov, e.scancode == k0 ? 1 : -1);
                    if (fov == before) say(e.scancode == k0 ? "That is the widest view" : "That is the narrowest view");
                    else say("Field of view " + std::to_string(static_cast<int>(fov)));
                } else if (e.scancode == kMinus) changeView(-1);
                else if (e.scancode == kEquals) changeView(1);
                if (e.repeat) break;
                if (helpAtStart && (e.scancode == kW || e.scancode == kA || e.scancode == kS || e.scancode == kD || e.scancode == kF)) {
                    helpOpen = helpAtStart = false;  // it has done its job, and H brings it back
                }
                if (e.scancode == kEscape) {
                    if (helpOpen) helpOpen = helpAtStart = false;  // close what is on top first
                    else if (mouseHeld) holdMouse(false);
                    else running = false;
                } else if (e.scancode == kC) {
                    if (held[225] || held[229]) seasonChoice = otw::stepChoice(seasonChoice, 1, otw::kSeasonChoices);
                    else weatherChoice = otw::stepChoice(weatherChoice, 1, otw::kWeatherChoices);
                    setWeather();
                    say(otw::weatherText(weatherChoice, seasonChoice, conditions));
                } else if (e.scancode == kX) {
                    holidayChoice = otw::stepChoice(holidayChoice, 1, otw::kHolidayChoices);
                    setHoliday();
                    say(otw::holidayText(holidayChoice, stream.holiday().on));
                } else if (e.scancode == kF) {
                    toggleFlight();
                } else if (e.scancode == kB) {
                    if (flying) toggleFlight();
                    if (bike.riding) {
                        bike.dismount();
                        say("Off the bike");
                    } else {
                        bike.mount(walker);
                        say("On the bike: W pedals, S brakes, A and D steer");
                    }
                } else if (e.scancode == kV) {
                    if (!buses.available()) {
                        say("There is no bus timetable here: tools/build_transit.py makes one");
                    } else {
                        buses.setOn(!buses.on());
                        if (buses.on() && buses.tripsToday() == 0) say("Buses on, but the timetable has no service today: it has run out");
                        else say(buses.on() ? "Buses on: V hides them" : "Buses hidden: V brings them back");
                    }
                } else if (e.scancode == kT) {
                    if (held[225] || held[229]) {
                        if (walk.active()) {
                            walk.stop();
                            say("Guided walk stopped");
                        } else {
                            say("No guided walk: T starts one");
                        }
                    } else {
                        startOrSkipWalk();
                    }
                } else if (otw::timePresetForKey(e.scancode) >= 0) {
                    const int preset = otw::timePresetForKey(e.scancode);
                    light.time_of_day = otw::kTimePresets[preset].time;
                    say(otw::timePresetText(preset));
                } else if (e.scancode == kG) {
                    openPlaces();
                } else if (e.scancode == kSlash) {
                    openSpotPanel(true);
                } else if (e.scancode == kK) {
                    openSpotPanel(false);
                } else if (e.scancode == kM) {
                    if (held[225] || held[229]) {
                        openBigMap();
                    } else {
                        mapOn = !mapOn;
                        say(mapOn ? "Map on: M hides it, Shift+M opens it large" : "Map hidden: M brings it back");
                    }
                } else if (e.scancode == kH) {
                    // The keys, then the map's page, then closed.
                    if (helpOpen && helpPage == 0) helpPage = 1;
                    else if (helpOpen) helpOpen = false;
                    else helpOpen = true, helpPage = 0;
                    helpAtStart = false;
                } else if (e.scancode == kTab) {
                    hud = !hud;
                    if (!hud) say("Panel hidden: Tab brings it back");
                } else if (e.scancode == kI) {
                    invertLook = !invertLook;
                    say(invertLook ? "Mouse look inverted" : "Mouse look normal");
                } else if (e.scancode == kBackspace) {
                    const bool undoing = undoLeft > 0;
                    const otw::Settings use = undoing ? beforeReset : otw::Settings{};
                    if (!undoing) beforeReset = current();
                    undoLeft = undoing ? 0 : 3;
                    // Not reduceMotion: a comfort need, with no key to turn it back on, is not a preference to lose to a stray key.
                    flySpeed = use.flySpeed;
                    walkSpeed = use.walkSpeed;
                    bikeSpeed = use.bikeSpeed;
                    sensitivity = use.sensitivity;
                    fov = use.fov;
                    invertLook = use.invertLook;
                    hud = use.panel;
                    mapOn = use.map;
                    stream.setLoadRadius(use.viewRadius);
                    say(undoing ? "Your settings are back" : "Settings back to the defaults: Backspace again to undo");
                } else if (e.scancode == kR && startUndoLeft > 0) {
                    startUndoLeft = 0;
                    bike.dismount();
                    walker.x = beforeStart.x;
                    walker.z = beforeStart.z;
                    walker.yawDeg = beforeStart.yaw;
                    walker.pitchDeg = beforeStart.pitch;
                    walker.eyeY = beforeStart.eyeY;
                    walker.hop = walker.hopSpeed = 0;
                    blockingReads = true;
                    stream.update(walker.x, walker.z, 1000, 0);  // the start may be far from here
                    blockingReads = a.syncTiles;
                    flying = beforeStart.flying;
                    if (beforeStart.riding) bike.mount(walker);
                    say("Back where you were");
                } else if (e.scancode == kR) {
                    beforeStart = {walker.x, walker.z, walker.yawDeg, walker.pitchDeg, walker.eyeY, flying, bike.riding};
                    startUndoLeft = 3;
                    goTo(resetEast, resetNorth, homeYaw, homePitch);
                    say("Back at the start: R again to go back");
                } else if (e.scancode == kP) {
                    char name[64];
                    do std::snprintf(name, sizeof name, "old-town-walk-%03d.png", shots++);  // never over an earlier run's
                    while (std::filesystem::exists(name));
                    if (check(strata_save_screenshot_png(engine, name), "screenshot")) say(std::string("Saved ") + name);
                }
                break;
            case STRATA_EVENT_TEXT_INPUT:
                panels.text(e.text);
                break;
            case STRATA_EVENT_KEY_UP:
                if (e.scancode >= 0 && e.scancode < 256) held[e.scancode] = false;
                break;
            case STRATA_EVENT_MOUSE_BUTTON_DOWN:
                if (panels.open() != otw::PanelKind::None) {
                    if (e.button == 1) spotAction(panels.click(e.x * mouseScale, e.y * mouseScale, static_cast<float>(w), static_cast<float>(h)));
                } else if (placesOpen) {
                    const int row = e.button == 1 ? otw::placeRowAt(otw::placesPanel(static_cast<float>(w), static_cast<float>(h), manifest.places, ui.scale),
                                                                     e.x * mouseScale, e.y * mouseScale) : -1;
                    if (row >= 0 && goToPlace(static_cast<size_t>(row))) closePlaces();
                } else if (bigMap) {
                    if (e.button != 1) break;
                    const otw::MapLayout& l = mapLayout(true).layout;
                    const float px = e.x * mouseScale, py = e.y * mouseScale;
                    const int place = landmarkAt(px, py);
                    const double east = place >= 0 ? manifest.places[static_cast<size_t>(place)].east : l.east(px);
                    const double north = place >= 0 ? manifest.places[static_cast<size_t>(place)].north : l.northing(py);
                    if (l.contains(px, py) || place >= 0) {
                        if (goTo(east, north, walker.yawDeg, walker.pitchDeg)) closeBigMap();
                        else say("That is off the map");
                    } else {
                        say("That is off the map");
                    }
                } else if (!mouseHeld && mapOn && !helpOpen && mapLayout(false).layout.contains(e.x * mouseScale, e.y * mouseScale)) {
                    openBigMap();  // a click on the corner map opens it large
                } else if (!mouseHeld) {
                    holdMouse(true);
                }
                break;
            case STRATA_EVENT_MOUSE_WHEEL:
                if (e.y != 0) changeSpeed(e.y > 0 ? 1 : -1);
                break;
            case STRATA_EVENT_MOUSE_MOTION:
                if (!mouseHeld) {
                    mouseX = e.x * mouseScale;
                    mouseY = e.y * mouseScale;
                    if (panels.open() != otw::PanelKind::None) panels.hover(mouseX, mouseY, static_cast<float>(w), static_cast<float>(h));
                    if (placesOpen) {
                        const int row = otw::placeRowAt(otw::placesPanel(static_cast<float>(w), static_cast<float>(h), manifest.places, ui.scale), mouseX, mouseY);
                        if (row >= 0) placeSel = static_cast<size_t>(row);
                    }
                }
                if (mouseHeld && !bigMap && !placesOpen && panels.open() == otw::PanelKind::None) walker.look(e.dx * sensitivity * zoom, (invertLook ? e.dy : -e.dy) * sensitivity * zoom);
                break;
            default: break;
            }
        }
        const auto now = Clock::now();
        const float elapsed = scripted ? 1.0f / 60.0f : std::chrono::duration<float>(now - last).count(), dt = otw::frameStep(elapsed);
        last = now;
        frameDt = dt;
        if (elapsed > 0) fps += (1.0f / elapsed - fps) * std::min(1.0f, elapsed * 2);  // about half a second of smoothing
        noteLeft -= dt;
        undoLeft -= dt;
        startUndoLeft -= dt;
        // The controller: read now, and every button press becomes the key that does the job (gamepad.h), handled with the next
        // frame's events. Sticks and held buttons are read below, where the keys' movement is.
        std::string padNote;
        otw::PadState padNow;
        if (scripted) {
            padNow = scriptPad;
            padNote = scriptPadNote;
            scriptPadNote.clear();
            scriptPad.buttons &= ~scriptTapped;
            scriptTapped = 0;
        } else if (padDevice) {
            padNow = padDevice->read(padNote);
        }
        if (!padNote.empty()) say(padNote);
        const otw::PadScreen padScreen = bigMap ? otw::PadScreen::BigMap
                                         : placesOpen ? otw::PadScreen::Places
                                         : panels.open() == otw::PanelKind::Streets ? otw::PadScreen::Streets
                                         : panels.open() == otw::PanelKind::Bookmarks ? otw::PadScreen::Bookmarks
                                         : helpOpen ? otw::PadScreen::PlayHelp : otw::PadScreen::Play;
        const bool padPlaying = padScreen == otw::PadScreen::Play || padScreen == otw::PadScreen::PlayHelp;
        const uint32_t padFresh = padEdges.pressed(padPlaying ? padNow.buttons : otw::menuButtons(padNow), dt);
        for (int bit = 0; bit < 14; ++bit) {
            otw::PadKey key;
            if (!(padFresh & (1u << bit)) || !otw::padKeyFor(padScreen, static_cast<otw::PadButton>(1u << bit), key)) continue;
            if (key.shift) push(make(STRATA_EVENT_KEY_DOWN, otw::kPkShift));
            push(make(STRATA_EVENT_KEY_DOWN, key.scancode));
            push(make(STRATA_EVENT_KEY_UP, key.scancode));
            if (key.shift) push(make(STRATA_EVENT_KEY_UP, otw::kPkShift));
        }
        if ((padFresh & otw::kPadA) && !padPlaying) padJumpHeldOver = true;
        if (!(padNow.buttons & otw::kPadA)) padJumpHeldOver = false;
        zoom += ((held[kZ] ? 0.3f : 1.0f) - zoom) * std::min(1.0f, dt * 12);
        const bool still = bigMap || placesOpen || panels.open() != otw::PanelKind::None;  // nothing moves behind the large map
        otw::PadFrame pad;  // the sticks and held buttons: only while playing, like the keys' movement
        if (!still) pad = otw::padFrame(padNow, sensitivity, invertLook);
        if (padJumpHeldOver) pad.jump = false;
        if (helpAtStart && (pad.ahead != 0 || pad.right != 0)) helpOpen = helpAtStart = false;  // the first help closes on moving, as WASD does
        walker.look(still ? 0.0f : ((held[kRight] ? 1.0f : 0.0f) - (held[kLeft] ? 1.0f : 0.0f)) * 90.0f * dt + pad.yawRate * dt,
                    still ? 0.0f : ((held[kUp] ? 1.0f : 0.0f) - (held[kDown] ? 1.0f : 0.0f)) * 60.0f * dt + pad.pitchRate * dt);
        if (!still && !flying && !bike.riding && (held[kSpace] || pad.jump)) walker.jump();
        const float ahead = still ? 0.0f : std::clamp((held[kW] ? 1.0f : 0.0f) - (held[kS] ? 1.0f : 0.0f) + pad.ahead, -1.0f, 1.0f);
        const float right = still ? 0.0f : std::clamp((held[kD] ? 1.0f : 0.0f) - (held[kA] ? 1.0f : 0.0f) + pad.right, -1.0f, 1.0f);
        const float rise = still ? 0.0f : (held[kE] || held[kSpace] || pad.jump || pad.climb ? 1.0f : 0.0f) - (held[kQ] || held[kLeftCtrl] || pad.descend ? 1.0f : 0.0f);
        const bool shift = held[225] || held[229] || pad.run;
        hurrying = shift && (ahead != 0 || right != 0 || (flying && rise != 0));
        stepWalker(ahead, right, shift, dt, rise);
        if (noteLeft <= 0 && flying && rise > 0 && walker.eyeY - stream.groundAt(walker.x, walker.z) >= otw::kFlyCeiling - 0.5f) {
            say("Highest you can fly: " + std::to_string(static_cast<int>(otw::kFlyCeiling)) + " m above the ground");
        }
        // Say why a move stopped. Looks further than a frame's travel, or fast flight stops short of the edge and never sees it.
        float wayX, wayZ;
        otw::travelDirection(walker, bike, ahead, right, wayX, wayZ);
        if (noteLeft <= 0 && (wayX != 0 || wayZ != 0)) {
            const float reach = std::max(10.0f, (flying ? flySpeed : bike.riding ? bikeSpeed : walkSpeed) * 4 * dt * 2);
            if (!stream.overTile(walker.x + wayX * reach, walker.z + wayZ * reach)) say("The map ends here");
        }
        if (held[kLeftBracket]) light.time_of_day -= dt * 0.05f;
        if (held[kRightBracket]) light.time_of_day += dt * 0.05f;
        light.time_of_day -= std::floor(light.time_of_day);
        night.tick(dt);
        // A scripted run checks what the loop does, not how it looks (the shadows alone take a second a frame in software).
        if (scripted) {
            if (!stream.update(walker.x, walker.z, 1, 0)) running = false;  // untimed, like a headless walk
            updateViews();
        } else if (!stream.update(walker.x, walker.z, 1) || !draw() || !check(strata_present(engine), "present")) {
            running = false;
        }
        ++frame;
        if (scripted && nextStep >= steps.size()) running = false;
    }
    if (scripted) {  // a run leaves the settings file as it was, so a test can start from the same one again
        dumpJson();
        strata_destroy(engine);
        if (failures) std::fprintf(stderr, "old-town-walk: %d scripted check%s failed\n", failures, failures == 1 ? "" : "s");
        return failures || !ok ? 1 : 0;
    }
    saveSettings(current(), a.settings);
    strata_destroy(engine);
    return 0;
}
