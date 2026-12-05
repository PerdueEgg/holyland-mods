/* The journal mod's model window (journal.h): while the journal's page is open
   (port_journal_view.active) the world is held and, at the end of each frame, dimmed behind the page, and the model of
   port_journal_view.type is drawn by a camera of its own in the page's model window (x0 .. y1), darker still.

   The model is shown without making a live entity and without the entity pool: its file is read straight from the
   disc into a buffer of the window's own, set up as Entity_TryActivate sets up an entity's (Model_SetUpSkinned,
   ModelMotion_LoadFile), posed with Motion_StepModel, its matrices built as Entity_RebuildModelMatrices builds them
   and drawn with Model_DrawSkinned. So any model can be shown on any map. A person with no character model can be
   shown by a map object's model, and a creature that is part of its map by that map record's (load_object,
   load_record). docs/port/JOURNAL.md. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "core/game.h"
#include "entity/entity.h"
#include "gfx/gs.h"
#include "map/map.h"
#include "model/model.h"
#include "port/host.h"
#include "journal.h"
#include "port/platform.h"
#include "port/settings.h"

extern GameStatus game_status;
extern CameraState camera_state;
extern int current_map_slot;
extern char *entity_params;
extern MapDrawState map_draw_state;
extern char map_object_defs[]; /* param/obj.prm: 0x80 bytes a definition */
extern f32 world_screen_matrix[16];

void Model_SetUpSkinned(ModelInstance *, char **, char **);
void Model_SetUpPosed(ModelInstance *, char **, char **);
void Model_SetPrimBits(ModelInstance *, s64, s64);
void Map_QueuePacket(int *);
void GsDraw_QueueTexFlush(void);
MotionData *ModelMotion_LoadFile(MotionFile *, ModelChannel **, ModelInstance *, int);
u32 *Map_GetSlotPacket(int, int);
int Motion_SeekKeys(ModelInstance *model, int table_index, int value);
s32 Motion_StepModel(ModelInstance *model, s32 step, s32 backwards);
void ModelMatrix_Build(ModelInstance *, Vector4 *, Vector4 *, f32 *);
void ModelMatrix_BuildPartLocal(ModelInstance *, ModelPart *, ModelPart *);
void Model_MultiplyChildMatrices(ModelPart *);
void Packet_BeginGsRegisters(void);
void Packet_AddGsRegister(int, s64);
void Packet_EndGsRegisters(void);
void ModelTexture_SendForModel(void *);
void ModelTexture_ResetSlots(void);
void Model_DrawSkinned(ModelInstance *);
void GameLoop_SetCameraMatrices(int, int);
void GsDraw_QueueVu1Matrix(void *);
void GsDraw_ClearFrame(void);
void GsDraw_ClearDepth(void);
void GsDraw_FillScreen(int, int, int, int, s64);
void Journal_NoteInPlay(void);

#define FILE_ROOM 0x110000     /* the largest chr file is a little over 1 MB */
#define HOLD_BITS (0x01 | 0x04 | 0x08 | 0x10 | 0x40) /* update_hold_flags: player, entities, objects, items, scripts */

/* Two of each, used in turn: the frame's packets point into the file (the parts' data blocks, the textures)
   and are sent while the next frame is made, so a new model must not be read over the one still being drawn. In game
   RAM (api->game_alloc: JournalModel_Alloc), as what the game draws from must be */
static char *viewer_files[2];
static char *viewer_works[2];
static ModelInstance *viewer_models[2];
static int buffer;              /* which of the two is in use */
#define viewer_file viewer_files[buffer]
#define viewer_work viewer_works[buffer]
#define viewer_model (*viewer_models[buffer])

static int loaded_type = -1;    /* the type whose model is set up in viewer_model, -1: none */
static int viewer_ready;        /* viewer_model is set up */
static int viewer_object;       /* viewer_model is a map object's (posed: no motions), not a character's */
static int viewer_record;       /* ... and a map record's: drawn with its map's textures, where it is in its map */
static f32 record_centre[3];    /* (the record's middle in its map: what the window is centred on) */
/* The record's map's texture packets (MapSlot.packets: the file at MapSlotUnk08.packet_table_offset, six back to back),
   sent before it is drawn as Map_DrawRecords sends the map's (0, 1 and 5); the game sends its own map's again each
   frame, and the texture slots are forgotten after, so what the game draws next is as it was */
#define RECORD_PACKETS_ROOM 0x200000
static char *record_packets;
static u32 *record_packet[6];
static int motion_index;        /* which of the type's different motions plays */
static int motion_count;
static u8 motions[0x20];        /* the type's motion_ids entries (indexes) that play different motions */
static f32 model_scale;
static f32 bounds_low[3], bounds_high[3]; /* the posed joints' extent in the model's own units, unscaled */
static char failure[64];

static int held_bits;           /* the update_hold_flags bits the window set (not already set) */
static int studio_open;         /* the journal's model window is open */

static EntityParams *params_of(int type) {
    return (EntityParams *)(entity_params + type * 0x450);
}

