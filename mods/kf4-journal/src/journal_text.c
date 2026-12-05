/* The journal mod's reads of the game (journal.h, journal_ui.cpp): the game's texts (its
   font.txc table, with any text mod's changes) as UTF-8, the Recollection's record of the people met and the
   lines heard, the items' names, and whether the game is in play. On the game's thread. */
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "core/game.h"
#include "entity/entity.h"
#include "journal.h"
#include "port/platform.h"

extern sptr menu_heap;
extern u8 recollection_pages[50];                /* per page: 0 not met yet, else which description it shows */
extern RecollectionFlags recollection_flags[50]; /* per page: bits 0-2 the description, then a bit a message heard */
extern GameDefinition item_name_defs[380];        /* the name first in each 64-byte record (param/item_nam.prm) */
extern GameStatus game_status;
extern char *entity_params;

sptr Message_GetFontText(sptr font_base);

static unsigned long long play_vblank; /* the last vblank the game was in play (Journal_NoteInPlay) */

/* (game/journal_model.c, each frame of GameLoop_Run) */
void Journal_NoteInPlay(void) {
    static int met; /* KF4_JOURNAL_MEET=PAGE (testing): that person met, their first lines heard */

    if (!met && getenv("KF4_JOURNAL_MEET") != NULL && game_status.player_control != 0) {
        int page = atoi(getenv("KF4_JOURNAL_MEET"));

        met = 1;
        if (page > 0 && page < 50) {
            recollection_pages[page] = 1;
            recollection_flags[page].bits[0] |= 0xF8;
        }
        /* KF4_JOURNAL_HEAR=3,5,12 (testing): those chronicle parts (page 0's entries) read */
        if (getenv("KF4_JOURNAL_HEAR") != NULL) {
            const char *at = getenv("KF4_JOURNAL_HEAR");

            while (*at) {
                int entry = atoi(at);

                if (entry >= 3 && entry < 50) {
                    recollection_flags[0].bits[entry / 8] |= 1 << (entry % 8);
                }
                while (*at && *at != ',') {
                    at++;
                }
                if (*at == ',') {
                    at++;
                }
            }
        }
    }
    if (game_status.player_control != 0 && !game_status.paused && !game_status.bit9) {
        play_vblank = port_vblank_count();
    }
}

/* 1 while the game is in play (not at the title, in its own menus, paused or leaving play) */
int Journal_InPlay(void) {
    return play_vblank != 0 && port_vblank_count() - play_vblank < 6;
}

/* The game's text code as UTF-8 (0x08xx a Latin character, 0x8000 a new line; numbers and the Japanese
   font's glyphs become '?'); the length, -1 when there is no such text */
static int decode(const u16 *codes, int limit, char *out, int size) {
    int n = 0, i;

    for (i = 0; i < limit && codes[i] != 0xFFFF && n < size - 1; i++) {
        u16 c = codes[i];

        if (c == 0x8000) {
            out[n++] = '\n';
        } else if ((c & 0xFF00) == 0x0800) {
            out[n++] = (char)((c & 0xFF) + 0x20);
        } else if ((c & 0x4000) && !(c & 0x8000)) {
            /* a colour change: nothing shown */
        } else {
            out[n++] = '?';
        }
    }
    out[n] = 0;
    return n;
}

int Journal_GetText(int id, char *out, int size) {
    s32 *table;
    s32 entry;

    if (size <= 0 || id < 0 || id >= 0x1FFF || menu_heap == 0) {
        return -1;
    }
    table = (s32 *)Message_GetFontText(menu_heap);
    entry = table[id + 1];
    if (entry == 0) {
        out[0] = 0;
        return -1;
    }
    return decode((const u16 *)((char *)table + entry), 0x4000, out, size);
}

int Journal_PageMet(int page) {
    return page >= 0 && page < 50 ? recollection_pages[page] : 0;
}

int Journal_Heard(int page, int entry) {
    if (page < 0 || page >= 50 || entry < 3 || entry >= 50) {
        return 0;
    }
    return (recollection_flags[page].bits[entry / 8] >> (entry % 8)) & 1;
}

int Journal_ItemName(int item, char *out, int size) {
    if (item < 0 || item >= 380) {
        out[0] = 0;
        return -1;
    }
    return decode((const u16 *)&item_name_defs[item], 32, out, size);
}

int Journal_TypeStats(int type, JournalStats *stats) {
    EntityParams *params;
    int i;

    memset(stats, 0, sizeof(*stats));
    if (entity_params == NULL || type < 0 || type >= 243) {
        return 0;
    }
    params = (EntityParams *)(entity_params + type * 0x450);
    stats->model = params->model_number;
    stats->hp = params->hit_points;
    stats->exp = params->experience_reward;
    stats->gold = params->gold;
    stats->scale = params->model_scale_percent;
    for (i = 0; i < 9; i++) {
        stats->resist[i] = (&params->resist_slash)[i];
    }
    stats->drop[0] = params->drop_item == 0xFFFF ? -1 : params->drop_item;
    stats->drop[1] = params->second_drop_item == 0xFFFF ? -1 : params->second_drop_item;
    stats->chance[0] = params->drop_chance;
    stats->chance[1] = params->second_drop_chance;
    return 1;
}
