/* The equipment mod's side on the game's thread (equipment.h): what the player wears and holds, read from the game
   each game frame into the page's boxes, with the grid of what may go in the box the page has open; what the page
   equips, done as the game's equipment screen does it; and the world held while the page is open (as the journal
   holds it).

   - The figure is worked out as the game's equipment screen works it out (Menu_SetWornModelNames, Menu_UpdateEquip):
     each piece's model is item_name_defs' file number of what is worn; the stance is the weapon's equip_menu_motion,
     with the shield's equip_menu_motion_offset for a one-handed weapon; the weapon's equip_menu_draw_index, moved on
     for no shield, a two-handed weapon or a bow, says which pieces are left out.
   - What may go in a box is what the game's equipment screen would list (Menu_BuildItemRings, as game/hands.c reads
     it): owned, usable, not with the smith; the Magic box's spells cast in play, the Shortcut's items and the other
     spells.
   - Equipping is the screen's Cross (Menu_UpdateEquip): a bow or a two-handed weapon takes the shield off, a shield
     takes a two-handed weapon off (with the hands on, as their swap does: the shield put away and back on); the
     player's numbers worked out again; the gauges as GameLoop_OpenRequestedMenu sets them after the menu; and the arm
     models loaded again by the game itself when it can (game_status.bit14), which is once the page has let go of
     the world.
   - With the port's hands on (port/hands.h) the boxes are their slots: two weapons, two spells, five shortcuts. The
     slot in hand is the game's own; another slot keeps what is put in it (hand_put); and what another slot has
     already changes places with what this slot had (with the slot in hand, through the game).

   Game code: built with the game's headers and flags (holyland_mod.cmake). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "core/game.h"
#include "effect/effect.h"
#include "item/item.h"
#include "map/map.h"
#include "player/player.h"
#include "port/hands.h"
#include "port/platform.h"
#include "equipment.h"

extern GameStatus game_status;
extern MapDrawState map_draw_state;
extern PlayerState player_state;
extern u8 item_counts[ITEM_COUNT];
extern LevelDef item_name_defs[ITEM_COUNT]; /* param/item_nam.prm: the name, then the model's file number at 0x30 */
extern ItemCommonDef item_common_defs[];
extern PlayerItemDef weapon_defs[70];        /* param/item_wpn.prm */
extern LevelRecordDef worn_defs[160];        /* param/item_pct.prm */
extern LevelRecord weapon_level_records[70];
extern LevelRecord worn_item_level_records[160];
extern FxTableEntry fx_table[];
extern u8 spell_levels[6][5];
extern sptr menu_heap; /* the font buffer: the message texts (font.txc) are in it in play too */

sptr Message_GetFontText(sptr font_base);
extern ClockTime current_play_time;
int PlayTime_ToSeconds(ClockTime time);

void Player_RecomputeStats(void);
int Player_CastMagic(int magic_id);
s32 Sound_PlayMenu(s32 sound);
void Hands_FollowGame(void); /* game/hands.c: the slots in hand take what the game holds */

#define WEAPONS 70
#define WORN 160
#define SPELLS 91
#define MOTIONS 20 /* menu/equip/a000.mi2 to a019.mi2 */
#define MSG_ITEM_TEXT 500  /* the game's description of item N is message 500 + N (MSG_ITEM_TEXT_FIRST) */
#define MSG_MAGIC_TEXT 900 /* and of spell N, 900 + N (MSG_MAGIC_TEXT_FIRST) */
#define HOLD_BITS (0x01 | 0x04 | 0x08 | 0x10 | 0x40) /* update_hold_flags: player, entities, objects, items, scripts */

static unsigned long long play_vblank; /* the last vblank the game was in play */
static int returning; /* (atomic) the game's own menu waits for the page to open over it (gear.c, menu_wait_page) */
static int hud_kept_off; /* the HUD stays hidden from the page to the game's own menu, and back */
static int held_bits;                  /* the hold bits the page set (those already set are left to their owner) */

void equipment_log(const char *format, ...) {
    char line[512];
    va_list args;

    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    equipment_api->log(equipment_mod, "%s", line);
}

static unsigned long long returned_vblank; /* (atomic) when play went on under the page */

int equipment_over_menu(void) {
    /* (the first frame of play shows two vblanks on) */
    return __atomic_load_n(&returning, __ATOMIC_ACQUIRE) ||
           port_vblank_count() - __atomic_load_n(&returned_vblank, __ATOMIC_ACQUIRE) < 2;
}

int equipment_in_play(void) {
    if (__atomic_load_n(&returning, __ATOMIC_ACQUIRE)) {
        return 1; /* (back from the game's own menu: play goes on under the page) */
    }
    return play_vblank != 0 && port_vblank_count() - play_vblank < 6;
}

/* ---- The game's tables, as its menus read them --------------------------------------------------------------- */

/* Each worn kind: its EQUIP_ slot, its first worn number (its "None") and how many, and the figure's piece */
static const struct {
    int equip, first, count, piece;
} worn_kinds[EQK_COUNT] = {
    [EQK_SHIELD] = {EQUIP_SHIELD, 0, 30, EQF_SHIELD},       [EQK_HELM] = {EQUIP_HELM, 30, 25, EQF_HELM},
    [EQK_ARMOR] = {EQUIP_ARMOR, 55, 25, EQF_ARMOR},         [EQK_GAUNTLET] = {EQUIP_GAUNTLET, 80, 25, EQF_GAUNTLET},
    [EQK_BOOT] = {EQUIP_BOOT, 105, 25, EQF_BOOT},           [EQK_RING] = {EQUIP_RING, 130, 10, -1},
    [EQK_BRACELET] = {EQUIP_BRACELET, 140, 10, -1},         [EQK_AMULET] = {EQUIP_AMULET, 150, 10, -1},
};

