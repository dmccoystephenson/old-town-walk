// Game controller input, as plain numbers: the shape of a stick (dead zone and response curve), which buttons were just
// pressed, and which key a button stands for on each screen. Pure: tested without a GPU or a controller. The real
// controller is read in gamepad_sdl.h; a script feeds the same PadState (`pad ...` steps, docs/scripted-input.md).
// A button never has logic of its own: it presses the key that already does the job, so every rule stays in one place.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace otw {

enum PadButton : uint32_t {
    kPadA = 1u << 0, kPadB = 1u << 1, kPadX = 1u << 2, kPadY = 1u << 3,
    kPadBack = 1u << 4, kPadStart = 1u << 5, kPadLeftStick = 1u << 6, kPadRightStick = 1u << 7,
    kPadLeftShoulder = 1u << 8, kPadRightShoulder = 1u << 9,
    kPadUp = 1u << 10, kPadDown = 1u << 11, kPadLeft = 1u << 12, kPadRight = 1u << 13,
};

// Sticks run -1..1 (up and left are negative, as SDL reports them), the triggers 0..1.
struct PadState {
    float leftX = 0, leftY = 0, rightX = 0, rightY = 0, leftTrigger = 0, rightTrigger = 0;
    uint32_t buttons = 0;  // PadButton bits held
};

constexpr float kStickDeadZone = 0.2f;   // a worn stick rests off centre: inside this it is zero
constexpr float kStickCurve = 1.6f;      // above 1 gives fine control near the dead zone and full speed at the rim
constexpr float kTriggerRun = 0.5f;      // how far a trigger goes before it runs
constexpr float kStickPress = 0.6f;      // how far the left stick goes to count as a d-pad press in a menu
constexpr float kPadLookRate = 140.0f;   // degrees a second at full deflection, with the default sensitivity
constexpr float kPadLookBase = 0.15f;    // that default (settings.h's), so the sensitivity setting scales it

struct Stick {
    float x = 0, y = 0;
};

// Radial dead zone (the direction survives, so a diagonal is not squashed), rescaled so the speed starts from zero at its
// edge, then a power curve. The result is never longer than 1.
inline Stick shapeStick(float x, float y, float dead = kStickDeadZone, float curve = kStickCurve) {
    const float length = std::hypot(x, y);
    if (!(length > dead) || dead >= 1.0f) return {};
    const float t = std::min(1.0f, (length - dead) / (1.0f - dead));
    const float scale = std::pow(t, curve) / length;
    return {x * scale, y * scale};
}

// What the sticks and triggers ask of a frame in play. ahead and right are -1..1 like the keys' (so a half push walks at half
// speed); yawRate and pitchRate are degrees a second, pitch up positive; invert flips pitch as the mouse does.
struct PadFrame {
    float ahead = 0, right = 0, yawRate = 0, pitchRate = 0;
    bool jump = false, run = false, climb = false, descend = false;
};

inline PadFrame padFrame(const PadState& s, float sensitivity, bool invert) {
    PadFrame f;
    const Stick move = shapeStick(s.leftX, s.leftY), look = shapeStick(s.rightX, s.rightY);
    f.ahead = -move.y;
    f.right = move.x;
    const float rate = kPadLookRate * (sensitivity / kPadLookBase);
    f.yawRate = look.x * rate;
    f.pitchRate = (invert ? look.y : -look.y) * rate * 0.7f;  // a little slower up and down, as the arrow keys are
    f.jump = (s.buttons & kPadA) != 0;
    f.run = (s.buttons & kPadLeftStick) != 0 || s.leftTrigger > kTriggerRun || s.rightTrigger > kTriggerRun;
    f.climb = (s.buttons & kPadRightShoulder) != 0;
    f.descend = (s.buttons & kPadLeftShoulder) != 0;
    return f;
}

// Buttons for a menu: the d-pad, plus the left stick pushed far enough in a direction.
inline uint32_t menuButtons(const PadState& s) {
    uint32_t b = s.buttons;
    if (s.leftY < -kStickPress) b |= kPadUp;
    if (s.leftY > kStickPress) b |= kPadDown;
    if (s.leftX < -kStickPress) b |= kPadLeft;
    if (s.leftX > kStickPress) b |= kPadRight;
    return b;
}

// Which buttons went down this frame. The d-pad repeats while it is held (a list scrolls), after a pause.
class PadEdges {
public:
    uint32_t pressed(uint32_t now, float dt) {
        uint32_t fresh = now & ~before_;
        const uint32_t dpad = kPadUp | kPadDown | kPadLeft | kPadRight;
        for (int i = 0; i < 32; ++i) {
            const uint32_t bit = 1u << i;
            if (!(bit & dpad & now)) {
                held_[i] = 0;
                continue;
            }
            if (fresh & bit) {
                held_[i] = 0;
                continue;
            }
            held_[i] += dt;
            if (held_[i] >= kRepeatDelay) {
                held_[i] -= kRepeatEvery;
                fresh |= bit;
            }
        }
        before_ = now;
        return fresh;
    }
    static constexpr float kRepeatDelay = 0.4f, kRepeatEvery = 0.12f;  // seconds

private:
    uint32_t before_ = 0;
    float held_[32] = {};
};

