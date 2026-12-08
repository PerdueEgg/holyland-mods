// The equipment mod's page (equipment.h), on the menus' thread (HL_EVENT_UI_*: plugin.cpp)
#pragma once

#include <SDL3/SDL.h>

namespace Rml {
class Context;
}

namespace equipment_ui {
bool init(Rml::Context *context); // false: its files are missing (the menus' thread)
// Each picture: the key opens it in play. From whichever thread Holyland asks on (it asks from its pictures' thread
// too): no RmlUi here, only what is asked for, done by apply() on the menus' thread
void poll(bool menu_open);
void apply(); // (the menus' thread, HL_EVENT_UI_BEFORE) what poll asked for: the page opened or closed
bool event(const SDL_Event &e, float pixels_per_unit);
void before_update(int width, int height);
void after_update(int width, int height);
bool is_open();
} // namespace equipment_ui