static int is_worn_kind(int kind) {
    return kind >= EQK_SHIELD && kind <= EQK_AMULET;
}

/* The game's text code as UTF-8, as the journal reads it (0x08xx a Latin character; 0x8000, a new line, a space;
   others '?'), at most `limit` codes */
static void decode(const u16 *codes, int limit, char *out, int size) {
    int n = 0, i;

    for (i = 0; i < limit && codes[i] != 0xFFFF && codes[i] != 0 && n < size - 1; i++) {
        u16 c = codes[i];

        if (c == 0x8000) {
            out[n++] = ' ';
        } else if ((c & 0xFF00) == 0x0800) {
            out[n++] = (char)((c & 0xFF) + 0x20);
        } else if ((c & 0x4000) && !(c & 0x8000)) {
            /* a colour change: nothing shown */
        } else {
            out[n++] = '?';
        }
    }
    out[n] = 0;
}

static int owned(int item) {
    return item > 0 && item < ITEM_COUNT && item_counts[item] != 0 && (item_name_defs[item].state & 1);
}

/* One of the twelve keys, carried: the game's Item menu leaves them out (LevelDef.state is 2) for a screen of their own
   (Square there: Menu_UpdateKeyItems, which shows those the player has) */
static int key_carried(int item) {
    return item >= ITEM_KEY_FIRST && item <= ITEM_KEY_LAST && item != ITEM_KEY_UNUSED && item_counts[item] != 0;
}

/* As Menu_BuildItemRings rings the items of a row (game/hands.c): owned, usable and not with the smith */
static int weapon_owned(int weapon) {
    return weapon == 0 || (weapon > 0 && weapon < WEAPONS && owned(ITEM_WEAPON_FIRST + weapon) &&
                           weapon_level_records[weapon].in_smith_rings == 0);
}

static int worn_owned(int kind, int worn) {
    if (worn == worn_kinds[kind].first) {
        return 1; /* (its "None") */
    }
    return worn > worn_kinds[kind].first && worn < worn_kinds[kind].first + worn_kinds[kind].count &&
           owned(ITEM_WORN_FIRST + worn) && worn_item_level_records[worn].in_smith_rings == 0;
}

/* ui/menu_screens.c's SPELL_IS_SET: three spells to a slot of spell_levels, numbered from 1 */
static int spell_learned(int spell) {
    return spell >= 1 && spell < SPELLS && spell_levels[(spell - 1) / 15][((spell - 1) / 3) % 5] == (spell - 1) % 3 + 1;
}

static int battle_spell(int spell) { /* the Magic box's: cast in play */
    return spell_learned(spell) && fx_table[spell].item_menu_magic == 0;
}

static int menu_spell(int spell) { /* the Shortcut box's spells */
    return spell_learned(spell) && fx_table[spell].item_menu_magic == 1;
}

static int shortcut_item(int item) { /* the Shortcut box's items: owned, usable, not the ones it leaves out */
    return item > 0 && item < 150 && owned(item) && !((u8)item_common_defs[item].flags & 1) &&
           !(item >= 145 && item < 148);
}

static int shortcut_usable(int value) {
    return HOTKEY_TYPE(value) == HOTKEY_SPELL ? menu_spell(HOTKEY_NUMBER(value))
                                              : HOTKEY_TYPE(value) == HOTKEY_ITEM && shortcut_item(HOTKEY_NUMBER(value));
}

static int one_handed(int weapon) { /* a two-handed weapon (action 1) or a bow (2) leaves no room for a shield */
    return weapon_defs[weapon].action_handler_index == 0;
}

/* The port's category of a carried item (its patched ui/menu_screens.c, Menu_UseCategoryOf) */
static int category_of(int item) {
    if (item >= ITEM_ARROW && item <= ITEM_WIDDAS_ARROW) {
        return EQ_CATEGORY_ARROWS;
    }
    switch (item_common_defs[item].type) {
    case 0:
        return EQ_CATEGORY_CONSUMABLES;
    case 1:
    case 2:
        return EQ_CATEGORY_WANDS;
    case 3:
        return EQ_CATEGORY_KEYS;
    case 4:
    case 5:
        return EQ_CATEGORY_SPECIAL;
    case 6:
        return EQ_CATEGORY_MAPS;
    default:
        return EQ_CATEGORY_OTHER;
    }
}

/* A spell may be cast from the menu now: the MP, and the magic gauge full (Menu_UpdateCastSpell) */
static int castable_now(int spell) {
    return menu_spell(spell) && player_state.mp_now >= fx_table[spell].mp_cost && player_state.magic_gauge >= 5000;
}

/* ---- The figure ---------------------------------------------------------------------------------------------- */

static int worn_file(int worn) {
    return worn >= 0 && worn < WORN ? (int)item_name_defs[worn + ITEM_WORN_FIRST].file_number : 0;
}

/* The figure with `weapon` in hand and `worn` worn (equipment's eight worn numbers) */
static void figure_for(int weapon, const u8 *worn, EqFigureSpec *f) {
    const PlayerItemDef *def;
    int shield = worn[EQUIP_SHIELD], action;

    if (weapon < 0 || weapon >= WEAPONS) {
        weapon = 0;
    }
    if (shield >= WORN) {
        shield = 0;
    }
    def = &weapon_defs[weapon];
    action = def->action_handler_index;
    f->files[EQF_WEAPON] = item_name_defs[weapon + ITEM_WEAPON_FIRST].file_number;
    f->files[EQF_SHIELD] = worn_file(shield);
    f->files[EQF_HELM] = worn_file(worn[EQUIP_HELM]);
    f->files[EQF_ARMOR] = worn_file(worn[EQUIP_ARMOR]);
    f->files[EQF_GAUNTLET] = worn_file(worn[EQUIP_GAUNTLET]);
    f->files[EQF_BOOT] = worn_file(worn[EQUIP_BOOT]);
    f->motion = def->equip_menu_motion;
    if (action == 0) {
        f->motion += worn_defs[shield].equip_menu_motion_offset;
    }
    if (f->motion < 0 || f->motion >= MOTIONS) {
        f->motion = 0;
    }
    f->drawer = def->equip_menu_draw_index;
    switch (action) {
    case 0: /* one-handed: no shield, none drawn */
        f->drawer += shield == ITEM_WORN_INDEX(ITEM_SHIELD_NONE);
        break;
    case 1: /* two-handed */
        f->drawer++;
        break;
    case 2: /* a bow: all of it (its second part is where a shield would be) */
        f->drawer = 0;
        break;
    }
    f->drawer &= 3;
}

