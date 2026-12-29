/* The equipment mod's plugin: a new Equipment page on its own key (mod.json's "open"), in the player menu's RmlUi
   context: boxes for what is worn and held, with the game's own pictures of the items; a grid of what may go in a
   box; and the player's figure in what they wear, drawn by the mod itself from the equipment screen's own models
   (menu/equip/iNNNN.mod, posed by menu/equip/aNNN.mi2: figure.cpp).

   Two threads, as the journal's:
   - the game's (gear.c): each game frame, what is worn and held read from the game (and from the port's hands, the
     weapon swap's slots) into an EqGear for the page, with the grid the page asks for; what the page equips, done as
     the game's equipment screen does it; the world held while the page is open;
   - the menus' (equipment_ui.cpp, figure.cpp): the page; the figure and the pictures read and drawn on a worker.
   plugin.cpp is what Holyland calls (holyland_mod.h) and passes things between the two. */
#ifndef EQUIPMENT_H
#define EQUIPMENT_H

#include "holyland_mod.h"
#include "port/stats.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const HlApi *equipment_api;
extern HlMod *equipment_mod;

/* The figure's pieces: what the equipment screen loads, as the model file numbers of menu/equip/iNNNN.mod */
enum { EQF_WEAPON, EQF_SHIELD, EQF_HELM, EQF_ARMOR, EQF_GAUNTLET, EQF_BOOT, EQF_COUNT };

/* The figure as the game's equipment screen would show it (Menu_UpdateEquip, Menu_SetWornModelNames) */
typedef struct {
    int files[EQF_COUNT]; /* each piece's model file number (the "None" items' are the bare body's) */
    int motion;           /* menu/equip/aNNN.mi2: the weapon's stance, with the shield's (0 to 19) */
    int drawer;           /* which pieces are left out: 0 none, 1 the shield, 2 the weapon, 3 both (pool_slot_drawers) */
} EqFigureSpec;

/* What goes in a box */
typedef enum {
    EQK_WEAPON, EQK_SHIELD, EQK_HELM, EQK_ARMOR, EQK_GAUNTLET, EQK_BOOT, EQK_RING, EQK_BRACELET, EQK_AMULET,
    EQK_MAGIC, EQK_SHORTCUT,
    EQK_ITEM, /* the Items page: a carried item to use (its item number) */
    EQK_CAST, /* the Magic page: a spell to cast from the menu (its number) */
    EQK_ARRANGE, /* the Arrange page's list (its choices keep their own kind: an item, a weapon, a worn one) */
    EQK_COUNT
} EqKind;

/* The Items page's categories: the port's own (its patched ui/menu_screens.c, Menu_UseCategoryOf), by what using
   the item does (ItemCommonDef.type), the arrows apart */
enum {
    EQ_CATEGORY_CONSUMABLES, EQ_CATEGORY_WANDS, EQ_CATEGORY_KEYS, EQ_CATEGORY_SPECIAL, EQ_CATEGORY_MAPS,
    EQ_CATEGORY_ARROWS, EQ_CATEGORY_OTHER, EQ_CATEGORY_COUNT
};

/* The Arrange page's categories: the Items page's, then one for each kind of equipment */
enum {
    EQ_CATEGORY_WEAPONS = EQ_CATEGORY_COUNT, EQ_CATEGORY_SHIELDS, EQ_CATEGORY_HELMS, EQ_CATEGORY_ARMOR,
    EQ_CATEGORY_GAUNTLETS, EQ_CATEGORY_BOOTS, EQ_CATEGORY_RINGS, EQ_CATEGORY_BRACELETS, EQ_CATEGORY_AMULETS,
    EQ_ARRANGE_CATEGORY_COUNT
};

#define EQ_LINES 6
#define EQ_LINE_SIZE 96

/* A picture: the item's of menu/select2 (its file number), or a spell's of menu/select */
#define EQ_PICTURE_NONE (-1)
#define EQ_PICTURE_SPELL(spell) (100000 + (spell))
/* a picture as a ghost: grey and very light (an empty box's sign of what goes in it) */
/* The game's buttons of its main and System menus (menu/menu.tmx's word pictures: Item, Magic, ... System), by
   their block in menu.tmx; LIT as the game draws the one the cursor is on */
