// Which key a controller button stands for on each of Old Town Walk's screens. Pure: tested without a GPU or a controller.
// The stick shaping and button names are streetkit's (app/gamepad.h), the reading of the real controller streetkit's
// (app/gamepad_sdl.h). A button never has logic of its own: it presses the key that already does the job, so every rule
// stays in one place.
#pragma once

#include "otw.h"
#include "streetkit/app/gamepad.h"

namespace otw {

enum class PadScreen { Play, PlayHelp, Streets, Bookmarks, Places, BigMap };

// USB HID usage ids, as script.h's key names (SDL3 scancodes).
constexpr int kPkB = 5, kPkF = 9, kPkG = 10, kPkH = 11, kPkK = 14, kPkM = 16, kPkT = 23, kPkU = 24, kPkX = 27,
              kPkEnter = 40, kPkEscape = 41, kPkSlash = 56, kPkPageUp = 75, kPkPageDown = 78,
              kPkRight = 79, kPkLeft = 80, kPkDown = 81, kPkUp = 82, kPkShift = 225;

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

}  // namespace otw