/* The shield worn with `weapon` in hand: none with a two-handed weapon or a bow; with the hands, a one-handed weapon
   puts the shield a two-handed one put away back on */
static int shield_with(int weapon) {
    int shield = player_state.equipment[EQUIP_SHIELD];

    if (!one_handed(weapon)) {
        return 0;
    }
    if (shield == 0 && port_hands.enabled && port_hands_state.shield_away != 0) {
        return port_hands_state.shield_away;
    }
    return shield;
}

/* The figure with `value` in the box of `kind` (with a weapon, that weapon in hand) */
static void figure_with(int kind, int value, EqFigureSpec *f) {
    u8 worn[8];
    int weapon = player_state.weapon;

    memcpy(worn, player_state.equipment, sizeof worn);
    if (kind == EQK_WEAPON) {
        weapon = value;
        worn[EQUIP_SHIELD] = (u8)shield_with(weapon);
    } else if (is_worn_kind(kind)) {
        worn[worn_kinds[kind].equip] = (u8)value;
        if (kind == EQK_SHIELD && value != 0 && !one_handed(weapon)) {
            weapon = 0; /* (a shield takes a two-handed weapon off) */
        }
    }
    figure_for(weapon, worn, f);
}

/* ---- The boxes and the grid ---------------------------------------------------------------------------------- */

/* An item of `kind` with `value`, named and pictured */
static void describe(int kind, int value, EqItem *it) {
    int item = -1, spell = 0, i;

    it->kind = kind;
    it->value = value;
    it->picture = EQ_PICTURE_NONE;
    it->name[0] = 0;
    it->condition = it->length = it->count = -1;
    if (kind == EQK_WEAPON) {
        it->empty = value == 0;
        item = value > 0 && value < WEAPONS ? ITEM_WEAPON_FIRST + value : -1;
    } else if (is_worn_kind(kind)) {
        it->empty = value == worn_kinds[kind].first;
        item = !it->empty && value > 0 && value < WORN ? ITEM_WORN_FIRST + value : -1;
    } else if (kind == EQK_MAGIC) {
        it->empty = value == 0;
        spell = value;
    } else if (kind == EQK_ITEM) {
        it->empty = value <= 0;
        if (value > 0 && value < 150) {
            item = value;
            it->count = item_counts[value];
            it->category = category_of(value);
            it->usable = !(value >= ITEM_ARROW && value <= ITEM_WIDDAS_ARROW) /* (the game's menu won't use them) */
                         && !key_carried(value); /* (doors take them on their own) */
        }
    } else if (kind == EQK_CAST) {
        it->empty = value <= 0;
        spell = value;
        it->usable = value > 0 && value < SPELLS && castable_now(value);
    } else if (kind == EQK_SHORTCUT) {
        it->empty = value == 0;
        if (HOTKEY_TYPE(value) == HOTKEY_SPELL) {
            spell = HOTKEY_NUMBER(value);
        } else if (HOTKEY_TYPE(value) == HOTKEY_ITEM && HOTKEY_NUMBER(value) > 0 && HOTKEY_NUMBER(value) < 150) {
            item = HOTKEY_NUMBER(value);
            it->count = item_counts[item];
        }
    }
    if (item > 0) {
        decode((const u16 *)&item_name_defs[item], 0x30 / 2, it->name, EQ_NAME_SIZE);
        it->picture = item_name_defs[item].file_number;
        it->weight = item_name_defs[item].weight_tenths_of_pound;
    } else if (spell > 0 && spell < SPELLS) {
        decode((const u16 *)&fx_table[spell], 0x34 / 2, it->name, EQ_NAME_SIZE);
        it->picture = EQ_PICTURE_SPELL(spell);
        it->mp = fx_table[spell].mp_cost;
    }
    /* the numbers, as the game's equipment screen works them out for its panel (Menu_UpdateEquip): the three physical
       ones with what use has added, all of them by the item's condition */
    if (kind == EQK_WEAPON && value > 0 && value < WEAPONS) {
        const LevelRecord *record = &weapon_level_records[value];
        int row = record->level_index < 3 ? record->level_index : 2;
        const s16 *base = weapon_defs[value].attack_by_level[row].values;

        it->numbers_kind = EQ_ATTACK;
        for (i = 0; i < 9; i++) {
            it->numbers[i] = (short)(((i < 3 ? record->gained_values[i] : 0) + base[i]) * record->level / 100);
        }
        it->condition = record->level;
        it->length = (int)(weapon_defs[value].weapon_length_cm * 0.03281f * 10.0f);
    } else if (is_worn_kind(kind) && !it->empty && value > 0 && value < WORN) {
        const LevelRecord *record = &worn_item_level_records[value];

        it->numbers_kind = EQ_DEFENSE;
        for (i = 0; i < 9; i++) {
            it->numbers[i] =
                (short)(((i < 3 ? record->gained_values[i] : 0) + worn_defs[value].base_values[i]) * record->level / 100);
        }
        it->condition = record->level;
        for (i = 0; i < 6; i++) {
            it->resist[i] = (short)worn_defs[value].worn_ailment_defence[i];
            it->has_resist |= it->resist[i] != 0;
        }
    } else if (spell > 0 && spell < SPELLS && fx_table[spell].item_menu_magic == 0) {
        it->numbers_kind = EQ_ATTACK; /* (a spell cast in play: what it does, as the screen shows it) */
        for (i = 0; i < 9; i++) {
            it->numbers[i] = (short)fx_table[spell].hit_checks[0].strengths.unk00[i];
        }
    }
    figure_with(kind, value, &it->figure);
}

