// Two kinds of text hang in the world: a street sign's name and a landmark's. Each is placed from its own point, so where
// a landmark is seen across a junction the two can land on one another. This finds where a label falls on the screen, so
// a landmark that would sit on a sign can be lifted clear of it. Pure: tested without a GPU.
#pragma once

#include <cmath>

namespace otw {

// The screen position, in pixels from the top left, of a world point, for a column-major view and projection (as
// StrataCamera has them). False when the point is behind the eye.
inline bool screenPoint(const float view[16], const float projection[16], const float point[3], float width, float height, float& x, float& y) {
    auto times = [](const float m[16], const float v[4], float out[4]) {
        for (int r = 0; r < 4; ++r) out[r] = m[r] * v[0] + m[4 + r] * v[1] + m[8 + r] * v[2] + m[12 + r] * v[3];
    };
    const float world[4] = {point[0], point[1], point[2], 1};
    float eye[4], clip[4];
    times(view, world, eye);
    times(projection, eye, clip);
    if (clip[3] <= 0) return false;
    x = (clip[0] / clip[3] * 0.5f + 0.5f) * width;
    y = (0.5f - clip[1] / clip[3] * 0.5f) * height;
    return true;
}

// A label drawn with its text centred on the anchor and standing `height` pixels above it (as sign and place labels are).
struct LabelBox {
    float x, y, width, height;
};

inline bool overlap(const LabelBox& a, const LabelBox& b) {
    return std::fabs(a.x - b.x) < (a.width + b.width) / 2 && a.y - a.height < b.y && b.y - b.height < a.y;
}

}  // namespace otw
