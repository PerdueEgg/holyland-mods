// The equipment mod's plugin: what Holyland calls (holyland_mod.h). It hands the game's frames to gear.c (what the page
// equips, done; what is worn, read for the page with the grid it asks for; the world held while the page is open) and
// the menus' events to the page (equipment_ui.cpp), and passes things between the two threads.
#include <SDL3/SDL.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <string>
#include <mutex>
#include <thread>
#include <vector>

#include "equipment_ui.hpp"
#include "figure.hpp"

extern "C" {
#include "equipment.h"

const HlApi *equipment_api;
HlMod *equipment_mod;
}

namespace {

struct Put {
    int kind, slot, value;
};

std::mutex gear_lock;
EqGear gear_shared;            // the newest the game's thread read (with gear_lock)
std::vector<int> wanted_sounds;      // the page's sounds, for the game's thread (with gear_lock)
int wanted_use, wanted_cast;         // an item to use, a spell to cast, once the page has closed (with gear_lock)
std::vector<int> wanted_toggles;     // the Arrange page's items to show or hide (with gear_lock)
std::vector<Put> wanted_puts;        // what the page equipped, for the game's thread (with gear_lock)
int list_kind = -1, list_slot; // the grid the page wants (with gear_lock)
int focus_kind = -1, focus_value, focus_compare; // what the page has focused (with gear_lock)
std::atomic<bool> status_shown; // the Status page is showing: the game's thread reads the player's status for it
std::atomic<bool> page_open;   // the page is open: the game's thread holds the world
EqGear gear_read;              // (the game's thread's, read into before it is handed over)
bool page_ready, page_failed;
std::thread::id ui_thread; // (hl_mod_init's: the menus' thread)
std::mutex poll_lock;

// The page's document, loaded once (the menus' thread)
void load_page() {
    if (!page_ready && !page_failed) {
        auto *context = static_cast<Rml::Context *>(equipment_api->ui_context());
        if (context != nullptr) {
            page_ready = equipment_ui::init(context);
            page_failed = !page_ready;
        }
    }
}

int on_event(HlMod *, HlEvent event, void *data, void *) {
    switch (event) {
    case HL_EVENT_FRAME: {
        std::vector<Put> now;
        std::vector<int> sounds, toggles;
        int kind, slot, fkind, fvalue, fcompare;
        {
            std::lock_guard<std::mutex> held(gear_lock);
            now.swap(wanted_puts);
            sounds.swap(wanted_sounds);
            toggles.swap(wanted_toggles);
            kind = list_kind;
            slot = list_slot;
            fkind = focus_kind;
            fvalue = focus_value;
            fcompare = focus_compare;
        }
        for (int sound : sounds) {
            equipment_play_sound(sound);
        }
        for (int item : toggles) {
            equipment_toggle_shown(item);
        }
        for (const Put &put : now) {
            if (!equipment_put(put.kind, put.slot, put.value)) {
                equipment_log("%d could not go in box %d.%d", put.value, put.kind, put.slot);
            }
        }
        bool open = page_open.load();
        equipment_records_frame();
        equipment_gear_read(&gear_read, open ? kind : -1, slot, open ? fkind : -1, fvalue, fcompare,
                            open && status_shown.load());
        {
            std::lock_guard<std::mutex> held(gear_lock);
            gear_shared = gear_read;
        }
        equipment_hold(page_open.load() ? 1 : 0);
        equipment_menu_frame(); // (the game's own menu, when the main menu's System asked for it)
        // (an item or spell the page chose, now that it has closed and let go of the world: as after the game's menu)
        if (!page_open.load()) {
            int use = 0, cast = 0;
            {
                std::lock_guard<std::mutex> held(gear_lock);
                std::swap(use, wanted_use);
                std::swap(cast, wanted_cast);
            }
            if (use != 0 && !equipment_use_item(use)) {
                equipment_log("item %d could not be used", use);
            }
            if (cast != 0 && !equipment_cast(cast)) {
                equipment_log("spell %d could not be cast", cast);
            }
        }
        return 0;
    }
    case HL_EVENT_UI_POLL: {
        // (Holyland asks this from its pictures' thread too, above 60 pictures a second: RmlUi only on the menus'
        // thread, the one that loaded the plugin; one poll at a time)
        std::lock_guard<std::mutex> held(poll_lock);
        if (std::this_thread::get_id() == ui_thread) {
            load_page();
        }
        if (!page_failed) {
            equipment_ui::poll(static_cast<HlUiPoll *>(data)->menu_open != 0);
        }
        return 0;
    }
    case HL_EVENT_UI_INPUT:
        return page_ready && equipment_ui::event(*static_cast<const SDL_Event *>(data), equipment_api->ui_scale());
    case HL_EVENT_UI_BEFORE:
        load_page(); // (the menus' thread: the first time, if no poll came on it before)
        if (!page_ready) {
            equipment_api->ui_set_open(equipment_mod, 0);
            return 0;
        }
        equipment_ui::apply();
        if (equipment_ui::is_open()) {
            equipment_ui::before_update(static_cast<HlUiSize *>(data)->width, static_cast<HlUiSize *>(data)->height);
        }
        return 0;
    case HL_EVENT_UI_AFTER:
        if (page_ready && equipment_ui::is_open()) {
            equipment_ui::after_update(static_cast<HlUiSize *>(data)->width, static_cast<HlUiSize *>(data)->height);
        }
        return 0;
    case HL_EVENT_NEW_GAME:
        equipment_records_new_game();
        return 0;
    case HL_EVENT_SAVE_WRITTEN:
    case HL_EVENT_SAVE_LOADED:
        equipment_records_save(static_cast<HlSave *>(data)->key, event == HL_EVENT_SAVE_WRITTEN);
        return 0;
    case HL_EVENT_SHUTDOWN:
        figure::stop();
        return 0;
    default:
        return 0;
    }
}

// The records kept while the mod was called Equipment (<data folder>/mod-data/kf4-equipment) brought to its data
// folder now, once, when it has none yet: the mod's data folder is named by the mod's folder
void bring_old_records() {
    namespace fs = std::filesystem;
    std::error_code error;
    fs::path mine = fs::u8path(equipment_api->data_folder(equipment_mod));
    fs::path old = mine.parent_path() / "kf4-equipment";
    if (!fs::is_directory(old, error) || fs::equivalent(old, mine, error)) {
        return;
    }
    for (const fs::directory_entry &entry : fs::directory_iterator(mine, error)) {
        if (entry.path().extension() == ".txt") {
            return; // (records of its own already)
        }
    }
    int brought = 0;
    for (const fs::directory_entry &entry : fs::directory_iterator(old, error)) {
        if (entry.is_regular_file(error) && entry.path().extension() == ".txt" &&
            fs::copy_file(entry.path(), mine / entry.path().filename(), fs::copy_options::skip_existing, error)) {
            brought++;
        }
    }
    if (brought > 0) {
        equipment_log("the records kept as kf4-equipment brought here (%d files)", brought);
    }
}

} // namespace

