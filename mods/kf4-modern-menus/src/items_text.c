/* The equipment mod's words for what a carried item does when used (equipment.h), for the Items page: the port's own
   extended stats' (game/stats.c: describe_carried and its helpers, as Holyland 0.2.1 has them), brought here as they
   are, since the port keeps them to itself. By the item's row of param/item_cmn.prm (item_common_defs), as
   Player_UseItem and Player_ApplyItem use it. On the game's thread.

   Game code: built with the game's headers and flags (holyland_mod.cmake). */
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "core/game.h"
#include "effect/effect.h"
#include "item/item.h"
#include "map/map.h"
#include "player/player.h"
#include "equipment.h"

extern PlayerState player_state;
extern LevelDef item_name_defs[ITEM_COUNT];
extern ItemCommonDef item_common_defs[];
extern PlayerItemDef weapon_defs[70];
extern FxTableEntry fx_table[];
extern u8 spell_levels[6][5];

typedef struct {
    char (*lines)[EQ_LINE_SIZE];
    int count;
} Lines;

/* The game's text code as UTF-8 (0x08xx a Latin character; others '?') */
static void decode_text(const u16 *codes, int limit, char *out, size_t size) {
    size_t n = 0;
    int i;

    for (i = 0; i < limit && codes[i] != 0xFFFF && codes[i] != 0 && n + 1 < size; i++) {
        if ((codes[i] & 0xFF00) == 0x0800) {
            out[n++] = (char)((codes[i] & 0xFF) + 0x20);
        } else if (codes[i] == 0x8000) {
            out[n++] = ' ';
        } else if (!((codes[i] & 0x4000) && !(codes[i] & 0x8000))) {
            out[n++] = '?';
        }
    }
    out[n] = 0;
}

static void item_name(int item, char *out, size_t size) {
    out[0] = 0;
    if (item >= 0 && item < ITEM_COUNT) {
        decode_text((const u16 *)&item_name_defs[item], 0x30 / 2, out, size);
    }
}

static void spell_name(int id, char *out, size_t size) {
    out[0] = 0;
    if (id > 0 && id < 0x100) {
        decode_text((const u16 *)&fx_table[id], 0x34 / 2, out, size);
    }
}

static const char *const ailment_words[6] = {"poison", "paralysis", "darkness", "curse", "slow", "magic seal"};

static void item_line(Lines *m, const char *text) {
    if (text[0] != 0 && m->count < EQ_LINES) {
        snprintf(m->lines[m->count++], EQ_LINE_SIZE, "%s", text);
    }
}

/* The ailments of a mask (bit n: timed_flags[n]) as words: "poison", "poison and curse", ... */
static void ailment_list(int mask, char *out, size_t size) {
    int i, count = 0, done = 0;
    size_t at = 0;

    out[0] = 0;
    for (i = 0; i < 6; i++) {
        count += (mask >> i) & 1;
    }
    for (i = 0; i < 6 && at < size; i++) {
        if (!((mask >> i) & 1)) {
            continue;
        }
        at += snprintf(out + at, size - at, "%s%s", done == 0 ? "" : done == count - 1 ? " and " : ", ", ailment_words[i]);
        done++;
    }
}

/* Player_UseItem, type 0: timed_flags[n] is cleared for each bit n of ItemCommonDef.timed_flags */
static void cure_text(int mask, char *out, size_t size) {
    char list[96];
    int count = 0, i;

    for (i = 0; i < 6; i++) {
        count += (mask >> i) & 1;
    }
    if (count == 6) {
        snprintf(out, size, "Cures every ailment");
    } else if (count >= 4) {
        ailment_list(~mask & 0x3F, list, sizeof(list));
        snprintf(out, size, "Cures every ailment but %s", list);
    } else {
        ailment_list(mask, list, sizeof(list));
        snprintf(out, size, "Cures %s", list);
    }
}

/* The HP and MP a type 0 item gives back; 999 or more is all of it (Player_RecomputeStats caps hp_max and
   mp_max at 999) */
static void restore_text(int hp, int mp, char *out, size_t size) {
    out[0] = 0;
    if (hp >= 999 && mp >= 999) {
        snprintf(out, size, "Restores all HP and MP");
    } else if (hp > 0 && mp > 0) {
        snprintf(out, size, "Restores %d HP and %d MP", hp, mp);
    } else if (hp >= 999 || mp >= 999) {
        snprintf(out, size, "Restores all %s", hp ? "HP" : "MP");
    } else if (hp > 0 || mp > 0) {
        snprintf(out, size, "Restores %d %s", hp ? hp : mp, hp ? "HP" : "MP");
    }
}

/* The crystals (Player_ApplyItem): Player_LearnSpellInRow teaches the first spell of the school not yet
   known, and mp_base rises */
static void crystal_text(int school, int mp_gain, char *out, size_t size) {
    char name[EQ_NAME_SIZE];
    int slot;

    for (slot = 0; slot < 5 && spell_levels[school][slot] != 0; slot++) {
    }
    if (slot < 5) {
        /* the spell of school r, slot c at level 1 is effect (r * 5 + c) * 3 + 1 (Player_CountMagicUse) */
        spell_name((school * 5 + slot) * 3 + 1, name, sizeof(name));
        snprintf(out, size, "Teaches %s; most MP +%d", name, mp_gain);
    } else {
        snprintf(out, size, "Most MP +%d (its spells are all known)", mp_gain);
    }
}