static void start_motion(void) {
    EntityParams *params = params_of(loaded_type);
    ModelChannel *channel = MODEL_CHANNEL(&viewer_model);
    int animation = motions[motion_index];
    int motion = params->motion_ids[animation];

    channel->frame_step = params->motion_speeds[animation] ? params->motion_speeds[animation] : 0x100;
    if (motion >= channel->limit) {
        motion = 0;
    }
    channel->motion_index = motion;
    channel->frame = 0;
    channel->frame_fixed = 0;
    channel->blend_left = 0;
    if (viewer_model.root_part != NULL) {
        viewer_model.root_part->position[0] = viewer_model.root_part->position[1] = viewer_model.root_part->position[2] = 0.0f;
    }
    Motion_SeekKeys(&viewer_model, motion, 0);
}

/* The type's animations that play different motions the model has (motions[], motion_count) */
static void list_motions(void) {
    EntityParams *params = params_of(loaded_type);
    int limit = MODEL_CHANNEL(&viewer_model)->limit;
    int i, j;

    motion_count = 0;
    for (i = 0; i < 0x20; i++) {
        int id = params->motion_ids[i];

        if (id >= limit) {
            continue;
        }
        for (j = 0; j < motion_count; j++) {
            if (params->motion_ids[motions[j]] == id) {
                break;
            }
        }
        if (j == motion_count) {
            motions[motion_count++] = (u8)i;
        }
    }
    if (motion_count == 0) {
        motions[motion_count++] = 0;
    }
}

/* The model's box darkened as the page's dark panels (src/panel.hpp) darken the world under the page's shade: the
   page shades the world itself (journal.rcss: #j-shade) round the box, whose inside is left to this. Black at the top,
   a little lighter toward the foot. GS alpha, 0x80 opaque: the shade's and the panel's together */
#define BOX_TOP_ALPHA 0x72    /* (1 - (1 - 0.41) (1 - 0.82)) */
#define BOX_BOTTOM_ALPHA 0x6B /* (1 - (1 - 0.41) (1 - 0.72)) */
#define BOX_BANDS 16

/* The model's matrix and its parts', as Entity_RebuildModelMatrices builds an entity's: the root part's own
   offset and turn left out, so the model stays where it is put */
static f32 studio_tilt;      /* the journal's tilt: the model turned about the camera's across axis, radians */
static f32 studio_pivot[3];  /* through this point (the model's middle) */

static void build_matrices(void) {
    ModelPart *root = viewer_model.root_part ? viewer_model.root_part : viewer_model.parts;
    f32 saved_offset[4];
    f32 saved_rotation[4];
    int i;

    ModelMatrix_Build(&viewer_model, &viewer_model.position, &viewer_model.rotation, &viewer_model.scale_x);
    if (viewer_record) { /* (a map record's model is where it is in its map: its middle brought to the model's place) */
        f32 *m = (f32 *)viewer_model.model_matrix;
        int column;

        for (column = 0; column < 3; column++) {
            m[12 + column] -= record_centre[0] * m[column] + record_centre[1] * m[4 + column] + record_centre[2] * m[8 + column];
        }
    }
    if (studio_tilt != 0.0f) {
        /* as if the camera looked down on it: the model's matrix (rows: x, y, z, place; points are rows times it)
           turned after its own turn about the camera's x axis through the pivot, the top toward the camera */
        f32 *m = (f32 *)viewer_model.model_matrix;
        f32 c = cosf(studio_tilt), s = sinf(studio_tilt);
        int row;

        for (row = 0; row < 4; row++) {
            f32 y = m[row * 4 + 1], z = m[row * 4 + 2];

            if (row == 3) {
                y -= studio_pivot[1], z -= studio_pivot[2];
            }
            m[row * 4 + 1] = y * c - z * s;
            m[row * 4 + 2] = y * s + z * c;
            if (row == 3) {
                m[row * 4 + 1] += studio_pivot[1];
                m[row * 4 + 2] += studio_pivot[2];
            }
        }
    }
    if (viewer_object) { /* (a map object's parts are placed in the model as they are: MapObject_InitMap) */
        for (i = 0; i < viewer_model.part_count; i++) {
            ModelMatrix_BuildPartLocal(&viewer_model, &viewer_model.parts[i], &viewer_model.parts[i]);
        }
        return;
    }
    memcpy(saved_offset, root->position, sizeof saved_offset);
    memcpy(saved_rotation, &root->rotation_x, sizeof saved_rotation);
    root->position[0] = root->position[1] = root->position[2] = 0.0f;
    root->rotation_x = root->rotation_y = root->rotation_z = 0.0f;
    for (i = 0; i < viewer_model.part_count; i++) {
        ModelMatrix_BuildPartLocal(&viewer_model, &viewer_model.parts[i], &viewer_model.parts[i]);
    }
    memcpy(root->position, saved_offset, sizeof saved_offset);
    memcpy(&root->rotation_x, saved_rotation, sizeof saved_rotation);
    for (i = 0; i < viewer_model.part_count; i++) {
        Model_MultiplyChildMatrices(&viewer_model.parts[i]);
    }
}

