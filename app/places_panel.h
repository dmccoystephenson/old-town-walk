// The Places panel: where the landmarks are listed on screen, which row a click lands on, and which landmark a number
// key means. Pure, so tested without a GPU. The same numbers label the landmarks on the large map.
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "otw.h"
#include "places.h"

namespace otw {

struct PlacesPanel {
    float x = 0, y = 0, w = 0, h = 0;  // the backing rectangle
    float glyph = 16, rowHeight = 22;
    float rowsTop = 0;                  // where the first landmark's row starts
    float sentenceTop = 0;              // where the selected landmark's sentence starts
    size_t columns = 0;                 // characters across the text
    size_t count = 0;
    size_t sentenceRows = 0;            // as many as the longest sentence needs, so the panel does not change size
};

inline PlacesPanel placesPanel(float screenW, float screenH, const std::vector<Place>& places) {
    PlacesPanel p;
    const size_t count = places.size();
    p.count = count;
    p.glyph = screenH >= 520 ? 16.0f : 12.0f;
    p.rowHeight = p.glyph + 6;
    p.columns = static_cast<size_t>(std::clamp((screenW - 48) / p.glyph, 20.0f, 64.0f));
    p.w = static_cast<float>(p.columns) * p.glyph + 16;
    p.x = (screenW - p.w) / 2;
    p.y = 12;
    p.rowsTop = p.y + 8 + 2 * p.rowHeight;  // a title row and a gap
    for (const Place& place : places) {
        const std::string text = wrapped(place.sentence, p.columns);
        p.sentenceRows = std::max(p.sentenceRows, static_cast<size_t>(1 + std::count(text.begin(), text.end(), '\n')));
    }
    p.sentenceTop = p.rowsTop + static_cast<float>(count) * p.rowHeight + p.rowHeight / 2;
    p.h = p.sentenceTop + static_cast<float>(p.sentenceRows) * p.rowHeight + 8 - p.y;
    return p;
}

// The landmark row under a screen point, or -1.
inline int placeRowAt(const PlacesPanel& p, float px, float py) {
    if (px < p.x || px >= p.x + p.w || py < p.rowsTop) return -1;
    const int row = static_cast<int>((py - p.rowsTop) / p.rowHeight);
    return row >= 0 && static_cast<size_t>(row) < p.count ? row : -1;
}

// A number key's landmark: 1 to 9, then 0 for the tenth. The keys are USB HID scancodes, where 1 to 9 are 30 to 38 and 0 is
// 39. Returns -1 for any other key, and for a number past the last landmark.
inline int placeForKey(int scancode, size_t count) {
    int index = -1;
    if (scancode >= 30 && scancode <= 38) index = scancode - 30;
    else if (scancode == 39) index = 9;
    return index >= 0 && static_cast<size_t>(index) < count ? index : -1;
}

// "1  Old Town Square", with the number the large map shows beside the landmark. The tenth is 0 on the keyboard, but 10
// on the map and here, so the list and the map agree.
inline std::string placeRow(size_t index, const std::string& name) {
    const std::string number = std::to_string(index + 1);
    return number + std::string(number.size() < 2 ? 3 - number.size() : 1, ' ') + name;
}

}  // namespace otw
