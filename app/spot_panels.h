// The two panels for getting to a street or a saved spot: street search (/) and bookmarks (K). What is typed, which row
// is chosen, what a key or a click means, and where the rows sit on screen. Pure, so tested without a GPU: main.cpp only
// carries out the action a key or click returns (moving the player, saying a message) and draws the rows.
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "bookmarks.h"
#include "street_search.h"
#include "tile.h"
#include "ui_scale.h"

namespace otw {

// USB HID scancodes the panels answer to.
constexpr int kKeyEnter = 40, kKeyEscape = 41, kKeyBackspace = 42, kKeySpace = 44, kKeySlash = 56, kKeyDelete = 76, kKeypadEnter = 88,
              kKeyDown = 81, kKeyUp = 82, kKeyK = 14, kKeyS = 22, kKeyU = 24, kKeyX = 27;

enum class PanelKind { None, Streets, Bookmarks };

struct PanelRow {
    enum Kind { Message, Street, Save, Go, Undo } kind = Message;
    std::string text;
    size_t index = 0;  // the street result or bookmark it stands for
};

struct PanelAction {
    enum Kind { None, Close, GoStreet, GoBookmark, Save, Deleted, Undone, Full } kind = None;
    size_t index = 0;
    int street = 0;
    std::string name;  // what a message about it names
};

struct ListPanel {
    float x = 0, y = 0, w = 0, h = 0;
    float glyph = 16, rowHeight = 22, rowsTop = 0;
    size_t columns = 0, count = 0;
};

inline ListPanel listPanel(float screenW, float screenH, size_t rows, float scale = 0) {
    ListPanel p;
    if (!(scale > 0)) scale = autoUiScale(static_cast<int>(screenW), static_cast<int>(screenH));
    for (float glyph = std::round(16 * scale); glyph >= 8; glyph -= 1) {
        ListPanel q;
        q.count = rows;
        q.glyph = glyph;
        q.rowHeight = q.glyph + 6;
        q.columns = static_cast<size_t>(std::clamp((screenW - 48) / q.glyph, 20.0f, 64.0f));
        q.w = static_cast<float>(q.columns) * q.glyph + 16;
        q.x = (screenW - q.w) / 2;
        q.y = 12;
        q.rowsTop = q.y + 8 + 2 * q.rowHeight;  // a title row and a hint row
        q.h = q.rowsTop + static_cast<float>(rows) * q.rowHeight + 8 - q.y;
        p = q;
        if (q.y + q.h <= screenH - 12) break;
    }
    return p;
}

// The row under a screen point, or -1.
inline int listRowAt(const ListPanel& p, float px, float py) {
    if (px < p.x || px >= p.x + p.w || py < p.rowsTop) return -1;
    const int row = static_cast<int>((py - p.rowsTop) / p.rowHeight);
    return row >= 0 && static_cast<size_t>(row) < p.count ? row : -1;
}

// Whether a point is in the strip at the right of a bookmark's row that deletes it.
inline bool inDeleteStrip(const ListPanel& p, float px) { return px >= p.x + p.w - 3 * p.glyph; }

class SpotPanels {
public:
    PanelKind open() const { return open_; }
    const std::string& query() const { return query_; }
    size_t selected() const { return sel_; }
    BookmarkList& bookmarks() { return marks_; }
    const BookmarkList& bookmarks() const { return marks_; }

    void openStreets(const Manifest* manifest) {
        manifest_ = manifest;
        open_ = PanelKind::Streets;
        query_.clear();
        refresh();
    }
    void openBookmarks() {
        open_ = PanelKind::Bookmarks;
        sel_ = 0;
    }
    // Closing settles a delete: its Undo row goes with the panel.
    void close() {
        open_ = PanelKind::None;
        marks_.settle();
    }
    // For a render that shows the panel with a query already typed.
    void setQuery(const std::string& q) {
        query_.clear();
        addToQuery(query_, q.c_str());
        refresh();
    }

    // The rows to draw, top to bottom, and how many rows the panel needs room for.
    std::vector<PanelRow> rows() const {
        std::vector<PanelRow> out;
        if (open_ == PanelKind::Streets) {
            for (size_t i = 0; i < hits_.size(); ++i) out.push_back({PanelRow::Street, hits_[i].name, i});
            if (hits_.empty()) out.push_back({PanelRow::Message, query_.empty() ? "Type part of a street name" : "No street on the map has that name", 0});
        } else if (open_ == PanelKind::Bookmarks) {
            out.push_back({PanelRow::Save, marks_.full() ? "Full: delete one to save another" : "+ Save this spot", 0});
            for (size_t i = 0; i < marks_.items().size(); ++i) out.push_back({PanelRow::Go, marks_.items()[i].name, i});
            if (marks_.canUndo()) out.push_back({PanelRow::Undo, "Undo: put back " + marks_.deleted().name, 0});
        }
        return out;
    }
    // The text scale the panels are drawn at (0 follows the window), so a click lands on the row it is drawn on.
    void setScale(float scale) { scale_ = scale; }
    size_t roomFor() const { return open_ == PanelKind::Streets ? kStreetResults : rows().size(); }
    std::string title() const {
        if (open_ == PanelKind::Streets) return "Street: " + query_ + "_";
        return "Bookmarks: " + std::to_string(marks_.items().size()) + " of " + std::to_string(kMaxBookmarks);
    }
    std::string hint() const {
        if (open_ == PanelKind::Streets && matches_ > hits_.size()) return std::to_string(hits_.size()) + " of " + std::to_string(matches_) + " match: type more. Enter goes";
        if (open_ == PanelKind::Streets) return "Type a name. Enter goes. Esc closes";
        // The keys that work are the ones for the row the player is on: Save row, or a bookmark.
        const std::vector<PanelRow> all = rows();
        if (sel_ < all.size() && all[sel_].kind == PanelRow::Save) return marks_.full() ? "Full: Down to a bookmark, X deletes it" : marks_.items().empty() ? "Enter saves this spot. Esc closes" : "Enter saves this spot. Down: your bookmarks";
        return "Enter goes, X deletes, U undoes";
    }