static int hotkey_held(void) {
    if (player_state.shortcut_type == HOTKEY_SPELL) {
        return HOTKEY_VALUE(HOTKEY_SPELL, player_state.shortcut);
    }
    if (player_state.shortcut_type == HOTKEY_ITEM && player_state.shortcut != 0) {
        return HOTKEY_VALUE(HOTKEY_ITEM, player_state.shortcut);
    }
    return 0;
}

static void add_box(EqGear *g, int kind, int slot, int value, int in_hand) {
    EqItem *it;

    if (g->box_count >= EQ_BOXES_MAX) {
        return;
    }
    it = &g->boxes[g->box_count++];
    memset(it, 0, sizeof *it);
    describe(kind, value, it);
    it->slot = slot;
    it->in_hand = in_hand;
}

/* A kind with the hands' slots: its HandKind, -1 none */
static int hand_kind(int kind) {
    return kind == EQK_WEAPON ? HAND_WEAPON : kind == EQK_MAGIC ? HAND_SPELL : kind == EQK_SHORTCUT ? HAND_HOTKEY : -1;
}

/* The boxes of a kind with slots: the hands' (the one in hand the game's own), or the game's one */
static void add_hand_boxes(EqGear *g, int kind, int held) {
    int hk = hand_kind(kind), slot;

    if (!g->hands) {
        add_box(g, kind, 0, held, 1);
        return;
    }
    for (slot = 0; slot < hand_slot_count(hk); slot++) {
        const Hand *hand = &port_hands_state.hands[hk];
        int in_hand = slot == hand->out;
        int value = in_hand ? held : hand->slots[slot];

        if (!hand_value_valid(hk, value)) {
            value = 0;
        }
        add_box(g, kind, slot, value, in_hand);
    }
}

static void add_choice(EqGear *g, int kind, int value) {
    EqItem *it;

    if (g->list_count >= EQ_LIST_MAX) {
        return;
    }
    it = &g->list[g->list_count++];
    memset(it, 0, sizeof *it);
    describe(kind, value, it);
}

static void read_list(EqGear *g, int kind) {
    int i;

    g->list_count = 0;
    if (kind == EQK_WEAPON) {
        for (i = 0; i < WEAPONS; i++) {
            if (weapon_owned(i)) {
                add_choice(g, kind, i);
            }
        }
    } else if (is_worn_kind(kind)) {
        for (i = worn_kinds[kind].first; i < worn_kinds[kind].first + worn_kinds[kind].count; i++) {
            if (worn_owned(kind, i)) {
                add_choice(g, kind, i);
            }
        }
    } else if (kind == EQK_MAGIC) {
        add_choice(g, kind, 0);
        for (i = 1; i < SPELLS; i++) {
            if (battle_spell(i)) {
                add_choice(g, kind, i);
            }
        }
    } else if (kind == EQK_ITEM) {
        for (i = 1; i < 150; i++) { /* (as Menu_LinkUseItems lists them, and the keys) */
            if (owned(i) || key_carried(i)) {
                add_choice(g, kind, i);
            }
        }
    } else if (kind == EQK_ARRANGE) {
        /* everything owned that may be arranged (Menu_BuildItemRings: item_counts, not LevelDef.state bit 1), each as
           its own kind, so its picture, numbers and words are as elsewhere */
        for (i = 1; i < ITEM_COUNT && g->list_count < EQ_LIST_MAX; i++) {
            int k, value, category;

            if (item_counts[i] == 0 || (item_name_defs[i].state & 2)) {
                continue;
            }
            if (i < ITEM_WEAPON_FIRST) {
                k = EQK_ITEM;
                value = i;
                category = category_of(i);
            } else if (i < ITEM_WORN_FIRST) {
                k = EQK_WEAPON;
                value = i - ITEM_WEAPON_FIRST;
                category = EQ_CATEGORY_WEAPONS;
            } else {
                value = i - ITEM_WORN_FIRST;
                for (k = EQK_SHIELD; k < EQK_AMULET && value >= worn_kinds[k].first + worn_kinds[k].count; k++) {
                }
                category = EQ_CATEGORY_SHIELDS + (k - EQK_SHIELD);
            }
            add_choice(g, k, value);
            g->list[g->list_count - 1].item = i;
            g->list[g->list_count - 1].category = category;
            g->list[g->list_count - 1].shown = item_name_defs[i].state & 1;
            g->list[g->list_count - 1].count = item_counts[i];
        }
    } else if (kind == EQK_CAST) {
        for (i = 1; i < SPELLS; i++) { /* (as Menu_BuildItemRings rings the castable spells) */
            if (menu_spell(i)) {
                add_choice(g, kind, i);
            }
        }
    } else if (kind == EQK_SHORTCUT) {
        add_choice(g, kind, 0);
        for (i = 1; i < 150; i++) {
            if (shortcut_item(i)) {
                add_choice(g, kind, HOTKEY_VALUE(HOTKEY_ITEM, i));
            }
        }
        for (i = 1; i < SPELLS; i++) {
            if (menu_spell(i)) {
                add_choice(g, kind, HOTKEY_VALUE(HOTKEY_SPELL, i));
            }
        }
    }
}

