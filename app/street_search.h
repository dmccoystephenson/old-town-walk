// Finding a street by typing part of its name, and where to stand on it. Pure: tested without a GPU.
//
// The names and roads are the manifest's, the same data the browser's street search reads (web/page.js), so the two
// find the same streets. Names only: there are no addresses in the data. Each typed word has to begin a word of the
// name, so "mountain" finds every Mountain Avenue and "college ave" the one street.
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <set>
#include <string>
#include <vector>

#include "otw.h"
#include "tile.h"

namespace otw {

constexpr size_t kStreetResults = 6, kMaxQuery = 40;

struct StreetHit {
    int id = 0;
    std::string name;
};

// A place to stand on a street, and the way the street runs there: yaw 0 faces north, 90 east.
struct StreetSpot {
    double east = 0, north = 0;
    float yaw = 0;
};

namespace street_detail {

inline std::vector<std::string> words(const std::string& text) {
    std::vector<std::string> out;
    std::string word;
    for (char c : text + " ") {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        } else if (!word.empty()) {
            out.push_back(word);
            word.clear();
        }
    }
    return out;
}

inline bool onTheMap(const Manifest& m, double east, double north) {
    return m.tileSize > 0 && m.has({static_cast<int>(std::floor(east / m.tileSize)), static_cast<int>(std::floor(north / m.tileSize))});
}

}  // namespace street_detail

// The streets whose name matches what was typed, in name order, at most `most`. Only streets with a road on the map
// count, so a name from outside the built area is not offered. An empty query matches nothing.
inline std::vector<StreetHit> findStreets(const Manifest& m, const std::string& query, size_t most = kStreetResults) {
    std::vector<StreetHit> out;
    const std::vector<std::string> typed = street_detail::words(query);
    if (typed.empty()) return out;
    std::set<int> there;
    for (const StreetRoad& road : m.streets.roads) {
        if (!m.streets.named(road.street) || there.count(road.street)) continue;
        for (size_t i = 0; i + 1 < road.en.size(); i += 2) {
            if (street_detail::onTheMap(m, road.en[i], road.en[i + 1])) {
                there.insert(road.street);
                break;
            }
        }
    }
    for (int id : there) {
        const std::string& name = m.streets.names[static_cast<size_t>(id)];
        if (name.empty()) continue;
        const std::vector<std::string> parts = street_detail::words(name);
        const bool all = std::all_of(typed.begin(), typed.end(), [&](const std::string& t) {
            return std::any_of(parts.begin(), parts.end(), [&](const std::string& p) { return p.compare(0, t.size(), t) == 0; });
        });
        if (all) out.push_back({id, name});
    }
    std::sort(out.begin(), out.end(), [](const StreetHit& a, const StreetHit& b) { return a.name != b.name ? a.name < b.name : a.id < b.id; });
    if (out.size() > most) out.resize(most);
    return out;
}

// The point on the street nearest (east, north), facing along it. False when none of the street is on the map.
inline bool streetSpotNear(const Manifest& m, int id, double east, double north, StreetSpot& out) {
    bool found = false;
    double best = 0;
    for (const StreetRoad& road : m.streets.roads) {
        if (road.street != id) continue;
        const std::vector<double>& en = road.en;
        for (size_t i = 0; i + 1 < en.size(); i += 2) {
            if (!street_detail::onTheMap(m, en[i], en[i + 1])) continue;
            const double d = std::hypot(en[i] - east, en[i + 1] - north);
            if (found && d >= best) continue;
            const bool hasNext = i + 3 < en.size();  // the next point, or the last point's neighbour
            if (!hasNext && i < 2) continue;         // one point: no direction
            const double dx = hasNext ? en[i + 2] - en[i] : en[i] - en[i - 2], dy = hasNext ? en[i + 3] - en[i + 1] : en[i + 1] - en[i - 1];
            found = true;
            best = d;
            double yaw = std::atan2(dx, dy) * 180.0 / 3.14159265358979323846;
            yaw = std::fmod(std::fmod(yaw, 360.0) + 360.0, 360.0);
            out = {en[i], en[i + 1], static_cast<float>(yaw)};
        }
    }
    return found;
}

// Typed characters a query keeps: letters, digits and a few marks, to 40 characters.
inline void addToQuery(std::string& query, const char* text) {
    for (const char* c = text; *c; ++c) {
        const unsigned char ch = static_cast<unsigned char>(*c);
        if ((std::isalnum(ch) || ch == ' ' || ch == '-' || ch == '\'' || ch == '.') && query.size() < kMaxQuery) query += *c;
    }
}

}  // namespace otw
