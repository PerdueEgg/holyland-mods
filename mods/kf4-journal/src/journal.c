/* The journal's record and data (journal.h): what the page wants drawn, and the bestiary's record kept per save:
   live.txt in the mod's data folder (<data folder>/mod-data/kf4-journal) is the playthrough's, and each save gets a
   copy (save<N>.txt for the game's save N, quick_<file>.txt for a quick save: the save's HlSave key), brought back
   when that save is loaded. A save made without one brings back an empty record, as does a new game. A quick save
   usually loads as an exact state, which the mods are not told of: a copy of the record in the game's memory comes
   back with it (state_copy.h).

   The file: one line a type seen, "type seen killed" ("27 1 4"). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#endif

#include "cJSON.h"
#include "journal.h"
#include "port/platform.h"
#include "state_copy.h"

PortJournalView port_journal_view = {0, -1, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 4.0f / 3.0f, 1.0f};
PortBestiary port_bestiary;

static int started;
static int dirty;           /* changed since live.txt was written */
static int loaded_since_title = 1;
static int at_title;

static void folder(char *out, size_t size) {
    snprintf(out, size, "%s", journal_api->data_folder(journal_mod));
}

static int write_record(const char *name) {
    char dir[1024], path[1200], temp[1300];
    FILE *file;
    int ok, t;

    folder(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    snprintf(temp, sizeof(temp), "%s.part", path);
    file = fopen(temp, "w");
    ok = file != NULL;
    for (t = 0; ok && t < JOURNAL_TYPES; t++) {
        if (port_bestiary.seen[t] || port_bestiary.killed[t] || port_bestiary.dropped[t]) {
            ok = fprintf(file, "%d %d %d %d\n", t, port_bestiary.seen[t], port_bestiary.killed[t],
                         port_bestiary.dropped[t]) > 0;
        }
    }
    if (file != NULL) {
        ok = fclose(file) == 0 && ok;
    }
    if (ok) {
#ifdef _WIN32
        ok = MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
        ok = rename(temp, path) == 0;
#endif
    }
    if (!ok) {
        remove(temp);
        fprintf(stderr, "[journal] cannot write %s\n", path);
    }
    return ok;
}

/* The record from the file; 0, and the record emptied, when there is none */
static int read_record(const char *name) {
    char path[1200], line[128];
    FILE *file;
    int t, seen, killed, dropped, fields;

    memset(&port_bestiary, 0, sizeof(port_bestiary));
    snprintf(path, sizeof(path), "%s/%s", journal_api->data_folder(journal_mod), name);
    file = fopen(path, "r");
    if (file == NULL) {
        return 0;
    }
    while (fgets(line, sizeof(line), file) != NULL) {
        dropped = 0; /* ("type seen killed dropped"; records from before drops were kept have three) */
        fields = sscanf(line, "%d %d %d %d", &t, &seen, &killed, &dropped);
        if (fields >= 3 && t >= 0 && t < JOURNAL_TYPES) {
            port_bestiary.seen[t] = seen != 0;
            port_bestiary.killed[t] = (unsigned short)(killed < 0 ? 0 : killed > 65535 ? 65535 : killed);
            port_bestiary.dropped[t] = (unsigned char)(dropped & 3);
        }
    }
    fclose(file);
    return 1;
}

static void start(void) {
    if (!started) {
        started = 1;
        read_record("live.txt");
    }
}

/* live.txt kept up to date: a sighting is written at the next poll (port_journal_new_game, each frame of play), a kill at once */
static void changed(void) {
    dirty = 1;
}

static void flush_live(void) {
    if (dirty) {
        dirty = 0;
        write_record("live.txt");
    }
}

/* Before the record is changed, kept or emptied: when an exact state was loaded, it is as it was in it */
static int state_loaded(void) {
    char key[64], file[80];
    int loaded;

    start();
    loaded = state_copy_loaded(&port_bestiary);
    if (loaded == 0) {
        return 0;
    }
    at_title = 0; /* (loaded from the title: not a new game) */
    loaded_since_title = 1;
    if (loaded > 0) {
        journal_log("journal: the bestiary of the quick save's exact state brought back");
    } else if (state_copy_key(journal_api, journal_mod, port_vblank_count(), key, sizeof(key))) {
        PortBestiary now = port_bestiary;

        snprintf(file, sizeof(file), "%s.txt", key); /* (a state from before the copy) */
        if (read_record(file)) {
            journal_log("journal: the bestiary of %s brought back", key);
        } else {
            port_bestiary = now;
        }
        state_copy_keep(&port_bestiary);
    }
    dirty = 0;
    write_record("live.txt");
    return 1;
}

/* (hl_mod_init, after the models' memory) */
void port_journal_install(void) {
    if (!state_copy_install(journal_api, journal_mod, 0x5251424Au /* "JBQR" */, &port_bestiary, sizeof(port_bestiary))) {
        journal_log("no room in game RAM: the bestiary does not follow a quick save's exact state");
    }
}

void port_journal_seen(int type) {
    state_loaded();
    if (type >= 0 && type < JOURNAL_TYPES && !port_bestiary.seen[type]) {
        port_bestiary.seen[type] = 1;
        journal_log("journal: type %d seen", type);
        changed();
    }
}

void port_journal_killed(int type) {
    state_loaded();
    if (type >= 0 && type < JOURNAL_TYPES) {
        port_bestiary.seen[type] = 1;
        if (port_bestiary.killed[type] < 65535) {
            port_bestiary.killed[type]++;
        }
        changed();
        flush_live();
    }
}

void port_journal_dropped(int type, int which) {
    state_loaded();
    if (type >= 0 && type < JOURNAL_TYPES && which >= 0 && which < 2 && !(port_bestiary.dropped[type] & (1 << which))) {
        port_bestiary.dropped[type] |= (unsigned char)(1 << which);
        journal_log("journal: type %d dropped its item %d", type, which + 1);
        changed();
        flush_live();
    }
}

static void bring_back(const char *name, const char *what) {
    started = 1;
    loaded_since_title = 1;
    dirty = 0;
    if (read_record(name)) {
        journal_log("journal: the bestiary of %s brought back", what);
    } else {
        journal_log("journal: %s has no bestiary, it is empty", what);
    }
    write_record("live.txt");
}

/* (HL_EVENT_SAVE_WRITTEN, HL_EVENT_SAVE_LOADED) the record kept with the save of that key ("save1", "quick_<file>"),
   or brought back from it */
void port_journal_save(const char *key, int writing) {
    char file[400];

    snprintf(file, sizeof(file), "%s.txt", key);
    if (writing) {
        state_loaded();
        flush_live();
        write_record(file);
    } else {
        bring_back(file, key);
    }
    state_copy_keep(&port_bestiary);
}

/* (HL_EVENT_TITLE) the next game may be a new one */
void port_journal_title(void) {
    start();
    flush_live();
    if (!at_title) {
        at_title = 1;
        loaded_since_title = 0;
    }
}

/* (journal_model.c, each frame of play) a game began from the title without a load: a new game, an empty record */
void port_journal_new_game(void) {
    int fresh = !state_loaded() && at_title && !loaded_since_title;

    at_title = 0;
    loaded_since_title = 1;
    if (fresh) {
        memset(&port_bestiary, 0, sizeof(port_bestiary));
        dirty = 0;
        if (getenv("KF4_JOURNAL_RECORD") != NULL) { /* (testing: a new game with that record, a file name in journal/) */
            read_record(getenv("KF4_JOURNAL_RECORD"));
        }
        write_record("live.txt");
        journal_log("journal: a new game, the bestiary empty");
    }
    flush_live();
    state_copy_keep(&port_bestiary);
}

/* ---- The bestiary's entries ---------------------------------------------------------------------------- */
static PortBestiaryEntry *entries;
static int entry_count = -1;
static int people_order[50], people_count;
static int people_extras[50][4]; /* by page: the object's map and number, the light's map and block; -1 none */
static int people_extras_read;  /* people_extras set (from a journal.json) */
static float people_tints[50][3]; /* by page: "light": [red, green, blue], the studio's lights in that colour; 0 none */
static char variant_key[64]; /* the variant in use ("retranslation"), empty: the entries' own names */
static int toggles = -1;     /* the Retranslation's toggles in use (its toggles.json); -1 none */

/* The Retranslation's toggles, as it wrote them at the start (<data folder>/mod-data/kf4-retranslation/toggles.json:
   {"mask": n}, bits Translation 1, Character Names 2, Item and Spell Names 4, Enemies and Terms 8); -1 when it is off
   or wrote none (an older version) */
static int read_toggles(void) {
    char path[1024];
    const char *mine = journal_api->data_folder(journal_mod);
    size_t n = strlen(mine);
    FILE *file;
    char text[256];
    size_t got;
    cJSON *root;
    int mask = -1;

    if (!journal_api->mod_active("kf4-retranslation")) {
        return -1;
    }
    while (n > 0 && (mine[n - 1] == '/' || mine[n - 1] == '\\')) {
        n--;
    }
    while (n > 0 && mine[n - 1] != '/' && mine[n - 1] != '\\') {
        n--;
    }
    snprintf(path, sizeof(path), "%.*skf4-retranslation/toggles.json", (int)n, mine);
    if ((file = fopen(path, "rb")) == NULL) {
        return -1;
    }
    got = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[got] = 0;
    root = cJSON_Parse(text);
    if (root != NULL && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(root, "mask"))) {
        mask = cJSON_GetObjectItemCaseSensitive(root, "mask")->valueint & 15;
    }
    cJSON_Delete(root);
    return mask;
}