static void read_stats(EqStats *out) {
    int i;

    for (i = 0; i < 9; i++) {
        out->attack[i] = player_state.attack_stats.values[i];
        out->defense[i] = player_state.defence_stats.values[i];
    }
    for (i = 0; i < 6; i++) {
        out->resist[i] = (short)player_state.ailment_defence[i];
    }
    out->hp_max = player_state.hp_max;
    out->mp_max = player_state.mp_max;
    out->weight = player_state.weight;
    out->max_weight = player_state.max_weight;
}

/* The player's numbers were `value` equipped in the box of `kind` (a weapon in hand): worked out by the game's own
   Player_RecomputeStats on the player as it would be, and the player then put back as it was (Player_RecomputeStats
   and Player_SumWornBonuses change nothing but the player) */
static void stats_with(int kind, int value, EqStats *out) {
    PlayerState kept = player_state;

    if (kind == EQK_WEAPON) {
        player_state.weapon = (u8)value;
        player_state.equipment[EQUIP_SHIELD] = (u8)shield_with(value);
    } else if (is_worn_kind(kind)) {
        player_state.equipment[worn_kinds[kind].equip] = (u8)value;
        if (kind == EQK_SHIELD && value != 0 && !one_handed(player_state.weapon)) {
            player_state.weapon = 0;
        }
    }
    Player_RecomputeStats();
    read_stats(out);
    player_state = kept;
}

/* The game's description of an item or spell (message 500 + item, 900 + spell), on one line */
/* The keys' descriptions, for the US disc, which left them in Japanese (the Retranslation mod's fixed US text, without
   it); the four others have none on any disc */
static const char *const key_texts[ITEM_KEY_LAST - ITEM_KEY_FIRST + 1] = {
    "A key to the Ancient City, made by Zastari, Endless Keys.",
    "A key used by the soldiers of Heladin.",
    "A key that belonged to the old man who lives in the miners' graveyard.",
    "A key made by the Earth Folk.",
    "A key to the jail on the lowest level of the Ancient City.",
    "A magic key made by the Widda.",
    "An old key. You can sense a mysterious power within it.",
    [ITEM_KEY_LAST - ITEM_KEY_FIRST] = "A key handed down through the kings of the Forest Folk."
};

/* Text of the disc's that is mostly Japanese: its letters are not the Latin ones (0x08xx) */
static int is_japanese(const u16 *codes, int limit) {
    int latin = 0, other = 0, i;

    for (i = 0; i < limit && codes[i] != 0xFFFF && codes[i] != 0; i++) {
        if ((codes[i] & 0xFF00) == 0x0800) {
            latin++;
        } else if (codes[i] < 0x0800) {
            other++;
        }
    }
    return other > latin;
}

static void description(int kind, int value, char *out, int size) {
    int id = -1;
    s32 *table, entry;

    out[0] = 0;
    if (kind == EQK_WEAPON && value > 0 && value < WEAPONS) {
        id = MSG_ITEM_TEXT + ITEM_WEAPON_FIRST + value;
    } else if (is_worn_kind(kind) && value != worn_kinds[kind].first && value > 0 && value < WORN) {
        id = MSG_ITEM_TEXT + ITEM_WORN_FIRST + value;
    } else if ((kind == EQK_MAGIC || kind == EQK_CAST) && value > 0 && value < SPELLS) {
        id = MSG_MAGIC_TEXT + value;
    } else if (kind == EQK_ITEM && value > 0 && value < 150) {
        id = MSG_ITEM_TEXT + value;
    } else if (kind == EQK_SHORTCUT && value != 0) {
        id = HOTKEY_TYPE(value) == HOTKEY_SPELL ? MSG_MAGIC_TEXT + HOTKEY_NUMBER(value) : MSG_ITEM_TEXT + HOTKEY_NUMBER(value);
    }
    if (id < 0 || menu_heap == 0) {
        return;
    }
    table = (s32 *)Message_GetFontText(menu_heap);
    entry = table[id + 1];
    if (entry != 0) {
        const u16 *codes = (const u16 *)((char *)table + entry);

        if (kind == EQK_ITEM && value >= ITEM_KEY_FIRST && value <= ITEM_KEY_LAST && is_japanese(codes, 0x400)) {
            if (key_texts[value - ITEM_KEY_FIRST] != NULL) {
                snprintf(out, size, "%s", key_texts[value - ITEM_KEY_FIRST]);
            }
            return;
        }
        decode(codes, 0x400, out, size);
    }
}

void equipment_gear_read(EqGear *g, int list_kind, int list_slot, int focus_kind, int focus_value, int compare,
                         int status) {
    int k;

    memset(g, 0, offsetof(EqGear, list));
    g->valid = 1;
    g->hands = port_hands.enabled != 0;
    add_hand_boxes(g, EQK_WEAPON, player_state.weapon);
    for (k = EQK_SHIELD; k <= EQK_AMULET; k++) {
        int worn = player_state.equipment[worn_kinds[k].equip];

        if (k == EQK_SHIELD && g->hands && worn == 0 && port_hands_state.shield_away != 0) {
            add_box(g, k, 0, port_hands_state.shield_away, 0);
            g->boxes[g->box_count - 1].away = 1; /* (put away by a two-handed weapon: comes back with a one-handed) */
            figure_for(player_state.weapon, player_state.equipment, &g->boxes[g->box_count - 1].figure); /* (as now) */
        } else {
            add_box(g, k, 0, worn, 1);
        }
    }
    add_hand_boxes(g, EQK_MAGIC, player_state.equipped_magic);
    add_hand_boxes(g, EQK_SHORTCUT, hotkey_held());
    figure_for(player_state.weapon, player_state.equipment, &g->now);
    g->weight = player_state.weight;
    g->max_weight = player_state.max_weight;
    g->hp = player_state.hp_now;
    g->hp_max = player_state.hp_max;
    g->mp = player_state.mp_now;
    g->mp_max = player_state.mp_max;
    read_stats(&g->stats);
    g->gold = player_state.gold;
    g->magic_gauge_full = player_state.magic_gauge >= 5000;
    equipment_records_read(&g->records);
    if (status) {
        g->game_seconds = PlayTime_ToSeconds(current_play_time); /* (kept up to date by records.c) */
        g->status_valid = port_stats_sample(&g->status); /* (works with the extended stats off too) */
    }
    g->focus.kind = focus_kind;
    g->focus.value = focus_value;
    if (focus_kind >= 0 && focus_kind < EQK_COUNT) {
        description(focus_kind, focus_value, g->focus.text, EQ_TEXT_SIZE);
        if (focus_kind == EQK_ITEM) {
            g->focus.line_count = equipment_item_effects(focus_value, g->focus.lines, EQ_LINES);
        }
        if (compare && (focus_kind == EQK_WEAPON || is_worn_kind(focus_kind))) {
            stats_with(focus_kind, focus_value, &g->focus.after);
            g->focus.has_after = 1;
        }
    }
    g->list_kind = list_kind;
    g->list_slot = list_slot;
    g->list_count = 0;
    if (list_kind >= 0 && list_kind < EQK_COUNT) {
        read_list(g, list_kind);
    }
}

