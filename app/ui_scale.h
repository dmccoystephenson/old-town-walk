// Where Old Town Walk's HUD panels go, for any window from a phone-sized sliver to a 4K screen. Pure (numbers in,
// rectangles out), so tested without a GPU. Text size, rectangles and wrapping are streetkit's (app/ui_metrics.h).
//
// Panels that would run into each other give way: the status panel hides while the help covers its place, and text is
// cut or wrapped to what fits rather than drawn off the window.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>

#include "otw.h"
#include "streetkit/app/ui_metrics.h"

namespace otw {

// The corner map's side: a third of the smaller side, in pixels that grow with the text.
inline float cornerMapSide(int width, int height, float scale) {
    return std::clamp(static_cast<float>(std::min(width, height)) * 0.3f, 150.0f * scale, 300.0f * scale);
}

// What the HUD has to place, as the viewer knows it this frame.
struct HudWants {
    bool status = false, help = false, minimap = false, walk = false;
    size_t statusCols = 26, statusRows = 8;  // the status panel's text
    size_t helpCols = 33, helpRows = 20;     // the help page's text
    size_t walkChars = 0;                    // the longest of the guided walk's two lines
    size_t hintChars = 0;                    // "Click to look around..." (0: none)
};

// Where each panel goes. A panel with no size is not drawn.
struct HudLayout {
    UiMetrics m;
    UiMetrics helpMetrics;  // the help is drawn smaller than the rest where it would not fit the window
    Rect status, walk, help, minimap, hint;
    size_t walkCols = 0, hintCols = 0;  // characters a line of each may have
    size_t noteCols = 0;                // characters a line of the passing message may have
    float noteBottom = 0;               // the message's last line ends here, above the map credit
    float creditY = 0;
};

inline HudLayout hudLayout(int width, int height, float scale, const HudWants& want) {
    HudLayout l;
    const float W = static_cast<float>(width), H = static_cast<float>(height);
    l.m = uiMetrics(scale);
    const UiMetrics& m = l.m;
    const float margin = m.pad;
    // The help: as large as the text wants, but shrunk until it fits, so a short window shows the whole page.
    {
        const float wantW = static_cast<float>(want.helpCols) * 16 + 16, wantH = static_cast<float>(want.helpRows) * 22 + 10;
        const float fit = std::min({scale, (W - 3 * margin) / wantW, (H - 2 * margin) / wantH});
        float f = std::max(0.3f, fit);
        l.helpMetrics = uiMetrics(f);
        // The metrics are whole pixels, so the page can come out a little taller or wider than the fit: step down until it fits.
        while (f > 0.3f && (l.helpMetrics.boxHeight(want.helpRows) > H - 2 * margin || l.helpMetrics.boxWidth(want.helpCols) > W - 3 * margin)) l.helpMetrics = uiMetrics(f -= 0.02f);
        if (want.help) l.help = {W - margin - l.helpMetrics.boxWidth(want.helpCols), margin, l.helpMetrics.boxWidth(want.helpCols), l.helpMetrics.boxHeight(want.helpRows)};
    }
    if (want.minimap && !want.help) {
        const float side = cornerMapSide(width, height, scale);
        l.minimap = {W - side - margin, margin, side, side};
    }
    const Rect right = !l.help.empty() ? l.help : l.minimap;  // what takes the top right corner
    if (want.status) {
        const Rect s = {margin, margin, m.boxWidth(want.statusCols), m.boxHeight(want.statusRows)};
        if (!overlaps(s, right) && s.right() <= W) l.status = s;
    }
    float leftBottom = l.status.empty() ? margin : l.status.bottom();
    if (want.walk) {
        const float top = l.status.empty() ? margin : l.status.bottom() + margin;
        const float room = (right.empty() || top >= right.bottom() ? W - margin : right.x - margin) - margin;
        const float arrow = std::round(44 * scale);
        l.walkCols = static_cast<size_t>(std::max(1.0f, std::floor((room - arrow - m.pad) / m.glyph)));
        const size_t chars = std::min(want.walkChars, l.walkCols);
        const Rect r = {margin, top, arrow + static_cast<float>(chars) * m.glyph + m.pad, m.boxHeight(2)};
        if (r.right() <= W - margin && (right.empty() || !overlaps(r, right))) {
            l.walk = r;
            leftBottom = std::max(leftBottom, r.bottom());
        }
    }
    // The hint under what is on the left, across the room left of whatever is at the right, or under that when there is
    // too little room (a big help panel in a small window); dropped when there is no room below either.
    if (want.hintChars > 0) {
        float top = leftBottom + margin;
        float room = (right.empty() || top >= right.bottom() ? W - margin : right.x - margin) - margin;
        if (m.cols(room) < 24 && !right.empty()) {
            top = std::max(top, right.bottom() + margin);
            room = W - 2 * margin;
        }
        const size_t cols = m.cols(room);
        const size_t chars = std::min(want.hintChars, cols);
        const size_t rows = (want.hintChars + cols - 1) / cols;
        const Rect r = {margin + (room - static_cast<float>(chars) * m.glyph) / 2, top, static_cast<float>(chars) * m.glyph, static_cast<float>(rows) * m.lineGap};
        if (r.bottom() <= H - margin) {
            l.hint = r;
            l.hintCols = cols;
        }
    }
    l.noteCols = m.cols(W);
    l.creditY = H - std::round(20 * scale);
    l.noteBottom = H - std::round(34 * scale);
    return l;
}

}  // namespace otw