/* The extent of the posed model's joints (the parts' places in the model), for framing it */
static void measure(void) {
    int i, axis;

    for (axis = 0; axis < 3; axis++) {
        bounds_low[axis] = 1e30f;
        bounds_high[axis] = -1e30f;
    }
    for (i = 0; i < viewer_model.part_count; i++) {
        f32 *matrix = (f32 *)viewer_model.parts[i].matrix;

        for (axis = 0; axis < 3; axis++) {
            if (matrix[12 + axis] < bounds_low[axis]) {
                bounds_low[axis] = matrix[12 + axis];
            }
            if (matrix[12 + axis] > bounds_high[axis]) {
                bounds_high[axis] = matrix[12 + axis];
            }
        }
    }
    /* with the type's collision cylinder (from its feet up), which holds the skin the joints do not
       reach (a shell over legs); with one joint or none, the cylinder alone */
    {
        EntityParams *params = params_of(loaded_type);
        f32 radius = params->map_collision_radius ? params->map_collision_radius : 100.0f; /* (the model's units:
                                                                                          the entity scales them) */
        f32 height = params->map_collision_height ? params->map_collision_height : 200.0f;
        int joints = bounds_high[1] - bounds_low[1] > 1.0f;

        if (viewer_object) { /* (a map object standing for a person has no record of its size: a kneeling man's) */
            radius = 60.0f, height = 130.0f;
        }

        if (!joints || -radius < bounds_low[0]) bounds_low[0] = -radius;
        if (!joints || radius > bounds_high[0]) bounds_high[0] = radius;
        if (!joints || -radius < bounds_low[2]) bounds_low[2] = -radius;
        if (!joints || radius > bounds_high[2]) bounds_high[2] = radius;
        if (!joints || -height < bounds_low[1]) bounds_low[1] = -height;
        if (!joints || 0.0f > bounds_high[1]) bounds_high[1] = 0.0f;
    }
}

/* Reads and sets up the model of a map's object (journal.json's people: Serrak's statue), as MapObject_InitMap and
   Map_BuildModels set up a plain object's: the map's plain object models are read from the disc (only that part of
   the map file) and set up in turn (Model_SetUpPosed, each followed by its textures) up to the object's own. Lit,
   placed and scaled as the journal's characters are; it has no motions. FALSE with `failure` written if it cannot */
static int load_object(int map, int object) {
    char name[32], head[2 * 2048] __attribute__((aligned(16)));
    uint32_t lsn, size, first, last, placement, sector;
    int records, flag_blocks, objects, models, wanted, i;
    const char *def;
    char *cursor, *work_address;
    float scale;

    snprintf(name, sizeof name, "%03d.map", map);
    fprintf(stderr, "[journal] %s object %d at vblank %llu\n", name, object, (unsigned long long)port_vblank_count());
    if (!port_disc_find_member(name, &lsn, &size) || size < 0x2000 || !port_disc_read(lsn, 1, head)) {
        snprintf(failure, sizeof failure, "%s: not on the disc", name);
        return FALSE;
    }
    first = *(uint32_t *)(head + 0x0C);  /* the plain object models (MapSlotUnk08) */
    last = *(uint32_t *)(head + 0x10);   /* (the jointed ones after them) */
    models = *(uint16_t *)(head + 0x30);
    records = *(uint16_t *)(head + 0x3C);
    flag_blocks = *(uint16_t *)(head + 0x3E);
    objects = *(uint16_t *)(head + 0x40);
    if (object < 0 || object >= objects) {
        snprintf(failure, sizeof failure, "%s has no object %d", name, object);
        return FALSE;
    }
    /* the object's placement (MapObjectUnk08): its definition, model and scale */
    placement = 0x17C0 + records * 0x80 + flag_blocks * 0x40 + 0x200 + object * 0x80;
    sector = placement / 2048;
    if (placement + 0x80 > size || !port_disc_read(lsn + sector, 2, head)) {
        snprintf(failure, sizeof failure, "%s: the disc read failed", name);
        return FALSE;
    }
    def = map_object_defs + *(uint16_t *)(head + placement - sector * 2048 + 0x30) * 0x80;
    wanted = *(uint16_t *)(head + placement - sector * 2048 + 0x32);
    scale = *(float *)(head + placement - sector * 2048 + 0x20);
    if ((*(uint32_t *)def & 0x100) || *(uint16_t *)(def + 4) == 0xFFFF || wanted >= models) {
        snprintf(failure, sizeof failure, "%s object %d: not a plain model", name, object);
        return FALSE;
    }
    if (first == 0 || last <= first || last > size || last - first + 2048 > FILE_ROOM) {
        snprintf(failure, sizeof failure, "%s: its object models are too large", name);
        return FALSE;
    }
    if (!port_disc_read(lsn + first / 2048, (last - first / 2048 * 2048 + 2047) / 2048, viewer_file)) {
        snprintf(failure, sizeof failure, "%s: the disc read failed", name);
        return FALSE;
    }
    cursor = viewer_file + first % 2048;
    for (i = 0; i <= wanted; i++) {
        memset(&viewer_model, 0, sizeof viewer_model);
        memset(viewer_work, 0, ENTITY_MODEL_WORK_AREA_SIZE);
        work_address = viewer_work;
        Model_SetUpPosed(&viewer_model, &cursor, &work_address);
        viewer_model.texture_data = (sptr)cursor;
        if (cursor < viewer_file || cursor + 4 > viewer_file + FILE_ROOM || *(int *)cursor <= 0) {
            snprintf(failure, sizeof failure, "%s: its object model %d is not as expected", name, i);
            return FALSE;
        }
        cursor += *(int *)cursor;
    }
    viewer_object = TRUE;
    viewer_model.texture_slot = 1; /* (a map object's: MapObject_InitMap) */
    viewer_model.texture_packet_3 = 0;
    viewer_model.texture_packet_5 = 0;
    viewer_model.draw = NULL;
    viewer_model.after_draw = NULL;
    model_scale = scale > 0.01f ? scale : 1.0f;
    viewer_model.scale_x = viewer_model.scale_y = viewer_model.scale_z = model_scale;
    viewer_model.scale_w = 1.0f;
    motion_index = 0;
    motion_count = 1;
    motions[0] = 0;
    viewer_model.position.w = 1.0f;
    viewer_model.rotation.w = 1.0f;
    build_matrices();
    measure();
    failure[0] = 0;
    viewer_ready = TRUE;
    return TRUE;
}

