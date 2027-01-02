#include "game_authoring.h"
#include "gait_playback.h"
#include "project_path.h"
#include "project_save_transaction.h"
#include "native_paint_texture.h"
#include "assembly_projection.h"

#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include <henka/memory.h>
#include "../../engine/src/core/checked.h"
#include "../../engine/src/mesh/skin_binding_internal.h"
#include <henka/dialogue_asset.h>
#include <henka/authoring_modeling.h>
#include <henka/engine.h>
#include <henka/persistence.h>
#include <henka/prefab.h>
#include <henka/script_asset.h>
#include <henka/skeletal_player.h>

#define SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES
#define SANDBOX3D_GAME_AUTHORING_MAX_HISTORY_STEPS 32U
#define SANDBOX3D_GAME_AUTHORING_PROJECT_MANIFEST_PATH "henka.project"
#define SANDBOX3D_GAME_AUTHORING_PROJECT_MANIFEST_SCHEMA_VERSION 1

typedef struct sandbox3d_game_authoring_binding
{
    henka_scene_document_id document_id;
    henka_entity entity;
} sandbox3d_game_authoring_binding;

typedef enum sandbox3d_game_authoring_history_kind
{
    SANDBOX3D_GAME_AUTHORING_HISTORY_OBJECT = 0,
    SANDBOX3D_GAME_AUTHORING_HISTORY_SCENE_NAME,
    SANDBOX3D_GAME_AUTHORING_HISTORY_ASSEMBLY
} sandbox3d_game_authoring_history_kind;

typedef struct sandbox3d_game_authoring_history_entry
{
    sandbox3d_game_authoring_history_kind kind;
    henka_entity entity;
    henka_scene_document_object before;
    henka_scene_document_object after;
    char scene_name_before[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    char scene_name_after[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    henka_scene_document* assembly_before;
    henka_scene_document* assembly_after;
} sandbox3d_game_authoring_history_entry;

/* Per-Play ownership; authored mesh, rig and clip files are never changed.
 * Candidate meshes and cursors are staged across every active instance before
 * the corresponding fixed simulation tick and atomically published afterward. */
typedef struct sandbox3d_native_play_animation
{
    henka_entity entity;
    henka_scene_document_id document_id;
    size_t slot;
    henka_skin_binding* binding;
    henka_skeletal_clip** clips;
    size_t clip_count;
    size_t incoming_slot;
    sandbox3d_gait_profile gait;
    sandbox3d_gait_state motion,candidate_motion;
    henka_skeletal_player player;
    henka_skeletal_player candidate_player;
    henka_skeleton_pose scratch;
    henka_mesh* mesh;
    henka_mesh* candidate_mesh;
    /* Play-owned immutable binding. A used-bone mask admits exact skin
     * matrix reuse, not approximate pose equality or a quality threshold.
     * Always republish the canonical geometry/bounds batch after simulation,
     * even when the owned mesh itself needs no new upload. */
    unsigned char* used_bones;
    henka_skeleton_palette committed_palette;
    henka_skeleton_palette candidate_palette;
    henka_bounds committed_bounds;
    henka_bounds candidate_bounds;
    bool candidate_prepared;
} sandbox3d_native_play_animation;

struct sandbox3d_game_authoring
{
    henka_scene* scene;
    henka_scene_document* document;
    henka_scene_document* saved_document;
    float editor_camera_aspect_fallback;
    sandbox3d_scene_document_bridge* bridge;
    sandbox3d_assembly_projection assembly;
    sandbox3d_project_native_geometry_stage** assembly_stages;
    size_t assembly_stage_count;
    henka_scene_document_id permitted_assembly_translation;
    henka_physics_world* play_world;
    henka_script_state_store* script_state_store;
    henka_script_state_store* project_state_store;
    const henka_script_project_state_grant* project_grants;
    size_t project_grant_count;
    const sandbox3d_door_state_binding* door_states;
    size_t door_state_count;
    sandbox3d_billiards_binding billiards_binding;
    sandbox3d_air_hockey_binding air_hockey_binding;
    sandbox3d_foosball_binding foosball_binding;
    /* Edit-owned state is never borrowed by a live Play host.  The last
     * stopped Play store is retained only for an explicit save operation. */
    henka_script_state_store* play_script_state_store;
    bool play_checkpoint_ready;
    char play_checkpoint_scene[SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES];
    henka_scene* play_scene;
    sandbox3d_scene_document_bridge* play_bridge;
    sandbox3d_play_session* play_session;
    double pending_ticks;
    double tick_compensation;
    sandbox3d_native_play_animation* native_play;
    henka_scene_geometry_change* native_play_changes;
    size_t native_play_count,native_play_capacity;
    uint32_t native_play_remainder;
    henka_audio_system* audio_system;
    henka_asset_manager* audio_asset_manager;
    sandbox3d_game_authoring_input_query play_input_query;
    henka_vec2 play_movement_stick;
    bool play_gamepad_jump;
    void* play_input_user_data;
    henka_vec3 play_observer_position;
    bool play_observer_position_valid;
    char relative_path[SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES];
    char project_root[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char startup_scene_path[
        SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES];
    char saved_startup_scene_path[
        SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES];
    bool project_settings_loaded;
    /* Only the authored dialogue.* project-settings namespace. Neither map
     * owns an HDLG graph or runtime state. A draft is absent when unchanged. */
    henka_settings* saved_dialogue_settings;
    henka_settings* draft_dialogue_settings;
    const henka_settings* runtime_scope; /* standalone route owner borrows this view */
    /* Project source authorities are borrowed. The engine must outlive this
     * coordinator when native or authoring meshes are materialized; the asset
     * manager must outlive it when manager-owned sources are rematerialized. */
    henka_engine* project_engine;
    henka_asset_manager* project_assets;
    sandbox3d_game_authoring_binding* bindings;
    size_t binding_count,inventory_capacity;
    /* Scene entities borrow render meshes. Native primitive sources reconstructed
     * during project open are retained here until the coordinator is destroyed;
     * manager-backed sources remain owned by the asset manager. Prefab snapshots
     * and instance mappings are retained as the borrowed source authority for
     * materialized prefab entities. */
    henka_mesh** owned_project_meshes;
    size_t owned_project_mesh_count;
    henka_prefab** project_prefabs;
    henka_prefab_instance** project_prefab_instances;
    bool* project_prefab_manager_owned;
    size_t project_prefab_count;
    sandbox3d_game_authoring_history_entry history[
        SANDBOX3D_GAME_AUTHORING_MAX_HISTORY_STEPS];
    size_t history_entry_count;
    size_t history_applied_count;
    bool history_replaying;
};

/* All five parallel inventory arrays remain owner-consistent. Prepare
 * every allocation and retain old pointers until complete admission. */
static henka_result sandbox3d_game_authoring_reserve_inventory(
    sandbox3d_game_authoring* a,size_t required)
{
    if(required<=a->inventory_capacity)return HENKA_SUCCESS;
    size_t capacity;
    if(!henka_checked_array_capacity(a->inventory_capacity,required,8U,sizeof(*a->bindings),
        HENKA_SCENE_ENTITY_SLOT_CAPACITY,&capacity))return HENKA_ERROR_LIMIT;
    sandbox3d_game_authoring_binding* bindings=henka_calloc(capacity,sizeof(*bindings));
    henka_mesh** meshes=henka_calloc(capacity,sizeof(*meshes));
    henka_prefab** prefabs=henka_calloc(capacity,sizeof(*prefabs));
    henka_prefab_instance** instances=henka_calloc(capacity,sizeof(*instances));
    bool* owned=henka_calloc(capacity,sizeof(*owned));
    if(!bindings||!meshes||!prefabs||!instances||!owned)
    {
        henka_free(bindings);henka_free(meshes);henka_free(prefabs);henka_free(instances);henka_free(owned);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if(a->binding_count)memcpy(bindings,a->bindings,a->binding_count*sizeof(*bindings));
    if(a->owned_project_mesh_count)memcpy(meshes,a->owned_project_meshes,a->owned_project_mesh_count*sizeof(*meshes));
    if(a->project_prefab_count)
    {
        memcpy(prefabs,a->project_prefabs,a->project_prefab_count*sizeof(*prefabs));
        memcpy(instances,a->project_prefab_instances,a->project_prefab_count*sizeof(*instances));
        memcpy(owned,a->project_prefab_manager_owned,a->project_prefab_count*sizeof(*owned));
    }
    henka_free(a->bindings);henka_free(a->owned_project_meshes);henka_free(a->project_prefabs);
    henka_free(a->project_prefab_instances);henka_free(a->project_prefab_manager_owned);
    a->bindings=bindings;a->owned_project_meshes=meshes;a->project_prefabs=prefabs;
    a->project_prefab_instances=instances;a->project_prefab_manager_owned=owned;a->inventory_capacity=capacity;
    return HENKA_SUCCESS;
}

static void sandbox3d_native_play_release(sandbox3d_native_play_animation* entry)
{
    henka_mesh_destroy(entry->candidate_mesh);
    henka_mesh_destroy(entry->mesh);
    henka_skeleton_palette_destroy(&entry->candidate_palette);
    henka_skeleton_palette_destroy(&entry->committed_palette);
    henka_free(entry->used_bones);
    henka_skeleton_pose_destroy(&entry->scratch);
    for (size_t i=0U;i<entry->clip_count;++i)
        henka_skeletal_clip_destroy(entry->clips[i]);
    henka_free(entry->clips);
    henka_skin_binding_destroy(entry->binding);
    *entry=(sandbox3d_native_play_animation){0};
}

/* Call only after the Play scene owning the borrowed references is gone. */
static void sandbox3d_game_authoring_clear_native_play(sandbox3d_game_authoring* authoring)
{
    for (size_t i=0U;i<authoring->native_play_count;++i)
        sandbox3d_native_play_release(&authoring->native_play[i]);
    henka_free(authoring->native_play);
    henka_free(authoring->native_play_changes);
    authoring->native_play=NULL;
    authoring->native_play_changes=NULL;
    authoring->native_play_count=authoring->native_play_capacity=0U;
    authoring->native_play_remainder=0U;
}

static henka_result sandbox3d_native_play_reserve(sandbox3d_game_authoring* authoring,size_t count)
{
    if (count<=authoring->native_play_capacity) return HENKA_SUCCESS;
    if (count>authoring->binding_count ||
        count>SIZE_MAX/sizeof(*authoring->native_play) ||
        count>SIZE_MAX/sizeof(*authoring->native_play_changes)) return HENKA_ERROR_LIMIT;
    size_t capacity=authoring->native_play_capacity;
    if (capacity<4U) capacity=4U;
    else if (capacity<=SIZE_MAX/2U) capacity*=2U;
    if (capacity<count) capacity=count;
    if (capacity>authoring->binding_count) capacity=authoring->binding_count;
    if (capacity>SIZE_MAX/sizeof(*authoring->native_play) ||
        capacity>SIZE_MAX/sizeof(*authoring->native_play_changes)) capacity=count;
    sandbox3d_native_play_animation* entries=henka_calloc(capacity,sizeof(*entries));
    henka_scene_geometry_change* changes=henka_calloc(capacity,sizeof(*changes));
    if (!entries || !changes)
    {
        henka_free(entries);henka_free(changes);return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (authoring->native_play_count)
        memcpy(entries,authoring->native_play,authoring->native_play_count*sizeof(*entries));
    henka_free(authoring->native_play);
    henka_free(authoring->native_play_changes);
    authoring->native_play=entries;authoring->native_play_changes=changes;
    authoring->native_play_capacity=capacity;
    return HENKA_SUCCESS;
}

/* Build the exact dependency set once. All influence weights in the
 * immutable Play binding are positive by contract; a parent changing an
 * influenced child is covered by comparing the evaluated skin matrix, not
 * by comparing local joint transforms or clip phase. An optional cache
 * allocation failure disables reuse only. The posed mesh and joint queries
 * always use the same evaluated palette. */
static henka_result sandbox3d_native_play_initialize_reuse(
    sandbox3d_native_play_animation* entry)
{
    const henka_skeleton* rig=henka_skin_binding_get_skeleton(entry->binding);
    const henka_authoring_mesh* rest=henka_skin_binding_get_rest_mesh(entry->binding);
    if (!rig || !rig->count || !rest) return HENKA_ERROR_INVALID_STATE;
    unsigned char* used=henka_calloc(rig->count,sizeof(*used));
    if (!used) return HENKA_SUCCESS;
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(rest);
    henka_result r=HENKA_SUCCESS;
    for(size_t i=0U;i<desc.max_vertices && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;
        if(henka_authoring_mesh_get_vertex_id_at(rest,i,&id)!=HENKA_SUCCESS)continue;
        henka_skin_weights weights={0};
        r=henka_skin_binding_get_weights(entry->binding,id,&weights);
        for(size_t j=0U;j<weights.count && r==HENKA_SUCCESS;++j)
        {
            if(weights.influences[j].bone>=rig->count) r=HENKA_ERROR_INVALID_STATE;
            else used[weights.influences[j].bone]=1U;
        }
    }
    if(r==HENKA_SUCCESS)entry->used_bones=used;
    else
    {
        henka_free(used);
        if(r==HENKA_ERROR_OUT_OF_MEMORY)r=HENKA_SUCCESS;
    }
    return r;
}

static bool sandbox3d_native_play_palette_unchanged(
    const sandbox3d_native_play_animation* entry)
{
    if(!entry->used_bones || !entry->mesh || !entry->committed_palette.skin ||
       !entry->candidate_palette.skin ||
       entry->committed_palette.count!=entry->candidate_palette.count)return false;
    for(size_t i=0U;i<entry->committed_palette.count;++i)
    {
        if(entry->used_bones[i] && memcmp(entry->committed_palette.skin[i].m,
            entry->candidate_palette.skin[i].m,sizeof(entry->committed_palette.skin[i].m)))
            return false;
    }
    return true;
}

static henka_result sandbox3d_native_play_prepare_mesh(henka_engine* engine,
    sandbox3d_native_play_animation* entry,henka_scene_geometry_change* change)
{
    henka_authoring_mesh* evaluated=NULL;
    henka_result r=henka_skin_binding_apply_evaluated_pose(entry->binding,
        &entry->candidate_palette,&evaluated);
    if (r==HENKA_SUCCESS)
        r=henka_authoring_mesh_get_bounds(evaluated,&change->bounds.center,&change->bounds.extents);
    if (r==HENKA_SUCCESS)
        r=henka_mesh_create_from_authoring_mesh(engine,evaluated,&entry->candidate_mesh);
    henka_authoring_mesh_destroy(evaluated);
    if (r==HENKA_SUCCESS)
    {
        change->entity=entry->entity;
        change->mesh=entry->candidate_mesh;
        entry->candidate_bounds=change->bounds;
    }
    return r;
}

static void sandbox3d_native_play_discard_candidates(sandbox3d_game_authoring* authoring)
{
    for (size_t i=0U;i<authoring->native_play_count;++i)
    {
        henka_mesh_destroy(authoring->native_play[i].candidate_mesh);
        authoring->native_play[i].candidate_mesh=NULL;
        henka_skeleton_palette_destroy(&authoring->native_play[i].candidate_palette);
        authoring->native_play[i].candidate_prepared=false;
    }
}

henka_result sandbox3d_game_authoring_get_native_joint_model(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id actor,
    size_t joint,henka_mat4* out)
{
    if (!authoring || !out || !actor) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<authoring->native_play_count;++i)
    {
        const sandbox3d_native_play_animation* entry=&authoring->native_play[i];
        if (actor!=entry->document_id) continue;
        const henka_skeleton* rig=henka_skin_binding_get_skeleton(entry->binding);
        if (joint>=rig->count) return HENKA_ERROR_INVALID_ARGUMENT;
        if (!entry->committed_palette.pose_global || joint>=entry->committed_palette.count)
            return HENKA_ERROR_INVALID_STATE;
        *out=entry->committed_palette.pose_global[joint];
        return HENKA_SUCCESS;
    }
    return HENKA_ERROR_INVALID_STATE;
}

henka_result sandbox3d_game_authoring_bind_gait(sandbox3d_game_authoring* authoring,
    henka_scene_document_id actor,const sandbox3d_gait_profile* profile)
{
    if (!authoring || !actor || !profile) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<authoring->native_play_count;++i)
    {
        sandbox3d_native_play_animation* e=&authoring->native_play[i];
        if (e->document_id!=actor) continue;
        if (e->player.incoming || e->slot!=profile->idle ||
            e->player.active_mode!=HENKA_SKELETAL_LOOP) return HENKA_ERROR_INVALID_STATE;
        const henka_result validation=sandbox3d_validate_gait(profile,e->clips,e->clip_count);
        if (validation!=HENKA_SUCCESS) return validation;
        sandbox3d_gait_state motion={0};
        henka_result r=sandbox3d_play_session_bind_stride(authoring->play_session,actor,&motion.clock);
        if (r!=HENKA_SUCCESS) return r;
        e->motion=motion;
        e->gait=*profile;
        return HENKA_SUCCESS;
    }
    return HENKA_ERROR_INVALID_STATE;
}

static henka_result sandbox3d_native_play_prepare_tick(sandbox3d_game_authoring* authoring,
    size_t* count,uint32_t* remainder,bool after_physics)
{
    /* Skeletal clip ticks are milliseconds. Carry the exact 1000/60 fraction
     * across fixed simulation ticks, never use wall-clock/frame duration. */
    const uint32_t numerator=authoring->native_play_remainder+HENKA_SKELETAL_TICKS_PER_SECOND;
    const uint32_t ticks=numerator/SANDBOX3D_PLAY_TICKS_PER_SECOND;
    *remainder=numerator%SANDBOX3D_PLAY_TICKS_PER_SECOND;
    for (size_t i=0U;i<authoring->native_play_count;++i)
    {
        sandbox3d_native_play_animation* entry=&authoring->native_play[i];
        if ((entry->gait.fade_ms!=0U)!=after_physics) continue;
        if (!after_physics && !entry->player.playing) continue;
        entry->candidate_player=entry->player;
        if (after_physics) entry->candidate_motion=entry->motion;
        henka_result r=after_physics?sandbox3d_gait_prepare(authoring->play_session,authoring->play_scene,
            entry->entity,henka_skin_binding_get_skeleton(entry->binding),&entry->gait,
            entry->clips,entry->slot,&entry->candidate_motion,&entry->candidate_player,&entry->scratch):
            henka_skeletal_player_advance(&entry->candidate_player,ticks,&entry->scratch);
        if(r==HENKA_SUCCESS)
            r=henka_skeleton_evaluate(henka_skin_binding_get_skeleton(entry->binding),
                &entry->scratch,&entry->candidate_palette);
        henka_scene_geometry_change* change=&authoring->native_play_changes[i];
        if(r==HENKA_SUCCESS && sandbox3d_native_play_palette_unchanged(entry))
        {
            /* Exact equality of every contributing matrix means every
             * normalized weighted vertex, topology, normal, tangent and
             * bound are the previously validated Cartesian result. Keep
             * the same mesh, but still republish after simulation. */
            change->entity=entry->entity;change->mesh=entry->mesh;
            change->bounds=entry->committed_bounds;
            entry->candidate_bounds=entry->committed_bounds;
        }
        else if(r==HENKA_SUCCESS)
            r=sandbox3d_native_play_prepare_mesh(authoring->project_engine,entry,change);
        if (r!=HENKA_SUCCESS)
        {
            sandbox3d_native_play_discard_candidates(authoring);
            return r;
        }
        entry->candidate_prepared=true;
        ++*count;
    }
    return HENKA_SUCCESS;
}

static void sandbox3d_game_authoring_destroy_history_entry(sandbox3d_game_authoring_history_entry* entry)
{
    henka_scene_document_destroy(entry->assembly_before);
    henka_scene_document_destroy(entry->assembly_after);
    memset(entry,0,sizeof(*entry));
}

/* Keep unpublished generations only while a live or reversible scene
 * snapshot references their root. Published assets are durable. */
static void sandbox3d_game_authoring_prune_assembly_stages(sandbox3d_game_authoring* a)
{
    size_t kept=0U;
    for(size_t i=0U;i<a->assembly_stage_count;++i)
    {
        sandbox3d_project_native_geometry_stage* stage=a->assembly_stages[i];
        henka_scene_document_id id=sandbox3d_project_native_geometry_stage_assembly_root(stage);
        henka_scene_document_object ignored;
        bool used=id && henka_scene_document_get_object(a->document,id,&ignored)==HENKA_SUCCESS;
        for(size_t j=0U;j<a->history_entry_count&&!used;++j)
        {
            const sandbox3d_game_authoring_history_entry* e=&a->history[j];
            used=(e->assembly_before && henka_scene_document_get_object(e->assembly_before,id,&ignored)==HENKA_SUCCESS) ||
                 (e->assembly_after && henka_scene_document_get_object(e->assembly_after,id,&ignored)==HENKA_SUCCESS);
        }
        if(used && sandbox3d_project_native_geometry_stage_is_pending(stage)) a->assembly_stages[kept++]=stage;
        else sandbox3d_project_destroy_native_geometry_stage(stage);
    }
    a->assembly_stage_count=kept;
}

static void sandbox3d_game_authoring_clear_history(
    sandbox3d_game_authoring* authoring)
{
    if (authoring == NULL || authoring->history_replaying)
    {
        return;
    }
    for(size_t i=0;i<authoring->history_entry_count;++i) sandbox3d_game_authoring_destroy_history_entry(&authoring->history[i]);
    authoring->history_entry_count = 0U;
    authoring->history_applied_count = 0U;
    sandbox3d_game_authoring_prune_assembly_stages(authoring);
}

static bool sandbox3d_game_authoring_authored_state_equal(
    const henka_scene_document_object* left,
    const henka_scene_document_object* right)
{
    return left != NULL && right != NULL &&
        memcmp(left, right, sizeof(*left)) == 0;
}

static sandbox3d_game_authoring_history_entry*
sandbox3d_game_authoring_begin_history_entry(
    sandbox3d_game_authoring* authoring)
{
    if (authoring == NULL || authoring->history_replaying)
    {
        return NULL;
    }
    if (authoring->history_applied_count < authoring->history_entry_count)
    {
        for(size_t i=authoring->history_applied_count;i<authoring->history_entry_count;++i)
            sandbox3d_game_authoring_destroy_history_entry(&authoring->history[i]);
        authoring->history_entry_count = authoring->history_applied_count;
    }
    if (authoring->history_entry_count >=
        SANDBOX3D_GAME_AUTHORING_MAX_HISTORY_STEPS)
    {
        sandbox3d_game_authoring_destroy_history_entry(&authoring->history[0]);
        memmove(
            &authoring->history[0],
            &authoring->history[1],
            (SANDBOX3D_GAME_AUTHORING_MAX_HISTORY_STEPS - 1U) *
                sizeof(authoring->history[0]));
        authoring->history_entry_count =
            SANDBOX3D_GAME_AUTHORING_MAX_HISTORY_STEPS - 1U;
        authoring->history_applied_count = authoring->history_entry_count;
    }
    sandbox3d_game_authoring_history_entry* entry=&authoring->history[authoring->history_entry_count++];
    memset(entry,0,sizeof(*entry));
    return entry;
}

static void sandbox3d_game_authoring_append_history(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    const henka_scene_document_object* before,
    const henka_scene_document_object* after)
{
    if (authoring == NULL || entity == HENKA_INVALID_ENTITY ||
        before == NULL || after == NULL ||
        sandbox3d_game_authoring_authored_state_equal(before, after))
    {
        return;
    }
    {
        sandbox3d_game_authoring_history_entry* entry =
            sandbox3d_game_authoring_begin_history_entry(authoring);
        if (entry == NULL)
        {
            return;
        }
        entry->kind = SANDBOX3D_GAME_AUTHORING_HISTORY_OBJECT;
        entry->entity = entity;
        entry->before = *before;
        entry->after = *after;
    }
    authoring->history_applied_count = authoring->history_entry_count;
    sandbox3d_game_authoring_prune_assembly_stages(authoring);
}

static void sandbox3d_game_authoring_append_scene_name_history(
    sandbox3d_game_authoring* authoring,
    const char* before,
    const char* after)
{
    sandbox3d_game_authoring_history_entry* entry;
    if (authoring == NULL || before == NULL || after == NULL ||
        strcmp(before, after) == 0)
    {
        return;
    }
    entry = sandbox3d_game_authoring_begin_history_entry(authoring);
    if (entry == NULL)
    {
        return;
    }
    entry->kind = SANDBOX3D_GAME_AUTHORING_HISTORY_SCENE_NAME;
    entry->entity = HENKA_INVALID_ENTITY;
    memcpy(entry->scene_name_before, before, strlen(before) + 1U);
    memcpy(entry->scene_name_after, after, strlen(after) + 1U);
    authoring->history_applied_count = authoring->history_entry_count;
    sandbox3d_game_authoring_prune_assembly_stages(authoring);
}

static size_t sandbox3d_game_authoring_find_binding(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity)
{
    size_t index;
    if (authoring == NULL || entity == HENKA_INVALID_ENTITY)
    {
        return SIZE_MAX;
    }
    for (index = 0U; index < authoring->binding_count; ++index)
    {
        if (authoring->bindings[index].entity == entity)
        {
            return index;
        }
    }
    return SIZE_MAX;
}

static bool sandbox3d_game_authoring_material_definition_resources_match(
    const henka_material* effective,
    const henka_material* definition)
{
    /* The scene document does not own per-instance terrain-layer values.
     * Preserve definition authority and reject an unsupported difference
     * instead of silently losing authored scalar or texture changes. */
    return effective != NULL && definition != NULL &&
        effective->shader == definition->shader &&
        henka_material_terrain_layers_equal(effective,definition);
}

static henka_result sandbox3d_game_authoring_capture_texture_overrides(
    const sandbox3d_game_authoring* authoring,
    const henka_material* effective,
    const henka_material* definition,
    henka_scene_document_renderer* renderer)
{
    const henka_texture* effective_textures[] = {
        effective->base_color_texture,
        effective->normal_texture,
        effective->metallic_roughness_texture,
        effective->occlusion_texture,
        effective->emissive_texture,
        effective->transmission_texture,
        effective->thickness_texture};
    const henka_texture* definition_textures[] = {
        definition->base_color_texture,
        definition->normal_texture,
        definition->metallic_roughness_texture,
        definition->occlusion_texture,
        definition->emissive_texture,
        definition->transmission_texture,
        definition->thickness_texture};
    const uint32_t texture_override_bits[] = {
        HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR,
        HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_NORMAL,
        HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_METALLIC_ROUGHNESS,
        HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_OCCLUSION,
        HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_EMISSIVE,
        HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_TRANSMISSION,
        HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_THICKNESS};
    char* texture_paths[] = {
        renderer->base_color_texture_path,
        renderer->normal_texture_path,
        renderer->metallic_roughness_texture_path,
        renderer->occlusion_texture_path,
        renderer->emissive_texture_path,
        renderer->transmission_texture_path,
        renderer->thickness_texture_path};
    size_t texture_index;

    if (authoring == NULL || effective == NULL || definition == NULL ||
        renderer == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    const henka_texture_descriptor fallback = henka_texture_descriptor_default_color();
    renderer->texture_descriptor_mask = 0U;
    renderer->texture_override_mask = 0U;
    for (texture_index = 0U;
         texture_index < sizeof(effective_textures) / sizeof(effective_textures[0]);
         ++texture_index)
    {
        henka_asset_metadata metadata;
        if (effective_textures[texture_index] == definition_textures[texture_index])
        {
            continue;
        }
        renderer->texture_override_mask |= texture_override_bits[texture_index];
        if (effective_textures[texture_index] == NULL)
        {
            continue;
        }
        if (authoring->project_assets == NULL ||
            henka_assets_get_texture_metadata(
                authoring->project_assets,
                effective_textures[texture_index],
                &metadata) != HENKA_SUCCESS ||
            !metadata.has_texture_descriptor || metadata.source_path == NULL ||
            henka_assets_validate_project_texture_source(authoring->project_assets,
                authoring->project_root, effective_textures[texture_index]) != HENKA_SUCCESS ||
            strlen(metadata.source_path) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
            snprintf(
                texture_paths[texture_index],
                HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES,
                "%s",
                metadata.source_path) < 0)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (!henka_texture_descriptor_equal(&metadata.texture_descriptor, &fallback))
        {
            renderer->texture_descriptor_mask |= texture_override_bits[texture_index];
            renderer->texture_descriptors[texture_index] = metadata.texture_descriptor;
        }
    }
    return HENKA_SUCCESS;
}

/* Native geometry has no file-level shader fallback when the document omits
 * an explicit material. Preserve this implicit renderer authority: enabling
 * a default shader is not itself an authored scalar/texture override. */
static bool sandbox3d_game_authoring_implicit_native_renderer(const henka_scene_document_object* object)
{
    return object && !object->renderer.material_override && !object->renderer.material_path[0] &&
        !object->renderer.texture_override_mask &&
        (object->source.kind==HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE ||
         object->source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH);
}

static henka_result sandbox3d_game_authoring_build_object(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_object* out_object)
{
    const henka_scene* scene;
    henka_scene_object_info info;
    henka_interaction_desc interaction;
    henka_material material;
    henka_material definition_material;
    henka_asset_metadata material_metadata={0};
    const henka_material_asset* material_asset = NULL;
    bool material_asset_overridden = false;
    uint64_t material_asset_revision = 0U;
    int written;
    scene = authoring == NULL ? NULL : authoring->scene;
    if (scene == NULL || out_object == NULL ||
        !henka_scene_is_entity_valid(scene, entity) ||
        henka_scene_get_entity_info(scene, entity, &info) != HENKA_SUCCESS ||
        henka_scene_get_entity_interaction(scene, entity, &interaction) != HENKA_SUCCESS ||
        henka_scene_get_entity_material(scene, entity, &material) != HENKA_SUCCESS ||
        henka_scene_get_entity_material_asset(scene, entity, &material_asset) != HENKA_SUCCESS ||
        henka_scene_get_entity_material_asset_state(
            scene,
            entity,
            &material_asset_revision,
            &material_asset_overridden) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    (void)material_asset_revision;
    *out_object = henka_scene_document_object_default();
    written = snprintf(
        out_object->name,
        sizeof(out_object->name),
        "%s",
        info.name == NULL ? "Object" : info.name);
    if (written < 0 || (size_t)written >= sizeof(out_object->name))
    {
        return HENKA_ERROR_LIMIT;
    }
    out_object->visible = info.visible;
    out_object->transform = info.transform;
    out_object->renderer.enabled = info.renderer_enabled;
    out_object->renderer.material_type = material.type;
    out_object->renderer.base_color_uv_set = material.base_color_uv_set;
    out_object->renderer.normal_uv_set = material.normal_uv_set;
    out_object->renderer.metallic_roughness_uv_set = material.metallic_roughness_uv_set;
    out_object->renderer.occlusion_uv_set = material.occlusion_uv_set;
    out_object->renderer.emissive_uv_set = material.emissive_uv_set;
    out_object->renderer.transmission_uv_set = material.transmission_uv_set;
    out_object->renderer.thickness_uv_set = material.thickness_uv_set;
    out_object->renderer.base_color = material.base_color;
    out_object->renderer.metallic = material.metallic;
    out_object->renderer.roughness = material.roughness;
    out_object->renderer.emissive = material.emissive_color;
    out_object->renderer.emissive_strength = material.emissive_strength;
    out_object->renderer.specular_factor = material.specular_factor;
    out_object->renderer.specular_color = material.specular_color;
    out_object->renderer.ior = material.ior;
    out_object->renderer.transmission = material.transmission;
    out_object->renderer.thickness = material.thickness;
    out_object->renderer.attenuation_distance = material.attenuation_distance;
    out_object->renderer.attenuation_color = material.attenuation_color;
    out_object->renderer.subsurface = material.subsurface;
    out_object->renderer.subsurface_color = material.subsurface_color;
    out_object->renderer.normal_scale = material.normal_scale;
    out_object->renderer.occlusion_strength = material.occlusion_strength;
    out_object->renderer.clearcoat = material.clearcoat;
    out_object->renderer.clearcoat_roughness = material.clearcoat_roughness;
    out_object->renderer.alpha_cutoff = material.alpha_cutoff;
    out_object->renderer.alpha_mode = material.alpha_mode;
    out_object->renderer.use_texture = material.use_texture;
    out_object->renderer.use_lighting = material.use_lighting;
    out_object->renderer.depth_test = material.depth_test;
    out_object->renderer.double_sided = material.double_sided;
    out_object->renderer.cast_shadows = material.cast_shadows;
    out_object->renderer.receive_shadows = material.receive_shadows;
    out_object->renderer.sheen_color = material.sheen_color;
    out_object->renderer.sheen_roughness = material.sheen_roughness;
    if (material_asset != NULL &&
        (authoring->project_assets == NULL ||
            henka_assets_get_material_asset_material(
                material_asset,
                &definition_material) != HENKA_SUCCESS ||
            !sandbox3d_game_authoring_material_definition_resources_match(
                &material,
                &definition_material) ||
            (material_asset_overridden &&
                sandbox3d_game_authoring_capture_texture_overrides(
                    authoring,
                    &material,
                    &definition_material,
                    &out_object->renderer) != HENKA_SUCCESS)))
    {
        /* Manager-owned definitions remain asset authority. Resource
         * dependencies are captured only as stable paths for explicit
         * supported instance overrides; terrain resources remain external. */
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (material_asset == NULL &&
            (material.base_color_texture != NULL ||
             material.normal_texture != NULL ||
             material.metallic_roughness_texture != NULL ||
             material.occlusion_texture != NULL ||
             material.emissive_texture != NULL ||
             material.transmission_texture != NULL ||
             material.thickness_texture != NULL ||
             material.terrain_layers_enabled))
    {
        /* An inline document cannot reconstruct borrowed resource pointers.
         * Reject instead of silently retaining a second authority. */
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (material_asset != NULL)
    {
        if (authoring->project_assets == NULL ||
            henka_assets_get_material_metadata(
                authoring->project_assets,
                material_asset,
                &material_metadata) != HENKA_SUCCESS ||
            material_metadata.source_path == NULL ||
            strlen(material_metadata.source_path) >=
                sizeof(out_object->renderer.material_path))
        {
            /* A manager-owned definition is persisted by source identity. If
             * that identity is unavailable, reject capture instead of
             * discarding the asset authority or inventing inline truth. */
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (snprintf(
                out_object->renderer.material_path,
                sizeof(out_object->renderer.material_path),
                "%s",
                material_metadata.source_path) < 0)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    /* Pointer-free inline material state is document-owned only when no
     * manager-owned definition or borrowed texture state is attached. */
    out_object->renderer.material_override =
        material_asset_overridden ||
        out_object->renderer.texture_override_mask != 0U ||
        (material_asset == NULL && material.shader != NULL);
    if (material_asset != NULL && !out_object->renderer.material_override &&
        !out_object->renderer.texture_override_mask && !out_object->renderer.texture_descriptor_mask &&
        material_metadata.loaded && !material_metadata.fallback &&
        (sandbox3d_scene_runtime_material_path(material_metadata.source_path) ||
         sandbox3d_scene_metadata_is_native_material(material_metadata.source_path)))
    {
        const size_t binding = sandbox3d_game_authoring_find_binding(authoring, entity);
        henka_scene_document_object original = {0};
        if (binding != SIZE_MAX && authoring->document &&
            henka_scene_document_get_object(authoring->document,
                authoring->bindings[binding].document_id, &original) == HENKA_SUCCESS &&
            !original.renderer.material_override &&
            !original.renderer.texture_override_mask && !original.renderer.texture_descriptor_mask &&
            original.renderer.material_type == out_object->renderer.material_type &&
            !strcmp(original.renderer.material_path, out_object->renderer.material_path))
        {
            /* With the same native definition and no instance override, the
             * live material is borrowed definition authority, not an edit of
             * the document's dormant inline renderer values. Preserve those
             * authored fields exactly; renderer visibility is independent. */
            out_object->renderer = original.renderer;
            out_object->renderer.enabled = info.renderer_enabled;
        }
    }
    if (material_asset==NULL && material.shader && !out_object->renderer.texture_override_mask &&
        authoring->project_assets && sandbox3d_native_basic_material(authoring->project_assets,&material))
    {
        const size_t binding=sandbox3d_game_authoring_find_binding(authoring,entity);
        henka_scene_document_object original = {0};
        const henka_material defaults=henka_material_default();
        if (binding!=SIZE_MAX && authoring->document &&
            henka_scene_document_get_object(authoring->document,authoring->bindings[binding].document_id,&original)==HENKA_SUCCESS &&
            sandbox3d_game_authoring_implicit_native_renderer(&original) &&
            sandbox3d_scene_document_bridge_material_scalars_equal(&material,&defaults))
        {
            /* Existing document default is unchanged. Preserve even its
             * ignored inline values rather than rewriting on load/save. */
            out_object->renderer=original.renderer;
            out_object->renderer.enabled=info.renderer_enabled;
        }
    }
    out_object->interaction.enabled = interaction.enabled;
    out_object->interaction.max_distance = interaction.max_distance;
    henka_entity proxy=HENKA_INVALID_ENTITY,parent=HENKA_INVALID_ENTITY;
    if(henka_scene_get_entity_interaction_proxy_parent(scene,entity,&proxy)!=HENKA_SUCCESS ||
       henka_scene_get_entity_parent(scene,entity,&parent)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if(proxy!=HENKA_INVALID_ENTITY)
    {
        const size_t proxy_index=sandbox3d_game_authoring_find_binding(authoring,proxy);
        if(proxy!=parent || proxy_index==SIZE_MAX) return HENKA_ERROR_INVALID_STATE;
        out_object->interaction.proxy_parent_id=authoring->bindings[proxy_index].document_id;
    }
    written = snprintf(
        out_object->interaction.prompt,
        sizeof(out_object->interaction.prompt),
        "%s",
        interaction.prompt == NULL ? "" : interaction.prompt);
    if (written < 0 || (size_t)written >= sizeof(out_object->interaction.prompt))
    {
        return HENKA_ERROR_LIMIT;
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_set_project_root(
    sandbox3d_game_authoring* authoring,
    const char* project_root)
{
    int written;
    if (authoring == NULL || project_root == NULL || project_root[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    written = snprintf(
        authoring->project_root,
        sizeof(authoring->project_root),
        "%s",
        project_root);
    if (written < 0) return HENKA_ERROR_INVALID_ARGUMENT;
    if ((size_t)written >= sizeof(authoring->project_root)) return HENKA_ERROR_LIMIT;
    return authoring->bridge != NULL
        ? sandbox3d_scene_document_bridge_set_project_assets(
            authoring->bridge, authoring->project_assets, authoring->project_root)
        : HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_get_project_manifest_path(
    const char* project_root,
    char** out_manifest_path)
{
    if (project_root == NULL || project_root[0] == '\0' ||
        out_manifest_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_path_resolve_confined(
        project_root,
        SANDBOX3D_GAME_AUTHORING_PROJECT_MANIFEST_PATH,
        out_manifest_path);
}

static henka_result sandbox3d_game_authoring_build_project_manifest(
    const char* project_root,
    const char* relative_path,
    henka_settings** out_settings)
{
    henka_settings* settings = NULL;
    char* scene_path = NULL;
    henka_result result;

    if (project_root == NULL || relative_path == NULL ||
        relative_path[0] == '\0' || out_settings == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_settings = NULL;
    result = henka_path_resolve_confined(
        project_root,
        relative_path,
        &scene_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    henka_free(scene_path);
    result = henka_settings_create(&settings);
    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_set_int(
            settings,
            "schema_version",
            SANDBOX3D_GAME_AUTHORING_PROJECT_MANIFEST_SCHEMA_VERSION);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_set_string(
            settings,
            "startup_scene",
            relative_path);
    }
    if (result == HENKA_SUCCESS)
    {
        *out_settings = settings;
        settings = NULL;
    }
    henka_settings_destroy(settings);
    return result;
}

/* Optional player binding is scoped to the manifest's startup scene;
 * absent mode is legacy free-fly. Never guess an authored player identity. */
static henka_result sandbox3d_game_authoring_read_player_binding(
    const henka_settings* settings, henka_scene_document_id* out_id, float* out_eye)
{
    const char* mode = henka_settings_get_string(settings, "player_mode", "free_fly");
    const bool has_id = henka_settings_has_key(settings,"player_controller_id");
    const bool has_eye = henka_settings_has_key(settings,"player_eye_height");
    *out_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    *out_eye = 0.0f;
    if (strcmp(mode,"free_fly") == 0)
        return !has_id && !has_eye ? HENKA_SUCCESS : HENKA_ERROR_INVALID_ARGUMENT;
    if (strcmp(mode,"controller") != 0 || !has_id || !has_eye)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const char* id = henka_settings_get_string(settings,"player_controller_id","");
    const char* eye = henka_settings_get_string(settings,"player_eye_height","");
    if (!*id || !*eye) return HENKA_ERROR_INVALID_ARGUMENT;
    uint64_t parsed_id = 0U;
    for (const char* cursor = id; *cursor; ++cursor)
    {
        if (*cursor < '0' || *cursor > '9' ||
            parsed_id > (UINT64_MAX - (uint64_t)(*cursor-'0'))/10U)
            return HENKA_ERROR_INVALID_ARGUMENT;
        parsed_id = parsed_id*10U + (uint64_t)(*cursor-'0');
    }
    char* end = NULL;
    errno = 0;
    const float height = strtof(eye,&end);
    if (!parsed_id || *end || end == eye || errno || !isfinite(height))
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_id = parsed_id;
    *out_eye = height;
    return HENKA_SUCCESS;
}

/* The dialogue. namespace binds one canonical decimal document identity
 * in the startup scene to one authored project-relative HDLG asset. */
static henka_result sandbox3d_game_authoring_dialogue_key(
    const char* key,henka_scene_document_id* out_id)
{
    const char prefix[]="dialogue";
    *out_id=HENKA_INVALID_SCENE_DOCUMENT_ID;
    for (size_t i=0U;i<sizeof(prefix)-1U;++i)
    {
        const unsigned char character=(unsigned char)key[i];
        if (!character || tolower(character)!=(int)prefix[i]) return HENKA_SUCCESS;
    }
    const char* cursor=key+sizeof(prefix)-1U;
    if (*cursor && *cursor!='.') return HENKA_SUCCESS; /* unrelated key */
    if (strncmp(key,prefix,sizeof(prefix)-1U)!=0 || *cursor!='.')
        return HENKA_ERROR_INVALID_ARGUMENT;
    ++cursor;
    if (*cursor<'1' || *cursor>'9') return HENKA_ERROR_INVALID_ARGUMENT;
    uint64_t id=0U;
    for (;*cursor;++cursor)
    {
        if (*cursor<'0' || *cursor>'9' || id>(UINT64_MAX-(uint64_t)(*cursor-'0'))/10U)
            return HENKA_ERROR_INVALID_ARGUMENT;
        id=id*10U+(uint64_t)(*cursor-'0');
    }
    *out_id=id;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_count_dialogue_bindings(
    const henka_settings* settings,const char* project_root,size_t* out_count)
{
    *out_count=0U;
    const size_t count=henka_settings_get_entry_count(settings);
    for (size_t i=0U;i<count;++i)
    {
        const char* key=NULL;
        const char* value=NULL;
        henka_scene_document_id id=HENKA_INVALID_SCENE_DOCUMENT_ID;
        henka_result result=henka_settings_get_entry_at(settings,i,&key,&value);
        if (result==HENKA_SUCCESS) result=sandbox3d_game_authoring_dialogue_key(key,&id);
        if (result!=HENKA_SUCCESS) return result;
        if (id==HENKA_INVALID_SCENE_DOCUMENT_ID) continue;
        if (!value || !*value) return HENKA_ERROR_INVALID_ARGUMENT;
        if (project_root)
        {
            char* path=NULL;
            result=henka_path_resolve_confined(project_root,value,&path);
            henka_free(path);
            if (result!=HENKA_SUCCESS) return result;
        }
        ++*out_count;
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_copy_dialogue_settings(
    const henka_settings* source, henka_settings** out)
{
    henka_settings* copy = NULL;
    henka_result result = henka_settings_create(&copy);
    for (size_t i=0U; result==HENKA_SUCCESS && i<henka_settings_get_entry_count(source); ++i)
    {
        const char* key=NULL;
        const char* value=NULL;
        henka_scene_document_id id=HENKA_INVALID_SCENE_DOCUMENT_ID;
        result=henka_settings_get_entry_at(source,i,&key,&value);
        if(result==HENKA_SUCCESS) result=sandbox3d_game_authoring_dialogue_key(key,&id);
        if(result==HENKA_SUCCESS && id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
            result=henka_settings_set_string(copy,key,value);
    }
    if(result==HENKA_SUCCESS) { *out=copy; copy=NULL; }
    henka_settings_destroy(copy);
    return result;
}

static void sandbox3d_game_authoring_format_dialogue_key(
    henka_scene_document_id id, char key[32])
{
    (void)snprintf(key,32U,"dialogue.%llu",(unsigned long long)id);
}

static bool sandbox3d_game_authoring_is_startup_document(
    const sandbox3d_game_authoring* authoring)
{
    bool same=false;
    return authoring->project_settings_loaded && authoring->relative_path[0] &&
        sandbox3d_project_path_equal(authoring->relative_path,authoring->startup_scene_path,&same)==HENKA_SUCCESS && same;
}

static const henka_settings* sandbox3d_game_authoring_effective_dialogue_settings(
    const sandbox3d_game_authoring* authoring)
{
    return authoring->draft_dialogue_settings ? authoring->draft_dialogue_settings : authoring->saved_dialogue_settings;
}

/* A persisted binding remains protected until its staged removal is saved.
 * Discard alone must never resurrect a binding to a disabled/deleted object. */
bool sandbox3d_game_authoring_dialogue_protects_object(
    const sandbox3d_game_authoring* authoring, henka_scene_document_id id)
{
    char key[32];
    if(!authoring || !sandbox3d_game_authoring_is_startup_document(authoring)) return false;
    sandbox3d_game_authoring_format_dialogue_key(id,key);
    return henka_settings_has_key(authoring->saved_dialogue_settings,key) ||
           henka_settings_has_key(authoring->draft_dialogue_settings,key);
}

static henka_result sandbox3d_game_authoring_merge_dialogue_settings(
    const sandbox3d_game_authoring* authoring, henka_settings* manifest,
    henka_settings** out_committed)
{
    henka_settings* disk=NULL;
    henka_settings* committed=NULL;
    henka_result result=sandbox3d_game_authoring_copy_dialogue_settings(manifest,&disk);
    if(result==HENKA_SUCCESS && authoring->saved_dialogue_settings &&
        !henka_settings_equal(disk,authoring->saved_dialogue_settings))
        result=HENKA_ERROR_INVALID_STATE;
    if(result==HENKA_SUCCESS && authoring->draft_dialogue_settings)
    {
        bool same_startup=false;
        result=sandbox3d_project_path_equal(authoring->saved_startup_scene_path,
            henka_settings_get_string(manifest,"startup_scene",""),&same_startup);
        if(result==HENKA_SUCCESS && !same_startup) result=HENKA_ERROR_INVALID_STATE;
    }
    if(result==HENKA_SUCCESS && authoring->draft_dialogue_settings)
    {
        for(size_t i=0U;result==HENKA_SUCCESS && i<henka_settings_get_entry_count(disk);++i)
        {
            const char* key=NULL;
            const char* value=NULL;
            result=henka_settings_get_entry_at(disk,i,&key,&value);
            if(result==HENKA_SUCCESS) result=henka_settings_remove(manifest,key);
        }
        const henka_settings* draft=authoring->draft_dialogue_settings;
        for(size_t i=0U;result==HENKA_SUCCESS && i<henka_settings_get_entry_count(draft);++i)
        {
            const char* key=NULL;
            const char* value=NULL;
            result=henka_settings_get_entry_at(draft,i,&key,&value);
            if(result==HENKA_SUCCESS) result=henka_settings_set_string(manifest,key,value);
        }
    }
    if(result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_copy_dialogue_settings(manifest,&committed);
    if(result==HENKA_SUCCESS) { *out_committed=committed; committed=NULL; }
    henka_settings_destroy(committed);
    henka_settings_destroy(disk);
    return result;
}

static henka_result sandbox3d_game_authoring_validate_dialogue_settings(
    const henka_settings* bindings,const char* project_root,
    const henka_scene_document* document)
{
    for(size_t i=0U;i<henka_settings_get_entry_count(bindings);++i)
    {
        const char* key=NULL;
        const char* path=NULL;
        henka_scene_document_id id=HENKA_INVALID_SCENE_DOCUMENT_ID;
        henka_scene_document_object object;
        henka_dialogue_asset* asset=NULL;
        henka_result result=henka_settings_get_entry_at(bindings,i,&key,&path);
        if(result==HENKA_SUCCESS) result=sandbox3d_game_authoring_dialogue_key(key,&id);
        if(result==HENKA_SUCCESS && (id==HENKA_INVALID_SCENE_DOCUMENT_ID ||
            henka_scene_document_get_object(document,id,&object)!=HENKA_SUCCESS || !object.interaction.enabled))
            result=HENKA_ERROR_INVALID_ARGUMENT;
        if(result==HENKA_SUCCESS) result=henka_dialogue_asset_load_file(project_root,path,&asset);
        henka_dialogue_asset_destroy(asset);
        if(result!=HENKA_SUCCESS) return result;
    }
    return HENKA_SUCCESS;
}

/* A startup switch must not silently reinterpret scene-local document IDs.
 * Scene moves retain identity through the existing move transaction. */
static henka_result sandbox3d_game_authoring_update_startup_binding(
    henka_settings* settings, const char* new_path)
{
    henka_scene_document_id player = HENKA_INVALID_SCENE_DOCUMENT_ID;
    float eye = 0.0f;
    bool same_path = false;
    size_t dialogue_count=0U;
    henka_result result = sandbox3d_game_authoring_read_player_binding(settings,&player,&eye);
    if (result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_count_dialogue_bindings(settings,NULL,&dialogue_count);
    if (result == HENKA_SUCCESS && (player != HENKA_INVALID_SCENE_DOCUMENT_ID || dialogue_count))
    {
        result = sandbox3d_project_path_equal(
            henka_settings_get_string(settings,"startup_scene",""),new_path,&same_path);
        if (result == HENKA_SUCCESS && !same_path) result = HENKA_ERROR_INVALID_STATE;
    }
    if (result == HENKA_SUCCESS) result = henka_settings_set_string(settings,"startup_scene",new_path);
    return result;
}

static henka_result sandbox3d_game_authoring_load_project_manifest_candidate(
    const char* project_root,
    const char* fallback_relative_path,
    henka_settings** out_settings,
    bool* out_manifest_exists)
{
    FILE* manifest_file = NULL;
    henka_settings* settings = NULL;
    char* manifest_path = NULL;
    char* startup_scene_path = NULL;
    const char* startup_scene;
    henka_result result;

    if (project_root == NULL || project_root[0] == '\0' ||
        fallback_relative_path == NULL || fallback_relative_path[0] == '\0' ||
        out_settings == NULL || out_manifest_exists == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_settings = NULL;
    *out_manifest_exists = false;
    result = sandbox3d_game_authoring_get_project_manifest_path(
        project_root, &manifest_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
#if defined(_MSC_VER)
    {
        const errno_t open_result = fopen_s(&manifest_file, manifest_path, "rb");
        if (open_result != 0 && open_result != ENOENT)
        {
            result = HENKA_ERROR_UNKNOWN;
        }
    }
#else
    errno = 0;
    manifest_file = fopen(manifest_path, "rb");
    if (manifest_file == NULL && errno != ENOENT)
    {
        result = HENKA_ERROR_UNKNOWN;
    }
#endif
    if (result == HENKA_SUCCESS && manifest_file == NULL)
    {
        result = sandbox3d_game_authoring_build_project_manifest(
            project_root, fallback_relative_path, &settings);
    }
    else if (result == HENKA_SUCCESS)
    {
        if (fclose(manifest_file) != 0)
        {
            manifest_file = NULL;
            result = HENKA_ERROR_UNKNOWN;
        }
        else
        {
            manifest_file = NULL;
            result = henka_settings_create(&settings);
            if (result == HENKA_SUCCESS)
            {
                result = henka_settings_load_file_unique(settings, manifest_path);
            }
            if (result == HENKA_SUCCESS &&
                (!henka_settings_has_key(settings, "schema_version") ||
                 henka_settings_get_int(settings, "schema_version", 0) !=
                     SANDBOX3D_GAME_AUTHORING_PROJECT_MANIFEST_SCHEMA_VERSION ||
                 !henka_settings_has_key(settings, "startup_scene")))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
            }
            if (result == HENKA_SUCCESS)
            {
                startup_scene = henka_settings_get_string(
                    settings, "startup_scene", "");
                if (startup_scene[0] == '\0')
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                }
                else
                {
                    result = henka_path_resolve_confined(
                        project_root, startup_scene, &startup_scene_path);
                }
            }
            if (result == HENKA_SUCCESS)
            {
                henka_scene_document_id player_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
                float eye_height = 0.0f;
                result = sandbox3d_game_authoring_read_player_binding(settings,&player_id,&eye_height);
                size_t dialogue_count=0U;
                if (result==HENKA_SUCCESS)
                    result=sandbox3d_game_authoring_count_dialogue_bindings(settings,project_root,&dialogue_count);
            }
            if (result == HENKA_SUCCESS)
            {
                *out_manifest_exists = true;
            }
        }
    }
    if (manifest_file != NULL)
    {
        if (fclose(manifest_file) != 0 && result == HENKA_SUCCESS)
        {
            result = HENKA_ERROR_UNKNOWN;
        }
    }
    henka_free(startup_scene_path);
    henka_free(manifest_path);
    if (result == HENKA_SUCCESS)
    {
        *out_settings = settings;
        settings = NULL;
    }
    henka_settings_destroy(settings);
    return result;
}

static henka_result sandbox3d_game_authoring_load_project_settings_state(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* fallback_relative_path)
{
    henka_settings* settings = NULL;
    henka_settings* dialogue_settings = NULL;
    bool manifest_exists = false;
    const char* startup_scene = "";
    size_t startup_scene_length = 0U;
    henka_result result;

    if (authoring == NULL || project_root == NULL || project_root[0] == '\0' ||
        fallback_relative_path == NULL || fallback_relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_game_authoring_load_project_manifest_candidate(
        project_root,
        fallback_relative_path,
        &settings,
        &manifest_exists);
    if (result == HENKA_SUCCESS)
    {
        startup_scene = henka_settings_get_string(
            settings, "startup_scene", "");
        startup_scene_length = startup_scene != NULL
            ? strlen(startup_scene)
            : 0U;
        if (startup_scene_length == 0U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        else if (startup_scene_length >=
            sizeof(authoring->startup_scene_path))
        {
            result = HENKA_ERROR_LIMIT;
        }
    }
    if (result == HENKA_SUCCESS)
        result=sandbox3d_game_authoring_copy_dialogue_settings(settings,&dialogue_settings);
    if (result == HENKA_SUCCESS)
    {
        henka_settings_destroy(authoring->saved_dialogue_settings);
        henka_settings_destroy(authoring->draft_dialogue_settings);
        authoring->saved_dialogue_settings=dialogue_settings;
        authoring->draft_dialogue_settings=NULL;
        dialogue_settings=NULL;
        memcpy(
            authoring->startup_scene_path,
            startup_scene,
            startup_scene_length + 1U);
        memcpy(
            authoring->saved_startup_scene_path,
            startup_scene,
            startup_scene_length + 1U);
        authoring->project_settings_loaded = true;
    }
    (void)manifest_exists;
    henka_settings_destroy(dialogue_settings);
    henka_settings_destroy(settings);
    return result;
}

static henka_result sandbox3d_game_authoring_get_startup_scene_path(
    const sandbox3d_game_authoring* authoring,
    const char* project_root,
    char* out_relative_path,
    size_t out_relative_path_capacity,
    bool allow_legacy_fallback)
{
    FILE* manifest_file = NULL;
    henka_settings* settings = NULL;
    const char* startup_scene;
    char* manifest_path = NULL;
    char* scene_path = NULL;
    int written;
    henka_result result;

    if (authoring == NULL || project_root == NULL ||
        out_relative_path == NULL || out_relative_path_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_game_authoring_get_project_manifest_path(
        project_root,
        &manifest_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
#if defined(_MSC_VER)
    {
        const errno_t open_result = fopen_s(&manifest_file, manifest_path, "rb");
        if (open_result != 0 && open_result != ENOENT)
        {
            henka_free(manifest_path);
            return HENKA_ERROR_UNKNOWN;
        }
    }
#else
    errno = 0;
    manifest_file = fopen(manifest_path, "rb");
    if (manifest_file == NULL && errno != ENOENT)
    {
        henka_free(manifest_path);
        return HENKA_ERROR_UNKNOWN;
    }
#endif
    if (manifest_file == NULL)
    {
        henka_free(manifest_path);
        if (!allow_legacy_fallback)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        written = snprintf(
            out_relative_path,
            out_relative_path_capacity,
            "%s",
            authoring->relative_path);
        return written < 0
            ? HENKA_ERROR_INVALID_ARGUMENT
            : (size_t)written >= out_relative_path_capacity
                ? HENKA_ERROR_LIMIT
                : HENKA_SUCCESS;
    }
    if (fclose(manifest_file) != 0)
    {
        henka_free(manifest_path);
        return HENKA_ERROR_UNKNOWN;
    }
    result = henka_settings_create(&settings);
    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_load_file_unique(settings, manifest_path);
    }
    henka_free(manifest_path);
    if (result != HENKA_SUCCESS)
    {
        henka_settings_destroy(settings);
        return result;
    }
    if (!henka_settings_has_key(settings, "schema_version") ||
        henka_settings_get_int(settings, "schema_version", 0) !=
            SANDBOX3D_GAME_AUTHORING_PROJECT_MANIFEST_SCHEMA_VERSION ||
        !henka_settings_has_key(settings, "startup_scene"))
    {
        henka_settings_destroy(settings);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_scene_document_id player_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    float eye_height = 0.0f;
    result = sandbox3d_game_authoring_read_player_binding(settings,&player_id,&eye_height);
    size_t dialogue_count=0U;
    if (result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_count_dialogue_bindings(settings,project_root,&dialogue_count);
    if (result != HENKA_SUCCESS)
    {
        henka_settings_destroy(settings);
        return result;
    }
    startup_scene = henka_settings_get_string(settings, "startup_scene", "");
    result = henka_path_resolve_confined(
        project_root,
        startup_scene,
        &scene_path);
    henka_free(scene_path);
    if (result != HENKA_SUCCESS || startup_scene[0] == '\0')
    {
        henka_settings_destroy(settings);
        return result == HENKA_SUCCESS ? HENKA_ERROR_INVALID_ARGUMENT : result;
    }
    written = snprintf(
        out_relative_path,
        out_relative_path_capacity,
        "%s",
        startup_scene);
    henka_settings_destroy(settings);
    return written < 0
        ? HENKA_ERROR_INVALID_ARGUMENT
        : (size_t)written >= out_relative_path_capacity
            ? HENKA_ERROR_LIMIT
            : HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_validate_scene_document_path(
    const char* project_root,
    const char* relative_path)
{
    henka_scene_document* candidate_document = NULL;
    henka_result result;

    if (project_root == NULL || project_root[0] == '\0' ||
        relative_path == NULL || relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (strlen(project_root) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
        strlen(relative_path) >=
            SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES)
    {
        return HENKA_ERROR_LIMIT;
    }

    result = henka_scene_document_create(&candidate_document);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_load_file(
            candidate_document,
            project_root,
            relative_path);
    }
    henka_scene_document_destroy(candidate_document);
    candidate_document = NULL;
    return result;
}

henka_result sandbox3d_game_authoring_set_startup_scene(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* relative_path)
{
    henka_result result;
    bool startup_path_equal = false;

    if (authoring == NULL || project_root == NULL || project_root[0] == '\0' ||
        relative_path == NULL || relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (authoring->project_settings_loaded &&
        strcmp(authoring->project_root, ".") != 0 &&
        strcmp(authoring->project_root, project_root) != 0)
    {
        return HENKA_ERROR_INVALID_STATE;
    }

    /* Validate before changing the coordinator draft. */
    result = sandbox3d_game_authoring_validate_scene_document_path(
        project_root, relative_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    if (!authoring->project_settings_loaded)
    {
        const char* fallback_path = authoring->relative_path[0] != '\0'
            ? authoring->relative_path
            : relative_path;
        result = sandbox3d_game_authoring_load_project_settings_state(
            authoring,
            project_root,
            fallback_path);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }

    result = sandbox3d_project_path_equal(
        authoring->startup_scene_path,
        relative_path,
        &startup_path_equal);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    if (!startup_path_equal)
    {
        if(authoring->draft_dialogue_settings) return HENKA_ERROR_INVALID_STATE;
        henka_settings* settings = NULL;
        bool exists = false;
        result = sandbox3d_game_authoring_load_project_manifest_candidate(
            project_root,authoring->saved_startup_scene_path,&settings,&exists);
        if (result == HENKA_SUCCESS)
            result = sandbox3d_game_authoring_update_startup_binding(settings,relative_path);
        henka_settings_destroy(settings);
        if (result != HENKA_SUCCESS) return result;
    }
    result = sandbox3d_game_authoring_set_project_root(
        authoring, project_root);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (!startup_path_equal)
    {
        memcpy(
            authoring->startup_scene_path,
            relative_path,
            strlen(relative_path) + 1U);
    }
    return result;
}

henka_result sandbox3d_game_authoring_peek_startup_scene(
    const sandbox3d_game_authoring* authoring,const char* project_root,
    char* out_relative_path,size_t out_capacity)
{
    return sandbox3d_game_authoring_get_startup_scene_path(authoring,project_root,
        out_relative_path,out_capacity,true);
}

henka_result sandbox3d_game_authoring_get_startup_scene(
    const sandbox3d_game_authoring* authoring,
    char* out_relative_path,
    size_t out_capacity)
{
    size_t path_length;

    if (out_relative_path != NULL && out_capacity > 0U)
    {
        out_relative_path[0] = '\0';
    }
    if (authoring == NULL || out_relative_path == NULL || out_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!authoring->project_settings_loaded)
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    path_length = strlen(authoring->startup_scene_path);
    if (path_length >= out_capacity)
    {
        return HENKA_ERROR_LIMIT;
    }
    memcpy(out_relative_path, authoring->startup_scene_path, path_length + 1U);
    return HENKA_SUCCESS;
}

bool sandbox3d_game_authoring_has_unsaved_project_settings(
    const sandbox3d_game_authoring* authoring)
{
    bool startup_paths_equal = false;
    henka_result result;

    if (authoring == NULL || !authoring->project_settings_loaded)
    {
        return false;
    }
    result = sandbox3d_project_path_equal(
        authoring->startup_scene_path,
        authoring->saved_startup_scene_path,
        &startup_paths_equal);
    return result != HENKA_SUCCESS || !startup_paths_equal || authoring->draft_dialogue_settings!=NULL;
}

henka_result sandbox3d_game_authoring_discard_project_settings(
    sandbox3d_game_authoring* authoring)
{
    if (authoring == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!authoring->project_settings_loaded)
    {
        return HENKA_SUCCESS;
    }
    henka_settings_destroy(authoring->draft_dialogue_settings);
    authoring->draft_dialogue_settings=NULL;
    memcpy(
        authoring->startup_scene_path,
        authoring->saved_startup_scene_path,
        strlen(authoring->saved_startup_scene_path) + 1U);
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_get_state_relative_path(
    const sandbox3d_game_authoring* authoring,
    char* out_path,
    size_t out_path_capacity)
{
    int written;
    if (authoring == NULL || out_path == NULL || out_path_capacity == 0U ||
        authoring->relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    written = snprintf(
        out_path,
        out_path_capacity,
        "%s.hstate",
        authoring->relative_path);
    if (written < 0)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return (size_t)written >= out_path_capacity
        ? HENKA_ERROR_LIMIT
        : HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_create(
    henka_scene* scene,
    const char* relative_path,
    sandbox3d_game_authoring** out_authoring)
{
    sandbox3d_game_authoring* authoring;
    int written;
    henka_result result;
    if (out_authoring == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_authoring = NULL;
    if (scene == NULL || relative_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    authoring = (sandbox3d_game_authoring*)henka_calloc(1U, sizeof(*authoring));
    if (authoring == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    written = snprintf(authoring->relative_path, sizeof(authoring->relative_path), "%s", relative_path);
    if (written < 0 || (size_t)written >= sizeof(authoring->relative_path))
    {
        henka_free(authoring);
        return HENKA_ERROR_LIMIT;
    }
    authoring->scene = scene;
    memcpy(
        authoring->startup_scene_path,
        relative_path,
        strlen(relative_path) + 1U);
    memcpy(
        authoring->saved_startup_scene_path,
        relative_path,
        strlen(relative_path) + 1U);
    (void)snprintf(
        authoring->project_root,
        sizeof(authoring->project_root),
        "%s",
        ".");
    result = henka_scene_document_create(&authoring->document);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_create(
            authoring->document,
            scene,
            &authoring->bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_physics_world_create(&authoring->play_world);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_script_state_store_create(&authoring->script_state_store);
    }
    if (result != HENKA_SUCCESS)
    {
        sandbox3d_play_session_destroy(authoring->play_session);
        henka_physics_world_destroy(authoring->play_world);
        henka_script_state_store_destroy(authoring->script_state_store);
        sandbox3d_scene_document_bridge_destroy(authoring->bridge);
        henka_scene_document_destroy(authoring->document);
        henka_free(authoring);
        return result;
    }
    *out_authoring = authoring;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_create_with_engine(
    henka_scene* scene,
    const char* relative_path,
    henka_engine* engine,
    sandbox3d_game_authoring** out_authoring)
{
    sandbox3d_game_authoring* candidate = NULL;
    henka_asset_manager* assets;
    const char* user_data_base_path;
    henka_result result;

    if (out_authoring != NULL)
    {
        *out_authoring = NULL;
    }
    if (engine == NULL || out_authoring == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (assets == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    user_data_base_path = henka_engine_get_user_data_base_path(engine);
    if (user_data_base_path == NULL || user_data_base_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_game_authoring_create(
        scene,
        relative_path,
        &candidate);
    if (result == HENKA_SUCCESS)
    {
        candidate->project_engine = engine;
        candidate->project_assets = assets;
        result = sandbox3d_game_authoring_set_project_root(
            candidate,
            user_data_base_path);
    }
    if (result == HENKA_SUCCESS && relative_path[0] != '\0')
    {
        result = sandbox3d_game_authoring_load_project_settings_state(
            candidate,
            user_data_base_path,
            relative_path);
        if (result == HENKA_ERROR_INVALID_ARGUMENT)
        {
            /* Keep the authoring session usable when saved startup settings
             * are malformed or unsupported. Leave them unloaded so later
             * settings edits cannot overwrite data the engine did not read. */
            result = HENKA_SUCCESS;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_set_project_assets(
            candidate->bridge, assets, candidate->project_root);
    }
    if (result != HENKA_SUCCESS)
    {
        sandbox3d_game_authoring_destroy(candidate);
        return result;
    }
    *out_authoring = candidate;
    return HENKA_SUCCESS;
}

static bool sandbox3d_game_authoring_path_has_suffix(
    const char* path,
    const char* suffix)
{
    size_t path_length;
    size_t suffix_length;
    size_t index;

    if (path == NULL || suffix == NULL)
    {
        return false;
    }
    path_length = strlen(path);
    suffix_length = strlen(suffix);
    if (suffix_length > path_length)
    {
        return false;
    }
    path += path_length - suffix_length;
    for (index = 0U; index < suffix_length; ++index)
    {
        if (tolower((unsigned char)path[index]) !=
            tolower((unsigned char)suffix[index]))
        {
            return false;
        }
    }
    return true;
}

henka_result sandbox3d_game_authoring_get_dialogue_binding(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id id,const char** out_path)
{
    if(out_path) *out_path=NULL;
    if(!authoring || !out_path || id==HENKA_INVALID_SCENE_DOCUMENT_ID)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if(!sandbox3d_game_authoring_is_startup_document(authoring) || !authoring->saved_dialogue_settings)
        return HENKA_ERROR_INVALID_STATE;
    henka_scene_document_object object;
    if(henka_scene_document_get_object(authoring->document,id,&object)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    char key[32];
    sandbox3d_game_authoring_format_dialogue_key(id,key);
    *out_path=henka_settings_get_string(sandbox3d_game_authoring_effective_dialogue_settings(authoring),key,NULL);
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_set_dialogue_binding(
    sandbox3d_game_authoring* authoring,henka_scene_document_id id,const char* path)
{
    const char* old_path=NULL;
    henka_settings* candidate=NULL;
    henka_dialogue_asset* asset=NULL;
    henka_result result=sandbox3d_game_authoring_get_dialogue_binding(authoring,id,&old_path);
    if(result!=HENKA_SUCCESS) return result;
    if(sandbox3d_game_authoring_is_play_locked(authoring)) return HENKA_ERROR_INVALID_STATE;
    if(path)
    {
        henka_scene_document_object object;
        if(!*path || strlen(path)>=HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
            !sandbox3d_game_authoring_path_has_suffix(path,".hdlg") ||
            henka_scene_document_get_object(authoring->document,id,&object)!=HENKA_SUCCESS || !object.interaction.enabled)
            return HENKA_ERROR_INVALID_ARGUMENT;
        result=henka_dialogue_asset_load_file(authoring->project_root,path,&asset);
        henka_dialogue_asset_destroy(asset);
        if(result!=HENKA_SUCCESS) return result;
    }
    if((!path && !old_path) || (path && old_path && strcmp(path,old_path)==0)) return HENKA_SUCCESS;
    result=sandbox3d_game_authoring_copy_dialogue_settings(
        sandbox3d_game_authoring_effective_dialogue_settings(authoring),&candidate);
    char key[32];
    sandbox3d_game_authoring_format_dialogue_key(id,key);
    if(result==HENKA_SUCCESS)
        result=path?henka_settings_set_string(candidate,key,path):henka_settings_remove(candidate,key);
    if(result==HENKA_SUCCESS)
    {
        henka_settings_destroy(authoring->draft_dialogue_settings);
        if(henka_settings_equal(candidate,authoring->saved_dialogue_settings))
        {
            authoring->draft_dialogue_settings=NULL;
        }
        else
        {
            authoring->draft_dialogue_settings=candidate;
            candidate=NULL;
        }
    }
    henka_settings_destroy(candidate);
    return result;
}

henka_result sandbox3d_game_authoring_move_scene(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* source_relative_path,
    const char* destination_relative_path)
{
    henka_settings* candidate_manifest = NULL;
    henka_settings* move_dialogue=NULL;
    bool manifest_exists = false;
    bool update_manifest = false;
    bool active_scene_matches;
    bool current_startup_matches;
    bool saved_startup_matches;
    bool paths_equal = false;
    const char* fallback_startup;
    const char* disk_startup;
    char startup_after_move[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES] = {0};
    size_t startup_length;
    henka_result result;

    if (authoring == NULL || project_root == NULL || project_root[0] == '\0' ||
        source_relative_path == NULL || source_relative_path[0] == '\0' ||
        destination_relative_path == NULL ||
        destination_relative_path[0] == '\0' ||
        sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (strlen(project_root) >= sizeof(authoring->project_root) ||
        strlen(source_relative_path) >= sizeof(authoring->relative_path) ||
        strlen(destination_relative_path) >= sizeof(authoring->relative_path))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (authoring->draft_dialogue_settings || (authoring->project_settings_loaded &&
        strcmp(authoring->project_root, project_root) != 0))
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    if (!sandbox3d_game_authoring_path_has_suffix(
            source_relative_path, ".hscene") ||
        !sandbox3d_game_authoring_path_has_suffix(
            destination_relative_path, ".hscene"))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_project_path_equal(
        source_relative_path, destination_relative_path, &paths_equal);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (paths_equal)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = sandbox3d_game_authoring_validate_scene_document_path(
        project_root, source_relative_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    fallback_startup = authoring->project_settings_loaded
        ? authoring->saved_startup_scene_path
        : (authoring->relative_path[0] != '\0'
            ? authoring->relative_path
            : source_relative_path);
    if (fallback_startup[0] == '\0')
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    result = sandbox3d_game_authoring_load_project_manifest_candidate(
        project_root,
        fallback_startup,
        &candidate_manifest,
        &manifest_exists);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    disk_startup = henka_settings_get_string(
        candidate_manifest, "startup_scene", "");
    startup_length = disk_startup == NULL ? 0U : strlen(disk_startup);
    if (startup_length == 0U || startup_length >= sizeof(startup_after_move))
    {
        result = startup_length == 0U
            ? HENKA_ERROR_INVALID_ARGUMENT
            : HENKA_ERROR_LIMIT;
        goto cleanup;
    }
    if (authoring->project_settings_loaded)
    {
        result = sandbox3d_project_path_equal(
            authoring->saved_startup_scene_path,
            disk_startup,
            &paths_equal);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        if (!paths_equal)
        {
            result = HENKA_ERROR_INVALID_STATE;
            goto cleanup;
        }
    }

    memcpy(startup_after_move, disk_startup, startup_length + 1U);
    result = sandbox3d_project_path_equal(
        disk_startup, source_relative_path, &update_manifest);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    result = sandbox3d_project_path_equal(
        authoring->relative_path, source_relative_path, &active_scene_matches);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    current_startup_matches = false;
    saved_startup_matches = false;
    if (authoring->project_settings_loaded)
    {
        result = sandbox3d_project_path_equal(
            authoring->startup_scene_path,
            source_relative_path,
            &current_startup_matches);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        result = sandbox3d_project_path_equal(
            authoring->saved_startup_scene_path,
            source_relative_path,
            &saved_startup_matches);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (update_manifest)
    {
        result = henka_settings_set_string(
            candidate_manifest, "startup_scene", destination_relative_path);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        memcpy(
            startup_after_move,
            destination_relative_path,
            strlen(destination_relative_path) + 1U);
    }

    result=sandbox3d_game_authoring_merge_dialogue_settings(authoring,candidate_manifest,&move_dialogue);
    if(result!=HENKA_SUCCESS) goto cleanup;
    result = sandbox3d_project_move_scene_transaction(
        project_root,
        source_relative_path,
        destination_relative_path,
        update_manifest
            ? SANDBOX3D_GAME_AUTHORING_PROJECT_MANIFEST_PATH
            : NULL,
        update_manifest ? candidate_manifest : NULL);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    if (active_scene_matches)
    {
        memcpy(
            authoring->relative_path,
            destination_relative_path,
            strlen(destination_relative_path) + 1U);
    }
    if (authoring->project_settings_loaded)
    {
        if (saved_startup_matches)
        {
            memcpy(
                authoring->saved_startup_scene_path,
                destination_relative_path,
                strlen(destination_relative_path) + 1U);
        }
        if (current_startup_matches)
        {
            memcpy(
                authoring->startup_scene_path,
                destination_relative_path,
                strlen(destination_relative_path) + 1U);
        }
    }
    else
    {
        memcpy(
            authoring->startup_scene_path,
            startup_after_move,
            strlen(startup_after_move) + 1U);
        memcpy(
            authoring->saved_startup_scene_path,
            startup_after_move,
            strlen(startup_after_move) + 1U);
        authoring->project_settings_loaded = true;
    }
    henka_settings_destroy(authoring->saved_dialogue_settings);
    authoring->saved_dialogue_settings=move_dialogue;
    move_dialogue=NULL;
    result = sandbox3d_game_authoring_set_project_root(
        authoring, project_root);

cleanup:
    henka_settings_destroy(move_dialogue);
    henka_settings_destroy(candidate_manifest);
    (void)manifest_exists;
    return result;
}

henka_result sandbox3d_game_authoring_duplicate_scene(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* source_relative_path,
    const char* destination_relative_path)
{
    bool paths_equal = false;
    henka_result result;

    if (authoring == NULL || project_root == NULL || project_root[0] == '\0' ||
        source_relative_path == NULL || source_relative_path[0] == '\0' ||
        destination_relative_path == NULL ||
        destination_relative_path[0] == '\0' ||
        sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (strlen(project_root) >= sizeof(authoring->project_root) ||
        strlen(source_relative_path) >= sizeof(authoring->relative_path) ||
        strlen(destination_relative_path) >= sizeof(authoring->relative_path))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (authoring->project_settings_loaded &&
        strcmp(authoring->project_root, project_root) != 0)
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    if (!sandbox3d_game_authoring_path_has_suffix(
            source_relative_path, ".hscene") ||
        !sandbox3d_game_authoring_path_has_suffix(
            destination_relative_path, ".hscene"))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_project_path_equal(
        source_relative_path, destination_relative_path, &paths_equal);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (paths_equal)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = sandbox3d_game_authoring_validate_scene_document_path(
        project_root, source_relative_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    return sandbox3d_project_duplicate_scene_transaction(
        project_root, source_relative_path, destination_relative_path);
}

henka_result sandbox3d_game_authoring_delete_scene(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* scene_relative_path,
    const sandbox3d_project_file_identity* expected_identity)
{
    henka_settings* candidate_manifest = NULL;
    bool manifest_exists = false;
    bool scene_matches_active = false;
    bool scene_matches_current_startup = false;
    bool scene_matches_saved_startup = false;
    bool scene_matches_disk_startup = false;
    bool disk_startup_matches_saved = false;
    const char* fallback_startup;
    const char* disk_startup;
    henka_result result;

    if (authoring == NULL || project_root == NULL || project_root[0] == '\0' ||
        scene_relative_path == NULL || scene_relative_path[0] == '\0' ||
        expected_identity == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    if (strlen(project_root) >= sizeof(authoring->project_root) ||
        strlen(scene_relative_path) >= sizeof(authoring->relative_path))
    {
        return HENKA_ERROR_LIMIT;
    }
    if (authoring->project_settings_loaded &&
        strcmp(authoring->project_root, project_root) != 0)
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    if (!sandbox3d_game_authoring_path_has_suffix(
            scene_relative_path, ".hscene"))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = sandbox3d_game_authoring_validate_scene_document_path(
        project_root, scene_relative_path);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (authoring->relative_path[0] != '\0')
    {
        result = sandbox3d_project_path_equal(
            authoring->relative_path,
            scene_relative_path,
            &scene_matches_active);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }
    if (scene_matches_active)
    {
        return HENKA_ERROR_INVALID_STATE;
    }

    if (authoring->project_settings_loaded)
    {
        result = sandbox3d_project_path_equal(
            authoring->startup_scene_path,
            scene_relative_path,
            &scene_matches_current_startup);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_path_equal(
                authoring->saved_startup_scene_path,
                scene_relative_path,
                &scene_matches_saved_startup);
        }
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        if (scene_matches_current_startup || scene_matches_saved_startup)
        {
            return HENKA_ERROR_INVALID_STATE;
        }
        fallback_startup = authoring->saved_startup_scene_path;
    }
    else
    {
        fallback_startup = authoring->relative_path[0] != '\0'
            ? authoring->relative_path
            : scene_relative_path;
    }
    if (fallback_startup[0] == '\0')
    {
        return HENKA_ERROR_INVALID_STATE;
    }

    result = sandbox3d_game_authoring_load_project_manifest_candidate(
        project_root,
        fallback_startup,
        &candidate_manifest,
        &manifest_exists);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    disk_startup = henka_settings_get_string(
        candidate_manifest, "startup_scene", "");
    if (disk_startup == NULL || disk_startup[0] == '\0')
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    if (authoring->project_settings_loaded)
    {
        result = sandbox3d_project_path_equal(
            authoring->saved_startup_scene_path,
            disk_startup,
            &disk_startup_matches_saved);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        if (!disk_startup_matches_saved)
        {
            result = HENKA_ERROR_INVALID_STATE;
            goto cleanup;
        }
    }
    result = sandbox3d_project_path_equal(
        disk_startup,
        scene_relative_path,
        &scene_matches_disk_startup);
    if (result == HENKA_SUCCESS && scene_matches_disk_startup)
    {
        result = HENKA_ERROR_INVALID_STATE;
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_project_delete_scene_transaction(
            project_root, scene_relative_path, expected_identity);
    }

cleanup:
    henka_settings_destroy(candidate_manifest);
    (void)manifest_exists;
    return result;
}

static henka_result sandbox3d_game_authoring_materialize_material(
    henka_asset_manager* assets, const char* project_root,
    henka_scene* scene,
    henka_entity entity,
    const henka_scene_document_object* object)
{
    const henka_material_asset* material_asset = NULL;
    henka_material material;
    size_t refreshed_count = 0U;
    henka_result result;

    if (scene == NULL || object == NULL ||
        !henka_scene_is_entity_valid(scene, entity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->renderer.material_path[0] == '\0')
    {
        henka_shader* default_shader = NULL;

        if (!object->renderer.material_override && !sandbox3d_game_authoring_implicit_native_renderer(object))
        {
            return HENKA_SUCCESS;
        }
        if (henka_scene_get_entity_material(scene, entity, &material) !=
            HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (material.shader != NULL || assets == NULL)
        {
            return HENKA_SUCCESS;
        }
        if (object->renderer.material_type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS)
        {
            result=henka_assets_load_builtin_native_material_template(assets,object->renderer.material_type,&material);
            if (result==HENKA_SUCCESS) result=sandbox3d_scene_document_bridge_overlay_material(&object->renderer,&material);
            if (result==HENKA_SUCCESS) result=henka_scene_set_entity_material(scene,entity,material);
            return result;
        }
        result = henka_assets_load_shader(
            assets,
            "assets/shaders/basic_lit.vert",
            "assets/shaders/basic_lit.frag",
            &default_shader);
        if (result != HENKA_SUCCESS || default_shader == NULL)
        {
            return result == HENKA_SUCCESS ? HENKA_ERROR_UNKNOWN : result;
        }
        material.shader = default_shader;
        return henka_scene_set_entity_material(scene, entity, material);
    }
    if (assets == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_assets_get_material_asset_for_path(
        assets,
        object->renderer.material_path,
        &material_asset);
    if (object->renderer.material_type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS &&
        sandbox3d_scene_metadata_is_native_material(object->renderer.material_path))
    {
        henka_material_asset* loaded=NULL;
        char* path=NULL;bool exists=false,regular=false;
        result=sandbox3d_project_path_validate_no_reparse_ancestors(project_root,object->renderer.material_path);
        if (result==HENKA_SUCCESS) result=henka_path_resolve_confined(project_root,object->renderer.material_path,&path);
        if (result==HENKA_SUCCESS) result=sandbox3d_project_path_get_file_state(path,&exists,&regular);
        if (result==HENKA_SUCCESS && (!exists || !regular)) result=HENKA_ERROR_ASSET_SOURCE;
        if (result==HENKA_SUCCESS) result=henka_assets_load_native_material_asset_builtin(assets,project_root,
            object->renderer.material_path,&loaded);
        henka_free(path);
        material_asset=loaded;
    }
    if (result != HENKA_SUCCESS || material_asset == NULL)
    {
        return result == HENKA_SUCCESS ? HENKA_ERROR_UNKNOWN : result;
    }
    if (object->renderer.material_type==HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS)
    {
        if (henka_assets_get_material_asset_material(material_asset,&material)!=HENKA_SUCCESS ||
            material.type!=HENKA_MATERIAL_TYPE_NEUTRAL_THIN_GLASS ||
            !henka_assets_is_builtin_neutral_thin_glass_shader(assets,material.shader))
            return HENKA_ERROR_ASSET_SOURCE;
    }
    if (object->renderer.material_override)
    {
        if (henka_assets_get_material_asset_material(
                material_asset,
                &material) != HENKA_SUCCESS ||
            sandbox3d_scene_document_bridge_overlay_material(
                &object->renderer,
                &material) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result = sandbox3d_scene_document_bridge_apply_project_texture_overrides(
            assets, project_root,
            &object->renderer,
            &material);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        return henka_scene_apply_material_asset_override(
            scene,
            entity,
            material_asset,
            material);
    }
    result = henka_scene_set_entity_material_asset(
        scene,
        entity,
        material_asset);
    if (result == HENKA_SUCCESS)
    {
        result = henka_assets_refresh_scene_material_bindings(
            assets,
            scene,
            &refreshed_count);
    }
    return result;
}

/* Rehydrate exact runtime paint before material-instance resolution. The
 * material definition remains a separate manager-owned authority. */
static henka_result sandbox3d_game_authoring_prepare_native_metadata(
    const char* root,henka_engine* engine,const henka_scene_document_object* object)
{
    sandbox3d_native_scene_metadata decoded={0};
    henka_settings* metadata=NULL;
    henka_result r=object->source.native_metadata_path[0]
        ? sandbox3d_scene_metadata_load(root,object,&metadata,&decoded)
        : sandbox3d_scene_metadata_validate_renderer(&decoded,&object->renderer);
    if (r==HENKA_SUCCESS && (decoded.applied || decoded.definition))
    {
        henka_texture* texture=NULL;
        henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
        henka_material material=henka_material_default();
        henka_material_asset* definition=NULL;
        if (!assets) r=HENKA_ERROR_INVALID_STATE;
        if (r==HENKA_SUCCESS && decoded.definition)
        {
            const int type=henka_settings_get_int(decoded.definition,"part.0.material.type",-1);
            r=henka_assets_load_builtin_native_material_template(assets,(henka_material_type)type,&material);
            if (r==HENKA_SUCCESS) r=sandbox3d_restore_scene_material_definition(assets,root,&decoded,&material);
        }
        else if (r==HENKA_SUCCESS)
            r=henka_assets_load_native_material_asset_builtin(assets,root,object->renderer.material_path,&definition);
        if (r==HENKA_SUCCESS && decoded.applied)
            r=sandbox3d_paint_texture(engine,&decoded.applied_tile,object->renderer.base_color_texture_path,&texture);
    }
    sandbox3d_scene_metadata_destroy(&decoded);
    henka_settings_destroy(metadata);
    return r;
}

/* Transaction-local reuse of exact native source geometry. Mesh ownership
 * stays with the existing coordinator; the cache owns paths only. */
typedef struct sandbox3d_native_source_entry
{
    char* path;
    henka_mesh* mesh;
    henka_bounds bounds;
} sandbox3d_native_source_entry;
typedef struct sandbox3d_native_source_cache
{
    sandbox3d_native_source_entry* entries;
    size_t capacity;
} sandbox3d_native_source_cache;

static void sandbox3d_native_source_cache_init(
    sandbox3d_native_source_cache* cache, size_t count)
{
    size_t capacity = 1U;
    size_t required;
    if(count==0U||!henka_checked_size_multiply(count,2U,&required)||
       !henka_checked_array_capacity(0U,required,1U,sizeof(*cache->entries),SIZE_MAX,&capacity))return;
    cache->entries = henka_calloc(capacity, sizeof(*cache->entries));
    if (cache->entries != NULL) cache->capacity = capacity;
}

static sandbox3d_native_source_entry* sandbox3d_native_source_cache_find(
    sandbox3d_native_source_cache* cache, const char* path)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    const unsigned char* c = (const unsigned char*)path;
    if (cache->capacity == 0U) return NULL;
    while (*c != 0U) hash = (hash ^ *c++) * UINT64_C(1099511628211);
    for (size_t i = 0U; i < cache->capacity; ++i)
    {
        sandbox3d_native_source_entry* entry =
            &cache->entries[((size_t)hash + i) & (cache->capacity - 1U)];
        if (entry->path == NULL || strcmp(entry->path, path) == 0) return entry;
    }
    return NULL;
}

static void sandbox3d_native_source_cache_destroy(sandbox3d_native_source_cache* cache)
{
    for (size_t i = 0U; i < cache->capacity; ++i) henka_free(cache->entries[i].path);
    henka_free(cache->entries);
    *cache = (sandbox3d_native_source_cache){0};
}

static henka_result sandbox3d_game_authoring_materialize_source(
    const char* project_root,
    henka_engine* engine,
    henka_asset_manager* assets,
    henka_scene* scene,
    henka_entity entity,
    const henka_scene_document_object* object,
    henka_mesh** out_owned_mesh,
    sandbox3d_native_source_cache* cache,
    const henka_authoring_mesh* verified_assembly)
{
    char* resolved_path = NULL;
    sandbox3d_native_source_entry* cache_entry = NULL;
    henka_authoring_mesh* authoring_mesh = NULL;
    henka_mesh* mesh = NULL;
    henka_result result;

    if (out_owned_mesh != NULL)
    {
        *out_owned_mesh = NULL;
    }
    if (project_root == NULL || project_root[0] == '\0' ||
        scene == NULL || object == NULL ||
        !henka_scene_is_entity_valid(scene, entity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (object->sprite2d.enabled || object->tilemap2d.enabled) return HENKA_ERROR_INVALID_STATE;
    if (object->source.kind == HENKA_SCENE_DOCUMENT_SOURCE_NONE)
    {
        return sandbox3d_game_authoring_materialize_material(
            assets, project_root,
            scene,
            entity,
            object);
    }
    if (object->source.kind == HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE)
    {
        const henka_authoring_mesh_desc description =
            henka_authoring_mesh_desc_default();

        if (engine == NULL)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        switch (object->source.primitive)
        {
            case HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX:
                result = henka_authoring_mesh_create_box(
                    &description,
                    object->source.primitive_dimensions.x,
                    object->source.primitive_dimensions.y,
                    object->source.primitive_dimensions.z,
                    &authoring_mesh);
                break;
            case HENKA_SCENE_DOCUMENT_PRIMITIVE_SPHERE:
                if (object->source.primitive_dimensions.x !=
                        object->source.primitive_dimensions.y ||
                    object->source.primitive_dimensions.x !=
                        object->source.primitive_dimensions.z)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                result = henka_authoring_mesh_create_uv_sphere(
                    &description,
                    object->source.primitive_dimensions.x,
                    32U,
                    16U,
                    &authoring_mesh);
                break;
            case HENKA_SCENE_DOCUMENT_PRIMITIVE_PLANE:
                result = henka_authoring_mesh_create_plane(
                    &description,
                    object->source.primitive_dimensions.x,
                    object->source.primitive_dimensions.z,
                    &authoring_mesh);
                break;
            default:
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (result != HENKA_SUCCESS)
        {
            henka_authoring_mesh_destroy(authoring_mesh);
            return result;
        }
    }
    else if (object->source.kind == HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH)
    {
        if (engine == NULL || object->source.path[0] == '\0')
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (verified_assembly)
        {
            result=henka_authoring_mesh_clone(verified_assembly,&authoring_mesh);
            if (result!=HENKA_SUCCESS) return result;
        }
        else
        {
        result=sandbox3d_game_authoring_prepare_native_metadata(project_root,engine,object);
        if (result!=HENKA_SUCCESS) return result;
        result = henka_assets_resolve_path(
            project_root,
            object->source.path,
            &resolved_path);
        if (result == HENKA_SUCCESS)
        {
            cache_entry = sandbox3d_native_source_cache_find(cache, resolved_path);
            if (cache_entry != NULL && cache_entry->path != NULL)
            {
                henka_scene_geometry_change geometry = {0};
                geometry.entity = entity;
                geometry.mesh = cache_entry->mesh;
                geometry.bounds = cache_entry->bounds;
                henka_free(resolved_path);
                result = sandbox3d_game_authoring_materialize_material(assets, project_root, scene, entity, object);
                if (result == HENKA_SUCCESS)
                    result = henka_scene_set_geometry_batch(scene, &geometry, 1U);
                return result;
            }
            result = henka_authoring_mesh_load_file_new(resolved_path, &authoring_mesh);
        }
        if (result != HENKA_SUCCESS)
        {
            henka_free(resolved_path);
            return result;
        }
        }
    }
    if (authoring_mesh != NULL)
    {
        /* Project loads must establish picking bounds even when no editor
         * authoring object will be attached, including standalone Play. */
        henka_scene_geometry_change geometry = {0};
        geometry.entity = entity;
        result = sandbox3d_prepare_native_slot_materials(engine,project_root,authoring_mesh);
        if (result == HENKA_SUCCESS) result = henka_authoring_mesh_get_bounds(
            authoring_mesh, &geometry.bounds.center, &geometry.bounds.extents);
        if (result == HENKA_SUCCESS)
        {
            result = henka_mesh_create_from_authoring_mesh(engine, authoring_mesh, &mesh);
        }
        henka_authoring_mesh_destroy(authoring_mesh);
        if (result != HENKA_SUCCESS)
        {
            henka_free(resolved_path);
            return result;
        }
        result = sandbox3d_game_authoring_materialize_material(assets, project_root, scene, entity, object);
        if (result == HENKA_SUCCESS)
        {
            geometry.mesh = mesh;
            result = henka_scene_set_geometry_batch(scene, &geometry, 1U);
        }
        if (result != HENKA_SUCCESS)
        {
            henka_mesh_destroy(mesh);
            henka_free(resolved_path);
            return result;
        }
        if (cache_entry != NULL)
        {
            cache_entry->path = resolved_path;
            cache_entry->mesh = mesh;
            cache_entry->bounds = geometry.bounds;
            resolved_path = NULL;
        }
        henka_free(resolved_path);
        if (out_owned_mesh != NULL)
        {
            *out_owned_mesh = mesh;
        }
        return HENKA_SUCCESS;
    }
    if (assets == NULL ||
        object->source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        object->source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_MESH ||
        object->source.path[0] == '\0')
    {
        /* Do not expose an entity whose persisted source was silently lost. */
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (sandbox3d_game_authoring_path_has_suffix(object->source.path, ".obj"))
    {
        result = henka_assets_load_obj_mesh(assets, object->source.path, &mesh);
    }
    else if (sandbox3d_game_authoring_path_has_suffix(object->source.path, ".gltf") ||
             sandbox3d_game_authoring_path_has_suffix(object->source.path, ".glb"))
    {
        result = henka_assets_load_gltf_mesh(assets, object->source.path, &mesh);
    }
    else
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_entity_mesh(scene, entity, mesh);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_game_authoring_materialize_material(
            assets, project_root,
            scene,
            entity,
            object);
    }
    return result;
}

static bool sandbox3d_game_authoring_prefab_object_matches(
    const henka_scene_document_object* object,
    henka_scene_document_id instance_root_id,
    const char* asset_path,
    uint64_t source_revision)
{
    return object != NULL && asset_path != NULL &&
        object->source.kind == HENKA_SCENE_DOCUMENT_SOURCE_ASSET &&
        object->source.asset_kind == HENKA_SCENE_DOCUMENT_ASSET_PREFAB &&
        object->source.prefab_instance_root_id == instance_root_id &&
        object->source.prefab_source_id !=
            HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID &&
        object->source.prefab_source_revision == source_revision &&
        strcmp(object->source.path, asset_path) == 0;
}

static henka_result sandbox3d_game_authoring_find_prefab_instance(
    const sandbox3d_game_authoring* authoring,
    const henka_scene_document* document,
    const henka_scene_document_object* object,
    henka_prefab_instance** out_instance,
    henka_entity* out_entity)
{
    henka_scene_document_object root_object;
    size_t prefab_index;
    size_t binding_index;
    henka_entity entity = HENKA_INVALID_ENTITY;

    if (authoring == NULL || document == NULL || object == NULL ||
        out_instance == NULL || out_entity == NULL ||
        object->source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        object->source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        object->source.prefab_instance_root_id ==
            HENKA_INVALID_SCENE_DOCUMENT_ID ||
        object->source.prefab_source_id ==
            HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
        object->source.path[0] == '\0' ||
        object->source.prefab_source_revision == 0U ||
        henka_scene_document_get_object(
            document,
            object->source.prefab_instance_root_id,
            &root_object) != HENKA_SUCCESS ||
        root_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        root_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        root_object.source.prefab_instance_root_id != root_object.id ||
        root_object.source.prefab_source_id ==
            HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
        root_object.source.prefab_source_revision !=
            object->source.prefab_source_revision ||
        strcmp(root_object.source.path, object->source.path) != 0)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (prefab_index = 0U;
         prefab_index < authoring->project_prefab_count;
         ++prefab_index)
    {
        henka_prefab* prefab = authoring->project_prefabs[prefab_index];
        henka_prefab_instance* instance =
            authoring->project_prefab_instances[prefab_index];
        const char* asset_path = prefab == NULL
            ? NULL
            : henka_prefab_get_asset_path(prefab);

        if (prefab == NULL || instance == NULL || asset_path == NULL ||
            strcmp(asset_path, root_object.source.path) != 0 ||
            henka_prefab_get_revision(prefab) !=
                root_object.source.prefab_source_revision ||
            henka_prefab_instance_get_prefab_revision(instance) !=
                root_object.source.prefab_source_revision ||
            henka_prefab_instance_get_entity_for_source_id(
                instance,
                (henka_prefab_source_id)root_object.source.prefab_source_id,
                &entity) != HENKA_SUCCESS)
        {
            continue;
        }

        for (binding_index = 0U;
             binding_index < authoring->binding_count;
             ++binding_index)
        {
            if (authoring->bindings[binding_index].document_id ==
                    object->source.prefab_instance_root_id &&
                authoring->bindings[binding_index].entity == entity)
            {
                if (henka_prefab_instance_get_entity_for_source_id(
                        instance,
                        (henka_prefab_source_id)object->source.prefab_source_id,
                        &entity) != HENKA_SUCCESS)
                {
                    return HENKA_ERROR_INVALID_ARGUMENT;
                }
                for (size_t object_binding_index = 0U;
                     object_binding_index < authoring->binding_count;
                     ++object_binding_index)
                {
                    if (authoring->bindings[object_binding_index].document_id ==
                            object->id &&
                        authoring->bindings[object_binding_index].entity == entity)
                    {
                        *out_instance = instance;
                        *out_entity = entity;
                        return HENKA_SUCCESS;
                    }
                }
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_result sandbox3d_game_authoring_sync_prefab_transform_override(
    const sandbox3d_game_authoring* authoring,
    henka_scene_document* document,
    henka_scene_document_id document_id)
{
    henka_scene_document_object object;
    henka_prefab_instance* instance = NULL;
    henka_entity entity = HENKA_INVALID_ENTITY;
    bool has_override = false;
    henka_transform transform;
    henka_result result;

    if (authoring == NULL || document == NULL ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_scene_document_get_object(document, document_id, &object);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB)
    {
        return HENKA_SUCCESS;
    }
    result = sandbox3d_game_authoring_find_prefab_instance(
        authoring, document, &object, &instance, &entity);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_prefab_instance_get_local_transform_override(
        instance,
        (henka_prefab_source_id)object.source.prefab_source_id,
        &has_override,
        &transform);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    (void)entity;
    object.source.prefab_local_transform_override = has_override;
    object.source.prefab_local_transform = has_override
        ? transform
        : henka_transform_identity();
    return henka_scene_document_set_object(document, &object);
}

static henka_result sandbox3d_game_authoring_apply_prefab_transform_overrides(
    const sandbox3d_game_authoring* authoring,
    const henka_scene_document* document,
    henka_scene* scene)
{
    size_t index;
    size_t document_count;

    if (authoring == NULL || document == NULL || scene == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    document_count = henka_scene_document_get_object_count(document);
    for (index = 0U; index < document_count; ++index)
    {
        henka_scene_document_object object;
        henka_prefab_instance* instance = NULL;
        henka_entity entity = HENKA_INVALID_ENTITY;
        henka_result result;

        result = henka_scene_document_get_object_at(document, index, &object);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        if (object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
            object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB)
        {
            continue;
        }
        result = sandbox3d_game_authoring_find_prefab_instance(
            authoring, document, &object, &instance, &entity);
        if (result != HENKA_SUCCESS || instance == NULL)
        {
            return result == HENKA_SUCCESS
                ? HENKA_ERROR_INVALID_ARGUMENT
                : result;
        }
        if (object.source.prefab_local_transform_override)
        {
            result = henka_scene_set_entity_local_transform(
                scene,
                entity,
                object.source.prefab_local_transform);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
        }
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_materialize_prefab(
    const char* project_root,
    henka_asset_manager* assets,
    henka_scene* scene,
    sandbox3d_game_authoring* authoring,
    const henka_scene_document_object* root_object)
{
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    bool prefab_manager_owned = false;
    henka_scene_document_object object;
    size_t document_count;
    const char* prefab_path;
    size_t index;
    size_t member_count = 0U;
    henka_entity root_entity = HENKA_INVALID_ENTITY;
    henka_entity instance_root_entity = HENKA_INVALID_ENTITY;
    henka_result result;

    if (project_root == NULL || project_root[0] == '\0' || assets == NULL ||
        scene == NULL || authoring == NULL || authoring->document == NULL ||
        root_object == NULL ||
        root_object->source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        root_object->source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        root_object->source.prefab_instance_root_id != root_object->id ||
        root_object->source.prefab_source_id ==
            HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
        root_object->source.prefab_source_revision == 0U ||
        root_object->source.path[0] == '\0' ||
        authoring->project_prefab_count >=
            authoring->inventory_capacity)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    document_count = henka_scene_document_get_object_count(authoring->document);

    result = henka_assets_load_prefab_asset(
        assets,
        root_object->source.path,
        NULL,
        &prefab);
    if (result != HENKA_SUCCESS || prefab == NULL)
    {
        return result == HENKA_SUCCESS ? HENKA_ERROR_ASSET_SOURCE : result;
    }
    prefab_manager_owned = true;
    prefab_path = henka_prefab_get_asset_path(prefab);
    if (prefab_path == NULL || strcmp(prefab_path, root_object->source.path) != 0 ||
        henka_prefab_get_revision(prefab) !=
            root_object->source.prefab_source_revision)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (index = 0U; index < document_count; ++index)
    {
        if (henka_scene_document_get_object_at(
                authoring->document, index, &object) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (object.source.prefab_instance_root_id == root_object->id)
        {
            if (!sandbox3d_game_authoring_prefab_object_matches(
                    &object,
                    root_object->id,
                    root_object->source.path,
                    root_object->source.prefab_source_revision))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            member_count += 1U;
        }
    }
    if (member_count != henka_prefab_get_entity_count(prefab))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (index = 0U; index < henka_prefab_get_entity_count(prefab); ++index)
    {
        henka_prefab_source_id source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
        size_t matching_members = 0U;
        size_t document_index;

        result = henka_prefab_get_source_id_at(prefab, index, &source_id);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (document_index = 0U;
             document_index < document_count;
             ++document_index)
        {
            if (henka_scene_document_get_object_at(
                    authoring->document, document_index, &object) !=
                    HENKA_SUCCESS)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            if (object.source.prefab_instance_root_id == root_object->id &&
                object.source.prefab_source_id == source_id)
            {
                matching_members += 1U;
            }
        }
        if (matching_members != 1U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    result = henka_prefab_instantiate_with_instance(
        prefab,
        scene,
        root_object->transform,
        &instance);
    if (result != HENKA_SUCCESS || instance == NULL)
    {
        goto cleanup;
    }
    result = henka_prefab_instance_get_entity_for_source_id(
        instance,
        (henka_prefab_source_id)root_object->source.prefab_source_id,
        &root_entity);
    if (result == HENKA_SUCCESS)
    {
        result = henka_prefab_instance_get_root_entity(
            instance, &instance_root_entity);
    }
    if (result != HENKA_SUCCESS || root_entity != instance_root_entity)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (index = 0U; index < document_count; ++index)
    {
        henka_entity entity = HENKA_INVALID_ENTITY;

        if (henka_scene_document_get_object_at(
                authoring->document, index, &object) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (object.source.prefab_instance_root_id != root_object->id)
        {
            continue;
        }
        result = henka_prefab_instance_get_entity_for_source_id(
            instance,
            (henka_prefab_source_id)object.source.prefab_source_id,
            &entity);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_scene_document_bridge_bind(
                authoring->bridge, object.id, entity);
        }
        if (result != HENKA_SUCCESS ||
            authoring->binding_count >= authoring->inventory_capacity)
        {
            result = result == HENKA_SUCCESS ? HENKA_ERROR_LIMIT : result;
            goto cleanup;
        }
        authoring->bindings[authoring->binding_count++] =
            (sandbox3d_game_authoring_binding){object.id, entity};
    }
    authoring->project_prefabs[authoring->project_prefab_count] = prefab;
    authoring->project_prefab_instances[
        authoring->project_prefab_count] = instance;
    authoring->project_prefab_manager_owned[
        authoring->project_prefab_count] = prefab_manager_owned;
    authoring->project_prefab_count += 1U;
    prefab = NULL;
    instance = NULL;
    return HENKA_SUCCESS;

cleanup:
    henka_prefab_instance_destroy(instance);
    if (prefab != NULL && !prefab_manager_owned)
    {
        henka_prefab_destroy(prefab);
    }
    return result;
}

static henka_result sandbox3d_game_authoring_validate_existing_prefab(
    const char* project_root,
    const sandbox3d_game_authoring* authoring,
    const henka_scene_document* candidate,
    const henka_scene_document_object* root_object)
{
    henka_prefab* loaded_prefab = NULL;
    const henka_prefab* retained_prefab = NULL;
    const henka_prefab_instance* retained_instance = NULL;
    size_t prefab_index;
    size_t document_count;
    size_t member_count = 0U;
    henka_entity root_entity = HENKA_INVALID_ENTITY;
    henka_result result;

    if (project_root == NULL || authoring == NULL || candidate == NULL ||
        root_object == NULL || authoring->project_assets == NULL ||
        root_object->id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        root_object->source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        root_object->source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        root_object->source.prefab_instance_root_id != root_object->id ||
        root_object->source.prefab_source_id ==
            HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
        root_object->source.prefab_source_revision == 0U ||
        root_object->source.path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_prefab_load_file(
        authoring->project_assets,
        NULL,
        project_root,
        root_object->source.path,
        &loaded_prefab);
    if (result != HENKA_SUCCESS || loaded_prefab == NULL)
    {
        return result == HENKA_SUCCESS ? HENKA_ERROR_ASSET_SOURCE : result;
    }
    if (henka_prefab_get_revision(loaded_prefab) !=
            root_object->source.prefab_source_revision ||
        henka_prefab_get_entity_count(loaded_prefab) == 0U ||
        henka_prefab_get_asset_path(loaded_prefab) == NULL ||
        strcmp(
            henka_prefab_get_asset_path(loaded_prefab),
            root_object->source.path) != 0)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    for (prefab_index = 0U;
         prefab_index < authoring->project_prefab_count;
         ++prefab_index)
    {
        const henka_prefab* prefab =
            authoring->project_prefabs[prefab_index];
        const henka_prefab_instance* instance =
            authoring->project_prefab_instances[prefab_index];
        size_t binding_index;

        if (prefab == NULL || instance == NULL ||
            henka_prefab_get_asset_path(prefab) == NULL ||
            strcmp(
                henka_prefab_get_asset_path(prefab),
                root_object->source.path) != 0 ||
            henka_prefab_get_revision(prefab) !=
                root_object->source.prefab_source_revision ||
            henka_prefab_instance_get_prefab_revision(instance) !=
                root_object->source.prefab_source_revision ||
            henka_prefab_instance_get_entity_for_source_id(
                instance,
                (henka_prefab_source_id)root_object->source.prefab_source_id,
                &root_entity) != HENKA_SUCCESS)
        {
            continue;
        }
        for (binding_index = 0U;
             binding_index < authoring->binding_count;
             ++binding_index)
        {
            if (authoring->bindings[binding_index].document_id ==
                    root_object->id &&
                authoring->bindings[binding_index].entity == root_entity)
            {
                retained_prefab = prefab;
                retained_instance = instance;
                break;
            }
        }
        if (retained_instance != NULL)
        {
            break;
        }
    }
    if (retained_prefab == NULL || retained_instance == NULL ||
        henka_prefab_get_entity_count(retained_prefab) !=
            henka_prefab_get_entity_count(loaded_prefab))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }
    for (prefab_index = 0U;
         prefab_index < henka_prefab_get_entity_count(retained_prefab);
         ++prefab_index)
    {
        henka_prefab_source_id retained_source_id =
            HENKA_INVALID_PREFAB_SOURCE_ID;
        henka_prefab_source_id loaded_source_id =
            HENKA_INVALID_PREFAB_SOURCE_ID;

        if (henka_prefab_get_source_id_at(
                retained_prefab, prefab_index, &retained_source_id) !=
                HENKA_SUCCESS ||
            henka_prefab_get_source_id_at(
                loaded_prefab, prefab_index, &loaded_source_id) !=
                HENKA_SUCCESS ||
            retained_source_id != loaded_source_id)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }

    document_count = henka_scene_document_get_object_count(candidate);
    for (prefab_index = 0U; prefab_index < document_count; ++prefab_index)
    {
        henka_scene_document_object object;

        if (henka_scene_document_get_object_at(
                candidate, prefab_index, &object) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (object.source.prefab_instance_root_id != root_object->id)
        {
            continue;
        }
        if (!sandbox3d_game_authoring_prefab_object_matches(
                &object,
                root_object->id,
                root_object->source.path,
                root_object->source.prefab_source_revision))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        member_count += 1U;
    }
    if (member_count != henka_prefab_get_entity_count(retained_prefab))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    for (prefab_index = 0U;
         prefab_index < henka_prefab_get_entity_count(retained_prefab);
         ++prefab_index)
    {
        henka_prefab_source_id source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
        size_t matching_members = 0U;
        size_t document_index;

        result = henka_prefab_get_source_id_at(
            retained_prefab, prefab_index, &source_id);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        for (document_index = 0U;
             document_index < document_count;
             ++document_index)
        {
            henka_scene_document_object object;

            if (henka_scene_document_get_object_at(
                    candidate, document_index, &object) != HENKA_SUCCESS)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            if (object.source.prefab_instance_root_id == root_object->id &&
                object.source.prefab_source_id == source_id)
            {
                henka_entity entity = HENKA_INVALID_ENTITY;

                if (henka_prefab_instance_get_entity_for_source_id(
                        retained_instance, source_id, &entity) != HENKA_SUCCESS)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto cleanup;
                }
                matching_members += 1U;
            }
        }
        if (matching_members != 1U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    result = HENKA_SUCCESS;

cleanup:
    henka_prefab_destroy(loaded_prefab);
    return result;
}

static bool sandbox3d_game_authoring_mesh_in_list(
    henka_mesh* const* meshes,
    size_t mesh_count,
    const henka_mesh* target)
{
    size_t index;
    if (meshes == NULL || target == NULL)
    {
        return false;
    }
    for (index = 0U; index < mesh_count; ++index)
    {
        if (meshes[index] == target)
        {
            return true;
        }
    }
    return false;
}

static bool sandbox3d_game_authoring_scene_references_mesh(
    const henka_scene* scene,const henka_mesh* target)
{
    if (!scene || !target) return false;
    for (size_t index=0;index<henka_scene_get_entity_count(scene);++index)
    {
        henka_mesh* mesh=NULL;
        henka_entity entity=henka_scene_get_entity_at_index(scene,index);
        if (henka_scene_get_entity_mesh(scene,entity,&mesh)==HENKA_SUCCESS && mesh==target) return true;
    }
    return false;
}

static void sandbox3d_game_authoring_destroy_mesh_list(
    henka_mesh** meshes,
    size_t mesh_count)
{
    while (mesh_count > 0U)
    {
        --mesh_count;
        henka_mesh_destroy(meshes[mesh_count]);
        meshes[mesh_count] = NULL;
    }
}

static void sandbox3d_game_authoring_report_open_failure(
    const char* stage,
    henka_result result,
    size_t object_index,
    henka_scene_document_id object_id,
    const henka_scene_document_object* object)
{
    const char* input_owned = getenv("HENKA_AUTOMATION_INPUT_OWNED");
    const char* diagnostics = getenv("HENKA_AUTOMATION_DIAGNOSTICS");

    if (stage == NULL || input_owned == NULL ||
        strcmp(input_owned, "1") != 0 || diagnostics == NULL ||
        strcmp(diagnostics, "1") != 0)
    {
        return;
    }
    printf(
        "HENKA_AUTOMATION_DIAGNOSTIC scene_open_candidate_failure "
        "stage=%s result=%d object_index=%zu document_id=%llu "
        "source_kind=%d asset_kind=%d primitive=%d path_empty=%u.\n",
        stage,
        (int)result,
        object_index,
        (unsigned long long)object_id,
        object != NULL ? (int)object->source.kind : -1,
        object != NULL ? (int)object->source.asset_kind : -1,
        object != NULL ? (int)object->source.primitive : -1,
        object != NULL && object->source.path[0] != '\0' ? 0U : 1U);
    fflush(stdout);
}

static henka_result sandbox3d_game_authoring_apply_document_render_state(
    const henka_scene_document* document,
    henka_scene* scene)
{
    henka_scene_environment_desc environment =
        henka_scene_environment_default();
    henka_scene_render_settings render_settings =
        henka_scene_render_settings_default();
    henka_scene_render_resources render_resources =
        henka_scene_render_resources_default();
    henka_result result;

    if (document == NULL || scene == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_scene_document_get_environment(document, &environment);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_environment(scene, environment);
    }
    if(result==HENKA_SUCCESS)
    {
        henka_scene_precipitation_desc precipitation={0};
        result=henka_scene_document_get_precipitation(document,&precipitation);
        if(result==HENKA_SUCCESS) result=henka_scene_set_precipitation(scene,precipitation);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_get_render_settings(
            document,
            &render_settings);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_render_settings(scene, render_settings);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_get_render_resources(
            document,
            &render_resources);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_set_render_resources(scene, render_resources);
    }
    if(result==HENKA_SUCCESS){
        const henka_scene_light_entry* entries=NULL;size_t count=0;
        result=henka_scene_document_get_extended_lights(document,&entries,&count);
        if(result==HENKA_SUCCESS)result=henka_scene_set_extended_lights(scene,entries,count);
    }
    return result;
}

static henka_result sandbox3d_game_authoring_sync_document_environment(
    henka_scene_document* document,
    const henka_scene* scene)
{
    henka_scene_environment_desc effective_environment;
    henka_scene_precipitation_desc precipitation={0};

    if (document == NULL || scene == NULL ||
        henka_scene_get_environment(scene, &effective_environment) != HENKA_SUCCESS ||
        henka_scene_get_precipitation(scene,&precipitation)!=HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_result result=henka_scene_document_set_environment(document,effective_environment);
    if(result==HENKA_SUCCESS) result=henka_scene_document_set_precipitation(document,precipitation);
    return result;
}

static henka_result sandbox3d_game_authoring_create_document_snapshot(
    const henka_scene_document* source,
    henka_scene_document** out_snapshot)
{
    henka_result result;

    if (source == NULL || out_snapshot == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_snapshot = NULL;
    result = henka_scene_document_create(out_snapshot);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_copy(*out_snapshot, source);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_scene_document_destroy(*out_snapshot);
        *out_snapshot = NULL;
    }
    return result;
}

static henka_result sandbox3d_game_authoring_open_project_internal(
    const char* project_root,
    const char* requested_relative_path,
    bool use_explicit_relative_path,
    henka_engine* engine,
    henka_asset_manager* assets,
    const henka_scene_document* prepared_document,
    const henka_scene_document* saved_baseline,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring)
{
    const char* bootstrap_relative_path = "project.hscene";
    henka_scene* candidate_scene = NULL;
    sandbox3d_game_authoring* candidate_authoring = NULL;
    char selected_relative_path[
        SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES];
    henka_scene_document_object object;
    henka_result result;
    size_t index;
    const char* failure_stage = "arguments";
    size_t failure_object_index = SIZE_MAX;
    henka_scene_document_id failure_object_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    const henka_scene_document_object* failure_object = NULL;

    if (out_scene != NULL)
    {
        *out_scene = NULL;
    }
    if (out_authoring != NULL)
    {
        *out_authoring = NULL;
    }
    if (project_root == NULL || project_root[0] == '\0' ||
        strlen(project_root) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
        out_scene == NULL || out_authoring == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Open always starts from fresh runtime state. The bootstrap path is
     * private to this constructor and is never used when a valid manifest is
     * present; an absent manifest is rejected instead of falling back to a
     * path held by another authoring session. */
    failure_stage = "create_candidate_scene";
    result = henka_scene_create(&candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    failure_stage = "create_candidate_authoring";
    result = sandbox3d_game_authoring_create(
        candidate_scene,
        bootstrap_relative_path,
        &candidate_authoring);
    if (result != HENKA_SUCCESS)
    {
        henka_scene_destroy(candidate_scene);
        return result;
    }
    if (!use_explicit_relative_path)
    {
        failure_stage = "resolve_startup_scene_path";
        result = sandbox3d_game_authoring_get_startup_scene_path(
            candidate_authoring,
            project_root,
            selected_relative_path,
            sizeof(selected_relative_path),
            false);
    }
    else
    {
        if (requested_relative_path == NULL)
        {
            failure_stage = "copy_explicit_scene_path";
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        else
        {
            const size_t requested_path_length =
                strlen(requested_relative_path);
            if (requested_path_length == 0U)
            {
                failure_stage = "copy_explicit_scene_path";
                result = HENKA_ERROR_INVALID_ARGUMENT;
            }
            else if (requested_path_length >= sizeof(selected_relative_path))
            {
                failure_stage = "copy_explicit_scene_path";
                result = HENKA_ERROR_LIMIT;
            }
            else
            {
                memcpy(
                    selected_relative_path,
                    requested_relative_path,
                    requested_path_length + 1U);
                result = HENKA_SUCCESS;
            }
        }
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "set_project_root";
        result = sandbox3d_game_authoring_set_project_root(
            candidate_authoring,
            project_root);
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "load_project_settings";
        result = sandbox3d_game_authoring_load_project_settings_state(
            candidate_authoring,
            project_root,
            selected_relative_path);
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "configure_candidate_assets";
        candidate_authoring->project_engine = engine;
        candidate_authoring->project_assets = assets;
        result = sandbox3d_scene_document_bridge_set_project_assets(
            candidate_authoring->bridge, assets, candidate_authoring->project_root);
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "set_candidate_relative_path";
        if (snprintf(
                candidate_authoring->relative_path,
                sizeof(candidate_authoring->relative_path),
                "%s",
                selected_relative_path) < 0 ||
            strlen(selected_relative_path) >=
                sizeof(candidate_authoring->relative_path))
        {
            result = HENKA_ERROR_LIMIT;
        }
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "load_scene_document";
        result = prepared_document
            ? henka_scene_document_copy(candidate_authoring->document,prepared_document)
            : henka_scene_document_load_file(candidate_authoring->document,project_root,selected_relative_path);
    }
    if (result==HENKA_SUCCESS)
    {
        failure_stage="validate_active_assemblies";
        result=sandbox3d_assembly_projection_prepare(candidate_authoring->document,
            project_root,&candidate_authoring->assembly);
        if (result==HENKA_SUCCESS)
            result=sandbox3d_scene_document_bridge_set_assembly_projection(candidate_authoring->bridge,
                &candidate_authoring->assembly);
    }
    if(result==HENKA_SUCCESS)
    {
        failure_stage="reserve_candidate_inventory";
        result=sandbox3d_game_authoring_reserve_inventory(candidate_authoring,
            henka_scene_document_get_object_count(candidate_authoring->document));
    }
    if (result == HENKA_SUCCESS)
    {
        sandbox3d_native_source_cache cache = {0};
        sandbox3d_native_source_cache_init(&cache,
            henka_scene_document_get_object_count(candidate_authoring->document));
        for (index = 0U;
            index < henka_scene_document_get_object_count(
                candidate_authoring->document);
            ++index)
        {
            henka_entity entity;
            henka_result bind_result;
            failure_object_index = index;
            failure_object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
            failure_object = NULL;
            failure_stage = "read_scene_document_object";
            if (henka_scene_document_get_object_at(
                    candidate_authoring->document,
                    index,
                    &object) != HENKA_SUCCESS ||
                object.id == HENKA_INVALID_SCENE_DOCUMENT_ID)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            failure_object_id = object.id;
            failure_object = &object;
            if (object.source.kind == HENKA_SCENE_DOCUMENT_SOURCE_ASSET &&
                object.source.asset_kind == HENKA_SCENE_DOCUMENT_ASSET_PREFAB)
            {
                if (object.source.prefab_instance_root_id == object.id)
                {
                    failure_stage = "materialize_prefab";
                    result = sandbox3d_game_authoring_materialize_prefab(
                        project_root,
                        assets,
                        candidate_scene,
                        candidate_authoring,
                        &object);
                    if (result != HENKA_SUCCESS)
                    {
                        break;
                    }
                }
                continue;
            }
            if (candidate_authoring->binding_count >=
                candidate_authoring->inventory_capacity)
            {
                failure_stage = "reserve_object_binding";
                result = HENKA_ERROR_LIMIT;
                break;
            }
            entity = henka_scene_create_entity_named(
                candidate_scene,
                object.name);
            if (entity == HENKA_INVALID_ENTITY)
            {
                failure_stage = "create_candidate_entity";
                result = HENKA_ERROR_OUT_OF_MEMORY;
                break;
            }
            {
                henka_mesh* owned_mesh = NULL;
                failure_stage = "materialize_source";
                const sandbox3d_assembly_projection_entry* active_root=
                    sandbox3d_assembly_projection_root(&candidate_authoring->assembly,object.id);
                result = sandbox3d_game_authoring_materialize_source(
                    project_root,
                    engine,
                    assets,
                    candidate_scene,
                    entity,
                    &object,
                    &owned_mesh, &cache,active_root?active_root->verified_mesh:NULL);
                if (result != HENKA_SUCCESS)
                {
                    break;
                }
                if (owned_mesh != NULL)
                {
                    if (candidate_authoring->owned_project_mesh_count >=
                        candidate_authoring->inventory_capacity)
                    {
                        failure_stage = "reserve_owned_mesh";
                        henka_mesh_destroy(owned_mesh);
                        result = HENKA_ERROR_LIMIT;
                        break;
                    }
                    candidate_authoring->owned_project_meshes[
                        candidate_authoring->owned_project_mesh_count++] = owned_mesh;
                }
            }
            failure_stage = "bind_document_object";
            bind_result = sandbox3d_scene_document_bridge_bind(
                candidate_authoring->bridge,
                object.id,
                entity);
            if (bind_result != HENKA_SUCCESS)
            {
                failure_stage = "bind_document_object";
                result = bind_result;
                break;
            }
            candidate_authoring->bindings[
                candidate_authoring->binding_count++] =
                (sandbox3d_game_authoring_binding){object.id, entity};
        }
        sandbox3d_native_source_cache_destroy(&cache);
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "validate_scene_document_bridge";
        result = sandbox3d_scene_document_bridge_validate(
            candidate_authoring->bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "apply_scene_objects";
        result = sandbox3d_scene_document_bridge_apply_objects(
            candidate_authoring->bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "apply_scene_hierarchy";
        result = sandbox3d_scene_document_bridge_apply_hierarchy(
            candidate_authoring->bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "apply_scene_camera";
        result = sandbox3d_scene_document_bridge_apply_camera(
            candidate_authoring->bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "apply_scene_render_state";
        result = sandbox3d_game_authoring_apply_document_render_state(
            candidate_authoring->document,
            candidate_scene);
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "synchronize_effective_scene_environment";
        result = sandbox3d_game_authoring_sync_document_environment(
            candidate_authoring->document,
            candidate_scene);
    }
    if (result == HENKA_SUCCESS)
    {
        failure_stage = "capture_saved_baseline";
        result = sandbox3d_game_authoring_create_document_snapshot(
            saved_baseline?saved_baseline:candidate_authoring->document,
            &candidate_authoring->saved_document);
    }
    if (result != HENKA_SUCCESS)
    {
        sandbox3d_game_authoring_report_open_failure(
            failure_stage,
            result,
            failure_object_index,
            failure_object_id,
            failure_object);
        sandbox3d_game_authoring_destroy(candidate_authoring);
        henka_scene_destroy(candidate_scene);
        return result;
    }

    *out_scene = candidate_scene;
    *out_authoring = candidate_authoring;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_open_project(
    const char* project_root,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring)
{
    return sandbox3d_game_authoring_open_project_internal(
        project_root,
        NULL,
        false,
        NULL,
        NULL,
        NULL,
        NULL,
        out_scene,
        out_authoring);
}

henka_result sandbox3d_game_authoring_open_project_with_assets(
    const char* project_root,
    henka_asset_manager* assets,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring)
{
    if (assets == NULL)
    {
        if (out_scene != NULL) *out_scene = NULL;
        if (out_authoring != NULL) *out_authoring = NULL;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_game_authoring_open_project_internal(
        project_root,
        NULL,
        false,
        NULL,
        assets,
        NULL,
        NULL,
        out_scene,
        out_authoring);
}

henka_result sandbox3d_game_authoring_open_project_with_engine(
    const char* project_root,
    henka_engine* engine,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring)
{
    henka_asset_manager* assets;

    if (engine == NULL)
    {
        if (out_scene != NULL) *out_scene = NULL;
        if (out_authoring != NULL) *out_authoring = NULL;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (assets == NULL)
    {
        if (out_scene != NULL) *out_scene = NULL;
        if (out_authoring != NULL) *out_authoring = NULL;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_game_authoring_open_project_internal(
        project_root,
        NULL,
        false,
        engine,
        assets,
        NULL,
        NULL,
        out_scene,
        out_authoring);
}

henka_result sandbox3d_game_authoring_open_scene(
    const char* project_root,
    const char* relative_path,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring)
{
    return sandbox3d_game_authoring_open_project_internal(
        project_root,
        relative_path,
        true,
        NULL,
        NULL,
        NULL,
        NULL,
        out_scene,
        out_authoring);
}

henka_result sandbox3d_game_authoring_open_scene_with_engine(
    const char* project_root,
    const char* relative_path,
    henka_engine* engine,
    henka_scene** out_scene,
    sandbox3d_game_authoring** out_authoring)
{
    henka_asset_manager* assets;

    if (engine == NULL)
    {
        if (out_scene != NULL) *out_scene = NULL;
        if (out_authoring != NULL) *out_authoring = NULL;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    assets = henka_engine_get_asset_manager(engine);
    if (assets == NULL)
    {
        if (out_scene != NULL) *out_scene = NULL;
        if (out_authoring != NULL) *out_authoring = NULL;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_game_authoring_open_project_internal(
        project_root,
        relative_path,
        true,
        engine,
        assets,
        NULL,
        NULL,
        out_scene,
        out_authoring);
}

void sandbox3d_game_authoring_destroy(
    sandbox3d_game_authoring* authoring)
{
    if (authoring == NULL)
    {
        return;
    }
    if (authoring->play_session != NULL)
    {
        (void)sandbox3d_play_session_stop(authoring->play_session);
    }
    sandbox3d_play_session_destroy(authoring->play_session);
    sandbox3d_scene_document_bridge_destroy(authoring->play_bridge);
    henka_scene_destroy(authoring->play_scene);
    sandbox3d_game_authoring_clear_native_play(authoring);
    henka_physics_world_destroy(authoring->play_world);
    henka_script_state_store_destroy(authoring->play_script_state_store);
    henka_script_state_store_destroy(authoring->script_state_store);
    sandbox3d_scene_document_bridge_destroy(authoring->bridge);
    sandbox3d_assembly_projection_destroy(&authoring->assembly);
    for(size_t i=0;i<authoring->history_entry_count;++i) sandbox3d_game_authoring_destroy_history_entry(&authoring->history[i]);
    for(size_t i=0;i<authoring->assembly_stage_count;++i)
        sandbox3d_project_destroy_native_geometry_stage(authoring->assembly_stages[i]);
    henka_free(authoring->assembly_stages);

    henka_scene_document_destroy(authoring->saved_document);
    henka_scene_document_destroy(authoring->document);
    henka_settings_destroy(authoring->saved_dialogue_settings);
    henka_settings_destroy(authoring->draft_dialogue_settings);
    while (authoring->project_prefab_count > 0U)
    {
        --authoring->project_prefab_count;
        henka_prefab_instance_destroy(
            authoring->project_prefab_instances[
                authoring->project_prefab_count]);
        if (!authoring->project_prefab_manager_owned[
                authoring->project_prefab_count])
        {
            henka_prefab_destroy(
                authoring->project_prefabs[authoring->project_prefab_count]);
        }
        authoring->project_prefab_instances[
            authoring->project_prefab_count] = NULL;
        authoring->project_prefabs[
            authoring->project_prefab_count] = NULL;
        authoring->project_prefab_manager_owned[
            authoring->project_prefab_count] = false;
    }
    while (authoring->owned_project_mesh_count > 0U)
    {
        --authoring->owned_project_mesh_count;
        henka_mesh_destroy(
            authoring->owned_project_meshes[
                authoring->owned_project_mesh_count]);
        authoring->owned_project_meshes[
            authoring->owned_project_mesh_count] = NULL;
    }
    henka_free(authoring->bindings);henka_free(authoring->owned_project_meshes);
    henka_free(authoring->project_prefabs);henka_free(authoring->project_prefab_instances);
    henka_free(authoring->project_prefab_manager_owned);
    henka_free(authoring);
}

static henka_result sandbox3d_game_authoring_register_entity_once(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_id* out_document_id)
{
    henka_scene_document_object object;
    henka_scene_document_id document_id;
    henka_entity parent_entity = HENKA_INVALID_ENTITY;
    size_t parent_index;
    henka_result result;

    if (authoring == NULL || out_document_id == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    size_t required;
    if(!henka_checked_size_add(authoring->binding_count,1U,&required))return HENKA_ERROR_LIMIT;
    result=sandbox3d_game_authoring_reserve_inventory(authoring,required);
    if(result!=HENKA_SUCCESS)return result;
    if (sandbox3d_game_authoring_find_binding(authoring, entity) != SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_game_authoring_build_object(
        authoring, entity, &object);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (henka_scene_get_entity_parent(
            authoring->scene, entity, &parent_entity) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (parent_entity != HENKA_INVALID_ENTITY)
    {
        parent_index = sandbox3d_game_authoring_find_binding(
            authoring, parent_entity);
        if (parent_index == SIZE_MAX)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (sandbox3d_assembly_projection_member(&authoring->assembly,authoring->bindings[parent_index].document_id))
            return HENKA_ERROR_INVALID_STATE;
        object.parent_id = authoring->bindings[parent_index].document_id;
    }
    result = henka_scene_document_add_object(authoring->document, &object, &document_id);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = sandbox3d_scene_document_bridge_bind(authoring->bridge, document_id, entity);
    if (result != HENKA_SUCCESS)
    {
        (void)henka_scene_document_remove_object(authoring->document, document_id);
        return result;
    }
    authoring->bindings[authoring->binding_count++] =
        (sandbox3d_game_authoring_binding){document_id, entity};
    *out_document_id = document_id;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_create_audio_emitter(
    sandbox3d_game_authoring* authoring, henka_transform transform,
    henka_entity* out_entity, henka_scene_document_id* out_document_id)
{
    henka_entity candidate;
    henka_scene_document_id id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_result result;
    if (out_entity != NULL) *out_entity = HENKA_INVALID_ENTITY;
    if (out_document_id != NULL) *out_document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    if (authoring == NULL || authoring->scene == NULL ||
        out_entity == NULL || out_document_id == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (sandbox3d_game_authoring_is_play_locked(authoring))
        return HENKA_ERROR_INVALID_STATE;

    candidate = henka_scene_create_entity_named(authoring->scene, "Audio Emitter");
    if (candidate == HENKA_INVALID_ENTITY) return HENKA_ERROR_OUT_OF_MEMORY;
    result = henka_scene_set_entity_transform(authoring->scene, candidate, transform);
    if (result == HENKA_SUCCESS)
        result = henka_scene_set_entity_renderer_enabled(authoring->scene, candidate, false);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_game_authoring_register_entity(authoring, candidate, &id);
    if (result != HENKA_SUCCESS)
    {
        henka_scene_destroy_entity(authoring->scene, candidate);
        return result;
    }
    *out_entity = candidate;
    *out_document_id = id;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_register_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_id* out_document_id)
{
    henka_entity inline_chain[16U],*chain=inline_chain;
    size_t chain_capacity=16U;
    henka_entity current_entity;
    henka_scene_document_object target_object;
    henka_scene_document_id document_id;
    henka_result result;
    size_t chain_count = 0U;
    size_t initial_binding_count;
    size_t index;

    if (out_document_id != NULL)
    {
        *out_document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    }
    if (authoring == NULL || out_document_id == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Validate the target before honoring an existing binding so stale scene
     * entities cannot be mistaken for an idempotent registration. */
    result = sandbox3d_game_authoring_build_object(
        authoring, entity, &target_object);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    index = sandbox3d_game_authoring_find_binding(authoring, entity);
    if (index != SIZE_MAX)
    {
        *out_document_id = authoring->bindings[index].document_id;
        return HENKA_SUCCESS;
    }

    /* Preflight the complete live parent chain before mutating the document
     * or bridge.  This makes registration independent of scene iteration
     * order and keeps failures before the first visible authoring mutation. */
    current_entity = entity;
    while (current_entity != HENKA_INVALID_ENTITY &&
           sandbox3d_game_authoring_find_binding(authoring, current_entity) == SIZE_MAX)
    {
        henka_scene_document_object preflight_object;
        henka_entity parent_entity = HENKA_INVALID_ENTITY;

        if(chain_count==chain_capacity)
        {
            size_t cap,bytes;
            if(!henka_checked_array_capacity(chain_capacity,chain_count+1U,16U,sizeof(*chain),
                HENKA_SCENE_ENTITY_SLOT_CAPACITY,&cap)||
                !henka_checked_size_multiply(cap,sizeof(*chain),&bytes))
            {result=HENKA_ERROR_LIMIT;goto register_cleanup;}
            henka_entity* grown=henka_malloc(bytes);
            if(!grown){result=HENKA_ERROR_OUT_OF_MEMORY;goto register_cleanup;}
            memcpy(grown,chain,chain_count*sizeof(*chain));
            if(chain!=inline_chain)henka_free(chain);
            chain=grown;chain_capacity=cap;
        }
        for (index = 0U; index < chain_count; ++index)
        {
            if (chain[index] == current_entity)
            {
                result=HENKA_ERROR_INVALID_ARGUMENT;goto register_cleanup;
            }
        }
        result = sandbox3d_game_authoring_build_object(
            authoring, current_entity, &preflight_object);
        if (result != HENKA_SUCCESS)
        {
            goto register_cleanup;
        }
        if (henka_scene_get_entity_parent(
                authoring->scene, current_entity, &parent_entity) != HENKA_SUCCESS)
        {
            result=HENKA_ERROR_INVALID_ARGUMENT;goto register_cleanup;
        }
        chain[chain_count++] = current_entity;
        current_entity = parent_entity;
    }
    size_t required;
    if(!henka_checked_size_add(authoring->binding_count,chain_count,&required)){result=HENKA_ERROR_LIMIT;goto register_cleanup;}
    result=sandbox3d_game_authoring_reserve_inventory(authoring,required);
    if(result==HENKA_SUCCESS)result=sandbox3d_scene_document_bridge_reserve_bindings(authoring->bridge,required);
    if(result==HENKA_SUCCESS)result=henka_scene_document_reserve_object_capacity(authoring->document,required);
    if(result!=HENKA_SUCCESS)goto register_cleanup;

    initial_binding_count = authoring->binding_count;
    for (index = chain_count; index > 0U; --index)
    {
        result = sandbox3d_game_authoring_register_entity_once(
            authoring, chain[index - 1U], &document_id);
        if (result != HENKA_SUCCESS)
        {
            while (authoring->binding_count > initial_binding_count)
            {
                henka_entity rollback_entity =
                    authoring->bindings[authoring->binding_count - 1U].entity;
                if (sandbox3d_game_authoring_unregister_entity(
                        authoring, rollback_entity) != HENKA_SUCCESS)
                {
                    result=HENKA_ERROR_UNKNOWN;goto register_cleanup;
                }
            }
            goto register_cleanup;
        }
    }

    index = sandbox3d_game_authoring_find_binding(authoring, entity);
    if (index == SIZE_MAX)
    {
        result=HENKA_ERROR_UNKNOWN;goto register_cleanup;
    }
    if (chain_count > 0U)
    {
        sandbox3d_game_authoring_clear_history(authoring);
    }
    *out_document_id = authoring->bindings[index].document_id;
    result=HENKA_SUCCESS;
register_cleanup:
    if(chain!=inline_chain)henka_free(chain);
    return result;
}

henka_result sandbox3d_game_authoring_register_duplicate_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity source_entity,
    henka_entity duplicate_entity,
    henka_scene_document_id* out_document_id)
{
    henka_scene_document_id source_document_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object source_object;

    if (out_document_id != NULL)
    {
        *out_document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    }
    if (authoring == NULL || out_document_id == NULL ||
        source_entity == HENKA_INVALID_ENTITY ||
        duplicate_entity == HENKA_INVALID_ENTITY ||
        source_entity == duplicate_entity ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        sandbox3d_game_authoring_find_binding(authoring, duplicate_entity) !=
            SIZE_MAX ||
        sandbox3d_game_authoring_build_object(
            authoring, source_entity, &source_object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            source_entity,
            &source_document_id,
            &source_object) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (source_document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        source_object.source.prefab_instance_root_id !=
            HENKA_INVALID_SCENE_DOCUMENT_ID ||
        source_object.source.prefab_source_id !=
            HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
        source_object.source.prefab_source_revision != 0U ||
        source_object.source.prefab_local_transform_override)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (sandbox3d_assembly_projection_member(&authoring->assembly,source_document_id))
        return HENKA_ERROR_INVALID_STATE;
    return sandbox3d_game_authoring_register_entity(
        authoring, duplicate_entity, out_document_id);
}

henka_result sandbox3d_game_authoring_create_prefab_asset(
    sandbox3d_game_authoring* authoring,
    henka_entity root_entity,
    const char* project_root,
    const char* relative_path)
{
    henka_scene_document_id document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_prefab* prefab = NULL;
    henka_result result;

    if (authoring == NULL || authoring->scene == NULL ||
        root_entity == HENKA_INVALID_ENTITY || project_root == NULL ||
        project_root[0] == '\0' || relative_path == NULL ||
        relative_path[0] == '\0' ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        !henka_scene_is_entity_valid(authoring->scene, root_entity) ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, root_entity, &document_id, &object) != HENKA_SUCCESS ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        object.source.prefab_instance_root_id !=
            HENKA_INVALID_SCENE_DOCUMENT_ID ||
        object.source.prefab_source_id !=
            HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
        object.source.prefab_source_revision != 0U ||
        object.source.prefab_local_transform_override)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (sandbox3d_assembly_projection_member(&authoring->assembly,document_id)) return HENKA_ERROR_INVALID_STATE;
    result = henka_prefab_create_from_scene(
        authoring->scene, root_entity, &prefab);
    if (result == HENKA_SUCCESS)
    {
        result = henka_prefab_set_asset_path(prefab, relative_path);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_prefab_save_file(
            prefab,
            authoring->project_assets,
            project_root,
            relative_path);
    }
    henka_prefab_destroy(prefab);
    return result;
}

static henka_result sandbox3d_game_authoring_instantiate_prefab_asset_internal(
    sandbox3d_game_authoring* authoring,
    const char* asset_path,
    henka_entity placement_parent_entity,
    henka_transform root_transform,
    henka_entity* out_root_entity)
{
    henka_prefab* prefab = NULL;
    henka_prefab_instance* instance = NULL;
    henka_entity* entities=NULL;
    henka_scene_document_id* document_ids=NULL;
    size_t initial_binding_count;
    size_t entity_count;
    size_t index;
    size_t root_index = SIZE_MAX;
    henka_entity root_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id placement_parent_document_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object placement_parent_object;
    henka_scene_document_id root_document_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_result result;

    if (out_root_entity != NULL)
    {
        *out_root_entity = HENKA_INVALID_ENTITY;
    }
    if (authoring == NULL || authoring->scene == NULL ||
        authoring->document == NULL || authoring->bridge == NULL ||
        authoring->project_assets == NULL || asset_path == NULL ||
        asset_path[0] == '\0' || out_root_entity == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (placement_parent_entity != HENKA_INVALID_ENTITY &&
        (henka_scene_is_entity_valid(
             authoring->scene, placement_parent_entity) == false ||
         sandbox3d_game_authoring_get_object_for_entity(
             authoring,
             placement_parent_entity,
             &placement_parent_document_id,
             &placement_parent_object) != HENKA_SUCCESS ||
         placement_parent_document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
          (placement_parent_object.source.kind ==
               HENKA_SCENE_DOCUMENT_SOURCE_ASSET &&
              placement_parent_object.source.asset_kind ==
               HENKA_SCENE_DOCUMENT_ASSET_PREFAB)))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_assets_load_prefab_asset(
        authoring->project_assets, asset_path, NULL, &prefab);
    if (result != HENKA_SUCCESS || prefab == NULL)
    {
        return result == HENKA_SUCCESS ? HENKA_ERROR_ASSET_SOURCE : result;
    }
    entity_count = henka_prefab_get_entity_count(prefab);
    initial_binding_count = authoring->binding_count;
    size_t required;
    if(entity_count==0U||
       !henka_checked_size_add(initial_binding_count,entity_count,&required))return HENKA_ERROR_LIMIT;
    result=sandbox3d_game_authoring_reserve_inventory(authoring,required);
    if(result!=HENKA_SUCCESS)return result;
    entities=henka_calloc(entity_count,sizeof(*entities));document_ids=henka_calloc(entity_count,sizeof(*document_ids));
    if(!entities||!document_ids)
    {henka_free(entities);henka_free(document_ids);return HENKA_ERROR_OUT_OF_MEMORY;}

    if (placement_parent_entity == HENKA_INVALID_ENTITY)
    {
        result = henka_prefab_instantiate_with_instance(
            prefab, authoring->scene, root_transform, &instance);
    }
    else
    {
        result = henka_prefab_instantiate_under_parent_with_instance(
            prefab,
            authoring->scene,
            placement_parent_entity,
            root_transform,
            &instance);
    }
    if (result != HENKA_SUCCESS || instance == NULL)
    {
        henka_free(entities);henka_free(document_ids);
        return result == HENKA_SUCCESS ? HENKA_ERROR_UNKNOWN : result;
    }
    result = henka_prefab_instance_get_root_entity(instance, &root_entity);
    if (result != HENKA_SUCCESS || root_entity == HENKA_INVALID_ENTITY)
    {
        goto rollback;
    }

    for (index = 0U; index < entity_count; ++index)
    {
        henka_prefab_source_id source_id = HENKA_INVALID_PREFAB_SOURCE_ID;

        if (henka_prefab_get_source_id_at(prefab, index, &source_id) !=
                HENKA_SUCCESS ||
            source_id == HENKA_INVALID_PREFAB_SOURCE_ID ||
            henka_prefab_instance_get_entity_for_source_id(
                instance, source_id, &entities[index]) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto rollback;
        }
        if (sandbox3d_game_authoring_register_entity(
                authoring, entities[index], &document_ids[index]) !=
                HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto rollback;
        }
        if (entities[index] == root_entity)
        {
            root_index = index;
            root_document_id = document_ids[index];
        }
    }
    if (root_index == SIZE_MAX ||
        root_document_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto rollback;
    }

    for (index = 0U; index < entity_count; ++index)
    {
        henka_scene_document_object object;
        henka_entity parent_entity = HENKA_INVALID_ENTITY;
        size_t parent_index;
        henka_prefab_source_id source_id = HENKA_INVALID_PREFAB_SOURCE_ID;
        int path_written;

        if (sandbox3d_game_authoring_get_object_for_entity(
                authoring,
                entities[index],
                &document_ids[index],
                &object) != HENKA_SUCCESS ||
            henka_prefab_get_source_id_at(prefab, index, &source_id) !=
                HENKA_SUCCESS ||
            source_id == HENKA_INVALID_PREFAB_SOURCE_ID ||
            henka_scene_get_entity_parent(
                authoring->scene, entities[index], &parent_entity) !=
                HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto rollback;
        }

        object.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
        object.source.asset_kind = HENKA_SCENE_DOCUMENT_ASSET_PREFAB;
        path_written = snprintf(
            object.source.path,
            sizeof(object.source.path),
            "%s",
            asset_path);
        if (path_written < 0 ||
            (size_t)path_written >= sizeof(object.source.path))
        {
            result = HENKA_ERROR_LIMIT;
            goto rollback;
        }
        object.source.prefab_instance_root_id = root_document_id;
        object.source.prefab_source_id = source_id;
        object.source.prefab_source_revision =
            henka_prefab_get_revision(prefab);
        object.source.prefab_local_transform_override = false;
        object.source.prefab_local_transform = henka_transform_identity();
        if (parent_entity == HENKA_INVALID_ENTITY)
        {
            object.parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
        }
        else if (parent_entity == placement_parent_entity)
        {
            object.parent_id = placement_parent_document_id;
        }
        else
        {
            for (parent_index = 0U; parent_index < entity_count; ++parent_index)
            {
                if (entities[parent_index] == parent_entity)
                {
                    object.parent_id = document_ids[parent_index];
                    break;
                }
            }
            if (parent_index == entity_count)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto rollback;
            }
        }
        result = henka_scene_document_set_object(authoring->document, &object);
        if (result != HENKA_SUCCESS)
        {
            goto rollback;
        }
    }

    authoring->project_prefabs[authoring->project_prefab_count] = prefab;
    authoring->project_prefab_instances[
        authoring->project_prefab_count] = instance;
    authoring->project_prefab_manager_owned[
        authoring->project_prefab_count] = true;
    authoring->project_prefab_count += 1U;
    *out_root_entity = root_entity;
    henka_free(entities);henka_free(document_ids);
    return HENKA_SUCCESS;

rollback:
    while (authoring->binding_count > initial_binding_count)
    {
        const sandbox3d_game_authoring_binding binding =
            authoring->bindings[authoring->binding_count - 1U];
        (void)sandbox3d_scene_document_bridge_unbind(
            authoring->bridge, binding.document_id);
        (void)henka_scene_document_remove_object(
            authoring->document, binding.document_id);
        authoring->binding_count -= 1U;
    }
    (void)henka_prefab_instance_destroy_entities(instance);
    henka_prefab_instance_destroy(instance);
    henka_free(entities);henka_free(document_ids);
    return result;
}

henka_result sandbox3d_game_authoring_instantiate_prefab_asset(
    sandbox3d_game_authoring* authoring,
    const char* asset_path,
    henka_transform root_transform,
    henka_entity* out_root_entity)
{
    if (authoring && authoring->assembly.count)
    {if (out_root_entity) *out_root_entity=HENKA_INVALID_ENTITY;return HENKA_ERROR_INVALID_STATE;}

    return sandbox3d_game_authoring_instantiate_prefab_asset_internal(
        authoring,
        asset_path,
        HENKA_INVALID_ENTITY,
        root_transform,
        out_root_entity);
}

henka_result sandbox3d_game_authoring_instantiate_prefab_asset_under_parent(
    sandbox3d_game_authoring* authoring,
    const char* asset_path,
    henka_entity parent_entity,
    henka_transform root_transform,
    henka_entity* out_root_entity)
{
    if (authoring && authoring->assembly.count)
    {if (out_root_entity) *out_root_entity=HENKA_INVALID_ENTITY;return HENKA_ERROR_INVALID_STATE;}

    if (parent_entity == HENKA_INVALID_ENTITY)
    {
        if (out_root_entity != NULL)
        {
            *out_root_entity = HENKA_INVALID_ENTITY;
        }
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_game_authoring_instantiate_prefab_asset_internal(
        authoring,
        asset_path,
        parent_entity,
        root_transform,
        out_root_entity);
}

static bool sandbox3d_game_authoring_entity_is_prefab_member(
    const henka_entity* entities,
    size_t entity_count,
    henka_entity entity)
{
    size_t index;

    if (entities == NULL || entity == HENKA_INVALID_ENTITY)
    {
        return false;
    }
    for (index = 0U; index < entity_count; ++index)
    {
        if (entities[index] == entity)
        {
            return true;
        }
    }
    return false;
}

static bool sandbox3d_game_authoring_document_id_is_prefab_member(
    const henka_scene_document_id* document_ids,
    size_t document_count,
    henka_scene_document_id document_id)
{
    size_t index;

    if (document_ids == NULL ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        return false;
    }
    for (index = 0U; index < document_count; ++index)
    {
        if (document_ids[index] == document_id)
        {
            return true;
        }
    }
    return false;
}

static void sandbox3d_game_authoring_remove_binding_at(
    sandbox3d_game_authoring* authoring,
    size_t index)
{
    if (authoring == NULL || index >= authoring->binding_count)
    {
        return;
    }
    if (index + 1U < authoring->binding_count)
    {
        memmove(
            &authoring->bindings[index],
            &authoring->bindings[index + 1U],
            (authoring->binding_count - index - 1U) *
                sizeof(authoring->bindings[0]));
    }
    --authoring->binding_count;
    authoring->bindings[authoring->binding_count] =
        (sandbox3d_game_authoring_binding){
            HENKA_INVALID_SCENE_DOCUMENT_ID,
            HENKA_INVALID_ENTITY};
}

henka_result sandbox3d_game_authoring_destroy_prefab_instance(
    sandbox3d_game_authoring* authoring,
    henka_entity instance_entity)
{
    if (authoring && authoring->assembly.count) return HENKA_ERROR_INVALID_STATE;

    henka_scene_document_id instance_document_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object instance_object;
    henka_scene_document_object root_object;
    henka_prefab_instance* instance = NULL;
    henka_entity resolved_entity = HENKA_INVALID_ENTITY;
    henka_entity* entities=NULL;
    henka_scene_document_id *document_ids=NULL,*parent_ids=NULL;
    bool* removed=NULL;
    size_t entity_count;
    size_t document_count;
    size_t index;
    size_t remaining;
    henka_result result;

    if (authoring == NULL || authoring->scene == NULL ||
        authoring->document == NULL || authoring->bridge == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        instance_entity == HENKA_INVALID_ENTITY ||
        !henka_scene_is_entity_valid(authoring->scene, instance_entity) ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            instance_entity,
            &instance_document_id,
            &instance_object) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = sandbox3d_game_authoring_find_prefab_instance(
        authoring,
        authoring->document,
        &instance_object,
        &instance,
        &resolved_entity);
    if (result != HENKA_SUCCESS || instance == NULL ||
        resolved_entity != instance_entity ||
        instance_document_id == HENKA_INVALID_SCENE_DOCUMENT_ID ||
        instance_object.source.prefab_instance_root_id ==
            HENKA_INVALID_SCENE_DOCUMENT_ID ||
        henka_scene_document_get_object(
            authoring->document,
            instance_object.source.prefab_instance_root_id,
            &root_object) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    entity_count = henka_prefab_instance_get_entity_count(instance);
    if(entity_count==0U)return HENKA_ERROR_INVALID_ARGUMENT;
    entities=henka_calloc(entity_count,sizeof(*entities));document_ids=henka_calloc(entity_count,sizeof(*document_ids));
    parent_ids=henka_calloc(entity_count,sizeof(*parent_ids));removed=henka_calloc(entity_count,sizeof(*removed));
    if(!entities||!document_ids||!parent_ids||!removed)
    {result=HENKA_ERROR_OUT_OF_MEMORY;goto destroy_cleanup;}
    if (root_object.id != instance_object.source.prefab_instance_root_id ||
        root_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
        root_object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
        root_object.source.prefab_instance_root_id != root_object.id ||
        root_object.source.prefab_source_id ==
            HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
        root_object.source.prefab_source_revision !=
            instance_object.source.prefab_source_revision ||
        strcmp(root_object.source.path, instance_object.source.path) != 0)
    {
        result=HENKA_ERROR_INVALID_ARGUMENT;goto destroy_cleanup;
    }

    for (index = 0U; index < entity_count; ++index)
    {
        henka_scene_document_object object;
        henka_entity bound_entity = HENKA_INVALID_ENTITY;

        if (henka_prefab_instance_get_entity_at(
                instance, index, &entities[index]) != HENKA_SUCCESS ||
            sandbox3d_game_authoring_get_object_for_entity(
                authoring,
                entities[index],
                &document_ids[index],
                &object) != HENKA_SUCCESS ||
            document_ids[index] == HENKA_INVALID_SCENE_DOCUMENT_ID ||
            object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
            object.source.asset_kind != HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
            object.source.prefab_instance_root_id !=
                root_object.id ||
            object.source.prefab_source_id ==
                HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID ||
            object.source.prefab_source_revision !=
                root_object.source.prefab_source_revision ||
            strcmp(object.source.path, root_object.source.path) != 0 ||
            henka_scene_document_get_object(
                authoring->document,
                document_ids[index],
                &object) != HENKA_SUCCESS ||
            sandbox3d_scene_document_bridge_get_entity(
                authoring->bridge,
                document_ids[index],
                &bound_entity) != HENKA_SUCCESS ||
            bound_entity != entities[index])
        {
            result=HENKA_ERROR_INVALID_ARGUMENT;goto destroy_cleanup;
        }
        if(sandbox3d_game_authoring_dialogue_protects_object(authoring,document_ids[index]))
        {result=HENKA_ERROR_INVALID_STATE;goto destroy_cleanup;}
        parent_ids[index] = object.parent_id;
    }

    for (index = 0U; index < entity_count; ++index)
    {
        size_t child_count;
        size_t child_index;

        if (henka_scene_get_entity_child_count(
                authoring->scene,
                entities[index],
                &child_count) != HENKA_SUCCESS)
        {
            result=HENKA_ERROR_INVALID_ARGUMENT;goto destroy_cleanup;
        }
        for (child_index = 0U; child_index < child_count; ++child_index)
        {
            henka_entity child_entity = HENKA_INVALID_ENTITY;
            if (henka_scene_get_entity_child_at_index(
                    authoring->scene,
                    entities[index],
                    child_index,
                    &child_entity) != HENKA_SUCCESS ||
                !sandbox3d_game_authoring_entity_is_prefab_member(
                    entities,
                    entity_count,
                    child_entity))
            {
                result=HENKA_ERROR_INVALID_ARGUMENT;goto destroy_cleanup;
            }
        }
    }

    document_count = henka_scene_document_get_object_count(authoring->document);
    for (index = 0U; index < document_count; ++index)
    {
        henka_scene_document_object object;
        size_t member_index;

        if (henka_scene_document_get_object_at(
                authoring->document, index, &object) != HENKA_SUCCESS)
        {
            result=HENKA_ERROR_INVALID_ARGUMENT;goto destroy_cleanup;
        }
        for (member_index = 0U; member_index < entity_count; ++member_index)
        {
            if (object.parent_id == document_ids[member_index] &&
                !sandbox3d_game_authoring_document_id_is_prefab_member(
                    document_ids,
                    entity_count,
                    object.id))
            {
                result=HENKA_ERROR_INVALID_ARGUMENT;goto destroy_cleanup;
            }
        }
    }

    if (!henka_scene_has_render_revision_capacity(
            authoring->scene, (uint64_t)entity_count))
    {
        result=HENKA_ERROR_LIMIT;goto destroy_cleanup;
    }
    result = henka_prefab_instance_destroy_entities(instance);
    if (result != HENKA_SUCCESS)
    {
        goto destroy_cleanup;
    }

    remaining = entity_count;
    while (remaining > 0U)
    {
        bool removed_one = false;
        for (index = 0U; index < entity_count; ++index)
        {
            size_t child_index;
            bool has_remaining_child = false;
            size_t binding_index;

            if (removed[index])
            {
                continue;
            }
            for (child_index = 0U; child_index < entity_count; ++child_index)
            {
                if (!removed[child_index] &&
                    parent_ids[child_index] == document_ids[index])
                {
                    has_remaining_child = true;
                    break;
                }
            }
            if (has_remaining_child)
            {
                continue;
            }
            if (sandbox3d_scene_document_bridge_unbind(
                    authoring->bridge, document_ids[index]) != HENKA_SUCCESS ||
                henka_scene_document_remove_object(
                    authoring->document, document_ids[index]) != HENKA_SUCCESS ||
                (binding_index = sandbox3d_game_authoring_find_binding(
                     authoring, entities[index])) == SIZE_MAX)
            {
                result=HENKA_ERROR_UNKNOWN;goto destroy_cleanup;
            }
            sandbox3d_game_authoring_remove_binding_at(authoring, binding_index);
            removed[index] = true;
            --remaining;
            removed_one = true;
            break;
        }
        if (!removed_one)
        {
            result=HENKA_ERROR_UNKNOWN;goto destroy_cleanup;
        }
    }
    sandbox3d_game_authoring_clear_history(authoring);
    result=HENKA_SUCCESS;
destroy_cleanup:
    henka_free(entities);henka_free(document_ids);henka_free(parent_ids);henka_free(removed);
    return result;
}

static henka_result sandbox3d_game_authoring_prepare_unpacked_source(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_object* object)
{
    henka_scene_document_object defaults;
    henka_asset_metadata metadata;
    henka_mesh* mesh = NULL;
    int written;

    if (authoring == NULL || authoring->scene == NULL || object == NULL ||
        entity == HENKA_INVALID_ENTITY ||
        !henka_scene_is_entity_valid(authoring->scene, entity) ||
        henka_scene_get_entity_mesh(authoring->scene, entity, &mesh) !=
            HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    defaults = henka_scene_document_object_default();
    object->source = defaults.source;
    if (mesh == NULL)
    {
        return HENKA_SUCCESS;
    }

    memset(&metadata, 0, sizeof(metadata));
    if (authoring->project_assets == NULL ||
        henka_assets_get_mesh_metadata(
            authoring->project_assets, mesh, &metadata) != HENKA_SUCCESS ||
        !metadata.loaded || metadata.fallback ||
        metadata.source_path == NULL || metadata.source_path[0] == '\0' ||
        strlen(metadata.source_path) >= sizeof(object->source.path))
    {
        /* Unpack must not turn a borrowed Prefab mesh into an unreconstructible
         * ordinary object. Unsupported native/anonymous mesh ownership stays
         * Prefab-backed until an explicit durable source authority exists. */
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    object->source.kind = HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
    object->source.asset_kind = HENKA_SCENE_DOCUMENT_ASSET_MESH;
    written = snprintf(
        object->source.path,
        sizeof(object->source.path),
        "%s",
        metadata.source_path);
    if (written < 0 || (size_t)written >= sizeof(object->source.path))
    {
        return HENKA_ERROR_LIMIT;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_unpack_prefab_instance(
    sandbox3d_game_authoring* authoring,
    henka_entity instance_entity)
{
    if (authoring && authoring->assembly.count) return HENKA_ERROR_INVALID_STATE;

    henka_scene_document* candidate = NULL;
    sandbox3d_scene_document_bridge* candidate_bridge = NULL;
    henka_scene_document_object instance_object;
    henka_prefab_instance* instance = NULL;
    henka_entity resolved_entity = HENKA_INVALID_ENTITY;
    henka_entity* entities=NULL;
    henka_scene_document_id* document_ids=NULL;
    henka_scene_document_id instance_document_id=HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object* unpacked_objects = NULL;
    henka_scene_document_id root_document_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    size_t entity_count;
    size_t root_index = SIZE_MAX;
    size_t prefab_index = SIZE_MAX;
    size_t binding_index;
    size_t index;
    henka_result result;

    if (authoring == NULL || authoring->scene == NULL ||
        authoring->document == NULL || authoring->bridge == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        instance_entity == HENKA_INVALID_ENTITY ||
        !henka_scene_is_entity_valid(authoring->scene, instance_entity) ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            instance_entity,
            &instance_document_id,
            &instance_object) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = sandbox3d_game_authoring_find_prefab_instance(
        authoring,
        authoring->document,
        &instance_object,
        &instance,
        &resolved_entity);
    if (result != HENKA_SUCCESS || instance == NULL ||
        resolved_entity != instance_entity ||
        instance_object.source.prefab_instance_root_id ==
            HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    root_document_id = instance_object.source.prefab_instance_root_id;

    for (index = 0U; index < authoring->project_prefab_count; ++index)
    {
        if (authoring->project_prefab_instances[index] == instance)
        {
            prefab_index = index;
            break;
        }
    }
    if (prefab_index == SIZE_MAX ||
        !authoring->project_prefab_manager_owned[prefab_index])
    {
        /* Durable Game Authoring unpack is intentionally limited to the
         * manager-owned asset-backed Prefab path. */
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    entity_count = henka_prefab_instance_get_entity_count(instance);
    if(entity_count==0U)return HENKA_ERROR_INVALID_ARGUMENT;
    entities=henka_calloc(entity_count,sizeof(*entities));document_ids=henka_calloc(entity_count,sizeof(*document_ids));
    unpacked_objects = henka_calloc(entity_count, sizeof(*unpacked_objects));
    if(!entities||!document_ids||!unpacked_objects)
    {result=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}

    result = henka_scene_document_create(&candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_copy(candidate, authoring->document);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_create(
            candidate,
            authoring->scene,
            &candidate_bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_set_project_assets(
            candidate_bridge, authoring->project_assets, authoring->project_root);
    }
    for (binding_index = 0U;
         binding_index < authoring->binding_count && result == HENKA_SUCCESS;
         ++binding_index)
    {
        result = sandbox3d_scene_document_bridge_bind(
            candidate_bridge,
            authoring->bindings[binding_index].document_id,
            authoring->bindings[binding_index].entity);
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    for (index = 0U; index < entity_count; ++index)
    {
        henka_scene_document_object current_object = {0};
        henka_transform local_transform = henka_transform_identity();

        result = henka_prefab_instance_get_entity_at(
            instance, index, &entities[index]);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_game_authoring_get_object_for_entity(
                authoring,
                entities[index],
                &document_ids[index],
                &current_object);
        }
        if (result != HENKA_SUCCESS ||
            current_object.source.kind != HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
            current_object.source.asset_kind !=
                HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
            current_object.source.prefab_instance_root_id != root_document_id)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (document_ids[index] == root_document_id)
        {
            if (root_index != SIZE_MAX)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            root_index = index;
        }

        result = sandbox3d_scene_document_bridge_sync_object(
            candidate_bridge,
            document_ids[index]);
        if (result == HENKA_SUCCESS)
        {
            result = henka_scene_document_get_object(
                candidate,
                document_ids[index],
                &unpacked_objects[index]);
        }
        if (result == HENKA_SUCCESS)
        {
            result = henka_scene_get_entity_local_transform(
                authoring->scene,
                entities[index],
                &local_transform);
        }
        if (result == HENKA_SUCCESS)
        {
            unpacked_objects[index].transform = local_transform;
            result = sandbox3d_game_authoring_prepare_unpacked_source(
                authoring,
                entities[index],
                &unpacked_objects[index]);
        }
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (root_index == SIZE_MAX)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    sandbox3d_scene_document_bridge_destroy(candidate_bridge);
    candidate_bridge = NULL;

    /* Convert descendants first so every intermediate candidate remains a
     * valid document: the Prefab root remains available until the last write. */
    for (index = 0U; index < entity_count; ++index)
    {
        if (index == root_index)
        {
            continue;
        }
        result = henka_scene_document_set_object(
            candidate, &unpacked_objects[index]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    result = henka_scene_document_set_object(
        candidate, &unpacked_objects[root_index]);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    result = henka_scene_document_swap_contents(authoring->document, candidate);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    result = henka_prefab_instance_detach(
        &authoring->project_prefab_instances[prefab_index]);
    if (result != HENKA_SUCCESS)
    {
        /* Swap is allocation-free; candidate owns the old document after the
         * first swap, so restore it if the guaranteed mapping release fails. */
        if (henka_scene_document_swap_contents(
                authoring->document, candidate) != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_UNKNOWN;
        }
        goto cleanup;
    }

    if (prefab_index + 1U < authoring->project_prefab_count)
    {
        memmove(
            &authoring->project_prefabs[prefab_index],
            &authoring->project_prefabs[prefab_index + 1U],
            (authoring->project_prefab_count - prefab_index - 1U) *
                sizeof(authoring->project_prefabs[0]));
        memmove(
            &authoring->project_prefab_instances[prefab_index],
            &authoring->project_prefab_instances[prefab_index + 1U],
            (authoring->project_prefab_count - prefab_index - 1U) *
                sizeof(authoring->project_prefab_instances[0]));
        memmove(
            &authoring->project_prefab_manager_owned[prefab_index],
            &authoring->project_prefab_manager_owned[prefab_index + 1U],
            (authoring->project_prefab_count - prefab_index - 1U) *
                sizeof(authoring->project_prefab_manager_owned[0]));
    }
    --authoring->project_prefab_count;
    authoring->project_prefabs[authoring->project_prefab_count] = NULL;
    authoring->project_prefab_instances[authoring->project_prefab_count] = NULL;
    authoring->project_prefab_manager_owned[
        authoring->project_prefab_count] = false;

    sandbox3d_game_authoring_clear_history(authoring);
    henka_scene_document_destroy(candidate);
    henka_free(unpacked_objects);henka_free(entities);henka_free(document_ids);
    return HENKA_SUCCESS;

cleanup:
    sandbox3d_scene_document_bridge_destroy(candidate_bridge);
    henka_scene_document_destroy(candidate);
    henka_free(unpacked_objects);henka_free(entities);henka_free(document_ids);
    return result;
}
henka_result sandbox3d_game_authoring_unregister_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity)
{
    henka_scene_document_id document_id;
    size_t document_index;
    size_t child_detach_count = 0U;
    size_t index;
    if (authoring == NULL || sandbox3d_game_authoring_is_play_locked(authoring) ||
        (index = sandbox3d_game_authoring_find_binding(authoring, entity)) == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Scene destruction promotes direct children to roots.  Keep the authored
     * hierarchy in the same state before retiring the parent's binding, so a
     * later save or validation cannot retain a parent document ID that no
     * longer exists.  Preflight the live detach mutations before publishing
     * any document change. */
    document_id = authoring->bindings[index].document_id;
    if (sandbox3d_assembly_projection_member(&authoring->assembly,document_id)) return HENKA_ERROR_INVALID_STATE;
    if(sandbox3d_game_authoring_dialogue_protects_object(authoring,document_id))
        return HENKA_ERROR_INVALID_STATE;
    for (document_index = 0U;
         document_index < henka_scene_document_get_object_count(authoring->document);
         ++document_index)
    {
        henka_scene_document_object child_object;
        henka_entity child_entity = HENKA_INVALID_ENTITY;
        henka_entity child_parent = HENKA_INVALID_ENTITY;

        if (henka_scene_document_get_object_at(
                authoring->document, document_index, &child_object) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (child_object.parent_id != document_id)
        {
            continue;
        }
        if(child_object.interaction.proxy_parent_id==document_id)
            return HENKA_ERROR_INVALID_STATE;
        if (sandbox3d_game_authoring_get_entity_for_document_id(
                authoring, child_object.id, &child_entity) != HENKA_SUCCESS ||
            henka_scene_get_entity_parent(
                authoring->scene, child_entity, &child_parent) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (child_parent != HENKA_INVALID_ENTITY)
        {
            ++child_detach_count;
        }
    }
    if (child_detach_count > 0U &&
        !henka_scene_has_render_revision_capacity(
            authoring->scene, (uint64_t)child_detach_count))
    {
        return HENKA_ERROR_LIMIT;
    }
    for (document_index = 0U;
         document_index < henka_scene_document_get_object_count(authoring->document);
         ++document_index)
    {
        henka_scene_document_object child_object;
        henka_entity child_entity = HENKA_INVALID_ENTITY;
        henka_entity child_parent = HENKA_INVALID_ENTITY;

        if (henka_scene_document_get_object_at(
                authoring->document, document_index, &child_object) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (child_object.parent_id != document_id)
        {
            continue;
        }
        if (
            sandbox3d_game_authoring_get_entity_for_document_id(
                authoring, child_object.id, &child_entity) != HENKA_SUCCESS ||
            henka_scene_get_entity_parent(
                authoring->scene, child_entity, &child_parent) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (child_parent != HENKA_INVALID_ENTITY &&
            henka_scene_set_entity_parent(
                authoring->scene,
                child_entity,
                HENKA_INVALID_ENTITY,
                HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_UNKNOWN;
        }
        child_object.parent_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
        if (henka_scene_document_set_object(authoring->document, &child_object) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_UNKNOWN;
        }
    }
    if (sandbox3d_scene_document_bridge_unbind(
            authoring->bridge,
            document_id) != HENKA_SUCCESS ||
        henka_scene_document_remove_object(
            authoring->document,
            document_id) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (index + 1U < authoring->binding_count)
    {
        memmove(
            &authoring->bindings[index],
            &authoring->bindings[index + 1U],
            (authoring->binding_count - index - 1U) * sizeof(authoring->bindings[0]));
    }
    --authoring->binding_count;
    authoring->bindings[authoring->binding_count] =
        (sandbox3d_game_authoring_binding){
            HENKA_INVALID_SCENE_DOCUMENT_ID,
            HENKA_INVALID_ENTITY};
    sandbox3d_game_authoring_clear_history(authoring);
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_get_object_for_entity(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_id* out_document_id,
    henka_scene_document_object* out_object)
{
    size_t index;
    if (out_document_id != NULL)
    {
        *out_document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    }
    if (authoring == NULL || out_document_id == NULL || out_object == NULL ||
        (index = sandbox3d_game_authoring_find_binding(authoring, entity)) == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_scene_document_get_object(
            authoring->document,
            authoring->bindings[index].document_id,
            out_object) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_document_id = authoring->bindings[index].document_id;
    return HENKA_SUCCESS;
}

static bool sandbox3d_game_authoring_obj_mesh_matches(
    const sandbox3d_game_authoring* authoring, const henka_scene_document_object* object,
    const henka_mesh* mesh, const char** out_relative_path)
{
    henka_asset_metadata live = {0};
    henka_asset_metadata expected = {0};
    if (!authoring || !authoring->project_assets || !mesh ||
        !sandbox3d_project_native_geometry_import_source_supported(object) ||
        henka_assets_get_mesh_metadata(authoring->project_assets,mesh,&live)!=HENKA_SUCCESS ||
        !live.loaded || live.fallback || !live.source_path) return false;
    if (strcmp(object->source.path,live.source_path)!=0 &&
        (henka_assets_get_mesh_metadata_for_path(authoring->project_assets,object->source.path,
             &expected)!=HENKA_SUCCESS || expected.source_path!=live.source_path))
        return false;
    if (out_relative_path) *out_relative_path=live.source_path;
    return true;
}

henka_result sandbox3d_game_authoring_get_editable_obj_source(
    const sandbox3d_game_authoring* authoring, henka_entity entity,
    const char** out_relative_path)
{
    henka_scene_document_id id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_object object;
    henka_mesh* mesh = NULL;
    uint32_t flags = 0U;
    if (out_relative_path) *out_relative_path = NULL;
    if (!authoring || !authoring->project_engine || !authoring->project_assets ||
        !henka_scene_is_entity_valid(authoring->scene, entity) ||
        sandbox3d_game_authoring_get_object_for_entity(authoring, entity, &id, &object) != HENKA_SUCCESS ||
        !sandbox3d_project_native_geometry_import_source_supported(&object) ||
        henka_scene_get_entity_flags(authoring->scene, entity, &flags) != HENKA_SUCCESS ||
        (flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U ||
        henka_scene_get_entity_mesh(authoring->scene, entity, &mesh) != HENKA_SUCCESS ||
        !sandbox3d_game_authoring_obj_mesh_matches(authoring,&object,mesh,out_relative_path))
        return HENKA_ERROR_INVALID_STATE;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_resolve_editable_obj_source(
    const sandbox3d_game_authoring* authoring, henka_entity entity,
    char** out_path)
{
    const char* relative_path = NULL;
    if (!out_path) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_path = NULL;
    const henka_result result = sandbox3d_game_authoring_get_editable_obj_source(
        authoring, entity, &relative_path);
    if (result != HENKA_SUCCESS) return result;
    return henka_path_resolve_confined_file(
        henka_engine_get_asset_base_path(authoring->project_engine),relative_path,false,out_path);
}

henka_result sandbox3d_game_authoring_get_object_at(
    const sandbox3d_game_authoring* authoring,size_t index,
    henka_entity* out_entity,henka_scene_document_object* out_object)
{
    henka_scene_document_object object;
    henka_entity entity=HENKA_INVALID_ENTITY;
    uint32_t flags=0U;
    if (out_entity) *out_entity=HENKA_INVALID_ENTITY;
    if (!authoring || !authoring->document || !out_entity || !out_object)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_scene_document_get_object_at(authoring->document,index,&object);
    if (r==HENKA_SUCCESS) r=sandbox3d_game_authoring_get_entity_for_document_id(authoring,object.id,&entity);
    if (r==HENKA_SUCCESS) r=henka_scene_get_entity_flags(authoring->scene,entity,&flags);
    if (r==HENKA_SUCCESS && (flags&HENKA_SCENE_ENTITY_FLAG_HELPER)!=0U)
        r=HENKA_ERROR_INVALID_STATE;
    if (r==HENKA_SUCCESS)
    {
        *out_entity=entity;
        *out_object=object;
    }
    return r;
}

size_t sandbox3d_game_authoring_get_object_count(
    const sandbox3d_game_authoring* authoring)
{
    return authoring == NULL || authoring->document == NULL
        ? 0U
        : henka_scene_document_get_object_count(authoring->document);
}

bool sandbox3d_game_authoring_has_authored_camera(const sandbox3d_game_authoring* authoring)
{
    return authoring && authoring->document && henka_scene_document_has_camera(authoring->document);
}

henka_result sandbox3d_game_authoring_set_editor_camera_aspect_fallback(
    sandbox3d_game_authoring* authoring, float full_frame_aspect)
{
    if (authoring == NULL || !isfinite(full_frame_aspect) || full_frame_aspect <= 0.0f ||
        sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    authoring->editor_camera_aspect_fallback = full_frame_aspect;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_get_scene_name(
    const sandbox3d_game_authoring* authoring,
    char* out_name,
    size_t out_capacity)
{
    if (authoring == NULL || authoring->document == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_scene_document_get_name(
        authoring->document,
        out_name,
        out_capacity);
}

henka_result sandbox3d_game_authoring_set_scene_name(
    sandbox3d_game_authoring* authoring,
    const char* name)
{
    char before[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    char after[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    henka_result result;

    if (authoring == NULL || authoring->document == NULL || name == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_scene_document_get_name(
        authoring->document, before, sizeof(before));
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_scene_document_set_name(authoring->document, name);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_scene_document_get_name(
        authoring->document, after, sizeof(after));
    if (result != HENKA_SUCCESS)
    {
        const henka_result rollback_result = henka_scene_document_set_name(
            authoring->document, before);
        return rollback_result == HENKA_SUCCESS
            ? result
            : HENKA_ERROR_UNKNOWN;
    }
    sandbox3d_game_authoring_append_scene_name_history(
        authoring, before, after);
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_get_entity_for_document_id(
    const sandbox3d_game_authoring* authoring,
    henka_scene_document_id document_id,
    henka_entity* out_entity)
{
    if (out_entity != NULL)
    {
        *out_entity = HENKA_INVALID_ENTITY;
    }
    if (authoring == NULL || authoring->bridge == NULL ||
        document_id == HENKA_INVALID_SCENE_DOCUMENT_ID || out_entity == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_scene_document_bridge_get_entity(
        authoring->bridge,
        document_id,
        out_entity);
}


henka_result sandbox3d_game_authoring_get_play_entity_for_document_id(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id id,henka_entity* out)
{
    if(out)*out=HENKA_INVALID_ENTITY;
    if(!authoring||!authoring->play_bridge||!authoring->play_scene||!id||!out||
        sandbox3d_game_authoring_get_play_state(authoring)!=SANDBOX3D_PLAY_SESSION_RUNNING)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=sandbox3d_scene_document_bridge_get_entity(authoring->play_bridge,id,out);
    if(result==HENKA_SUCCESS&&!henka_scene_is_entity_valid(authoring->play_scene,*out))
    {*out=HENKA_INVALID_ENTITY;result=HENKA_ERROR_INVALID_STATE;}
    return result;
}

henka_result sandbox3d_game_authoring_resolve_visual_rig(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id root,bool require_play,henka_entity* out)
{
    if(!authoring || !root || !out)return HENKA_ERROR_INVALID_ARGUMENT;
    *out=HENKA_INVALID_ENTITY;
    const sandbox3d_scene_document_bridge* bridge=require_play?authoring->play_bridge:authoring->bridge;
    if(!bridge || (require_play && sandbox3d_game_authoring_get_play_state(authoring)!=SANDBOX3D_PLAY_SESSION_RUNNING))
        return HENKA_ERROR_INVALID_STATE;
    const henka_scene_document* document=sandbox3d_scene_document_bridge_get_document(bridge);
    const henka_scene* scene=sandbox3d_scene_document_bridge_get_scene(bridge);
    henka_scene_document_object root_object={0};
    henka_result result=henka_scene_document_get_object(document,root,&root_object);
    if(result!=HENKA_SUCCESS || root_object.parent_id)return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t count=henka_scene_document_get_object_count(document);
    size_t members=0U,edges=0U;
    henka_entity root_entity=HENKA_INVALID_ENTITY;
    bool geometry=false;
    for(size_t i=0U;result==HENKA_SUCCESS && i<count;++i)
    {
        henka_scene_document_object object={0};
        result=henka_scene_document_get_object_at(document,i,&object);
        if(result!=HENKA_SUCCESS)break;
        henka_scene_document_id ancestor=object.id;
        for(size_t step=0U;result==HENKA_SUCCESS && ancestor && ancestor!=root;++step)
        {
            if(step>=count){result=HENKA_ERROR_INVALID_STATE;break;}
            henka_scene_document_object parent={0};
            result=henka_scene_document_get_object(document,ancestor,&parent);
            ancestor=parent.parent_id;
        }
        if(result!=HENKA_SUCCESS)break;
        if(ancestor!=root)continue;
        if(object.physics.enabled || object.character_controller.enabled || object.player2d.enabled ||
            object.behavior_count || object.sprite2d.enabled || object.tilemap2d.enabled || object.particle2d_enabled)
            return HENKA_ERROR_INVALID_ARGUMENT;
        henka_entity entity=HENKA_INVALID_ENTITY,parent=HENKA_INVALID_ENTITY,expected_parent=HENKA_INVALID_ENTITY;
        result=sandbox3d_scene_document_bridge_get_entity(bridge,object.id,&entity);
        if(result==HENKA_SUCCESS && object.parent_id)
            result=sandbox3d_scene_document_bridge_get_entity(bridge,object.parent_id,&expected_parent);
        if(result==HENKA_SUCCESS)result=henka_scene_get_entity_parent(scene,entity,&parent);
        if(result!=HENKA_SUCCESS || parent!=expected_parent)return HENKA_ERROR_INVALID_STATE;
        if(require_play)
            for(size_t j=0U;j<authoring->native_play_count;++j)
                if(authoring->native_play[j].entity==entity)return HENKA_ERROR_INVALID_STATE;
        size_t children=0U;
        result=henka_scene_get_entity_child_count(scene,entity,&children);
        if(result!=HENKA_SUCCESS || children>SIZE_MAX-edges)return HENKA_ERROR_INVALID_STATE;
        edges+=children;++members;
        if(object.id==root)root_entity=entity;
        else if(henka_scene_is_entity_visible(scene,entity) && henka_scene_is_entity_renderer_enabled(scene,entity))
        {
            henka_mesh* mesh=NULL;
            if(henka_scene_get_entity_mesh(scene,entity,&mesh)==HENKA_SUCCESS && mesh)geometry=true;
        }
    }
    if(result!=HENKA_SUCCESS)return result;
    if(!members || edges!=members-1U || !geometry || root_entity==HENKA_INVALID_ENTITY)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out=root_entity;return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_resolve_visual_rig_joint(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id root,
    henka_scene_document_id joint,bool require_play,henka_entity* out)
{
    if(!out)return HENKA_ERROR_INVALID_ARGUMENT;
    *out=HENKA_INVALID_ENTITY;
    if(!authoring || !root || !joint || root==joint)return HENKA_ERROR_INVALID_ARGUMENT;
    const sandbox3d_scene_document_bridge* bridge=require_play?authoring->play_bridge:authoring->bridge;
    if(!bridge || (require_play && sandbox3d_game_authoring_get_play_state(authoring)!=SANDBOX3D_PLAY_SESSION_RUNNING))
        return HENKA_ERROR_INVALID_STATE;
    const henka_scene_document* document=sandbox3d_scene_document_bridge_get_document(bridge);
    const henka_scene* scene=sandbox3d_scene_document_bridge_get_scene(bridge);
    henka_scene_document_object object={0};
    henka_result result=henka_scene_document_get_object(document,joint,&object);
    if(result!=HENKA_SUCCESS || object.parent_id!=root || object.interaction.enabled ||
        object.physics.enabled || object.character_controller.enabled || object.player2d.enabled ||
        object.behavior_count || object.sprite2d.enabled || object.tilemap2d.enabled || object.particle2d_enabled)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_entity root_entity=HENKA_INVALID_ENTITY,entity=HENKA_INVALID_ENTITY,parent=HENKA_INVALID_ENTITY;
    result=sandbox3d_scene_document_bridge_get_entity(bridge,root,&root_entity);
    if(result==HENKA_SUCCESS)result=sandbox3d_scene_document_bridge_get_entity(bridge,joint,&entity);
    if(result==HENKA_SUCCESS)result=henka_scene_get_entity_parent(scene,entity,&parent);
    if(result!=HENKA_SUCCESS || parent!=root_entity)return HENKA_ERROR_INVALID_STATE;
    henka_interaction_desc interaction={0};
    result=henka_scene_get_entity_interaction(scene,entity,&interaction);
    if(result!=HENKA_SUCCESS || interaction.enabled)return HENKA_ERROR_INVALID_STATE;
    *out=entity;return HENKA_SUCCESS;
}

static bool sandbox3d_game_authoring_world_pose_equal(
    henka_transform left, henka_transform right)
{
    return left.position.x == right.position.x &&
        left.position.y == right.position.y &&
        left.position.z == right.position.z &&
        left.rotation.x == right.rotation.x &&
        left.rotation.y == right.rotation.y &&
        left.rotation.z == right.rotation.z &&
        left.rotation.w == right.rotation.w &&
        left.scale.x == right.scale.x &&
        left.scale.y == right.scale.y &&
        left.scale.z == right.scale.z;
}

henka_result sandbox3d_game_authoring_update_object_for_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    const henka_scene_document_object* object)
{
    henka_scene_document_object previous;
    henka_scene_document_object committed;
    henka_scene* candidate_scene = NULL;
    henka_scene_document* candidate_document = NULL;
    sandbox3d_scene_document_bridge* candidate_bridge = NULL;
    henka_scene_document_id document_id;
    size_t binding_index;
    size_t binding_count;
    henka_scene_document_id binding_document_id;
    henka_entity binding_entity;
    bool descendant_pose_changed = false;
    henka_result result;
    if (authoring == NULL || object == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &document_id, &previous) != HENKA_SUCCESS ||
        object->id != document_id ||
        henka_scene_get_entity_world_transform(
            authoring->scene, entity, &previous.transform) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    const bool assembly_root=sandbox3d_assembly_projection_root(&authoring->assembly,document_id)!=NULL;
    if (sandbox3d_assembly_projection_child(&authoring->assembly,document_id) ||
        (!assembly_root && sandbox3d_assembly_projection_member(&authoring->assembly,object->parent_id)) ||
        (assembly_root && authoring->permitted_assembly_translation!=document_id && !authoring->history_replaying))
        return HENKA_ERROR_INVALID_STATE;
    if(!object->interaction.enabled && sandbox3d_game_authoring_dialogue_protects_object(authoring,document_id))
        return HENKA_ERROR_INVALID_STATE;

    /* Scene Document poses are world-space. A parent transform can move
     * descendants even though only one authored record was requested. First
     * prepare the exact resulting live scene without publishing anything. */
    result = henka_scene_clone(authoring->scene, &candidate_scene);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_scene_document_bridge_create(
            authoring->document, candidate_scene, &candidate_bridge);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_scene_document_bridge_set_project_assets(
            candidate_bridge, authoring->project_assets, authoring->project_root);
    if (result==HENKA_SUCCESS) result=sandbox3d_scene_document_bridge_set_assembly_projection(
        candidate_bridge,&authoring->assembly);
    binding_count = sandbox3d_scene_document_bridge_get_binding_count(authoring->bridge);
    for (binding_index = 0U; binding_index < binding_count && result == HENKA_SUCCESS;
         ++binding_index)
    {
        result = sandbox3d_scene_document_bridge_get_binding_at(
            authoring->bridge, binding_index, &binding_document_id, &binding_entity);
        if (result == HENKA_SUCCESS)
            result = sandbox3d_scene_document_bridge_bind(
                candidate_bridge, binding_document_id, binding_entity);
    }
    if (result == HENKA_SUCCESS)
        result = sandbox3d_scene_document_bridge_apply_object_candidate(
            candidate_bridge, document_id, object);
    if (result == HENKA_SUCCESS)
        result = sandbox3d_scene_document_bridge_apply_hierarchy_candidate(
            candidate_bridge, document_id, object);
    sandbox3d_scene_document_bridge_destroy(candidate_bridge);

    committed = *object;
    if (result == HENKA_SUCCESS)
        result = henka_scene_get_entity_world_transform(candidate_scene, entity, &committed.transform);
    for (binding_index = 0U; binding_index < binding_count && result == HENKA_SUCCESS &&
         !descendant_pose_changed; ++binding_index)
    {
        henka_transform old_world={0};
        henka_transform new_world={0};
        result = sandbox3d_scene_document_bridge_get_binding_at(
            authoring->bridge, binding_index, &binding_document_id, &binding_entity);
        if (result != HENKA_SUCCESS)
            break;
        if (binding_document_id == document_id)
            continue;
        result = henka_scene_get_entity_world_transform(authoring->scene, binding_entity, &old_world);
        if (result == HENKA_SUCCESS)
            result = henka_scene_get_entity_world_transform(candidate_scene, binding_entity, &new_world);
        if (result == HENKA_SUCCESS)
            descendant_pose_changed = !sandbox3d_game_authoring_world_pose_equal(old_world, new_world);
    }

    /* The ordinary leaf or metadata-only path requires only the existing
     * allocation-free single-record setter. Copy the document only if another
     * bound entity's world pose actually changed. The staged multi-record
     * transaction retains every unrelated authored record and source field. */
    if (result == HENKA_SUCCESS && descendant_pose_changed)
    {
        result = henka_scene_document_create(&candidate_document);
        if (result == HENKA_SUCCESS)
            result = henka_scene_document_copy(candidate_document, authoring->document);
        if (result == HENKA_SUCCESS)
            result = henka_scene_document_set_object(candidate_document, &committed);
        for (binding_index = 0U; binding_index < binding_count && result == HENKA_SUCCESS;
             ++binding_index)
        {
            henka_transform old_world={0};
            henka_transform new_world={0};
            henka_scene_document_object record={0};
            result = sandbox3d_scene_document_bridge_get_binding_at(
                authoring->bridge, binding_index, &binding_document_id, &binding_entity);
            if (result != HENKA_SUCCESS)
                break;
            if (binding_document_id == document_id)
                continue;
            result = henka_scene_get_entity_world_transform(authoring->scene, binding_entity, &old_world);
            if (result == HENKA_SUCCESS)
                result = henka_scene_get_entity_world_transform(candidate_scene, binding_entity, &new_world);
            if (result != HENKA_SUCCESS)
                break;
            if (sandbox3d_game_authoring_world_pose_equal(old_world, new_world))
                continue;
            result = henka_scene_document_get_object(candidate_document, binding_document_id, &record);
            if (result == HENKA_SUCCESS)
            {
                record.transform = new_world;
                result = henka_scene_document_set_object(candidate_document, &record);
            }
        }
        if (result == HENKA_SUCCESS)
            result = henka_scene_document_validate(candidate_document);
    }

    if (result==HENKA_SUCCESS && assembly_root)
    {
        if (!candidate_document && !sandbox3d_game_authoring_world_pose_equal(previous.transform,committed.transform))
            result=HENKA_ERROR_INVALID_STATE;
        if (result==HENKA_SUCCESS)
            result=sandbox3d_assembly_projection_reverify(&authoring->assembly,
                candidate_document?candidate_document:authoring->document,authoring->project_root);
    }
    /* The prepared scene preserves slot generations and borrowed render
     * resources. The replacement keeps the live container address and
     * external physics/audio links. If document publication rejects, swapping
     * back restores the scene without invoking fallible presentation setters. */
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_replace_contents(authoring->scene, candidate_scene);
        if (result == HENKA_SUCCESS)
        {
            if (candidate_document != NULL)
                result = henka_scene_document_swap_contents(authoring->document, candidate_document);
            else
                result = henka_scene_document_set_object(authoring->document, &committed);
            if (result != HENKA_SUCCESS &&
                henka_scene_replace_contents(authoring->scene, candidate_scene) != HENKA_SUCCESS)
                result = HENKA_ERROR_UNKNOWN;
        }
    }
    henka_scene_document_destroy(candidate_document);
    henka_scene_destroy(candidate_scene);
    if (result == HENKA_SUCCESS && !authoring->history_replaying)
    {
        /* Use the canonical normalized record rather than the caller's copy. */
        result = henka_scene_document_get_object(authoring->document, document_id, &committed);
        if (result == HENKA_SUCCESS)
            sandbox3d_game_authoring_append_history(authoring, entity, &previous, &committed);
    }
    return result;
}

henka_result sandbox3d_game_authoring_translate_assembly_root(
    sandbox3d_game_authoring* authoring,henka_scene_document_id id,henka_vec3 position)
{
    if (!authoring || !sandbox3d_assembly_projection_root(&authoring->assembly,id) ||
        authoring->permitted_assembly_translation || !isfinite(position.x) ||
        !isfinite(position.y) || !isfinite(position.z)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_entity entity=HENKA_INVALID_ENTITY;
    henka_scene_document_object object={0};
    henka_result r=sandbox3d_game_authoring_get_entity_for_document_id(authoring,id,&entity);
    if (r==HENKA_SUCCESS) r=henka_scene_document_get_object(authoring->document,id,&object);
    if (r!=HENKA_SUCCESS) return r;
    object.transform.position=position;
    authoring->permitted_assembly_translation=id;
    r=sandbox3d_game_authoring_update_object_for_entity(authoring,entity,&object);
    authoring->permitted_assembly_translation=HENKA_INVALID_SCENE_DOCUMENT_ID;
    return r;
}

bool sandbox3d_game_authoring_has_active_assemblies(const sandbox3d_game_authoring* a)
{return a && a->assembly.count!=0U;}

bool sandbox3d_game_authoring_is_assembly_root(const sandbox3d_game_authoring* a,henka_scene_document_id id)
{return a && sandbox3d_assembly_projection_root(&a->assembly,id)!=NULL;}
bool sandbox3d_game_authoring_is_assembly_source(const sandbox3d_game_authoring* a,henka_scene_document_id id)
{return a && sandbox3d_assembly_projection_child(&a->assembly,id);}

const henka_authoring_mesh* sandbox3d_game_authoring_get_assembly_root_mesh(
    const sandbox3d_game_authoring* a,henka_scene_document_id id)
{
    const sandbox3d_assembly_projection_entry* e=a?sandbox3d_assembly_projection_root(&a->assembly,id):NULL;
    return e?e->verified_mesh:NULL;
}
henka_result sandbox3d_game_authoring_create_editor_assembly_body(
    const sandbox3d_game_authoring* a,henka_scene_document_id id,
    henka_physics_world* world,henka_physics_body_id* out_body)
{
    if (!a || !out_body || !sandbox3d_game_authoring_is_assembly_root(a,id))
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_body=HENKA_INVALID_PHYSICS_BODY_ID;
    henka_scene_document_object object;
    henka_result r=henka_scene_document_get_object(a->document,id,&object);
    if(r!=HENKA_SUCCESS || !object.physics.enabled) return r;
    return sandbox3d_scene_document_bridge_create_native_mesh_body(a->bridge,id,world,out_body);
}

static henka_result sandbox3d_game_authoring_set_parent_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity child,
    henka_entity parent,
    henka_scene_parenting_mode mode)
{
    henka_scene_document_object candidate_object;
    henka_scene_document_id child_document_id;
    henka_scene_document_object parent_object;
    henka_scene_document_id parent_document_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene* candidate_scene = NULL;
    henka_result result;

    if (authoring == NULL || sandbox3d_game_authoring_is_play_locked(authoring) ||
        child == HENKA_INVALID_ENTITY ||
        (parent != HENKA_INVALID_ENTITY && parent == child) ||
        (mode != HENKA_SCENE_PARENT_KEEP_LOCAL &&
            mode != HENKA_SCENE_PARENT_KEEP_WORLD) ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            child,
            &child_document_id,
            &candidate_object) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (parent != HENKA_INVALID_ENTITY &&
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            parent,
            &parent_document_id,
            &parent_object) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Resolve the requested parenting semantics through the production scene
     * operation before changing the authored document. The clone preserves
     * generation-checked handles and the same bounded transform contract. */
    result = henka_scene_clone(authoring->scene, &candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_scene_set_entity_parent(
        candidate_scene,
        child,
        parent,
        mode);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_get_entity_world_transform(
            candidate_scene,
            child,
            &candidate_object.transform);
    }
    henka_scene_destroy(candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    candidate_object.parent_id = parent == HENKA_INVALID_ENTITY
        ? HENKA_INVALID_SCENE_DOCUMENT_ID
        : parent_document_id;
    return sandbox3d_game_authoring_update_object_for_entity(
        authoring,
        child,
        &candidate_object);
}

henka_result sandbox3d_game_authoring_reparent_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity child,
    henka_entity parent,
    henka_scene_parenting_mode mode)
{
    if (parent == HENKA_INVALID_ENTITY)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_game_authoring_set_parent_entity(
        authoring,
        child,
        parent,
        mode);
}

henka_result sandbox3d_game_authoring_unparent_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity child,
    henka_scene_parenting_mode mode)
{
    return sandbox3d_game_authoring_set_parent_entity(
        authoring,
        child,
        HENKA_INVALID_ENTITY,
        mode);
}

static henka_result sandbox3d_game_authoring_sync_prefab_transform_override(
    const sandbox3d_game_authoring* authoring,
    henka_scene_document* document,
    henka_scene_document_id document_id);

static henka_result sandbox3d_game_authoring_find_prefab_instance(
    const sandbox3d_game_authoring* authoring,
    const henka_scene_document* document,
    const henka_scene_document_object* object,
    henka_prefab_instance** out_instance,
    henka_entity* out_entity);

static bool sandbox3d_game_authoring_is_prefab_document_object(
    const henka_scene_document_object* object)
{
    return object != NULL &&
        object->source.kind == HENKA_SCENE_DOCUMENT_SOURCE_ASSET &&
        object->source.asset_kind == HENKA_SCENE_DOCUMENT_ASSET_PREFAB &&
        object->source.prefab_instance_root_id !=
            HENKA_INVALID_SCENE_DOCUMENT_ID &&
        object->source.prefab_source_id !=
            HENKA_INVALID_SCENE_DOCUMENT_PREFAB_SOURCE_ID &&
        object->source.prefab_source_revision != 0U &&
        object->source.path[0] != '\0';
}

henka_result sandbox3d_game_authoring_update_prefab_asset_from_entity(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* asset_path,
    henka_entity source_entity)
{
    if (authoring && authoring->assembly.count) return HENKA_ERROR_INVALID_STATE;

    henka_scene_document_object source_object;
    henka_scene_document_id source_document_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_prefab* prefab = NULL;
    henka_prefab* candidate_prefab = NULL;
    henka_prefab* reloaded_prefab = NULL;
    henka_prefab_instance** instances=NULL;
    henka_scene_document* candidate_document = NULL;
    sandbox3d_scene_document_bridge* candidate_bridge = NULL;
    size_t instance_count = 0U;
    size_t prefab_index;
    size_t binding_index;
    size_t old_entity_count;
    uint64_t old_revision;
    uint64_t next_revision;
    henka_result result;

    if (authoring == NULL || authoring->scene == NULL ||
        authoring->document == NULL || authoring->bridge == NULL ||
        authoring->project_assets == NULL || project_root == NULL ||
        project_root[0] == '\0' || asset_path == NULL ||
        asset_path[0] == '\0' || source_entity == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        !henka_scene_is_entity_valid(authoring->scene, source_entity) ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            source_entity,
            &source_document_id,
            &source_object) != HENKA_SUCCESS ||
        sandbox3d_game_authoring_is_prefab_document_object(&source_object))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_assets_load_prefab_asset(
        authoring->project_assets,
        asset_path,
        NULL,
        &prefab);
    if (result != HENKA_SUCCESS || prefab == NULL ||
        henka_prefab_get_asset_path(prefab) == NULL ||
        strcmp(henka_prefab_get_asset_path(prefab), asset_path) != 0)
    {
        return result == HENKA_SUCCESS
            ? HENKA_ERROR_INVALID_ARGUMENT
            : result;
    }
    old_entity_count = henka_prefab_get_entity_count(prefab);
    old_revision = henka_prefab_get_revision(prefab);
    if (old_entity_count == 0U || old_revision == UINT64_MAX)
    {
        return HENKA_ERROR_LIMIT;
    }

    result = henka_prefab_load_file(
        authoring->project_assets,
        NULL,
        project_root,
        asset_path,
        &candidate_prefab);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_prefab_refresh_from_scene(
        candidate_prefab,
        authoring->scene,
        source_entity);
    if (result != HENKA_SUCCESS ||
        henka_prefab_get_entity_count(candidate_prefab) != old_entity_count)
    {
        result = result == HENKA_SUCCESS
            ? HENKA_ERROR_INVALID_ARGUMENT
            : result;
        goto cleanup;
    }
    for (prefab_index = 0U;
         prefab_index < old_entity_count;
         ++prefab_index)
    {
        henka_prefab_source_id old_source_id =
            HENKA_INVALID_PREFAB_SOURCE_ID;
        henka_prefab_source_id new_source_id =
            HENKA_INVALID_PREFAB_SOURCE_ID;

        if (henka_prefab_get_source_id_at(
                prefab, prefab_index, &old_source_id) != HENKA_SUCCESS ||
            henka_prefab_get_source_id_at(
                candidate_prefab, prefab_index, &new_source_id) !=
                HENKA_SUCCESS ||
            old_source_id != new_source_id)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    next_revision = henka_prefab_get_revision(candidate_prefab);
    if (next_revision != old_revision + UINT64_C(1))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    if(authoring->project_prefab_count)
    {
        instances=henka_calloc(authoring->project_prefab_count,sizeof(*instances));
        if(!instances){result=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    }
    for (prefab_index = 0U;
         prefab_index < authoring->project_prefab_count;
         ++prefab_index)
    {
        henka_prefab* tracked_prefab =
            authoring->project_prefabs[prefab_index];
        henka_prefab_instance* tracked_instance =
            authoring->project_prefab_instances[prefab_index];

        if (tracked_prefab == prefab && tracked_instance != NULL)
        {
            if(instance_count>=authoring->project_prefab_count)
            {
                result = HENKA_ERROR_LIMIT;
                goto cleanup;
            }
            instances[instance_count++] = tracked_instance;
        }
    }

    /* Prepare every allocation-bearing document/bridge object before the
     * manager authority or live instances are changed. The candidate's
     * existing records are modified without growing the document. */
    result = henka_scene_document_create(&candidate_document);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_copy(
            candidate_document, authoring->document);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_create(
            candidate_document,
            authoring->scene,
            &candidate_bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_set_project_assets(
            candidate_bridge, authoring->project_assets, authoring->project_root);
    }
    for (binding_index = 0U;
         binding_index < authoring->binding_count &&
             result == HENKA_SUCCESS;
         ++binding_index)
    {
        result = sandbox3d_scene_document_bridge_bind(
            candidate_bridge,
            authoring->bindings[binding_index].document_id,
            authoring->bindings[binding_index].entity);
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    result = henka_prefab_save_file(
        candidate_prefab,
        authoring->project_assets,
        project_root,
        asset_path);
    if (result == HENKA_SUCCESS)
    {
        result = henka_assets_reload_prefab_asset(
            authoring->project_assets,
            asset_path,
            NULL,
            &reloaded_prefab);
    }
    if (result != HENKA_SUCCESS || reloaded_prefab != prefab)
    {
        result = result == HENKA_SUCCESS
            ? HENKA_ERROR_INVALID_ARGUMENT
            : result;
        goto cleanup;
    }
    if (instance_count > 0U)
    {
        result = henka_prefab_instance_refresh_batch(
            instances, instance_count);
    }
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    for (prefab_index = 0U;
         prefab_index < instance_count && result == HENKA_SUCCESS;
         ++prefab_index)
    {
        for (binding_index = 0U;
             binding_index < old_entity_count && result == HENKA_SUCCESS;
             ++binding_index)
        {
            henka_prefab_source_id source_id =
                HENKA_INVALID_PREFAB_SOURCE_ID;
            henka_entity entity = HENKA_INVALID_ENTITY;
            henka_scene_document_id document_id =
                HENKA_INVALID_SCENE_DOCUMENT_ID;
            henka_scene_document_object candidate_object;
            henka_scene_document_object live_object;

            result = henka_prefab_get_source_id_at(
                reloaded_prefab, binding_index, &source_id);
            if (result == HENKA_SUCCESS)
            {
                result = henka_prefab_instance_get_entity_for_source_id(
                    instances[prefab_index], source_id, &entity);
            }
            if (result == HENKA_SUCCESS)
            {
                result = sandbox3d_game_authoring_get_object_for_entity(
                    authoring,
                    entity,
                    &document_id,
                    &candidate_object);
            }
            if (result == HENKA_SUCCESS)
            {
                result = sandbox3d_scene_document_bridge_sync_object(
                    candidate_bridge, document_id);
            }
            if (result == HENKA_SUCCESS)
            {
                result = henka_scene_document_get_object(
                    candidate_document, document_id, &candidate_object);
            }
            if (result == HENKA_SUCCESS)
            {
                result = sandbox3d_game_authoring_build_object(
                    authoring, entity, &live_object);
            }
            if (result == HENKA_SUCCESS)
            {
                candidate_object.renderer = live_object.renderer;
                candidate_object.source.prefab_source_revision =
                    next_revision;
                result = henka_scene_document_set_object(
                    candidate_document, &candidate_object);
            }
            if (result == HENKA_SUCCESS)
            {
                result = sandbox3d_game_authoring_sync_prefab_transform_override(
                    authoring, candidate_document, document_id);
            }
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_validate(candidate_document);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_validate(candidate_bridge);
    }
    sandbox3d_scene_document_bridge_destroy(candidate_bridge);
    candidate_bridge = NULL;
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_swap_contents(
            authoring->document,
            candidate_document);
    }
    if (result == HENKA_SUCCESS)
    {
        sandbox3d_game_authoring_clear_history(authoring);
    }

cleanup:
    sandbox3d_scene_document_bridge_destroy(candidate_bridge);
    henka_scene_document_destroy(candidate_document);
    henka_prefab_destroy(candidate_prefab);
    henka_free(instances);
    return result;
}

static henka_result sandbox3d_game_authoring_capture_prefab_edit_candidate(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document** out_candidate,
    henka_scene_document_object* out_before,
    henka_scene_document_object* out_captured)
{
    henka_scene_document* candidate = NULL;
    sandbox3d_scene_document_bridge* candidate_bridge = NULL;
    henka_scene_document_id document_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    size_t binding_index;
    henka_result result;

    if (out_candidate != NULL)
    {
        *out_candidate = NULL;
    }
    if (out_before != NULL)
    {
        *out_before = henka_scene_document_object_default();
    }
    if (out_captured != NULL)
    {
        *out_captured = henka_scene_document_object_default();
    }
    if (authoring == NULL || authoring->scene == NULL ||
        authoring->document == NULL || authoring->bridge == NULL ||
        out_candidate == NULL || out_before == NULL ||
        out_captured == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        entity == HENKA_INVALID_ENTITY ||
        !henka_scene_is_entity_valid(authoring->scene, entity) ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &document_id, out_before) != HENKA_SUCCESS ||
        !sandbox3d_game_authoring_is_prefab_document_object(out_before))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_scene_document_create(&candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_copy(candidate, authoring->document);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_create(
            candidate, authoring->scene, &candidate_bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_set_project_assets(
            candidate_bridge, authoring->project_assets, authoring->project_root);
    }
    for (binding_index = 0U;
         binding_index < authoring->binding_count &&
            result == HENKA_SUCCESS;
         ++binding_index)
    {
        result = sandbox3d_scene_document_bridge_bind(
            candidate_bridge,
            authoring->bindings[binding_index].document_id,
            authoring->bindings[binding_index].entity);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_sync_object(
            candidate_bridge, document_id);
    }
    if (result == HENKA_SUCCESS)
    {
        henka_scene_document_object candidate_object;
        henka_scene_document_object live_object;

        /* The generic bridge does not own manager-aware material identity or
         * override state. Preserve the same canonical renderer merge used by
         * document save while building the transactional edit candidate. */
        result = henka_scene_document_get_object(
            candidate, document_id, &candidate_object);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_game_authoring_build_object(
                authoring, entity, &live_object);
        }
        if (result == HENKA_SUCCESS)
        {
            candidate_object.renderer = live_object.renderer;
            result = henka_scene_document_set_object(
                candidate, &candidate_object);
        }
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_game_authoring_sync_prefab_transform_override(
            authoring, candidate, document_id);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_get_object(
            candidate, document_id, out_captured);
    }

    sandbox3d_scene_document_bridge_destroy(candidate_bridge);
    if (result != HENKA_SUCCESS)
    {
        henka_scene_document_destroy(candidate);
        return result;
    }

    *out_candidate = candidate;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_reconcile_prefab_member_state(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    const henka_scene_document_object* object)
{
    henka_prefab_instance* instance = NULL;
    henka_entity resolved_entity = HENKA_INVALID_ENTITY;
    henka_prefab_source_id source_id;
    henka_material material;
    henka_result result;

    if (authoring == NULL || object == NULL ||
        authoring->document == NULL || authoring->scene == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!sandbox3d_game_authoring_is_prefab_document_object(object))
    {
        return HENKA_SUCCESS;
    }

    result = sandbox3d_game_authoring_find_prefab_instance(
        authoring,
        authoring->document,
        object,
        &instance,
        &resolved_entity);
    if (result != HENKA_SUCCESS || instance == NULL ||
        resolved_entity != entity)
    {
        return result == HENKA_SUCCESS
            ? HENKA_ERROR_INVALID_ARGUMENT
            : result;
    }

    source_id = (henka_prefab_source_id)object->source.prefab_source_id;
    if (object->id == object->source.prefab_instance_root_id)
    {
        if (object->source.prefab_local_transform_override)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    else
    {
        result = object->source.prefab_local_transform_override
            ? henka_prefab_instance_set_local_transform_override(
                instance,
                source_id,
                object->source.prefab_local_transform)
            : henka_prefab_instance_clear_local_transform_override(
                instance,
                source_id);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }

    if (object->renderer.material_path[0] == '\0')
    {
        if (object->renderer.material_override)
        {
            /* The bounded Prefab instance authority intentionally supports
             * manager-owned asset-backed material overrides only. */
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    else if (object->renderer.material_override)
    {
        result = henka_scene_get_entity_material(
            authoring->scene, entity, &material);
        if (result == HENKA_SUCCESS)
        {
            result = henka_prefab_instance_set_material_override(
                instance, source_id, material);
        }
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }
    else
    {
        result = henka_prefab_instance_clear_material_override(
            instance, source_id);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }

    return sandbox3d_game_authoring_sync_prefab_transform_override(
        authoring, authoring->document, object->id);
}

henka_result sandbox3d_game_authoring_apply_prefab_instance_edits(
    sandbox3d_game_authoring* authoring,
    henka_entity instance_entity)
{
    if (authoring && authoring->assembly.count) return HENKA_ERROR_INVALID_STATE;

    henka_scene_document* candidate = NULL;
    henka_scene_document_object before;
    henka_scene_document_object captured;
    henka_scene_document_object applied;
    henka_scene_document_object committed;
    henka_prefab_instance* instance = NULL;
    henka_entity resolved_entity = HENKA_INVALID_ENTITY;
    henka_result result;
    henka_result rollback_result;

    result = sandbox3d_game_authoring_capture_prefab_edit_candidate(
        authoring,
        instance_entity,
        &candidate,
        &before,
        &captured);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = sandbox3d_game_authoring_find_prefab_instance(
        authoring,
        authoring->document,
        &before,
        &instance,
        &resolved_entity);
    if (result != HENKA_SUCCESS || instance == NULL ||
        resolved_entity != instance_entity)
    {
        henka_scene_document_destroy(candidate);
        return result == HENKA_SUCCESS
            ? HENKA_ERROR_INVALID_ARGUMENT
            : result;
    }
    (void)instance;

    if (captured.renderer.material_override &&
        captured.renderer.material_path[0] == '\0')
    {
        henka_scene_document_destroy(candidate);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    applied = before;
    applied.renderer = captured.renderer;
    /* Renderer enablement is ordinary Prefab presentation state, not part of
     * this bounded material override operation. */
    applied.renderer.enabled = before.renderer.enabled;

    if (before.id == before.source.prefab_instance_root_id)
    {
        /* Root transform is instance placement and remains document-owned. */
        applied.transform = captured.transform;
        applied.source.prefab_local_transform_override = false;
        applied.source.prefab_local_transform = henka_transform_identity();
    }
    else
    {
        applied.source.prefab_local_transform_override =
            captured.source.prefab_local_transform_override;
        applied.source.prefab_local_transform =
            captured.source.prefab_local_transform_override
                ? captured.source.prefab_local_transform
                : henka_transform_identity();
    }

    result = henka_scene_document_set_object(candidate, &applied);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_swap_contents(
            authoring->document, candidate);
    }
    if (result != HENKA_SUCCESS)
    {
        henka_scene_document_destroy(candidate);
        return result;
    }

    result = sandbox3d_game_authoring_reconcile_prefab_member_state(
        authoring, instance_entity, &applied);
    if (result != HENKA_SUCCESS)
    {
        rollback_result = henka_scene_document_swap_contents(
            authoring->document, candidate);
        henka_scene_document_destroy(candidate);
        return rollback_result == HENKA_SUCCESS
            ? result
            : HENKA_ERROR_UNKNOWN;
    }

    result = henka_scene_document_get_object(
        authoring->document, applied.id, &committed);
    if (result == HENKA_SUCCESS && !authoring->history_replaying)
    {
        sandbox3d_game_authoring_append_history(
            authoring,
            instance_entity,
            &before,
            &committed);
    }

    henka_scene_document_destroy(candidate);
    return result;
}

henka_result sandbox3d_game_authoring_revert_prefab_instance_edits(
    sandbox3d_game_authoring* authoring,
    henka_entity instance_entity)
{
    if (authoring && authoring->assembly.count) return HENKA_ERROR_INVALID_STATE;

    henka_scene_document* candidate = NULL;
    henka_scene_document_object before;
    henka_scene_document_object captured;
    henka_scene_document_object reverted;
    henka_scene_document_object committed;
    henka_prefab_instance* instance = NULL;
    henka_entity resolved_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id document_id =
        HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_prefab_source_id source_id;
    bool root_member;
    bool had_transform_override = false;
    bool had_material_override = false;
    henka_transform prior_transform = henka_transform_identity();
    henka_material prior_material = henka_material_default();
    henka_result result;
    henka_result rollback_result;

    if (authoring == NULL || authoring->scene == NULL ||
        authoring->document == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        instance_entity == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring,
            instance_entity,
            &document_id,
            &before) != HENKA_SUCCESS ||
        before.id != document_id ||
        !sandbox3d_game_authoring_is_prefab_document_object(&before))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = sandbox3d_game_authoring_find_prefab_instance(
        authoring,
        authoring->document,
        &before,
        &instance,
        &resolved_entity);
    if (result != HENKA_SUCCESS || instance == NULL ||
        resolved_entity != instance_entity)
    {
        return result == HENKA_SUCCESS
            ? HENKA_ERROR_INVALID_ARGUMENT
            : result;
    }

    source_id = (henka_prefab_source_id)before.source.prefab_source_id;
    root_member = before.id == before.source.prefab_instance_root_id;

    if (before.renderer.material_override &&
        before.renderer.material_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!root_member)
    {
        result = henka_prefab_instance_get_local_transform_override(
            instance,
            source_id,
            &had_transform_override,
            &prior_transform);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }

    if (before.renderer.material_path[0] != '\0')
    {
        result = henka_prefab_instance_get_material_override(
            instance,
            source_id,
            &had_material_override,
            &prior_material);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }

    if (!root_member)
    {
        result = henka_prefab_instance_clear_local_transform_override(
            instance, source_id);
    }
    else
    {
        result = HENKA_SUCCESS;
    }

    if (result == HENKA_SUCCESS &&
        before.renderer.material_path[0] != '\0')
    {
        result = henka_prefab_instance_clear_material_override(
            instance, source_id);
    }

    if (result != HENKA_SUCCESS)
    {
        if (!root_member && had_transform_override)
        {
            (void)henka_prefab_instance_set_local_transform_override(
                instance, source_id, prior_transform);
        }
        if (before.renderer.material_path[0] != '\0' &&
            had_material_override)
        {
            (void)henka_prefab_instance_set_material_override(
                instance, source_id, prior_material);
        }
        return result;
    }

    result = sandbox3d_game_authoring_capture_prefab_edit_candidate(
        authoring,
        instance_entity,
        &candidate,
        &reverted,
        &captured);
    if (result != HENKA_SUCCESS)
    {
        goto restore_live;
    }

    /* The live document has not changed yet; the capture helper's "before"
     * should still be exactly the state captured above. */
    if (!sandbox3d_game_authoring_authored_state_equal(&before, &reverted))
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto restore_live;
    }

    reverted = before;
    reverted.renderer = captured.renderer;
    reverted.renderer.enabled = before.renderer.enabled;
    if (!root_member)
    {
        reverted.source.prefab_local_transform_override =
            captured.source.prefab_local_transform_override;
        reverted.source.prefab_local_transform =
            captured.source.prefab_local_transform_override
                ? captured.source.prefab_local_transform
                : henka_transform_identity();
    }

    result = henka_scene_document_set_object(candidate, &reverted);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_swap_contents(
            authoring->document, candidate);
    }
    if (result != HENKA_SUCCESS)
    {
        goto restore_live;
    }

    result = sandbox3d_game_authoring_reconcile_prefab_member_state(
        authoring, instance_entity, &reverted);
    if (result != HENKA_SUCCESS)
    {
        rollback_result = henka_scene_document_swap_contents(
            authoring->document, candidate);
        if (rollback_result != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_UNKNOWN;
        }
        goto restore_live;
    }

    result = henka_scene_document_get_object(
        authoring->document, reverted.id, &committed);
    if (result == HENKA_SUCCESS && !authoring->history_replaying)
    {
        sandbox3d_game_authoring_append_history(
            authoring,
            instance_entity,
            &before,
            &committed);
    }

    henka_scene_document_destroy(candidate);
    return result;

restore_live:
    henka_scene_document_destroy(candidate);
    rollback_result = HENKA_SUCCESS;
    if (!root_member)
    {
        rollback_result = had_transform_override
            ? henka_prefab_instance_set_local_transform_override(
                instance, source_id, prior_transform)
            : henka_prefab_instance_clear_local_transform_override(
                instance, source_id);
    }
    if (rollback_result == HENKA_SUCCESS &&
        before.renderer.material_path[0] != '\0')
    {
        rollback_result = had_material_override
            ? henka_prefab_instance_set_material_override(
                instance, source_id, prior_material)
            : henka_prefab_instance_clear_material_override(
                instance, source_id);
    }
    return rollback_result == HENKA_SUCCESS
        ? result
        : HENKA_ERROR_UNKNOWN;
}
bool sandbox3d_game_authoring_can_undo(
    const sandbox3d_game_authoring* authoring)
{
    return authoring != NULL && authoring->history_applied_count > 0U;
}

bool sandbox3d_game_authoring_can_redo(
    const sandbox3d_game_authoring* authoring)
{
    return authoring != NULL &&
        authoring->history_applied_count < authoring->history_entry_count;
}

henka_result sandbox3d_game_authoring_undo(
    sandbox3d_game_authoring* authoring)
{
    sandbox3d_game_authoring_history_entry* entry;
    henka_result result;
    henka_result rollback_result;
    if (!sandbox3d_game_authoring_can_undo(authoring) ||
        sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    entry = &authoring->history[authoring->history_applied_count - 1U];
    if (entry->kind == SANDBOX3D_GAME_AUTHORING_HISTORY_SCENE_NAME)
    {
        result = henka_scene_document_set_name(
            authoring->document, entry->scene_name_before);
        if (result == HENKA_SUCCESS)
        {
            --authoring->history_applied_count;
        }
        return result;
    }
    if (entry->kind != SANDBOX3D_GAME_AUTHORING_HISTORY_OBJECT)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    authoring->history_replaying = true;
    result = sandbox3d_game_authoring_update_object_for_entity(
        authoring, entry->entity, &entry->before);
    const bool object_published = result == HENKA_SUCCESS;
    if (object_published)
    {
        result = sandbox3d_game_authoring_reconcile_prefab_member_state(
            authoring, entry->entity, &entry->before);
    }
    /* The initial object transaction is atomic. Compensate only a later
     * prefab reconciliation failure, not an unpublished allocation failure. */
    if (object_published && result != HENKA_SUCCESS)
    {
        rollback_result = sandbox3d_game_authoring_update_object_for_entity(
            authoring, entry->entity, &entry->after);
        if (rollback_result == HENKA_SUCCESS)
        {
            rollback_result =
                sandbox3d_game_authoring_reconcile_prefab_member_state(
                    authoring, entry->entity, &entry->after);
        }
        if (rollback_result != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_UNKNOWN;
        }
    }
    authoring->history_replaying = false;
    if (result == HENKA_SUCCESS)
    {
        --authoring->history_applied_count;
    }
    return result;
}

henka_result sandbox3d_game_authoring_redo(
    sandbox3d_game_authoring* authoring)
{
    sandbox3d_game_authoring_history_entry* entry;
    henka_result result;
    henka_result rollback_result;
    if (!sandbox3d_game_authoring_can_redo(authoring) ||
        sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    entry = &authoring->history[authoring->history_applied_count];
    if (entry->kind == SANDBOX3D_GAME_AUTHORING_HISTORY_SCENE_NAME)
    {
        result = henka_scene_document_set_name(
            authoring->document, entry->scene_name_after);
        if (result == HENKA_SUCCESS)
        {
            ++authoring->history_applied_count;
        }
        return result;
    }
    if (entry->kind != SANDBOX3D_GAME_AUTHORING_HISTORY_OBJECT)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    authoring->history_replaying = true;
    result = sandbox3d_game_authoring_update_object_for_entity(
        authoring, entry->entity, &entry->after);
    const bool object_published = result == HENKA_SUCCESS;
    if (object_published)
    {
        result = sandbox3d_game_authoring_reconcile_prefab_member_state(
            authoring, entry->entity, &entry->after);
    }
    /* The initial object transaction is atomic. Compensate only a later
     * prefab reconciliation failure, not an unpublished allocation failure. */
    if (object_published && result != HENKA_SUCCESS)
    {
        rollback_result = sandbox3d_game_authoring_update_object_for_entity(
            authoring, entry->entity, &entry->before);
        if (rollback_result == HENKA_SUCCESS)
        {
            rollback_result =
                sandbox3d_game_authoring_reconcile_prefab_member_state(
                    authoring, entry->entity, &entry->before);
        }
        if (rollback_result != HENKA_SUCCESS)
        {
            result = HENKA_ERROR_UNKNOWN;
        }
    }
    authoring->history_replaying = false;
    if (result == HENKA_SUCCESS)
    {
        ++authoring->history_applied_count;
    }
    return result;
}

size_t sandbox3d_game_authoring_get_behavior_count_for_entity(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity)
{
    size_t index;
    if (authoring == NULL ||
        (index = sandbox3d_game_authoring_find_binding(authoring, entity)) == SIZE_MAX)
    {
        return 0U;
    }
    return henka_scene_document_get_behavior_count(
        authoring->document,
        authoring->bindings[index].document_id);
}

henka_result sandbox3d_game_authoring_get_behavior_at_for_entity(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity,
    size_t behavior_index,
    henka_scene_document_behavior* out_behavior)
{
    size_t index;
    if (authoring == NULL || out_behavior == NULL ||
        (index = sandbox3d_game_authoring_find_binding(authoring, entity)) == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_scene_document_get_behavior_at(
        authoring->document,
        authoring->bindings[index].document_id,
        behavior_index,
        out_behavior);
}

henka_result sandbox3d_game_authoring_get_behavior_for_entity(
    const sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_behavior_id behavior_id,
    henka_scene_document_behavior* out_behavior)
{
    size_t index;
    if (authoring == NULL || out_behavior == NULL ||
        (index = sandbox3d_game_authoring_find_binding(authoring, entity)) == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_scene_document_get_behavior(
        authoring->document,
        authoring->bindings[index].document_id,
        behavior_id,
        out_behavior);
}

henka_result sandbox3d_game_authoring_add_behavior_for_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    const henka_scene_document_behavior* behavior,
    henka_scene_document_behavior_id* out_behavior_id)
{
    size_t index;
    if (out_behavior_id != NULL)
    {
        *out_behavior_id = HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID;
    }
    if (authoring == NULL || behavior == NULL || out_behavior_id == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        (index = sandbox3d_game_authoring_find_binding(authoring, entity)) == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (sandbox3d_assembly_projection_member(&authoring->assembly,authoring->bindings[index].document_id))
        return HENKA_ERROR_INVALID_STATE;
    return henka_scene_document_add_behavior(
        authoring->document,
        authoring->bindings[index].document_id,
        behavior,
        out_behavior_id);
}

henka_result sandbox3d_game_authoring_update_behavior_for_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    const henka_scene_document_behavior* behavior)
{
    size_t index;
    if (authoring == NULL || behavior == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        (index = sandbox3d_game_authoring_find_binding(authoring, entity)) == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (sandbox3d_assembly_projection_member(&authoring->assembly,authoring->bindings[index].document_id))
        return HENKA_ERROR_INVALID_STATE;
    return henka_scene_document_set_behavior(
        authoring->document,
        authoring->bindings[index].document_id,
        behavior);
}

henka_result sandbox3d_game_authoring_remove_behavior_for_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_behavior_id behavior_id)
{
    size_t index;
    if (authoring == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        (index = sandbox3d_game_authoring_find_binding(authoring, entity)) == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (sandbox3d_assembly_projection_member(&authoring->assembly,authoring->bindings[index].document_id))
        return HENKA_ERROR_INVALID_STATE;
    return henka_scene_document_remove_behavior(
        authoring->document,
        authoring->bindings[index].document_id,
        behavior_id);
}

henka_result sandbox3d_game_authoring_reload_behavior_for_entity(
    sandbox3d_game_authoring* authoring,
    henka_entity entity,
    henka_scene_document_behavior_id behavior_id,
    henka_script_source_diagnostic* out_diagnostic)
{
    size_t index;
    if (out_diagnostic != NULL)
    {
        memset(out_diagnostic, 0, sizeof(*out_diagnostic));
        out_diagnostic->result = HENKA_ERROR_INVALID_ARGUMENT;
        (void)snprintf(
            out_diagnostic->message,
            sizeof(out_diagnostic->message),
            "Behavior reload rejected");
    }
    if (authoring == NULL || behavior_id == HENKA_INVALID_SCENE_DOCUMENT_BEHAVIOR_ID ||
        (index = sandbox3d_game_authoring_find_binding(authoring, entity)) == SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return sandbox3d_play_session_reload_behavior(
        authoring->play_session,
        authoring->bindings[index].document_id,
        behavior_id,
        out_diagnostic);
}

henka_result sandbox3d_game_authoring_attach_script_template(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    henka_entity entity,
    henka_script_language language)
{
    henka_scene_document_behavior behavior;
    henka_scene_document_behavior_id behavior_id;
    henka_scene_document_id document_id;
    henka_scene_document_object object;
    char relative_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    const char* extension;
    int written;
    size_t behavior_count;
    henka_result result;

    if (authoring == NULL || project_root == NULL || project_root[0] == '\0' ||
        strlen(project_root) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
        entity == HENKA_INVALID_ENTITY ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        (language != HENKA_SCRIPT_LANGUAGE_LUA &&
         language != HENKA_SCRIPT_LANGUAGE_HENKASCRIPT) ||
        sandbox3d_game_authoring_get_object_for_entity(
            authoring, entity, &document_id, &object) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    behavior_count = object.behavior_count;
    if (behavior_count >= HENKA_SCENE_DOCUMENT_MAX_BEHAVIORS_PER_OBJECT)
    {
        return HENKA_ERROR_LIMIT;
    }
    extension = language == HENKA_SCRIPT_LANGUAGE_LUA ? "lua" : "hks";
    written = snprintf(
        relative_path,
        sizeof(relative_path),
        "scripts/behavior_%llu_%zu.%s",
        (unsigned long long)document_id,
        behavior_count + 1U,
        extension);
    if (written < 0 || (size_t)written >= sizeof(relative_path))
    {
        return HENKA_ERROR_LIMIT;
    }
    behavior = henka_scene_document_behavior_default();
    behavior.language = language;
    written = snprintf(
        behavior.asset_path,
        sizeof(behavior.asset_path),
        "%s",
        relative_path);
    if (written < 0 || (size_t)written >= sizeof(behavior.asset_path))
    {
        return HENKA_ERROR_LIMIT;
    }
    result = sandbox3d_game_authoring_add_behavior_for_entity(
        authoring,
        entity,
        &behavior,
        &behavior_id);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_script_asset_create_template(
        project_root,
        relative_path,
        language);
    if (result != HENKA_SUCCESS)
    {
        (void)sandbox3d_game_authoring_remove_behavior_for_entity(
            authoring,
            entity,
            behavior_id);
        return result;
    }
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_build_document_candidate(
    sandbox3d_game_authoring* authoring,
    henka_scene_document** out_candidate_document)
{
    henka_scene_document* candidate_document = NULL;
    sandbox3d_scene_document_bridge* candidate_bridge = NULL;
    henka_camera current_camera;
    henka_scene_environment_desc current_environment = {0};
    henka_scene_render_settings current_render_settings = {0};
    henka_scene_render_resources current_render_resources = {0};
    size_t binding_index;
    size_t binding_count = 0U;
    bool has_current_camera = false;
    henka_result result;

    if (out_candidate_document != NULL)
    {
        *out_candidate_document = NULL;
    }
    if (authoring == NULL || out_candidate_document == NULL ||
        authoring->document == NULL || authoring->scene == NULL ||
        authoring->bridge == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_STATE;
    }
    result = henka_scene_document_create(&candidate_document);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_scene_document_copy(
        candidate_document, authoring->document);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_create(
            candidate_document,
            authoring->scene,
            &candidate_bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_set_project_assets(
            candidate_bridge, authoring->project_assets, authoring->project_root);
    }
    if (result==HENKA_SUCCESS) result=sandbox3d_scene_document_bridge_set_assembly_projection(
        candidate_bridge,&authoring->assembly);
    if (result == HENKA_SUCCESS)
    {
        binding_count = sandbox3d_scene_document_bridge_get_binding_count(
            authoring->bridge);
        if (binding_count != authoring->binding_count)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    for (binding_index = 0U;
         binding_index < binding_count && result == HENKA_SUCCESS;
         ++binding_index)
    {
        henka_scene_document_id document_id;
        henka_entity entity;

        result = sandbox3d_scene_document_bridge_get_binding_at(
            authoring->bridge,
            binding_index,
            &document_id,
            &entity);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_scene_document_bridge_bind(
                candidate_bridge,
                document_id,
                entity);
        }
    }
    for (binding_index = 0U;
         binding_index < binding_count && result == HENKA_SUCCESS;
         ++binding_index)
    {
        henka_scene_document_id document_id;
        henka_entity entity;

        result = sandbox3d_scene_document_bridge_get_binding_at(
            authoring->bridge,
            binding_index,
            &document_id,
            &entity);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_scene_document_bridge_sync_object(
                candidate_bridge,
                document_id);
        }
        if (result == HENKA_SUCCESS)
        {
            henka_scene_document_object candidate_object;
            henka_scene_document_object live_object;

            /*
             * The generic bridge owns generic presentation synchronization.
             * Game Authoring captures manager-aware material identity,
             * scalar overrides, and texture override paths. Merge only
             * renderer state so Prefab provenance, hierarchy, physics,
             * behaviors, and other document-owned fields remain authoritative.
             */
            result = henka_scene_document_get_object(
                candidate_document,
                document_id,
                &candidate_object);
            if (result == HENKA_SUCCESS)
            {
                result = sandbox3d_game_authoring_build_object(
                    authoring,
                    entity,
                    &live_object);
            }
            if (result == HENKA_SUCCESS)
            {
                if (sandbox3d_assembly_projection_child(&authoring->assembly,document_id))
                    live_object.renderer.enabled=candidate_object.renderer.enabled;
                candidate_object.renderer = live_object.renderer;
                result = henka_scene_document_set_object(
                    candidate_document,
                    &candidate_object);
            }
        }
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_game_authoring_sync_prefab_transform_override(
                authoring,
                candidate_document,
                document_id);
        }
    }
    if (result == HENKA_SUCCESS &&
        henka_scene_get_environment(
            authoring->scene,
            &current_environment) != HENKA_SUCCESS)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS &&
        henka_scene_get_render_settings(
            authoring->scene,
            &current_render_settings) != HENKA_SUCCESS)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS &&
        henka_scene_get_render_resources(
            authoring->scene,
            &current_render_resources) != HENKA_SUCCESS)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_set_environment(
            candidate_document,
            current_environment);
    }
    if(result==HENKA_SUCCESS)
    {
        henka_scene_precipitation_desc precipitation={0};
        result=henka_scene_get_precipitation(authoring->scene,&precipitation);
        if(result==HENKA_SUCCESS) result=henka_scene_document_set_precipitation(candidate_document,precipitation);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_set_render_settings(
            candidate_document,
            current_render_settings);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_set_render_resources(
            candidate_document,
            current_render_resources);
    }
    if(result==HENKA_SUCCESS){
        const henka_scene_light_entry* entries=NULL;size_t count=0;
        result=henka_scene_get_extended_lights(authoring->scene,&entries,&count);
        if(result==HENKA_SUCCESS)result=henka_scene_document_set_extended_lights(candidate_document,entries,count);
    }
    if (result == HENKA_SUCCESS &&
        henka_scene_get_camera(authoring->scene, &current_camera) ==
            HENKA_SUCCESS)
    {
        has_current_camera = true;
    }
    if (result == HENKA_SUCCESS && has_current_camera)
    {
        if (authoring->editor_camera_aspect_fallback > 0.0f)
        {
            henka_camera authored_camera;
            float aspect = authoring->editor_camera_aspect_fallback;
            if (henka_scene_document_has_camera(candidate_document))
            {
                result = henka_scene_document_get_camera(candidate_document, &authored_camera);
                if (result == HENKA_SUCCESS) aspect = authored_camera.aspect_ratio;
            }
            if (result == HENKA_SUCCESS) current_camera.aspect_ratio = aspect;
        }
        if (result == HENKA_SUCCESS)
            result = henka_scene_document_set_camera(candidate_document, &current_camera);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_validate(candidate_document);
    }

    sandbox3d_scene_document_bridge_destroy(candidate_bridge);
    if (result == HENKA_SUCCESS)
    {
        *out_candidate_document = candidate_document;
        candidate_document = NULL;
    }
    henka_scene_document_destroy(candidate_document);
    return result;
}

static henka_result sandbox3d_game_authoring_inherit_assembly_history(
    sandbox3d_game_authoring* target,const sandbox3d_game_authoring* current,
    sandbox3d_project_native_geometry_stage* extra)
{
    size_t count;
    if (!henka_checked_size_add(current->assembly_stage_count,extra?1U:0U,&count)) return HENKA_ERROR_LIMIT;
    if(count)
    {
        target->assembly_stages=henka_calloc(count,sizeof(*target->assembly_stages));
        if(!target->assembly_stages) return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for(size_t i=0U;i<count;++i)
    {
        sandbox3d_project_native_geometry_stage* stage=i<current->assembly_stage_count?current->assembly_stages[i]:extra;
        henka_result r=sandbox3d_project_native_geometry_stage_retain(stage);
        if(r!=HENKA_SUCCESS) return r;
        target->assembly_stages[target->assembly_stage_count++]=stage;
    }
    for(size_t i=0U;i<current->history_entry_count;++i)
    {
        const sandbox3d_game_authoring_history_entry* source=&current->history[i];
        sandbox3d_game_authoring_history_entry* dest=&target->history[target->history_entry_count++];
        *dest=*source;dest->assembly_before=NULL;dest->assembly_after=NULL;
        henka_result r=HENKA_SUCCESS;
        if(source->assembly_before) r=sandbox3d_game_authoring_create_document_snapshot(source->assembly_before,&dest->assembly_before);
        if(r==HENKA_SUCCESS && source->assembly_after)
            r=sandbox3d_game_authoring_create_document_snapshot(source->assembly_after,&dest->assembly_after);
        if(r!=HENKA_SUCCESS) return r;
        if(dest->kind==SANDBOX3D_GAME_AUTHORING_HISTORY_OBJECT)
        {
            dest->entity=HENKA_INVALID_ENTITY;
            (void)sandbox3d_game_authoring_get_entity_for_document_id(target,dest->before.id,&dest->entity);
        }
    }
    target->history_applied_count=current->history_applied_count;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_assembly_replacement(
    sandbox3d_game_authoring* current,henka_engine* engine,const henka_scene_document* prepared,
    sandbox3d_project_native_geometry_stage* extra,henka_scene** out_scene,sandbox3d_game_authoring** out)
{
    if(!current || !engine || !prepared || !out_scene || *out_scene || !out || *out ||
       !current->saved_document || !current->project_settings_loaded || current->draft_dialogue_settings ||
       sandbox3d_game_authoring_is_play_locked(current)) return HENKA_ERROR_INVALID_STATE;
    henka_scene* scene=NULL;sandbox3d_game_authoring* candidate=NULL;
    henka_result r=sandbox3d_game_authoring_open_project_internal(current->project_root,current->relative_path,
        true,engine,henka_engine_get_asset_manager(engine),prepared,current->saved_document,&scene,&candidate);
    if(r==HENKA_SUCCESS) r=sandbox3d_game_authoring_inherit_assembly_history(candidate,current,extra);
    if(r==HENKA_SUCCESS) {*out_scene=scene;*out=candidate;}
    else {sandbox3d_game_authoring_destroy(candidate);henka_scene_destroy(scene);}
    return r;
}

static henka_result sandbox3d_game_authoring_append_assembly_history(sandbox3d_game_authoring* candidate,
    const henka_scene_document* before,const henka_scene_document* after)
{
    henka_scene_document *prior=NULL,*next=NULL;
    henka_result r=sandbox3d_game_authoring_create_document_snapshot(before,&prior);
    if(r==HENKA_SUCCESS) r=sandbox3d_game_authoring_create_document_snapshot(after,&next);
    if(r==HENKA_SUCCESS)
    {
        sandbox3d_game_authoring_history_entry* entry=sandbox3d_game_authoring_begin_history_entry(candidate);
        if(!entry) r=HENKA_ERROR_INVALID_STATE;
        else
        {
            entry->kind=SANDBOX3D_GAME_AUTHORING_HISTORY_ASSEMBLY;
            entry->assembly_before=prior;entry->assembly_after=next;prior=NULL;next=NULL;
            candidate->history_applied_count=candidate->history_entry_count;
            sandbox3d_game_authoring_prune_assembly_stages(candidate);
        }
    }
    henka_scene_document_destroy(prior);henka_scene_document_destroy(next);
    return r;
}

henka_result sandbox3d_game_authoring_prepare_assembly_join(
    sandbox3d_game_authoring* current,henka_engine* engine,
    henka_scene_document_id first,henka_scene_document_id second,
    unsigned int axis,float plane,const henka_authoring_module_region_map* regions,size_t region_count,
    henka_scene** out_scene,sandbox3d_game_authoring** out,henka_scene_document_id* out_root)
{
    if(out_root) *out_root=0;
    if(!current || !engine || !out_scene || *out_scene || !out || *out || !out_root ||
        !current->saved_document || !current->project_settings_loaded || current->draft_dialogue_settings ||
        sandbox3d_game_authoring_is_play_locked(current)) return HENKA_ERROR_INVALID_STATE;
    henka_scene_document *before=NULL,*draft=NULL,*prepared=NULL;
    henka_authoring_mesh* mesh=NULL;henka_settings* metadata=NULL;
    sandbox3d_project_native_geometry_stage* stage=NULL;
    sandbox3d_assembly_root_recipe recipe={0};
    henka_scene* scene=NULL;sandbox3d_game_authoring* candidate=NULL;
    henka_result r=sandbox3d_game_authoring_build_document_candidate(current,&before);
    char proposed_mesh[128],proposed_metadata[128];
    const int mesh_n=snprintf(proposed_mesh,sizeof(proposed_mesh),"henka_pending_assembly_%llu_%llu.hams",
        (unsigned long long)first,(unsigned long long)second);
    const int metadata_n=snprintf(proposed_metadata,sizeof(proposed_metadata),"henka_pending_assembly_%llu_%llu.hmeta",
        (unsigned long long)first,(unsigned long long)second);
    if(r==HENKA_SUCCESS && (mesh_n<0 || metadata_n<0 || (size_t)mesh_n>=sizeof(proposed_mesh) ||
        (size_t)metadata_n>=sizeof(proposed_metadata))) r=HENKA_ERROR_LIMIT;
    if(r==HENKA_SUCCESS) r=sandbox3d_assembly_root_prepare_join(before,current->project_root,first,second,
        "Modular Assembly",proposed_mesh,proposed_metadata,axis,plane,regions,region_count,&draft,&mesh,&metadata);
    if(r==HENKA_SUCCESS) r=sandbox3d_assembly_root_metadata_read(metadata,&recipe);
    if(r==HENKA_SUCCESS)
    {
        sandbox3d_project_native_geometry source={recipe.root,mesh,metadata,NULL};
        r=sandbox3d_project_prepare_assembly_geometry(draft,current->project_root,current->relative_path,
            SANDBOX3D_GAME_AUTHORING_PROJECT_MANIFEST_PATH,&source,&prepared,&stage);
    }
    /* Undo may not lower the monotonic identity high water or reuse a
     * published root ID. Normalize only that counter via canonical add/remove. */
    if(r==HENKA_SUCCESS)
    {
        henka_scene_document_object temporary=henka_scene_document_object_default();
        henka_scene_document_id consumed=0;
        r=henka_scene_document_add_object(before,&temporary,&consumed);
        if(r==HENKA_SUCCESS && consumed!=recipe.root) r=HENKA_ERROR_INVALID_STATE;
        if(r==HENKA_SUCCESS) r=henka_scene_document_remove_object(before,consumed);
    }
    if(r==HENKA_SUCCESS) r=sandbox3d_game_authoring_assembly_replacement(current,engine,prepared,stage,&scene,&candidate);
    if(r==HENKA_SUCCESS) r=sandbox3d_game_authoring_append_assembly_history(candidate,before,candidate->document);
    if(r==HENKA_SUCCESS) {*out_scene=scene;*out=candidate;*out_root=recipe.root;}
    else {sandbox3d_game_authoring_destroy(candidate);henka_scene_destroy(scene);}
    sandbox3d_project_destroy_native_geometry_stage(stage);henka_scene_document_destroy(before);
    henka_scene_document_destroy(draft);henka_scene_document_destroy(prepared);henka_authoring_mesh_destroy(mesh);
    henka_settings_destroy(metadata);sandbox3d_assembly_root_recipe_destroy(&recipe);
    return r;
}

henka_result sandbox3d_game_authoring_prepare_assembly_join_auto(
    sandbox3d_game_authoring* current,henka_engine* engine,
    henka_scene_document_id first,henka_scene_document_id second,
    henka_scene** out_scene,sandbox3d_game_authoring** out,henka_scene_document_id* out_root)
{
    if(out_root) *out_root=0;
    if(!out_scene || *out_scene || !out || *out || !out_root) return HENKA_ERROR_INVALID_ARGUMENT;
    if(!current) return HENKA_ERROR_INVALID_ARGUMENT;
    unsigned int axis=0U;float plane=0.0f;
    henka_authoring_module_region_map* regions=NULL;size_t count=0U;
    henka_scene_document* doc=NULL;
    henka_result r=sandbox3d_game_authoring_build_document_candidate(current,&doc);
    if(r==HENKA_SUCCESS) r=sandbox3d_assembly_infer_planar_join(doc,current->project_root,first,second,&axis,&plane,&regions,&count);
    if(r==HENKA_SUCCESS) r=sandbox3d_game_authoring_prepare_assembly_join(current,engine,first,second,axis,plane,regions,count,out_scene,out,out_root);
    henka_scene_document_destroy(doc);henka_free(regions);return r;
}
bool sandbox3d_game_authoring_get_assembly_children(const sandbox3d_game_authoring* a,
    henka_scene_document_id root,henka_scene_document_id* first,henka_scene_document_id* second)
{
    const sandbox3d_assembly_projection_entry* e=a?sandbox3d_assembly_projection_root(&a->assembly,root):NULL;
    if(!e || !first || !second) return false;
    *first=e->recipe.first;*second=e->recipe.second;return true;
}

henka_result sandbox3d_game_authoring_prepare_assembly_detach(
    sandbox3d_game_authoring* current,henka_engine* engine,henka_scene_document_id root,
    henka_scene** out_scene,sandbox3d_game_authoring** out)
{
    if(!current || !engine || !out_scene || *out_scene || !out || *out) return HENKA_ERROR_INVALID_ARGUMENT;
    const sandbox3d_assembly_projection_entry* entry=sandbox3d_assembly_projection_root(&current->assembly,root);
    if(!entry) return HENKA_ERROR_INVALID_STATE;
    henka_scene_document *before=NULL,*after=NULL;
    henka_scene* scene=NULL;sandbox3d_game_authoring* candidate=NULL;
    henka_result r=sandbox3d_game_authoring_build_document_candidate(current,&before);
    if(r==HENKA_SUCCESS) r=sandbox3d_assembly_root_prepare_detach(before,current->project_root,&entry->recipe,&after);
    if(r==HENKA_SUCCESS) r=sandbox3d_game_authoring_assembly_replacement(current,engine,after,NULL,&scene,&candidate);
    if(r==HENKA_SUCCESS) r=sandbox3d_game_authoring_append_assembly_history(candidate,before,candidate->document);
    if(r==HENKA_SUCCESS) {*out_scene=scene;*out=candidate;}
    else {sandbox3d_game_authoring_destroy(candidate);henka_scene_destroy(scene);}
    henka_scene_document_destroy(before);henka_scene_document_destroy(after);
    return r;
}

bool sandbox3d_game_authoring_history_is_assembly(const sandbox3d_game_authoring* a,bool undo)
{
    if(undo?!sandbox3d_game_authoring_can_undo(a):!sandbox3d_game_authoring_can_redo(a)) return false;
    const size_t index=undo?a->history_applied_count-1U:a->history_applied_count;
    return a->history[index].kind==SANDBOX3D_GAME_AUTHORING_HISTORY_ASSEMBLY;
}

henka_result sandbox3d_game_authoring_prepare_assembly_history(
    sandbox3d_game_authoring* current,henka_engine* engine,bool undo,
    henka_scene** out_scene,sandbox3d_game_authoring** out)
{
    if(!current || !engine || !out_scene || *out_scene || !out || *out ||
        !sandbox3d_game_authoring_history_is_assembly(current,undo)) return HENKA_ERROR_INVALID_STATE;
    const size_t index=undo?current->history_applied_count-1U:current->history_applied_count;
    const sandbox3d_game_authoring_history_entry* entry=&current->history[index];
    const henka_scene_document* expected=undo?entry->assembly_after:entry->assembly_before;
    const henka_scene_document* target=undo?entry->assembly_before:entry->assembly_after;
    henka_scene_document* live=NULL;bool equal=false;
    henka_result r=sandbox3d_game_authoring_build_document_candidate(current,&live);
    if(r==HENKA_SUCCESS) r=henka_scene_document_content_equal(expected,live,&equal);
    henka_scene_document_destroy(live);
    if(r==HENKA_SUCCESS && !equal) r=HENKA_ERROR_INVALID_STATE;
    if(r==HENKA_SUCCESS) r=sandbox3d_game_authoring_assembly_replacement(current,engine,target,NULL,out_scene,out);
    if(r==HENKA_SUCCESS) (*out)->history_applied_count=undo?index:index+1U;
    return r;
}

static henka_result sandbox3d_game_authoring_save_to_path(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* relative_path,
    bool allow_scene_replace,
    bool update_startup_scene,
    const sandbox3d_project_native_geometry* native_sources,
    size_t native_source_count)
{
    henka_scene_document* candidate_document = NULL;
    henka_scene_document* candidate_saved_document = NULL;
    henka_scene_document* previous_saved_document;
    henka_settings* candidate_manifest = NULL;
    henka_settings* committed_dialogue=NULL;
    sandbox3d_project_native_geometry_stage* native_stage = NULL;
    sandbox3d_project_native_geometry_stage** publication_stages=NULL;
    size_t publication_count=0U;
    size_t relative_path_length;
    size_t project_root_length;
    char selected_relative_path[
        SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES];
    char committed_startup_scene_path[
        SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES] = {0};
    size_t committed_startup_scene_length = 0U;
    bool manifest_exists = false;
    bool document_swapped = false;
    henka_result result;

    if (authoring == NULL || project_root == NULL || project_root[0] == '\0' ||
        relative_path == NULL || relative_path[0] == '\0' ||
        (native_source_count != 0U && native_sources == NULL) ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        strlen(project_root) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if(authoring->draft_dialogue_settings && (update_startup_scene ||
        !sandbox3d_game_authoring_is_startup_document(authoring) ||
        strcmp(project_root,authoring->project_root)!=0)) return HENKA_ERROR_INVALID_STATE;
    relative_path_length = strlen(relative_path);
    if (relative_path_length >= sizeof(selected_relative_path))
    {
        return HENKA_ERROR_LIMIT;
    }
    project_root_length = strlen(project_root);
    memcpy(selected_relative_path, relative_path, relative_path_length + 1U);
    /* A pending generation may still belong to a redo snapshot even while
     * detached. Changing the scene destination would orphan that lease. */
    if(authoring->assembly_stage_count && strcmp(selected_relative_path,authoring->relative_path))
        return HENKA_ERROR_INVALID_STATE;


    result = sandbox3d_game_authoring_build_document_candidate(
        authoring, &candidate_document);
    if (result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (authoring->assembly.count && strcmp(project_root,authoring->project_root)!=0)
    {result=HENKA_ERROR_INVALID_STATE;goto cleanup;}
    for (size_t i=0U;i<native_source_count;++i)
        if (sandbox3d_assembly_projection_member(&authoring->assembly,native_sources[i].id))
        {result=HENKA_ERROR_INVALID_STATE;goto cleanup;}
    if (native_source_count != 0U)
    {
        /* A supplied ordinary asset may only detach from its old source
         * after explicit conversion replaced its live manager-owned mesh.
         * Verify the prior source witness against the same canonical asset
         * identity used by Make Editable. */
        for (size_t i=0U;i<native_source_count;++i)
        {
            henka_scene_document_object source_object;
            result=henka_scene_document_get_object(candidate_document,native_sources[i].id,&source_object);
            if (result!=HENKA_SUCCESS) goto cleanup;
            if (source_object.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_ASSET) continue;
            henka_entity entity=HENKA_INVALID_ENTITY;
            henka_mesh* current=NULL;
            henka_asset_metadata metadata={0};
            const henka_mesh* prior=native_sources[i].imported_asset_mesh;
            if (!sandbox3d_game_authoring_obj_mesh_matches(authoring,&source_object,prior,NULL) ||
                sandbox3d_game_authoring_get_entity_for_document_id(authoring,source_object.id,&entity)!=HENKA_SUCCESS ||
                henka_scene_get_entity_mesh(authoring->scene,entity,&current)!=HENKA_SUCCESS ||
                !current || current==prior ||
                henka_assets_get_mesh_metadata(authoring->project_assets,current,&metadata)==HENKA_SUCCESS)
            {
                result=HENKA_ERROR_INVALID_STATE;
                goto cleanup;
            }
        }
        henka_scene_document* prepared = NULL;
        result = sandbox3d_project_prepare_native_geometry(candidate_document,
            project_root, selected_relative_path,
            SANDBOX3D_GAME_AUTHORING_PROJECT_MANIFEST_PATH,
            native_sources, native_source_count, &prepared, &native_stage);
        if (result != HENKA_SUCCESS) goto cleanup;
        henka_scene_document_destroy(candidate_document);
        candidate_document = prepared;
    }
    result=sandbox3d_assembly_projection_reverify(&authoring->assembly,candidate_document,project_root);
    if (result!=HENKA_SUCCESS) goto cleanup;
    if (authoring->assembly_stage_count || native_stage)
    {
        size_t capacity;
        if(!henka_checked_size_add(authoring->assembly_stage_count,native_stage?1U:0U,&capacity))
        {result=HENKA_ERROR_LIMIT;goto cleanup;}
        publication_stages=henka_calloc(capacity,sizeof(*publication_stages));
        if(!publication_stages) {result=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
        if(native_stage) publication_stages[publication_count++]=native_stage;
        for(size_t i=0U;i<authoring->assembly_stage_count;++i)
        {
            sandbox3d_project_native_geometry_stage* stage=authoring->assembly_stages[i];
            henka_scene_document_object object;
            if(sandbox3d_project_native_geometry_stage_is_pending(stage) &&
                henka_scene_document_get_object(candidate_document,sandbox3d_project_native_geometry_stage_assembly_root(stage),&object)==HENKA_SUCCESS)
            {
                /* The pending generation was reserved relative to this
                 * authoritative document. Save As requires a separate relocation transaction. */
                if(strcmp(selected_relative_path,authoring->relative_path))
                {result=HENKA_ERROR_INVALID_STATE;goto cleanup;}
                publication_stages[publication_count++]=stage;
            }
        }
    }
    for (size_t i=0; i<henka_scene_document_get_object_count(candidate_document); ++i)
    {
        henka_scene_document_object object;
        sandbox3d_native_scene_metadata decoded={0};
        henka_settings* metadata=NULL;
        result=henka_scene_document_get_object_at(candidate_document,i,&object);
        if (result==HENKA_SUCCESS && object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH &&
            !sandbox3d_assembly_projection_root(&authoring->assembly,object.id))
            result=object.source.native_metadata_path[0]
                ? sandbox3d_scene_metadata_load(project_root,&object,&metadata,&decoded)
                : sandbox3d_scene_metadata_validate_renderer(&decoded,&object.renderer);
        if (result==HENKA_SUCCESS && (decoded.applied || decoded.definition))
        {
            bool applied=false;
            sandbox3d_tile live_tile={0};
            henka_settings* definition=NULL;
            char identity[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
            henka_entity entity=HENKA_INVALID_ENTITY;
            result=sandbox3d_scene_document_bridge_get_entity(authoring->bridge,object.id,&entity);
            if (result==HENKA_SUCCESS)
                result=sandbox3d_capture_scene_material(authoring->project_engine,authoring->scene,entity,&applied,&live_tile,
                    &definition,identity,sizeof(identity));
            if (result==HENKA_SUCCESS && (applied!=decoded.applied ||
                (applied && memcmp(&live_tile,&decoded.applied_tile,sizeof(live_tile))) ||
                !henka_settings_equal(definition,decoded.definition) ||
                (definition && strcmp(identity,decoded.definition_identity))))
                result=HENKA_ERROR_ASSET_SOURCE;
            henka_settings_destroy(definition);
        }
        sandbox3d_scene_metadata_destroy(&decoded);
        henka_settings_destroy(metadata);
        if (result!=HENKA_SUCCESS) goto cleanup;
    }
    result = sandbox3d_game_authoring_create_document_snapshot(
        candidate_document,
        &candidate_saved_document);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_game_authoring_load_project_manifest_candidate(
            project_root,
            selected_relative_path,
            &candidate_manifest,
            &manifest_exists);
    }
    if(result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_merge_dialogue_settings(authoring,candidate_manifest,&committed_dialogue);
    if (result == HENKA_SUCCESS && update_startup_scene)
    {
        result = sandbox3d_game_authoring_update_startup_binding(
            candidate_manifest, selected_relative_path);
    }
    else if (result == HENKA_SUCCESS &&
        authoring->project_settings_loaded)
    {
        result = sandbox3d_game_authoring_update_startup_binding(
            candidate_manifest, authoring->startup_scene_path);
    }
    if (result == HENKA_SUCCESS)
    {
        const char* startup_scene = henka_settings_get_string(
            candidate_manifest, "startup_scene", selected_relative_path);
        committed_startup_scene_length = startup_scene != NULL
            ? strlen(startup_scene)
            : 0U;
        if (committed_startup_scene_length == 0U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        else if (committed_startup_scene_length >=
            sizeof(committed_startup_scene_path))
        {
            result = HENKA_ERROR_LIMIT;
        }
        else
        {
            memcpy(
                committed_startup_scene_path,
                startup_scene,
                committed_startup_scene_length + 1U);
        }
    }
    if(result==HENKA_SUCCESS && henka_settings_get_entry_count(committed_dialogue)>0U)
    {
        bool startup_matches=false;
        result=sandbox3d_project_path_equal(committed_startup_scene_path,selected_relative_path,&startup_matches);
        if(result==HENKA_SUCCESS && startup_matches)
            result=sandbox3d_game_authoring_validate_dialogue_settings(committed_dialogue,project_root,candidate_document);
        else if(result==HENKA_SUCCESS && authoring->draft_dialogue_settings)
            result=HENKA_ERROR_INVALID_STATE;
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_swap_contents(
            authoring->document,
            candidate_document);
        document_swapped = result == HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        if (publication_count)
            result=sandbox3d_project_publish_native_geometry_batch(publication_stages,publication_count,
                authoring->document,candidate_manifest,allow_scene_replace);
        else
            result = sandbox3d_project_save_transaction(
                authoring->document, candidate_manifest, project_root,
                selected_relative_path,
                SANDBOX3D_GAME_AUTHORING_PROJECT_MANIFEST_PATH, allow_scene_replace);
    }
    if (result == HENKA_SUCCESS)
    {
        memcpy(
            authoring->project_root,
            project_root,
            project_root_length + 1U);
        memcpy(
            authoring->relative_path,
            selected_relative_path,
            relative_path_length + 1U);
        memcpy(
            authoring->startup_scene_path,
            committed_startup_scene_path,
            committed_startup_scene_length + 1U);
        memcpy(
            authoring->saved_startup_scene_path,
            committed_startup_scene_path,
            committed_startup_scene_length + 1U);
        authoring->project_settings_loaded = true;
        henka_settings_destroy(authoring->saved_dialogue_settings);
        henka_settings_destroy(authoring->draft_dialogue_settings);
        authoring->saved_dialogue_settings=committed_dialogue;
        authoring->draft_dialogue_settings=NULL;
        committed_dialogue=NULL;
        previous_saved_document = authoring->saved_document;
        authoring->saved_document = candidate_saved_document;
        candidate_saved_document = NULL;
        henka_scene_document_destroy(previous_saved_document);
        sandbox3d_game_authoring_prune_assembly_stages(authoring);
    }

cleanup:
    if (result != HENKA_SUCCESS && document_swapped)
    {
        henka_result rollback_result = henka_scene_document_swap_contents(
            authoring->document,
            candidate_document);
        if (rollback_result != HENKA_SUCCESS)
        {
            result = rollback_result;
        }
    }
    henka_free(publication_stages);
    sandbox3d_project_destroy_native_geometry_stage(native_stage);
    henka_scene_document_destroy(candidate_saved_document);
    henka_scene_document_destroy(candidate_document);
    henka_settings_destroy(candidate_manifest);
    henka_settings_destroy(committed_dialogue);
    return result;
}

henka_result sandbox3d_game_authoring_has_unsaved_changes(
    const sandbox3d_game_authoring* authoring,
    bool* out_has_unsaved_changes)
{
    henka_scene_document* current_candidate = NULL;
    bool content_equal = false;
    henka_result result;

    if (out_has_unsaved_changes != NULL)
    {
        *out_has_unsaved_changes = true;
    }
    if (authoring == NULL || out_has_unsaved_changes == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (authoring->saved_document == NULL ||
        authoring->relative_path[0] == '\0')
    {
        return HENKA_SUCCESS;
    }
    result = sandbox3d_game_authoring_build_document_candidate(
        (sandbox3d_game_authoring*)authoring,
        &current_candidate);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_document_content_equal(
            current_candidate,
            authoring->saved_document,
            &content_equal);
    }
    henka_scene_document_destroy(current_candidate);
    if (result == HENKA_SUCCESS)
    {
        *out_has_unsaved_changes = !content_equal ||
            sandbox3d_game_authoring_has_unsaved_project_settings(authoring);
    }
    return result;
}
henka_result sandbox3d_game_authoring_save(
    sandbox3d_game_authoring* authoring,
    const char* project_root)
{
    return sandbox3d_game_authoring_save_to_path(
        authoring,
        project_root,
        authoring == NULL ? NULL : authoring->relative_path,
        true,
        false, NULL, 0U);
}

henka_result sandbox3d_game_authoring_save_as(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* relative_path)
{
    return sandbox3d_game_authoring_save_to_path(
        authoring,
        project_root,
        relative_path,
        false,
        true, NULL, 0U);
}

henka_result sandbox3d_game_authoring_save_native_geometry(
    sandbox3d_game_authoring* authoring, const char* project_root,
    const sandbox3d_project_native_geometry* sources, size_t source_count)
{
    return sandbox3d_game_authoring_save_to_path(authoring,project_root,
        authoring ? authoring->relative_path : NULL,true,false,sources,source_count);
}

henka_result sandbox3d_game_authoring_save_as_native_geometry(
    sandbox3d_game_authoring* authoring, const char* project_root, const char* relative_path,
    const sandbox3d_project_native_geometry* sources, size_t source_count)
{
    return sandbox3d_game_authoring_save_to_path(authoring,project_root,relative_path,
        false,true,sources,source_count);
}

static henka_result sandbox3d_game_authoring_load_relative_path(
    sandbox3d_game_authoring* authoring,
    const char* project_root,
    const char* relative_path,const sandbox3d_game_authoring_reload_hooks* hooks,
    bool load_project_settings)
{
    henka_mesh** candidate_owned_meshes=NULL;
    henka_mesh** published_owned_meshes=NULL;
    size_t published_capacity=0U;
    henka_scene_document* candidate = NULL;
    henka_scene* candidate_scene = NULL;
    sandbox3d_scene_document_bridge* candidate_bridge = NULL;
    char selected_relative_path[
        SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES];
    henka_scene_document* candidate_saved_document = NULL;
    henka_scene_document* previous_saved_document;
    henka_settings* loaded_manifest=NULL;
    henka_settings* loaded_dialogue=NULL;
    char loaded_startup[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES]={0};
    size_t index;
    size_t candidate_owned_mesh_count = 0U;
    size_t published_owned_mesh_count = 0U;
    henka_result result;
    bool hook_started=false;
    if (hooks && (!hooks->prepare || !hooks->publish || !hooks->discard)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (authoring == NULL || project_root == NULL || relative_path == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        strlen(project_root) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (authoring->assembly.count) return HENKA_ERROR_INVALID_STATE;
    if (relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (strlen(relative_path) >= sizeof(selected_relative_path))
    {
        return HENKA_ERROR_LIMIT;
    }
    if(authoring->draft_dialogue_settings)
    {
        bool same=false;
        if(strcmp(authoring->project_root,project_root)!=0 ||
            sandbox3d_project_path_equal(authoring->relative_path,relative_path,&same)!=HENKA_SUCCESS || !same)
            return HENKA_ERROR_INVALID_STATE;
    }
    memcpy(
        selected_relative_path,
        relative_path,
        strlen(relative_path) + 1U);
    result = henka_scene_document_create(&candidate);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_scene_document_load_file(
        candidate,
        project_root,
        selected_relative_path);
    if (result != HENKA_SUCCESS)
    {
        henka_scene_document_destroy(candidate);
        return result;
    }
    if (henka_scene_document_get_object_count(candidate) != authoring->binding_count)
    {
        henka_scene_document_destroy(candidate);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < authoring->binding_count; ++index)
    {
        if (henka_scene_document_get_object(
                candidate,
                authoring->bindings[index].document_id,
                &(henka_scene_document_object){0}) == HENKA_SUCCESS)
        {
            continue;
        }
        henka_scene_document_destroy(candidate);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if(load_project_settings && !authoring->project_settings_loaded)
    {
        bool exists=false;
        result=sandbox3d_game_authoring_load_project_manifest_candidate(project_root,
            selected_relative_path,&loaded_manifest,&exists);
        if(result==HENKA_SUCCESS)
        {
            const char* startup=henka_settings_get_string(loaded_manifest,"startup_scene","");
            const size_t length=strlen(startup);
            if(!length || length>=sizeof(loaded_startup)) result=HENKA_ERROR_LIMIT;
            else memcpy(loaded_startup,startup,length+1U);
        }
        if(result==HENKA_SUCCESS)
            result=sandbox3d_game_authoring_copy_dialogue_settings(loaded_manifest,&loaded_dialogue);
        henka_settings_destroy(loaded_manifest);loaded_manifest=NULL;
        if(result!=HENKA_SUCCESS) goto load_cleanup;
    }
    if(!henka_checked_size_add(authoring->binding_count,authoring->owned_project_mesh_count,&published_capacity))
    {result=HENKA_ERROR_LIMIT;goto load_cleanup;}
    if(authoring->binding_count)
        candidate_owned_meshes=henka_calloc(authoring->binding_count,sizeof(*candidate_owned_meshes));
    if(published_capacity)
        published_owned_meshes=henka_calloc(published_capacity,sizeof(*published_owned_meshes));
    if((authoring->binding_count&&!candidate_owned_meshes)||(published_capacity&&!published_owned_meshes))
    {result=HENKA_ERROR_OUT_OF_MEMORY;goto load_cleanup;}
    result=sandbox3d_game_authoring_reserve_inventory(authoring,published_capacity);
    if(result!=HENKA_SUCCESS)goto load_cleanup;
    result = henka_scene_clone(authoring->scene, &candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        goto load_cleanup;
    }
    result = sandbox3d_game_authoring_apply_document_render_state(
        candidate,
        candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        goto load_cleanup;
    }
    result = sandbox3d_game_authoring_sync_document_environment(
        candidate, candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        goto load_cleanup;
    }
    result = sandbox3d_game_authoring_create_document_snapshot(
        candidate,
        &candidate_saved_document);
    if (result != HENKA_SUCCESS)
    {
        goto load_cleanup;
    }
    sandbox3d_native_source_cache cache = {0};
    sandbox3d_native_source_cache_init(&cache, authoring->binding_count);
    for (index = 0U;
        index < authoring->binding_count && result == HENKA_SUCCESS;
        ++index)
    {
        henka_scene_document_object object;
        henka_mesh* owned_mesh = NULL;
        result = henka_scene_document_get_object(
            candidate,
            authoring->bindings[index].document_id,
            &object);
        if (result == HENKA_SUCCESS)
        {
            if (object.source.kind == HENKA_SCENE_DOCUMENT_SOURCE_ASSET &&
                object.source.asset_kind == HENKA_SCENE_DOCUMENT_ASSET_PREFAB)
            {
                henka_scene_document_object root_object;

                if (object.source.prefab_instance_root_id ==
                        HENKA_INVALID_SCENE_DOCUMENT_ID ||
                    henka_scene_document_get_object(
                        candidate,
                        object.source.prefab_instance_root_id,
                        &root_object) != HENKA_SUCCESS ||
                    root_object.source.kind !=
                        HENKA_SCENE_DOCUMENT_SOURCE_ASSET ||
                    root_object.source.asset_kind !=
                        HENKA_SCENE_DOCUMENT_ASSET_PREFAB ||
                    root_object.source.prefab_instance_root_id != root_object.id)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                }
                else if (object.source.prefab_instance_root_id == object.id)
                {
                    result = sandbox3d_game_authoring_validate_existing_prefab(
                        project_root,
                        authoring,
                        candidate,
                        &root_object);
                }
            }
            else
            {
                result = sandbox3d_game_authoring_materialize_source(
                    project_root,
                    authoring->project_engine,
                    authoring->project_assets,
                    candidate_scene,
                    authoring->bindings[index].entity,
                    &object,
                    &owned_mesh, &cache,NULL);
            }
        }
        if (result == HENKA_SUCCESS && owned_mesh != NULL)
        {
            if (candidate_owned_mesh_count >= authoring->binding_count)
            {
                henka_mesh_destroy(owned_mesh);
                result = HENKA_ERROR_LIMIT;
            }
            else
            {
                candidate_owned_meshes[candidate_owned_mesh_count++] = owned_mesh;
            }
        }
    }
    sandbox3d_native_source_cache_destroy(&cache);
    if (result != HENKA_SUCCESS)
    {
        goto load_cleanup;
    }
    result = sandbox3d_scene_document_bridge_create(
        candidate,
        candidate_scene,
        &candidate_bridge);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_set_project_assets(
            candidate_bridge, authoring->project_assets, authoring->project_root);
    }
    for (index = 0U;
        index < authoring->binding_count && result == HENKA_SUCCESS;
        ++index)
    {
        result = sandbox3d_scene_document_bridge_bind(
            candidate_bridge,
            authoring->bindings[index].document_id,
            authoring->bindings[index].entity);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_apply_objects(candidate_bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_apply_hierarchy(
            candidate_bridge);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_game_authoring_apply_prefab_transform_overrides(
            authoring,
            candidate,
            candidate_scene);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_apply_camera(
            candidate_bridge);
    }
    sandbox3d_scene_document_bridge_destroy(candidate_bridge);
    candidate_bridge = NULL;
    if (result != HENKA_SUCCESS)
    {
        goto load_cleanup;
    }
    if (hooks)
    {
        hook_started=true;
        result=hooks->prepare(hooks->user_data,authoring,candidate_scene,candidate);
        if (result!=HENKA_SUCCESS) goto load_cleanup;
    }
    /* Resolve mesh retirement before either swap. A non-document scene
     * entity or surviving editor owner may still borrow a coordinator mesh.
     * Fail before publication if the existing ownership store cannot hold
     * the exact retained union. */
    for (index=0U;index<candidate_owned_mesh_count;++index)
        published_owned_meshes[published_owned_mesh_count++]=candidate_owned_meshes[index];
    for (index=0U;index<authoring->owned_project_mesh_count;++index)
    {
        henka_mesh* old_mesh=authoring->owned_project_meshes[index];
        if ((sandbox3d_game_authoring_scene_references_mesh(candidate_scene,old_mesh) ||
            (hooks && hooks->retains_mesh && hooks->retains_mesh(hooks->user_data,old_mesh))) &&
            !sandbox3d_game_authoring_mesh_in_list(published_owned_meshes,published_owned_mesh_count,old_mesh))
        {
            if (published_owned_mesh_count>=published_capacity)
            { result=HENKA_ERROR_LIMIT; goto load_cleanup; }
            published_owned_meshes[published_owned_mesh_count++]=old_mesh;
        }
    }
    /* Publish only a candidate whose persistent object IDs exactly match the
     * live binding set. Runtime entities remain generation-checked derived
     * state; names are not identity and cannot silently remap a loaded file. */
    result = henka_scene_replace_contents(authoring->scene, candidate_scene);
    if (result != HENKA_SUCCESS)
    {
        goto load_cleanup;
    }
    result = henka_scene_document_swap_contents(
        authoring->document,
        candidate);
    if (result != HENKA_SUCCESS)
    {
        /* Both swaps are allocation-free. Restore the first swap if the
         * validated document invariant is violated rather than reconstructing
         * state through fallible setters. */
        if (henka_scene_replace_contents(authoring->scene, candidate_scene) !=
            HENKA_SUCCESS)
        {
            result = HENKA_ERROR_UNKNOWN;
        }
        goto load_cleanup;
    }
    if (hooks)
    {
        result=hooks->publish(hooks->user_data,authoring->scene,candidate_scene);
        if (result!=HENKA_SUCCESS)
        {
            const henka_result document_rollback=henka_scene_document_swap_contents(authoring->document,candidate);
            const henka_result scene_rollback=henka_scene_replace_contents(authoring->scene,candidate_scene);
            if (document_rollback!=HENKA_SUCCESS || scene_rollback!=HENKA_SUCCESS) result=HENKA_ERROR_UNKNOWN;
            goto load_cleanup;
        }
        hook_started=false;
    }
    previous_saved_document = authoring->saved_document;
    authoring->saved_document = candidate_saved_document;
    candidate_saved_document = NULL;
    henka_scene_document_destroy(previous_saved_document);
    henka_scene_document_destroy(candidate);
    candidate = NULL;
    henka_scene_destroy(candidate_scene);
    candidate_scene = NULL;
    for (index = 0U; index < authoring->owned_project_mesh_count; ++index)
    {
        henka_mesh* old_mesh = authoring->owned_project_meshes[index];
        if (!sandbox3d_game_authoring_mesh_in_list(
                published_owned_meshes,
                published_owned_mesh_count,
                old_mesh))
        {
            henka_mesh_destroy(old_mesh);
        }
    }
    if(authoring->inventory_capacity)memset(authoring->owned_project_meshes,0,
        authoring->inventory_capacity*sizeof(*authoring->owned_project_meshes));
    if(published_owned_mesh_count)memcpy(authoring->owned_project_meshes,published_owned_meshes,
        published_owned_mesh_count*sizeof(*published_owned_meshes));
    henka_free(candidate_owned_meshes);henka_free(published_owned_meshes);
    authoring->owned_project_mesh_count = published_owned_mesh_count;
    memcpy(
        authoring->project_root,
        project_root,
        strlen(project_root) + 1U);
    memcpy(
        authoring->relative_path,
        selected_relative_path,
        strlen(selected_relative_path) + 1U);
    if(loaded_dialogue)
    {
        henka_settings_destroy(authoring->saved_dialogue_settings);
        authoring->saved_dialogue_settings=loaded_dialogue;
        memcpy(authoring->startup_scene_path,loaded_startup,strlen(loaded_startup)+1U);
        memcpy(authoring->saved_startup_scene_path,loaded_startup,strlen(loaded_startup)+1U);
        authoring->project_settings_loaded=true;
    }
    return result;

load_cleanup:
    henka_settings_destroy(loaded_dialogue);
    if (hook_started) hooks->discard(hooks->user_data);
    sandbox3d_scene_document_bridge_destroy(candidate_bridge);
    henka_scene_destroy(candidate_scene);
    henka_scene_document_destroy(candidate);
    henka_scene_document_destroy(candidate_saved_document);
    sandbox3d_game_authoring_destroy_mesh_list(
        candidate_owned_meshes,
        candidate_owned_mesh_count);
    henka_free(candidate_owned_meshes);henka_free(published_owned_meshes);
    return result;
}

henka_result sandbox3d_game_authoring_load(
    sandbox3d_game_authoring* authoring,
    const char* project_root)
{
    char selected_relative_path[
        SANDBOX3D_GAME_AUTHORING_MAX_RELATIVE_PATH_BYTES];
    henka_result result;

    if (authoring == NULL || project_root == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        strlen(project_root) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_game_authoring_get_startup_scene_path(
        authoring,
        project_root,
        selected_relative_path,
        sizeof(selected_relative_path),
        true);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    return sandbox3d_game_authoring_load_relative_path(
        authoring,
        project_root,
        selected_relative_path,NULL,true);
}

henka_result sandbox3d_game_authoring_reload_with_hooks(
    sandbox3d_game_authoring* authoring,
    const char* project_root,const sandbox3d_game_authoring_reload_hooks* hooks)
{
    henka_result result;
    if (authoring == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = sandbox3d_game_authoring_load_relative_path(
        authoring,
        project_root,
        authoring->relative_path,hooks,false);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_game_authoring_discard_project_settings(authoring);
    }
    return result;
}

henka_result sandbox3d_game_authoring_reload(
    sandbox3d_game_authoring* authoring,const char* project_root)
{
    return sandbox3d_game_authoring_reload_with_hooks(authoring,project_root,NULL);
}

henka_result sandbox3d_game_authoring_save_play_state(
    sandbox3d_game_authoring* authoring,
    const char* project_root)
{
    char state_relative_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_result result;
    if (authoring == NULL || project_root == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        strlen(project_root) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
        sandbox3d_game_authoring_get_state_relative_path(
            authoring,
            state_relative_path,
            sizeof(state_relative_path)) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_script_state_store_save_file(
        authoring->play_script_state_store != NULL
            ? authoring->play_script_state_store
            : authoring->script_state_store,
        project_root,
        state_relative_path);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_game_authoring_set_project_root(authoring, project_root);
    }
    return result;
}

henka_result sandbox3d_game_authoring_load_play_state(
    sandbox3d_game_authoring* authoring,
    const char* project_root)
{
    char state_relative_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_result result;
    if (authoring == NULL || project_root == NULL ||
        sandbox3d_game_authoring_is_play_locked(authoring) ||
        strlen(project_root) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
        sandbox3d_game_authoring_get_state_relative_path(
            authoring,
            state_relative_path,
            sizeof(state_relative_path)) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_script_state_store_load_file(
        authoring->script_state_store,
        project_root,
        state_relative_path);
    if (result == HENKA_SUCCESS)
    {
        henka_script_state_store_destroy(authoring->play_script_state_store);
        authoring->play_script_state_store = NULL;
        result = sandbox3d_game_authoring_set_project_root(authoring, project_root);
    }
    return result;
}

/* Standalone restart uses the same private stores, without exposing raw
 * mutable pointers or writing an editor .hstate sidecar. */
henka_result sandbox3d_game_authoring_load_restart_checkpoint(
    sandbox3d_game_authoring* authoring,const char* user_root,const char* slot,
    const char* project_id,const char* canonical_scene,bool* present)
{
    if (!present) return HENKA_ERROR_INVALID_ARGUMENT;
    *present=false;
    bool equal=false;
    if (!authoring || sandbox3d_game_authoring_is_play_locked(authoring) ||
        authoring->play_script_state_store)
        return HENKA_ERROR_INVALID_STATE;
    henka_result result=sandbox3d_project_path_equal(authoring->relative_path,canonical_scene,&equal);
    if (result==HENKA_SUCCESS && !equal) result=HENKA_ERROR_INVALID_ARGUMENT;
    henka_script_state_store* candidate=NULL;
    bool found=false;
    if(result==HENKA_SUCCESS)result=henka_script_state_store_clone(authoring->script_state_store,&candidate);
    if(result==HENKA_SUCCESS)result=henka_script_state_checkpoint_load(
        candidate,user_root,slot,project_id,canonical_scene,&found);
    if(result==HENKA_SUCCESS&&found)result=sandbox3d_play_validate_weather_checkpoint(
        authoring->document,authoring->project_root,candidate);
    if(result==HENKA_SUCCESS&&found)
    {
        result=henka_script_state_store_commit_candidate(authoring->script_state_store,candidate);
        if(result==HENKA_SUCCESS)*present=true;
    }
    henka_script_state_store_destroy(candidate);
    return result;
}

henka_result sandbox3d_game_authoring_save_restart_checkpoint(
    sandbox3d_game_authoring* authoring,const char* user_root,const char* slot,
    const char* project_id,const char* canonical_scene)
{
    if (!authoring || sandbox3d_game_authoring_is_play_locked(authoring) ||
        !authoring->play_checkpoint_ready || !authoring->play_script_state_store)
        return HENKA_ERROR_INVALID_STATE;
    bool equal=false;
    henka_result result=sandbox3d_project_path_equal(authoring->relative_path,canonical_scene,&equal);
    if (result==HENKA_SUCCESS && !equal) result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS)
        result=sandbox3d_project_path_equal(authoring->play_checkpoint_scene,canonical_scene,&equal);
    if (result==HENKA_SUCCESS && !equal) result=HENKA_ERROR_INVALID_ARGUMENT;
    if(result==HENKA_SUCCESS)result=sandbox3d_play_validate_weather_checkpoint(
        authoring->document,authoring->project_root,authoring->play_script_state_store);
    if (result==HENKA_SUCCESS) result=henka_script_state_checkpoint_save(
        authoring->play_script_state_store,user_root,slot,project_id,canonical_scene);
    return result;
}

henka_result sandbox3d_game_authoring_read_runtime_manifest(
    const sandbox3d_game_authoring* authoring,henka_settings** out)
{
    if (!out || *out || !authoring || !authoring->relative_path[0]) return HENKA_ERROR_INVALID_ARGUMENT;
    bool exists=false;
    henka_result result=sandbox3d_game_authoring_load_project_manifest_candidate(
        authoring->project_root,authoring->relative_path,out,&exists);
    if (result==HENKA_SUCCESS && !exists)
    { henka_settings_destroy(*out);*out=NULL;result=HENKA_ERROR_INVALID_STATE; }
    return result;
}

henka_result sandbox3d_game_authoring_validate_runtime_scope(
    const henka_settings* scope,const char* root,henka_scene_document_id* out_player)
{
    if (!scope || !out_player) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_player=HENKA_INVALID_SCENE_DOCUMENT_ID;
    float eye=0.0f;
    henka_result result=sandbox3d_game_authoring_read_player_binding(scope,out_player,&eye);
    if (result==HENKA_SUCCESS && !*out_player) result=HENKA_ERROR_INVALID_ARGUMENT;
    size_t count=0U;
    if (result==HENKA_SUCCESS) result=sandbox3d_game_authoring_count_dialogue_bindings(scope,root,&count);
    for (size_t i=0U;result==HENKA_SUCCESS && i<henka_settings_get_entry_count(scope);++i)
    {
        const char *key=NULL,*value=NULL;
        henka_scene_document_id id=0U;
        result=henka_settings_get_entry_at(scope,i,&key,&value);
        if (result==HENKA_SUCCESS) result=sandbox3d_game_authoring_dialogue_key(key,&id);
        if (result==HENKA_SUCCESS && !id && strcmp(key,"player_mode") &&
            strcmp(key,"player_controller_id") && strcmp(key,"player_eye_height"))
            result=HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result!=HENKA_SUCCESS) *out_player=HENKA_INVALID_SCENE_DOCUMENT_ID;
    return result;
}

henka_result sandbox3d_game_authoring_configure_runtime_scope(
    sandbox3d_game_authoring* authoring,const henka_settings* scope)
{
    if (!authoring || authoring->runtime_scope || authoring->play_script_state_store ||
        sandbox3d_game_authoring_is_play_locked(authoring)) return HENKA_ERROR_INVALID_STATE;
    henka_scene_document_id player=0U;
    const henka_result result=sandbox3d_game_authoring_validate_runtime_scope(scope,authoring->project_root,&player);
    if (result!=HENKA_SUCCESS) return result;
    henka_scene_document_object object;
    if (henka_scene_document_get_object(authoring->document,player,&object)!=HENKA_SUCCESS ||
        !object.character_controller.enabled || object.parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID)
        return HENKA_ERROR_INVALID_ARGUMENT;
    authoring->runtime_scope=scope;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_configure_project_state(sandbox3d_game_authoring* authoring,
    henka_script_state_store* store,const henka_script_project_state_grant* grants,size_t count)
{
    if (!authoring || !authoring->runtime_scope || authoring->project_state_store || !store ||
        store==authoring->script_state_store || authoring->play_script_state_store ||
        sandbox3d_game_authoring_is_play_locked(authoring))
        return HENKA_ERROR_INVALID_STATE;
    henka_result result=henka_script_project_state_validate_grants(grants,count);
    for (size_t i=0U;result==HENKA_SUCCESS && i<count;++i)
    {
        henka_scene_document_behavior behavior;
        result=henka_scene_document_get_behavior(authoring->document,grants[i].requester.entity_id,
            grants[i].requester.behavior_id,&behavior);
        if (result==HENKA_SUCCESS && (!behavior.enabled || behavior.language!=HENKA_SCRIPT_LANGUAGE_LUA))
            result=HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result==HENKA_SUCCESS)
    {
        authoring->project_state_store=store;authoring->project_grants=grants;authoring->project_grant_count=count;
    }
    return result;
}

henka_result sandbox3d_game_authoring_configure_door_states(sandbox3d_game_authoring* authoring,
    const sandbox3d_door_state_binding* bindings,size_t count)
{
    if(!authoring||!authoring->runtime_scope||!authoring->project_state_store||
        authoring->door_states||authoring->play_script_state_store||
        sandbox3d_game_authoring_is_play_locked(authoring)||(count&&!bindings))
        return HENKA_ERROR_INVALID_STATE;
    const henka_result r=sandbox3d_door_states_validate(authoring->document,
        authoring->project_state_store,authoring->project_grants,authoring->project_grant_count,bindings,count);
    if(r!=HENKA_SUCCESS)return r;
    authoring->door_states=bindings;authoring->door_state_count=count;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_progress_scene_matches(
    const sandbox3d_game_authoring* authoring,const char* scene)
{
    if (!authoring || !authoring->runtime_scope || !scene) return HENKA_ERROR_INVALID_ARGUMENT;
    bool equal=false;
    const henka_result result=sandbox3d_project_path_equal(authoring->relative_path,scene,&equal);
    return result==HENKA_SUCCESS && !equal ? HENKA_ERROR_INVALID_ARGUMENT : result;
}

henka_result sandbox3d_game_authoring_restore_progress_snapshot(
    sandbox3d_game_authoring* authoring,const henka_script_progress* progress,const char* scene,bool* present)
{
    if (!present) return HENKA_ERROR_INVALID_ARGUMENT;
    *present=false;
    henka_result result=sandbox3d_game_authoring_progress_scene_matches(authoring,scene);
    if (result!=HENKA_SUCCESS) return result;
    if (sandbox3d_game_authoring_is_play_locked(authoring) || authoring->play_script_state_store)
        return HENKA_ERROR_INVALID_STATE;
    henka_script_state_store* snapshot=NULL;
    result=henka_script_progress_clone_scene(progress,scene,&snapshot,present);
    if(result==HENKA_SUCCESS&&*present)result=sandbox3d_play_validate_weather_checkpoint(
        authoring->document,authoring->project_root,snapshot);
    if(result==HENKA_SUCCESS&&*present)
    {henka_script_state_store_destroy(authoring->script_state_store);authoring->script_state_store=snapshot;}
    else {henka_script_state_store_destroy(snapshot);*present=false;}
    return result;
}

henka_result sandbox3d_game_authoring_stage_progress_snapshot(
    const sandbox3d_game_authoring* authoring,henka_script_progress* progress,const char* scene)
{
    henka_result result=sandbox3d_game_authoring_progress_scene_matches(authoring,scene);
    if (result!=HENKA_SUCCESS) return result;
    if (sandbox3d_game_authoring_get_play_state(authoring)!=SANDBOX3D_PLAY_SESSION_RUNNING ||
        !authoring->play_script_state_store) return HENKA_ERROR_INVALID_STATE;
    return henka_script_progress_put_scene(progress,scene,authoring->play_script_state_store);
}

henka_result sandbox3d_game_authoring_commit_progress_snapshot(
    const sandbox3d_game_authoring* authoring,henka_script_progress* progress,const char* scene)
{
    henka_result result=sandbox3d_game_authoring_progress_scene_matches(authoring,scene);
    if (result!=HENKA_SUCCESS) return result;
    if (sandbox3d_game_authoring_is_play_locked(authoring) || !authoring->play_checkpoint_ready ||
        !authoring->play_script_state_store) return HENKA_ERROR_INVALID_STATE;
    bool equal=false;
    result=sandbox3d_project_path_equal(authoring->play_checkpoint_scene,scene,&equal);
    if (result!=HENKA_SUCCESS || !equal) return result==HENKA_SUCCESS ? HENKA_ERROR_INVALID_ARGUMENT : result;
    return henka_script_progress_replace_existing_scene(progress,scene,authoring->play_script_state_store);
}

henka_result sandbox3d_game_authoring_read_live_state(
    const sandbox3d_game_authoring* authoring,henka_script_state_identity identity,uint32_t key,
    henka_script_state_value* out_value,bool* present)
{
    if (!authoring || !authoring->runtime_scope ||
        sandbox3d_game_authoring_get_play_state(authoring)!=SANDBOX3D_PLAY_SESSION_RUNNING ||
        !authoring->play_script_state_store) return HENKA_ERROR_INVALID_STATE;
    return henka_script_state_store_get(authoring->play_script_state_store,identity,key,out_value,present);
}

henka_result sandbox3d_game_authoring_validate_player_spawn(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id expected)
{
    if (!authoring || !authoring->runtime_scope || !authoring->play_session)
        return HENKA_ERROR_INVALID_STATE;
    return sandbox3d_play_session_validate_player_spawn(authoring->play_session,expected);
}

henka_result sandbox3d_game_authoring_set_script_state_value(
    sandbox3d_game_authoring* authoring,
    henka_script_state_identity identity,
    uint32_t key,
    henka_script_state_value value)
{
    if (authoring == NULL || sandbox3d_game_authoring_is_play_locked(authoring))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_script_state_store_set(
        authoring->script_state_store, identity, key, value);
}

henka_result sandbox3d_game_authoring_get_script_state_value(
    const sandbox3d_game_authoring* authoring,
    henka_script_state_identity identity,
    uint32_t key,
    henka_script_state_value* out_value,
    bool* out_present)
{
    if (authoring == NULL || sandbox3d_game_authoring_is_play_locked(authoring))
    {
        if (out_value != NULL)
        {
            *out_value = (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_NONE};
        }
        if (out_present != NULL)
        {
            *out_present = false;
        }
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_script_state_store_get(
        authoring->script_state_store,
        identity,
        key,
        out_value,
        out_present);
}

const char* sandbox3d_game_authoring_get_relative_path(
    const sandbox3d_game_authoring* authoring)
{
    return authoring == NULL ? NULL : authoring->relative_path;
}

henka_result sandbox3d_game_authoring_get_weather_binding(const sandbox3d_game_authoring* authoring,
    henka_scene_document_weather_binding* out_binding)
{
    if(!authoring) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_scene_document_get_weather_binding(authoring->document,out_binding);
}

henka_result sandbox3d_game_authoring_bind_weather(sandbox3d_game_authoring* authoring,
    const char* project_root,const char* asset_path,uint64_t initial_tick)
{
    if(!authoring||!project_root||!asset_path||!authoring->scene||
        sandbox3d_game_authoring_is_play_locked(authoring))
        return HENKA_ERROR_INVALID_STATE;
    if(authoring->project_root[0]&&strcmp(authoring->project_root,".")!=0&&strcmp(authoring->project_root,project_root)!=0)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_document* candidate=NULL;
    henka_result r=henka_scene_document_create(&candidate);
    if(r==HENKA_SUCCESS) r=henka_scene_document_copy(candidate,authoring->document);
    if(r==HENKA_SUCCESS&&asset_path[0])
        r=sandbox3d_game_authoring_sync_document_environment(candidate,authoring->scene);
    if(r==HENKA_SUCCESS) r=henka_scene_document_bind_weather(candidate,project_root,asset_path,initial_tick);
    if(r==HENKA_SUCCESS&&asset_path[0])
    {
        henka_scene_environment_desc environment;
        henka_scene_weather_state sample;
        r=henka_scene_document_get_environment(candidate,&environment);
        if(r==HENKA_SUCCESS) r=henka_scene_document_get_precipitation(candidate,&sample.precipitation);
        if(r==HENKA_SUCCESS)
        {
            sample.clouds=environment.clouds;
            sample.aerial_perspective_density=environment.aerial_perspective_density;
            r=henka_scene_apply_weather(authoring->scene,&sample);
        }
    }
    /* Both documents are validated/live, so the existing allocation-free
     * swap commits after canonical weather publication. */
    if(r==HENKA_SUCCESS) r=henka_scene_document_swap_contents(authoring->document,candidate);
    henka_scene_document_destroy(candidate);
    return r;
}

henka_scene* sandbox3d_game_authoring_get_authoring_scene(
    const sandbox3d_game_authoring* authoring)
{
    return authoring == NULL ? NULL : authoring->scene;
}

size_t sandbox3d_game_authoring_get_play_body_count(const sandbox3d_game_authoring* authoring)
{return authoring && authoring->play_world?henka_physics_world_get_body_count(authoring->play_world):0U;}

henka_scene* sandbox3d_game_authoring_get_play_scene(
    const sandbox3d_game_authoring* authoring)
{
    return authoring == NULL ? NULL : authoring->play_scene;
}

henka_result sandbox3d_game_authoring_get_play_weather(const sandbox3d_game_authoring* authoring,
    sandbox3d_play_weather_view* out_view)
{
    if(!authoring||!out_view) return HENKA_ERROR_INVALID_ARGUMENT;
    if(!authoring->play_session) {*out_view=(sandbox3d_play_weather_view){0};return HENKA_SUCCESS;}
    return sandbox3d_play_session_get_weather_view(authoring->play_session,out_view);
}

sandbox3d_play_session_state sandbox3d_game_authoring_get_play_state(
    const sandbox3d_game_authoring* authoring)
{
    return authoring == NULL
        ? SANDBOX3D_PLAY_SESSION_FAILED
        : authoring->play_session == NULL
            ? SANDBOX3D_PLAY_SESSION_STOPPED
            : sandbox3d_play_session_get_state(authoring->play_session);
}

henka_result sandbox3d_game_authoring_get_player_eye(
    const sandbox3d_game_authoring* authoring, henka_scene_document_id* out_id, henka_vec3* out_eye)
{
    if (!authoring || !authoring->play_session)
    {
        if (out_id) *out_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
        return HENKA_ERROR_INVALID_STATE;
    }
    return sandbox3d_play_session_get_player_eye(authoring->play_session,out_id,out_eye);
}

/* The same activation path is used by explicit Play commands and opt-in
 * persisted startup clips, before the candidate session runs callbacks. */
static henka_result sandbox3d_game_authoring_publish_native_clip(
    sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,
    sandbox3d_native_scene_metadata* decoded,size_t slot,henka_skeletal_playback mode);

static henka_result sandbox3d_game_authoring_prepare_startup_clips(sandbox3d_game_authoring* authoring)
{
    henka_result r=HENKA_SUCCESS;
    for(size_t i=0U;r==HENKA_SUCCESS && i<authoring->binding_count;++i)
    {
        henka_scene_document_object object;
        r=henka_scene_document_get_object(authoring->document,authoring->bindings[i].document_id,&object);
        if(r!=HENKA_SUCCESS || !object.source.native_metadata_path[0] ||
            sandbox3d_assembly_projection_root(&authoring->assembly,object.id))continue;
        sandbox3d_native_scene_metadata decoded={0};
        henka_settings* metadata=NULL;
        r=sandbox3d_scene_metadata_load_mesh_mode(NULL,authoring->project_root,&object,&metadata,&decoded,true);
        if(r==HENKA_SUCCESS && decoded.startup_clip_enabled)
            r=sandbox3d_game_authoring_publish_native_clip(authoring,object.id,&decoded,
                decoded.startup_clip_slot,decoded.startup_clip_mode);
        sandbox3d_scene_metadata_destroy(&decoded);
        henka_settings_destroy(metadata);
    }
    return r;
}

henka_result sandbox3d_game_authoring_configure_billiards(sandbox3d_game_authoring* a,
    const sandbox3d_billiards_binding* binding)
{
    if(!a||!a->runtime_scope||a->billiards_binding.table||a->play_script_state_store||
        sandbox3d_game_authoring_is_play_locked(a))return HENKA_ERROR_INVALID_STATE;
    const henka_result r=sandbox3d_billiards_validate_binding(a->document,binding);
    if(r==HENKA_SUCCESS)a->billiards_binding=*binding;
    return r;
}
henka_result sandbox3d_game_authoring_billiards_open(sandbox3d_game_authoring* a,henka_ray ray,henka_scene_document_id actor)
{return a?sandbox3d_play_session_billiards_open(a->play_session,ray,actor):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_billiards_close(sandbox3d_game_authoring* a)
{return a?sandbox3d_play_session_billiards_close(a->play_session):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_billiards_get_view(const sandbox3d_game_authoring* a,sandbox3d_billiards_view* view)
{return sandbox3d_play_session_billiards_get_view(a?a->play_session:NULL,view);}
henka_result sandbox3d_game_authoring_billiards_shoot(sandbox3d_game_authoring* a,henka_vec3 d,float power)
{return a?sandbox3d_play_session_billiards_shoot(a->play_session,d,power):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_billiards_respot(sandbox3d_game_authoring* a)
{return a?sandbox3d_play_session_billiards_respot(a->play_session):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_billiards_new_rack(sandbox3d_game_authoring* a)
{return a?sandbox3d_play_session_billiards_new_rack(a->play_session):HENKA_ERROR_INVALID_ARGUMENT;}


henka_result sandbox3d_game_authoring_configure_air_hockey(sandbox3d_game_authoring* a,
    const sandbox3d_air_hockey_binding* b)
{
    if(!a||!a->runtime_scope||a->air_hockey_binding.table||a->play_script_state_store||
        sandbox3d_game_authoring_is_play_locked(a))return HENKA_ERROR_INVALID_STATE;
    const henka_result r=sandbox3d_air_hockey_validate_binding(a->document,b);
    if(r==HENKA_SUCCESS)a->air_hockey_binding=*b;
    return r;
}
henka_result sandbox3d_game_authoring_air_hockey_open(sandbox3d_game_authoring* a,henka_ray ray,henka_scene_document_id actor)
{return a?sandbox3d_play_session_air_hockey_open(a->play_session,ray,actor):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_air_hockey_close(sandbox3d_game_authoring* a)
{return a?sandbox3d_play_session_air_hockey_close(a->play_session):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_air_hockey_input(sandbox3d_game_authoring* a,henka_vec2 d)
{return a?sandbox3d_play_session_air_hockey_input(a->play_session,d):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_air_hockey_reset(sandbox3d_game_authoring* a)
{return a?sandbox3d_play_session_air_hockey_reset(a->play_session):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_air_hockey_get_view(const sandbox3d_game_authoring* a,sandbox3d_air_hockey_view* out)
{return sandbox3d_play_session_air_hockey_get_view(a?a->play_session:NULL,out);}

henka_result sandbox3d_game_authoring_configure_foosball(sandbox3d_game_authoring* a,const sandbox3d_foosball_binding* b)
{
    if(!a||!a->runtime_scope||a->foosball_binding.table||a->play_script_state_store||
        sandbox3d_game_authoring_is_play_locked(a))return HENKA_ERROR_INVALID_STATE;
    const henka_result r=sandbox3d_foosball_validate_binding(a->document,b);
    if(r==HENKA_SUCCESS)a->foosball_binding=*b;
    return r;
}
henka_result sandbox3d_game_authoring_foosball_open(sandbox3d_game_authoring* a,henka_ray ray,henka_scene_document_id actor)
{return a?sandbox3d_play_session_foosball_open(a->play_session,ray,actor):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_foosball_close(sandbox3d_game_authoring* a)
{return a?sandbox3d_play_session_foosball_close(a->play_session):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_foosball_input(sandbox3d_game_authoring* a,unsigned row,henka_vec2 d)
{return a?sandbox3d_play_session_foosball_input(a->play_session,row,d):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_foosball_serve(sandbox3d_game_authoring* a)
{return a?sandbox3d_play_session_foosball_serve(a->play_session):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_foosball_reset(sandbox3d_game_authoring* a)
{return a?sandbox3d_play_session_foosball_reset(a->play_session):HENKA_ERROR_INVALID_ARGUMENT;}
henka_result sandbox3d_game_authoring_foosball_get_view(const sandbox3d_game_authoring* a,sandbox3d_foosball_view* out)
{return sandbox3d_play_session_foosball_get_view(a?a->play_session:NULL,out);}
henka_result sandbox3d_game_authoring_start_play(
    sandbox3d_game_authoring* authoring)
{
    sandbox3d_play_session* play_session = NULL;
    henka_script_state_store* play_script_state_store = NULL;
    henka_result result;
    size_t index;

    if (authoring == NULL || sandbox3d_game_authoring_get_play_state(authoring) !=
        SANDBOX3D_PLAY_SESSION_STOPPED || authoring->play_scene != NULL ||
        authoring->play_bridge != NULL || authoring->play_session != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result=sandbox3d_assembly_projection_reverify(&authoring->assembly,authoring->document,authoring->project_root);
    if (result!=HENKA_SUCCESS) return result;
    for (size_t i=0U;i<authoring->binding_count;++i)
        if (sandbox3d_assembly_projection_child(&authoring->assembly,authoring->bindings[i].document_id) &&
            henka_scene_is_entity_renderer_enabled(authoring->scene,authoring->bindings[i].entity))
            return HENKA_ERROR_INVALID_STATE;
    authoring->play_checkpoint_ready=false;
    result = henka_script_state_store_clone(
        authoring->script_state_store,
        &play_script_state_store);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_clone(authoring->scene, &authoring->play_scene);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_scene_document_bridge_create(
            authoring->document,
            authoring->play_scene,
            &authoring->play_bridge);
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_scene_document_bridge_set_project_assets(
            authoring->play_bridge, authoring->project_assets, authoring->project_root);
        }
    }
    if (result==HENKA_SUCCESS) result=sandbox3d_scene_document_bridge_set_assembly_projection(
        authoring->play_bridge,&authoring->assembly);
    for (index = 0U; result == HENKA_SUCCESS && index < authoring->binding_count; ++index)
    {
        result = sandbox3d_scene_document_bridge_bind(
            authoring->play_bridge,
            authoring->bindings[index].document_id,
            authoring->bindings[index].entity);
    }
    if(result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_prepare_startup_clips(authoring);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_play_session_create_with_project_root(
            authoring->play_bridge,
            authoring->play_world,
            authoring->project_root,
            &play_session);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_play_session_set_script_state_store(
            play_session,
            play_script_state_store);
    }
    if (result==HENKA_SUCCESS && authoring->project_state_store)
        result=sandbox3d_play_session_set_project_state(play_session,authoring->project_state_store,
            authoring->project_grants,authoring->project_grant_count);
    if(result==HENKA_SUCCESS&&authoring->door_state_count)
        result=sandbox3d_play_session_set_door_states(play_session,authoring->door_states,authoring->door_state_count);
    if(result==HENKA_SUCCESS&&authoring->billiards_binding.table)
        result=sandbox3d_play_session_set_billiards(play_session,&authoring->billiards_binding);
    if(result==HENKA_SUCCESS&&authoring->air_hockey_binding.table)
        result=sandbox3d_play_session_set_air_hockey(play_session,&authoring->air_hockey_binding);
    if(result==HENKA_SUCCESS&&authoring->foosball_binding.table)
        result=sandbox3d_play_session_set_foosball(play_session,&authoring->foosball_binding);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_play_session_set_audio_system(
            play_session,
            authoring->audio_system);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_play_session_set_audio_asset_manager(
            play_session,
            authoring->audio_asset_manager);
    }
    if (result == HENKA_SUCCESS && authoring->play_observer_position_valid)
    {
        result = sandbox3d_play_session_set_input_context_with_stick(
            play_session,
            authoring->play_input_query,
            authoring->play_input_user_data,
            authoring->play_observer_position,authoring->play_movement_stick,authoring->play_gamepad_jump);
    }
    if (result==HENKA_SUCCESS && authoring->runtime_scope)
    {
        henka_scene_document_id player_id=0U;
        float eye_height=0.0f;
        result=sandbox3d_game_authoring_read_player_binding(authoring->runtime_scope,&player_id,&eye_height);
        if (result==HENKA_SUCCESS)
            result=sandbox3d_play_session_set_player_controller(play_session,player_id,eye_height);
    }
    else if (result == HENKA_SUCCESS && authoring->relative_path[0])
    {
        henka_settings* manifest = NULL;
        bool exists = false;
        result = sandbox3d_game_authoring_load_project_manifest_candidate(
            authoring->project_root, authoring->relative_path, &manifest, &exists);
        bool startup_scene_matches = false;
        if (result == HENKA_SUCCESS)
            result = sandbox3d_project_path_equal(authoring->relative_path,
                henka_settings_get_string(manifest,"startup_scene",""),&startup_scene_matches);
        if (result == HENKA_SUCCESS && startup_scene_matches)
        {
            henka_scene_document_id player_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
            float eye_height = 0.0f;
            result = sandbox3d_game_authoring_read_player_binding(manifest,&player_id,&eye_height);
            if (result == HENKA_SUCCESS)
                result = sandbox3d_play_session_set_player_controller(play_session,player_id,eye_height);
        }
        henka_settings_destroy(manifest);
    }
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_play_session_start(play_session);
        for (size_t i=0;i<authoring->native_play_count && result==HENKA_SUCCESS;++i)
        {
            sandbox3d_native_play_animation* e=&authoring->native_play[i];
            if (e->gait.fade_ms)
                result=sandbox3d_play_session_bind_stride(play_session,e->document_id,&e->motion.clock);
        }
    }
    if (result != HENKA_SUCCESS)
    {
        sandbox3d_play_session_destroy(play_session);
        sandbox3d_scene_document_bridge_destroy(authoring->play_bridge);
        henka_scene_destroy(authoring->play_scene);
        sandbox3d_game_authoring_clear_native_play(authoring);
        henka_script_state_store_destroy(play_script_state_store);
        authoring->play_bridge = NULL;
        authoring->play_scene = NULL;
        return result;
    }
    henka_script_state_store_destroy(authoring->play_script_state_store);
    authoring->play_script_state_store = play_script_state_store;
    memcpy(authoring->play_checkpoint_scene,authoring->relative_path,strlen(authoring->relative_path)+1U);
    authoring->play_session = play_session;
    authoring->pending_ticks = 0.0;
    authoring->tick_compensation = 0.0;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_set_audio_system(
    sandbox3d_game_authoring* authoring,
    henka_audio_system* audio_system)
{
    if (authoring == NULL ||
        sandbox3d_game_authoring_get_play_state(authoring) !=
            SANDBOX3D_PLAY_SESSION_STOPPED)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    authoring->audio_system = audio_system;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_set_audio_asset_manager(
    sandbox3d_game_authoring* authoring,
    henka_asset_manager* asset_manager)
{
    if (authoring == NULL ||
        sandbox3d_game_authoring_get_play_state(authoring) !=
            SANDBOX3D_PLAY_SESSION_STOPPED)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    authoring->audio_asset_manager = asset_manager;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_set_play_input_context(
    sandbox3d_game_authoring* authoring,
    sandbox3d_game_authoring_input_query input_query,
    void* input_user_data,
    henka_vec3 observer_position)
{
    return sandbox3d_game_authoring_set_play_input_context_with_stick(authoring,input_query,input_user_data,
        observer_position,(henka_vec2){0.0f,0.0f},false);
}

henka_result sandbox3d_game_authoring_set_play_input_context_with_stick(
    sandbox3d_game_authoring* authoring,
    sandbox3d_game_authoring_input_query input_query,
    void* input_user_data,
    henka_vec3 observer_position, henka_vec2 movement_stick, bool gamepad_jump)
{
    if (authoring == NULL ||
        !isfinite(movement_stick.x) || !isfinite(movement_stick.y) ||
        hypot((double)movement_stick.x,(double)movement_stick.y)>1.000001 ||
        !isfinite(observer_position.x) ||
        !isfinite(observer_position.y) ||
        !isfinite(observer_position.z))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    authoring->play_movement_stick = movement_stick;
    authoring->play_gamepad_jump = gamepad_jump;
    authoring->play_input_query = input_query;
    authoring->play_input_user_data = input_user_data;
    authoring->play_observer_position = observer_position;
    authoring->play_observer_position_valid = true;
    if (authoring->play_session != NULL)
    {
        return sandbox3d_play_session_set_input_context_with_stick(
            authoring->play_session,
            input_query,
            input_user_data,
            observer_position,movement_stick,gamepad_jump);
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_pause_play(
    sandbox3d_game_authoring* authoring)
{
    return authoring == NULL
        ? HENKA_ERROR_INVALID_ARGUMENT
        : authoring->play_session == NULL
            ? HENKA_ERROR_INVALID_ARGUMENT
            : sandbox3d_play_session_pause(authoring->play_session);
}

henka_result sandbox3d_game_authoring_resume_play(
    sandbox3d_game_authoring* authoring)
{
    return authoring == NULL
        ? HENKA_ERROR_INVALID_ARGUMENT
        : authoring->play_session == NULL
            ? HENKA_ERROR_INVALID_ARGUMENT
            : sandbox3d_play_session_resume(authoring->play_session);
}

void sandbox3d_game_authoring_destroy_dialogue_bindings(
    sandbox3d_game_dialogue_binding* bindings,size_t count)
{
    if (!bindings) return;
    for (size_t i=0U;i<count;++i)
    {
        henka_dialogue_destroy(bindings[i].dialogue);
        henka_free(bindings[i].choice_gate_context);
    }
    henka_free(bindings);
}

static henka_result sandbox3d_game_authoring_create_dialogue_binding(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id id,const char* path,
    bool automatic_only,sandbox3d_game_dialogue_binding* binding)
{
    henka_scene_document_object object;
    if(!authoring || !binding || !id || !path ||
        henka_scene_document_get_object(authoring->document,id,&object)!=HENKA_SUCCESS ||
        object.interaction.enabled==automatic_only) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_dialogue_asset* asset=NULL;
    henka_result result=henka_dialogue_asset_load_file(authoring->project_root,path,&asset);
    if(result==HENKA_SUCCESS)
        result=henka_dialogue_create(henka_dialogue_asset_get_graph(asset),&binding->dialogue);
    henka_dialogue_asset_destroy(asset);
    if(result==HENKA_SUCCESS)
    {
        binding->document_id=id;
        binding->automatic_only=automatic_only;
    }
    return result;
}

henka_result sandbox3d_game_authoring_append_automatic_dialogue(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id target_id,const char* graph_path,
    sandbox3d_game_dialogue_binding** bindings,size_t* count)
{
    if(!bindings || !count || (*count && !*bindings) || *count>=SIZE_MAX/sizeof(**bindings))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0U;i<*count;++i)
        if((*bindings)[i].document_id==target_id) return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_game_dialogue_binding candidate={0};
    henka_result result=sandbox3d_game_authoring_create_dialogue_binding(authoring,target_id,graph_path,true,&candidate);
    if(result!=HENKA_SUCCESS) return result;
    sandbox3d_game_dialogue_binding* next=henka_realloc(*bindings,(*count+1U)*sizeof(*next));
    if(!next) {henka_dialogue_destroy(candidate.dialogue);return HENKA_ERROR_OUT_OF_MEMORY;}
    *bindings=next;next[(*count)++]=candidate;
    return HENKA_SUCCESS;
}

static henka_result sandbox3d_game_authoring_load_dialogue_settings(
    const sandbox3d_game_authoring* authoring,const henka_settings* settings,
    sandbox3d_game_dialogue_binding** out_bindings,size_t* out_count)
{
    size_t count=0U,loaded=0U;
    sandbox3d_game_dialogue_binding* bindings=NULL;
    henka_result result=sandbox3d_game_authoring_count_dialogue_bindings(settings,authoring->project_root,&count);
    if(result==HENKA_SUCCESS && count)
    {
        if(count>SIZE_MAX/sizeof(*bindings)) result=HENKA_ERROR_LIMIT;
        else
        {
            bindings=henka_calloc(count,sizeof(*bindings));
            if(!bindings) result=HENKA_ERROR_OUT_OF_MEMORY;
        }
    }
    if (result==HENKA_SUCCESS && count)
        for (size_t i=0U;i<henka_settings_get_entry_count(settings) && result==HENKA_SUCCESS;++i)
        {
            const char* key=NULL;
            const char* value=NULL;
            henka_scene_document_id id=HENKA_INVALID_SCENE_DOCUMENT_ID;
            result=henka_settings_get_entry_at(settings,i,&key,&value);
            if (result==HENKA_SUCCESS) result=sandbox3d_game_authoring_dialogue_key(key,&id);
            if (result!=HENKA_SUCCESS || id==HENKA_INVALID_SCENE_DOCUMENT_ID) continue;
            result=sandbox3d_game_authoring_create_dialogue_binding(authoring,id,value,false,&bindings[loaded]);
            if(result==HENKA_SUCCESS) ++loaded;
        }
    if (result==HENKA_SUCCESS && loaded!=count) result=HENKA_ERROR_INVALID_STATE;
    if (result==HENKA_SUCCESS)
    {
        *out_bindings=bindings;
        *out_count=count;
        bindings=NULL;
    }
    sandbox3d_game_authoring_destroy_dialogue_bindings(bindings,loaded);
    return result;
}

henka_result sandbox3d_game_authoring_load_dialogue_bindings(
    const sandbox3d_game_authoring* authoring,
    sandbox3d_game_dialogue_binding** out_bindings,size_t* out_count)
{
    if (!authoring || !out_bindings || *out_bindings || !out_count || *out_count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (authoring->runtime_scope)
        return sandbox3d_game_authoring_load_dialogue_settings(authoring,authoring->runtime_scope,out_bindings,out_count);
    if (!authoring->relative_path[0]) return HENKA_SUCCESS;
    henka_settings* manifest=NULL;
    bool exists=false,same_path=false;
    size_t count=0U;
    henka_result result=sandbox3d_game_authoring_load_project_manifest_candidate(
        authoring->project_root,authoring->relative_path,&manifest,&exists);
    if(result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_count_dialogue_bindings(manifest,authoring->project_root,&count);
    if(result==HENKA_SUCCESS && count)
    {
        result=sandbox3d_project_path_equal(authoring->relative_path,
            henka_settings_get_string(manifest,"startup_scene",""),&same_path);
        if(result==HENKA_SUCCESS && !same_path) result=HENKA_ERROR_INVALID_STATE;
    }
    if(result==HENKA_SUCCESS)
        result=sandbox3d_game_authoring_load_dialogue_settings(authoring,manifest,out_bindings,out_count);
    henka_settings_destroy(manifest);
    return result;
}

henka_result sandbox3d_game_authoring_load_dialogue_bindings_preview(
    const sandbox3d_game_authoring* authoring,
    sandbox3d_game_dialogue_binding** out_bindings,size_t* out_count)
{
    if(!authoring || !out_bindings || *out_bindings || !out_count || *out_count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    /* The effective project-setting namespace is startup-scoped. An editor
     * playing an unrelated scene must not reinterpret its document IDs. */
    if(!sandbox3d_game_authoring_is_startup_document(authoring)) return HENKA_SUCCESS;
    return sandbox3d_game_authoring_load_dialogue_settings(authoring,
        sandbox3d_game_authoring_effective_dialogue_settings(authoring),out_bindings,out_count);
}

henka_result sandbox3d_game_authoring_dispatch_dialogue(
    sandbox3d_game_authoring* authoring,sandbox3d_game_dialogue_binding* binding,
    henka_scene_document_id actor_id,const henka_dialogue_event* event)
{
    if (!authoring || !binding || !binding->dialogue) return HENKA_ERROR_INVALID_ARGUMENT;
    return sandbox3d_play_session_dispatch_dialogue(authoring->play_session,binding->document_id,
        actor_id,binding->dialogue,event,&binding->delivered_revision);
}

henka_result sandbox3d_game_authoring_try_automatic_dialogue(
    sandbox3d_game_authoring* authoring,sandbox3d_game_dialogue_binding* binding,
    henka_scene_document_id actor_id,const henka_automatic_dialogue_trigger* trigger,henka_dialogue_event* out_event)
{
    if(!authoring || !binding || !binding->automatic_only || !binding->dialogue)
        return HENKA_ERROR_INVALID_ARGUMENT;
    return sandbox3d_play_session_try_automatic_dialogue(authoring->play_session,binding->document_id,actor_id,
        binding->dialogue,&binding->delivered_revision,trigger,out_event);
}

henka_result sandbox3d_game_authoring_query_interaction(
    const sandbox3d_game_authoring* authoring, henka_ray ray,
    henka_scene_document_id actor_id, sandbox3d_play_interaction_target* out_target)
{
    return sandbox3d_play_session_query_interaction(
        authoring == NULL ? NULL : authoring->play_session,ray,actor_id,out_target);
}

henka_result sandbox3d_game_authoring_query_available_interaction(
    const sandbox3d_game_authoring* authoring,henka_ray ray,
    henka_scene_document_id actor_id,sandbox3d_play_interaction_target* out_target)
{
    return sandbox3d_play_session_query_available_interaction(
        authoring ? authoring->play_session : NULL,ray,actor_id,out_target);
}

henka_result sandbox3d_game_authoring_interact(
    sandbox3d_game_authoring* authoring, henka_ray ray,
    henka_scene_document_id actor_id, sandbox3d_play_interaction_target* out_target)
{
    return sandbox3d_play_session_interact(
        authoring == NULL ? NULL : authoring->play_session,ray,actor_id,out_target);
}

static henka_result sandbox3d_game_authoring_publish_native_clip(
    sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,
    sandbox3d_native_scene_metadata* decoded,size_t slot,henka_skeletal_playback mode)
{
    if(!authoring || !authoring->play_scene || !authoring->play_bridge ||
        !authoring->project_engine || !decoded || !decoded->binding ||
        slot>=decoded->slots || !decoded->clips[slot] ||
        mode<HENKA_SKELETAL_CLAMP || mode>HENKA_SKELETAL_PING_PONG)
        return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_native_play_animation candidate={0};
    henka_scene_geometry_change change={0};
    henka_result r=sandbox3d_scene_document_bridge_get_entity(authoring->play_bridge,document_id,&candidate.entity);
    if(r==HENKA_SUCCESS && !henka_scene_is_entity_valid(authoring->play_scene,candidate.entity))
        r=HENKA_ERROR_INVALID_ARGUMENT;

    size_t position=0U;
    while (position<authoring->native_play_count &&
        authoring->native_play[position].entity<candidate.entity) ++position;
    const bool replacing=position<authoring->native_play_count &&
        authoring->native_play[position].entity==candidate.entity;
    if (r==HENKA_SUCCESS && !replacing)
        r=sandbox3d_native_play_reserve(authoring,authoring->native_play_count+1U);
    if (r==HENKA_SUCCESS)
    {
        candidate.document_id=document_id;candidate.slot=slot;
        if (!authoring->play_session) candidate.gait=decoded->gait;
        candidate.binding=decoded->binding;decoded->binding=NULL;
        candidate.clips=decoded->clips;
        candidate.clip_count=decoded->slots;
        decoded->clips=NULL;
        decoded->slots=0U;
        r=henka_skeletal_player_start(&candidate.player,candidate.clips[slot],mode,0U,true,&candidate.scratch);
    }
    if (r==HENKA_SUCCESS)
        r=henka_skeleton_evaluate(henka_skin_binding_get_skeleton(candidate.binding),
            &candidate.scratch,&candidate.candidate_palette);
    if (r==HENKA_SUCCESS)
        r=sandbox3d_native_play_prepare_mesh(authoring->project_engine,&candidate,&change);
    if(r==HENKA_SUCCESS)r=sandbox3d_native_play_initialize_reuse(&candidate);
    if (r==HENKA_SUCCESS)
        r=henka_scene_set_geometry_batch(authoring->play_scene,&change,1U);
    if (r==HENKA_SUCCESS)
    {
        candidate.mesh=candidate.candidate_mesh;candidate.candidate_mesh=NULL;
        candidate.committed_palette=candidate.candidate_palette;
        candidate.candidate_palette=(henka_skeleton_palette){0};
        candidate.committed_bounds=change.bounds;
        if (replacing)
            sandbox3d_native_play_release(&authoring->native_play[position]);
        else
        {
            memmove(&authoring->native_play[position+1U],&authoring->native_play[position],
                (authoring->native_play_count-position)*sizeof(*authoring->native_play));
            ++authoring->native_play_count;
        }
        authoring->native_play[position]=candidate;
        candidate=(sandbox3d_native_play_animation){0};
    }
    sandbox3d_native_play_release(&candidate);
    return r;
}

henka_result sandbox3d_game_authoring_play_native_clip(
    sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,
    size_t slot,henka_skeletal_playback mode)
{
    if (!authoring || !authoring->play_scene || !authoring->play_bridge || !authoring->project_engine ||
        (sandbox3d_game_authoring_get_play_state(authoring)!=SANDBOX3D_PLAY_SESSION_RUNNING &&
         sandbox3d_game_authoring_get_play_state(authoring)!=SANDBOX3D_PLAY_SESSION_PAUSED))
        return HENKA_ERROR_INVALID_STATE;
    if (mode < HENKA_SKELETAL_CLAMP || mode > HENKA_SKELETAL_PING_PONG)
        return HENKA_ERROR_INVALID_ARGUMENT;

    sandbox3d_native_scene_metadata decoded={0};
    henka_settings* metadata=NULL;
    henka_scene_document_object object;
    henka_result r=henka_scene_document_get_object(authoring->document,document_id,&object);
    if(r==HENKA_SUCCESS)
        r=sandbox3d_scene_metadata_load(authoring->project_root,&object,&metadata,&decoded);
    if(r==HENKA_SUCCESS && (!decoded.binding || slot>=decoded.slots || !decoded.clips[slot]))
        r=HENKA_ERROR_ASSET_SOURCE;
    if(r==HENKA_SUCCESS)
        r=sandbox3d_game_authoring_publish_native_clip(authoring,document_id,&decoded,slot,mode);
    sandbox3d_scene_metadata_destroy(&decoded);
    henka_settings_destroy(metadata);
    return r;
}

henka_result sandbox3d_game_authoring_transition_native_clip(
    sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,
    size_t slot,henka_skeletal_playback mode,uint64_t fade_ms)
{
    if (!authoring || !authoring->play_scene ||
        (sandbox3d_game_authoring_get_play_state(authoring)!=SANDBOX3D_PLAY_SESSION_RUNNING &&
         sandbox3d_game_authoring_get_play_state(authoring)!=SANDBOX3D_PLAY_SESSION_PAUSED))
        return HENKA_ERROR_INVALID_STATE;
    if (!fade_ms || mode<HENKA_SKELETAL_CLAMP || mode>HENKA_SKELETAL_PING_PONG)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<authoring->native_play_count;++i)
    {
        sandbox3d_native_play_animation* entry=&authoring->native_play[i];
        if (entry->document_id!=document_id) continue;
        if (entry->gait.fade_ms) return HENKA_ERROR_INVALID_STATE;
        if (slot>=entry->clip_count || !entry->clips[slot]) return HENKA_ERROR_ASSET_SOURCE;
        henka_skeletal_player next=entry->player;
        henka_result r=henka_skeletal_player_transition(&next,entry->clips[slot],mode,0U,
            fade_ms,&entry->scratch);
        /* A finished clamp can resume only after it has a destination. */
        if (r==HENKA_SUCCESS) r=henka_skeletal_player_set_playing(&next,true);
        if (r==HENKA_SUCCESS)
        {
            entry->player=next;
            entry->incoming_slot=slot;
        }
        return r;
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

bool sandbox3d_game_authoring_observe_gait(const sandbox3d_game_authoring* authoring,
    henka_scene_document_id actor,sandbox3d_gait_observation* out)
{
    if (!out) return false;
    *out=(sandbox3d_gait_observation){0};
    if (!actor || !authoring || !authoring->play_scene) return false;
    for (size_t i=0U;i<authoring->native_play_count;++i)
    {
        const sandbox3d_native_play_animation* e=&authoring->native_play[i];
        if (e->document_id!=actor) continue;
        const sandbox3d_gait_profile* g=&e->gait;
        if (!sandbox3d_gait_uses(g,e->slot)) return false;
        const char* name=e->slot==g->idle?"idle":e->slot==g->walk?"walk":
            e->slot==g->run?"run":e->slot==g->left_turn?"turn_left":
            e->slot==g->right_turn?"turn_right":"stop";
        const sandbox3d_stride_clock* clock=&e->motion.clock;
        *out=(sandbox3d_gait_observation){name,clock->fixed_tick,clock->active_fraction,
            clock->incoming_fraction,e->motion.yaw};
        return true;
    }
    return false;
}

bool sandbox3d_game_authoring_get_native_fade(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,
    sandbox3d_native_fade* out)
{
    if (!out) return false;
    *out=(sandbox3d_native_fade){0};
    if (!authoring || !authoring->play_scene) return false;
    for (size_t i=0U;i<authoring->native_play_count;++i)
    {
        const sandbox3d_native_play_animation* entry=&authoring->native_play[i];
        if (entry->document_id!=document_id) continue;
        if (!entry->player.incoming) return false;
        out->target_slot=entry->incoming_slot;
        out->target_phase_ms=entry->player.incoming_phase;
        out->elapsed_ms=entry->player.fade_elapsed;
        out->duration_ms=entry->player.fade_duration;
        return true;
    }
    return false;
}

henka_result sandbox3d_game_authoring_get_native_clip_state(
    const sandbox3d_game_authoring* authoring,henka_scene_document_id document_id,
    size_t* out_slot,uint64_t* out_phase,bool* out_playing)
{
    if (!out_slot || !out_phase || !out_playing) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_slot=0U;*out_phase=0U;*out_playing=false;
    if (!authoring || !authoring->play_scene) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0U;i<authoring->native_play_count;++i)
    {
        const sandbox3d_native_play_animation* entry=&authoring->native_play[i];
        if (entry->document_id!=document_id) continue;
        *out_slot=entry->slot;*out_phase=entry->player.active_phase;
        *out_playing=entry->player.playing;
        return HENKA_SUCCESS;
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_result sandbox3d_game_authoring_tick_native_play(
    sandbox3d_game_authoring* authoring,bool manual)
{
    if (!authoring || !authoring->play_session ||
        sandbox3d_game_authoring_get_play_state(authoring)!=(manual?
            SANDBOX3D_PLAY_SESSION_PAUSED:SANDBOX3D_PLAY_SESSION_RUNNING))
        return HENKA_ERROR_INVALID_ARGUMENT;
    size_t count=0U;uint32_t remainder=0U;
    henka_result r=sandbox3d_native_play_prepare_tick(authoring,&count,&remainder,false);
    if (r==HENKA_SUCCESS)
        r=manual?sandbox3d_play_session_step_fixed(authoring->play_session):
            sandbox3d_play_session_tick(authoring->play_session);
    if (r==HENKA_SUCCESS)
        r=sandbox3d_native_play_prepare_tick(authoring,&count,&remainder,true);
    if (r==HENKA_SUCCESS && count)
    {
        /* Resolve locomotion after collision, then compact in entity order.
         * The scene verifies and publishes one batch for both clock types. */
        size_t at=0U;
        for (size_t i=0U;i<authoring->native_play_count;++i)
            if (authoring->native_play[i].candidate_prepared)
                authoring->native_play_changes[at++]=authoring->native_play_changes[i];
        r=henka_scene_set_geometry_batch(authoring->play_scene,authoring->native_play_changes,count);
    }
    if (r==HENKA_SUCCESS)
    {
        for (size_t i=0U;i<authoring->native_play_count;++i)
        {
            sandbox3d_native_play_animation* entry=&authoring->native_play[i];
            if (!entry->candidate_prepared) continue;
            if(entry->candidate_mesh)
            {
                henka_mesh_destroy(entry->mesh);
                entry->mesh=entry->candidate_mesh;entry->candidate_mesh=NULL;
            }
            entry->committed_bounds=entry->candidate_bounds;
            henka_skeleton_palette_destroy(&entry->committed_palette);
            entry->committed_palette=entry->candidate_palette;
            entry->candidate_palette=(henka_skeleton_palette){0};
            if (entry->gait.fade_ms)
            {
                entry->motion=entry->candidate_motion;
                entry->incoming_slot=entry->motion.target;
                if (!entry->candidate_player.incoming && entry->candidate_player.active!=entry->player.active)
                    entry->slot=entry->motion.target;
            }
            else if (entry->player.incoming && !entry->candidate_player.incoming)
                entry->slot=entry->incoming_slot;
            entry->player=entry->candidate_player;
            entry->candidate_prepared=false;
        }
        authoring->native_play_remainder=remainder;
    }
    else
    {
        sandbox3d_native_play_discard_candidates(authoring);
        sandbox3d_play_session_pause_for_failure(authoring->play_session,r);
    }
    return r;
}

henka_result sandbox3d_game_authoring_advance_play(
    sandbox3d_game_authoring* authoring, double delta_seconds)
{
    if (!authoring || !isfinite(delta_seconds) || delta_seconds < 0.0 ||
        sandbox3d_game_authoring_get_play_state(authoring) != SANDBOX3D_PLAY_SESSION_RUNNING)
        return HENKA_ERROR_INVALID_ARGUMENT;

    const double increment = delta_seconds * SANDBOX3D_PLAY_TICKS_PER_SECOND - authoring->tick_compensation;
    double pending = authoring->pending_ticks + increment;
    if (!isfinite(pending) || pending >= 1.0 / DBL_EPSILON)
        return HENKA_ERROR_NUMERIC_RANGE;

    authoring->tick_compensation = (pending - authoring->pending_ticks) - increment;

    /* Match the physics frame admission window. Retain excess work across
     * frames so a stall never skips simulation or rig poses. */
    const unsigned budget = SANDBOX3D_PLAY_TICKS_PER_SECOND / 4U;
    for (unsigned i = 0; i < budget && pending >= 1.0 - SANDBOX3D_PLAY_TICKS_PER_SECOND * DBL_EPSILON; ++i)
    {
        const henka_result result = sandbox3d_game_authoring_tick_play(authoring);
        if (result != HENKA_SUCCESS)
        {
            authoring->pending_ticks = pending;
            return result;
        }
        pending = fmax(0.0, pending - 1.0);
    }
    authoring->pending_ticks = pending;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_game_authoring_tick_play(sandbox3d_game_authoring* authoring)
{
    return sandbox3d_game_authoring_tick_native_play(authoring,false);
}

henka_result sandbox3d_game_authoring_step_play(sandbox3d_game_authoring* authoring)
{
    return sandbox3d_game_authoring_tick_native_play(authoring,true);
}

henka_result sandbox3d_game_authoring_stop_play(
    sandbox3d_game_authoring* authoring)
{
    henka_result result;

    if (authoring == NULL || authoring->play_session == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    const sandbox3d_play_session_state prior=sandbox3d_play_session_get_state(authoring->play_session);
    result = sandbox3d_play_session_stop(authoring->play_session);
    authoring->play_checkpoint_ready=result==HENKA_SUCCESS &&
        (prior==SANDBOX3D_PLAY_SESSION_RUNNING || prior==SANDBOX3D_PLAY_SESSION_PAUSED);
    sandbox3d_play_session_destroy(authoring->play_session);
    authoring->play_session = NULL;
    authoring->play_movement_stick=(henka_vec2){0.0f,0.0f};
    authoring->play_gamepad_jump=false;
    sandbox3d_scene_document_bridge_destroy(authoring->play_bridge);
    authoring->play_bridge = NULL;
    henka_scene_destroy(authoring->play_scene);
    authoring->play_scene = NULL;
    sandbox3d_game_authoring_clear_native_play(authoring);
    return result;
}

bool sandbox3d_game_authoring_is_play_locked(
    const sandbox3d_game_authoring* authoring)
{
    const sandbox3d_play_session_state state =
        sandbox3d_game_authoring_get_play_state(authoring);
    return authoring != NULL &&
        (state != SANDBOX3D_PLAY_SESSION_STOPPED ||
            sandbox3d_scene_document_bridge_is_play_locked(authoring->bridge));
}