/* an entry's {"d": bits, "v": [{"name", "text"}, ...]} for the toggles in use */
static const cJSON *by_toggles(const cJSON *value) {
    const cJSON *d = cJSON_GetObjectItemCaseSensitive(value, "d");
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(value, "v");
    int n = 0, i = 0, bit;

    if (toggles < 0 || !cJSON_IsNumber(d) || !cJSON_IsArray(v)) {
        return NULL;
    }
    for (bit = 1; bit <= 8; bit <<= 1) {
        if (d->valueint & bit) {
            if (toggles & bit) {
                n |= 1 << i;
            }
            i++;
        }
    }
    return cJSON_GetArrayItem(v, n);
}

static void copy_text(char *out, size_t size, const cJSON *item) {
    const char *text = cJSON_IsString(item) ? item->valuestring : "";

    snprintf(out, size, "%s", text);
}

static void read_entries(const char *path) {
    FILE *file = fopen(path, "rb");
    long size;
    char *data;
    cJSON *root, *list, *item;

    if (file == NULL) {
        return;
    }
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);
    data = malloc((size_t)size + 1);
    if (data == NULL || fread(data, 1, (size_t)size, file) != (size_t)size) {
        fclose(file);
        free(data);
        return;
    }
    fclose(file);
    data[size] = 0;
    root = cJSON_Parse(data);
    free(data);
    /* "variants": {"retranslation": "kf4-retranslation"}: an entry's "retranslation" names and text are used when
       that mod is on (the retranslation's names for the creatures and the world) */
    toggles = read_toggles();
    if (toggles >= 0) {
        fprintf(stderr, "[journal] the Retranslation's toggles: %d (character names %s, enemies and terms %s)\n",
                toggles, toggles & 2 ? "on" : "off", toggles & 8 ? "on" : "off");
    } else {
        const cJSON *variants = cJSON_GetObjectItemCaseSensitive(root, "variants");
        const cJSON *variant;

        cJSON_ArrayForEach(variant, variants) {
            if (cJSON_IsString(variant) && journal_api->mod_active(variant->valuestring)) {
                snprintf(variant_key, sizeof(variant_key), "%s", variant->string);
                fprintf(stderr, "[journal] %s is on: its names (\"%s\")\n", variant->valuestring, variant->string);
                break;
            }
        }
    }
    list = cJSON_GetObjectItemCaseSensitive(root, "bestiary");
    if (!cJSON_IsArray(list)) {
        fprintf(stderr, "[journal] %s has no \"bestiary\" list\n", path);
        cJSON_Delete(root);
        return;
    }
    entries = calloc((size_t)cJSON_GetArraySize(list) + 1, sizeof(*entries));
    entry_count = 0;
    cJSON_ArrayForEach(item, list) {
        const cJSON *type = cJSON_GetObjectItemCaseSensitive(item, "type");
        PortBestiaryEntry *entry = &entries[entry_count];

        if (!cJSON_IsNumber(type) || type->valueint < 0 || type->valueint >= JOURNAL_TYPES) {
            continue;
        }
        entry->type = type->valueint;
        {
            const cJSON *variant = variant_key[0] ? cJSON_GetObjectItemCaseSensitive(item, variant_key) : NULL;
            const cJSON *chosen = by_toggles(cJSON_GetObjectItemCaseSensitive(item, "toggles"));
            const cJSON *source = cJSON_IsObject(chosen) ? chosen : cJSON_IsObject(variant) ? variant : item;
            const cJSON *name = cJSON_GetObjectItemCaseSensitive(source, "name");
            const cJSON *text = cJSON_GetObjectItemCaseSensitive(source, "text");

            copy_text(entry->name, sizeof(entry->name),
                      cJSON_IsString(name) ? name : cJSON_GetObjectItemCaseSensitive(item, "name"));
            copy_text(entry->text, sizeof(entry->text),
                      cJSON_IsString(text) ? text : cJSON_GetObjectItemCaseSensitive(item, "text"));
        }
        copy_text(entry->name_jp, sizeof(entry->name_jp), cJSON_GetObjectItemCaseSensitive(item, "name_jp"));
        {
            const cJSON *zoom = cJSON_GetObjectItemCaseSensitive(item, "zoom");

            entry->zoom = cJSON_IsNumber(zoom) && zoom->valuedouble > 0.05 ? (float)zoom->valuedouble : 1.0f;
        }
        {
            const cJSON *light = cJSON_GetObjectItemCaseSensitive(item, "light");

            entry->light_map = entry->light_block = -1;
            if (cJSON_GetArraySize(light) == 2 && cJSON_IsNumber(cJSON_GetArrayItem(light, 0)) &&
                cJSON_IsNumber(cJSON_GetArrayItem(light, 1))) {
                entry->light_map = cJSON_GetArrayItem(light, 0)->valueint;
                entry->light_block = cJSON_GetArrayItem(light, 1)->valueint & 31;
            }
        }
        {
            const cJSON *record = cJSON_GetObjectItemCaseSensitive(item, "record");

            entry->record_map = entry->record = -1;
            if (cJSON_GetArraySize(record) == 2 && cJSON_IsNumber(cJSON_GetArrayItem(record, 0)) &&
                cJSON_IsNumber(cJSON_GetArrayItem(record, 1))) {
                entry->record_map = cJSON_GetArrayItem(record, 0)->valueint;
                entry->record = cJSON_GetArrayItem(record, 1)->valueint;
            }
        }
        entry_count++;
    }
    /* "people": [7, 8, 6, ...]: the People tab's order, by Recollection page; a page may be an object with a map
       object for its model and a light ({"page": 31, "object": [34, 36], "light": [34, 2]}) */
    people_count = 0;
    memset(people_extras, -1, sizeof(people_extras));
    memset(people_tints, 0, sizeof(people_tints));
    people_extras_read = 1;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "people")) {
        const cJSON *page = cJSON_IsObject(item) ? cJSON_GetObjectItemCaseSensitive(item, "page") : item;

        if (cJSON_IsNumber(page) && page->valueint > 0 && page->valueint < 50 && people_count < 50) {
            int p = page->valueint;
            const cJSON *pair[2] = {cJSON_GetObjectItemCaseSensitive(item, "object"),
                                    cJSON_GetObjectItemCaseSensitive(item, "light")};
            int k;

            people_order[people_count++] = p;
            if (cJSON_IsObject(item) && cJSON_GetArraySize(pair[1]) == 3) {
                for (k = 0; k < 3; k++) {
                    const cJSON *c = cJSON_GetArrayItem(pair[1], k);

                    people_tints[p][k] = cJSON_IsNumber(c) && c->valuedouble > 0.0 ? (float)c->valuedouble : 0.0f;
                }
            }
            for (k = 0; k < 2 && cJSON_IsObject(item); k++) {
                if (cJSON_GetArraySize(pair[k]) == 2 && cJSON_IsNumber(cJSON_GetArrayItem(pair[k], 0)) &&
                    cJSON_IsNumber(cJSON_GetArrayItem(pair[k], 1))) {
                    people_extras[p][k * 2] = cJSON_GetArrayItem(pair[k], 0)->valueint;
                    people_extras[p][k * 2 + 1] = cJSON_GetArrayItem(pair[k], 1)->valueint;
                }
            }
        }
    }
    cJSON_Delete(root);
    fprintf(stderr, "[journal] %d bestiary entries from %s\n", entry_count, path);
}

