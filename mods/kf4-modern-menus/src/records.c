/* The equipment mod's records (equipment.h): what the player has done in this game, kept with each save, for the
   Status page. On the game's thread.

   - time in play: the vblanks the game was in play, not in a menu or paused and not held by a page (a mod's, or the
     game's own scripts taking the player's control);
   - distance: how far the player went over the ground in play (a step longer than a jump is a move to another place,
     not counted);
   - kills: the creatures the player killed (EntityEvent_OnDeath, as the experience is given);
   - hits and damage: the player's blows that landed and the HP they took (Attack_HitEntity, owned by the player),
     and the blows that landed on the player and the HP they took (Attack_HitPlayer);
   - spells cast: the player's own spells cast (Player_CastMagic: the spell in hand, the shortcut's or one cast from
     a menu, not a weapon's magic);
   - items used (Player_UseItem, an item in hand to use).
   (A Holyland before v0.4 hooks only the functions on its list, without those two: they are then read from the
   game's state each frame instead: a spell as the full magic gauge emptied with its MP paid, an item as each
   request to use one.)

   Kept per save as the journal keeps its record: a file named by the save's key in the mod's data folder, written
   when the game saves and read when it loads; a new game starts from nothing. A save made before the mod was on has
   no file: its records start from nothing too. A quick save usually loads as an exact state, which the mods are not
   told of: a copy of the records in the game's memory comes back with it (state_copy.h).

   Game code: built with the game's headers and flags (holyland_mod.cmake). */
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "core/game.h"
#include "effect/effect.h"
#include "entity/entity.h"
#include "player/player.h"
#include "port/platform.h"
#include "equipment.h"
#include "state_copy.h"

extern GameStatus game_status;
extern PlayerState player_state;
extern Entity entity_pool[][0x80];
extern u8 item_counts[];
extern ClockTime current_play_time;
void PlayTime_Update(void);
void PlayTime_Resume(ClockTime play_time);

#define IS_PLAYER(owner) ((owner) == (Entity *)&player_state)
#define LONGEST_STEP 120.0f /* world units a game frame: more is a move, not a step (a run is some tens) */

static EqRecords records;
static unsigned long long last_vblank; /* the vblank of the last frame counted */
static float last_position[3];
static int have_position;

static int read_file(const char *key);

/* Before the records are changed, kept or cleared: when an exact state was loaded, they are as they were in it */
static int state_loaded(void) {
    int loaded = state_copy_loaded(&records);
    char key[64];

    if (loaded == 0) {
        return 0;
    }
    have_position = 0;
    last_vblank = 0;
    /* The game's play time is what it was when its clock started, and the real time since; a state brings back when
       that was, so the time from the save to the load would count as play (Holyland up to v0.4.7). The clock started
       again from the play time in the state, as the game's Pause does it. */
    PlayTime_Resume(current_play_time);
    if (loaded > 0) {
        equipment_log("the records of the quick save's exact state brought back");
    } else if (state_copy_key(equipment_api, equipment_mod, port_vblank_count(), key, sizeof key) && read_file(key)) {
        equipment_log("the records of %s brought back", key); /* (a state from before the copy) */
        state_copy_keep(&records);
    }
    return 1;
}

static void (*hit_player)(Unk1B1470Request *, Unk1B1470Extra *);
static void (*hit_entity)(Unk1B1470Request *, Unk1B1470Extra *, Entity *, f32);
static void (*on_death)(Entity *);
static void (*use_item)(void);
static int (*cast_magic)(int);

static int in_pool(Entity *entity) {
    return entity >= entity_pool[0] && entity <= &entity_pool[1][0x7F];
}

static void records_hit_player(Unk1B1470Request *request, Unk1B1470Extra *extra) {
    s32 before = player_state.hp_now;

    state_loaded();
    hit_player(request, extra);
    if (player_state.hp_now < before) {
        records.hits_taken++;
        records.damage_taken += before - player_state.hp_now;
    }
}

