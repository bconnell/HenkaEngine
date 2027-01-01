#ifndef SANDBOX3D_NATIVE_SCENE_METADATA_H
#define SANDBOX3D_NATIVE_SCENE_METADATA_H
#include "project_path.h"
#include "gait_profile.h"
#include <string.h>
#include "uv_paint.h"
#include <henka/authoring_modifiers.h>
#include <henka/scene_document.h>
#include <henka/skeleton_asset.h>
#include <henka/skin_binding.h>
#include <henka/skeletal_clip_asset.h>

/* The applied texture belongs to the material, not the editable layer stack.
 * Both share the existing indexed-tile codec; a later paint edit must not
 * alter the immutable material still displayed on the object. */
typedef struct sandbox3d_native_scene_metadata
{
    henka_authoring_modifier_recipe recipe;
    sandbox3d_paint paint;
    henka_skeleton rig;
    henka_skin_binding* binding;
    henka_skeletal_clip** clips;
    size_t slots,active_slot;
    sandbox3d_gait_profile gait;
    bool startup_clip_enabled;
    size_t startup_clip_slot;
    henka_skeletal_playback startup_clip_mode;
    bool applied;
    sandbox3d_tile applied_tile;
    henka_settings* definition;
    char definition_identity[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
} sandbox3d_native_scene_metadata;

static inline bool sandbox3d_is_paint_path(const char* path)
{
    return path && strncmp(path,SANDBOX3D_PAINT_PREFIX,sizeof(SANDBOX3D_PAINT_PREFIX)-1U)==0;
}

/* Version 2 applied paint currently admits native file-backed basic-lit
 * definitions. Other shader/definition authorities need separate contracts. */
static inline bool sandbox3d_scene_metadata_is_native_material(const char* path)
{
    static const char suffix[]=".material";
    const size_t n=path?strlen(path):0U;
    if (n<sizeof(suffix)-1U) return false;
    const char* extension=path+n-(sizeof(suffix)-1U);
    for (size_t i=0;i<sizeof(suffix)-1U;++i)
    {
        char c=extension[i];
        if (c>='A' && c<='Z') c=(char)(c-'A'+'a');
        if (c!=suffix[i]) return false;
    }
    return true;
}

static inline bool sandbox3d_scene_runtime_material_path(const char* path)
{
    static const char prefix[]="runtime/native-authoring/",suffix[]="/material";
    size_t n=path?strlen(path):0U;
    return n>sizeof(prefix)+sizeof(suffix)-2U &&
        !strncmp(path,prefix,sizeof(prefix)-1U) &&
        !strcmp(path+n-(sizeof(suffix)-1U),suffix);
}

static inline void sandbox3d_scene_metadata_destroy(sandbox3d_native_scene_metadata* data)
{
    if (!data) return;
    for (size_t i=0;i<data->slots;++i) henka_skeletal_clip_destroy(data->clips[i]);
    henka_free(data->clips);
    henka_skin_binding_destroy(data->binding);
    henka_skeleton_destroy(&data->rig);
    sandbox3d_paint_destroy(&data->paint);
    henka_settings_destroy(data->definition);
    *data=(sandbox3d_native_scene_metadata){0};
}

/* Material settings use the exact existing native material schema. Embed
 * without inventing an additional scalar/texture serializer. */
#define SANDBOX3D_NATIVE_DEFINITION_PREFIX "native_definition."
static inline henka_result sandbox3d_scene_metadata_encode_full(
    const henka_authoring_modifier_recipe* recipe,const sandbox3d_paint* paint,
    const sandbox3d_tile* applied,const henka_settings* definition,
    const char* definition_identity,henka_settings** output)
{
    if (!output || *output || !recipe || !paint ||
        (!!definition!=!!definition_identity) ||
        (definition && (!sandbox3d_scene_runtime_material_path(definition_identity) ||
        (henka_settings_get_int(definition,"material.file_version",0)!=2 &&
         henka_settings_get_int(definition,"material.file_version",0)!=3)))) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_settings_create(output);
    if (r==HENKA_SUCCESS) r=henka_settings_set_int(*output,"native_scene.version",definition?3:(applied?2:1));
    if (r==HENKA_SUCCESS) r=henka_settings_set_bool(*output,"native_scene.layered",paint->extra || paint->base_hidden);
    if (r==HENKA_SUCCESS) r=henka_authoring_modifier_recipe_write_settings(recipe,*output,"project.modifiers");
    if (r==HENKA_SUCCESS) r=sandbox3d_paint_write(paint,*output);
    if (r==HENKA_SUCCESS && applied) r=sandbox3d_tile_write_index(applied,*output,SIZE_MAX);
    if (r==HENKA_SUCCESS && definition)
    {
        r=henka_settings_set_bool(*output,"native_scene.applied",applied!=NULL);
        if (r==HENKA_SUCCESS) r=henka_settings_set_string(*output,"native_scene.definition_identity",definition_identity);
        for (size_t i=0;r==HENKA_SUCCESS && i<henka_settings_get_entry_count(definition);++i)
        {
            const char *key=NULL,*value=NULL;
            char composite[128];
            r=henka_settings_get_entry_at(definition,i,&key,&value);
            if (r==HENKA_SUCCESS)
            {
                const int n=snprintf(composite,sizeof(composite),SANDBOX3D_NATIVE_DEFINITION_PREFIX "%s",key);
                if (n<0 || (size_t)n>=sizeof(composite)) r=HENKA_ERROR_LIMIT;
                else r=henka_settings_set_string(*output,composite,value);
            }
        }
    }
    if (r!=HENKA_SUCCESS) {henka_settings_destroy(*output); *output=NULL;}
    return r;
}

/* Version four carries an editable rest hierarchy alongside the same
 * material and paint payload. Older readers reject it instead of silently
 * discarding bones. Binding weights and animation are separate owners. */
static inline henka_result sandbox3d_scene_metadata_encode_rig(
    const henka_authoring_modifier_recipe* recipe, const sandbox3d_paint* paint,
    const sandbox3d_tile* applied, const henka_settings* definition,
    const char* definition_identity, const henka_skeleton* rig, henka_settings** output)
{
    henka_result result = sandbox3d_scene_metadata_encode_full(recipe,paint,applied,
        definition,definition_identity,output);
    if (result != HENKA_SUCCESS || !rig || !rig->count) return result;
    const int payload = henka_settings_get_int(*output,"native_scene.version",0);
    result = henka_settings_set_int(*output,"native_scene.payload",payload);
    if (result == HENKA_SUCCESS) result = henka_settings_set_int(*output,"native_scene.version",4);
    if (result == HENKA_SUCCESS) result = henka_skeleton_write_settings(rig,*output);
    if (result != HENKA_SUCCESS)
    {
        henka_settings_destroy(*output);
        *output = NULL;
    }
    return result;
}

static inline henka_result sandbox3d_scene_metadata_encode(
    const henka_authoring_modifier_recipe* recipe,const sandbox3d_paint* paint,
    const sandbox3d_tile* applied,henka_settings** output)
{
    return sandbox3d_scene_metadata_encode_full(recipe,paint,applied,NULL,NULL,output);
}

/* A bound scene uses its HAMS geometry as the rest source. Preserve the
 * exact HSKN weight rows, never auto-bind on reopen. */
static inline henka_result sandbox3d_scene_metadata_attach_binding(
    henka_settings* settings, const henka_skin_binding* binding)
{
    if (!binding) return HENKA_SUCCESS;
    if (henka_settings_get_int(settings,"native_scene.version",0)!=4) return HENKA_ERROR_INVALID_STATE;
    henka_result result=henka_skin_binding_write_weights(binding,settings);
    if (result==HENKA_SUCCESS) result=henka_settings_set_int(settings,"native_scene.version",5);
    return result;
}

static inline henka_result sandbox3d_scene_metadata_attach_clips(
    henka_settings* settings,henka_skeletal_clip* const* clips,size_t slots,size_t active)
{
    if (!slots) return HENKA_SUCCESS;
    if (!clips || active>=slots) return HENKA_ERROR_INVALID_ARGUMENT;
    const int base=henka_settings_get_int(settings,"native_scene.version",0);
    henka_result r=henka_settings_set_int(settings,"animation.base",base);
    if (r==HENKA_SUCCESS) r=henka_settings_set_int(settings,"native_scene.version",6);
    char number[32];
    (void)snprintf(number,sizeof(number),"%zu",slots);
    if (r==HENKA_SUCCESS) r=henka_settings_set_string(settings,"animation.slots",number);
    (void)snprintf(number,sizeof(number),"%zu",active);
    if (r==HENKA_SUCCESS) r=henka_settings_set_string(settings,"animation.active",number);
    for (size_t i=0;i<slots && r==HENKA_SUCCESS;++i)
        r=henka_skeletal_clip_write_slot(clips[i],i,settings);
    return r;
}

/* v7 is an explicit gameplay activation contract over a bound v6 clip
 * library, never inferred from the editor's currently selected slot. The
 * caller owns candidate settings and discards them on an incomplete write. */
static inline henka_result sandbox3d_scene_metadata_attach_startup_clip(
    henka_settings* settings,henka_skeletal_clip* const* clips,size_t slots,
    size_t slot,henka_skeletal_playback mode)
{
    if (!settings || !clips || slot>=slots || !clips[slot] ||
        mode<HENKA_SKELETAL_CLAMP || mode>HENKA_SKELETAL_PING_PONG ||
        henka_settings_get_int(settings,"native_scene.version",0)!=6 ||
        henka_settings_get_int(settings,"animation.base",0)!=5)
        return HENKA_ERROR_INVALID_ARGUMENT;
    char number[32];
    const int n=snprintf(number,sizeof(number),"%zu",slot);
    if(n<0 || (size_t)n>=sizeof(number))return HENKA_ERROR_LIMIT;
    henka_result r=henka_settings_set_string(settings,"gameplay.startup_slot",number);
    if(r==HENKA_SUCCESS)r=henka_settings_set_int(settings,"gameplay.startup_mode",(int)mode);
    if(r==HENKA_SUCCESS)r=henka_settings_set_int(settings,"native_scene.version",7);
    return r;
}

/* v8 extends the explicit v7 startup contract. Encode the five physical
 * values as exact binary64 fields, independent of locale and printf precision. */
static inline henka_result sandbox3d_gait_metadata(henka_settings* write,
    const henka_settings* read,sandbox3d_gait_profile* g,henka_skeletal_clip* const* clips,
    size_t count,size_t idle,henka_skeletal_playback mode)
{
    _Static_assert(sizeof(double)==sizeof(uint64_t),"Gait requires binary64");
    if ((!write)==(!read) || mode!=HENKA_SKELETAL_LOOP) return HENKA_ERROR_INVALID_ARGUMENT;
    if (write && henka_settings_get_int(write,"native_scene.version",0)!=7)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const char* names[]={"gait.walk","gait.run","gait.left","gait.right","gait.stop","gait.fade_ms"};
    size_t numbers[]={g->walk,g->run,g->left_turn,g->right_turn,g->stop,g->fade_ms};
    const char* keys[]={"gait.walk_length","gait.run_length","gait.rest_speed","gait.run_speed","gait.turn_angle"};
    double* fields[]={&g->walk_distance,&g->run_distance,&g->stationary_speed,&g->run_speed,&g->turn_radians};
    char text[32];
    for (size_t i=0;i<sizeof(numbers)/sizeof(numbers[0]);++i)
    {
        if (write)
        {
            const int n=snprintf(text,sizeof(text),"%zu",numbers[i]);
            if (n<0 || (size_t)n>=sizeof(text)) return HENKA_ERROR_LIMIT;
            henka_result r=henka_settings_set_string(write,names[i],text);
            if (r!=HENKA_SUCCESS) return r;
        }
        else if (!sandbox3d_paint_index(henka_settings_get_string(read,names[i],NULL),&numbers[i]))
            return HENKA_ERROR_ASSET_SOURCE;
    }
    if (read)
    {
        if (numbers[5]>UINT32_MAX) return HENKA_ERROR_ASSET_SOURCE;
        g->idle=idle;g->walk=numbers[0];g->run=numbers[1];g->left_turn=numbers[2];
        g->right_turn=numbers[3];g->stop=numbers[4];g->fade_ms=(uint32_t)numbers[5];
    }
    for (size_t i=0;i<sizeof(fields)/sizeof(fields[0]);++i)
    {
        uint64_t bits=0;
        if (write)
        {
            memcpy(&bits,fields[i],sizeof(bits));
            if (snprintf(text,sizeof(text),"%016llx",(unsigned long long)bits)!=16) return HENKA_ERROR_LIMIT;
            henka_result r=henka_settings_set_string(write,keys[i],text);
            if (r!=HENKA_SUCCESS) return r;
        }
        else
        {
            const char* encoded=henka_settings_get_string(read,keys[i],"");
            if (strlen(encoded)!=16) return HENKA_ERROR_ASSET_SOURCE;
            const char* digits="0123456789abcdef";
            for (size_t j=0;j<16;++j)
            {
                const char* digit=strchr(digits,encoded[j]);
                if (!digit) return HENKA_ERROR_ASSET_SOURCE;
                bits=(bits<<4U)|(uint64_t)(digit-digits);
            }
            memcpy(fields[i],&bits,sizeof(bits));
        }
    }
    if (g->idle!=idle || sandbox3d_validate_gait(g,clips,count)!=HENKA_SUCCESS)
        return HENKA_ERROR_ASSET_SOURCE;
    return write?henka_settings_set_int(write,"native_scene.version",8):HENKA_SUCCESS;
}

static inline henka_result sandbox3d_scene_metadata_read_clips(
    const henka_settings* settings,sandbox3d_native_scene_metadata* next)
{
    size_t slots=0,active=0;
    if (!sandbox3d_paint_index(henka_settings_get_string(settings,"animation.slots",NULL),&slots) ||
        !sandbox3d_paint_index(henka_settings_get_string(settings,"animation.active",NULL),&active) ||
        active>=slots || slots>henka_settings_get_entry_count(settings) ||
        slots>SIZE_MAX/sizeof(*next->clips)) return HENKA_ERROR_ASSET_SOURCE;
    next->clips=henka_calloc(slots,sizeof(*next->clips));
    if (!next->clips) return HENKA_ERROR_OUT_OF_MEMORY;
    next->slots=slots;
    next->active_slot=active;
    for (size_t i=0;i<slots;++i)
    {
        henka_result r=henka_skeletal_clip_read_slot(settings,i,&next->rig,&next->clips[i]);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

/* Output is newly owned and must be zero-initialized. Failure leaves it
 * unchanged. Exact round-trip rejects unknown fields and lossy migration. */
static inline henka_result sandbox3d_scene_metadata_decode_mesh(
    const henka_settings* settings,const henka_authoring_mesh* source,sandbox3d_native_scene_metadata* output)
{
    if (!settings || !output) return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_native_scene_metadata next={0};
    int version=henka_settings_get_int(settings,"native_scene.version",0);
    const bool gait=version==8;
    const bool startup = version == 7 || gait;
    const bool animated = version == 6 || startup;
    if (animated) version = henka_settings_get_int(settings,"animation.base",0);
    const bool bound = version == 5;
    if (bound && !source) return HENKA_ERROR_ASSET_SOURCE;
    const bool has_rig = version == 4 || bound;
    if (has_rig) version = henka_settings_get_int(settings,"native_scene.payload",0);
    if (version<1 || version>3) return HENKA_ERROR_ASSET_SOURCE;
    henka_result r=henka_authoring_modifier_recipe_read_settings(settings,"project.modifiers",&next.recipe);
    if (r==HENKA_SUCCESS)
        r=henka_settings_get_bool(settings,"native_scene.layered",false)
            ? sandbox3d_paint_read(&next.paint,settings) : sandbox3d_tile_read(&next.paint.image,settings);
    if (r==HENKA_SUCCESS && (version==2 || (version==3 && henka_settings_get_bool(settings,"native_scene.applied",false))))
    {
        r=sandbox3d_tile_read_index(&next.applied_tile,settings,SIZE_MAX);
        next.applied=r==HENKA_SUCCESS;
    }
    if (r==HENKA_SUCCESS && version==3)
    {
        const char* identity=henka_settings_get_string(settings,"native_scene.definition_identity",NULL);
        if (!sandbox3d_scene_runtime_material_path(identity) || strlen(identity)>=sizeof(next.definition_identity))
            r=HENKA_ERROR_ASSET_SOURCE;
        else
        {
            memcpy(next.definition_identity,identity,strlen(identity)+1U);
            r=henka_settings_create(&next.definition);
        }
        for (size_t i=0;r==HENKA_SUCCESS && i<henka_settings_get_entry_count(settings);++i)
        {
            const char *key=NULL,*value=NULL;
            r=henka_settings_get_entry_at(settings,i,&key,&value);
            if (r==HENKA_SUCCESS && !strncmp(key,SANDBOX3D_NATIVE_DEFINITION_PREFIX,sizeof(SANDBOX3D_NATIVE_DEFINITION_PREFIX)-1U))
                r=henka_settings_set_string(next.definition,key+sizeof(SANDBOX3D_NATIVE_DEFINITION_PREFIX)-1U,value);
        }
    }
    if (r==HENKA_SUCCESS && has_rig) r=henka_skeleton_read_settings(settings,&next.rig);
    if (r==HENKA_SUCCESS && bound)
        r=henka_skin_binding_read_weights(settings,source,&next.rig,&next.binding);
    if (r==HENKA_SUCCESS && animated) r=sandbox3d_scene_metadata_read_clips(settings,&next);
    if(r==HENKA_SUCCESS && startup)
    {
        const int mode=henka_settings_get_int(settings,"gameplay.startup_mode",-1);
        size_t slot=0U;
        if(!next.binding || !sandbox3d_paint_index(
                henka_settings_get_string(settings,"gameplay.startup_slot",NULL),&slot) ||
            slot>=next.slots || !next.clips[slot] || mode<HENKA_SKELETAL_CLAMP ||
            mode>HENKA_SKELETAL_PING_PONG)
            r=HENKA_ERROR_ASSET_SOURCE;
        else
        {
            next.startup_clip_enabled=true;
            next.startup_clip_slot=slot;
            next.startup_clip_mode=(henka_skeletal_playback)mode;
        }
    }
    if (r==HENKA_SUCCESS && gait) r=sandbox3d_gait_metadata(NULL,settings,&next.gait,
        next.clips,next.slots,next.startup_clip_slot,next.startup_clip_mode);
    henka_settings* canonical=NULL;
    if (r==HENKA_SUCCESS) r=sandbox3d_scene_metadata_encode_rig(&next.recipe,&next.paint,
        next.applied?&next.applied_tile:NULL,next.definition,next.definition?next.definition_identity:NULL,&next.rig,&canonical);
    if (r==HENKA_SUCCESS) r=sandbox3d_scene_metadata_attach_binding(canonical,next.binding);
    if (r==HENKA_SUCCESS && animated)
        r=sandbox3d_scene_metadata_attach_clips(canonical,next.clips,next.slots,next.active_slot);
    if(r==HENKA_SUCCESS && startup)r=sandbox3d_scene_metadata_attach_startup_clip(canonical,
        next.clips,next.slots,next.startup_clip_slot,next.startup_clip_mode);
    if (r==HENKA_SUCCESS && gait) r=sandbox3d_gait_metadata(canonical,NULL,&next.gait,
        next.clips,next.slots,next.startup_clip_slot,next.startup_clip_mode);
    if (r==HENKA_SUCCESS && !henka_settings_equal(settings,canonical)) r=HENKA_ERROR_ASSET_SOURCE;
    henka_settings_destroy(canonical);
    if (r==HENKA_SUCCESS) *output=next;
    else sandbox3d_scene_metadata_destroy(&next);
    return r;
}

static inline henka_result sandbox3d_scene_metadata_decode(
    const henka_settings* settings,sandbox3d_native_scene_metadata* output)
{
    return sandbox3d_scene_metadata_decode_mesh(settings,NULL,output);
}

/* Cross-check the material's declared runtime identity against the immutable
 * applied recipe. Other slots may not borrow a color-paint identity. */
static inline henka_result sandbox3d_scene_metadata_validate_renderer(
    const sandbox3d_native_scene_metadata* decoded,const henka_scene_document_renderer* renderer)
{
    if (!decoded || !renderer) return HENKA_ERROR_INVALID_ARGUMENT;
    static const char runtime_prefix[]="runtime/native-authoring/";
    bool referenced=sandbox3d_is_paint_path(renderer->base_color_texture_path);
    const char* other_paths[]={renderer->normal_texture_path,
        renderer->metallic_roughness_texture_path,renderer->occlusion_texture_path,
        renderer->emissive_texture_path,renderer->transmission_texture_path,renderer->thickness_texture_path};
    if (sandbox3d_scene_runtime_material_path(renderer->material_path)!=!!decoded->definition ||
        (decoded->definition && strcmp(decoded->definition_identity,renderer->material_path)) ||
        (!decoded->definition && !strncmp(renderer->material_path,runtime_prefix,sizeof(runtime_prefix)-1U)) ||
        referenced!=decoded->applied ||
        (!referenced && !strncmp(renderer->base_color_texture_path,runtime_prefix,sizeof(runtime_prefix)-1U)))
        return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0;i<sizeof(other_paths)/sizeof(other_paths[0]);++i)
        if (!strncmp(other_paths[i],runtime_prefix,sizeof(runtime_prefix)-1U)) return HENKA_ERROR_ASSET_SOURCE;
    if (decoded->applied)
    {
        char identity[96];
        sandbox3d_paint_identity(&decoded->applied_tile,identity,sizeof(identity));
        if (!(renderer->texture_override_mask&HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR) ||
            !renderer->material_override || (!decoded->definition && !sandbox3d_scene_metadata_is_native_material(renderer->material_path)) ||
            strcmp(identity,renderer->base_color_texture_path)) return HENKA_ERROR_ASSET_SOURCE;
    }
    return HENKA_SUCCESS;
}

/* The static collider uses the original indexed HAMS geometry. Admit only
 * canonical, material-only metadata (no alternate deformation authority).
 * Call after the existing full decode and renderer validation, never on an
 * unchecked sidecar or a startup-only partial decode. */
static inline henka_result sandbox3d_scene_metadata_validate_static_triangle(
    const henka_settings* settings,const sandbox3d_native_scene_metadata* decoded)
{
    if (!settings || !decoded) return HENKA_ERROR_INVALID_ARGUMENT;
    if (henka_settings_get_int(settings,"native_scene.version",0)!=3 ||
        henka_settings_get_bool(settings,"native_scene.layered",true) ||
        !decoded->definition || decoded->recipe.count || decoded->rig.count ||
        decoded->binding || decoded->slots || decoded->startup_clip_enabled ||
        decoded->paint.extra || decoded->paint.base_hidden || decoded->applied)
        return HENKA_ERROR_ASSET_SOURCE;
    return HENKA_SUCCESS;
}

static inline henka_result sandbox3d_scene_metadata_validate_material_file(
    const char* root,const sandbox3d_native_scene_metadata* decoded,const henka_scene_document_renderer* renderer)
{
    if (!decoded->applied || decoded->definition) return HENKA_SUCCESS;
    char* path=NULL;bool exists=false,regular=false;
    henka_result r=sandbox3d_project_path_validate_no_reparse_ancestors(root,renderer->material_path);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined(root,renderer->material_path,&path);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_get_file_state(path,&exists,&regular);
    henka_free(path);
    return r==HENKA_SUCCESS && (!exists || !regular)?HENKA_ERROR_ASSET_SOURCE:r;
}

static inline henka_result sandbox3d_scene_metadata_load_mesh_mode(
    const henka_authoring_mesh* source,
    const char* root,const henka_scene_document_object* object,henka_settings** output,
    sandbox3d_native_scene_metadata* decoded,bool startup_only)
{
    if (!root || !object || !output || *output || !decoded ||
        object->source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        !object->source.native_metadata_path[0]) return HENKA_ERROR_INVALID_ARGUMENT;
    char *mesh_path=NULL,*metadata_path=NULL;
    bool exists=false,regular=false;
    henka_result r=sandbox3d_project_path_validate_no_reparse_ancestors(root,object->source.path);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined(root,object->source.path,&mesh_path);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_no_reparse_ancestors(root,object->source.native_metadata_path);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined(root,object->source.native_metadata_path,&metadata_path);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_distinct_destinations(mesh_path,metadata_path);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_get_file_state(metadata_path,&exists,&regular);
    if (r==HENKA_SUCCESS && (!exists || !regular)) r=HENKA_ERROR_ASSET_SOURCE;
    if (r==HENKA_SUCCESS) r=henka_settings_create(output);
    /* Native scene sidecars are canonical settings maps; accepting repeated
     * physical keys here would let a lossy parse defeat round-trip equality. */
    if (r==HENKA_SUCCESS) r=henka_settings_load_file_unique(*output,metadata_path);
    if (r==HENKA_SUCCESS)
    {
        henka_authoring_mesh* owned=NULL;
        const int format=henka_settings_get_int(*output,"native_scene.version",0);
        /* During initial Play admission, only v7 and v8 need geometry/clip
         * decoding. Earlier formats were already admitted by scene load;
         * do not clone every nonparticipating rig/paint/material again. */
        if(startup_only && format>=1 && format<=6 &&
            object->physics.shape!=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
        {
            henka_free(mesh_path);henka_free(metadata_path);
            return HENKA_SUCCESS;
        }
        if (!source && (format==5 || ((format==6 || format==7 || format==8) &&
            henka_settings_get_int(*output,"animation.base",0)==5)))
        {
            r=sandbox3d_project_path_get_file_state(mesh_path,&exists,&regular);
            if (r==HENKA_SUCCESS && (!exists || !regular)) r=HENKA_ERROR_ASSET_SOURCE;
            if (r==HENKA_SUCCESS) r=henka_authoring_mesh_load_file_new(mesh_path,&owned);
        }
        if (r==HENKA_SUCCESS) r=sandbox3d_scene_metadata_decode_mesh(*output,source?source:owned,decoded);
        henka_authoring_mesh_destroy(owned);
        if (r==HENKA_SUCCESS)
        {
            r=sandbox3d_scene_metadata_validate_renderer(decoded,&object->renderer);
            if (r==HENKA_SUCCESS) r=sandbox3d_scene_metadata_validate_material_file(root,decoded,&object->renderer);
            if (r==HENKA_SUCCESS && object->physics.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
                r=sandbox3d_scene_metadata_validate_static_triangle(*output,decoded);
            if (r!=HENKA_SUCCESS) sandbox3d_scene_metadata_destroy(decoded);
        }
    }
    if (r!=HENKA_SUCCESS) {henka_settings_destroy(*output);*output=NULL;}
    henka_free(mesh_path);henka_free(metadata_path);
    return r;
}
static inline henka_result sandbox3d_scene_metadata_load_mesh(
    const henka_authoring_mesh* source,const char* root,
    const henka_scene_document_object* object,henka_settings** output,
    sandbox3d_native_scene_metadata* decoded)
{
    return sandbox3d_scene_metadata_load_mesh_mode(source,root,object,output,decoded,false);
}
static inline henka_result sandbox3d_scene_metadata_load(
    const char* root,const henka_scene_document_object* object,henka_settings** output,
    sandbox3d_native_scene_metadata* decoded)
{
    return sandbox3d_scene_metadata_load_mesh(NULL,root,object,output,decoded);
}
#endif