/* ---- Equipping ----------------------------------------------------------------------------------------------- */

static void cap_hp_mp(void) {
    if (player_state.hp_max < player_state.hp_now) {
        player_state.hp_now = player_state.hp_max;
    }
    if (player_state.mp_now > player_state.mp_max) {
        player_state.mp_now = player_state.mp_max;
    }
}

/* What the game does after its menu has changed what is held (GameLoop_OpenRequestedMenu), and the numbers again */
static void after_change(int old_weapon, int old_magic, int old_type, int old_shortcut) {
    Player_RecomputeStats();
    cap_hp_mp();
    if (player_state.weapon != old_weapon) {
        player_state.power_gauge = 0;
    }
    if (player_state.equipped_magic != 0 && player_state.equipped_magic != old_magic) {
        player_state.charging_magic = player_state.equipped_magic;
        player_state.magic_gauge = 0;
    } else if (player_state.shortcut_type == HOTKEY_SPELL &&
               (player_state.shortcut_type != old_type || player_state.shortcut != old_shortcut)) {
        player_state.magic_gauge = 0;
        player_state.charging_magic = player_state.shortcut;
    } else if (player_state.weapon != old_weapon) {
        const PlayerItemDef *def = &weapon_defs[player_state.weapon];

        if (def->action_handler_index != 2) {
            if (def->first_magic_id != 0xFFFF) {
                player_state.magic_gauge = 0;
                player_state.charging_magic = def->first_magic_id;
            } else if (def->second_magic_id != 0xFFFF && weapon_level_records[player_state.weapon].level_index + 1 == 3) {
                player_state.magic_gauge = 0;
                player_state.charging_magic = def->second_magic_id;
            }
        }
    }
    game_status.bit14 = TRUE; /* (the arm models loaded again by the game, when it can) */
    if (port_hands.enabled) {
        Hands_FollowGame();
    }
}

/* The game holds `value` in the kind's hand, as its equipment screen's Cross does it */
static void hold(int kind, int value) {
    if (kind == EQK_WEAPON) {
        int shield = player_state.equipment[EQUIP_SHIELD];

        player_state.weapon = (u8)value;
        if (!one_handed(value) && shield != ITEM_WORN_INDEX(ITEM_SHIELD_NONE)) {
            if (port_hands.enabled) {
                port_hands_state.shield_away = shield; /* (the hands' swap: put away, back on with a one-handed) */
            }
            player_state.equipment[EQUIP_SHIELD] = ITEM_WORN_INDEX(ITEM_SHIELD_NONE);
        } else if (one_handed(value) && shield == ITEM_WORN_INDEX(ITEM_SHIELD_NONE) && port_hands.enabled &&
                   port_hands_state.shield_away != 0 && worn_owned(EQK_SHIELD, port_hands_state.shield_away)) {
            player_state.equipment[EQUIP_SHIELD] = (u8)port_hands_state.shield_away;
            port_hands_state.shield_away = 0;
        }
    } else if (kind == EQK_MAGIC) {
        player_state.equipped_magic = (u8)value;
    } else if (kind == EQK_SHORTCUT) {
        player_state.shortcut_type = (u8)HOTKEY_TYPE(value);
        player_state.shortcut = (u16)HOTKEY_NUMBER(value);
    }
}

static int may_go(int kind, int value) {
    if (kind == EQK_WEAPON) {
        return weapon_owned(value);
    }
    if (is_worn_kind(kind)) {
        return worn_owned(kind, value);
    }
    if (kind == EQK_MAGIC) {
        return value == 0 || battle_spell(value);
    }
    if (kind == EQK_SHORTCUT) {
        return value == 0 || shortcut_usable(value);
    }
    return 0;
}