/* Reads and sets up the model a map's record draws (Map_BuildModels: Model_SetUpPosed, the record models back to back
   from MapSlotUnk08.record_models_offset, the record's own at MapRecordBounds.model_index), and its map's texture
   packets. Framed by the record's bounds (MapRecordBounds 0x40, 0x50). FALSE with `failure` written if it cannot */
static int load_record(int map, int record) {
    char name[32], head[2048] __attribute__((aligned(16))), entry[2 * 2048] __attribute__((aligned(16)));
    uint32_t lsn, size, first, last, packets, packets_end, at, sector;
    int records, index, i, axis;
    char *cursor, *work_address;
    const char *r;
    u32 *packet;

    snprintf(name, sizeof name, "%03d.map", map);
    fprintf(stderr, "[journal] %s record %d at vblank %llu\n", name, record, (unsigned long long)port_vblank_count());
    if (!port_disc_find_member(name, &lsn, &size) || size < 0x2000 || !port_disc_read(lsn, 1, head)) {
        snprintf(failure, sizeof failure, "%s: not on the disc", name);
        return FALSE;
    }
    first = *(uint32_t *)(head + 0x04);    /* the record models */
    last = *(uint32_t *)(head + 0x08);     /* (the record collision meshes after them) */
    packets = *(uint32_t *)(head + 0x24);  /* the texture packets */
    packets_end = *(uint32_t *)(head + 0x28); /* (the sound bank after them) */
    records = *(uint16_t *)(head + 0x3C);
    at = 0x17C0 + record * 0x80;
    sector = at / 2048;
    if (record < 0 || record >= records || !port_disc_read(lsn + sector, 2, entry)) {
        snprintf(failure, sizeof failure, "%s has no record %d", name, record);
        return FALSE;
    }
    r = entry + at - sector * 2048;
    index = *(uint16_t *)(r + 0x30);
    if (index == 0xFFFF || first == 0 || last <= first || last > size || last - first + 2048 > FILE_ROOM ||
        packets == 0 || packets_end <= packets || packets_end > size || packets_end - packets + 2048 > RECORD_PACKETS_ROOM) {
        snprintf(failure, sizeof failure, "%s record %d: no model it can show", name, record);
        return FALSE;
    }
    if (!port_disc_read(lsn + first / 2048, (last - first / 2048 * 2048 + 2047) / 2048, viewer_file) ||
        !port_disc_read(lsn + packets / 2048, (packets_end - packets / 2048 * 2048 + 2047) / 2048, record_packets)) {
        snprintf(failure, sizeof failure, "%s: the disc read failed", name);
        return FALSE;
    }
    packet = (u32 *)(record_packets + packets % 2048);
    for (i = 0; i < 6; i++) { /* (Map_ParseFile: each a word of its quadwords, then they) */
        if ((char *)packet < record_packets || (char *)(packet + 4) > record_packets + RECORD_PACKETS_ROOM) {
            snprintf(failure, sizeof failure, "%s: its textures are not as expected", name);
            return FALSE;
        }
        record_packet[i] = packet;
        packet += (*packet + 1) * 4;
    }
    cursor = viewer_file + first % 2048;
    for (i = 0; i < index; i++) {
        if (*(int *)cursor <= 0 || cursor + *(int *)cursor > viewer_file + FILE_ROOM) {
            snprintf(failure, sizeof failure, "%s: its model %d is not as expected", name, i);
            return FALSE;
        }
        cursor += *(int *)cursor;
    }
    memset(&viewer_model, 0, sizeof viewer_model);
    memset(viewer_work, 0, ENTITY_MODEL_WORK_AREA_SIZE);
    work_address = viewer_work;
    Model_SetUpPosed(&viewer_model, &cursor, &work_address);
    Model_SetPrimBits(&viewer_model, 0x20, 0x20); /* (as Map_BuildModels) */
    viewer_object = TRUE;
    viewer_record = TRUE;
    viewer_model.texture_data = 0; /* (its textures are the map's packets) */
    viewer_model.draw = NULL;
    viewer_model.after_draw = NULL;
    model_scale = 1.0f;
    viewer_model.scale_x = viewer_model.scale_y = viewer_model.scale_z = 1.0f;
    viewer_model.scale_w = 1.0f;
    motion_index = 0;
    motion_count = 1;
    motions[0] = 0;
    viewer_model.position.w = 1.0f;
    viewer_model.rotation.w = 1.0f;
    for (axis = 0; axis < 3; axis++) {
        f32 low = *(f32 *)(r + 0x40 + axis * 4), high = *(f32 *)(r + 0x50 + axis * 4);

        record_centre[axis] = (low + high) * 0.5f;
        bounds_low[axis] = low - record_centre[axis];
        bounds_high[axis] = high - record_centre[axis];
    }
    build_matrices();
    failure[0] = 0;
    viewer_ready = TRUE;
    return TRUE;
}

