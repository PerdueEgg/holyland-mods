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
void poll(bool menu_open);                // each picture: the journal's key pressed in play opens it
bool event(const SDL_Event &event, float pixels_per_unit); // while open: true when the page took it
void before_update(int width, int height); // each picture it is open: the page written
void after_update(int width, int height);  // after RmlUi's layout: the model's window told to the game
} // namespace journal_ui