enum class PadScreen { Play, PlayHelp, Streets, Bookmarks, Places, BigMap };

// USB HID usage ids, as script.h's key names (SDL3 scancodes).
constexpr int kPkB = 5, kPkF = 9, kPkG = 10, kPkH = 11, kPkK = 14, kPkM = 16, kPkT = 23, kPkU = 24, kPkX = 27,
              kPkEnter = 40, kPkEscape = 41, kPkSlash = 56, kPkPageUp = 75, kPkPageDown = 78,
              kPkRight = 79, kPkLeft = 80, kPkDown = 81, kPkUp = 82, kPkShift = 225;

struct PadKey {
    int scancode = 0;
    bool shift = false;  // pressed with Shift held
};

// The key a button press stands for on this screen. False when it does nothing there. A and the triggers' running are not
// here: jumping and running are held, and read from the PadFrame.
inline bool padKeyFor(PadScreen screen, PadButton button, PadKey& key) {
    auto press = [&](int code) { key = {code, false}; return true; };
    const bool upDown = button == kPadUp || button == kPadDown;
    const int arrowKey = button == kPadUp ? kPkUp : kPkDown;
    switch (screen) {
    case PadScreen::Streets:  // typing needs a keyboard; the pad picks a match
        if (upDown) return press(arrowKey);
        if (button == kPadA) return press(kPkEnter);
        if (button == kPadB) return press(kPkEscape);
        return false;
    case PadScreen::Bookmarks:
        if (upDown) return press(arrowKey);
        if (button == kPadA) return press(kPkEnter);
        if (button == kPadB) return press(kPkEscape);
        if (button == kPadX) return press(kPkX);  // delete the highlighted spot
        if (button == kPadY) return press(kPkU);  // put it back
        return false;
    case PadScreen::Places:
        if (upDown) return press(arrowKey);
        if (button == kPadA) return press(kPkEnter);
        if (button == kPadB || button == kPadX) return press(kPkEscape);
        if (button == kPadY) return press(kPkT);  // the guided walk, which the panel offers
        return false;
    case PadScreen::BigMap:  // a click on the map picks the spot; the pad only closes it
        if (button == kPadB || button == kPadBack) return press(kPkEscape);
        return false;
    case PadScreen::PlayHelp:
        if (button == kPadB) return press(kPkEscape);  // closes the help panel
        [[fallthrough]];
    case PadScreen::Play:
        if (button == kPadUp) return press(kPkPageUp);      // faster
        if (button == kPadDown) return press(kPkPageDown);  // slower
        if (button == kPadLeft) return press(kPkSlash);     // find a street
        if (button == kPadRight) return press(kPkK);        // bookmarks
        if (button == kPadStart) return press(kPkH);
        if (button == kPadBack) {
            key = {kPkM, true};
            return true;
        }
        if (button == kPadB) return press(kPkB);  // on or off the bike
        if (button == kPadY) return press(kPkF);
        if (button == kPadX) return press(kPkG);
        if (button == kPadRightStick) return press(kPkT);  // the guided walk, then skip
        return false;
    }
    return false;
}

// Names for scripts (`pad button a`, `pad axis leftx 0.8`). 0 / -1 for an unknown name.
inline uint32_t padButtonForName(const std::string& name) {
    static const struct { const char* name; uint32_t bit; } names[] = {
        {"a", kPadA}, {"b", kPadB}, {"x", kPadX}, {"y", kPadY}, {"back", kPadBack}, {"start", kPadStart},
        {"ls", kPadLeftStick}, {"rs", kPadRightStick}, {"lb", kPadLeftShoulder}, {"rb", kPadRightShoulder},
        {"dpup", kPadUp}, {"dpdown", kPadDown}, {"dpleft", kPadLeft}, {"dpright", kPadRight}};
    for (const auto& n : names)
        if (name == n.name) return n.bit;
    return 0;
}

inline float* padAxisForName(PadState& s, const std::string& name) {
    if (name == "leftx") return &s.leftX;
    if (name == "lefty") return &s.leftY;
    if (name == "rightx") return &s.rightX;
    if (name == "righty") return &s.rightY;
    if (name == "lt") return &s.leftTrigger;
    if (name == "rt") return &s.rightTrigger;
    return nullptr;
}

}  // namespace otw