/* Reads and sets up the model of `type`; FALSE with `failure` written if it cannot */
static int load_type(int type) {
    EntityParams *params = params_of(type);
    EntityPoolData *data;
    char name[32];
    uint32_t lsn, size;
    char *data_address;
    char *work_address;

    viewer_ready = FALSE;
    loaded_type = type;
    buffer ^= 1;
    data = (EntityPoolData *)viewer_file;
    viewer_object = FALSE;
    viewer_record = FALSE;
    {
        int map, record;

        if (port_journal_type_record(type, &map, &record)) { /* (a creature that is part of its map: the Greater Vomi) */
            return load_record(map, record);
        }
    }
    if (params->model_number == 0xFFFF) {
        int map, object;

        if (port_journal_person_object(type, &map, &object)) {
            return load_object(map, object);
        }
        snprintf(failure, sizeof failure, "type %d has no model", type);
        return FALSE;
    }
    snprintf(name, sizeof name, "chr/c%04d.chr", params->model_number);
    fprintf(stderr, "[journal] type %d: %s at vblank %llu\n", type, name, (unsigned long long)port_vblank_count());
    if (!port_disc_find_member(name, &lsn, &size) || size == 0 || size > FILE_ROOM) {
        snprintf(failure, sizeof failure, "%s: not on the disc or too large", name);
        return FALSE;
    }
    if (!port_disc_read(lsn, (size + 2047) / 2048, viewer_file)) {
        snprintf(failure, sizeof failure, "%s: the disc read failed", name);
        return FALSE;
    }
    if (data->model_offset <= 0 || (uint32_t)data->model_offset >= size || data->motion_offset <= 0 ||
        (uint32_t)data->motion_offset >= size) {
        snprintf(failure, sizeof failure, "%s: no model in it", name);
        return FALSE;
    }
    memset(&viewer_model, 0, sizeof viewer_model);
    memset(viewer_work, 0, ENTITY_MODEL_WORK_AREA_SIZE);
    data_address = viewer_file + data->model_offset;
    work_address = viewer_work;
    Model_SetUpSkinned(&viewer_model, &data_address, &work_address);
    data_address = viewer_file + data->motion_offset;
    ModelMotion_LoadFile((MotionFile *)data_address, (ModelChannel **)&work_address, &viewer_model, 1);
    viewer_model.texture_data = (sptr)(viewer_file + data->texture_data);
    viewer_model.texture_slot = 0;
    viewer_model.texture_packet_3 = (sptr)Map_GetSlotPacket(current_map_slot, 3);
    viewer_model.texture_packet_5 = (sptr)Map_GetSlotPacket(current_map_slot, 5);
    viewer_model.draw_parts = Model_DrawSkinned;
    viewer_model.draw = NULL;
    viewer_model.after_draw = NULL;
    model_scale = params->model_scale_percent ? params->model_scale_percent / 100.0f : 1.0f;
    viewer_model.scale_x = viewer_model.scale_y = viewer_model.scale_z = model_scale;
    viewer_model.scale_w = 1.0f;
    motion_index = 0;
    list_motions();
    start_motion();
    viewer_model.position.w = 1.0f;
    viewer_model.rotation.w = 1.0f;
    build_matrices();
    measure();
    failure[0] = 0;
    viewer_ready = TRUE;
    return TRUE;
}

/* The world held while the journal is open, and the HUD hidden as the game's own menu hides it: the game's HUD, the
   extended stats' bar and the hands' cross all draw only with hud_shown (no hooks: Holyland's modding/hookable.txt) */
