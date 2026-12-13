/* The Retranslation's plugin: puts the game's text and sign pictures together for the mix of its four toggles
   (Translation, Character Names, Item and Spell Names, Enemies and Terms) when Holyland starts, before the game
   reads any of it.

   The text: text_toggles.json (build_text.py) holds every message, item name and spell name the toggles change, for
   each mix of toggles. The plugin builds the game's message table (font.txc) and name records (param/item_nam.prm,
   param/magic.prm) from the disc's (or an earlier mod's) with Holyland's own builders (mods_build_messages,
   mods_put_names: port/include/port/mods.h), and hands them to the disc layer in place of the disc's
   (port_disc_replace_member), as Holyland does for a mod's text.json.

   The signs: signs.json (build_signs.py) names each sign's picture for each mix, or null for the game's own. The
   plugin replaces each sign's 512 x 256 picture (msg/mNNNN.tm2) and keeps its pictures in this mod's files/msg/ and
   signs/ (copied from sign_pictures/), where Holyland pairs a sign with its 4x picture (port_mods_find_with). A sign
   back to the game's own picture gets the disc's picture again, from the copy this plugin kept the first time it
   saw it (<data folder>/mod-data/kf4-retranslation/original/), since Holyland applies files/ before plugins load.

   For the Journal: <data folder>/mod-data/kf4-retranslation/toggles.json holds the toggles in use.

   Loaded states: the game reads its text into its memory once (font.txc at boot, the names with its parameter
   files), and an exact save state (a quick save's, beside its save) brings back the whole of that memory, with the
   text of the toggles on when it was taken. So at the start the plugin keeps the text as the game will read it, and
   a marker in memory of its own in game RAM (api->game_alloc, kept in save states): when a frame finds the marker
   is not this run's, a state was loaded, and the kept text goes back into the game's memory. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#endif

#include "cJSON.h"
#include "holyland_mod.h"

#define MESSAGE_TABLE_WORDS 0x2000 /* font.txc: 0x2000 offsets (port/platform/mods.c) */
#define MESSAGE_TEXT_ROOM 0x5FC00  /* the room font.txc has in the game's menu heap */
#define ITEM_RECORD 0x40
#define ITEM_NAME_WORDS 23
#define ITEM_COUNT 380
#define SPELL_RECORD 0x110
#define SPELL_NAME_WORDS 24
#define SPELL_COUNT 256
#define SECTOR 2048

static const HlApi *api;
static HlMod *self;

/* Holyland's own functions, by name (port/include/port/platform.h, mods.h) */
static int (*find_member)(const char *name, uint32_t *lsn, uint32_t *size);
static int (*disc_read)(uint32_t lsn, uint32_t sectors, void *buffer);
static int (*replace_member)(const char *name, const void *data, uint32_t size);
static unsigned char *(*build_messages)(const unsigned char *original, size_t size, char *const *messages, int count,
                                        size_t *out_size);
static void (*put_names)(unsigned char *records, size_t size, size_t record_size, int name_words, char *const *names,
                         int count, int *cut);

/* ---- files ------------------------------------------------------------------------------------------------- */
static char *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    char *data;
    long n;

    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (data != NULL && fread(data, 1, (size_t)n, f) != (size_t)n) {
        free(data);
        data = NULL;
    }
    fclose(f);
    if (data != NULL) {
        data[n] = 0;
        if (size != NULL) {
            *size = (size_t)n;
        }
    }
    return data;
}

static int write_file(const char *path, const void *data, size_t size) {
    FILE *f = fopen(path, "wb");
    int ok;

    if (f == NULL) {
        return 0;
    }
    ok = fwrite(data, 1, size, f) == size;
    ok = fclose(f) == 0 && ok;
    return ok;
}

static int exists(const char *path) {
    struct stat st;

    return stat(path, &st) == 0;
}

static void make_folder(const char *path) {
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0755);
#endif
}

/* the same bytes in both files */
static int same_file(const char *a, const char *b) {
    size_t na = 0, nb = 0;
    char *da = read_file(a, &na), *db = read_file(b, &nb);
    int same = da != NULL && db != NULL && na == nb && memcmp(da, db, na) == 0;

    free(da);
    free(db);
    return same;
}

static int copy_file(const char *from, const char *to) {
    size_t n = 0;
    char *data = read_file(from, &n);
    int ok = data != NULL && write_file(to, data, n);

    free(data);
    return ok;
}

