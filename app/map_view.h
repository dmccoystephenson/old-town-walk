// The map in the corner, and the large map: where the land is on screen, the roads, the landmarks and the arrow that
// is you. Pure (rectangles in pixels out), so tested without a GPU. Strata's overlay draws filled rectangles and text,
// so the roads and the arrow are built from those: roads as runs of cells, the arrow as one row of pixels at a time.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "otw.h"
#include "tile.h"

namespace otw {

struct MapRect {
    float x, y, w, h;
};

// Where the land is on screen. North is up, and the arrow is what turns.
struct MapLayout {
    double west = 0, north = 0;  // UTM of the land's top-left corner
    float scale = 0;             // pixels a metre
    float left = 0, top = 0;     // where that corner is on screen
    float width = 0, height = 0; // the land's size on screen
    bool valid() const { return scale > 0; }
    float x(double east) const { return left + static_cast<float>((east - west) * static_cast<double>(scale)); }
    float y(double northing) const { return top + static_cast<float>((north - northing) * static_cast<double>(scale)); }
    double east(float px) const { return west + static_cast<double>((px - left) / scale); }
    double northing(float py) const { return north - static_cast<double>((py - top) / scale); }
    bool contains(float px, float py) const { return px >= left && py >= top && px < left + width && py < top + height; }
};

// The land's bounds, from its tiles (UTM metres).
struct MapLand {
    double west = 0, east = 0, south = 0, north = 0;
    bool empty() const { return east <= west; }
};

inline MapLand landOf(const Manifest& m) {
    MapLand land;
    if (m.tiles.empty() || m.tileSize <= 0) return land;
    int lowX = m.tiles[0].ix, highX = lowX, lowY = m.tiles[0].iy, highY = lowY;
    for (const TileKey& k : m.tiles) {
        lowX = std::min(lowX, k.ix);
        highX = std::max(highX, k.ix);
        lowY = std::min(lowY, k.iy);
        highY = std::max(highY, k.iy);
    }
    const double size = m.tileSize;
    land.west = lowX * size;
    land.east = (highX + 1) * size;
    land.south = lowY * size;
    land.north = (highY + 1) * size;
    return land;
}

// The land as large as fits the box (x, y, w, h), in the middle of it.
inline MapLayout fitMap(const MapLand& land, float x, float y, float w, float h) {
    MapLayout l;
    if (land.empty() || w <= 0 || h <= 0) return l;
    const double spanX = land.east - land.west, spanY = land.north - land.south;
    l.scale = static_cast<float>(std::min(static_cast<double>(w) / spanX, static_cast<double>(h) / spanY));
    l.width = static_cast<float>(spanX * static_cast<double>(l.scale));
    l.height = static_cast<float>(spanY * static_cast<double>(l.scale));
    l.left = x + (w - l.width) / 2;
    l.top = y + (h - l.height) / 2;
    l.west = land.west;
    l.north = land.north;
    return l;
}

// A tile's square on screen, for each tile there is.
inline std::vector<MapRect> mapTiles(const Manifest& m, const MapLayout& l) {
    std::vector<MapRect> out;
    const double size = m.tileSize;
    for (const TileKey& k : m.tiles) {
        const float x0 = l.x(k.ix * size), y0 = l.y((k.iy + 1) * size), x1 = l.x((k.ix + 1) * size), y1 = l.y(k.iy * size);
        out.push_back({x0, y0, x1 - x0, y1 - y0});
    }
    return out;
}

// The roads, on the tiles only, as runs of `cell`-pixel squares: a hundred rectangles a row at most.
inline std::vector<MapRect> mapRoads(const Manifest& m, const MapLayout& l, float cell) {
    std::vector<MapRect> out;
    if (!l.valid() || cell <= 0) return out;
    const int cols = static_cast<int>(std::ceil(l.width / cell)), rows = static_cast<int>(std::ceil(l.height / cell));
    if (cols <= 0 || rows <= 0) return out;
    std::vector<char> on(static_cast<size_t>(cols) * static_cast<size_t>(rows), 0);
    const double size = m.tileSize;
    auto onLand = [&](double east, double north) {
        return m.has({static_cast<int>(std::floor(east / size)), static_cast<int>(std::floor(north / size))});
    };
    for (const StreetRoad& road : m.streets.roads) {
        for (size_t i = 0; i + 3 < road.en.size(); i += 2) {
            const double e0 = road.en[i], n0 = road.en[i + 1], e1 = road.en[i + 2], n1 = road.en[i + 3];
            const float length = static_cast<float>(std::hypot(e1 - e0, n1 - n0)) * l.scale;
            const int steps = std::max(1, static_cast<int>(std::ceil(length / (cell * 0.5f))));
            for (int s = 0; s <= steps; ++s) {
                const double t = static_cast<double>(s) / steps, e = e0 + (e1 - e0) * t, n = n0 + (n1 - n0) * t;
                if (!onLand(e, n)) continue;
                const int col = static_cast<int>(std::floor((l.x(e) - l.left) / cell)), row = static_cast<int>(std::floor((l.y(n) - l.top) / cell));
                if (col >= 0 && col < cols && row >= 0 && row < rows) on[static_cast<size_t>(row) * static_cast<size_t>(cols) + static_cast<size_t>(col)] = 1;
            }
        }
    }
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < cols;) {
            if (!on[static_cast<size_t>(row) * static_cast<size_t>(cols) + static_cast<size_t>(col)]) {
                ++col;
                continue;
            }
            const int from = col;
            while (col < cols && on[static_cast<size_t>(row) * static_cast<size_t>(cols) + static_cast<size_t>(col)]) ++col;
            out.push_back({l.left + static_cast<float>(from) * cell, l.top + static_cast<float>(row) * cell, static_cast<float>(col - from) * cell, cell});
        }
    }
    return out;
}