static void hold_world(void) {
    held_bits |= HOLD_BITS & ~game_status.update_hold_flags;
    game_status.update_hold_flags |= held_bits;
    map_draw_state.hud_shown = 0;
}

static void release_world(void) {
    game_status.update_hold_flags &= ~held_bits;
    held_bits = 0;
    map_draw_state.hud_shown = 1;
}

/* The journal's model window: a key light from the upper left in front, a fainter one from behind on the right, and
   an even light; no fog (the fog's value is unk0C + unk08 z, clamped: 0 all fog, high none) */
static MapLightBlockLights studio_lights __attribute__((aligned(16)));
static MapFogBlockValues studio_fog __attribute__((aligned(16)));

/* A map's light block, as the file has it (32 blocks of 0x80 bytes at 0x480: MapLightBlockLights), for a model lit as
   in its place in the game; 0 when the map cannot be read */
static int map_light(int map, int block, MapLightBlockLights *out) {
    static int cached_map = -1;
    static char head[3 * 2048] __attribute__((aligned(16)));
    char name[32];
    uint32_t lsn, size;

    if (map != cached_map) {
        snprintf(name, sizeof name, "%03d.map", map);
        cached_map = -1;
        if (!port_disc_find_member(name, &lsn, &size) || size < sizeof head || !port_disc_read(lsn, 3, head)) {
            return 0;
        }
        cached_map = map;
    }
    memcpy(out, head + 0x480 + (block & 31) * 0x80, sizeof(*out));
    return 1;
}

static void studio_lit(ModelInstance *model, int light_map, int light_block, const float *tint) {
    static const f32 key[3] = {-0.45f, -0.55f, -0.70f}, back[3] = {0.6f, -0.3f, 0.74f};
    int axis;

    memset(&studio_lights, 0, sizeof(studio_lights));
    for (axis = 0; axis < 3; axis++) {
        studio_lights.directions[axis][0] = key[axis];
        studio_lights.directions[axis][1] = back[axis];
    }
    studio_lights.colors[0].x = studio_lights.colors[0].y = studio_lights.colors[0].z = 1.3f;
    studio_lights.colors[1].x = 0.30f, studio_lights.colors[1].y = 0.32f, studio_lights.colors[1].z = 0.38f;
    studio_lights.colors[3].x = studio_lights.colors[3].y = studio_lights.colors[3].z = 1.0f;
    if (tint[0] + tint[1] + tint[2] > 0.0f) { /* (the person's colour: Serrak's statue, blue in his room) */
        int light;

        for (light = 0; light < 4; light++) {
            studio_lights.colors[light].x *= tint[0];
            studio_lights.colors[light].y *= tint[1];
            studio_lights.colors[light].z *= tint[2];
        }
    }
    if (light_map >= 0) {
        map_light(light_map, light_block, &studio_lights); /* (lit as in that map: the last boss's colours) */
    }
    memset(&studio_fog, 0, sizeof(studio_fog));
    studio_fog.unk0C = 1.0e6f;
    model->colour_red = model->colour_green = model->colour_blue = 128.0f;
    model->alpha = 128.0f;
    model->light_block = (sptr)&studio_lights;
    model->fog_block = &studio_fog;
}

/* ---- The journal's model window -------------------------------------------------------------------------------- */
static int motion_asked = -2; /* the view's motion last applied (-2: none since the model was loaded) */

static void studio_step(void) {
    PortJournalView *view = &port_journal_view;

    if (view->type != loaded_type) {
        motion_asked = -2;
        if (view->type < 0) {
            viewer_ready = FALSE;
            loaded_type = -1; /* (none: going back to the last model loads it again) */
        } else if (!load_type(view->type)) {
            fprintf(stderr, "[journal] type %d: %s\n", view->type, failure);
            viewer_ready = FALSE; /* (loaded_type stays: not tried again each frame) */
        }
    }
    if (viewer_ready) {
        /* the animation: the view's (its tuning) */
        int want = motion_index, i;

        if (view->motion != motion_asked) {
            motion_asked = view->motion;
            want = 0;
            for (i = 0; i < motion_count; i++) {
                if (motions[i] == view->motion) {
                    want = i;
                }
            }
        }
        if (view->motion_step != 0) { /* (the tuning keys' [ and ]: the last or the next of its animations) */
            want = ((want + view->motion_step) % motion_count + motion_count) % motion_count;
            view->motion_step = 0;
        }
        if (viewer_object) {
            want = 0;
        }
        if (want != motion_index) {
            motion_index = want;
            start_motion();
        }
        view->motion_now = motions[motion_index];
        view->motion_position = motion_index;
        view->motion_count = motion_count;
        if (!viewer_object) {
            Motion_StepModel(&viewer_model, MODEL_CHANNEL(&viewer_model)->frame_step, 0);
        }
    }
}

/* The GS's scissor: the window's pixels of the 640 x 448 picture (its middle 0, 0), or the whole picture again, as
   GsDraw_ResetDrawTarget sets it */
