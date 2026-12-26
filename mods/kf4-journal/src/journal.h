/* The journal mod's plugin: a Journal (Bestiary, Recollection, Chronicle) in the player menu's look (journal_ui.cpp),
   with the model of the chosen entry drawn by the game (journal_model.c) in a window of the page. plugin.c is what
   Holyland calls (holyland_mod.h): it hands the events and hooks to the parts.

   The bestiary's record (journal.c): which enemy types were seen and how many of each were killed, kept with each
   save (the mod's data folder: save<N>.txt, quick_<file>.txt, live.txt). On the game's thread, but for the page. */
#ifndef JOURNAL_H
#define JOURNAL_H

#include "holyland_mod.h"

#ifdef __cplusplus
extern "C" {
#endif

#define JOURNAL_TYPES 256

/* What the page wants the game to draw (written by the page, read by game/journal_model.c each frame) */
typedef struct {
    int active;          /* the journal is open: the world is held and the screen is the page's */
    int type;            /* the chr.prm type whose model to show, -1: none */
    float yaw;           /* the model's turn, radians */
    float x0, y0, x1, y1; /* the model's window on the screen, as fractions of the window (0..1) */
    float window_aspect; /* the window's width / height */
    float zoom;          /* the entry's: above 1 nearer, below 1 farther (journal.json's "zoom" times its tuning's) */
    float x, y;          /* the model moved, in the window's heights (x to the right, y up): its tuning */
    float tilt;          /* radians: above 0 its top leans toward the camera */
    int motion;          /* the chr.prm animation slot to play (0..31), -1: the first the model has */
    int light_map, light_block; /* lit as in that map (its light block), light_map -1: the studio's own light */
    float tint[3];       /* the studio's lights in this colour (1, 1, 1 their own), when no map's light is used */
    int window_shown;    /* the page has the model's window (x0 .. y1) on screen: not on the Chronicle */
    unsigned box_frames; /* (written by the game) frames it has drawn the model's box: the page's shade leaves the box
                            to the game once it does */
    int motion_step;     /* (the tuning keys) +1 / -1: the next or the last of the model's animations; 0 once taken */
    /* written by the game: the animation playing, and its place among the model's different animations */
    int motion_now, motion_position, motion_count;
} PortJournalView;
extern PortJournalView port_journal_view;

/* The bestiary's record */
typedef struct {
    unsigned char seen[JOURNAL_TYPES];
    unsigned short killed[JOURNAL_TYPES];
    unsigned char dropped[JOURNAL_TYPES]; /* bit 0: its first drop has been dropped, bit 1: its second */
} PortBestiary;
extern PortBestiary port_bestiary;

/* Holyland's API and this mod (plugin.c) */
extern const HlApi *journal_api;
extern HlMod *journal_mod;
#define journal_log(...) journal_api->log(journal_mod, __VA_ARGS__)

/* (plugin.c's hooks) a blow landed between the player and an enemy of the type; one was killed by the player */
void port_journal_seen(int type);
void port_journal_killed(int type);
/* (plugin.c's hooks) an enemy of the type dropped its first (0) or second (1) item */
void port_journal_dropped(int type, int which);
/* (HL_EVENT_SAVE_*) the record kept with the save of that key ("save1", "quick_<file>"), or brought back from it */
void port_journal_save(const char *key, int writing);
/* (journal_model.c, each frame of play) a new game began: the record is emptied */
void port_journal_new_game(void);
void port_journal_install(void); /* (hl_mod_init) the copy of the record that save states hold (state_copy.h) */
/* (HL_EVENT_TITLE) the title was reached: the next game may be a new one */
void port_journal_title(void);

/* (journal_model.c) the page's model window, each game frame and at its end (plugin.c's events) */
int JournalModel_Alloc(void); /* its buffers in game RAM: 0 when there is no room */
void JournalModel_TakeInput(void);
void JournalModel_Draw(void);
/* The bestiary's entries, in the list's order: the mods' journal.json (api->find_file), else every type that gives
   experience, unnamed. Read once, at the first call. */
typedef struct {
    int type;
    char name[64];
    char name_jp[128];
    char text[1600];
    float zoom;          /* 1: the model framed by its own size */
    int light_map, light_block; /* lit by that map's light block (journal.json's "light": [map, block]), -1: the studio's */
    int record_map, record;     /* journal.json's "record": [map, record]: shown by that map record's own model, with
                                   that map's textures (the Greater Vomi, a face in the mountain), -1: its own */
} PortBestiaryEntry;
/* (game/journal_model.c) the map record standing for the type in the bestiary: 1 with it, 0 none */
int port_journal_type_record(int type, int *map, int *record);
int port_journal_entries(const PortBestiaryEntry **entries);
/* journal.json's "people": the People tab's order by Recollection page (pages left out follow, in page order). A page
   may be given as {"page": 31, "object": [map, object], "light": [map, block]}: a person with no character model
   (chr.prm's 0xFFFF) shown by that map object's model (Serrak's statue), lit by that map's light block; or with
   "light": [red, green, blue], the studio's lights in that colour (1, 1, 1 as they are) */
int port_journal_people(const int **pages);
/* (game/journal_model.c) the map object standing for the person of type 100 + page: 1 with it, 0 none */
int port_journal_person_object(int type, int *map, int *object);
/* (the page) the person's light: their map's light (map, block) or a colour for the studio's (map -1); 0 none */
int port_journal_person_light(int page, int *map, int *block, float tint[3]);

/* A type's numbers, from the game's param/chr.prm (game/journal_text.c) */
typedef struct {
    int model, hp, exp, gold, scale;
    int resist[9]; /* slash, blunt, stab, fire, earth, wind, water, light, dark: 100 and up immune, below 0 weak */
    int drop[2], chance[2]; /* items (-1: none) and their percent chances */
} JournalStats;
int Journal_TypeStats(int type, JournalStats *stats);
/* (journal.c) the most the type deals of each of the nine damage types (slash ... dark: JournalStats.resist's order),
   from a mod's journal_offense.json: 1, or 0 when it has none for the type */
int port_journal_offense(int type, int out[9]);

/* (game/journal_text.c) the game's side, for the page */
int Journal_InPlay(void);
int Journal_GetText(int id, char *out, int size);
int Journal_PageMet(int page);
int Journal_Heard(int page, int entry);
int Journal_ItemName(int item, char *out, int size);

/* A model's tuning for the journal's window, by chr.prm type (people: 100 + page): how it is framed, from the
   mod's journal_tuning.json; with the "Model Tuning Keys" setting on, from tuning.json in the mod's data folder
   over it, which the tuning keys write (journal.c) */
typedef struct {
    int set;    /* tuned: written to tuning.json */
    float zoom; /* times the entry's own zoom */
    float x, y; /* moved, in the window's heights (x to the right, y up) */
    float tilt; /* degrees: above 0 its top leans toward the camera */
    float turn; /* degrees: the way it faces at first (0: toward the camera) */
    int hold;   /* 1: it keeps that facing and does not turn by itself (a model with no back) */
    int motion; /* the animation slot (0..31) it plays, -1: the first */
} PortJournalTune;
PortJournalTune *port_journal_tune(int type); /* the type's (defaults when untuned), NULL out of range */
void port_journal_tune_reset(int type);       /* back to the defaults (kept as tuned, over the mod's) */
int port_journal_tune_save(void);             /* tuning.json written: 1 when it was */
const char *port_journal_tune_path(void);     /* tuning.json in the mod's data folder */
int journal_tuning_keys(void);                /* the "Model Tuning Keys" setting */

/* The "show everything" setting (mod.json's "show_all", on the Mods page): the journal shows every entry as if seen,
   killed, met and heard; the record kept per save is unchanged */
int journal_show_all(void);

#ifdef __cplusplus
}
#endif

#endif