int port_journal_type_record(int type, int *map, int *record) {
    const PortBestiaryEntry *list;
    int count = port_journal_entries(&list), i;

    for (i = 0; i < count; i++) {
        if (list[i].type == type && list[i].record_map >= 0) {
            *map = list[i].record_map;
            *record = list[i].record;
            return 1;
        }
    }
    return 0;
}

int port_journal_person_object(int type, int *map, int *object) {
    const PortBestiaryEntry *unused;
    int page = type - 100;

    port_journal_entries(&unused);
    if (page <= 0 || page >= 50 || !people_extras_read || people_extras[page][0] < 0) {
        return 0;
    }
    *map = people_extras[page][0];
    *object = people_extras[page][1];
    return 1;
}

int port_journal_person_light(int page, int *map, int *block, float tint[3]) {
    const PortBestiaryEntry *unused;
    int k;

    port_journal_entries(&unused);
    if (page <= 0 || page >= 50 || !people_extras_read) {
        return 0;
    }
    if (people_tints[page][0] + people_tints[page][1] + people_tints[page][2] > 0.0f) {
        *map = *block = -1;
        for (k = 0; k < 3; k++) {
            tint[k] = people_tints[page][k];
        }
        return 1;
    }
    if (people_extras[page][2] < 0) {
        return 0;
    }
    *map = people_extras[page][2];
    *block = people_extras[page][3] & 31;
    return 1;
}