int equipment_put(int kind, int slot, int value) {
    int old_weapon = player_state.weapon, old_magic = player_state.equipped_magic;
    int old_type = player_state.shortcut_type, old_shortcut = player_state.shortcut;
    int hk = hand_kind(kind);

    if (kind < 0 || kind >= EQK_COUNT || !may_go(kind, value)) {
        return 0;
    }
    if (is_worn_kind(kind)) {
        player_state.equipment[worn_kinds[kind].equip] = (u8)value;
        if (kind == EQK_SHIELD) {
            if (port_hands.enabled) {
                port_hands_state.shield_away = 0; /* (a shield chosen is the one worn) */
            }
            if (value != ITEM_WORN_INDEX(ITEM_SHIELD_NONE) && !one_handed(player_state.weapon)) {
                player_state.weapon = 0; /* (a shield takes a two-handed weapon off, as the game's menu does) */
            }
        }
    } else if (hk >= 0 && port_hands.enabled && slot >= 0 && slot < hand_slot_count(hk) &&
               slot != port_hands_state.hands[hk].out) {
        /* another of the hands' slots than the one in hand */
        Hand *hand = &port_hands_state.hands[hk];

        switch (hand_put(hand, (HandKind)hk, slot, value)) {
        case HAND_PUT_KEEP:
            hand->slots[slot] = value;
            port_hands_changed();
            return 1;
        case HAND_PUT_ELSEWHERE: {
            /* another slot has it already: the two slots change places. When that one is the slot in hand, the game
               holds this slot's (which the hands then follow) */
            int other, mine = hand->slots[slot];

            for (other = 0; other < hand_slot_count(hk) && (other == slot || hand->slots[other] != value); other++) {
            }
            if (other == hand->out) {
                hold(kind, mine);
                after_change(old_weapon, old_magic, old_type, old_shortcut);
            } else if (other < hand_slot_count(hk)) {
                hand->slots[other] = mine;
            }
            hand->slots[slot] = value;
            port_hands_changed();
            return 1;
        }
        case HAND_PUT_EQUIP:
            break;
        case HAND_PUT_NOTHING: /* (there already) */
        default:
            return 0;
        }
        hold(kind, value);
    } else {
        hold(kind, value);
    }
    after_change(old_weapon, old_magic, old_type, old_shortcut);
    return 1;
}

/* The game's picture of an item (its file number: menu/select2/iNNNN.mod); 0 out of range. The table's numbers do not
   change once the game is loaded, so the page may ask from its own thread */
int equipment_item_picture(int item) {
    return item > 0 && item < 380 ? (int)item_name_defs[item].file_number : 0;
}

int equipment_use_item(int item) {
    if (item <= 0 || item >= 150 || !owned(item) || (item >= ITEM_ARROW && item <= ITEM_WIDDAS_ARROW)) {
        return 0;
    }
    /* as the game's Use Item screen's Cross: Player_UseItem uses it on the next frame of play (a map opens its map) */
    game_status.bit6 = TRUE;
    game_status.item_to_use = (u8)item;
    return 1;
}

int equipment_toggle_shown(int item) {
    int old_weapon = player_state.weapon, old_magic = player_state.equipped_magic;
    int old_type = player_state.shortcut_type, old_shortcut = player_state.shortcut;
    int k;

    if (item <= 0 || item >= ITEM_COUNT || item_counts[item] == 0 || (item_name_defs[item].state & 2)) {
        return 0;
    }
    /* as the game's Arrange screen's Cross (Menu_UpdateVisibleItem): the bit turned over; what is hidden comes off */
    item_name_defs[item].state ^= 1;
    if (item_name_defs[item].state & 1) {
        return 1;
    }
    if (item >= ITEM_WEAPON_FIRST && item < ITEM_WORN_FIRST && item == player_state.weapon + ITEM_WEAPON_FIRST) {
        player_state.weapon = 0;
    } else if (item >= ITEM_WORN_FIRST) {
        for (k = EQK_SHIELD; k <= EQK_AMULET; k++) {
            if (item == player_state.equipment[worn_kinds[k].equip] + ITEM_WORN_FIRST) {
                player_state.equipment[worn_kinds[k].equip] = (u8)worn_kinds[k].first;
            }
        }
        if (port_hands.enabled && port_hands_state.shield_away == item - ITEM_WORN_FIRST) {
            port_hands_state.shield_away = 0;
        }
    } else if (player_state.shortcut_type == HOTKEY_ITEM && item == player_state.shortcut) {
        player_state.shortcut_type = 0;
        player_state.shortcut = 0;
    }
    after_change(old_weapon, old_magic, old_type, old_shortcut); /* (the numbers, the arm models; the hands follow) */
    return 1;
}

int equipment_cast(int spell) {
    int cast;

    if (spell <= 0 || spell >= SPELLS || !castable_now(spell)) {
        return 0;
    }
    /* as the game does once its menu has closed (GameLoop_OpenRequestedMenu) */
    game_status.magic_to_cast = (u8)spell;
    cast = Player_CastMagic(spell);
    game_status.magic_to_cast = 0;
    return cast;
}

void equipment_play_sound(int sound) {
    if (sound >= 0 && sound <= 3) {
        Sound_PlayMenu(sound);
    }
}

void equipment_hold(int page_open) {
    int hold_now;

    if (__atomic_load_n(&returning, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&returned_vblank, port_vblank_count(), __ATOMIC_RELEASE);
        __atomic_store_n(&returning, 0, __ATOMIC_RELEASE);
    }
    if (game_status.player_control != 0 && !game_status.paused && !game_status.bit9) {
        play_vblank = port_vblank_count();
    }
    hold_now = page_open && !game_status.bit9;
    if (hold_now && held_bits == 0) {
        held_bits = HOLD_BITS & ~game_status.update_hold_flags;
        game_status.update_hold_flags |= held_bits;
        held_bits |= 0x100; /* (marks the hold as taken, even when every bit was set already) */
    } else if (!hold_now && held_bits != 0) {
        game_status.update_hold_flags &= ~(held_bits & HOLD_BITS);
        held_bits = 0;
        map_draw_state.hud_shown = 1; /* (the HUD back) */
    }
    if (held_bits != 0) {
        /* the HUD hidden while a page is open, as the game's own menu hides it: the game's HUD, the extended stats'
           bar and the hands' cross all draw only with hud_shown (no hooks: Holyland's modding/hookable.txt) */
        map_draw_state.hud_shown = 0;
        hud_kept_off = 0; /* (the page has it now) */
    } else if (hud_kept_off && !game_status.bit2) {
        hud_kept_off = 0; /* (the game's own menu is over, and no page came in its place) */
        map_draw_state.hud_shown = 1;
    }
}

