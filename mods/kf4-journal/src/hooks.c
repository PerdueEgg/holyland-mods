/* The journal's hooks on the game's own functions (holyland_mod.h's api->hook): what the bestiary learns.

   - Attack_HitPlayer: an enemy's blow lands on the player (past the tests that make it do nothing): seen.
   - Attack_HitEntity: the player's blow lands on an enemy: seen.
   - EntityEvent_OnDeath: an enemy killed by the player (the experience it gives is the player's): killed.
   - MapItem_DropFromEnemy and MapItem_Drop: the item a dying enemy drops (its first or second), dropped.

   Game code: built with the game's headers and flags (holyland_mod.cmake). On the game's thread. */
#include <stddef.h>

#include "common.h"
#include "core/game.h"
#include "entity/entity.h"
#include "player/player.h"
#include "journal.h"

extern GameStatus game_status;
extern PlayerState player_state;
extern Entity entity_pool[][0x80];

#define IS_PLAYER(owner) ((owner) == (Entity *)&player_state)

static void (*hit_player)(Unk1B1470Request *, Unk1B1470Extra *);
static void (*hit_entity)(Unk1B1470Request *, Unk1B1470Extra *, Entity *, f32);
static void (*on_death)(Entity *);
static s32 (*drop_from_enemy)(Entity *);
static s32 (*drop)(s32, s32, s32, f32 *, f32, f32 *, f32 *, f32 *, u32);
static Entity *dropping; /* the enemy MapItem_DropFromEnemy is dropping for, NULL none */

static int in_pool(Entity *entity) {
    return entity >= entity_pool[0] && entity <= &entity_pool[1][0x7F];
}

static void journal_hit_player(Unk1B1470Request *request, Unk1B1470Extra *extra) {
    Entity *owner = request->owner;

    /* (Attack_HitPlayer's own tests: a hit that does nothing teaches nothing) */
    if (player_state.hp_now != 0 && game_status.player_control != 0 && !(game_status.update_hold_flags & 1) &&
        request->player_hit_cooldown == 0 && in_pool(owner) && owner->spawn_info != NULL) {
        port_journal_seen(owner->spawn_info->type_id);
    }
    hit_player(request, extra);
}

static void journal_hit_entity(Unk1B1470Request *request, Unk1B1470Extra *extra, Entity *entity, f32 scale) {
    if (IS_PLAYER(request->owner) && entity != NULL && entity->spawn_info != NULL) {
        port_journal_seen(entity->spawn_info->type_id);
    }
    hit_entity(request, extra, entity, scale);
}

static void journal_on_death(Entity *entity) {
    if (((s32)(entity->flags >> 38) & 3) && entity->spawn_info != NULL) { /* (as the experience is given) */
        port_journal_killed(entity->spawn_info->type_id);
    }
    on_death(entity);
}

static s32 journal_drop_from_enemy(Entity *entity) {
    s32 value;

    dropping = entity;
    value = drop_from_enemy(entity);
    dropping = NULL;
    return value;
}

static s32 journal_drop(s32 map, s32 item, s32 priority, f32 *position, f32 floor_y, f32 *offset, f32 *rotation,
                        f32 *scale, u32 flags) {
    s32 value = drop(map, item, priority, position, floor_y, offset, rotation, scale, flags);
    Entity *entity = dropping;

    if (value && priority == 0 && entity != NULL && entity->spawn_info != NULL) {
        if (item == entity->params->drop_item) {
            port_journal_dropped(entity->spawn_info->type_id, 0);
        }
        if (item == entity->params->second_drop_item) {
            port_journal_dropped(entity->spawn_info->type_id, 1);
        }
    }
    return value;
}

int journal_hooks_install(void) {
    int ok = 1;

    ok &= journal_api->hook(journal_mod, "Attack_HitPlayer", (void *)journal_hit_player, (void **)&hit_player);
    ok &= journal_api->hook(journal_mod, "Attack_HitEntity", (void *)journal_hit_entity, (void **)&hit_entity);
    ok &= journal_api->hook(journal_mod, "EntityEvent_OnDeath", (void *)journal_on_death, (void **)&on_death);
    ok &= journal_api->hook(journal_mod, "MapItem_DropFromEnemy", (void *)journal_drop_from_enemy,
                            (void **)&drop_from_enemy);
    ok &= journal_api->hook(journal_mod, "MapItem_Drop", (void *)journal_drop, (void **)&drop);
    return ok;
}