// The arrow that is you: `size` pixels from the tip to the back, pointing where the yaw does (0 up, 90 right), one
// pixel row at a time. The shape is the browser map's: a point, two wings and a notch at the back.
inline std::vector<MapRect> mapArrow(float cx, float cy, float yawDeg, float size) {
    const float rad = yawDeg * 3.14159265f / 180.0f, sn = std::sin(rad), cs = std::cos(rad);
    // In its own frame, x right and y down with the arrow pointing up.
    const float shape[4][2] = {{0, -size}, {size * 0.65f, size * 0.8f}, {0, size * 0.4f}, {-size * 0.65f, size * 0.8f}};
    float p[4][2];
    for (int i = 0; i < 4; ++i) {
        p[i][0] = cx + shape[i][0] * cs - shape[i][1] * sn;
        p[i][1] = cy + shape[i][0] * sn + shape[i][1] * cs;
    }
    float top = p[0][1], bottom = p[0][1];
    for (const auto& v : p) {
        top = std::min(top, v[1]);
        bottom = std::max(bottom, v[1]);
    }
    std::vector<MapRect> out;
    for (float row = std::floor(top); row < bottom; row += 1) {
        const float yc = row + 0.5f;
        float cuts[4];
        int n = 0;
        for (int i = 0; i < 4; ++i) {
            const float *a = p[i], *b = p[(i + 1) % 4];
            if ((a[1] <= yc) == (b[1] <= yc)) continue;
            cuts[n++] = a[0] + (yc - a[1]) / (b[1] - a[1]) * (b[0] - a[0]);
        }
        std::sort(cuts, cuts + n);
        for (int i = 0; i + 1 < n; i += 2) out.push_back({std::floor(cuts[i]), row, std::max(1.0f, std::ceil(cuts[i + 1]) - std::floor(cuts[i])), 1});
    }
    return out;
}

// The large map's title, for a window `width` pixels wide with `glyph`-pixel letters: the longer text when it fits.
// The numbers on the pins mean nothing until a player knows that pointing at one shows its name.
inline std::string bigMapTitle(float width, float glyph) {
    const std::string full = "Click a spot to go there. Point at a number for its name. Esc closes";
    return static_cast<float>(full.size()) * glyph + 16 <= width ? full : "Click a spot to go there. Esc or M closes the map";
}

}  // namespace otw