/* ---- The game's menu --------------------------------------------------------------------------------------------- */
/* The game opens its menu when its menu button is pressed in play: Player_Update sees it in the frame's presses
   (pad_state[1] & menu_button) and sets game_status.bit2, and GameLoop runs the menu at the frame's end. With the
   "replace_menu" setting the press is taken out of the frame's presses first (HL_EVENT_FRAME comes after the pad is
   read, before Player_Update), when the game would have opened its menu, and the page asked for the mod's main menu.

   The main menu's System sets bit2 itself, and the game's menu opens straight on its System screen: Menu_Start makes
   Menu_OpenMain the menu's screen, and its hook (equipment_menu_install) puts Menu_UpdateSystem in its place, as
   Menu_UpdateMain's Cross on System and Menu_OpenChosenScreen would. System's Back (and nothing else but the title)
   comes to Menu_OpenMain again: the mod's main menu then opens over the game's, on System, and the game's leaves
   under it, as its Circle does (main_menu_state 3). Without the hook (a Holyland before v0.4) the game's menu opens
   on its main menu, its cursor on System (main_menu_line 6: Menu_Run does not reset it). */
extern s8 main_menu_line;
extern u16 pad_state[];
extern u16 menu_button, action_button;
extern void *menu_screen_handler;
extern f32 pulse_sprite_alpha;
extern char pulse_sprite_falling;
extern s8 pulse_value_falling;
extern s8 system_screen_state;
extern s8 main_menu_state;
extern s8 menu_input_enabled;
static int menu_asked;       /* (atomic) the page is to open its main menu */
static int game_menu_wanted; /* (atomic) the page chose the game's own screen: its main menu line (GAME_...) */
static int direct;           /* the game's menu is to open on that line's screen */
static int from_page;        /* that screen was opened from the page: its Back comes back to the page */
static void (*open_main)(void);
static void *update_system; /* Menu_UpdateSystem */

/* The game's menu's screen while the page opens over it, on its Back: nothing drawn but the menu's backdrop (the world,
   held), so that neither the world nor the HUD shows between the two. Once the page is there, or when it has not come,
   the main menu leaves before it shows (its parts are faded out: Menu_UpdateMain's state 3 ends the menu in one frame) */
static int wait_frames;

static void menu_wait_page(void) {
    if (++wait_frames == 2) { /* (the game's screen is gone from both of its frame buffers) */
        __atomic_store_n(&menu_asked, EQ_ASKED_BACK, __ATOMIC_RELEASE);
    }
    if (!equipment_page_is_open() && wait_frames < 60) {
        return;
    }
    open_main();
    main_menu_line = 0;
    main_menu_state = 3;
    menu_input_enabled = 0;
}

static void menu_open_main(void) {
    open_main();
    if (direct == EQ_GAME_RECOLLECTION) {
        /* the main menu goes on to the Recollection before it shows, as if chosen (its parts are faded out:
           Menu_UpdateMain's state 2 opens the line's screen in one frame, its people's models read) */
        direct = 0;
        from_page = 1;
        main_menu_line = EQ_GAME_RECOLLECTION;
        main_menu_state = 2;
        menu_input_enabled = 0;
    } else if (direct && update_system != NULL) {
        direct = 0;
        from_page = 1;
        main_menu_line = 0;
        pulse_sprite_alpha = 128.0f;
        pulse_sprite_falling = 0;
        pulse_value_falling = 0;
        system_screen_state = 0; /* (fading in) */
        menu_screen_handler = update_system;
    } else if (from_page) {
        from_page = 0;
        if (!game_status.bit9) { /* (not on the way to the title, from System's Quit) */
            /* System's (the Recollection's) Back: the page's main menu opens over the game's, which then leaves */
            wait_frames = 0;
            equipment_read_for_menu();
            menu_screen_handler = (void *)menu_wait_page;
            __atomic_store_n(&returning, 1, __ATOMIC_RELEASE);
        }
    }
}

int equipment_menu_install(void) {
    update_system = equipment_api->symbol("Menu_UpdateSystem");
    return update_system != NULL &&
           equipment_api->hook(equipment_mod, "Menu_OpenMain", (void *)menu_open_main, (void **)&open_main);
}

int equipment_menu_asked(void) {
    return __atomic_exchange_n(&menu_asked, 0, __ATOMIC_ACQ_REL);
}

void equipment_open_game_menu(int line) {
    __atomic_store_n(&game_menu_wanted, line, __ATOMIC_RELEASE);
}

void equipment_menu_frame(void) {
    int playing = game_status.player_control != 0 && !game_status.bit9 && !(game_status.update_hold_flags & 1) &&
                  player_state.death_timer == 0 && !game_status.bit6 && game_status.item_use_cooldown <= 0;

    if (held_bits != 0) {
        return; /* (a page is open, or its close is not through yet) */
    }
    if (menu_button != 0 && (pad_state[1] & menu_button) && !(pad_state[1] & action_button) && playing &&
        equipment_api->setting(equipment_mod, "replace_menu")) {
        pad_state[1] &= (u16)~menu_button;
        __atomic_store_n(&menu_asked, 1, __ATOMIC_RELEASE);
    }
    int line = __atomic_exchange_n(&game_menu_wanted, 0, __ATOMIC_ACQ_REL);
    if (line != 0) {
        if (game_status.player_control != 0 && !game_status.bit9) {
            main_menu_line = (s8)line;
            direct = open_main != NULL ? line : 0;
            map_draw_state.hud_shown = 0; /* (this frame is drawn before the menu opens) */
            hud_kept_off = 1;
            game_status.bit2 = TRUE; /* (as the menu button sets it: GameLoop runs the menu at this frame's end) */
        }
    }
}
