// What the player can change while playing. Pure: tested without a GPU.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

#include "bookmarks.h"
#include "otw.h"
#include "streetkit/app/view_settings.h"

namespace otw {

constexpr float kMinBikeSpeed = 3.0f, kMaxBikeSpeed = 40.0f;
constexpr float kSpotLimit = 20000;  // metres from the start: far past any map, so a bad number is not a place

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
    "C          next weather\n"
    "Shift+C    next season\n"
    "X          Christmas lights\n"
    "1 2 3 4    dawn noon dusk night\n"
    "V          buses on / off\n"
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

// What is kept from one run to the next: the view settings every streetkit game has, and the bike, the map, the last
// spot and the bookmarks.
struct Settings : ViewSettings {
    float bikeSpeed = 12.0f;
    bool reduceMotion = false;  // keeps the view level on the bike
    bool map = true;  // the map in the corner
    int holiday = 0;  // a HolidayChoice (holiday_lights.h): 0 goes by the date
    Spot spot = {};
    std::vector<Bookmark> bookmarks = {};  // saved spots, a line each after the numbers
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
    readSettingValues(numbers, [&](const std::string& name, float value) {
        if (applyViewSetting(s, name, value)) return;
        if (name == "bike_speed") s.bikeSpeed = std::clamp(value, kMinBikeSpeed, kMaxBikeSpeed);
        else if (name == "reduce_motion") s.reduceMotion = value != 0;
        else if (name == "map") s.map = value != 0;
        else if (name == "holiday_lights") s.holiday = std::clamp(static_cast<int>(value), 0, kHolidayChoices - 1);
        else if (name == "spot_saved") s.spot.saved = value != 0;
        else if (name == "spot_east") s.spot.east = std::clamp(value, -kSpotLimit, kSpotLimit);
        else if (name == "spot_north") s.spot.north = std::clamp(value, -kSpotLimit, kSpotLimit);
        else if (name == "spot_yaw") s.spot.yaw = std::clamp(value, 0.0f, 360.0f);
        else if (name == "spot_pitch") s.spot.pitch = std::clamp(value, -85.0f, 85.0f);
        else if (name == "spot_height") s.spot.height = std::clamp(value, 0.0f, 2000.0f);
        else if (name == "spot_flying") s.spot.flying = value != 0;
        else if (name == "spot_riding") s.spot.riding = value != 0;
    });
    return s;
}

inline std::string formatSettings(const Settings& s) {
    char text[300];
    std::snprintf(text, sizeof text, "bike_speed %.2f\nreduce_motion %d\nmap %d\n"
                  "spot_saved %d\nspot_east %.2f\nspot_north %.2f\nspot_yaw %.1f\nspot_pitch %.1f\nspot_height %.1f\nspot_flying %d\nspot_riding %d\n",
                  static_cast<double>(s.bikeSpeed), s.reduceMotion ? 1 : 0, s.map ? 1 : 0,
                  s.spot.saved ? 1 : 0, static_cast<double>(s.spot.east), static_cast<double>(s.spot.north), static_cast<double>(s.spot.yaw),
                  static_cast<double>(s.spot.pitch), static_cast<double>(s.spot.height), s.spot.flying ? 1 : 0, s.spot.riding ? 1 : 0);
    std::string out = formatViewSettings(s) + text + "holiday_lights " + std::to_string(s.holiday) + "\n";
    for (const Bookmark& b : s.bookmarks) out += formatBookmark(b);
    return out;
}

// Keys 1 to 4 set the time of day to one of these (a fraction of the day: 0 midnight, 0.5 noon).
struct TimePreset {
    const char* name;
    float time;
};
constexpr TimePreset kTimePresets[4] = {{"Dawn", 0.27f}, {"Noon", 0.5f}, {"Dusk", 0.74f}, {"Night", 0.92f}};

// The preset a key means, or -1. The keys are USB HID scancodes, where 1 to 4 are 30 to 33.
inline int timePresetForKey(int scancode) { return scancode >= 30 && scancode <= 33 ? scancode - 30 : -1; }

// What the message says after X: the choice, and for Auto what the date makes of it.
inline std::string holidayText(int choice, bool on) {
    std::string text = std::string("Christmas lights: ") + holidayName(static_cast<HolidayChoice>(choice));
    if (choice == 0) text += on ? ", up for the season" : ", put away until 25 November";
    return text;
}

// "Dusk, 17:46": what the message says after a preset.
inline std::string timePresetText(int preset) {
    const TimePreset& p = kTimePresets[std::clamp(preset, 0, 3)];
    const int minutes = static_cast<int>(p.time * 1440.0f + 0.5f) % 1440;
    char text[40];
    std::snprintf(text, sizeof text, "%s, %02d:%02d", p.name, minutes / 60, minutes % 60);
    return text;
}

// What the message says after C: the weather and the season chosen, and for Auto what the date makes of each.
inline std::string weatherText(int weather, int season, const Conditions& c) {
    std::string text = std::string("Weather: ") + weatherName(static_cast<WeatherChoice>(weather));
    if (weather == 0) text += std::string(", ") + skyName(c.sky) + " today";
    text += std::string(". Season: ") + seasonName(static_cast<SeasonChoice>(season)) + (season == 0 ? " by the date" : "");
    return text;
}

struct HudState {
    bool flying;
    float speed, viewRadius, height, yawDeg, fps;
    int tiles, loading;
    float dayFraction;  // 0 midnight, 0.5 noon
    std::string street = {};  // empty away from any named road
    bool riding = false;
    bool running = false;
    std::string bus = {};      // the nearest bus, "MAX  42 m"; empty when none is close
    std::string busNext = {};  // and the stop it is at or heading to, when the timetable names it
};

// The status panel: what mode you are in and what your settings are, one line each.
inline std::string hudText(const HudState& s) {
    char more[24] = "";
    if (s.loading > 0) std::snprintf(more, sizeof more, " +%d loading", s.loading);
    const int minutes = static_cast<int>(s.dayFraction * 1440.0f) % 1440;
    const std::string bus = s.bus.empty() ? "" : "bus     " + s.bus + "\n" + (s.busNext.empty() ? "" : "next    " + s.busNext + "\n");
    char text[360];
    std::snprintf(text, sizeof text, "%s  %.*f m/s\nstreet  %s\n%sheight  %.0f m\nview    %.0f m\nfacing  %s\nclock   %02d:%02d\ntiles   %d%s\n%.0f fps  H help",
                  s.riding ? "riding" : s.flying ? "flying" : s.running ? "running" : "on foot", s.speed < 10 ? 1 : 0, static_cast<double>(s.speed), s.street.empty() ? "-" : s.street.c_str(), bus.c_str(), static_cast<double>(s.height),
                  static_cast<double>(s.viewRadius), compass(s.yawDeg), minutes / 60, minutes % 60, s.tiles, more, static_cast<double>(s.fps));
    return text;
}

}  // namespace otw