static void set_scissor(f32 x0, f32 x1, f32 y0, f32 y1) {
    long left = (long)(x0 + 320.0f + 0.5f), right = (long)(x1 + 320.0f - 0.5f);
    long top = (long)(y0 + 224.0f + 0.5f), bottom = (long)(y1 + 224.0f - 0.5f);
    u64 scissor;

    left = left < 0 ? 0 : left > 639 ? 639 : left;
    right = right < left ? left : right > 639 ? 639 : right;
    top = top < 0 ? 0 : top > 447 ? 447 : top;
    bottom = bottom < top ? top : bottom > 447 ? 447 : bottom;
    scissor = (u64)left | ((u64)right << 16) | ((u64)top << 32) | ((u64)bottom << 48);
    Packet_BeginGsRegisters();
    Packet_AddGsRegister(GS_REG_SCISSOR_1, scissor);
    Packet_AddGsRegister(GS_REG_SCISSOR_2, scissor);
    Packet_EndGsRegisters();
}

static void whole_scissor(void) {
    Packet_BeginGsRegisters();
    Packet_AddGsRegister(GS_REG_SCISSOR_1, 0x1BF0000027F0000LL);
    Packet_AddGsRegister(GS_REG_SCISSOR_2, 0x1BF0000027F0000LL);
    Packet_EndGsRegisters();
}

/* Draws the journal's model over the frame, framed in the page's window, by a camera of its own: the world behind
   dimmed and the window darker, the camera at the origin looking along +z (512 the screen's distance: a point at x, y, z is drawn
   512 x / z, 512 y / z from the middle of the 640 x 448 picture, x three quarters of that with --widescreen) */
void JournalModel_Draw(void) {
    PortJournalView *view = &port_journal_view;
    CameraState saved = camera_state;
    f32 picture = port_widescreen() ? 16.0f / 9.0f : 4.0f / 3.0f;
    f32 across = port_widescreen() ? 0.75f : 1.0f;
    f32 window = view->window_aspect > 0.1f ? view->window_aspect : picture;
    f32 x0, x1, y0, y1, middle_x, middle_y, width, height, size_y, size_x, depth, centre_y;

    if (!studio_open || record_packets == NULL) {
        return;
    }
    /* (the world behind the page is held, and drawn as it was; the page shades it) */
    if (!view->window_shown) {
        return; /* (no model's box on this tab: the Chronicle) */
    }
    /* the window, from fractions of the game's window to the picture's pixels (its middle 0, 0) */
    if (port_settings.aspect == ASPECT_STRETCH) {
        x0 = (view->x0 - 0.5f) * 640.0f, x1 = (view->x1 - 0.5f) * 640.0f;
        y0 = (view->y0 - 0.5f) * 448.0f, y1 = (view->y1 - 0.5f) * 448.0f;
    } else if (window >= picture) { /* the picture as tall as the window */
        x0 = (view->x0 - 0.5f) * window / picture * 640.0f, x1 = (view->x1 - 0.5f) * window / picture * 640.0f;
        y0 = (view->y0 - 0.5f) * 448.0f, y1 = (view->y1 - 0.5f) * 448.0f;
    } else { /* as wide */
        x0 = (view->x0 - 0.5f) * 640.0f, x1 = (view->x1 - 0.5f) * 640.0f;
        y0 = (view->y0 - 0.5f) * picture / window * 448.0f, y1 = (view->y1 - 0.5f) * picture / window * 448.0f;
    }
    /* the model's box darker, in bands down it for the gradient, and its depth cleared, inside the box only (the GS's
       scissor) */
    {
        int band;

        for (band = 0; band < BOX_BANDS; band++) {
            f32 t = ((f32)band + 0.5f) / BOX_BANDS;

            set_scissor(x0, x1, y0 + (y1 - y0) * band / BOX_BANDS, y0 + (y1 - y0) * (band + 1) / BOX_BANDS);
            GsDraw_FillScreen((int)(24 * t), (int)(27 * t), (int)(31 * t),
                              (int)(BOX_TOP_ALPHA + (BOX_BOTTOM_ALPHA - BOX_TOP_ALPHA) * t), 0x44);
        }
    }
    view->box_frames++;
    set_scissor(x0, x1, y0, y1);
    GsDraw_ClearDepth();
    if (!viewer_ready) {
        whole_scissor();
        return;
    }
    middle_x = (x0 + x1) * 0.5f, middle_y = (y0 + y1) * 0.5f;
    width = x1 - x0, height = y1 - y0;
    /* far enough that the model's joints, with a margin for its skin, fill most of the window */
    size_y = (bounds_high[1] - bounds_low[1]) * model_scale * 1.3f;
    size_x = (bounds_high[0] - bounds_low[0] > bounds_high[2] - bounds_low[2] ? bounds_high[0] - bounds_low[0]
                                                                               : bounds_high[2] - bounds_low[2]) *
             model_scale * 1.3f;
    depth = 512.0f * size_y / (height * 0.9f);
    if (512.0f * across * size_x / (width * 0.9f) > depth) {
        depth = 512.0f * across * size_x / (width * 0.9f);
    }
    if (view->zoom > 0.05f) {
        depth /= view->zoom; /* (the entry's own: journal.json's "zoom") */
    }
    if (depth < 200.0f) {
        depth = 200.0f;
    }
    centre_y = (bounds_low[1] + bounds_high[1]) * 0.5f * model_scale;
    /* (its tuning: moved by fractions of the window's height, x to the right and y up; the picture's y is down) */
    viewer_model.position.x = (middle_x + view->x * height) * depth / (512.0f * across);
    viewer_model.position.y = (middle_y - view->y * height) * depth / 512.0f - centre_y;
    viewer_model.position.z = depth;
    viewer_model.position.w = 1.0f;
    viewer_model.rotation.x = 0.0f;
    /* (0: facing the camera; within -pi..pi: the game's turn matrices are made for that range, and a turn far
       outside it tears the model apart) */
    viewer_model.rotation.y = remainderf(view->yaw, 6.2831855f);
    viewer_model.rotation.z = 0.0f;
    viewer_model.rotation.w = 1.0f;
    studio_tilt = view->tilt;
    studio_pivot[0] = viewer_model.position.x;
    studio_pivot[1] = viewer_model.position.y + centre_y;
    studio_pivot[2] = viewer_model.position.z;
    build_matrices();
    studio_tilt = 0.0f;
    studio_lit(&viewer_model, view->light_map, view->light_block, view->tint);

    camera_state.position[0] = camera_state.position[1] = camera_state.position[2] = 0.0f;
    camera_state.pitch = camera_state.yaw = camera_state.roll = 0.0f;
    GameLoop_SetCameraMatrices(0, 0);
    GsDraw_QueueVu1Matrix(world_screen_matrix);
    Packet_BeginGsRegisters();
    Packet_AddGsRegister(GS_REG_ZBUF_1, 0xA000118LL);
    Packet_AddGsRegister(GS_REG_ZBUF_2, 0xA000118LL);
    Packet_AddGsRegister(GS_REG_TEST_1, 0x5000D);
    Packet_AddGsRegister(GS_REG_TEST_2, 0x5000D);
    Packet_AddGsRegister(GS_REG_ALPHA_1, 0x44);
    Packet_AddGsRegister(GS_REG_ALPHA_2, 9);
    Packet_EndGsRegisters();
    set_scissor(x0, x1, y0, y1); /* (the model kept inside its window) */
    ModelTexture_ResetSlots();
    if (viewer_record) { /* (its map's textures, as Map_DrawRecords sends them) */
        Map_QueuePacket((int *)record_packet[0]);
        Map_QueuePacket((int *)record_packet[1]);
        Map_QueuePacket((int *)record_packet[5]);
        GsDraw_QueueTexFlush();
    }
    ModelTexture_SendForModel(&viewer_model);
    viewer_model.draw_parts(&viewer_model); /* (Model_DrawSkinned; a map object's Model_DrawPosed) */
    if (viewer_record) {
        ModelTexture_ResetSlots(); /* (what the game draws next sends its own textures again) */
    }
    whole_scissor();
    camera_state = saved;
    GameLoop_SetCameraMatrices(0, 0);
    GsDraw_QueueVu1Matrix(world_screen_matrix);
}

