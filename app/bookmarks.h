// Spots the player has saved: a list with a cap, one delete that can be undone, and the line each takes in the
// settings file. Pure: tested without a GPU. The same idea as the browser's bookmarks (web/page.js).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

namespace otw {

constexpr size_t kMaxBookmarks = 20, kMaxBookmarkName = 40;
constexpr float kBookmarkLimit = 20000;  // metres from the start, as for the left-off spot

struct Bookmark {
    std::string name;
    float east = 0, north = 0;  // metres east and north of the usual start
    float yaw = 0, pitch = 0, height = 0;
    int mode = 0;  // 0 on foot, 1 on the bike, 2 flying
    bool operator==(const Bookmark& o) const {
        return name == o.name && east == o.east && north == o.north && yaw == o.yaw && pitch == o.pitch && height == o.height && mode == o.mode;
    }
};

// A name with no line breaks, bars or runs of spaces, at most 40 characters. Empty when nothing is left.
inline std::string cleanBookmarkName(const std::string& text) {
    std::string out;
    bool space = false;
    for (char c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (c == '|' || u < 32 || u == 127) c = ' ';
        if (c == ' ') {
            space = !out.empty();
        } else {
            if (space) out += ' ';
            space = false;
            out += c;
        }
    }
    if (out.size() > kMaxBookmarkName) out.resize(kMaxBookmarkName);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// "Bookmark 3 near Mountain Avenue", like the browser's, or "Bookmark 3" away from a named street. The number is the
// first one no saved bookmark already carries, so names stay different after a delete.
inline std::string bookmarkName(const std::vector<Bookmark>& saved, const std::string& street) {
    for (size_t n = saved.size() + 1;; ++n) {
        const std::string tail = street.empty() ? "" : " near " + street;
        const std::string name = cleanBookmarkName("Bookmark " + std::to_string(n) + tail);
        if (std::none_of(saved.begin(), saved.end(), [&](const Bookmark& b) { return b.name == name; })) return name;
    }
}

// The line a bookmark takes in the settings file: "bookmark <name>|east|north|yaw|pitch|height|mode". The name comes
// first and the line is not "name number", so an older build, which reads those, skips it.
inline std::string formatBookmark(const Bookmark& b) {
    char numbers[160];
    std::snprintf(numbers, sizeof numbers, "|%.2f|%.2f|%.1f|%.1f|%.1f|%d", static_cast<double>(b.east), static_cast<double>(b.north),
                  static_cast<double>(b.yaw), static_cast<double>(b.pitch), static_cast<double>(b.height), b.mode);
    return "bookmark " + cleanBookmarkName(b.name) + numbers + "\n";
}

// One such line (without the word "bookmark"), held to its ranges. False for anything that is not a good bookmark.
inline bool parseBookmark(const std::string& rest, Bookmark& out) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(rest);
    while (std::getline(in, part, '|')) parts.push_back(part);
    if (parts.size() != 7) return false;
    Bookmark b;
    b.name = cleanBookmarkName(parts[0]);
    if (b.name.empty()) return false;
    float v[5];
    for (size_t i = 0; i < 5; ++i) {
        try {
            size_t used = 0;
            v[i] = std::stof(parts[i + 1], &used);
            if (used != parts[i + 1].size() || !std::isfinite(v[i])) return false;
        } catch (...) {
            return false;
        }
    }
    int mode;
    try {
        mode = std::stoi(parts[6]);
    } catch (...) {
        return false;
    }
    b.east = std::clamp(v[0], -kBookmarkLimit, kBookmarkLimit);
    b.north = std::clamp(v[1], -kBookmarkLimit, kBookmarkLimit);
    b.yaw = std::clamp(v[2], 0.0f, 360.0f);
    b.pitch = std::clamp(v[3], -85.0f, 85.0f);
    b.height = std::clamp(v[4], 0.0f, 2000.0f);
    b.mode = std::clamp(mode, 0, 2);
    out = b;
    return true;
}

// The saved spots, and the last one deleted while its Undo row stays.
class BookmarkList {
public:
    const std::vector<Bookmark>& items() const { return items_; }
    void set(std::vector<Bookmark> items) {
        items_ = std::move(items);
        if (items_.size() > kMaxBookmarks) items_.resize(kMaxBookmarks);
        undo_ = false;
    }
    bool full() const { return items_.size() >= kMaxBookmarks; }
    // False when the list is full. Saving settles the last delete: its Undo goes.
    bool add(Bookmark b) {
        if (full()) return false;
        items_.push_back(std::move(b));
        undo_ = false;
        return true;
    }
    void remove(size_t i) {
        if (i >= items_.size()) return;
        gone_ = items_[i];
        at_ = i;
        undo_ = true;
        items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    bool canUndo() const { return undo_; }
    const Bookmark& deleted() const { return gone_; }
    // Puts the deleted one back where it was. False when there is none, or the list filled up since.
    bool undo() {
        if (!undo_ || full()) return false;
        items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(std::min(at_, items_.size())), gone_);
        undo_ = false;
        return true;
    }
    void settle() { undo_ = false; }  // the panel closed: the delete stands

private:
    std::vector<Bookmark> items_;
    Bookmark gone_;
    size_t at_ = 0;
    bool undo_ = false;
};

}  // namespace otw