static void records_hit_entity(Unk1B1470Request *request, Unk1B1470Extra *extra, Entity *entity, f32 scale) {
    int mine = IS_PLAYER(request->owner) && entity != NULL && in_pool(entity);
    int before = mine ? entity->hit_points : 0;

    state_loaded();
    hit_entity(request, extra, entity, scale);
    if (mine && entity->hit_points < before) {
        records.hits_dealt++;
        records.damage_dealt += before - entity->hit_points;
    }
}

static void records_on_death(Entity *entity) {
    state_loaded();
    if ((s32)(entity->flags >> 38) & 3) { /* (as the experience is given: the player's kill) */
        records.kills++;
    }
    on_death(entity);
}

static void records_use_item(void) {
    state_loaded();
    if (game_status.bit6 && item_counts[game_status.item_to_use] != 0) {
        records.items_used++;
    }
    use_item();
}

static int records_cast_magic(int magic) {
    int own = magic != 0 && (magic == player_state.equipped_magic || magic == game_status.magic_to_cast ||
                             (player_state.shortcut_type == 2 && magic == player_state.shortcut));
    int cast = cast_magic(magic);

    state_loaded();
    if (cast && own) {
        records.spells_cast++;
    }
    return cast;
}

int equipment_records_install(void) {
    int ok = 1;

    if (!state_copy_install(equipment_api, equipment_mod, 0x52514D4Du /* "MMQR" */, &records, sizeof records)) {
        equipment_log("no room in game RAM: the records do not follow a quick save's exact state");
    }
    ok &= equipment_api->hook(equipment_mod, "Attack_HitPlayer", (void *)records_hit_player, (void **)&hit_player);
    ok &= equipment_api->hook(equipment_mod, "Attack_HitEntity", (void *)records_hit_entity, (void **)&hit_entity);
    ok &= equipment_api->hook(equipment_mod, "EntityEvent_OnDeath", (void *)records_on_death, (void **)&on_death);
    /* (refused before Holyland v0.4: then read each frame, spells_and_items) */
    equipment_api->hook(equipment_mod, "Player_UseItem", (void *)records_use_item, (void **)&use_item);
    equipment_api->hook(equipment_mod, "Player_CastMagic", (void *)records_cast_magic, (void **)&cast_magic);
    return ok;
}

/* Each game frame, what changed since the last: a spell cast, an item asked to be used */
static void spells_and_items(void) {
    extern FxTableEntry fx_table[];
    extern PlayerItemDef weapon_defs[];
    static PlayerState before;
    static int have_before, item_asked;
    const PlayerState *p = &player_state;
    int asked = game_status.bit6 && game_status.item_to_use != 0 && item_counts[game_status.item_to_use] != 0;

    if (asked && !item_asked && use_item == NULL) {
        records.items_used++;
    }
    item_asked = asked;
    if (cast_magic == NULL && have_before && before.magic_gauge >= 5000 && p->magic_gauge < 5000 && p->charging_magic != 0 &&
        p->equipped_magic == before.equipped_magic && p->weapon == before.weapon &&
        p->shortcut == before.shortcut && p->shortcut_type == before.shortcut_type &&
        (p->mp_now < before.mp_now || fx_table[p->charging_magic].mp_cost == 0)) {
        const PlayerItemDef *weapon = &weapon_defs[p->weapon];
        int own = p->charging_magic == p->equipped_magic ||
                  (p->shortcut_type == 2 && p->charging_magic == p->shortcut) ||
                  (p->charging_magic != weapon->first_magic_id && p->charging_magic != weapon->second_magic_id);
        if (own) {
            records.spells_cast++;
        }
    }
    before = *p;
    have_before = 1;
}