/* an archive member (KF4.DAT) as it reads now: the disc's, or a mod's replacement */
static unsigned char *read_member(const char *name, uint32_t *size) {
    uint32_t lsn;
    unsigned char *data;

    if (!find_member(name, &lsn, size) || *size == 0) {
        return NULL;
    }
    data = malloc(((size_t)*size + SECTOR - 1) / SECTOR * SECTOR);
    if (data != NULL && !disc_read(lsn, (*size + SECTOR - 1) / SECTOR, data)) {
        free(data);
        data = NULL;
    }
    return data;
}

/* ---- the toggles --------------------------------------------------------------------------------------------- */
static int mask; /* the toggles on: TRANSLATION 1, CHARACTERS 2, ITEMS 4, TERMS 8 (toggles.py) */

/* A value for the toggles in use: a plain string, or {"d": bits, "v": [one for each mix of those bits]} (null keeps
   the game's own) */
static const cJSON *pick(const cJSON *value) {
    const cJSON *d, *v;
    int n = 0, i = 0, bit;

    if (!cJSON_IsObject(value)) {
        return value;
    }
    d = cJSON_GetObjectItemCaseSensitive(value, "d");
    v = cJSON_GetObjectItemCaseSensitive(value, "v");
    if (!cJSON_IsNumber(d) || !cJSON_IsArray(v)) {
        return NULL;
    }
    for (bit = 1; bit <= 8; bit <<= 1) {
        if (d->valueint & bit) {
            if (mask & bit) {
                n |= 1 << i;
            }
            i++;
        }
    }
    return cJSON_GetArrayItem(v, n);
}

/* a table's texts for the toggles in use, by number (NULL: the game's own); returns how many changed */
static int texts(const cJSON *table, char **out, int count) {
    const cJSON *item;
    int changed = 0;

    cJSON_ArrayForEach(item, table) {
        int id = atoi(item->string);
        const cJSON *text = pick(item);

        if (id >= 0 && id < count && cJSON_IsString(text)) {
            out[id] = text->valuestring;
            changed++;
        }
    }
    return changed;
}

static void apply_messages(const cJSON *table) {
    static char *messages[MESSAGE_TABLE_WORDS];
    uint32_t size;
    size_t built_size = 0;
    unsigned char *original, *built;
    int changed = texts(table, messages, MESSAGE_TABLE_WORDS);

    if (changed == 0) {
        return;
    }
    if ((original = read_member("font.txc", &size)) == NULL) {
        api->log(self, "font.txc can't be read: the messages are left as they are");
        return;
    }
    built = build_messages(original, size, messages, MESSAGE_TABLE_WORDS, &built_size);
    if (built == NULL) {
        api->log(self, "font.txc is not a message table: the messages are left as they are");
    } else if (built_size > MESSAGE_TEXT_ROOM) {
        api->log(self, "the messages take %zu bytes, more than the game's %u: left as they are", built_size,
                 (unsigned)MESSAGE_TEXT_ROOM);
    } else if (replace_member("font.txc", built, (uint32_t)built_size)) {
        api->log(self, "%d messages", changed);
    }
    free(built);
    free(original);
}

static void apply_names(const cJSON *table, const char *member, size_t record, int words, int count,
                        const char *what) {
    char *names[512] = {0};
    uint32_t size;
    unsigned char *data;
    int cut = 0, changed = texts(table, names, count);

    if (changed == 0 || (data = read_member(member, &size)) == NULL) {
        return;
    }
    put_names(data, size, record, words, names, count, &cut);
    if (replace_member(member, data, size)) {
        api->log(self, "%d %s names%s", changed, what, cut ? " (some cut to fit)" : "");
    }
    free(data);
}