/* A carried item (below ITEM_WEAPON_FIRST): Player_UseItem and Player_ApplyItem, by its row of
   param/item_cmn.prm (item_common_defs) */
static void describe_carried(Lines *m, int item) {
    const ItemCommonDef *d = &item_common_defs[item];
    char text[EQ_LINE_SIZE], name[EQ_NAME_SIZE];
    int i, shooters = 0;

    switch (d->type) {
    case 0:
        if (item >= ITEM_ARROW && item <= ITEM_WIDDAS_ARROW) {
            /* the menu does not use them (Menu_UpdateUseItem); a weapon shoots while there is one of its
               PlayerItemDef.ammo_item_index (Player_UpdateActions) */
            name[0] = 0;
            for (i = 0; i < ITEM_WORN_FIRST - ITEM_WEAPON_FIRST; i++) {
                if (weapon_defs[i].ammo_item_index == item && shooters++ == 0) {
                    item_name(ITEM_WEAPON_FIRST + i, name, sizeof(name));
                }
            }
            if (shooters > 1) {
                snprintf(text, sizeof(text), "Shot by %s and %d more", name, shooters - 1);
            } else if (shooters == 1) {
                snprintf(text, sizeof(text), "Shot by %s", name);
            } else {
                snprintf(text, sizeof(text), "Ammunition");
            }
            item_line(m, text);
            return;
        }
        text[0] = 0;
        switch (item) {
        case ITEM_POWER_SEED: /* power_seed_timer 1800 frames: Physical Power + a tenth (Player_RecomputeStats) */
            snprintf(text, sizeof(text), "Physical Power +10%% for 60 s");
            break;
        case ITEM_WIDDA_NEEDLE: /* widda_needle_timer, the same for Magic Power */
            snprintf(text, sizeof(text), "Magic Power +10%% for 60 s");
            break;
        case ITEM_WISE_MANS_FRUIT: /* magic_base + 1, up to 999 */
            snprintf(text, sizeof(text), "%s",
                     player_state.magic_base < 999 ? "Magic Power +1 for good" : "Magic Power is at its most (999)");
            break;
        case ITEM_FOOLS_FRUIT: /* power_base + 1, up to 999 */
            snprintf(text, sizeof(text), "%s",
                     player_state.power_base < 999 ? "Physical Power +1 for good" : "Physical Power is at its most (999)");
            break;
        case ITEM_MAGIC_CRYSTAL: /* mp_base + 1 */
            snprintf(text, sizeof(text), "Most MP +1");
            break;
        default:
            if (item >= ITEM_FIRE_CRYSTAL && item <= ITEM_DARK_CRYSTAL) { /* mp_base + 1 */
                crystal_text(item - ITEM_FIRE_CRYSTAL, 1, text, sizeof(text));
            } else if (item >= ITEM_FIRE_CRYSTAL_2 && item <= ITEM_DARK_CRYSTAL_2) { /* mp_base + 5 */
                crystal_text(item - ITEM_FIRE_CRYSTAL_2, 5, text, sizeof(text));
            }
            break;
        }
        item_line(m, text);
        restore_text(d->hp_heal, d->mp_heal, text, sizeof(text));
        item_line(m, text);
        if (d->timed_flags & 0x3F) {
            cure_text(d->timed_flags & 0x3F, text, sizeof(text));
            item_line(m, text);
        }
        if (item == 0x12) { /* Player_ApplyPoisonWater: timed_flags[0] 1800, whatever the defence */
            item_line(m, "Poisons you for 60 s");
        }
        if (d->use_mode == 2) { /* one of ItemCommonDef.item is given back */
            item_name(d->item, name, sizeof(name));
            snprintf(text, sizeof(text), "Leaves a %s", name);
            item_line(m, text);
        }
        if (m->count == 0) {
            item_line(m, "No effect when used");
        }
        return;
    case 1:
    case 4:
    case 5: /* MapObject_UseItem, on the object in front of the player */
        item_line(m, d->use_mode == 0 ? "Use it facing what it is for (used up)" : "Use it facing what it is for");
        return;
    case 2: /* MapChange_StartPassage, standing on a symbol of passage */
        item_line(m, "Use it standing on a symbol of passage");
        return;
    case 6: /* MapViewer_OpenForItem */
        item_line(m, "Shows its map");
        return;
    case 8: /* "Nothing happened" */
        if (item == ITEM_EARTH_STONE) { /* Smith_UpdateListWithConfirm takes one for each upgrade */
            item_line(m, "The smith takes one for each upgrade");
        } else if (item == ITEM_BONE || item == ITEM_SCALE || item == ITEM_CLAW) {
            /* the trades paid in them (Trade_UpdateTakeAmount: LevelDef.upgrade_material_kind 1 to 3) */
            item_line(m, "Some trades are paid with these");
        } else {
            item_line(m, "Nothing happens when used");
        }
        return;
    }
}


int equipment_item_effects(int item, char lines[][EQ_LINE_SIZE], int most) {
    Lines m = {lines, 0};

    if (item <= 0 || item >= ITEM_WEAPON_FIRST || most < EQ_LINES) {
        return 0;
    }
    describe_carried(&m, item);
    return m.count;
}
