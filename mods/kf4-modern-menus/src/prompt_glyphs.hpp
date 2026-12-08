// The keys and buttons a page's prompts show, as Holyland's player menu draws them (a key's picture, a controller
// button's from Kenney's fonts: Holyland's port/ui/key_glyphs.hpp and pad_glyphs.hpp), chosen by Holyland's Button
// Prompts setting (port_options.glyphs, as the game's own hints follow it):
// - Original and PlayStation: the PlayStation's buttons;
// - Xbox: the Xbox's;
// - Keyboard: the keys;
// - Auto: what the player used last (port_controls_device): the keys, a PlayStation controller's buttons, or the Xbox's
//   for any other controller (as the game's hints with Auto).
// The same file in the journal mod and the equipment mod (each its own copy).
#pragma once

#include <string>
#include <string_view>

extern "C" {
#include "port/controls.h"
#include "port/platform.h"
}

// (Holyland's, port/ui/pad_glyphs.hpp and key_glyphs.hpp: the enums as they are there, in their order)
namespace ui {
enum class PadFamily { xbox, playstation, nintendo };
enum class PadButton {
    south,
    east,
    west,
    north,
    back,
    start,
    left_stick,
    right_stick,
    left_shoulder,
    right_shoulder,
    left_trigger,
    right_trigger,
    dpad_up,
    dpad_down,
    dpad_left,
    dpad_right,
    dpad_vertical,
    dpad_horizontal,
};
std::string pad_glyph_rml(PadFamily family, PadButton button);
std::string key_glyph_rml(std::string_view key_name);
} // namespace ui

namespace prompt_glyphs {

enum class Style { keys, playstation, xbox };

// The setting's style now (read each time: the setting and the device change while a page is open)
inline Style style() {
    switch (port_options.glyphs) {
    case 0: // original: the disc's own, the PlayStation's
    case 1: return Style::playstation;
    case 2: return Style::xbox;
    case 3: return Style::keys;
    default: // auto
        switch (port_controls_device()) {
        case PORT_DEVICE_PLAYSTATION_PAD: return Style::playstation;
        case PORT_DEVICE_OTHER_PAD: return Style::xbox;
        default: return Style::keys;
        }
    }
}

inline bool keys() {
    return style() == Style::keys;
}

// A key (SDL's name: "Return", "Escape", "Up", "Q") as its picture
inline std::string key(const char *name) {
    return ui::key_glyph_rml(name);
}

// A controller's button as its picture, in the style's family
inline std::string button(ui::PadButton b) {
    return ui::pad_glyph_rml(style() == Style::xbox ? ui::PadFamily::xbox : ui::PadFamily::playstation, b);
}

// The button, or with the Keyboard style the key
inline std::string input(ui::PadButton b, const char *key_name) {
    return keys() ? key(key_name) : button(b);
}

// A key the player bound (HlApi's key_name: "key:E"); "" for none, or one that is not a key
inline std::string bound_key(const char *name) {
    std::string_view n = name != nullptr ? name : "";
    if (n.substr(0, 4) != "key:" || n.size() == 4) {
        return {};
    }
    return ui::key_glyph_rml(n.substr(4));
}

} // namespace prompt_glyphs