int port_journal_people(const int **pages) {
    const PortBestiaryEntry *unused;

    port_journal_entries(&unused);
    *pages = people_order;
    return people_count;
}

int port_journal_entries(const PortBestiaryEntry **out) {
    if (entry_count < 0) {
        const char *path = journal_api->find_file("journal.json");

        if (path != NULL) {
            read_entries(path);
        }
        if (entry_count < 0) { /* none: every type that gives experience, unnamed */
            JournalStats stats;
            int type;

            entries = calloc(JOURNAL_TYPES, sizeof(*entries));
            entry_count = 0;
            for (type = 0; entries != NULL && type < 243; type++) {
                if (Journal_TypeStats(type, &stats) && stats.model != 0xFFFF && stats.exp > 0) {
                    entries[entry_count].type = type;
                    entries[entry_count].zoom = 1.0f;
                    entries[entry_count].light_map = entries[entry_count].light_block = -1;
                    entries[entry_count].record_map = entries[entry_count].record = -1;
                    snprintf(entries[entry_count].name, sizeof(entries[entry_count].name), "Unnamed (type %d)", type);
                    entry_count++;
                }
            }
        }
    }
    *out = entries;
    return entry_count;
}

/* ---- The "show everything" setting ---------------------------------------------------------------------------- */
int journal_show_all(void) {
    static int test = -1;

    if (test < 0) {
        test = getenv("KF4_JOURNAL_ALL") != NULL; /* (testing) */
    }
    return test || journal_api->setting(journal_mod, "show_all");
}