#define EQ_PICTURE_LABEL(block) (300000 + (block))
#define EQ_PICTURE_LABEL_LIT(block) (300100 + (block))
#define EQ_PICTURE_GHOST 0x1000000

#define EQ_NAME_SIZE 64

/* A box of the page, or a choice of the grid */
typedef struct {
    int kind;         /* EqKind */
    int slot;         /* its slot of the kind: the weapon's, magic's and shortcut's with the hands (0 the first) */
    int value;        /* the game's number: PlayerState.weapon's, equipment's, a spell's; a shortcut HOTKEY_VALUE */
    int empty;        /* nothing there (its "None") */
    int in_hand;      /* the slot the game holds, of the hands' slots */
    int away;         /* the shield a two-handed weapon put away (hands) */
    int picture;      /* EQ_PICTURE_* or a file number */
    int weight;       /* tenths of a pound */
    int mp;           /* a spell's MP */
    int count;        /* how many are carried (a shortcut's item, an item); -1 not counted */
    int category;     /* an item's EQ_CATEGORY_* (on the Arrange page, the equipment's too) */
    int item;         /* the Arrange page: its item number (1 to 379) */
    int shown;        /* the Arrange page: shown in the other menus (LevelDef.state bit 0: the game's orange dot) */
    int usable;       /* an item: may be used from the page (not an arrow); a spell: may be cast now (MP, gauge) */
    char name[EQ_NAME_SIZE];
    EqFigureSpec figure; /* the figure with it: a weapon in hand, a piece worn */
    int numbers_kind;    /* what numbers[] are: 0 none, EQ_ATTACK (a weapon, a spell), EQ_DEFENSE (what is worn) */
    short numbers[9];    /* Slash, Hit, Stab, Fire, Earth, Wind, Water, Light, Dark, as the game's screen shows them */
    int condition;       /* a weapon's or worn item's condition, percent (LevelRecord.level); -1 none */
    int length;          /* a weapon's length, tenths of a foot; -1 none */
    int has_resist;      /* resist[] has something (what is worn) */
    short resist[6];     /* percent off each ailment while worn (LevelRecordDef.worn_ailment_defence): poison,
                            paralysis, darkness, curse, slow, magic seal */
} EqItem;

#define EQ_ATTACK 1
#define EQ_DEFENSE 2

/* The player's numbers (PlayerState, after Player_RecomputeStats) */
typedef struct {
    short attack[9], defense[9];
    short resist[6];     /* percent off each ailment (PlayerState.ailment_defence) */
    int hp_max, mp_max, weight, max_weight; /* weights in tenths of a pound */
} EqStats;

#define EQ_TEXT_SIZE 512

/* What the page has focused: its description, and the player with it equipped */
typedef struct {
    int kind, value;     /* what it is (EqKind and value); kind -1: nothing */
    char text[EQ_TEXT_SIZE]; /* the game's description of it (messages 500 on for items, 900 on for spells); "" none */
    char lines[EQ_LINES][EQ_LINE_SIZE]; /* an item: what using it does (items_text.c) */
    int line_count;
    int has_after;       /* `after` is worked out */
    EqStats after;       /* the player's numbers were it equipped (a weapon in hand) */
} EqFocus;

/* What the player has done in this game (records.c), kept with each save */
typedef struct {
    unsigned long long play_vblanks; /* in play: not in a menu, paused or held by a page (kept, not shown) */
    double distance;                 /* world units over the ground (the player is 230 tall) */
    int kills, hits_dealt, hits_taken, spells_cast, items_used;
    long long damage_dealt, damage_taken;
} EqRecords;

#define EQ_BOXES_MAX 24
#define EQ_LIST_MAX 384 /* (every item, ITEM_COUNT, with "None": the Arrange page lists all that are carried) */