/* ---- the signs ----------------------------------------------------------------------------------------------- */
static void apply_signs(const char *mod_folder, const char *data_folder) {
    char path[1024], files[1024], signs[1024], originals[1024];
    size_t n = 0;
    char *json;
    cJSON *table, *item;
    int replaced = 0, restored = 0, lost = 0;

    snprintf(path, sizeof path, "%s/signs.json", mod_folder);
    if ((json = read_file(path, &n)) == NULL || (table = cJSON_Parse(json)) == NULL) {
        free(json);
        api->log(self, "no signs.json: the signs are left as they are");
        return;
    }
    free(json);
    snprintf(files, sizeof files, "%s/files", mod_folder);
    make_folder(files);
    snprintf(files, sizeof files, "%s/files/msg", mod_folder);
    make_folder(files);
    snprintf(signs, sizeof signs, "%s/signs", mod_folder);
    make_folder(signs);
    snprintf(originals, sizeof originals, "%s/original", data_folder);
    make_folder(originals);

    cJSON_ArrayForEach(item, table) {
        int id = atoi(item->string);
        const cJSON *want = pick(item);
        char member[32], mine[1024], png[1024], kept[1024];
        int mine_there;

        snprintf(member, sizeof member, "msg/m%04d.tm2", id);
        snprintf(mine, sizeof mine, "%s/m%04d.tm2", files, id);  /* (applied by Holyland at the next start) */
        snprintf(png, sizeof png, "%s/m%04d.png", signs, id);    /* (the 4x picture Holyland pairs with it) */
        snprintf(kept, sizeof kept, "%s/m%04d.tm2", originals, id);
        mine_there = exists(mine);
        /* the disc's picture, kept the first time it is seen (before this mod has put its own in its place) */
        if (!mine_there && !exists(kept)) {
            uint32_t size;
            unsigned char *data = read_member(member, &size);

            if (data != NULL) {
                write_file(kept, data, size);
                free(data);
            }
        }
        if (cJSON_IsString(want)) {
            char from_tm2[1024], from_png[1024];
            size_t size = 0;
            char *data;

            snprintf(from_tm2, sizeof from_tm2, "%s/sign_pictures/%s.tm2", mod_folder, want->valuestring);
            snprintf(from_png, sizeof from_png, "%s/sign_pictures/%s.png", mod_folder, want->valuestring);
            if (mine_there && same_file(mine, from_tm2)) {
                /* (Holyland applied it at the start already) */
            } else if ((data = read_file(from_tm2, &size)) != NULL) {
                replace_member(member, data, (uint32_t)size);
                write_file(mine, data, size);
                free(data);
                replaced++;
            }
            if (!same_file(png, from_png)) {
                copy_file(from_png, png);
            }
        } else if (mine_there) {
            /* back to the game's own picture */
            size_t size = 0;
            char *data = read_file(kept, &size);

            if (data != NULL) {
                replace_member(member, data, (uint32_t)size);
                free(data);
                restored++;
            } else {
                lost++;
            }
            remove(mine);
            remove(png);
        } else {
            remove(png);
        }
    }
    cJSON_Delete(table);
    if (replaced || restored) {
        api->log(self, "signs: %d pictures changed, %d back to the game's own", replaced, restored);
    }
    if (lost) {
        api->log(self, "signs: %d of the game's own pictures were not kept (files/msg from an older version of this "
                       "mod?): they come back at the next start", lost);
    }
}

/* ---- loaded states ----------------------------------------------------------------------------------------- */
#define FONT_TEXT_OFFSET 0x1A0400 /* font.txc in the menus' heap (Message_GetFontText: ui/message.c) */

static unsigned char *kept_messages, *kept_items, *kept_spells; /* as the game reads them this run */
static uint32_t kept_messages_size, kept_items_size, kept_spells_size;
static uint32_t *marker; /* in game RAM: this run's token while its memory holds this run's text */
static uint32_t token;
static int32_t *menu_heap;       /* the game's: its menus' heap (a game address) */
static unsigned char *item_names; /* the game's item_name_defs: param/item_nam.prm as read */
static unsigned char *spell_table; /* the game's fx_table: param/magic.prm as read */

static void put_back_names(unsigned char *into, const unsigned char *kept, uint32_t size, size_t record, int words,
                           int count) {
    int n;

    for (n = 0; n < count && (size_t)(n + 1) * record <= size; n++) {
        memcpy(into + (size_t)n * record, kept + (size_t)n * record, (size_t)words * 2);
    }
}

static int on_start(HlMod *mod, HlEvent event, void *data, void *user) {
    (void)event, (void)data, (void)user;
    menu_heap = (int32_t *)api->symbol("menu_heap");
    item_names = (unsigned char *)api->symbol("item_name_defs");
    spell_table = (unsigned char *)api->symbol("fx_table");
    marker = (uint32_t *)api->game_alloc(mod, 64);
    if (marker == NULL || menu_heap == NULL || item_names == NULL || spell_table == NULL) {
        api->log(mod, "can't watch for loaded states: a quick load may bring back the text of other toggles");
        marker = NULL;
        return 0;
    }
    kept_messages = read_member("font.txc", &kept_messages_size);
    kept_items = read_member("param/item_nam.prm", &kept_items_size);
    kept_spells = read_member("param/magic.prm", &kept_spells_size);
    token = (uint32_t)time(NULL) ^ (uint32_t)(uintptr_t)&token ^ 0x4B463400u;
    if (token == 0) {
        token = 1;
    }
    *marker = token;
    return 0;
}

