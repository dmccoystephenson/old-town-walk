// The buses of Old Town Walk: Transfort's timetable (a transit file beside the tiles, see tools/build_transit.py) drawn as
// buses on the game's clock. The time of day is the game's (the sun and the panel's clock), the date is today's in Colorado.
// Pure but for the engine upload: tested without a GPU.
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <optional>
#include <string>

#include "otw.h"
#include "streetkit/app/mountain_time.h"
#include "streetkit/app/transit_view.h"

namespace otw {

constexpr const char* kTransitFile = "old-town.transit";
constexpr float kBusHudReach = 80;  // metres: a bus this near is named in the status panel

// A stop name as the status panel shows it: the feed writes some in capitals, which shout in a panel, so a name with no
// lowercase letter is put in title case; one longer than `most` characters is cut with `ellipsis`.
inline std::string stopLabel(const std::string& name, size_t most = 20, const char* ellipsis = "\xE2\x80\xA6") {
    std::string out;
    const bool shouting = std::none_of(name.begin(), name.end(), [](unsigned char c) { return std::islower(c); });
    bool wordStart = true;
    size_t chars = 0;
    for (char c : name) {
        const bool continuation = (static_cast<unsigned char>(c) & 0xC0) == 0x80;  // inside a UTF-8 character
        if (!continuation && chars == most) return out + ellipsis;
        chars += !continuation;
        out += shouting && !continuation ? static_cast<char>(wordStart ? std::toupper(static_cast<unsigned char>(c)) : std::tolower(static_cast<unsigned char>(c))) : c;
        wordStart = !std::isalnum(static_cast<unsigned char>(c)) && c != '\'';
    }
    return out;
}

class Buses {
public:
    // Reads the transit file in the tiles folder, or `path` if given. False when there is none (the game goes on without
    // buses: the file is built from a feed that is not in the repository) or it cannot be read; `why` says which.
    bool load(const std::string& tilesDir, const std::string& path = {}, std::string* why = nullptr) {
        const std::filesystem::path file = path.empty() ? std::filesystem::path(tilesDir) / kTransitFile : std::filesystem::path(path);
        std::error_code none;
        if (!std::filesystem::exists(file, none)) {
            if (why) *why = "no bus timetable at " + file.string();
            return false;
        }
        try {
            transit_.emplace(Transit::load(file.string()));
        } catch (const std::exception& e) {
            if (why) *why = file.string() + ": " + e.what();
            return false;
        }
        return true;
    }

    void use(Transit transit) { transit_.emplace(std::move(transit)); }
    bool available() const { return transit_.has_value(); }

    // Today's date in Colorado, unless one is given (yyyymmdd) so that a render comes out the same on any day.
    // Gives the engine its meshes back (or, after a lost context, drops ids that no longer exist).
    void release(StrataEngine* engine) { view_.clear(engine); }

    void setDate(int date) { date_ = date; }
    int date() const { return date_ ? date_ : mountainDate(static_cast<int64_t>(std::time(nullptr))); }

    bool on() const { return on_ && available(); }
    void setOn(bool on) { on_ = on; }

    // Looks at the buses for this moment: `dayFraction` is the game's time of day (0 midnight, 0.5 noon).
    // `night` is night.h's level: 0 by day, 1 in the dark, when the buses light up.
    void update(const Stream& stream, const Walker& walker, float dayFraction, float night) {
        if (!on()) return;  // upload() takes the buses of the last look out of the engine
        if (!date_ && dateAge_++ % kFramesPerDateLook == 0) today_ = date();  // the clock is read now and then, not each frame
        view_.update(*transit_, date_ ? date_ : today_, static_cast<double>(dayFraction) * 86400.0, stream, walker.x, walker.z, night);
    }

    // Puts the buses in the engine; false if Strata had no mesh for one.
    bool upload(StrataEngine* engine) {
        if (!transit_) return true;
        if (!on()) {
            view_.clear(engine);
            return true;
        }
        return view_.upload(engine, *transit_);
    }

    // For the status panel: the route of the bus within a short walk and how far it is, or nothing.
    std::string nearText() const {
        const BusPose* bus = on() ? view_.nearest(kBusHudReach) : nullptr;
        if (!bus) return {};
        char text[48];
        std::snprintf(text, sizeof text, "%.28s  %.0f m", transit_->routes()[static_cast<size_t>(bus->route)].name.c_str(), static_cast<double>(bus->distance));
        return text;
    }

    // The stop it is at or heading to, for the line under the route. Empty if the timetable has no name.
    std::string nextText() const {
        const BusPose* bus = on() ? view_.nearest(kBusHudReach) : nullptr;
        if (!bus || bus->stop < 0) return {};
#ifdef __EMSCRIPTEN__
        return stopLabel(transit_->stopName(bus->stop));  // the page's font has a real ellipsis
#else
        return stopLabel(transit_->stopName(bus->stop), 20, "...");  // the viewer's pixel font is ASCII
#endif
    }
    const std::vector<StrataPoint>& glow() const { return view_.glow(); }

    size_t shown() const { return on() ? view_.buses().size() : 0; }
    // How many trips the timetable has on this date: whether it has a bus at all, whenever it runs.
    size_t tripsToday() const { return transit_ ? transit_->tripsOn(date()) : 0; }

private:
    static constexpr int kFramesPerDateLook = 600;
    std::optional<Transit> transit_;
    TransitView view_;
    bool on_ = true;
    int date_ = 0, today_ = 0, dateAge_ = 0;
};

}  // namespace otw
