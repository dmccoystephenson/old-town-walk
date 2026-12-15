// What the player can change while playing. Pure: tested without a GPU.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

#include "bookmarks.h"
#include "ui_scale.h"

namespace otw {

constexpr float kMinFlySpeed = 5.0f, kMaxFlySpeed = 800.0f;    // metres a second
constexpr float kMinWalkSpeed = 0.7f, kMaxWalkSpeed = 14.0f;
constexpr float kMinBikeSpeed = 3.0f, kMaxBikeSpeed = 40.0f;
constexpr float kMinSensitivity = 0.03f, kMaxSensitivity = 0.6f;   // degrees a pixel of mouse movement
constexpr float kMinFov = 40.0f, kMaxFov = 110.0f, kFovStep = 5.0f;  // vertical, in degrees
constexpr float kSpotLimit = 20000;  // metres from the start: far past any map, so a bad number is not a place
constexpr float kSpeedNotch = 1.25f;                           // one wheel notch
constexpr float kMinViewRadius = 200.0f, kMaxViewRadius = 1500.0f, kViewRadiusStep = 100.0f;  // 1500 m fits the tile budget

// A notch multiplies, so it feels the same at a stroll as at full speed.
inline float stepSpeed(float speed, int notches, float lowest, float highest) {
    return std::clamp(speed * std::pow(kSpeedNotch, static_cast<float>(notches)), lowest, highest);
}

inline float stepViewRadius(float radius, int steps) {
    const float snapped = std::round(radius / kViewRadiusStep) + static_cast<float>(steps);
    return std::clamp(snapped * kViewRadiusStep, kMinViewRadius, kMaxViewRadius);
}

constexpr const char* kHelpText =
    "WASD       move\n"
    "mouse      look (arrows too)\n"
    "Shift      go faster\n"
    "wheel PgUp PgDn  slower / faster\n"
    "- =        shorter / longer view\n"
    ", .        mouse sensitivity\n"
    "9 0        field of view\n"
    "I          invert mouse\n"
    "Z          hold to zoom\n"
    "Space      jump\n"
    "F          fly / land\n"
    "B          get on / off the bike\n"
    "E Q        fly up / down\n"
    "[ ]        time of day\n"
    "R          to start (again: undo)\n"
    "P          screenshot\n"
    "Tab        status panel on / off\n"
    "Backspace  reset (again to undo)\n"
    "H          more keys, then hide\n"
    "Esc        hide help, free mouse";

// The second page of the help: the map and what goes with it. Same limits as the first (20 lines, 33 characters).
constexpr const char* kHelpMore =
    "M          map on / off\n"
    "Shift+M    big map: click to go\n"
    "G          list the landmarks\n"
    "/          find a street\n"
    "K          bookmarks\n"
    "1 2 3 4    dawn noon dusk night\n"
    "T          guided walk, then skip\n"
    "Shift+T    stop the guided walk\n"
    "Pad sticks  move / look\n"
    "Pad A B Y X  jump bike fly places\n"
    "Pad d-pad  speed / street / marks\n"
    "Pad Start Back  help / large map\n"
    "\n"
    "H          hide this help\n"
    "Esc        hide help, free mouse";

// Where the player was when the game closed, in metres east and north of the usual start (small numbers, so a
// float keeps them to the centimetre), for "continue where I left off".
struct Spot {
    bool saved = false;
    float east = 0, north = 0, yaw = 0, pitch = 0, height = 0;  // height: metres above the ground
    bool flying = false, riding = false;
};

// What is kept from one run to the next.
struct Settings {
    float flySpeed = 20, walkSpeed = 1.4f, viewRadius = 700, sensitivity = 0.15f, fov = 70;
    bool panel = true, invertLook = false;
    float bikeSpeed = 12.0f;
    bool reduceMotion = false;  // keeps the view level on the bike
    bool map = true;  // the map in the corner
    Spot spot = {};
    std::vector<Bookmark> bookmarks = {};  // saved spots, a line each after the numbers
    float uiScale = 0;  // text and panel size: 0 follows the window, else 0.75 to 2
};

// One "name value" a line. Anything unknown or unreadable keeps its default, and values are held to their ranges, so
// a hand-edited or older file cannot leave the viewer in a bad state.
inline Settings parseSettings(const std::string& text) {
    Settings s;
    // Bookmark lines carry a name with spaces, so they are read apart; the rest is "name value" pairs as ever.
    std::string numbers, line;
    {
        std::istringstream all(text);
        while (std::getline(all, line)) {
            Bookmark b;
            if (line.compare(0, 9, "bookmark ") == 0) {
                if (s.bookmarks.size() < kMaxBookmarks && parseBookmark(line.substr(9), b)) s.bookmarks.push_back(b);
            } else {
                numbers += line + "\n";
            }
        }
    }
    std::istringstream lines(numbers);
    std::string name;
    float value;
    while (lines >> name) {
        if (!(lines >> value)) {
            lines.clear();
            lines.ignore(1000, '\n');
            continue;
        }
        if (!std::isfinite(value)) continue;
        if (name == "fly_speed") s.flySpeed = std::clamp(value, kMinFlySpeed, kMaxFlySpeed);
        else if (name == "walk_speed") s.walkSpeed = std::clamp(value, kMinWalkSpeed, kMaxWalkSpeed);
        else if (name == "view_radius") s.viewRadius = std::clamp(value, kMinViewRadius, kMaxViewRadius);
        else if (name == "sensitivity") s.sensitivity = std::clamp(value, kMinSensitivity, kMaxSensitivity);
        else if (name == "fov") s.fov = std::clamp(value, kMinFov, kMaxFov);
        else if (name == "panel") s.panel = value != 0;
        else if (name == "invert_look") s.invertLook = value != 0;
        else if (name == "bike_speed") s.bikeSpeed = std::clamp(value, kMinBikeSpeed, kMaxBikeSpeed);
        else if (name == "reduce_motion") s.reduceMotion = value != 0;
        else if (name == "map") s.map = value != 0;
        else if (name == "ui_scale") s.uiScale = value <= 0 ? 0.0f : std::clamp(value, kMinUiScale, kMaxUiScale);
        else if (name == "spot_saved") s.spot.saved = value != 0;
        else if (name == "spot_east") s.spot.east = std::clamp(value, -kSpotLimit, kSpotLimit);
        else if (name == "spot_north") s.spot.north = std::clamp(value, -kSpotLimit, kSpotLimit);
        else if (name == "spot_yaw") s.spot.yaw = std::clamp(value, 0.0f, 360.0f);
        else if (name == "spot_pitch") s.spot.pitch = std::clamp(value, -85.0f, 85.0f);
        else if (name == "spot_height") s.spot.height = std::clamp(value, 0.0f, 2000.0f);
        else if (name == "spot_flying") s.spot.flying = value != 0;
        else if (name == "spot_riding") s.spot.riding = value != 0;
    }
    return s;
}

inline std::string formatSettings(const Settings& s) {
    char text[512];
    std::snprintf(text, sizeof text, "fly_speed %.2f\nwalk_speed %.2f\nview_radius %.0f\nsensitivity %.3f\nfov %.0f\npanel %d\ninvert_look %d\n\nbike_speed %.2f\nreduce_motion %d\nmap %d\nui_scale %.2f\n"
                  "spot_saved %d\nspot_east %.2f\nspot_north %.2f\nspot_yaw %.1f\nspot_pitch %.1f\nspot_height %.1f\nspot_flying %d\nspot_riding %d\n",
                  static_cast<double>(s.flySpeed), static_cast<double>(s.walkSpeed), static_cast<double>(s.viewRadius),
                  static_cast<double>(s.sensitivity), static_cast<double>(s.fov), s.panel ? 1 : 0, s.invertLook ? 1 : 0, static_cast<double>(s.bikeSpeed), s.reduceMotion ? 1 : 0, s.map ? 1 : 0, static_cast<double>(s.uiScale),
                  s.spot.saved ? 1 : 0, static_cast<double>(s.spot.east), static_cast<double>(s.spot.north), static_cast<double>(s.spot.yaw),
                  static_cast<double>(s.spot.pitch), static_cast<double>(s.spot.height), s.spot.flying ? 1 : 0, s.spot.riding ? 1 : 0);
    std::string out = text;
    for (const Bookmark& b : s.bookmarks) out += formatBookmark(b);
    return out;
}

// Seconds of movement a frame gets. Long enough to keep the speed honest at 4 frames a second, and short enough
// that a stall loading tiles cannot throw the player across the map.
inline float frameStep(float elapsed) { return std::min(elapsed, 0.25f); }

inline float stepFov(float fov, int steps) {
    return std::clamp(fov + static_cast<float>(steps) * kFovStep, kMinFov, kMaxFov);
}

// Keys 1 to 4 set the time of day to one of these (a fraction of the day: 0 midnight, 0.5 noon).
struct TimePreset {
    const char* name;
    float time;
};
constexpr TimePreset kTimePresets[4] = {{"Dawn", 0.27f}, {"Noon", 0.5f}, {"Dusk", 0.74f}, {"Night", 0.92f}};

// The preset a key means, or -1. The keys are USB HID scancodes, where 1 to 4 are 30 to 33.
inline int timePresetForKey(int scancode) { return scancode >= 30 && scancode <= 33 ? scancode - 30 : -1; }

// "Dusk, 17:46": what the message says after a preset.
inline std::string timePresetText(int preset) {
    const TimePreset& p = kTimePresets[std::clamp(preset, 0, 3)];
    const int minutes = static_cast<int>(p.time * 1440.0f + 0.5f) % 1440;
    char text[40];
    std::snprintf(text, sizeof text, "%s, %02d:%02d", p.name, minutes / 60, minutes % 60);
    return text;
}

// Yaw 0 faces north, 90 east.
inline const char* compass(float yawDeg) {
    static const char* const names[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    const float turns = yawDeg / 45.0f + 0.5f;
    return names[static_cast<int>(std::floor(turns)) & 7];
}

struct HudState {
    bool flying;
    float speed, viewRadius, height, yawDeg, fps;
    int tiles, loading;
    float dayFraction;  // 0 midnight, 0.5 noon
    std::string street = {};  // empty away from any named road
    bool riding = false;
    bool running = false;
};

// The status panel: what mode you are in and what your settings are, one line each.
inline std::string hudText(const HudState& s) {
    char more[24] = "";
    if (s.loading > 0) std::snprintf(more, sizeof more, " +%d loading", s.loading);
    const int minutes = static_cast<int>(s.dayFraction * 1440.0f) % 1440;
    char text[260];
    std::snprintf(text, sizeof text, "%s  %.*f m/s\nstreet  %s\nheight  %.0f m\nview    %.0f m\nfacing  %s\nclock   %02d:%02d\ntiles   %d%s\n%.0f fps  H help",
                  s.riding ? "riding" : s.flying ? "flying" : s.running ? "running" : "on foot", s.speed < 10 ? 1 : 0, static_cast<double>(s.speed), s.street.empty() ? "-" : s.street.c_str(), static_cast<double>(s.height),
                  static_cast<double>(s.viewRadius), compass(s.yawDeg), minutes / 60, minutes % 60, s.tiles, more, static_cast<double>(s.fps));
    return text;
}

}  // namespace otw
