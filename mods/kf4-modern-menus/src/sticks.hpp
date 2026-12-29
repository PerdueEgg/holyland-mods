// The controller's sticks and triggers on the mods' pages. The left stick moves as the d-pad does (as in the game's own
// menus), the right stick scrolls words too long for their room, and L2 and R2 are pressed once a pull.
// The same file in the journal mod and the Modern Menus mod (each its own copy).
#pragma once

#include <SDL3/SDL.h>
#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace sticks {

class Sticks {
public:
    // The page opened: a stick still held from play (walking) moves nothing until it has been let go
    void opened() {
        *this = Sticks();
        int count = 0;
        if (SDL_JoystickID *pads = SDL_GetGamepads(&count)) {
            for (int i = 0; i < count; i++) {
                SDL_Gamepad *pad = SDL_GetGamepadFromID(pads[i]); // (nullptr: not opened by Holyland, sends no events)
                if (pad != nullptr && (std::abs(int(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX))) > REST ||
                                       std::abs(int(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY))) > REST)) {
                    waiting = true;
                }
            }
            SDL_free(pads);
        }
    }

    enum Moved { NOTHING, DIRECTION, LEFT_TRIGGER, RIGHT_TRIGGER };

    // An axis event: what it did (DIRECTION: direction() is another one now)
    Moved axis(const SDL_GamepadAxisEvent &e) {
        switch (e.axis) {
        case SDL_GAMEPAD_AXIS_LEFTX: x = e.value; break;
        case SDL_GAMEPAD_AXIS_LEFTY: y = e.value; break;
        case SDL_GAMEPAD_AXIS_RIGHTY: {
            float tilt = float(e.value) / 32767.0f, past = std::max(std::abs(tilt) - 0.25f, 0.0f) / 0.75f;
            scroll = tilt < 0.0f ? -past : past;
            return NOTHING;
        }
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: return pulled(left_pulled, e.value) ? LEFT_TRIGGER : NOTHING;
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: return pulled(right_pulled, e.value) ? RIGHT_TRIGGER : NOTHING;
        default: return NOTHING;
        }
        if (waiting) {
            waiting = std::max(std::abs(x), std::abs(y)) > REST;
            return NOTHING;
        }
        // (from half way out, and until well back from there, so one push that wavers is one step; the way it is
        // pushed furthest)
        int most = std::max(std::abs(x), std::abs(y)), now = -1;
        if (most > (way >= 0 ? BACK : OUT)) {
            now = std::abs(x) > std::abs(y) ? (x < 0 ? SDL_GAMEPAD_BUTTON_DPAD_LEFT : SDL_GAMEPAD_BUTTON_DPAD_RIGHT)
                                            : (y < 0 ? SDL_GAMEPAD_BUTTON_DPAD_UP : SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        }
        if (now == way) {
            return NOTHING;
        }
        way = now;
        return DIRECTION;
    }

    int direction() const { return way; } // the d-pad's button the left stick stands for, -1 none

    float scroll = 0.0f; // the right stick up or down, -1..1

private:
    static constexpr int OUT = 16384, BACK = 11000, REST = 8000;

    static bool pulled(bool &held, int value) {
        bool before = held;
        held = value > (held ? BACK : OUT);
        return held && !before;
    }

    int x = 0, y = 0, way = -1;
    bool waiting = false, left_pulled = false, right_pulled = false;
};

inline bool scrolls(Rml::Element *e) {
    return e != nullptr && e->IsVisible(true) && e->GetScrollHeight() > e->GetClientHeight() + 1.0f;
}

// `parts` scrolled by whole pixels as if one long text: down to the first one's end, then the next one's; up from the
// last. Those that fit are passed over
inline void scroll_by(std::initializer_list<Rml::Element *> parts, float pixels) {
    Rml::Element *moved = nullptr;
    for (Rml::Element *e : parts) {
        if (!scrolls(e)) {
            continue;
        }
        if (pixels > 0.0f && moved == nullptr && e->GetScrollTop() + 1.0f < e->GetScrollHeight() - e->GetClientHeight()) {
            moved = e;
        } else if (pixels < 0.0f && e->GetScrollTop() > 0.5f) {
            moved = e;
        }
    }
    if (moved != nullptr) {
        moved->SetScrollTop(moved->GetScrollTop() + pixels);
    }
}

} // namespace sticks