/* Each game frame: the time in play and the ground covered, the spells cast and the items used */
void equipment_records_frame(void) {
    state_loaded();
    PlayTime_Update(); /* (the play time now in the game's memory, for a state taken at any moment) */
    spells_and_items();
    unsigned long long now = port_vblank_count();
    int playing = game_status.player_control != 0 && !game_status.paused && !game_status.bit9 &&
                  !(game_status.update_hold_flags & 1);

    if (playing && last_vblank != 0 && now > last_vblank) {
        unsigned long long gap = now - last_vblank;

        records.play_vblanks += gap < 10 ? gap : 10; /* (a long gap is a load, not play) */
    }
    last_vblank = now;
    if (playing) {
        float dx = player_state.position.x - last_position[0], dz = player_state.position.z - last_position[2];
        float step = __builtin_sqrtf(dx * dx + dz * dz);

        if (have_position && step < LONGEST_STEP) {
            records.distance += step;
        }
        last_position[0] = player_state.position.x;
        last_position[1] = player_state.position.y;
        last_position[2] = player_state.position.z;
        have_position = 1;
    } else {
        have_position = 0;
    }
    state_copy_keep(&records);
}

void equipment_records_read(EqRecords *out) {
    *out = records;
}

/* ---- Kept with each save ------------------------------------------------------------------------------------- */

static void path_of(const char *key, char *out, int size) {
    snprintf(out, size, "%s/%s.txt", equipment_api->data_folder(equipment_mod), key);
}

static void clear(void) {
    memset(&records, 0, sizeof records);
    have_position = 0;
}

void equipment_records_new_game(void) {
    if (state_loaded()) {
        return; /* (an exact state loaded from the title: not a new game) */
    }
    clear();
    state_copy_keep(&records);
}

void equipment_records_save(const char *key, int writing) {
    char path[1024];
    FILE *f;

    if (writing) {
        state_loaded();
        path_of(key, path, sizeof path);
        f = fopen(path, "w");
        if (f == NULL) {
            equipment_log("the records could not be written to %s", path);
            return;
        }
        fprintf(f, "play_vblanks %llu\ndistance %.1f\nkills %d\nhits_dealt %d\ndamage_dealt %lld\nhits_taken %d\n"
                   "damage_taken %lld\nspells_cast %d\nitems_used %d\n",
                records.play_vblanks, records.distance, records.kills, records.hits_dealt, records.damage_dealt,
                records.hits_taken, records.damage_taken, records.spells_cast, records.items_used);
        fclose(f);
    } else if (!read_file(key)) {
        clear(); /* (a save from before the mod: from nothing) */
    }
    state_copy_keep(&records);
}

/* The records of that save's file; 0, and the records as they are, when it has none */
static int read_file(const char *key) {
    char path[1024];
    FILE *f;

    path_of(key, path, sizeof path);
    f = fopen(path, "r");
    if (f == NULL) {
        return 0;
    }
    clear();
    {
        char name[64];
        double value;

        while (fscanf(f, "%63s %lf", name, &value) == 2) {
            if (strcmp(name, "play_vblanks") == 0) {
                records.play_vblanks = (unsigned long long)value;
            } else if (strcmp(name, "distance") == 0) {
                records.distance = value;
            } else if (strcmp(name, "kills") == 0) {
                records.kills = (int)value;
            } else if (strcmp(name, "hits_dealt") == 0) {
                records.hits_dealt = (int)value;
            } else if (strcmp(name, "damage_dealt") == 0) {
                records.damage_dealt = (long long)value;
            } else if (strcmp(name, "hits_taken") == 0) {
                records.hits_taken = (int)value;
            } else if (strcmp(name, "damage_taken") == 0) {
                records.damage_taken = (long long)value;
            } else if (strcmp(name, "spells_cast") == 0) {
                records.spells_cast = (int)value;
            } else if (strcmp(name, "items_used") == 0) {
                records.items_used = (int)value;
            }
        }
    }
    fclose(f);
    return 1;
}