static int on_frame(HlMod *mod, HlEvent event, void *data, void *user) {
    unsigned char *text;

    (void)event, (void)data, (void)user;
    if (marker == NULL || *marker == token) {
        return 0;
    }
    *marker = token; /* a state was loaded: its memory holds the text of the run that took it */
    text = *menu_heap != 0 ? (unsigned char *)api->game_memory((uint32_t)*menu_heap + FONT_TEXT_OFFSET) : NULL;
    if (text != NULL && kept_messages != NULL && kept_messages_size <= MESSAGE_TEXT_ROOM) {
        memcpy(text, kept_messages, kept_messages_size);
    }
    if (kept_items != NULL) {
        put_back_names(item_names, kept_items, kept_items_size, ITEM_RECORD, ITEM_NAME_WORDS, ITEM_COUNT);
    }
    if (kept_spells != NULL) {
        put_back_names(spell_table, kept_spells, kept_spells_size, SPELL_RECORD, SPELL_NAME_WORDS, SPELL_COUNT);
    }
    api->log(mod, "a save state was loaded: the text put back as the toggles have it now");
    return 0;
}

/* ---- start ------------------------------------------------------------------------------------------------- */
static void write_toggles(const char *data_folder) {
    char path[1024], text[256];

    snprintf(path, sizeof path, "%s/toggles.json", data_folder);
    snprintf(text, sizeof text,
             "{\"mask\": %d, \"translation\": %d, \"characters\": %d, \"items\": %d, \"terms\": %d}\n", mask,
             mask & 1 ? 1 : 0, mask & 2 ? 1 : 0, mask & 4 ? 1 : 0, mask & 8 ? 1 : 0);
    write_file(path, text, strlen(text));
}

HL_EXPORT int hl_mod_init(const HlApi *holyland, HlMod *mod) {
    char path[1024], old[1024];
    const char *folder, *data;
    size_t size = 0;
    char *json;
    cJSON *root;

    api = holyland;
    self = mod;
    find_member = (int (*)(const char *, uint32_t *, uint32_t *))api->symbol("port_disc_find_member");
    disc_read = (int (*)(uint32_t, uint32_t, void *))api->symbol("port_disc_read");
    replace_member = (int (*)(const char *, const void *, uint32_t))api->symbol("port_disc_replace_member");
    build_messages = (unsigned char *(*)(const unsigned char *, size_t, char *const *, int, size_t *))
        api->symbol("mods_build_messages");
    put_names = (void (*)(unsigned char *, size_t, size_t, int, char *const *, int, int *))
        api->symbol("mods_put_names");
    if (!find_member || !disc_read || !replace_member || !build_messages || !put_names) {
        api->log(mod, "this Holyland lacks the disc or text functions the mod needs: nothing is changed");
        return 0;
    }
    mask = (api->setting(mod, "translation") ? 1 : 0) | (api->setting(mod, "characters") ? 2 : 0) |
           (api->setting(mod, "items") ? 4 : 0) | (api->setting(mod, "terms") ? 8 : 0);
    folder = api->mod_folder(mod);
    data = api->data_folder(mod);

    /* a text.json left from an older version (Holyland has applied it already): out of the way for next time */
    snprintf(path, sizeof path, "%s/text.json", folder);
    if (exists(path)) {
        snprintf(old, sizeof old, "%s/text.json.old", folder);
        remove(old);
        rename(path, old);
        api->log(mod, "text.json from an older version of this mod renamed to text.json.old: start Holyland again "
                      "for the toggles' text");
    }

    snprintf(path, sizeof path, "%s/text_toggles.json", folder);
    if ((json = read_file(path, &size)) == NULL || (root = cJSON_Parse(json)) == NULL) {
        api->log(mod, "text_toggles.json is missing or not JSON: the text is left as it is");
    } else {
        apply_messages(cJSON_GetObjectItemCaseSensitive(root, "messages"));
        apply_names(cJSON_GetObjectItemCaseSensitive(root, "items"), "param/item_nam.prm", ITEM_RECORD,
                    ITEM_NAME_WORDS, ITEM_COUNT, "item");
        apply_names(cJSON_GetObjectItemCaseSensitive(root, "spells"), "param/magic.prm", SPELL_RECORD,
                    SPELL_NAME_WORDS, SPELL_COUNT, "spell");
        /* (the strings above were used before this: the builders copy them) */
        cJSON_Delete(root);
    }
    free(json);
    apply_signs(folder, data);
    write_toggles(data);
    api->on(mod, HL_EVENT_START, on_start, NULL);
    api->on(mod, HL_EVENT_FRAME, on_frame, NULL);
    api->log(mod, "toggles: translation %s, character names %s, item and spell names %s, enemies and terms %s",
             mask & 1 ? "on" : "off", mask & 2 ? "on" : "off", mask & 4 ? "on" : "off", mask & 8 ? "on" : "off");
    return HL_API_MAJOR;
}