    PanelAction key(int scancode, bool repeat) {
        const size_t count = rows().size();
        if (scancode == kKeyDown && count > 0) {
            sel_ = (sel_ + 1) % count;
            return {};
        }
        if (scancode == kKeyUp && count > 0) {
            sel_ = (sel_ + count - 1) % count;
            return {};
        }
        if (open_ == PanelKind::Streets && scancode == kKeyBackspace) {
            if (!query_.empty()) query_.pop_back();
            refresh();
            return {};
        }
        if (repeat) return {};
        if (scancode == kKeyEscape || (open_ == PanelKind::Bookmarks && scancode == kKeyK)) return closeAction();
        if (scancode == kKeyEnter || scancode == kKeypadEnter || (open_ == PanelKind::Bookmarks && scancode == kKeySpace)) return activate(sel_);
        if (open_ == PanelKind::Bookmarks) {
            if (scancode == kKeyS) return activate(0);
            if (scancode == kKeyU) return undo();
            if (scancode == kKeyX || scancode == kKeyDelete) return erase(sel_);
        }
        return {};
    }
    // Typed text, for the street search only.
    void text(const char* typed) {
        if (open_ != PanelKind::Streets) return;
        addToQuery(query_, typed);
        refresh();
    }
    // A left click at (px, py) on a screen of w by h.
    PanelAction click(float px, float py, float w, float h) {
        const ListPanel p = listPanel(w, h, roomFor(), scale_);
        const int row = listRowAt(p, px, py);
        const std::vector<PanelRow> all = rows();
        if (row < 0 || static_cast<size_t>(row) >= all.size()) return {};
        sel_ = static_cast<size_t>(row);
        if (all[sel_].kind == PanelRow::Go && inDeleteStrip(p, px)) return erase(sel_);
        return activate(sel_);
    }
    void hover(float px, float py, float w, float h) {
        const int row = listRowAt(listPanel(w, h, roomFor(), scale_), px, py);
        if (row >= 0 && static_cast<size_t>(row) < rows().size()) sel_ = static_cast<size_t>(row);
    }
    // Called with the spot to save when the Save row was chosen. False when the list is full.
    bool save(const Bookmark& b) {
        if (!marks_.add(b)) return false;
        sel_ = marks_.items().size();  // its row: after the Save row
        return true;
    }

private:
    float scale_ = 0;
    PanelAction closeAction() {
        close();
        PanelAction a;
        a.kind = PanelAction::Close;
        return a;
    }
    void refresh() {
        hits_ = manifest_ ? findStreets(*manifest_, query_, static_cast<size_t>(-1)) : std::vector<StreetHit>{};
        matches_ = hits_.size();  // the panel lists the first few; the hint says how many there are
        if (hits_.size() > kStreetResults) hits_.resize(kStreetResults);
        sel_ = 0;
    }
    PanelAction activate(size_t row) {
        const std::vector<PanelRow> all = rows();
        if (row >= all.size()) return {};
        PanelAction a;
        a.index = all[row].index;
        a.name = all[row].text;
        switch (all[row].kind) {
        case PanelRow::Street: a.kind = PanelAction::GoStreet; a.street = hits_[all[row].index].id; break;
        case PanelRow::Go: a.kind = PanelAction::GoBookmark; break;
        case PanelRow::Save: a.kind = marks_.full() ? PanelAction::Full : PanelAction::Save; break;
        case PanelRow::Undo: return undo();
        case PanelRow::Message: break;
        }
        return a;
    }
    PanelAction erase(size_t row) {
        const std::vector<PanelRow> all = rows();
        if (open_ != PanelKind::Bookmarks || row >= all.size() || all[row].kind != PanelRow::Go) return {};
        PanelAction a;
        a.kind = PanelAction::Deleted;
        a.index = all[row].index;
        a.name = all[row].text;
        marks_.remove(all[row].index);
        sel_ = std::min(row, rows().size() - 1);
        return a;
    }
    PanelAction undo() {
        PanelAction a;
        if (!marks_.canUndo()) return a;
        const Bookmark back = marks_.deleted();
        if (!marks_.undo()) {
            a.kind = PanelAction::Full;
            return a;
        }
        a.kind = PanelAction::Undone;
        a.name = back.name;
        for (size_t i = 0; i < marks_.items().size(); ++i) {
            if (marks_.items()[i] == back) sel_ = i + 1;
        }
        return a;
    }

    PanelKind open_ = PanelKind::None;
    const Manifest* manifest_ = nullptr;
    std::string query_;
    std::vector<StreetHit> hits_;
    size_t matches_ = 0;  // every street the query matches, of which hits_ holds the first few
    size_t sel_ = 0;
    BookmarkList marks_;
};

}  // namespace otw
