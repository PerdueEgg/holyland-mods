// The journal mod's page (port/ui/journal_ui.cpp), in the player menu's RmlUi context (player_ui.cpp)
#pragma once

#include <SDL3/SDL.h>

namespace Rml {
class Context;
}

namespace journal_ui {
bool init(Rml::Context *context);         // loads journal.rml, hidden
bool is_open();
// (another mod's menu: kf4_journal_open) opened as its key opens it, its Back then calling `back`: false when it cannot
bool open_from(void (*back)(void));
void close();
int take_sound(); // (the game's thread, each frame) the menu sound the page wants played (Sound_PlayMenu's), -1 none
// Each picture: the journal's key pressed in play opens it. From whichever thread Holyland asks on (it asks from its
// pictures' thread too): no RmlUi here, only what is asked for, done by apply() on the menus' thread
void poll(bool menu_open);
void apply(); // (the menus' thread, HL_EVENT_UI_BEFORE) what poll asked for: the page opened or closed
bool event(const SDL_Event &event, float pixels_per_unit); // while open: true when the page took it
void before_update(int width, int height); // each picture it is open: the page written
void after_update(int width, int height);  // after RmlUi's layout: the model's window told to the game
} // namespace journal_ui