/* ---- The models' tuning ----------------------------------------------------------------------------------------- */
/* {"tuning": {"45": {"zoom": 1.2, "x": 0.05, "y": -0.1, "tilt": 10, "turn": 0, "motion": 3, "hold": false}, ...}}:
   a mod's journal_tuning.json, how each model is framed in the page's window; with the "Model Tuning Keys" setting
   on, tuning.json in the mod's data folder over it (written whole by the keys: every model's, so it can be copied
   over journal_tuning.json as it is) */
static PortJournalTune tunes[JOURNAL_TYPES];
static int tunes_read;
static int tunes_keys = -1; /* the setting when they were read */

int journal_tuning_keys(void) {
    return journal_api->setting(journal_mod, "tuning_keys") != 0 || getenv("KF4_JOURNAL_TUNE") != NULL;
}

static void tune_default(PortJournalTune *t) {
    memset(t, 0, sizeof(*t));
    t->zoom = 1.0f;
    t->motion = -1;
}

static float json_float(const cJSON *object, const char *key, float fallback) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);

    return cJSON_IsNumber(item) ? (float)item->valuedouble : cJSON_IsBool(item) ? (float)cJSON_IsTrue(item) : fallback;
}

static void tunes_read_file(const char *path) {
    FILE *file = path ? fopen(path, "rb") : NULL;
    char *text;
    long size;
    cJSON *root;
    const cJSON *item;

    if (file == NULL) {
        return;
    }
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);
    text = malloc((size_t)size + 1);
    if (text == NULL || fread(text, 1, (size_t)size, file) != (size_t)size) {
        free(text);
        fclose(file);
        return;
    }
    fclose(file);
    text[size] = 0;
    root = cJSON_Parse(text);
    free(text);
    if (root == NULL) {
        fprintf(stderr, "[journal] %s: not JSON, left out\n", path);
        return;
    }
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "tuning")) {
        int type = atoi(item->string);
        PortJournalTune *t;

        if (type < 0 || type >= JOURNAL_TYPES || !cJSON_IsObject(item)) {
            continue;
        }
        t = &tunes[type];
        t->zoom = json_float(item, "zoom", t->zoom);
        t->x = json_float(item, "x", t->x);
        t->y = json_float(item, "y", t->y);
        t->tilt = json_float(item, "tilt", t->tilt);
        t->turn = json_float(item, "turn", t->turn);
        t->motion = (int)json_float(item, "motion", (float)t->motion);
        t->hold = json_float(item, "hold", (float)t->hold) != 0.0f;
        t->set = 1;
    }
    cJSON_Delete(root);
    fprintf(stderr, "[journal] tuning from %s\n", path);
}

