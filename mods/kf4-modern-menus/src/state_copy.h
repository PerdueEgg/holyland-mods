/* A mod's record kept in step with Holyland's save states.

   A quick save's exact state (quick<N>.kf4state, beside its save) brings back all of the game's memory, but the mods
   are not told of that load (no HL_EVENT_SAVE_LOADED up to Holyland v0.4.6), and from the title it even looks like a
   new game (HL_EVENT_NEW_GAME). So a copy of the record is kept in game RAM (api->game_alloc), which a state holds:
   when the copy's stamp is not the one this run put there last, a state was loaded, and the copy is the record as it
   was then. A state from before the mod kept a copy has none: state_copy_key finds which quick save it belongs to,
   for the file kept with it.

   All on the game's thread. The same file is in the Journal and in Modern Menus. */
#ifndef STATE_COPY_H
#define STATE_COPY_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "holyland_mod.h"

typedef struct {
    uint32_t magic, size; /* whose copy it is, and its size: a state taken with other mods on may hold something else here */
    uint64_t stamp;
} StateCopy; /* the record follows */

static StateCopy *state_copy;
static uint32_t state_copy_magic, state_copy_size;
static uint64_t state_copy_stamp; /* what this run put in the copy last */

/* (HL_EVENT_FRAME or a hook) the record copied, with a stamp of its own */
static void state_copy_keep(const void *record) {
    if (state_copy != NULL) {
        state_copy->magic = state_copy_magic;
        state_copy->size = state_copy_size;
        state_copy->stamp = ++state_copy_stamp;
        memcpy(state_copy + 1, record, state_copy_size);
    }
}

/* (hl_mod_init) 0 when game RAM has no room: loads of exact states then go unnoticed, as before */
static int state_copy_install(const HlApi *api, HlMod *mod, uint32_t magic, const void *record, uint32_t size) {
    state_copy_magic = magic;
    state_copy_size = size;
    state_copy_stamp = ((uint64_t)time(NULL) << 32) ^ (uint64_t)(uintptr_t)&state_copy_stamp; /* (not another run's) */
    state_copy = api->game_alloc(mod, sizeof(StateCopy) + size);
    state_copy_keep(record);
    return state_copy != NULL;
}

/* Whether a state was loaded since the last keep: 0 no; 1 yes, and the record is as it was in it; -1 yes, but the
   state holds no copy (the record is left as it is) */
static int state_copy_loaded(void *record) {
    int whole;

    if (state_copy == NULL || (state_copy->stamp == state_copy_stamp && state_copy->magic == state_copy_magic)) {
        return 0;
    }
    whole = state_copy->magic == state_copy_magic && state_copy->size == state_copy_size;
    if (whole) {
        memcpy(record, state_copy + 1, state_copy_size);
    }
    state_copy_keep(record);
    return whole ? 1 : -1;
}

/* The key (HlSave.key) of the slot's quick save whose exact state was loaded a moment ago: the state's header says at
   which vblank it was taken, and the game's count goes on from there. 0 when none fits. */
static int state_copy_key(const HlApi *api, HlMod *mod, unsigned long long vblank, char *out, size_t size) {
    const char *mine = api->data_folder(mod); /* <data folder>/mod-data/<mod> */
    const char *cut = strstr(mine, "/mod-data/");
    unsigned long long nearest = 60;
    const char *next;
    int slot, found = 0;

    while (cut != NULL && (next = strstr(cut + 1, "/mod-data/")) != NULL) {
        cut = next;
    }
    if (cut == NULL) {
        return 0;
    }
    for (slot = 0; slot < 10; slot++) {
        char path[1200];
        unsigned char header[40];
        uint64_t at;
        FILE *file;
        size_t got;

        snprintf(path, sizeof(path), "%.*s/quicksaves/quick%d.kf4state", (int)(cut - mine), mine, slot);
        file = fopen(path, "rb");
        if (file == NULL) {
            continue;
        }
        got = fread(header, 1, sizeof(header), file);
        fclose(file);
        if (got != sizeof(header) || memcmp(header, "KF4STATE", 8) != 0) {
            continue;
        }
        memcpy(&at, header + 32, 8);
        if (vblank >= at && vblank - at < nearest) {
            nearest = vblank - at;
            snprintf(out, size, "quick_quick%d.kf4quick", slot);
            found = 1;
        }
    }
    return found;
}

#endif