/* The buffers, in game RAM: 0 when there is no room */
int JournalModel_Alloc(void) {
    int i;

    for (i = 0; i < 2; i++) {
        viewer_files[i] = journal_api->game_alloc(journal_mod, FILE_ROOM);
        viewer_works[i] = journal_api->game_alloc(journal_mod, ENTITY_MODEL_WORK_AREA_SIZE);
        viewer_models[i] = journal_api->game_alloc(journal_mod, sizeof(ModelInstance));
        if (viewer_files[i] == NULL || viewer_works[i] == NULL || viewer_models[i] == NULL) {
            return 0;
        }
    }
    record_packets = journal_api->game_alloc(journal_mod, RECORD_PACKETS_ROOM);
    return record_packets != NULL;
}

/* ---- Each frame -------------------------------------------------------------------------------------------- */
/* Called once a game frame, after Input_Update: the journal's window opened, closed and moved on a frame */
void JournalModel_TakeInput(void) {
    int journal;

    if (record_packets == NULL) {
        return; /* (no room in game RAM) */
    }
    Journal_NoteInPlay();
    if (game_status.player_control != 0 && !game_status.bit9) {
        port_journal_new_game(); /* (an empty bestiary for a new game; live.txt kept up to date) */
    }
    /* the world held while it is open */
    journal = port_journal_view.active && !game_status.bit9;
    if (journal && !studio_open) {
        studio_open = TRUE;
        hold_world();
        loaded_type = -1;
    } else if (!journal && studio_open) {
        studio_open = FALSE;
        release_world();
        viewer_ready = FALSE;
        loaded_type = -1;
    }
    if (studio_open) {
        map_draw_state.hud_shown = 0; /* (each frame: kept hidden while open) */
        studio_step();
    }
}