const char *port_journal_tune_path(void) {
    static char path[1200];
    char dir[1024];

    folder(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/tuning.json", dir);
    return path;
}

PortJournalTune *port_journal_tune(int type) {
    int keys = journal_tuning_keys();

    if (!tunes_read || keys != tunes_keys) { /* (read again when the setting changes) */
        int i;

        tunes_read = 1;
        tunes_keys = keys;
        for (i = 0; i < JOURNAL_TYPES; i++) {
            tune_default(&tunes[i]);
        }
        tunes_read_file(journal_api->find_file("journal_tuning.json"));
        if (keys) {
            tunes_read_file(port_journal_tune_path());
        }
    }
    return type >= 0 && type < JOURNAL_TYPES ? &tunes[type] : NULL;
}

void port_journal_tune_reset(int type) {
    PortJournalTune *t = port_journal_tune(type);

    if (t != NULL) {
        tune_default(t);
        t->set = 1; /* (written as the defaults, over the mod's) */
    }
}

static double rounded(float value, float steps) {
    return (int)(value * steps + (value < 0 ? -0.5f : 0.5f)) / (double)steps;
}

int port_journal_tune_save(void) {
    cJSON *root = cJSON_CreateObject();
    cJSON *list = cJSON_AddObjectToObject(root, "tuning");
    char *text;
    char temp[1300];
    FILE *file;
    int type, ok;

    port_journal_tune(0);
    for (type = 0; type < JOURNAL_TYPES; type++) {
        const PortJournalTune *t = &tunes[type];
        char key[16];
        cJSON *item;

        if (!t->set) {
            continue;
        }
        snprintf(key, sizeof(key), "%d", type);
        item = cJSON_AddObjectToObject(list, key);
        cJSON_AddNumberToObject(item, "zoom", rounded(t->zoom, 1000.0f));
        cJSON_AddNumberToObject(item, "x", rounded(t->x, 1000.0f));
        cJSON_AddNumberToObject(item, "y", rounded(t->y, 1000.0f));
        cJSON_AddNumberToObject(item, "tilt", rounded(t->tilt, 10.0f));
        cJSON_AddNumberToObject(item, "turn", rounded(t->turn, 10.0f));
        cJSON_AddNumberToObject(item, "motion", t->motion);
        cJSON_AddBoolToObject(item, "hold", t->hold);
    }
    text = cJSON_Print(root);
    cJSON_Delete(root);
    if (text == NULL) {
        return 0;
    }
    /* written whole, then put in place */
    snprintf(temp, sizeof(temp), "%s.part", port_journal_tune_path());
    file = fopen(temp, "wb");
    ok = file != NULL;
    if (ok) {
        ok = fputs(text, file) >= 0 && fputc('\n', file) != EOF;
        ok = fclose(file) == 0 && ok;
    }
    free(text);
    if (ok) {
#ifdef _WIN32
        ok = MoveFileExA(temp, port_journal_tune_path(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
        ok = rename(temp, port_journal_tune_path()) == 0;
#endif
    }
    return ok;
}

/* ---- What each type deals ----------------------------------------------------------------------------------------- */
/* {"offense": {"11": [0, 14, 10, 0, 0, 0, 0, 0, 0], ...}}: a mod's journal_offense.json (build_offense.py), the most
   each type deals of the nine damage types */
static short offense[JOURNAL_TYPES][9];
static unsigned char offense_known[JOURNAL_TYPES];
static int offense_read;

static void offense_read_file(const char *path) {
    FILE *file = path ? fopen(path, "rb") : NULL;
    char *text;
    long size;
    cJSON *root;
    const cJSON *item;

    if (file == NULL) {
        return;
    }
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);
    text = malloc((size_t)size + 1);
    if (text == NULL || fread(text, 1, (size_t)size, file) != (size_t)size) {
        free(text);
        fclose(file);
        return;
    }
    fclose(file);
    text[size] = 0;
    root = cJSON_Parse(text);
    free(text);
    if (root == NULL) {
        fprintf(stderr, "[journal] %s: not JSON, left out\n", path);
        return;
    }
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "offense")) {
        int type = atoi(item->string), i;

        if (type < 0 || type >= JOURNAL_TYPES || !cJSON_IsArray(item) || cJSON_GetArraySize(item) != 9) {
            continue;
        }
        for (i = 0; i < 9; i++) {
            const cJSON *value = cJSON_GetArrayItem(item, i);

            offense[type][i] = cJSON_IsNumber(value) ? (short)value->valueint : 0;
        }
        offense_known[type] = 1;
    }
    cJSON_Delete(root);
    fprintf(stderr, "[journal] offense from %s\n", path);
}

int port_journal_offense(int type, int out[9]) {
    int i;

    if (!offense_read) {
        offense_read = 1;
        offense_read_file(journal_api->find_file("journal_offense.json"));
    }
    if (type < 0 || type >= JOURNAL_TYPES || !offense_known[type]) {
        return 0;
    }
    for (i = 0; i < 9; i++) {
        out[i] = offense[type][i];
    }
    return 1;
}

