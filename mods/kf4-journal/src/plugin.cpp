// The journal mod's plugin: what Holyland calls (holyland_mod.h). It keeps the API, installs the hooks (hooks.c), and
// hands Holyland's events to the parts: the record kept per save (journal.c), the model window (journal_model.c) on
// the game's thread, and the page (journal_ui.cpp) on the menus'.
#include <SDL3/SDL.h>

#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

#include "journal_ui.hpp"

extern "C" {
#include "journal.h"

const HlApi *journal_api;
HlMod *journal_mod;
int journal_hooks_install(void);
void Sound_PlayMenu(int sound); // (the game's)
}

namespace {

bool page_ready;  // journal_ui::init done
bool page_failed; // (once: its files missing)
std::thread::id ui_thread; // (hl_mod_init's: the menus' thread)
std::mutex poll_lock;

// The page's document, loaded once (the menus' thread)
void load_page() {
    if (!page_ready && !page_failed) {
        auto *context = static_cast<Rml::Context *>(journal_api->ui_context());
        if (context != nullptr) {
            page_ready = journal_ui::init(context);
            page_failed = !page_ready;
        }
    }
}

// The records the journal kept when it was part of Holyland (<data folder>/journal/) brought to the mod's data folder,
// once, when it has none yet
void bring_old_records() {
    std::string mine = journal_api->data_folder(journal_mod);
    std::string live = mine + "/live.txt";
    if (FILE *f = std::fopen(live.c_str(), "rb")) {
        std::fclose(f);
        return;
    }
    // (<data folder>/mod-data/kf4-journal -> <data folder>/journal)
    size_t cut = mine.rfind("/mod-data/");
    if (cut == std::string::npos) {
        return;
    }
    std::string old = mine.substr(0, cut) + "/journal";
    static const char *const names[] = {"live.txt", "save1.txt", "save2.txt", "save3.txt"};
    int brought = 0;
    for (const char *name : names) {
        std::string from = old + "/" + name, to = mine + "/" + name;
        FILE *in = std::fopen(from.c_str(), "rb");
        if (in == nullptr) {
            continue;
        }
        if (FILE *out = std::fopen(to.c_str(), "wb")) {
            char buffer[4096];
            size_t got;
            while ((got = std::fread(buffer, 1, sizeof(buffer), in)) > 0) {
                std::fwrite(buffer, 1, got, out);
            }
            std::fclose(out);
            brought++;
        }
        std::fclose(in);
    }
    if (brought > 0) {
        journal_log("the records from %s brought here (%d files)", old.c_str(), brought);
    }
}

int on_event(HlMod *, HlEvent event, void *data, void *) {
    switch (event) {
    case HL_EVENT_FRAME:
        if (int sound = journal_ui::take_sound(); sound >= 0) {
            Sound_PlayMenu(sound);
        }
        JournalModel_TakeInput();
        return 0;
    case HL_EVENT_DRAW:
        JournalModel_Draw();
        return 0;
    case HL_EVENT_TITLE:
        port_journal_title();
        return 0;
    case HL_EVENT_SAVE_WRITTEN:
    case HL_EVENT_SAVE_LOADED:
        port_journal_save(static_cast<HlSave *>(data)->key, event == HL_EVENT_SAVE_WRITTEN);
        return 0;
    case HL_EVENT_UI_POLL: {
        // (Holyland asks this from its pictures' thread too, above 60 pictures a second: RmlUi only on the menus'
        // thread, the one that loaded the plugin; one poll at a time)
        std::lock_guard<std::mutex> held(poll_lock);
        if (std::this_thread::get_id() == ui_thread) {
            load_page();
        }
        if (!page_failed) {
            journal_ui::poll(static_cast<HlUiPoll *>(data)->menu_open != 0);
        }
        return 0;
    }
    case HL_EVENT_UI_INPUT:
        return page_ready && journal_ui::event(*static_cast<const SDL_Event *>(data), journal_api->ui_scale());
    case HL_EVENT_UI_BEFORE:
        load_page(); // (the menus' thread: the first time, if no poll came on it before)
        if (!page_ready) {
            journal_api->ui_set_open(journal_mod, 0);
            return 0;
        }
        journal_ui::apply();
        if (page_ready) {
            journal_ui::before_update(static_cast<HlUiSize *>(data)->width, static_cast<HlUiSize *>(data)->height);
        }
        return 0;
    case HL_EVENT_UI_AFTER:
        if (page_ready) {
            journal_ui::after_update(static_cast<HlUiSize *>(data)->width, static_cast<HlUiSize *>(data)->height);
        }
        return 0;
    default:
        return 0;
    }
}

} // namespace

// Another mod's menu opens the journal (the equipment mod's main menu): opened as the journal's key opens it, on the
// menus' thread; its Back closes it and calls `back` (that menu again). 0 when it cannot open now.
extern "C" HL_EXPORT int kf4_journal_open(void (*back)(void)) {
    load_page(); // (the first time, if it was not loaded yet)
    return page_ready && journal_ui::open_from(back) ? 1 : 0;
}

// For the Modern Menus mod's pages: whether an input is the journal's key, as the player bound it (on the menus'
// thread), so that it opens the journal from them too
extern "C" HL_EXPORT int kf4_journal_key_is(const void *sdl_event) {
    return journal_api != nullptr && journal_api->key_is(journal_mod, "open", sdl_event) ? 1 : 0;
}

extern "C" HL_EXPORT int hl_mod_init(const HlApi *api, HlMod *mod) {
    if (api->major != HL_API_MAJOR || api->size < sizeof(HlApi)) {
        return 0;
    }
    journal_api = api;
    journal_mod = mod;
    ui_thread = std::this_thread::get_id();
    bring_old_records();
    if (!JournalModel_Alloc()) {
        journal_log("no room in game RAM for the models: the journal shows no models");
    }
    port_journal_install();
    if (!journal_hooks_install()) {
        journal_log("some of the game's functions could not be hooked: kills, drops or sightings may be missed");
    }
    static const HlEvent events[] = {HL_EVENT_FRAME,   HL_EVENT_DRAW,     HL_EVENT_TITLE,     HL_EVENT_SAVE_WRITTEN,
                                     HL_EVENT_SAVE_LOADED, HL_EVENT_UI_POLL, HL_EVENT_UI_INPUT, HL_EVENT_UI_BEFORE,
                                     HL_EVENT_UI_AFTER};
    for (HlEvent event : events) {
        api->on(mod, event, on_event, nullptr);
    }
    return HL_API_MAJOR;
}