bool equipment_gear_copy(EqGear *out) {
    std::lock_guard<std::mutex> held(gear_lock);
    *out = gear_shared;
    if (!wanted_puts.empty()) {
        // (an equip not yet done on the game's thread: the grid the page left is not shown again meanwhile)
        out->list_kind = -1;
    }
    return gear_shared.valid != 0;
}

bool equipment_gear_ready() {
    std::lock_guard<std::mutex> held(gear_lock);
    return gear_shared.valid != 0;
}

extern "C" void equipment_read_for_menu(void) {
    equipment_gear_read(&gear_read, -1, 0, -1, 0, 0, 1);
    std::lock_guard<std::mutex> held(gear_lock);
    gear_shared = gear_read;
}

extern "C" int equipment_page_is_open(void) {
    return page_open.load() ? 1 : 0;
}

void equipment_page_set_open(bool open) {
    page_open.store(open);
}

void equipment_ask_list(int kind, int slot) {
    std::lock_guard<std::mutex> held(gear_lock);
    list_kind = kind;
    list_slot = slot;
}

void equipment_toggle(int item) {
    std::lock_guard<std::mutex> held(gear_lock);
    wanted_toggles.push_back(item);
}

void equipment_use(int item) {
    std::lock_guard<std::mutex> held(gear_lock);
    wanted_use = item;
}

void equipment_cast_spell(int spell) {
    std::lock_guard<std::mutex> held(gear_lock);
    wanted_cast = spell;
}

void equipment_show_status(bool shown) {
    status_shown.store(shown);
}

void equipment_sound(int sound) {
    std::lock_guard<std::mutex> held(gear_lock);
    if (wanted_sounds.size() < 4) { // (a few at once at most: a held key's moves don't pile up)
        wanted_sounds.push_back(sound);
    }
}

void equipment_set_focus(int kind, int value, bool compare) {
    std::lock_guard<std::mutex> held(gear_lock);
    focus_kind = kind;
    focus_value = value;
    focus_compare = compare ? 1 : 0;
}

void equipment_equip(int kind, int slot, int value) {
    std::lock_guard<std::mutex> held(gear_lock);
    wanted_puts.push_back({kind, slot, value});
}

// For the journal mod's page (on the menus' thread, while it is open): this mod's page keys work there too. The page an
// input opens (-1: none), and that page opened, once the journal's has closed: 0 when it cannot open
extern "C" HL_EXPORT int kf4_menus_key_page(const void *sdl_event) {
    return page_ready ? equipment_ui::key_page(sdl_event) : -1;
}

extern "C" HL_EXPORT int kf4_menus_open_page(int page) {
    return page_ready && equipment_ui::open_page(page) ? 1 : 0;
}

extern "C" HL_EXPORT int hl_mod_init(const HlApi *api, HlMod *mod) {
    if (api->major != HL_API_MAJOR || api->size < sizeof(HlApi)) {
        return 0;
    }
    equipment_api = api;
    equipment_mod = mod;
    ui_thread = std::this_thread::get_id();
    bring_old_records();
    if (!equipment_menu_install()) {
        equipment_log("Menu_OpenMain could not be hooked: System opens the game's menu on its System line");
    }
    if (!equipment_records_install()) {
        equipment_log("some of the game's functions could not be hooked: the records may miss some things");
    }
    static const HlEvent events[] = {HL_EVENT_FRAME,    HL_EVENT_UI_POLL,      HL_EVENT_UI_INPUT,
                                     HL_EVENT_UI_BEFORE, HL_EVENT_UI_AFTER,    HL_EVENT_NEW_GAME,
                                     HL_EVENT_SAVE_WRITTEN, HL_EVENT_SAVE_LOADED, HL_EVENT_SHUTDOWN};
    for (HlEvent event : events) {
        api->on(mod, event, on_event, nullptr);
    }
    return HL_API_MAJOR;
}