/* What the game has, each game frame (gear.c), for the page */
typedef struct {
    int valid;          /* read at least once in play */
    int hands;          /* the port's hands (the weapon swap) are on: two weapons, two spells, five shortcuts */
    int box_count;
    EqItem boxes[EQ_BOXES_MAX]; /* the weapons, shield, helm, armor, gauntlets, boots, ring, bracelet, amulet, magic,
                                   shortcuts, in that order */
    EqFigureSpec now;   /* the figure as worn now */
    int weight, max_weight; /* tenths of a pound */
    int hp, hp_max, mp, mp_max;
    EqStats stats;      /* the player's numbers now */
    int status_valid;   /* the Status page's below were read (equipment_gear_read's `status`) */
    PortStatsSnapshot status; /* the port's extended stats' reading of the player (port_stats_sample) */
    EqRecords records;
    int game_seconds;   /* the game's own play time, as its saves show it (menus included; only Pause stops it); with
                           the Status page's */
    int gold;
    int magic_gauge_full;   /* the magic gauge is full: a spell may be cast (Menu_UpdateCastSpell's test) */
    EqFocus focus;      /* what the page asked about (equipment_gear_read's focus) */
    int list_kind, list_slot; /* the grid the page asked for, -1 none */
    int list_count;
    EqItem list[EQ_LIST_MAX];  /* what may go in that box, "None" first */
} EqGear;

/* (gear.c, the game's thread) each game frame: the gear read, with the grid of `list_kind` (-1 none), and the focused
   item's description (`focus_kind` -1: none) and, with `compare`, the player's numbers with it equipped */
void equipment_gear_read(EqGear *out, int list_kind, int list_slot, int focus_kind, int focus_value, int compare,
                         int status);

/* (gear.c, the game's thread) what the Items and Magic pages choose, as the game's menu would do it once it closes:
   the item used (game_status.bit6, item_to_use: Player_UseItem uses it), the spell cast (Player_CastMagic). Called
   once the world is let go of. 0 when it cannot be (an arrow; not the MP or a full gauge) */
int equipment_use_item(int item);
/* The Arrange page's choice: `item` shown in the other menus or not, as the game's Arrange screen does it (what is
   hidden is taken off when worn or held) */
int equipment_toggle_shown(int item);
int equipment_cast(int spell);

/* (items_text.c) what using a carried item does, in words: how many lines */
int equipment_item_effects(int item, char lines[][EQ_LINE_SIZE], int most);

/* (records.c, the game's thread) */
int equipment_menu_install(void); /* (hl_mod_init) the main menu's System straight to the game's System: 0 when not */
int equipment_records_install(void); /* the hooks (hl_mod_init): 0 when some could not be made */
void equipment_records_frame(void);  /* each game frame */
void equipment_records_read(EqRecords *out);
void equipment_records_new_game(void);
void equipment_records_save(const char *key, int writing); /* a save written or loaded (HlSave's key) */
/* (gear.c) `value` put in the box of `kind` and `slot`, as the game's equipment screen and the hands would put it;
   0 when it cannot go there */
int equipment_put(int kind, int slot, int value);
void equipment_hold(int page_open);
int equipment_item_picture(int item); /* the game's picture of an item (its file number), 0: none; any thread */

/* (gear.c) The game's menu: its button opens the mod's main menu in its place (the "replace_menu" setting), and the
   main menu's System opens the game's own, on its System line */
/* (any thread) once each time: 1 when the game's menu button asked for the menu, EQ_ASKED_BACK when the Back of the
   game's own screen did (the page opens without a sound: the Back had its own) */
#define EQ_ASKED_BACK 2
int equipment_menu_asked(void);
int equipment_page_is_open(void);   /* (plugin.cpp, any thread) */
void equipment_read_for_menu(void); /* (plugin.cpp, the game's thread) what the main menu shows, read before it opens */
int equipment_over_menu(void);      /* (any thread) 1 while the page is open over the game's own menu, about to leave */
/* (any thread) the game's own menu, opened on that line's screen once the page has closed; its Back opens the page's
   main menu again */
#define EQ_GAME_RECOLLECTION 4 /* (the game's main menu lines) */
#define EQ_GAME_SYSTEM 6
void equipment_open_game_menu(int line);
void equipment_menu_frame(void);    /* (the game's thread) each game frame, after equipment_hold */
int equipment_in_play(void); /* 1 while the game is in play (not at the title, in its own menus or paused) */

/* (gear.c, the game's thread) one of the game's menu sounds (Sound_PlayMenu) */
#define EQ_SOUND_CHOOSE 0
#define EQ_SOUND_MOVE 1
#define EQ_SOUND_BACK 2
#define EQ_SOUND_REFUSED 3
void equipment_play_sound(int sound);

void equipment_log(const char *format, ...);

#ifdef __cplusplus
}
#endif

#endif
