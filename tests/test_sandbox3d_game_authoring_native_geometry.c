#include "../engine/src/core/sha256_internal.h"
/* Coordinator integration: no render substitutes in the hosted client lane. */
#include <henka/authoring_modeling.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include "../examples/sandbox3d/game_authoring.h"
#include "../examples/sandbox3d/authoring_asset_document.h"
#include "../examples/sandbox3d/native_paint_texture.h"
#include "../examples/sandbox3d/native_authoring_project.h"
#include "../examples/sandbox3d/native_scene_reload.h"
#include "../examples/sandbox3d/terrain_scene_transition.h"
#include <henka/terrain_edit_history.h>
#include <henka/terrain_physics.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
#include "../engine/src/henka_internal.h"
#include "../engine/src/core/memory_internal.h"
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <GL/gl.h>
#endif
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#include <stdlib.h>
#define CREATE_DIRECTORY(p) _mkdir(p)
#define REMOVE_DIRECTORY(p) _rmdir(p)
#define PROCESS_ID() _getpid()
#else
#include <sys/stat.h>
#include <unistd.h>
#define CREATE_DIRECTORY(p) mkdir(p,0700)
#define REMOVE_DIRECTORY(p) rmdir(p)
#define PROCESS_ID() getpid()
#endif
#if !defined(HENKA_HEADLESS_COORDINATOR_PROBE) || defined(HENKA_HEADLESS_NATIVE_TERRAIN_PROBE)
typedef struct native_terrain_fixture
{
    henka_engine* engine;
    henka_scene* scene;
    sandbox3d_game_authoring* authoring;
    henka_physics_world* physics;
    henka_physics_body_id body;
    henka_scene_document_id id;
    sandbox3d_authoring_object* owner;
    sandbox3d_native_reload_slot slot;
    henka_physics_editor_box_checkpoint box;
    const char* root;
    henka_terrain_world* terrain;
    henka_terrain_physics* terrain_physics;
    henka_terrain_edit_history* history;
    henka_terrain_region_storage_info baseline;
    henka_terrain_sample* samples;
    size_t sample_count;
    bool reject_prepare,reject_publish;
} native_terrain_fixture;

static henka_result fixture_prepare(void* user,const sandbox3d_game_authoring* authoring,
    henka_scene* candidate,const henka_scene_document* document)
{
    native_terrain_fixture* f=user;
    henka_scene_document_object object;
    henka_entity entity=HENKA_INVALID_ENTITY;
    henka_result r=henka_scene_document_get_object(document,f->id,&object);
    if (r==HENKA_SUCCESS) r=sandbox3d_game_authoring_get_entity_for_document_id(authoring,f->id,&entity);
    if (r==HENKA_SUCCESS && entity!=sandbox3d_authoring_object_get_entity(f->owner)) r=HENKA_ERROR_INVALID_STATE;
    f->slot.previous=f->owner;
    if (r==HENKA_SUCCESS) r=sandbox3d_native_reload_prepare_owner(f->engine,f->scene,candidate,f->physics,f->root,
        &object,f->body,&f->slot,&f->box);
    if (r==HENKA_SUCCESS) r=henka_physics_world_validate_editor_box_checkpoints(f->physics,f->scene,candidate,&f->box,
        f->body!=HENKA_INVALID_PHYSICS_BODY_ID?1U:0U);
    return r==HENKA_SUCCESS && f->reject_prepare?HENKA_ERROR_OUT_OF_MEMORY:r;
}

static henka_result fixture_publish(void* user,henka_scene* live,henka_scene* retired)
{
    native_terrain_fixture* f=user;
    if (f->reject_publish) return HENKA_ERROR_INVALID_STATE;
    henka_result r=sandbox3d_native_reload_publish_owners(f->physics,live,retired,&f->slot,&f->box,1U,
        f->body!=HENKA_INVALID_PHYSICS_BODY_ID?1U:0U);
    if (r==HENKA_SUCCESS)
    {
        f->owner=f->slot.prepared;
        sandbox3d_authoring_object_destroy(f->slot.previous);
        f->slot=(sandbox3d_native_reload_slot){0};
    }
    return r;
}

static void fixture_discard(void* user)
{
    native_terrain_fixture* f=user;
    sandbox3d_native_reload_discard_owners(&f->slot,1U);
}

static henka_result fixture_reload(void* user)
{
    native_terrain_fixture* f=user;
    const sandbox3d_game_authoring_reload_hooks hooks={f,fixture_prepare,fixture_publish,fixture_discard,NULL};
    return sandbox3d_game_authoring_reload_with_hooks(f->authoring,f->root,&hooks);
}

static henka_result fixture_baseline(void* user,henka_terrain_region_id id,
    henka_terrain_region_storage_info* out_info,henka_terrain_sample* samples,size_t count)
{
    native_terrain_fixture* f=user;
    if (!henka_terrain_region_id_equal(id,f->baseline.id) || count!=f->sample_count) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_info=f->baseline;memcpy(samples,f->samples,count*sizeof(*samples));
    return HENKA_SUCCESS;
}

/* Rebuild the real terrain collision patch on the existing world. The terrain
 * render refresh is an explicit seam; the native model uses the real client
 * mesh in the registered graphics test. */
static henka_result fixture_refresh_collision(void* user)
{
    native_terrain_fixture* f=user;
    int32_t heights[HENKA_TERRAIN_COLLISION_PATCH_SAMPLES];
    henka_terrain_collision_patch patch={0};
    henka_terrain_world_desc desc={0};
    henka_result r=henka_terrain_world_get_desc(f->terrain,&desc);
    if (r==HENKA_SUCCESS) r=henka_terrain_world_build_collision_patch(f->terrain,
        (henka_terrain_chunk_id){0,0},heights,HENKA_TERRAIN_COLLISION_PATCH_SAMPLES,&patch);
    if (r==HENKA_SUCCESS) r=henka_terrain_physics_replace_patch(f->terrain_physics,
        &(henka_terrain_physics_patch_desc){patch,(float)desc.base_sample_spacing_meters,0.0f,0.0f});
    return r;
}
static henka_result fixture_refresh(void* user)
{
    return user?HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
}

#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
static henka_result fixture_render_capture(henka_engine* engine,henka_scene* scene,const char* path)
{
    henka_result r=henka_engine_request_frame_capture(engine,path);
    if (r==HENKA_SUCCESS) r=henka_renderer_begin_frame(engine->renderer);
    if (r!=HENKA_SUCCESS) return r;
    henka_renderer_clear_frame(engine->renderer);
    r=henka_renderer_draw_scene(engine->renderer,scene);
    if (r==HENKA_SUCCESS) r=henka_renderer_end_frame(engine->renderer);
    if (r!=HENKA_SUCCESS)
    {
        /* Match the application-owned engine frame abort contract. */
        assert(henka_renderer_abort_frame(engine->renderer)==HENKA_SUCCESS);
    }
    return r;
}

static uint32_t fixture_bmp_u32(const unsigned char* b)
{
    return (uint32_t)b[0]|((uint32_t)b[1]<<8U)|((uint32_t)b[2]<<16U)|((uint32_t)b[3]<<24U);
}
static unsigned char* fixture_read_bytes(const char* path,size_t* size)
{
    FILE* file=NULL;
#ifdef _WIN32
    assert(fopen_s(&file,path,"rb")==0);
#else
    file=fopen(path,"rb");
#endif
    assert(file && fseek(file,0L,SEEK_END)==0);
    const long length=ftell(file);
    assert(length>0L && fseek(file,0L,SEEK_SET)==0);
    *size=(size_t)length;
    unsigned char* bytes=henka_malloc(*size);
    assert(bytes && fread(bytes,1U,*size,file)==*size && fclose(file)==0);
    return bytes;
}

static void fixture_write_bytes(const char* path,const unsigned char* bytes,size_t size)
{
    FILE* file=NULL;
#ifdef _WIN32
    assert(fopen_s(&file,path,"wb")==0);
#else
    file=fopen(path,"wb");
#endif
    assert(file && fwrite(bytes,1U,size,file)==size && fclose(file)==0);
}

static unsigned char* fixture_read_capture(const char* path,size_t* size)
{
    unsigned char* bytes=fixture_read_bytes(path,size);
    assert(*size>=54U && bytes[0]=='B' && bytes[1]=='M');
    assert((size_t)fixture_bmp_u32(bytes+2U)==*size &&
        fixture_bmp_u32(bytes+10U)==54U && fixture_bmp_u32(bytes+28U)==24U);
    const uint32_t width=fixture_bmp_u32(bytes+18U);
    const int32_t signed_height=(int32_t)fixture_bmp_u32(bytes+22U);
    assert(width>0U && signed_height<0 && signed_height!=INT32_MIN);
    const uint64_t stride=((uint64_t)width*3U+3U)&~UINT64_C(3);
    assert((uint64_t)*size==54U+stride*(uint64_t)(-signed_height));
    return bytes;
}

static void fixture_render_restored_model(native_terrain_fixture* fixture,henka_entity entity)
{
    henka_camera camera=henka_camera_create_perspective(60.0f*HENKA_DEG_TO_RAD,4.0f/3.0f,0.1f,100.0f);
    camera.position=(henka_vec3){6.0f,12.0f,8.0f};
    assert(henka_camera_look_at(&camera,(henka_vec3){0.0f,8.0f,0.0f}));
    assert(henka_scene_set_camera(fixture->scene,&camera)==HENKA_SUCCESS);
    henka_material material=henka_material_default();
    assert(henka_assets_load_shader(henka_engine_get_asset_manager(fixture->engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&material.shader)==HENKA_SUCCESS);
    material.base_color=(henka_vec4){0.8f,0.12f,0.06f,1.0f};
    assert(henka_scene_set_entity_material(fixture->scene,entity,material)==HENKA_SUCCESS);
    assert(henka_engine_set_viewport_shading_mode(fixture->engine,HENKA_VIEWPORT_SHADING_MATERIAL_PREVIEW)==HENKA_SUCCESS);
    char path[512],temporary_path[544];
    assert(snprintf(path,sizeof(path),"%s/restored-model.bmp",fixture->root)>0);
    assert(snprintf(temporary_path,sizeof(temporary_path),"%s.capture-tmp",path)>0);
    assert(fixture_render_capture(fixture->engine,fixture->scene,path)==HENKA_SUCCESS);
    size_t original_size=0U,after_size=0U;
    unsigned char* original=fixture_read_capture(path,&original_size);
    /* Distinct framebuffer colors, including a nontrivial number of pixels
     * dominated by the assigned red material. Do not accept a clear buffer. */
    size_t red_pixels=0U;
    const uint32_t width=fixture_bmp_u32(original+18U);
    const uint32_t height=(uint32_t)(-(int32_t)fixture_bmp_u32(original+22U));
    const size_t stride=(size_t)(((uint64_t)width*3U+3U)&~UINT64_C(3));
    for(uint32_t y=0U;y<height;++y)
        for(uint32_t x=0U;x<width;++x)
        {
            const size_t i=54U+(size_t)y*stride+(size_t)x*3U;
            if ((unsigned int)original[i+2U]>(unsigned int)original[i]+30U &&
                (unsigned int)original[i+2U]>(unsigned int)original[i+1U]+30U) ++red_pixels;
        }
    assert(red_pixels>100U);
    FILE* reservation=NULL;
#ifdef _WIN32
    assert(fopen_s(&reservation,temporary_path,"wbx")==0);
#else
    reservation=fopen(temporary_path,"wbx");
#endif
    assert(reservation && fwrite("owned sentinel",1U,14U,reservation)==14U && fclose(reservation)==0);
    assert(fixture_render_capture(fixture->engine,fixture->scene,path)!=HENKA_SUCCESS);
    unsigned char* after=fixture_read_capture(path,&after_size);
    assert(after_size==original_size && memcmp(original,after,original_size)==0);
    henka_free(after);henka_free(original);
#ifdef _WIN32
    assert(fopen_s(&reservation,temporary_path,"rb")==0);
#else
    reservation=fopen(temporary_path,"rb");
#endif
    char sentinel[15]={0};
    assert(reservation && fread(sentinel,1U,14U,reservation)==14U && fclose(reservation)==0 &&
        strcmp(sentinel,"owned sentinel")==0);
    assert(remove(temporary_path)==0);
    assert(fixture_render_capture(fixture->engine,fixture->scene,path)==HENKA_SUCCESS);
    after=fixture_read_capture(path,&after_size);henka_free(after);
    assert(remove(path)==0);
    /* The tracked path reserves a new output without changing the existing
     * renderer queue or legacy overwrite semantics. Validate the actual
     * completed framebuffer and collision rollback through that authority. */
    uint64_t ticket=0U,collision_ticket=0U,rejected_ticket=99U;
    henka_frame_capture_receipt receipt={0};
    assert(henka_engine_request_frame_capture_new(fixture->engine,"",&rejected_ticket)!=HENKA_SUCCESS &&
        rejected_ticket==0U && !fixture->engine->renderer->frame_capture_requested);
    assert(henka_engine_request_frame_capture_new(fixture->engine,path,NULL)!=HENKA_SUCCESS &&
        !fixture->engine->renderer->frame_capture_requested);
    assert(henka_engine_request_frame_capture_new(fixture->engine,path,&ticket)==HENKA_SUCCESS && ticket!=0U);
    assert(henka_engine_get_frame_capture_receipt(fixture->engine,ticket,&receipt)==HENKA_SUCCESS &&
        receipt.state==HENKA_FRAME_CAPTURE_PENDING && receipt.ticket==ticket && receipt.sha256[0]=='\0');
    assert(henka_engine_request_frame_capture_new(fixture->engine,path,&rejected_ticket)!=HENKA_SUCCESS && rejected_ticket==0U);
    assert(henka_renderer_begin_frame(fixture->engine->renderer)==HENKA_SUCCESS);
    henka_renderer_clear_frame(fixture->engine->renderer);
    assert(henka_renderer_draw_scene(fixture->engine->renderer,fixture->scene)==HENKA_SUCCESS);
    assert(henka_renderer_end_frame(fixture->engine->renderer)==HENKA_SUCCESS);
    assert(henka_engine_get_frame_capture_receipt(fixture->engine,ticket,&receipt)==HENKA_SUCCESS &&
        receipt.state==HENKA_FRAME_CAPTURE_PUBLISHED && receipt.result==HENKA_SUCCESS && strlen(receipt.sha256)==64U);
    original=fixture_read_capture(path,&original_size);
    henka_sha256_state readback_hash;
    char readback_digest[65U];
    assert(henka_sha256_init(&readback_hash) &&
        henka_sha256_update(&readback_hash,original,original_size) &&
        henka_sha256_final(&readback_hash,readback_digest) && strcmp(receipt.sha256,readback_digest)==0);
    assert(receipt.width==fixture_bmp_u32(original+18U) && receipt.height==(uint32_t)(-(int32_t)fixture_bmp_u32(original+22U)));
    assert(henka_engine_request_frame_capture_new(fixture->engine,path,&collision_ticket)==HENKA_SUCCESS && collision_ticket>ticket);
    assert(henka_engine_get_frame_capture_receipt(fixture->engine,ticket,&receipt)!=HENKA_SUCCESS && receipt.ticket==0U);
    assert(henka_renderer_begin_frame(fixture->engine->renderer)==HENKA_SUCCESS);
    henka_renderer_clear_frame(fixture->engine->renderer);
    assert(henka_renderer_draw_scene(fixture->engine->renderer,fixture->scene)==HENKA_SUCCESS);
    assert(henka_renderer_end_frame(fixture->engine->renderer)==HENKA_SUCCESS);
    assert(henka_engine_get_frame_capture_receipt(fixture->engine,collision_ticket,&receipt)==HENKA_SUCCESS &&
        receipt.state==HENKA_FRAME_CAPTURE_FAILED && receipt.result!=HENKA_SUCCESS && receipt.sha256[0]=='\0');
    after=fixture_read_capture(path,&after_size);
    assert(after_size==original_size && memcmp(original,after,original_size)==0);
    henka_free(after);henka_free(original);
    FILE* leftover=NULL;
#ifdef _WIN32
    assert(fopen_s(&leftover,temporary_path,"rb")!=0 && !leftover);
#else
    leftover=fopen(temporary_path,"rb");assert(!leftover);
#endif
    assert(remove(path)==0);
    puts("Real material-preview framebuffer, tracked new-only receipt and atomic capture rollback PASS");
}
#endif

static void test_native_terrain_reload(henka_engine* engine,const char* parent,const henka_authoring_mesh* box)
{
    char root[256];
    assert(snprintf(root,sizeof(root),"%s/terrain-native",parent)>0 && CREATE_DIRECTORY(root)==0);
    native_terrain_fixture f={0};f.engine=engine;f.root=root;
    assert(henka_scene_create(&f.scene)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_create(f.scene,"",&f.authoring)==HENKA_SUCCESS);
    henka_entity entity=henka_scene_create_entity_named(f.scene,"Terrain native model");
    henka_transform saved=henka_transform_identity();saved.position=(henka_vec3){0,8,0};
    assert(henka_scene_set_entity_transform(f.scene,entity,saved)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_register_entity(f.authoring,entity,&f.id)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry source={f.id,box,NULL,NULL};
    assert(sandbox3d_game_authoring_save_as_native_geometry(f.authoring,root,"scene.hscene",&source,1U)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(f.authoring);henka_scene_destroy(f.scene);
    f.scene=NULL;f.authoring=NULL;
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&f.scene,&f.authoring)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(f.authoring,f.id,&entity)==HENKA_SUCCESS);
    henka_scene_document_object object;
    assert(sandbox3d_game_authoring_get_object_for_entity(f.authoring,entity,&f.id,&object)==HENKA_SUCCESS);
    char* source_path=NULL;
    assert(henka_path_resolve_confined(root,object.source.path,&source_path)==HENKA_SUCCESS);
    henka_mesh* borrowed_coordinator_mesh=NULL;
    assert(henka_scene_get_entity_mesh(f.scene,entity,&borrowed_coordinator_mesh)==HENKA_SUCCESS && borrowed_coordinator_mesh);
    henka_entity outside=henka_scene_create_entity_named(f.scene,"Outside-document mesh borrower");
    assert(outside!=HENKA_INVALID_ENTITY);
    assert(henka_scene_set_entity_mesh(f.scene,outside,borrowed_coordinator_mesh)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_restore_scene_geometry(engine,f.scene,entity,root,&object,8U,&f.owner)==HENKA_SUCCESS);
    assert(henka_physics_world_create(&f.physics)==HENKA_SUCCESS);
    henka_bounds bounds;
    assert(henka_scene_get_entity_local_bounds(f.scene,entity,&bounds)==HENKA_SUCCESS);
    henka_physics_body_desc body={0};body.type=HENKA_PHYSICS_BODY_STATIC;
    body.transform=saved;body.material=henka_physics_material_default();
    body.collider=henka_physics_collider_box(bounds.extents);body.collider.offset=bounds.center;
    body.linked_scene=f.scene;body.linked_entity=entity;
    assert(henka_physics_body_create(f.physics,&body,&f.body)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_bind_physics(f.owner,f.physics,f.body)==HENKA_SUCCESS);
    henka_terrain_world_desc world_desc=henka_terrain_world_desc_default();
    world_desc.max_resident_regions=2U;henka_terrain_layout layout;
    assert(henka_terrain_world_desc_get_layout(&world_desc,&layout)==HENKA_SUCCESS);
    assert(henka_terrain_world_create(&world_desc,&f.terrain)==HENKA_SUCCESS);
    const henka_terrain_physics_desc terrain_physics_desc=henka_terrain_physics_desc_default();
    assert(henka_terrain_physics_create(&terrain_physics_desc,&f.terrain_physics)==HENKA_SUCCESS);
    assert(henka_terrain_world_reserve_region(f.terrain,(henka_terrain_region_id){0,0})==HENKA_SUCCESS);
    f.sample_count=layout.samples_per_region;
    f.samples=henka_calloc(f.sample_count,sizeof(*f.samples));assert(f.samples);
    for (size_t i=0;i<f.sample_count;++i){f.samples[i].height_millimeters=125;f.samples[i].material_weights[0]=255U;}
    f.baseline=(henka_terrain_region_storage_info){{0,0},4U,2U};
    assert(henka_terrain_world_apply_region_snapshot(f.terrain,f.baseline,f.samples,f.sample_count)==HENKA_SUCCESS);
    assert(henka_terrain_world_set_region_residency(f.terrain,(henka_terrain_region_id){0,0},true,false,false)==HENKA_SUCCESS);
    assert(henka_terrain_edit_history_create(f.terrain,NULL,&f.history)==HENKA_SUCCESS);
    henka_terrain_edit_command edit=henka_terrain_edit_command_default();
    edit.operation=HENKA_TERRAIN_EDIT_RAISE;edit.center_sample_x=24;edit.center_sample_z=24;edit.radius_samples=4;edit.value_millimeters=800;
    assert(henka_terrain_edit_history_apply(f.history,&edit,5U)==HENKA_SUCCESS);
    assert(fixture_refresh_collision(&f)==HENKA_SUCCESS);
    const float sample_position=24.0f*(float)world_desc.base_sample_spacing_meters;
    henka_terrain_physics_hit dirty_hit,terrain_hit;
    assert(henka_terrain_physics_sample(f.terrain_physics,sample_position,sample_position,&dirty_hit)==HENKA_SUCCESS &&
        dirty_hit.hit && dirty_hit.height_meters>0.125f);
    henka_authoring_face_id face=HENKA_AUTHORING_INVALID_ID;
    assert(henka_authoring_mesh_get_face_id_at(sandbox3d_authoring_object_get_mesh(f.owner),0,&face)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_select_component(f.owner,face,false)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_extrude_selected_face(f.owner,0.25f)==HENKA_SUCCESS);
    henka_transform moved=saved;moved.position.y=15;
    assert(henka_physics_body_set_transform(f.physics,f.body,moved,true)==HENKA_SUCCESS);
    sandbox3d_authoring_object* original=f.owner;
    henka_physics_body_state before,after;
    henka_mesh* visible=NULL,*after_mesh=NULL;
    assert(henka_physics_body_get_state(f.physics,f.body,&before)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_mesh(f.scene,entity,&visible)==HENKA_SUCCESS);
    henka_terrain_edit_history* previous_history=f.history;
    henka_terrain_world* previous_world=f.terrain;
    sandbox3d_terrain_transition_reload_desc reload={f.terrain,&f.history,fixture_baseline,
        fixture_refresh_collision,fixture_refresh,fixture_reload,&f};
    sandbox3d_terrain_transition_reload_report report;
    f.reject_prepare=true;
    assert(sandbox3d_terrain_scene_transition_reload_discard(&reload,&report)!=HENKA_SUCCESS);
    assert(report.rollback_attempted && report.rollback_succeeded && !f.slot.prepared &&
        f.owner==original && f.history==previous_history && f.terrain==previous_world);
    assert(henka_scene_get_entity_mesh(f.scene,entity,&after_mesh)==HENKA_SUCCESS && visible==after_mesh);
    assert(henka_terrain_physics_sample(f.terrain_physics,sample_position,sample_position,&terrain_hit)==HENKA_SUCCESS &&
        terrain_hit.hit && terrain_hit.height_meters==dirty_hit.height_meters);
    f.reject_prepare=false;
    f.reject_publish=true;
    assert(sandbox3d_terrain_scene_transition_reload_discard(&reload,&report)!=HENKA_SUCCESS);
    assert(report.rollback_attempted && report.rollback_succeeded && f.owner==original && f.history==previous_history && f.terrain==previous_world);
    assert(henka_physics_body_get_state(f.physics,f.body,&after)==HENKA_SUCCESS && after.transform.position.y==before.transform.position.y &&
        after.collider.data.box.half_extents.x==before.collider.data.box.half_extents.x);
    assert(henka_scene_get_entity_mesh(f.scene,entity,&after_mesh)==HENKA_SUCCESS && visible==after_mesh);
    assert(henka_terrain_physics_sample(f.terrain_physics,sample_position,sample_position,&terrain_hit)==HENKA_SUCCESS &&
        terrain_hit.hit && terrain_hit.height_meters==dirty_hit.height_meters);
    f.reject_publish=false;
    assert(sandbox3d_terrain_scene_transition_reload_discard(&reload,&report)==HENKA_SUCCESS);
    assert(report.restored_region_count==1U && f.terrain==previous_world);
    assert(henka_terrain_physics_sample(f.terrain_physics,sample_position,sample_position,&terrain_hit)==HENKA_SUCCESS &&
        terrain_hit.hit && terrain_hit.height_meters==0.125f);
    assert(sandbox3d_authoring_object_get_entity(f.owner)==entity);
    henka_mesh* borrowed_after=NULL;
    assert(henka_scene_get_entity_mesh(f.scene,outside,&borrowed_after)==HENKA_SUCCESS && borrowed_after==borrowed_coordinator_mesh);

    assert(henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(f.owner)).vertices==8U);
    assert(henka_physics_body_get_state(f.physics,f.body,&after)==HENKA_SUCCESS &&
        after.linked_scene==f.scene && after.linked_entity==entity && after.transform.position.y==saved.position.y &&
        after.initial_transform.position.y==saved.position.y && after.collider.data.box.half_extents.x==bounds.extents.x);
#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
    fixture_render_restored_model(&f,entity);
#endif
    sandbox3d_authoring_object_unbind_physics(f.owner);sandbox3d_authoring_object_destroy(f.owner);
    henka_physics_world_destroy(f.physics);sandbox3d_game_authoring_destroy(f.authoring);henka_scene_destroy(f.scene);
    henka_terrain_physics_destroy(f.terrain_physics);
    henka_terrain_edit_history_destroy(f.history);henka_terrain_world_destroy(f.terrain);henka_free(f.samples);
    assert(remove(source_path)==0);henka_free(source_path);
    char path[512];
    assert(snprintf(path,sizeof(path),"%s/scene.hscene",root)>0 && remove(path)==0);
    assert(snprintf(path,sizeof(path),"%s/henka.project",root)>0 && remove(path)==0);
    assert(REMOVE_DIRECTORY(root)==0);
    puts("Native editor + terrain history rollback and same-world reload PASS");
}
#endif

#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
static double fixture_cyan_upper_centroid(const char* path)
{
    size_t size=0U;unsigned char* bytes=fixture_read_capture(path,&size);
    const uint32_t width=fixture_bmp_u32(bytes+18U),height=(uint32_t)(-(int32_t)fixture_bmp_u32(bytes+22U));
    const size_t stride=(size_t)(((uint64_t)width*3U+3U)&~UINT64_C(3));
    size_t count=0U;double sum=0.0;
    for (uint32_t y=height/5U;y<height/2U;++y)
        for (uint32_t x=width/8U;x<width*7U/8U;++x)
        {
            const size_t at=54U+(size_t)y*stride+(size_t)x*3U;
            const int red=bytes[at+2U];
            if ((int)bytes[at]-red>35 && (int)bytes[at+1U]-red>35)
            {++count;sum+=(double)x;}
        }
    henka_free(bytes);
    assert(count>100U);
    return sum/(double)count/(double)width;
}

static void test_native_source_transaction_sharing(henka_engine* engine, const char* parent)
{
    char root[256],path[512],shared_path[512];
    assert(snprintf(root,sizeof(root),"%s/source-sharing",parent)>0 && CREATE_DIRECTORY(root)==0);
    const henka_authoring_mesh_desc desc={16,32,16,4};
    henka_authoring_mesh* box=NULL;
    assert(henka_authoring_mesh_create_box(&desc,2,3,4,&box)==HENKA_SUCCESS);
    assert(snprintf(shared_path,sizeof(shared_path),"%s/shared.hams",root)>0);
    assert(henka_authoring_mesh_save_file_new(box,shared_path)==HENKA_SUCCESS);
    assert(snprintf(path,sizeof(path),"%s/distinct.hams",root)>0);
    assert(henka_authoring_mesh_save_file_new(box,path)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(box);box=NULL;
    henka_scene_document* document=NULL;
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    henka_scene_document_id ids[3]={0};
    for (size_t i=0;i<3;++i)
    {
        henka_scene_document_object object=henka_scene_document_object_default();
        assert(snprintf(object.name,sizeof(object.name),"Native instance %zu",i)>0);
        object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
        assert(snprintf(object.source.path,sizeof(object.source.path),"%s",i==2?"distinct.hams":"shared.hams")>0);
        object.transform.position.x=(float)i*4.0f;
        object.renderer.material_override=true;
        object.renderer.base_color=(henka_vec4){0.2f+(float)i*.2f,0.3f,0.4f,1.0f};
        assert(henka_scene_document_add_object(document,&object,&ids[i])==HENKA_SUCCESS);
    }
    assert(henka_scene_document_save_file(document,root,"scene.hscene")==HENKA_SUCCESS);
    henka_scene* scene=NULL;sandbox3d_game_authoring* authoring=NULL;
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&scene,&authoring)==HENKA_SUCCESS);
    henka_entity entities[3];henka_mesh* meshes[3]={0};
    for (size_t i=0;i<3;++i)
    {
        henka_bounds bounds;henka_material material;henka_transform transform;
        assert(sandbox3d_game_authoring_get_entity_for_document_id(authoring,ids[i],&entities[i])==HENKA_SUCCESS);
        assert(henka_scene_get_entity_mesh(scene,entities[i],&meshes[i])==HENKA_SUCCESS && meshes[i]);
        assert(henka_scene_get_entity_local_bounds(scene,entities[i],&bounds)==HENKA_SUCCESS && fabsf(bounds.extents.x-1)<1e-5f);
        assert(henka_scene_get_entity_material(scene,entities[i],&material)==HENKA_SUCCESS && fabsf(material.base_color.x-(0.2f+(float)i*.2f))<1e-5f);
        assert(henka_scene_get_entity_transform(scene,entities[i],&transform)==HENKA_SUCCESS && transform.position.x==(float)i*4.0f);
    }
    printf("Exact native source identity: same=%d distinct=%d\n",meshes[0]==meshes[1],meshes[0]!=meshes[2]);fflush(stdout);
    assert(meshes[0]==meshes[1] && meshes[0]!=meshes[2]);
    henka_entity borrower=henka_scene_create_entity_named(scene,"Non-document mesh borrower");
    assert(borrower!=HENKA_INVALID_ENTITY);
    henka_scene_geometry_change geometry={0};
    geometry.entity=borrower;geometry.mesh=meshes[0];
    assert(henka_scene_get_entity_local_bounds(scene,entities[0],&geometry.bounds)==HENKA_SUCCESS);
    assert(henka_scene_set_geometry_batch(scene,&geometry,1)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_create_box(&desc,6,3,4,&box)==HENKA_SUCCESS);
    henka_mesh* edited=NULL;
    assert(henka_mesh_create_from_authoring_mesh(engine,box,&edited)==HENKA_SUCCESS);
    geometry.entity=entities[0];geometry.mesh=edited;
    assert(henka_authoring_mesh_get_bounds(box,&geometry.bounds.center,&geometry.bounds.extents)==HENKA_SUCCESS);
    assert(henka_scene_set_geometry_batch(scene,&geometry,1)==HENKA_SUCCESS);
    henka_mesh* check=NULL;
    assert(henka_scene_get_entity_mesh(scene,entities[1],&check)==HENKA_SUCCESS && check==meshes[0]);
    assert(henka_authoring_mesh_save_file(box,shared_path)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(box);box=NULL;
    assert(sandbox3d_game_authoring_reload(authoring,root)==HENKA_SUCCESS);
    henka_mesh_destroy(edited);
    henka_mesh* fresh[3]={0};
    for(size_t i=0;i<3;++i)
    {
        henka_bounds bounds;
        assert(henka_scene_get_entity_mesh(scene,entities[i],&fresh[i])==HENKA_SUCCESS && fresh[i]);
        assert(henka_scene_get_entity_local_bounds(scene,entities[i],&bounds)==HENKA_SUCCESS);
        assert(fabsf(bounds.extents.x-(i==2?1.0f:3.0f))<1e-5f);
    }
    assert(fresh[0]==fresh[1] && fresh[0]!=fresh[2] && fresh[0]!=meshes[0]);
    assert(henka_scene_get_entity_mesh(scene,borrower,&check)==HENKA_SUCCESS && check==meshes[0]);
    /* A later invalid source must not publish any earlier prepared mesh. */
    henka_scene_document_object object;
    assert(henka_scene_document_get_object(document,ids[2],&object)==HENKA_SUCCESS);
    assert(snprintf(object.source.path,sizeof(object.source.path),"missing.hams")>0);
    assert(henka_scene_document_set_object(document,&object)==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(document,root,"scene.hscene")==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_reload(authoring,root)!=HENKA_SUCCESS);
    for(size_t i=0;i<3;++i)
        assert(henka_scene_get_entity_mesh(scene,entities[i],&check)==HENKA_SUCCESS && check==fresh[i]);
    assert(henka_scene_get_entity_mesh(scene,borrower,&check)==HENKA_SUCCESS && check==meshes[0]);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);henka_scene_document_destroy(document);
    assert(remove(shared_path)==0);
    assert(snprintf(path,sizeof(path),"%s/distinct.hams",root)>0 && remove(path)==0);
    assert(snprintf(path,sizeof(path),"%s/scene.hscene",root)>0 && remove(path)==0);
    /* Explicit Open without Save should not create a project manifest. */
    assert(REMOVE_DIRECTORY(root)==0);
    puts("Native source sharing, independent instance edits, fresh reload, external borrower and rollback PASS");
}

static void test_native_play_animation(henka_engine* engine,const char* parent)
{
    char root[256],path[512],captures[5][512];
    assert(snprintf(root,sizeof(root),"%s/rig-play",parent)>0 && CREATE_DIRECTORY(root)==0);
    henka_scene* authored=NULL;
    sandbox3d_game_authoring* coordinator=NULL;
    henka_authoring_mesh* mesh=NULL;
    henka_skeleton rig={0};
    henka_skin_binding* binding=NULL;
    henka_skeletal_clip* slots[3]={NULL,NULL,NULL};
    henka_settings* metadata=NULL;
    sandbox3d_paint paint={0};
    henka_authoring_modifier_recipe recipe={0};
    const henka_authoring_mesh_desc desc={16,32,16,4};
    const henka_camera initial_camera=henka_camera_create_perspective(1.0f,4.0f/3.0f,0.1f,100.0f);
    henka_camera camera=initial_camera;
    camera.position=(henka_vec3){0,0,6};
    assert(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    assert(henka_scene_create(&authored)==HENKA_SUCCESS);
    assert(henka_scene_set_camera(authored,&camera)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_create(authored,"",&coordinator)==HENKA_SUCCESS);
    henka_entity entities[2]={henka_scene_create_entity_named(authored,"Cyan rig"),
        henka_scene_create_entity_named(authored,"Red rig")};
    henka_scene_document_id ids[2]={0,0};
    henka_material material=henka_material_default();
    assert(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&material.shader)==HENKA_SUCCESS);
    for (size_t i=0U;i<2U;++i)
    {
        assert(entities[i]!=0U);
        henka_transform t=henka_transform_identity();t.position.x=i?1.3f:-0.7f;
        material.base_color=i?(henka_vec4){.8f,.10f,.06f,1.0f}:(henka_vec4){.15f,.75f,.9f,1.0f};
        assert(henka_scene_set_entity_transform(authored,entities[i],t)==HENKA_SUCCESS);
        assert(henka_scene_set_entity_material(authored,entities[i],material)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_register_entity(coordinator,entities[i],&ids[i])==HENKA_SUCCESS);
    }
    assert(henka_authoring_mesh_create_box(&desc,.55f,2,.4f,&mesh)==HENKA_SUCCESS);
    henka_skeleton_bone root_bone={0},flex={0};uint32_t id=0U;
    assert(snprintf(root_bone.name,sizeof(root_bone.name),"root")>0);
    root_bone.parent=HENKA_SKELETON_NO_PARENT;root_bone.rest=henka_transform_identity();
    root_bone.rest.position.y=-1.0f;root_bone.length=1.0f;
    assert(snprintf(flex.name,sizeof(flex.name),"flex")>0);
    flex.parent=0U;flex.rest=henka_transform_identity();flex.rest.position.y=1.0f;flex.length=1.0f;
    assert(henka_skeleton_append(&rig,&root_bone,&id)==HENKA_SUCCESS && id==0U);
    assert(henka_skeleton_append(&rig,&flex,&id)==HENKA_SUCCESS && id==1U);
    assert(henka_skin_binding_create(mesh,&rig,2U,&binding)==HENKA_SUCCESS);
    size_t vertices=0U;
    for (size_t i=0U;i<desc.max_vertices;++i)
    {
        henka_authoring_vertex_id vertex;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&vertex)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* value=henka_authoring_mesh_get_vertex(mesh,vertex);
        assert(value);
        const henka_skin_influence influence={value->position.y>0.0f?1U:0U,1.0f};
        const henka_skin_weights weights={1U,&influence};
        assert(henka_skin_binding_set_weights(binding,vertex,&weights)==HENKA_SUCCESS);
        ++vertices;
    }
    assert(vertices==8U);
    assert(henka_skeletal_clip_create(&rig,1000U,&slots[1])==HENKA_SUCCESS);
    henka_skeletal_key key={1U,0U,flex.rest,HENKA_SKELETAL_LINEAR};
    assert(henka_skeletal_clip_set_key(slots[1],&key)==HENKA_SUCCESS);
    assert(henka_skeletal_clip_create(&rig,1000U,&slots[2])==HENKA_SUCCESS);
    assert(henka_skeletal_clip_set_key(slots[2],&key)==HENKA_SUCCESS);
    key.tick=1000U;key.local.rotation=henka_quat_from_axis_angle((henka_vec3){0,0,1},-.7853981634f);
    assert(henka_skeletal_clip_set_key(slots[1],&key)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_encode_rig(&recipe,&paint,NULL,NULL,NULL,&rig,&metadata)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_binding(metadata,binding)==HENKA_SUCCESS);
    // Selected editor slot zero is deliberately empty. Gameplay activation is explicit.
    assert(sandbox3d_scene_metadata_attach_clips(metadata,slots,3U,0U)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry sources[]={{ids[0],mesh,metadata,NULL},{ids[1],mesh,metadata,NULL}};
    assert(sandbox3d_game_authoring_save_as_native_geometry(coordinator,root,"scene.hscene",sources,2U)==HENKA_SUCCESS);
    char* asset_paths[4]={NULL,NULL,NULL,NULL};
    unsigned char* original[5]={NULL,NULL,NULL,NULL,NULL};size_t lengths[5]={0,0,0,0,0};
    for (size_t i=0U;i<2U;++i)
    {
        henka_scene_document_object object;
        assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,entities[i],&ids[i],&object)==HENKA_SUCCESS);
        assert(henka_path_resolve_confined(root,object.source.path,&asset_paths[i*2U])==HENKA_SUCCESS);
        assert(henka_path_resolve_confined(root,object.source.native_metadata_path,&asset_paths[i*2U+1U])==HENKA_SUCCESS);
        original[i*2U]=fixture_read_bytes(asset_paths[i*2U],&lengths[i*2U]);
        original[i*2U+1U]=fixture_read_bytes(asset_paths[i*2U+1U],&lengths[i*2U+1U]);
    }
    assert(snprintf(path,sizeof(path),"%s/scene.hscene",root)>0);
    original[4]=fixture_read_bytes(path,&lengths[4]);
    sandbox3d_game_authoring_destroy(coordinator);coordinator=NULL;
    henka_scene_destroy(authored);authored=NULL;
    henka_settings_destroy(metadata);henka_skin_binding_destroy(binding);henka_skeletal_clip_destroy(slots[1]);
    henka_skeletal_clip_destroy(slots[2]);
    henka_skeleton_destroy(&rig);henka_authoring_mesh_destroy(mesh);

    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&authored,&coordinator)==HENKA_SUCCESS);
    henka_mesh* rest[2]={NULL,NULL},*runtime[2]={NULL,NULL};
    for (size_t i=0U;i<2U;++i)
    {
        assert(sandbox3d_game_authoring_get_entity_for_document_id(coordinator,ids[i],&entities[i])==HENKA_SUCCESS);
        assert(henka_scene_get_entity_mesh(authored,entities[i],&rest[i])==HENKA_SUCCESS && rest[i]);
    }
    assert(sandbox3d_game_authoring_transition_native_clip(coordinator,ids[0],2U,HENKA_SKELETAL_LOOP,1000U)==HENKA_ERROR_INVALID_STATE);
    assert(sandbox3d_game_authoring_play_native_clip(coordinator,ids[0],1U,HENKA_SKELETAL_CLAMP)==HENKA_ERROR_INVALID_STATE);
    assert(sandbox3d_game_authoring_start_play(coordinator)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(coordinator);
    assert(play && play!=authored);
    assert(henka_scene_get_entity_mesh(play,entities[0],&runtime[0])==HENKA_SUCCESS && runtime[0]==rest[0]);
    assert(sandbox3d_game_authoring_play_native_clip(coordinator,ids[0],0U,HENKA_SKELETAL_CLAMP)!=HENKA_SUCCESS);
    assert(henka_scene_get_entity_mesh(play,entities[0],&runtime[0])==HENKA_SUCCESS && runtime[0]==rest[0]);
    assert(sandbox3d_game_authoring_play_native_clip(coordinator,ids[0],1U,HENKA_SKELETAL_CLAMP)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_play_native_clip(coordinator,ids[1],1U,HENKA_SKELETAL_LOOP)==HENKA_SUCCESS);
    for (size_t i=0U;i<2U;++i)
        assert(henka_scene_get_entity_mesh(play,entities[i],&runtime[i])==HENKA_SUCCESS && runtime[i]!=rest[i]);
    assert(runtime[0]!=runtime[1]);
    assert(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    for (size_t i=0U;i<5U;++i)
        assert(snprintf(captures[i],sizeof(captures[i]),"%s/pose-%zu.bmp",root,i)>0);
    assert(fixture_render_capture(engine,play,captures[0])==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_pause_play(coordinator)==HENKA_SUCCESS);
    size_t slot=0U;uint64_t phase=UINT64_MAX;bool playing=false;
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)==HENKA_SUCCESS &&
        slot==1U && phase==0U && playing);
    assert(sandbox3d_game_authoring_tick_play(coordinator)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_advance_play(coordinator,1.0)==HENKA_ERROR_INVALID_ARGUMENT);
    for (size_t i=0U;i<30U;++i) assert(sandbox3d_game_authoring_step_play(coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)==HENKA_SUCCESS && phase==500U && playing);
    assert(fixture_render_capture(engine,play,captures[1])==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_resume_play(coordinator)==HENKA_SUCCESS);
    for (size_t i=0U;i<30U;++i) assert(sandbox3d_game_authoring_tick_play(coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)==HENKA_SUCCESS && phase==1000U && !playing);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[1],&slot,&phase,&playing)==HENKA_SUCCESS && phase==0U && playing);
    assert(fixture_render_capture(engine,play,captures[2])==HENKA_SUCCESS);
    double x[3]={fixture_cyan_upper_centroid(captures[0]),fixture_cyan_upper_centroid(captures[1]),fixture_cyan_upper_centroid(captures[2])};
    printf("Native Play rendered joint movement %.5f -> %.5f -> %.5f\n",x[0],x[1],x[2]);
    assert(x[1]-x[0]>0.012 && x[2]-x[1]>0.008);
    assert(sandbox3d_game_authoring_pause_play(coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_transition_native_clip(coordinator,ids[0],0U,HENKA_SKELETAL_LOOP,1000U)==HENKA_ERROR_ASSET_SOURCE);
    assert(sandbox3d_game_authoring_transition_native_clip(coordinator,ids[0],2U,HENKA_SKELETAL_LOOP,0U)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(sandbox3d_game_authoring_transition_native_clip(coordinator,ids[0],SIZE_MAX,HENKA_SKELETAL_LOOP,1000U)==HENKA_ERROR_ASSET_SOURCE);
    /* A failed explicit reload cannot replace the active snapshot. The fade
     * must still use the original validated slots without reading the file. */
    fixture_write_bytes(asset_paths[1],original[1],1U);
    assert(sandbox3d_game_authoring_play_native_clip(coordinator,ids[0],2U,HENKA_SKELETAL_LOOP)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_transition_native_clip(coordinator,ids[0],2U,HENKA_SKELETAL_LOOP,1000U)==HENKA_SUCCESS);
    fixture_write_bytes(asset_paths[1],original[1],lengths[1]);
    assert(sandbox3d_game_authoring_transition_native_clip(coordinator,ids[0],1U,HENKA_SKELETAL_LOOP,10U)==HENKA_ERROR_INVALID_STATE);
    for (size_t i=0U;i<30U;++i) assert(sandbox3d_game_authoring_step_play(coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)==HENKA_SUCCESS &&
        slot==1U && phase==1000U && playing);
    sandbox3d_native_fade fade;
    assert(sandbox3d_game_authoring_get_native_fade(coordinator,ids[0],&fade));
    assert(fade.target_slot==2U && fade.target_phase_ms==500U && fade.elapsed_ms==500U && fade.duration_ms==1000U);
    assert(!sandbox3d_game_authoring_get_native_fade(coordinator,ids[1],&fade) && fade.duration_ms==0U);
    assert(fixture_render_capture(engine,play,captures[3])==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_resume_play(coordinator)==HENKA_SUCCESS);
    for (size_t i=0U;i<30U;++i) assert(sandbox3d_game_authoring_tick_play(coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)==HENKA_SUCCESS &&
        slot==2U && phase==0U && playing);
    assert(!sandbox3d_game_authoring_get_native_fade(coordinator,ids[0],&fade));
    assert(fixture_render_capture(engine,play,captures[4])==HENKA_SUCCESS);
    const double halfway=fixture_cyan_upper_centroid(captures[3]);
    const double restored=fixture_cyan_upper_centroid(captures[4]);
    printf("Native Play crossfade %.5f -> %.5f -> %.5f\n",x[2],halfway,restored);
    assert(fabs(halfway-x[1])<1.0/320.0 && fabs(restored-x[0])<1.0/320.0);
    for (size_t i=0U;i<2U;++i)
    {
        henka_mesh* actual=NULL;
        assert(henka_scene_get_entity_mesh(authored,entities[i],&actual)==HENKA_SUCCESS && actual==rest[i]);
        assert(henka_scene_get_entity_mesh(play,entities[i],&runtime[i])==HENKA_SUCCESS && runtime[i]!=rest[i]);
    }
    assert(sandbox3d_game_authoring_advance_play(coordinator,-1.0)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(sandbox3d_game_authoring_advance_play(coordinator,NAN)==HENKA_ERROR_INVALID_ARGUMENT);
    const unsigned rates[] = {30U,60U,144U};
    for (size_t rate=0; rate<3; ++rate)
    {
        for (unsigned frame=0; frame<rates[rate]/2U; ++frame)
            assert(sandbox3d_game_authoring_advance_play(coordinator,1.0/rates[rate])==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[1],&slot,&phase,&playing)==HENKA_SUCCESS);
        assert(phase==(rate==1 ? 0U : 500U) && playing);
    }
    assert(sandbox3d_game_authoring_advance_play(coordinator,0.5)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_advance_play(coordinator,0.0)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[1],&slot,&phase,&playing)==HENKA_SUCCESS);
    assert(phase==0U && playing);
    assert(sandbox3d_game_authoring_play_native_clip(coordinator,ids[0],1U,HENKA_SKELETAL_CLAMP)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_transition_native_clip(coordinator,ids[0],2U,HENKA_SKELETAL_LOOP,1U)==HENKA_SUCCESS);
    /* Rate sweeps legitimately replace both runtime meshes. Capture their
     * current authoritative identities immediately before failure injection,
     * not a stale pointer from a previously destroyed pose mesh. */
    for (size_t i=0U;i<2U;++i)
    {
        assert(henka_scene_get_entity_mesh(play,entities[i],&runtime[i])==HENKA_SUCCESS && runtime[i]!=rest[i]);
        assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[i],&slot,&phase,&playing)==HENKA_SUCCESS && phase==0U);
    }
    henka_memory_test_fail_after(0U);
    const henka_result failed=sandbox3d_game_authoring_tick_play(coordinator);
    henka_memory_test_disable_failures();
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)==HENKA_SUCCESS && slot==1U);
    assert(sandbox3d_game_authoring_get_native_fade(coordinator,ids[0],&fade) &&
        fade.duration_ms==1U && fade.elapsed_ms==0U && fade.target_phase_ms==0U);
    assert(failed!=HENKA_SUCCESS && sandbox3d_game_authoring_get_play_state(coordinator)==SANDBOX3D_PLAY_SESSION_PAUSED_ERROR);
    for (size_t i=0U;i<2U;++i)
    {
        henka_mesh* actual=NULL;
        assert(henka_scene_get_entity_mesh(play,entities[i],&actual)==HENKA_SUCCESS && actual==runtime[i]);
        assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[i],&slot,&phase,&playing)==HENKA_SUCCESS && phase==0U);
    }
    assert(sandbox3d_game_authoring_stop_play(coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_start_play(coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stop_play(coordinator)==HENKA_SUCCESS);
    /* Keep the existing independent explicit-start/legacy test and exact
       bytes verification before the separate authored-startup phase. */
    for (size_t i=0U;i<5U;++i)
    {
        const char* source=i<4U?asset_paths[i]:path;
        size_t length=0U;unsigned char* after=fixture_read_bytes(source,&length);
        assert(length==lengths[i] && !memcmp(after,original[i],length));
        henka_free(after);
    }
    sandbox3d_game_authoring_destroy(coordinator);coordinator=NULL;
    henka_scene_destroy(authored);authored=NULL;
    /* Start opt-in on only one object. This owned fixture updates its
     * existing metadata file to the exact v7 schema without weakening
     * the preceding native Save/Open and legacy v6 contract. */
    henka_scene_document* startup_document=NULL;
    assert(henka_scene_document_create(&startup_document)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(startup_document,root,"scene.hscene")==HENKA_SUCCESS);
    sandbox3d_native_scene_metadata startup_decoded={0};
    henka_settings* startup_settings=NULL;
    henka_scene_document_object startup_object;
    assert(henka_scene_document_get_object(startup_document,ids[0],&startup_object)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_load(root,&startup_object,&startup_settings,&startup_decoded)==HENKA_SUCCESS);
    assert(!startup_decoded.startup_clip_enabled && startup_decoded.active_slot==0U);
    assert(sandbox3d_scene_metadata_attach_startup_clip(startup_settings,startup_decoded.clips,
        startup_decoded.slots,1U,HENKA_SKELETAL_CLAMP)==HENKA_SUCCESS);
    assert(henka_settings_save_file(startup_settings,asset_paths[1])==HENKA_SUCCESS);
    henka_settings_destroy(startup_settings);startup_settings=NULL;sandbox3d_scene_metadata_destroy(&startup_decoded);
    size_t startup_bytes_size=0U;unsigned char* startup_bytes=fixture_read_bytes(asset_paths[1],&startup_bytes_size);
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&authored,&coordinator)==HENKA_SUCCESS);
    for(size_t i=0U;i<2U;++i)
    {
        assert(sandbox3d_game_authoring_get_entity_for_document_id(coordinator,ids[i],&entities[i])==HENKA_SUCCESS);
        assert(henka_scene_get_entity_mesh(authored,entities[i],&rest[i])==HENKA_SUCCESS && rest[i]);
    }
    /* Externally damaged second opt-in after valid open: first candidate
       may prepare, but the failed second cannot publish any Play state. */
    assert(henka_scene_document_get_object(startup_document,ids[1],&startup_object)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_load(root,&startup_object,&startup_settings,&startup_decoded)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_startup_clip(startup_settings,startup_decoded.clips,
        startup_decoded.slots,1U,HENKA_SKELETAL_LOOP)==HENKA_SUCCESS);
    assert(henka_settings_set_string(startup_settings,"gameplay.startup_slot","0")==HENKA_SUCCESS);
    assert(henka_settings_save_file(startup_settings,asset_paths[3])==HENKA_SUCCESS);
    henka_settings_destroy(startup_settings);startup_settings=NULL;sandbox3d_scene_metadata_destroy(&startup_decoded);
    const size_t candidate_baseline=henka_memory_get_allocation_count();
    assert(sandbox3d_game_authoring_start_play(coordinator)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_play_state(coordinator)==SANDBOX3D_PLAY_SESSION_STOPPED &&
        !sandbox3d_game_authoring_get_play_scene(coordinator));
    assert(henka_memory_get_allocation_count()==candidate_baseline);
    for(size_t i=0U;i<2U;++i)
    {
        henka_mesh* actual=NULL;
        assert(henka_scene_get_entity_mesh(authored,entities[i],&actual)==HENKA_SUCCESS && actual==rest[i]);
    }
    fixture_write_bytes(asset_paths[3],original[3],lengths[3]);
    henka_memory_test_fail_after(0U);
    const henka_result startup_oom=sandbox3d_game_authoring_start_play(coordinator);
    henka_memory_test_disable_failures();
    assert(startup_oom!=HENKA_SUCCESS && !sandbox3d_game_authoring_get_play_scene(coordinator));
    assert(henka_memory_get_allocation_count()==candidate_baseline);
    assert(sandbox3d_game_authoring_start_play(coordinator)==HENKA_SUCCESS);
    play=sandbox3d_game_authoring_get_play_scene(coordinator);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)==HENKA_SUCCESS && slot==1U && phase==0U && playing);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[1],&slot,&phase,&playing)!=HENKA_SUCCESS);
    assert(henka_scene_get_entity_mesh(play,entities[0],&runtime[0])==HENKA_SUCCESS && runtime[0]!=rest[0]);
    assert(henka_scene_get_entity_mesh(play,entities[1],&runtime[1])==HENKA_SUCCESS && runtime[1]==rest[1]);
    assert(fixture_render_capture(engine,play,captures[0])==HENKA_SUCCESS);
    for(size_t i=0U;i<30U;++i)assert(sandbox3d_game_authoring_tick_play(coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)==HENKA_SUCCESS && phase==500U && playing);
    assert(fixture_render_capture(engine,play,captures[1])==HENKA_SUCCESS);
    assert(fixture_cyan_upper_centroid(captures[1])-fixture_cyan_upper_centroid(captures[0])>.012);
    assert(sandbox3d_game_authoring_stop_play(coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_start_play(coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)==HENKA_SUCCESS && slot==1U && phase==0U);
    assert(sandbox3d_game_authoring_stop_play(coordinator)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(coordinator);henka_scene_destroy(authored);
    coordinator=NULL;authored=NULL;
    /* Independent reuse fixture: same animated clip, but every vertex of
       the second immutable binding uses the unchanged root joint. A moving
       unused flex joint must not allocate or replace its exact render mesh. */
    assert(henka_scene_document_get_object(startup_document,ids[1],&startup_object)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_load(root,&startup_object,&startup_settings,&startup_decoded)==HENKA_SUCCESS);
    const henka_authoring_mesh* static_rest=henka_skin_binding_get_rest_mesh(startup_decoded.binding);
    const henka_authoring_mesh_desc static_desc=henka_authoring_mesh_get_desc(static_rest);
    for(size_t i=0U;i<static_desc.max_vertices;++i)
    {
        henka_authoring_vertex_id v;
        if(henka_authoring_mesh_get_vertex_id_at(static_rest,i,&v)!=HENKA_SUCCESS)continue;
        const henka_skin_influence influence={0U,1.0f};
        const henka_skin_weights weights={1U,&influence};
        assert(henka_skin_binding_set_weights(startup_decoded.binding,v,&weights)==HENKA_SUCCESS);
    }
    henka_settings* static_settings=NULL;
    assert(sandbox3d_scene_metadata_encode_rig(&recipe,&paint,NULL,NULL,NULL,
        henka_skin_binding_get_skeleton(startup_decoded.binding),&static_settings)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_binding(static_settings,startup_decoded.binding)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_clips(static_settings,startup_decoded.clips,
        startup_decoded.slots,0U)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_startup_clip(static_settings,startup_decoded.clips,
        startup_decoded.slots,1U,HENKA_SKELETAL_LOOP)==HENKA_SUCCESS);
    assert(henka_settings_save_file(static_settings,asset_paths[3])==HENKA_SUCCESS);
    henka_settings_destroy(static_settings);
    henka_settings_destroy(startup_settings);startup_settings=NULL;sandbox3d_scene_metadata_destroy(&startup_decoded);
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&authored,&coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_start_play(coordinator)==HENKA_SUCCESS);
    play=sandbox3d_game_authoring_get_play_scene(coordinator);
    for(size_t i=0U;i<2U;++i)
    {
        assert(sandbox3d_game_authoring_get_entity_for_document_id(coordinator,ids[i],&entities[i])==HENKA_SUCCESS);
        assert(henka_scene_get_entity_mesh(authored,entities[i],&rest[i])==HENKA_SUCCESS);
        assert(henka_scene_get_entity_mesh(play,entities[i],&runtime[i])==HENKA_SUCCESS && runtime[i]!=rest[i]);
    }
    henka_scene_object_info before_static={0};
    assert(henka_scene_get_entity_info(play,entities[1],&before_static)==HENKA_SUCCESS&&before_static.has_bounds);
    assert(sandbox3d_game_authoring_tick_play(coordinator)==HENKA_SUCCESS);
    henka_mesh* changed=NULL,*same=NULL;
    assert(henka_scene_get_entity_mesh(play,entities[0],&changed)==HENKA_SUCCESS&&changed!=runtime[0]);
    assert(henka_scene_get_entity_mesh(play,entities[1],&same)==HENKA_SUCCESS&&same==runtime[1]);
    /* Even if a runtime attachment is disturbed, republish the exact same
       validated cached geometry and bounds after the next fixed tick. */
    henka_scene_geometry_change disturbance={entities[1],rest[1],before_static.local_bounds};
    disturbance.bounds.extents.x*=.5f;
    assert(henka_scene_set_geometry_batch(play,&disturbance,1U)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_tick_play(coordinator)==HENKA_SUCCESS);
    henka_scene_object_info restored_static={0};
    assert(henka_scene_get_entity_mesh(play,entities[1],&same)==HENKA_SUCCESS&&same==runtime[1]);
    assert(henka_scene_get_entity_info(play,entities[1],&restored_static)==HENKA_SUCCESS&&restored_static.has_bounds&&
        !memcmp(&restored_static.local_bounds,&before_static.local_bounds,sizeof(henka_bounds)));
    for(size_t i=2U;i<30U;++i)
    {
        assert(sandbox3d_game_authoring_tick_play(coordinator)==HENKA_SUCCESS);
        assert(henka_scene_get_entity_mesh(play,entities[1],&same)==HENKA_SUCCESS&&same==runtime[1]);
    }
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[1],&slot,&phase,&playing)==HENKA_SUCCESS&&phase==500U&&playing);
    for(size_t i=30U;i<60U;++i)
    {
        assert(sandbox3d_game_authoring_tick_play(coordinator)==HENKA_SUCCESS);
        assert(henka_scene_get_entity_mesh(play,entities[1],&same)==HENKA_SUCCESS&&same==runtime[1]);
    }
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[1],&slot,&phase,&playing)==HENKA_SUCCESS&&phase==0U&&playing);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[0],&slot,&phase,&playing)==HENKA_SUCCESS&&phase==1000U&&!playing);
    henka_memory_test_fail_after(0U);
    const henka_result static_failure=sandbox3d_game_authoring_tick_play(coordinator);
    henka_memory_test_disable_failures();
    assert(static_failure!=HENKA_SUCCESS&&sandbox3d_game_authoring_get_play_state(coordinator)==SANDBOX3D_PLAY_SESSION_PAUSED_ERROR);
    assert(sandbox3d_game_authoring_get_native_clip_state(coordinator,ids[1],&slot,&phase,&playing)==HENKA_SUCCESS&&phase==0U&&playing);
    assert(henka_scene_get_entity_mesh(play,entities[1],&same)==HENKA_SUCCESS&&same==runtime[1]);
    assert(sandbox3d_game_authoring_stop_play(coordinator)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(coordinator);henka_scene_destroy(authored);
    fixture_write_bytes(asset_paths[3],original[3],lengths[3]);
    puts("Native exact used-joint reuse: distinct unused flex, geometry identity, authoritative republish, loop and failure rollback PASS");
    henka_scene_document_destroy(startup_document);
    for(size_t i=0U;i<5U;++i)
    {
        const char* source=i<4U?asset_paths[i]:path;size_t length=0;
        unsigned char* after=fixture_read_bytes(source,&length);
        const unsigned char* expect=i==1U?startup_bytes:original[i];
        const size_t expected_size=i==1U?startup_bytes_size:lengths[i];
        assert(length==expected_size && !memcmp(after,expect,length));henka_free(after);henka_free(original[i]);
    }
    henka_free(startup_bytes);
    puts("Authored gameplay startup: independent selected slot, actual pixels, late malformed rollback, OOM, Stop/restart and unchanged bytes PASS");
    for (size_t i=0U;i<4U;++i){assert(remove(asset_paths[i])==0);henka_free(asset_paths[i]);}
    for (size_t i=0U;i<5U;++i)assert(remove(captures[i])==0);
    assert(remove(path)==0);
    assert(snprintf(path,sizeof(path),"%s/henka.project",root)>0 && remove(path)==0);
    assert(REMOVE_DIRECTORY(root)==0);
    puts("Native authored Play rig: explicit slots, pause/step, loop/clamp, frame pixels, rollback, authored bytes PASS");
}
#endif

#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
static void verify_store_play(const char* project)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_engine_config config={0};
    config.application_name="Native store Play";
    config.window_width=640;
    config.window_height=360;
    config.window_start_hidden=true;
    config.asset_base_path=".";
    henka_engine* engine=NULL;
    henka_scene* edit=NULL;
    sandbox3d_game_authoring* coordinator=NULL;
    henka_scene_document* document=NULL;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(document,project,"court.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_get_object_count(document)==91U);
    assert(sandbox3d_game_authoring_open_project_with_engine(project,engine,&edit,&coordinator)==HENKA_SUCCESS);
    /* Exercise the exact editor-attachment helper separately from the Play
     * coordinator. Valid planar lettering is editable without a fabricated
     * collider; explicitly authored matching slabs keep real box bindings. */
    henka_camera saved_camera,actual_camera;
    assert(henka_scene_document_get_camera(document,&saved_camera)==HENKA_SUCCESS);
    assert(henka_scene_get_camera(edit,&actual_camera)==HENKA_SUCCESS && henka_camera_equal(&saved_camera,&actual_camera));
    henka_physics_world* editor_world=NULL;
    assert(henka_physics_world_create(&editor_world)==HENKA_SUCCESS);
    sandbox3d_authoring_object* owners[91]={0};
    henka_physics_body_id panes[2]={HENKA_INVALID_PHYSICS_BODY_ID,HENKA_INVALID_PHYSICS_BODY_ID};
    size_t bodies=0U,visual_only=0U;
    henka_scene_document_id sign_id=HENKA_INVALID_SCENE_DOCUMENT_ID;
    for (size_t i=0;i<91U;++i)
    {
        henka_scene_document_object object;
        henka_entity entity;henka_bounds before,after;henka_material material_before,material_after;
        assert(henka_scene_document_get_object_at(document,i,&object)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_get_entity_for_document_id(coordinator,object.id,&entity)==HENKA_SUCCESS);
        assert(henka_scene_get_entity_local_bounds(edit,entity,&before)==HENKA_SUCCESS);
        assert(henka_scene_get_entity_material(edit,entity,&material_before)==HENKA_SUCCESS);
        assert(sandbox3d_authoring_object_restore_scene_geometry(engine,edit,entity,project,&object,8U,&owners[i])==HENKA_SUCCESS);
        henka_physics_body_id body=HENKA_INVALID_PHYSICS_BODY_ID;
        if (!object.physics.enabled)
        {
            /* Visual-only attach must do no work requiring allocation. */
            henka_memory_test_fail_after(0U);
            assert(sandbox3d_native_editor_attach_saved_box(edit,editor_world,owners[i],&object,&body)==HENKA_SUCCESS);
            henka_memory_test_disable_failures();
            assert(body==HENKA_INVALID_PHYSICS_BODY_ID);
            ++visual_only;
        }
        else
        {
            if (!bodies)
            {
                henka_memory_test_fail_after(0U);
                const henka_result failure=sandbox3d_native_editor_attach_saved_box(edit,editor_world,owners[i],&object,&body);
                henka_memory_test_disable_failures();
                assert(failure!=HENKA_SUCCESS && body==HENKA_INVALID_PHYSICS_BODY_ID &&
                    henka_physics_world_get_body_count(editor_world)==0U);
            }
            assert(sandbox3d_native_editor_attach_saved_box(edit,editor_world,owners[i],&object,&body)==HENKA_SUCCESS);
            if (body!=HENKA_INVALID_PHYSICS_BODY_ID)
            {
                henka_physics_body_state actual;
                assert(henka_physics_body_get_state(editor_world,body,&actual)==HENKA_SUCCESS);
                assert(actual.collider.data.box.half_extents.x==object.physics.box_half_extents.x &&
                    actual.collider.data.box.half_extents.y==object.physics.box_half_extents.y &&
                    actual.collider.data.box.half_extents.z==object.physics.box_half_extents.z);
                ++bodies;
            }
        }
        assert(henka_physics_world_get_body_count(editor_world)==bodies);
        assert(henka_scene_get_entity_local_bounds(edit,entity,&after)==HENKA_SUCCESS &&
            before.center.x==after.center.x && before.center.y==after.center.y && before.center.z==after.center.z &&
            before.extents.x==after.extents.x && before.extents.y==after.extents.y && before.extents.z==after.extents.z);
        assert(henka_scene_get_entity_material(edit,entity,&material_after)==HENKA_SUCCESS &&
            material_before.base_color.x==material_after.base_color.x &&
            material_before.base_color.y==material_after.base_color.y &&
            material_before.base_color.z==material_after.base_color.z &&
            material_before.metallic==material_after.metallic && material_before.roughness==material_after.roughness);
        if (!strcmp(object.name,"West glazing") || !strcmp(object.name,"East glazing"))
        {
            assert(body!=HENKA_INVALID_PHYSICS_BODY_ID);
            panes[object.transform.position.x<0 ? 0 : 1]=body;
            assert(material_before.alpha_mode==HENKA_MATERIAL_ALPHA_BLENDED &&
                material_after.alpha_mode==material_before.alpha_mode &&
                material_before.base_color.w==0.28f && material_after.base_color.w==0.28f &&
                material_after.roughness==0.12f);
        }
        if (!strcmp(object.name,"Tool sign"))
        {
            sign_id=object.id;
            assert(!object.physics.enabled && before.extents.z==0.0f && body==HENKA_INVALID_PHYSICS_BODY_ID);
            henka_authoring_face_id face;
            assert(henka_authoring_mesh_get_face_id_at(sandbox3d_authoring_object_get_mesh(owners[i]),0U,&face)==HENKA_SUCCESS);
            assert(sandbox3d_authoring_object_select_component(owners[i],face,false)==HENKA_SUCCESS);
            assert(sandbox3d_authoring_object_preview_component_gizmo(owners[i],SANDBOX3D_AUTHORING_PIVOT_MEDIAN,
                henka_quat_identity(),(henka_vec3){0.01f,0,0},henka_quat_identity(),(henka_vec3){1,1,1})==HENKA_SUCCESS);
            assert(sandbox3d_authoring_object_cancel_preview(owners[i])==HENKA_SUCCESS);
            assert(henka_scene_get_entity_local_bounds(edit,entity,&after)==HENKA_SUCCESS && after.extents.z==0.0f);
        }
    }
    assert(bodies>0U && visual_only>0U && sign_id!=HENKA_INVALID_SCENE_DOCUMENT_ID);
    /* The two transparent windows are physical. The open entrance is clear. */
    for (int side=-1;side<=1;++side)
    {
        henka_physics_raycast_hit hit={0};
        const henka_ray ray={{3.0f*(float)side,1.5f,1.0f},{0,0,-1}};
        assert(henka_physics_world_raycast(editor_world,ray,2.0f,HENKA_PHYSICS_ALL_LAYERS,&hit)==HENKA_SUCCESS);
        if (side==0) assert(!hit.hit);
        else assert(hit.hit && hit.body==panes[side<0 ? 0 : 1] && fabsf(hit.distance-0.9875f)<0.0001f);
    }
    for (size_t i=0;i<91U;++i)
    {
        sandbox3d_authoring_object_unbind_physics(owners[i]);
        sandbox3d_authoring_object_destroy(owners[i]);
        owners[i]=NULL;
    }
    henka_physics_world_destroy(editor_world);
    /* The same coordinator can reload an unbound native owner. The tested
     * terrain hook publishes only actual body checkpoints; count zero is a
     * valid mesh-only owner transaction. */
    native_terrain_fixture reload={0};reload.engine=engine;reload.root=project;
    reload.scene=edit;reload.authoring=coordinator;reload.id=sign_id;
    reload.body=HENKA_INVALID_PHYSICS_BODY_ID;
    assert(henka_physics_world_create(&reload.physics)==HENKA_SUCCESS);
    henka_entity sign_entity;
    henka_scene_document_object sign;
    assert(sandbox3d_game_authoring_get_entity_for_document_id(coordinator,sign_id,&sign_entity)==HENKA_SUCCESS);
    assert(henka_scene_document_get_object(document,sign_id,&sign)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_restore_scene_geometry(engine,edit,sign_entity,project,&sign,8U,&reload.owner)==HENKA_SUCCESS);
    sandbox3d_authoring_object* old_owner=reload.owner;
    reload.reject_prepare=true;
    assert(fixture_reload(&reload)!=HENKA_SUCCESS && reload.owner==old_owner && !reload.slot.prepared);
    reload.reject_prepare=false;
    assert(fixture_reload(&reload)==HENKA_SUCCESS && reload.owner!=old_owner &&
        henka_physics_world_get_body_count(reload.physics)==0U);
    sandbox3d_authoring_object_destroy(reload.owner);
    henka_physics_world_destroy(reload.physics);
    printf("Bay Supply native editor restore: 91 editable owners, %zu actual editor boxes, %zu no-collider objects, camera/material/bounds/planar edit/rollback/reload PASS\n",bodies,visual_only);
    assert(sandbox3d_game_authoring_start_play(coordinator)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(coordinator);
    assert(play && play!=edit);
    for (size_t i=0;i<henka_scene_document_get_object_count(document);++i)
    {
        henka_scene_document_object object;
        henka_entity entity;
        henka_bounds a,b;
        assert(henka_scene_document_get_object_at(document,i,&object)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_get_entity_for_document_id(coordinator,object.id,&entity)==HENKA_SUCCESS);
        assert(henka_scene_get_entity_local_bounds(edit,entity,&a)==HENKA_SUCCESS);
        assert(henka_scene_get_entity_local_bounds(play,entity,&b)==HENKA_SUCCESS);
        assert(a.center.x==b.center.x && a.center.y==b.center.y && a.center.z==b.center.z);
        assert(a.extents.x==b.extents.x && a.extents.y==b.extents.y && a.extents.z==b.extents.z);
    }
    /* Exercise the saved player-view aim, not only ideal horizontal rays.
     * The counter fascia has an interaction; nearer noninteractive mesh
     * geometry must remain a blocker, not an implicit click-through. */
    henka_camera checkout_camera;
    assert(henka_scene_get_camera(edit,&checkout_camera)==HENKA_SUCCESS);
    henka_ray checkout_ray={checkout_camera.position,henka_camera_get_forward(&checkout_camera)};
    henka_entity checkout_hit=HENKA_INVALID_ENTITY;
    float checkout_depth=0.0f;
    assert(henka_scene_pick_entity(play,checkout_ray,&checkout_hit,&checkout_depth)==HENKA_SUCCESS);
    printf("Store saved checkout aim: %s depth=%.6f\n",
        henka_scene_get_entity_name(play,checkout_hit),(double)checkout_depth);
    fflush(stdout);
    assert(strcmp(henka_scene_get_entity_name(play,checkout_hit),"Sales counter")==0);
    sandbox3d_play_interaction_target checkout_target;
    assert(sandbox3d_game_authoring_set_play_input_context(coordinator,NULL,NULL,
        checkout_ray.origin)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_query_interaction(coordinator,checkout_ray,
        HENKA_INVALID_SCENE_DOCUMENT_ID,&checkout_target)==HENKA_SUCCESS);
    assert(checkout_target.result==HENKA_INTERACTION_RESULT_OUT_OF_RANGE);
    checkout_ray.origin=henka_vec3_add(checkout_ray.origin,henka_vec3_scale(checkout_ray.direction,1.25f));
    assert(sandbox3d_game_authoring_set_play_input_context(coordinator,NULL,NULL,
        checkout_ray.origin)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_interact(coordinator,checkout_ray,
        HENKA_INVALID_SCENE_DOCUMENT_ID,&checkout_target)==HENKA_SUCCESS);
    assert(checkout_target.result==HENKA_INTERACTION_RESULT_AVAILABLE);
    const henka_ray rays[]={{{-0.85f,0.89f,-3.1f},{-1,0,0}},{{0.8f,0.65f,-1.6f},{1,0,0}},
        {{4.0f,0.7f,3.5f},{1,0,0}},{{4.0f,0.7f,7.0f},{1,0,0}},
        {{-0.85f,1.5f,-4.0f},{-1,0,0}}};
    const char* names[]={"Primer","Sales counter","South dispenser","North dispenser","Clay planter"};
    for (size_t i=0;i<sizeof(rays)/sizeof(*rays);++i)
    {
        sandbox3d_play_interaction_target target;
        assert(sandbox3d_game_authoring_set_play_input_context(coordinator,NULL,NULL,
            (henka_vec3){0,1,9})==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_query_interaction(coordinator,rays[i],
            HENKA_INVALID_SCENE_DOCUMENT_ID,&target)==HENKA_SUCCESS);
        assert(target.result==HENKA_INTERACTION_RESULT_OUT_OF_RANGE);
        assert(sandbox3d_game_authoring_set_play_input_context(coordinator,NULL,NULL,rays[i].origin)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_interact(coordinator,rays[i],
            HENKA_INVALID_SCENE_DOCUMENT_ID,&target)==HENKA_SUCCESS);
        assert(target.result==HENKA_INTERACTION_RESULT_AVAILABLE);
        henka_scene_document_object object;
        assert(henka_scene_document_get_object(document,target.document_id,&object)==HENKA_SUCCESS);
        assert(strcmp(object.name,names[i])==0);
        assert(henka_scene_set_entity_visible(play,target.runtime_entity,false)==HENKA_SUCCESS);
        assert(henka_scene_is_entity_visible(edit,target.runtime_entity));
    }
    assert(sandbox3d_game_authoring_stop_play(coordinator)==HENKA_SUCCESS);
    bool dirty=true;
    assert(sandbox3d_game_authoring_has_unsaved_changes(coordinator,&dirty)==HENKA_SUCCESS && !dirty);
    sandbox3d_game_authoring_destroy(coordinator);
    henka_scene_destroy(edit);
    henka_scene_document_destroy(document);
    henka_engine_destroy(engine);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("Bay Supply native Play targeting, range and isolation PASS");
}
#endif

#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
/* Default native document objects have an enabled visible renderer and no
 * explicit inline/material-asset override. The runtime fallback must render
 * and occlude without silently converting the document into an override. */
/* Disconnected crowns/props can enclose a ray in their union bounds
 * without actually rendering anything in its path. The same real GPU mesh
 * must block when translated over the ray. Ordinary editor AABB picking
 * and explicit meshless interaction proxies retain their contracts. */
static void test_interaction_geometry_gap(henka_engine* engine)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_scene* scene=NULL;
    henka_authoring_mesh* source=NULL;
    henka_mesh* mesh=NULL;
    assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_create(&(henka_authoring_mesh_desc){8,12,4,4},&source)==HENKA_SUCCESS);
    const henka_vec3 positions[]={{-3,-1,2},{-2,1,2},{-1,-1,2},{1,-1,2},{2,1,2},{3,-1,2}};
    for(size_t group=0;group<2;++group)
    {
        henka_authoring_vertex_id ids[3];
        henka_authoring_face_id face=0;
        for(size_t i=0;i<3;++i)
            assert(henka_authoring_mesh_add_vertex(source,positions[group*3+i],(henka_vec2){0,0},0,&ids[i])==HENKA_SUCCESS);
        assert(henka_authoring_mesh_add_face(source,ids,3,0,false,&face)==HENKA_SUCCESS);
    }
    assert(henka_mesh_create_from_authoring_mesh(engine,source,&mesh)==HENKA_SUCCESS);
    const henka_entity islands=henka_scene_create_entity_named(scene,"Separated geometry");
    const henka_entity target=henka_scene_create_entity_named(scene,"Interaction proxy");
    assert(islands && target);
    assert(henka_scene_set_entity_mesh(scene,islands,mesh)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_local_bounds(scene,islands,(henka_bounds){{0,0,2},{3,1,.01f}})==HENKA_SUCCESS);
    henka_transform t=henka_transform_identity();t.position.z=4;
    assert(henka_scene_set_entity_transform(scene,target,t)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_local_bounds(scene,target,(henka_bounds){{0,0,0},{.5f,.5f,.5f}})==HENKA_SUCCESS);
    assert(henka_scene_set_entity_interaction(scene,target,&(henka_interaction_desc){true,10,"Use"})==HENKA_SUCCESS);
    const henka_ray ray={{0,0,0},{0,0,1}};
    henka_entity hit=0;
    assert(henka_scene_pick_entity(scene,ray,&hit,NULL)==HENKA_SUCCESS && hit==islands);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_AVAILABLE && hit==target);
    for(size_t repeat=0;repeat<5U;++repeat)
        assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_AVAILABLE && hit==target);
    /* Availability-only HUD preflight must not inspect dense geometry at
     * all where no candidate can be in range. An existing GL error is a
     * negative witness that the mesh read was not even attempted. */
    assert(henka_scene_set_entity_interaction(scene,target,&(henka_interaction_desc){true,1,"Use"})==HENKA_SUCCESS);
    assert(glGetError()==GL_NO_ERROR);
    glEnable((GLenum)0xFFFFFFFFU);
    hit=target;
    assert(!henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)&&hit==0);
    assert(glGetError()==GL_INVALID_ENUM);
    /* Once a candidate could be available, the exact read and existing
     * fail-closed geometry error policy remain authoritative. */
    assert(henka_scene_set_entity_interaction(scene,target,&(henka_interaction_desc){true,10,"Use"})==HENKA_SUCCESS);
    glEnable((GLenum)0xFFFFFFFFU);
    assert(!henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)&&hit==0);
    assert(glGetError()==GL_NO_ERROR);
    assert(henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)&&hit==target);
    /* An exact cached hit/miss may not mask an existing renderer error. */
    assert(glGetError()==GL_NO_ERROR);
    glEnable((GLenum)0xFFFFFFFFU);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_UNAVAILABLE && hit==0);
    assert(glGetError()==GL_NO_ERROR);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_AVAILABLE && hit==target);
    t=henka_transform_identity();t.position.x=2;
    assert(henka_scene_set_entity_transform(scene,islands,t)==HENKA_SUCCESS);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_DISABLED && hit==0);
    assert(!henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)&&hit==0);
    for(size_t repeat=0;repeat<5U;++repeat)
        assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_DISABLED && hit==0);
    /* Same immutable buffer can be shared by differently transformed
     * instances; the exact model matrix and bounded ray are key authority. */
    t=henka_transform_identity();t.position.x=2;t.scale=(henka_vec3){-1,1.2f,1};
    assert(henka_scene_set_entity_transform(scene,islands,t)==HENKA_SUCCESS);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_DISABLED && hit==0);
    const henka_scene_entity_record* record=NULL;
    for(size_t slot=0;slot<scene->entity_capacity;++slot)
        if(henka_scene_get_entity_at_storage_index(scene,slot)==islands){record=&scene->entities[slot];break;}
    assert(record);
    bool triangle_hit=false;float distance=0;
    assert(henka_opengl_scene_interaction_mesh_hit(record,ray.origin,ray,1.0f,&triangle_hit,&distance)==HENKA_SUCCESS && !triangle_hit);
    assert(henka_opengl_scene_interaction_mesh_hit(record,ray.origin,ray,4.0f,&triangle_hit,&distance)==HENKA_SUCCESS && triangle_hit && fabsf(distance-2.0f)<0.0001f);
    assert(henka_opengl_scene_interaction_mesh_hit(record,ray.origin,ray,1.0f,&triangle_hit,&distance)==HENKA_SUCCESS && !triangle_hit);
    /* Cache ownership is the selected LOD mesh, not the entity pointer or
     * camera position alone. The lower-detail cube does not cross this ray. */
    henka_mesh* lod_mesh=NULL;
    assert(henka_mesh_create_cube(engine,&lod_mesh)==HENKA_SUCCESS);
    const henka_scene_lod_desc lod={2U,{mesh,lod_mesh,NULL},{1.0f,100.0f,0.0f}};
    assert(henka_scene_set_entity_lod(scene,islands,lod)==HENKA_SUCCESS);
    assert(henka_opengl_scene_interaction_mesh_hit(record,(henka_vec3){2,0,2},ray,4.0f,&triangle_hit,&distance)==HENKA_SUCCESS && triangle_hit);
    assert(henka_opengl_scene_interaction_mesh_hit(record,ray.origin,ray,4.0f,&triangle_hit,&distance)==HENKA_SUCCESS && !triangle_hit);
    assert(henka_opengl_scene_interaction_mesh_hit(record,(henka_vec3){2,0,2},ray,4.0f,&triangle_hit,&distance)==HENKA_SUCCESS && triangle_hit);
    assert(henka_scene_set_entity_lod(scene,islands,(henka_scene_lod_desc){0})==HENKA_SUCCESS);
    henka_mesh_destroy(lod_mesh);
    /* Mutable section ranges must never be bypassed by the existing hot
     * full-range result. Deliberately invalid metadata rejects, then restores. */
    assert(mesh->parts[0].draw_sections && mesh->parts[0].draw_section_count);
    henka_mesh_draw_section* section=&mesh->parts[0].draw_sections[0];
    const henka_mesh_draw_section saved_section=*section;
    section->material_slot_id=HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID+1U;
    section->index_count=1U;
    assert(henka_opengl_scene_interaction_mesh_hit(record,ray.origin,ray,4.0f,&triangle_hit,&distance)!=HENKA_SUCCESS);
    *section=saved_section;
    assert(henka_opengl_scene_interaction_mesh_hit(record,ray.origin,ray,4.0f,&triangle_hit,&distance)==HENKA_SUCCESS && triangle_hit);
    const henka_entity sibling=henka_scene_create_entity_named(scene,"Shared mesh independent transform");
    assert(sibling && henka_scene_set_entity_mesh(scene,sibling,mesh)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_local_bounds(scene,sibling,(henka_bounds){{0,0,2},{3,1,.01f}})==HENKA_SUCCESS);
    assert(henka_scene_set_entity_visible(scene,islands,false)==HENKA_SUCCESS);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_AVAILABLE && hit==target);
    henka_scene_destroy_entity(scene,sibling);assert(!henka_scene_is_entity_valid(scene,sibling));
    assert(henka_scene_set_entity_visible(scene,islands,false)==HENKA_SUCCESS);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_AVAILABLE && hit==target);
    /* Real rendered label geometry is the nearest hit, while its assembly
     * owner bounds do not intersect this ray. Explicit pin alone delegates. */
    assert(henka_scene_set_entity_visible(scene,islands,true)==HENKA_SUCCESS);
    t=henka_transform_identity();t.position.x=2;t.scale=(henka_vec3){-1,1.2f,1};
    assert(henka_scene_set_entity_transform(scene,islands,t)==HENKA_SUCCESS);
    t=henka_transform_identity();t.position=(henka_vec3){3,0,4};
    assert(henka_scene_set_entity_transform(scene,target,t)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_parent(scene,islands,target,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_DISABLED&&hit==0);
    assert(henka_scene_set_entity_interaction_proxy_parent(scene,islands,target)==HENKA_SUCCESS);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_AVAILABLE&&hit==target);
    assert(henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)&&hit==target);
    assert(henka_scene_set_entity_visible(scene,islands,false)==HENKA_SUCCESS);
    const henka_entity meshless=henka_scene_create_entity_named(scene,"Invisible logic region");assert(meshless);
    t=henka_transform_identity();t.position.z=2;
    assert(henka_scene_set_entity_transform(scene,meshless,t)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_local_bounds(scene,meshless,(henka_bounds){{0,0,0},{.4f,.4f,.1f}})==HENKA_SUCCESS);
    assert(henka_scene_set_entity_parent(scene,meshless,target,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_interaction_proxy_parent(scene,meshless,target)==HENKA_SUCCESS);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_UNAVAILABLE&&hit==0);
    assert(!henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)&&hit==0);
    henka_scene_destroy_entity(scene,meshless);
    assert(henka_scene_set_entity_visible(scene,islands,true)==HENKA_SUCCESS);
    assert(henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)&&hit==target);
    const henka_entity near_blocker=henka_scene_create_entity_named(scene,"Unrelated blocker");assert(near_blocker);
    t=henka_transform_identity();t.position.z=1;
    assert(henka_scene_set_entity_transform(scene,near_blocker,t)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_local_bounds(scene,near_blocker,(henka_bounds){{0,0,0},{.4f,.4f,.1f}})==HENKA_SUCCESS);
    assert(henka_scene_query_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)==HENKA_INTERACTION_RESULT_DISABLED&&hit==0);
    assert(!henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)&&hit==0);
    henka_scene_destroy_entity(scene,near_blocker);
    assert(henka_scene_set_entity_visible(scene,target,false)==HENKA_SUCCESS);
    assert(!henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)&&hit==0);
    assert(henka_scene_set_entity_visible(scene,target,true)==HENKA_SUCCESS);
    assert(henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,ray.origin,&hit)&&hit==target);
    henka_scene_destroy(scene);
    henka_mesh_destroy(mesh);henka_authoring_mesh_destroy(source);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("Native interaction geometry gap, true occluder and explicit decorative proxy PASS");
}
static size_t fixture_weather_changed_channels(const char* left,const char* right)
{
    size_t as=0,bs=0,changed=0;
    unsigned char* a=fixture_read_capture(left,&as),*b=fixture_read_capture(right,&bs);
    assert(as==bs);
    for(size_t i=54U;i<as;++i) if(abs((int)a[i]-(int)b[i])>3) ++changed;
    henka_free(a);henka_free(b);return changed;
}

/* A flat, constant-color view isolates precipitation from geometry.  A horizontal
 * run measures apparent drop width independently of vertical motion length. */
static size_t fixture_rain_width(const char* clear,const char* rain)
{
    size_t as=0U,bs=0U,maximum=0U,changed=0U,broad=0U;
    unsigned char* a=fixture_read_capture(clear,&as);
    unsigned char* b=fixture_read_capture(rain,&bs);
    assert(as==bs && as==54U+320U*240U*3U);
    for(size_t y=0;y<240U;++y)
    {
        size_t run=0U;
        for(size_t x=0;x<=320U;++x)
        {
            bool active=false;
            if(x<320U)
            {
                const size_t i=54U+(y*320U+x)*3U;
                for(size_t c=0;c<3U;++c)
                    if(abs((int)a[i+c]-(int)b[i+c])>6) active=true;
            }
            if(active) { ++run; ++changed; }
            else if(run)
            {
                if(run>maximum) maximum=run;
                if(run>8U) broad+=run;
                run=0U;
            }
        }
    }
    printf("Rain horizontal streak extent: max=%zu broad=%zu changed=%zu\n",maximum,broad,changed);
    henka_free(a);henka_free(b);
    return maximum;
}

static void test_authored_weather_capture(const char* parent)
{
    char root[256],scene_path[512],manifest_path[512],captures[7][512];
    const char* labels[]={"clear","rain","snow","storm","play-rain","play-rain-moved","clear-restored"};
    assert(snprintf(root,sizeof(root),"%s/weather-capture",parent)>0 && CREATE_DIRECTORY(root)==0);
    assert(snprintf(scene_path,sizeof(scene_path),"%s/storm.hscene",root)>0);
    assert(snprintf(manifest_path,sizeof(manifest_path),"%s/henka.project",root)>0);
    for(size_t i=0;i<7U;++i) assert(snprintf(captures[i],sizeof(captures[i]),"%s/%s.bmp",root,labels[i])>0);
    const size_t baseline=henka_memory_get_allocation_count();
    henka_engine* engine=NULL;henka_scene* scene=NULL;sandbox3d_game_authoring* authoring=NULL;
    henka_engine_config config={0};config.application_name="Authored weather render";config.asset_base_path=".";
    config.user_data_base_path=root;config.window_width=320;config.window_height=240;config.window_start_hidden=true;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_perspective(1.0f,4.0f/3.0f,.1f,100.0f);
    camera.position=(henka_vec3){0,0,0};assert(henka_camera_look_at(&camera,(henka_vec3){0,0,-1}));
    assert(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    henka_scene_environment_desc env=henka_scene_environment_default();env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;
    env.ground_color=(henka_vec3){.05f,.05f,.05f};env.horizon_color=env.ground_color;env.zenith_color=env.ground_color;
    assert(henka_scene_set_environment(scene,env)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_create_with_engine(scene,"storm.hscene",engine,&authoring)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,captures[0])==HENKA_SUCCESS);
    const henka_scene_precipitation_desc conditions[]={{.rain=1.0f,.wind={1,-2}},
        {.snow=1.0f,.wind={1,-2}},{.storm_strength=1.0f,.storm_phase=4.3f}};
    for(size_t i=0;i<3U;++i)
    {
        assert(henka_scene_set_precipitation(scene,conditions[i])==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
        sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);authoring=NULL;scene=NULL;
        assert(sandbox3d_game_authoring_open_project_with_engine(root,engine,&scene,&authoring)==HENKA_SUCCESS);
        henka_scene_precipitation_desc actual={0};assert(henka_scene_get_precipitation(scene,&actual)==HENKA_SUCCESS);
        assert(actual.rain==conditions[i].rain&&actual.snow==conditions[i].snow&&
            actual.storm_strength==conditions[i].storm_strength&&actual.storm_phase==conditions[i].storm_phase);
        assert(fixture_render_capture(engine,scene,captures[i+1U])==HENKA_SUCCESS);
        assert(fixture_weather_changed_channels(captures[0],captures[i+1U])>24U);
        if(i==0U)
        {
            /* At 320x240, the calibrated narrow-drop projection stays under
             * eight adjacent horizontal changed pixels. The old 13 cm
             * blob shader measured 18 pixels under this exact view. */
            assert(fixture_rain_width(captures[0],captures[1])<=8U);
            assert(sandbox3d_game_authoring_start_play(authoring)==HENKA_SUCCESS);
            henka_scene* play=sandbox3d_game_authoring_get_play_scene(authoring);assert(play&&play!=scene);
            assert(henka_scene_get_precipitation(play,&actual)==HENKA_SUCCESS&&actual.rain==1);
            assert(fixture_render_capture(engine,play,captures[4])==HENKA_SUCCESS);
            assert(sandbox3d_game_authoring_tick_play(authoring)==HENKA_SUCCESS);
            assert(fixture_render_capture(engine,play,captures[5])==HENKA_SUCCESS);
            assert(fixture_weather_changed_channels(captures[4],captures[5])>24U);
            assert(sandbox3d_game_authoring_stop_play(authoring)==HENKA_SUCCESS);
            assert(henka_scene_get_precipitation(scene,&actual)==HENKA_SUCCESS&&actual.rain_offset.x==0);
            bool dirty=true;assert(sandbox3d_game_authoring_has_unsaved_changes(authoring,&dirty)==HENKA_SUCCESS&&!dirty);
        }
    }
    assert(fixture_weather_changed_channels(captures[1],captures[2])>24U);
    assert(henka_scene_set_precipitation(scene,(henka_scene_precipitation_desc){0})==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);authoring=NULL;scene=NULL;
    assert(sandbox3d_game_authoring_open_project_with_engine(root,engine,&scene,&authoring)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,captures[6])==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(captures[0],captures[6])==0U);
    /* Water cannot emit its own light.  Verify a physically unilluminated
       gradient with zero scene lighting independently from visible rain and
       existing shelter/motion gates. A fixed glowing overlay fails here. */
    char dark_clear[512],dark_rain[512],lit_clear[512],lit_rain[512];
    assert(snprintf(dark_clear,sizeof(dark_clear),"%s/dark-clear.bmp",root)>0);
    assert(snprintf(dark_rain,sizeof(dark_rain),"%s/dark-rain.bmp",root)>0);
    assert(snprintf(lit_clear,sizeof(lit_clear),"%s/lit-clear.bmp",root)>0);
    assert(snprintf(lit_rain,sizeof(lit_rain),"%s/lit-rain.bmp",root)>0);
    henka_scene_render_settings light_before;
    henka_scene_environment_desc env_before;
    assert(henka_scene_get_render_settings(scene,&light_before)==HENKA_SUCCESS);
    assert(henka_scene_get_environment(scene,&env_before)==HENKA_SUCCESS);
    henka_scene_environment_desc dark_env=env_before;
    dark_env.ground_color=(henka_vec3){0,0,0};
    dark_env.horizon_color=dark_env.ground_color;dark_env.zenith_color=dark_env.ground_color;
    dark_env.intensity=0.0f;dark_env.time_of_day_enabled=false;
    assert(henka_scene_set_environment(scene,dark_env)==HENKA_SUCCESS);
    henka_scene_set_light_intensity(scene,0.0f);
    henka_scene_set_ambient_color(scene,(henka_vec3){0,0,0});
    assert(fixture_render_capture(engine,scene,dark_clear)==HENKA_SUCCESS);
    assert(henka_scene_set_precipitation(scene,conditions[0])==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,dark_rain)==HENKA_SUCCESS);
    const size_t dark_changes=fixture_weather_changed_channels(dark_clear,dark_rain);
    printf("Unilluminated rain changed channels: %zu\n",dark_changes);
    fflush(stdout);
    assert(dark_changes==0U);
    /* A fifth (extended) local light also illuminates the same rain without
       creating visible geometry. No active light cap is introduced. */
    char local_clear[512],local_rain[512],local_retired[512];
    assert(snprintf(local_clear,sizeof(local_clear),"%s/local-clear.bmp",root)>0);
    assert(snprintf(local_rain,sizeof(local_rain),"%s/local-rain.bmp",root)>0);
    assert(snprintf(local_retired,sizeof(local_retired),"%s/local-retired.bmp",root)>0);
    henka_scene_light_desc local={0};local.type=HENKA_SCENE_LIGHT_POINT;
    local.position=(henka_vec3){0,0,-1};local.color=(henka_vec3){.9f,.8f,.7f};
    local.direction=(henka_vec3){0,-1,0};local.inner_cone_cosine=1.0f;local.outer_cone_cosine=.5f;
    local.intensity=10.0f;local.range=8.0f;local.enabled=false;
    uint32_t lights[5];
    for(size_t i=0U;i<4U;++i)assert(henka_scene_add_light(scene,local,&lights[i])==HENKA_SUCCESS);
    local.enabled=true;
    assert(henka_scene_add_light(scene,local,&lights[4])==HENKA_SUCCESS&&lights[4]>=HENKA_SCENE_MAX_LOCAL_LIGHTS);
    assert(henka_scene_set_precipitation(scene,(henka_scene_precipitation_desc){0})==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,local_clear)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(dark_clear,local_clear)==0U);
    assert(henka_scene_set_precipitation(scene,conditions[0])==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,local_rain)==HENKA_SUCCESS);
    const size_t local_changes=fixture_weather_changed_channels(local_clear,local_rain);
    printf("Extended local light rain changed channels: %zu\n",local_changes);
    assert(local_changes>24U);
    for(size_t i=0U;i<5U;++i)assert(henka_scene_remove_light(scene,lights[i])==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,local_retired)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(dark_clear,local_retired)==0U);
    assert(remove(local_clear)==0&&remove(local_rain)==0&&remove(local_retired)==0);
    /* Identical native rain population becomes visible again when the
       original source illumination is restored; no density suppression. */
    assert(henka_scene_set_precipitation(scene,(henka_scene_precipitation_desc){0})==HENKA_SUCCESS);
    assert(henka_scene_set_environment(scene,env_before)==HENKA_SUCCESS);
    assert(henka_scene_set_render_settings(scene,light_before)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,lit_clear)==HENKA_SUCCESS);
    assert(henka_scene_set_precipitation(scene,conditions[0])==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,lit_rain)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(lit_clear,lit_rain)>24U);
    assert(remove(dark_clear)==0&&remove(dark_rain)==0&&remove(lit_clear)==0&&remove(lit_rain)==0);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);henka_engine_destroy(engine);
    assert(henka_memory_get_allocation_count()==baseline);
    for(size_t i=0;i<7U;++i) assert(remove(captures[i])==0);
    assert(remove(scene_path)==0&&remove(manifest_path)==0&&REMOVE_DIRECTORY(root)==0);
    puts("Authored weather Save/Open/Play fixed-step and actual framebuffer PASS");
}

/* Actual GL framebuffer: isolate weather from visible scene/light changes. */
static size_t fixture_weather_region_channels(const char* a_path,const char* b_path,int left,int right,int top,int bottom)
{
    size_t as=0U,bs=0U,changed=0U;
    unsigned char* a=fixture_read_capture(a_path,&as),*b=fixture_read_capture(b_path,&bs);
    assert(as==bs && as==54U+320U*240U*3U);
    for(int y=top;y<bottom;++y) for(int x=left;x<right;++x) for(size_t c=0;c<3U;++c)
    {
        const size_t offset=54U+((size_t)y*320U+(size_t)x)*3U+c;
        if(abs((int)a[offset]-(int)b[offset])>3) ++changed;
    }
    henka_free(a);henka_free(b);return changed;
}

static void test_weather_shelter_capture(const char* parent)
{
    char root[256],clear[512],wet[512],open[512];
    assert(snprintf(root,sizeof(root),"%s/weather-shelter",parent)>0 && CREATE_DIRECTORY(root)==0);
    assert(snprintf(clear,sizeof(clear),"%s/clear.bmp",root)>0);
    assert(snprintf(wet,sizeof(wet),"%s/wet.bmp",root)>0);
    assert(snprintf(open,sizeof(open),"%s/open.bmp",root)>0);
    const size_t baseline=henka_memory_get_allocation_count();
    henka_engine* engine=NULL;henka_scene* scene=NULL;henka_mesh* mesh=NULL;henka_mesh* gap_mesh=NULL;
    henka_authoring_mesh* gap=NULL;
    henka_engine_config config={0};config.application_name="Physical precipitation shelter";config.asset_base_path=".";
    config.user_data_base_path=root;config.window_width=320;config.window_height=240;config.window_start_hidden=true;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_orthographic(6,4.0f/3.0f,.1f,100.0f);
    camera.position=(henka_vec3){0,0,0};assert(henka_camera_look_at(&camera,(henka_vec3){0,0,-1}));
    assert(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    henka_scene_environment_desc env=henka_scene_environment_default();env.mode=HENKA_SCENE_ENVIRONMENT_GRADIENT;
    env.ground_color=(henka_vec3){.05f,.05f,.05f};env.horizon_color=env.ground_color;env.zenith_color=env.ground_color;
    assert(henka_scene_set_environment(scene,env)==HENKA_SUCCESS);
    assert(henka_mesh_create_cube(engine,&mesh)==HENKA_SUCCESS);
    const henka_entity roof=henka_scene_create_entity_named(scene,"Tall opaque roof");assert(roof);
    assert(henka_scene_set_entity_mesh(scene,roof,mesh)==HENKA_SUCCESS);
    henka_transform transform=henka_transform_identity();
    transform.position=(henka_vec3){0,5,-4};transform.scale=(henka_vec3){30,.1f,30};
    assert(henka_scene_set_entity_transform(scene,roof,transform)==HENKA_SUCCESS);
    henka_material material=henka_material_default();material.cast_shadows=false;
    assert(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&material.shader)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_material(scene,roof,material)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,clear)==HENKA_SUCCESS);
    henka_engine_diagnostics dry={0},single={0},dual={0},retired={0};
    assert(henka_engine_get_diagnostics(engine,&dry)==HENKA_SUCCESS);
    const henka_scene_precipitation_desc rain={.rain=1},wind_snow={.snow=1,.wind={2,-1}},
        mixed={.rain=1,.snow=1,.wind={2,-1}},still_mixed={.rain=1,.snow=1};
    assert(henka_scene_set_precipitation(scene,rain)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(clear,wet)==0U);
    assert(henka_engine_get_diagnostics(engine,&single)==HENKA_SUCCESS);
    assert(single.renderer_tracked_render_target_bytes>dry.renderer_tracked_render_target_bytes);
    assert(single.rendered_scene_terrain_shadow_draw_calls==dry.rendered_scene_terrain_shadow_draw_calls);
    assert(henka_scene_set_precipitation(scene,wind_snow)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(clear,wet)==0U);
    assert(henka_scene_set_precipitation(scene,mixed)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(clear,wet)==0U);
    assert(henka_engine_get_diagnostics(engine,&dual)==HENKA_SUCCESS);
    assert(dual.renderer_tracked_render_target_bytes>single.renderer_tracked_render_target_bytes);
    assert(henka_scene_set_precipitation(scene,still_mixed)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(clear,wet)==0U);
    assert(henka_engine_get_diagnostics(engine,&retired)==HENKA_SUCCESS);
    assert(retired.renderer_tracked_render_target_bytes==single.renderer_tracked_render_target_bytes);
    assert(henka_scene_set_entity_visible(scene,roof,false)==HENKA_SUCCESS);
    assert(henka_scene_set_precipitation(scene,rain)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,open)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(clear,open)>100U);
    /* Blended is explicitly nonblocking, even if casts light shadows;
     * masked transparent/opaque follows the existing alpha threshold. */
    assert(henka_scene_set_entity_visible(scene,roof,true)==HENKA_SUCCESS);
    material.alpha_mode=HENKA_MATERIAL_ALPHA_BLENDED;material.base_color.w=.5f;
    assert(henka_scene_set_entity_material(scene,roof,material)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(open,wet)==0U);
    material.alpha_mode=HENKA_MATERIAL_ALPHA_MASKED;material.base_color.w=.1f;material.alpha_cutoff=.5f;
    assert(henka_scene_set_entity_material(scene,roof,material)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(open,wet)==0U);
    material.base_color.w=1.0f;
    assert(henka_scene_set_entity_material(scene,roof,material)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(clear,wet)==0U);
    /* One mesh with two single-sided roof islands and a true central hole.
     * Its collective bounds cover the hole, so AABB or camera-wide
     * shelter shortcuts cannot pass the actual pixel regression. */
    assert(henka_authoring_mesh_create(&(henka_authoring_mesh_desc){8,16,4,4},&gap)==HENKA_SUCCESS);
    for(size_t i=0;i<2U;++i)
    {
        const float lo=i==0U?-10.0f:1.0f,hi=i==0U?-1.0f:10.0f;
        const henka_vec3 vertices[4]={{lo,5,-15},{hi,5,-15},{hi,5,5},{lo,5,5}};
        henka_authoring_vertex_id ids[4];henka_authoring_face_id face=0;
        for(size_t j=0;j<4U;++j)
            assert(henka_authoring_mesh_add_vertex(gap,vertices[j],(henka_vec2){0,0},0,&ids[j])==HENKA_SUCCESS);
        assert(henka_authoring_mesh_add_face(gap,ids,4,0,false,&face)==HENKA_SUCCESS);
    }
    assert(henka_mesh_create_from_authoring_mesh(engine,gap,&gap_mesh)==HENKA_SUCCESS);
    /* The rendered selected LOD, not the source cube, owns weather coverage. */
    const henka_entity islands=henka_scene_create_entity_named(scene,"Planar roof islands");assert(islands);
    assert(henka_scene_set_entity_mesh(scene,islands,mesh)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_local_bounds(scene,islands,(henka_bounds){{0,5,-4},{10,.01f,11}})==HENKA_SUCCESS);
    const henka_scene_lod_desc lod={2U,{mesh,gap_mesh,NULL},{1.0f,100.0f,0.0f}};
    assert(henka_scene_set_entity_lod(scene,islands,lod)==HENKA_SUCCESS);
    material.alpha_mode=HENKA_MATERIAL_ALPHA_OPAQUE;material.double_sided=false;
    assert(henka_scene_set_entity_material(scene,islands,material)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_visible(scene,roof,false)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_region_channels(clear,wet,0,100,0,240)==0U);
    assert(fixture_weather_region_channels(clear,wet,220,320,0,240)==0U);
    const size_t hole=fixture_weather_region_channels(clear,wet,130,190,0,240);
    assert(hole>100U && hole==fixture_weather_region_channels(clear,open,130,190,0,240));
    /* Downstream floor, no upward shelter, and actual nonzero wind.
     * A helper roof does not shelter; terrain is eligible independently. */
    assert(henka_scene_set_entity_flags(scene,islands,HENKA_SCENE_ENTITY_FLAG_HELPER)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(open,wet)==0U);
    assert(henka_scene_set_entity_visible(scene,islands,false)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_visible(scene,roof,true)==HENKA_SUCCESS);
    transform.position.y=-5;assert(henka_scene_set_entity_transform(scene,roof,transform)==HENKA_SUCCESS);
    material.alpha_mode=HENKA_MATERIAL_ALPHA_OPAQUE;assert(henka_scene_set_entity_material(scene,roof,material)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(open,wet)==0U);
    /* A narrow roof upstream of the screen center only shelters when
     * the inverse fall path follows horizontal wind. Rain and snow have
     * different speeds; one shared vertical mask cannot pass either. */
    transform.position=(henka_vec3){-5,5,-4};transform.scale=(henka_vec3){4,.1f,30};
    assert(henka_scene_set_entity_transform(scene,roof,transform)==HENKA_SUCCESS);
    const henka_scene_precipitation_desc still_snow={.snow=1},
        angled_rain={.rain=1,.wind={18,0}},angled_snow={.snow=1,.wind={2,0}};
    assert(henka_scene_set_precipitation(scene,angled_rain)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_region_channels(clear,wet,140,180,100,140)==0U);
    assert(fixture_weather_region_channels(clear,open,140,180,100,140)>0U);
    assert(henka_scene_set_precipitation(scene,still_snow)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_region_channels(clear,wet,140,180,100,140)>0U);
    assert(henka_scene_set_precipitation(scene,angled_snow)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_region_channels(clear,wet,140,180,100,140)==0U);
    assert(henka_scene_set_entity_visible(scene,roof,false)==HENKA_SUCCESS);
    assert(henka_scene_set_precipitation(scene,rain)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(fixture_weather_changed_channels(open,wet)==0U);
    /* Unrepresentable footprint fails before GPU allocation, and a normal
     * following camera must recover without stale raster ownership. */
    henka_camera enormous=camera;enormous.orthographic_height=100000000.0f;
    assert(henka_scene_set_camera(scene,&enormous)==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_ERROR_LIMIT);
    /* An aborted draw never publishes the requested capture; the existing
     * pending request belongs to the next valid frame, not a second request. */
    assert(engine->renderer->frame_capture_requested);
    assert(fixture_weather_changed_channels(open,wet)==0U);
    assert(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    assert(henka_renderer_begin_frame(engine->renderer)==HENKA_SUCCESS);
    henka_renderer_clear_frame(engine->renderer);
    assert(henka_renderer_draw_scene(engine->renderer,scene)==HENKA_SUCCESS);
    assert(henka_renderer_end_frame(engine->renderer)==HENKA_SUCCESS);
    assert(!engine->renderer->frame_capture_requested);
    assert(fixture_weather_changed_channels(open,wet)==0U);
    assert(henka_scene_set_precipitation(scene,(henka_scene_precipitation_desc){0})==HENKA_SUCCESS);
    assert(fixture_render_capture(engine,scene,wet)==HENKA_SUCCESS);
    assert(henka_engine_get_diagnostics(engine,&retired)==HENKA_SUCCESS);
    assert(retired.renderer_tracked_render_target_bytes==dry.renderer_tracked_render_target_bytes);
    assert(fixture_weather_changed_channels(clear,wet)==0U);
    assert(glGetError()==GL_NO_ERROR);
    printf("Weather shelter map bytes: single %llu, wind-driven dual %llu; actual hole channels %zu\n",
        (unsigned long long)(single.renderer_tracked_render_target_bytes-dry.renderer_tracked_render_target_bytes),
        (unsigned long long)(dual.renderer_tracked_render_target_bytes-dry.renderer_tracked_render_target_bytes),hole);
    henka_scene_destroy(scene);henka_mesh_destroy(gap_mesh);henka_mesh_destroy(mesh);
    henka_authoring_mesh_destroy(gap);henka_engine_destroy(engine);
    assert(henka_memory_get_allocation_count()==baseline);
    assert(remove(clear)==0&&remove(wet)==0&&remove(open)==0&&REMOVE_DIRECTORY(root)==0);
    puts("Physical weather shelter: opaque, open hole, alpha, LOD, rain/snow, allocation lifetime PASS");
}

static void test_authored_interaction_proxy(const char* parent,bool retain)
{
    char root[256],path[512],manifest[512];
    assert(snprintf(root,sizeof(root),"%s/interaction-proxy",parent)>0&&CREATE_DIRECTORY(root)==0);
    assert(snprintf(path,sizeof(path),"%s/proxy.hscene",root)>0);
    assert(snprintf(manifest,sizeof(manifest),"%s/henka.project",root)>0);
    const size_t baseline=henka_memory_get_allocation_count();
    henka_engine* engine=NULL;henka_scene* scene=NULL;sandbox3d_game_authoring* authoring=NULL;
    henka_mesh* mesh=NULL;
    henka_engine_config config={0};config.application_name="Authored proxy fixture";config.asset_base_path=".";
    config.user_data_base_path=root;config.window_width=320;config.window_height=240;config.window_start_hidden=true;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_perspective(1.0f,4.0f/3.0f,.1f,100.0f);
    camera.position=(henka_vec3){0,0,0};assert(henka_camera_look_at(&camera,(henka_vec3){0,0,1}));
    assert(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    assert(henka_mesh_create_cube(engine,&mesh)==HENKA_SUCCESS);
    henka_entity owner=henka_scene_create_entity_named(scene,"Interactive assembly"),
        child=henka_scene_create_entity_named(scene,"Decorative label");
    assert(owner&&child);
    const henka_bounds bounds={{0,0,0},{.5f,.5f,.5f}};
    assert(henka_scene_set_entity_mesh(scene,owner,mesh)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_mesh(scene,child,mesh)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_local_bounds(scene,owner,bounds)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_local_bounds(scene,child,bounds)==HENKA_SUCCESS);
    henka_transform t=henka_transform_identity();t.position=(henka_vec3){3,0,4};
    assert(henka_scene_set_entity_transform(scene,owner,t)==HENKA_SUCCESS);
    t.position=(henka_vec3){0,0,2};
    assert(henka_scene_set_entity_transform(scene,child,t)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_parent(scene,child,owner,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_interaction(scene,owner,&(henka_interaction_desc){true,6,"Use assembly"})==HENKA_SUCCESS);
    henka_material material=henka_material_default();
    assert(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&material.shader)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_material(scene,owner,material)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_material(scene,child,material)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_create_with_engine(scene,"proxy.hscene",engine,&authoring)==HENKA_SUCCESS);
    henka_scene_document_id owner_id=0,child_id=0,got=0;
    assert(sandbox3d_game_authoring_register_entity(authoring,owner,&owner_id)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_register_entity(authoring,child,&child_id)==HENKA_SUCCESS);
    henka_scene_document_object object={0};
    const henka_entity entities[]={owner,child};
    for(size_t i=0;i<2U;++i)
    {
        assert(sandbox3d_game_authoring_get_object_for_entity(authoring,entities[i],&got,&object)==HENKA_SUCCESS);
        object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
        object.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
        object.source.primitive_dimensions=(henka_vec3){1,1,1};
        assert(sandbox3d_game_authoring_update_object_for_entity(authoring,entities[i],&object)==HENKA_SUCCESS);
    }
    assert(got==child_id&&object.parent_id==owner_id);
    const henka_ray ray={{0,0,0},{0,0,1}};
    henka_entity hit=0;
    assert(henka_scene_query_interaction(scene,ray,0,ray.origin,&hit)==HENKA_INTERACTION_RESULT_DISABLED&&hit==0);
    object.interaction.proxy_parent_id=owner_id;
    assert(sandbox3d_game_authoring_update_object_for_entity(authoring,child,&object)==HENKA_SUCCESS);
    assert(henka_scene_find_available_interaction(scene,ray,0,ray.origin,&hit)&&hit==owner);
    assert(sandbox3d_game_authoring_undo(authoring)==HENKA_SUCCESS);
    assert(henka_scene_query_interaction(scene,ray,0,ray.origin,&hit)==HENKA_INTERACTION_RESULT_DISABLED&&hit==0);
    assert(sandbox3d_game_authoring_redo(authoring)==HENKA_SUCCESS);
    assert(henka_scene_find_available_interaction(scene,ray,0,ray.origin,&hit)&&hit==owner);
    assert(sandbox3d_game_authoring_reparent_entity(authoring,child,HENKA_INVALID_ENTITY,HENKA_SCENE_PARENT_KEEP_WORLD)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_unregister_entity(authoring,owner)==HENKA_ERROR_INVALID_STATE);
    assert(henka_scene_find_available_interaction(scene,ray,0,ray.origin,&hit)&&hit==owner);
    object.interaction.proxy_parent_id=0U;
    henka_memory_test_fail_after(0U);
    const henka_result allocation_result=sandbox3d_game_authoring_update_object_for_entity(authoring,child,&object);
    henka_memory_test_disable_failures();
    assert(allocation_result==HENKA_ERROR_OUT_OF_MEMORY);
    assert(henka_scene_find_available_interaction(scene,ray,0,ray.origin,&hit)&&hit==owner);
    const henka_scene_precipitation_desc rain={.rain=.4f,.wind={1,-.5f}};
    assert(henka_scene_set_precipitation(scene,rain)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    size_t header_size=0U;unsigned char* header=fixture_read_bytes(path,&header_size);
    assert(header_size>=8U&&fixture_bmp_u32(header+4U)==31U);henka_free(header);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);henka_mesh_destroy(mesh);
    scene=NULL;authoring=NULL;mesh=NULL;
    assert(sandbox3d_game_authoring_open_project_with_engine(root,engine,&scene,&authoring)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(authoring,owner_id,&owner)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(authoring,child_id,&child)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_object_for_entity(authoring,child,&got,&object)==HENKA_SUCCESS&&object.interaction.proxy_parent_id==owner_id);
    assert(henka_scene_find_available_interaction(scene,ray,0,ray.origin,&hit)&&hit==owner);
    henka_scene_precipitation_desc seen={0};assert(henka_scene_get_precipitation(scene,&seen)==HENKA_SUCCESS&&seen.rain==rain.rain);
    assert(sandbox3d_game_authoring_start_play(authoring)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(authoring);assert(play&&play!=scene);
    assert(henka_scene_find_available_interaction(play,ray,0,ray.origin,&hit)&&hit==owner);
    assert(sandbox3d_game_authoring_stop_play(authoring)==HENKA_SUCCESS);
    bool dirty=true;assert(sandbox3d_game_authoring_has_unsaved_changes(authoring,&dirty)==HENKA_SUCCESS&&!dirty);
    object.interaction.proxy_parent_id=0;
    assert(sandbox3d_game_authoring_update_object_for_entity(authoring,child,&object)==HENKA_SUCCESS);
    assert(henka_scene_query_interaction(scene,ray,0,ray.origin,&hit)==HENKA_INTERACTION_RESULT_DISABLED&&hit==0);
    assert(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    header=fixture_read_bytes(path,&header_size);
    assert(header_size>=8U&&fixture_bmp_u32(header+4U)==30U);henka_free(header);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);henka_engine_destroy(engine);
    assert(henka_memory_get_allocation_count()==baseline);
    if(!retain) assert(remove(path)==0&&remove(manifest)==0&&REMOVE_DIRECTORY(root)==0);
    printf("Native authored decorative proxy, undo/redo, pinned deletion/reparent guard, Save/Open/Play and weather roundtrip PASS (owner %llu, child %llu)\n",
        (unsigned long long)owner_id,(unsigned long long)child_id);
}

static const henka_material_asset* test_native_section_asset(henka_scene* scene,
    henka_entity entity,henka_authoring_material_slot_id slot)
{
    henka_mesh* mesh=NULL;
    assert(henka_scene_get_entity_mesh(scene,entity,&mesh)==HENKA_SUCCESS && mesh);
    const henka_material_asset* asset=NULL;bool default_found=false;
    for(size_t p=0;p<mesh->part_count;++p)
        for(size_t i=0;i<mesh->parts[p].draw_section_count;++i)
        {
            const henka_mesh_draw_section* section=&mesh->parts[p].draw_sections[i];
            if(section->material_slot_id==slot){assert(section->material_asset);asset=section->material_asset;}
            if(section->material_slot_id==0){assert(!section->material_asset);default_found=true;}
        }
    assert(asset && default_found);
    return asset;
}

#include "startup_native_material_regression.inc"
#include "thin_glass_persistence_regression.inc"
#include "native_manager_renderer_preservation.inc"

static void test_cold_native_section_material(const char* parent)
{
    const size_t before=henka_memory_get_allocation_count();
    char root[256],other[256],path[512],saved[512],legacy[512],legacy_base[512],legacy_generation[512];
    assert(snprintf(root,sizeof(root),"%s/cold-section",parent)>0);
    assert(snprintf(other,sizeof(other),"%s/cold-section-other",parent)>0);
    assert(CREATE_DIRECTORY(root)==0 && CREATE_DIRECTORY(other)==0);
    henka_engine_config cfg={0};cfg.application_name="Cold native section material";
    cfg.asset_base_path=".";cfg.user_data_base_path=root;cfg.window_width=320;cfg.window_height=240;cfg.window_start_hidden=true;
    henka_engine* engine=NULL;
    assert(henka_engine_create(&cfg,&engine)==HENKA_SUCCESS);
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_material material=henka_material_default();
    assert(henka_assets_load_shader(assets,"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&material.shader)==HENKA_SUCCESS);
    const unsigned char rgba[]={255,20,40,255,20,255,40,255,30,40,255,255,200,200,200,255};
    assert(snprintf(path,sizeof(path),"%s/finish.tga",root)>0);
    assert(henka_authoring_save_tga(path,rgba,sizeof(rgba),2,2)==HENKA_SUCCESS);
    const henka_texture_descriptor texture_desc=henka_texture_descriptor_default_color();
    assert(henka_assets_load_texture_in_root(assets,root,"finish.tga",&texture_desc,&material.base_color_texture)==HENKA_SUCCESS);
    material.use_texture=true;material.roughness=0.375f;
    assert(henka_assets_save_native_material_file(assets,root,"finish.material",&material)==HENKA_SUCCESS);
    henka_material unrelated=henka_material_default();unrelated.shader=material.shader;unrelated.roughness=.75f;
    assert(henka_assets_save_native_material_file(assets,other,"finish.material",&unrelated)==HENKA_SUCCESS);
    henka_authoring_mesh* source=NULL;
    assert(henka_authoring_mesh_create_box(&(henka_authoring_mesh_desc){32,64,32,8},1,1,1,&source)==HENKA_SUCCESS);
    henka_authoring_material_slot_id slot=0,unused=0;
    assert(henka_authoring_mesh_add_material_slot(source,"finish.material",&slot)==HENKA_SUCCESS && slot!=0);
    assert(henka_authoring_mesh_add_material_slot(source,"absent-unused.material",&unused)==HENKA_SUCCESS);
    henka_authoring_face_id face=0;assert(henka_authoring_mesh_get_face_id_at(source,0,&face)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_set_face_material_region(source,face,17)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_set_region_material_slot(source,17,slot)==HENKA_SUCCESS);
    assert(snprintf(path,sizeof(path),"%s/mesh.hams",root)>0 && henka_authoring_mesh_save_file(source,path)==HENKA_SUCCESS);
    assert(snprintf(path,sizeof(path),"%s/mesh.hams",other)>0 && henka_authoring_mesh_save_file(source,path)==HENKA_SUCCESS);
    /* Save an actual editable asset manifest through its canonical owner. */
    henka_material_asset* saved_asset=NULL;
    assert(henka_assets_load_native_material_asset(assets,root,"finish.material",&material,&saved_asset)==HENKA_SUCCESS);
    henka_scene* asset_scene=NULL;assert(henka_scene_create(&asset_scene)==HENKA_SUCCESS);
    const henka_entity part_entity=henka_scene_create_entity_named(asset_scene,"SectionPart");
    sandbox3d_authoring_object* part=NULL;
    assert(sandbox3d_authoring_object_create_from_mesh(engine,asset_scene,part_entity,source,8,&part)==HENKA_SUCCESS);
    henka_material part_material=henka_material_default();part_material.shader=material.shader;
    assert(henka_scene_set_entity_material(asset_scene,part_entity,part_material)==HENKA_SUCCESS);
    /* Save through the actual legacy object project owner before destroying the asset cache. */
    assert(snprintf(legacy,sizeof(legacy),"%s/legacy.project",root)>0);
    assert(snprintf(legacy_base,sizeof(legacy_base),"%s/legacy.hams",root)>0);
    henka_transform stored_transform=henka_transform_identity();stored_transform.position.x=3.25f;
    assert(henka_scene_set_entity_transform(asset_scene,part_entity,stored_transform)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_save_project(part,legacy,legacy_base)==HENKA_SUCCESS);
    const char* generation=sandbox3d_authoring_object_get_source_path(part);
    assert(generation && strlen(generation)<sizeof(legacy_generation));
    (void)snprintf(legacy_generation,sizeof(legacy_generation),"%s",generation);
    sandbox3d_authoring_asset_document* asset_doc=NULL;
    assert(sandbox3d_authoring_asset_document_create(engine,asset_scene,"SectionAsset",&asset_doc)==HENKA_SUCCESS);
    size_t part_index=SIZE_MAX;
    assert(sandbox3d_authoring_asset_document_adopt_part(asset_doc,part,SANDBOX3D_AUTHORING_PRIMITIVE_BOX,&part_index)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_asset_document_save(asset_doc,root,"section.asset")==HENKA_SUCCESS);
    sandbox3d_authoring_asset_document_destroy(asset_doc);henka_scene_destroy(asset_scene);
    henka_authoring_mesh_destroy(source);
    henka_scene_document* document=NULL;assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    henka_scene_document_object doc=henka_scene_document_object_default();
    (void)snprintf(doc.name,sizeof(doc.name),"Slot hydration witness");
    doc.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    (void)snprintf(doc.source.path,sizeof(doc.source.path),"mesh.hams");
    henka_scene_document_id id=0;
    assert(henka_scene_document_add_object(document,&doc,&id)==HENKA_SUCCESS);
    doc.id=id;
    assert(henka_scene_document_save_file(document,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(document,other,"scene.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(document);henka_engine_destroy(engine);engine=NULL;
    /* No cache entries from initial file creation survive destruction. */
    assert(henka_engine_create(&cfg,&engine)==HENKA_SUCCESS);
    assets=henka_engine_get_asset_manager(engine);
    const henka_material_asset* loaded=NULL;
    assert(henka_assets_get_material_asset_for_path(assets,"finish.material",&loaded)==HENKA_ERROR_UNKNOWN && !loaded);
    /* Independent cold legacy project, before any native scene loader primes assets. */
    henka_scene* legacy_scene=NULL;assert(henka_scene_create(&legacy_scene)==HENKA_SUCCESS);
    henka_entity legacy_entity=henka_scene_create_entity_named(legacy_scene,"LegacyNativeSection");
    henka_authoring_mesh* initial_mesh=NULL;
    assert(henka_authoring_mesh_create_box(&(henka_authoring_mesh_desc){32,64,32,8},2,2,2,&initial_mesh)==HENKA_SUCCESS);
    sandbox3d_authoring_object* legacy_object=NULL;
    assert(sandbox3d_authoring_object_create_from_mesh(engine,legacy_scene,legacy_entity,initial_mesh,8,&legacy_object)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(initial_mesh);
    const henka_authoring_mesh* prior_source=sandbox3d_authoring_object_get_mesh(legacy_object);
    const uint64_t prior_revision=sandbox3d_authoring_object_get_geometry_revision(legacy_object);
    henka_mesh* prior_render=NULL;assert(henka_scene_get_entity_mesh(legacy_scene,legacy_entity,&prior_render)==HENKA_SUCCESS);
    henka_transform prior_transform;assert(henka_scene_get_entity_transform(legacy_scene,legacy_entity,&prior_transform)==HENKA_SUCCESS);
    const henka_result legacy_result=sandbox3d_authoring_object_load_project_with_material_root(legacy_object,legacy,root,NULL,NULL);
    printf("Cold native legacy project reload result=%d, prior empty manager cache\n",(int)legacy_result);fflush(stdout);
    if(legacy_result!=HENKA_SUCCESS)
    {
        henka_mesh* retained_render=NULL;henka_transform retained_transform;
        assert(sandbox3d_authoring_object_get_mesh(legacy_object)==prior_source);
        assert(sandbox3d_authoring_object_get_geometry_revision(legacy_object)==prior_revision);
        assert(henka_scene_get_entity_mesh(legacy_scene,legacy_entity,&retained_render)==HENKA_SUCCESS && retained_render==prior_render);
        assert(henka_scene_get_entity_transform(legacy_scene,legacy_entity,&retained_transform)==HENKA_SUCCESS);
        assert(retained_transform.position.x==prior_transform.position.x);
    }
    assert(legacy_result==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_get_geometry_revision(legacy_object)==prior_revision+1U);
    assert(henka_assets_get_material_asset_for_path(assets,"finish.material",&loaded)==HENKA_SUCCESS && loaded);
    assert(test_native_section_asset(legacy_scene,legacy_entity,slot)==loaded);
    henka_transform loaded_transform;assert(henka_scene_get_entity_transform(legacy_scene,legacy_entity,&loaded_transform)==HENKA_SUCCESS && loaded_transform.position.x==stored_transform.position.x);
    henka_material legacy_material={0};henka_asset_metadata legacy_texture={0};
    assert(henka_assets_get_material_asset_material(loaded,&legacy_material)==HENKA_SUCCESS && legacy_material.roughness==.375f);
    assert(legacy_material.base_color_texture && henka_assets_get_texture_metadata(assets,legacy_material.base_color_texture,&legacy_texture)==HENKA_SUCCESS);
    assert(legacy_texture.source_path && strcmp(legacy_texture.source_path,"finish.tga")==0);
    char legacy_alias[512];assert(snprintf(legacy_alias,sizeof(legacy_alias),"%s/.",root)>0);
    assert(sandbox3d_authoring_object_load_project_with_material_root(legacy_object,legacy,legacy_alias,NULL,NULL)==HENKA_SUCCESS);
    assert(test_native_section_asset(legacy_scene,legacy_entity,slot)==loaded);
    prior_source=sandbox3d_authoring_object_get_mesh(legacy_object);
    const uint64_t loaded_revision=sandbox3d_authoring_object_get_geometry_revision(legacy_object);
    assert(henka_scene_get_entity_mesh(legacy_scene,legacy_entity,&prior_render)==HENKA_SUCCESS);
    assert(snprintf(path,sizeof(path),"%s/finish.material",root)>0);
    assert(snprintf(saved,sizeof(saved),"%s/finish.material-withheld",root)>0 && rename(path,saved)==0);
    assert(sandbox3d_authoring_object_load_project_with_material_root(legacy_object,legacy,root,NULL,NULL)!=HENKA_SUCCESS);
    assert(rename(saved,path)==0);
    assert(sandbox3d_authoring_object_load_project_with_material_root(legacy_object,legacy,other,NULL,NULL)!=HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_get_mesh(legacy_object)==prior_source);
    assert(sandbox3d_authoring_object_get_geometry_revision(legacy_object)==loaded_revision);
    henka_mesh* retained_legacy_render=NULL;
    assert(henka_scene_get_entity_mesh(legacy_scene,legacy_entity,&retained_legacy_render)==HENKA_SUCCESS && retained_legacy_render==prior_render);
    assert(test_native_section_asset(legacy_scene,legacy_entity,slot)==loaded);
    assert(henka_scene_get_entity_transform(legacy_scene,legacy_entity,&loaded_transform)==HENKA_SUCCESS && loaded_transform.position.x==stored_transform.position.x);
    printf("Cold legacy project slot, texture identity, warm alias, missing/conflicting root rollback PASS\n");
    sandbox3d_authoring_object_destroy(legacy_object);henka_scene_destroy(legacy_scene);henka_engine_destroy(engine);engine=NULL;
    /* Preserve the original independent cold scene regression, rather than warm it. */
    assert(henka_engine_create(&cfg,&engine)==HENKA_SUCCESS);assets=henka_engine_get_asset_manager(engine);loaded=NULL;
    assert(henka_assets_get_material_asset_for_path(assets,"finish.material",&loaded)==HENKA_ERROR_UNKNOWN && !loaded);
    henka_scene* scene=NULL;sandbox3d_game_authoring* coordinator=NULL;
    const henka_result cold=sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&scene,&coordinator);
    printf("Cold native section open result=%d; slot=%u empty prior cache\n",(int)cold,(unsigned)slot);fflush(stdout);
    assert(cold==HENKA_SUCCESS && scene && coordinator);
    assert(henka_assets_get_material_asset_for_path(assets,"finish.material",&loaded)==HENKA_SUCCESS && loaded);
    henka_material got={0};assert(henka_assets_get_material_asset_material(loaded,&got)==HENKA_SUCCESS);
    henka_asset_metadata tex={0};
    assert(got.roughness==0.375f && got.base_color_texture && henka_assets_get_texture_metadata(assets,got.base_color_texture,&tex)==HENKA_SUCCESS);
    assert(tex.source_path && strcmp(tex.source_path,"finish.tga")==0);
    henka_texture* exact_texture=NULL;
    assert(henka_assets_load_texture_in_root(assets,root,"finish.tga",&texture_desc,&exact_texture)==HENKA_SUCCESS && exact_texture==got.base_color_texture);
    henka_entity entity=0;assert(sandbox3d_game_authoring_get_entity_for_document_id(coordinator,id,&entity)==HENKA_SUCCESS);
    assert(test_native_section_asset(scene,entity,slot)==loaded);
    henka_mesh* mesh=NULL;assert(henka_scene_get_entity_mesh(scene,entity,&mesh)==HENKA_SUCCESS && mesh);
    /* Warm opening uses exact existing borrowed asset identity. */
    henka_scene* warm_scene=NULL;sandbox3d_game_authoring* warm=NULL;
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&warm_scene,&warm)==HENKA_SUCCESS);
    henka_entity warm_entity=0;assert(sandbox3d_game_authoring_get_entity_for_document_id(warm,id,&warm_entity)==HENKA_SUCCESS);
    assert(test_native_section_asset(warm_scene,warm_entity,slot)==loaded);
    sandbox3d_game_authoring_destroy(warm);henka_scene_destroy(warm_scene);warm=NULL;warm_scene=NULL;
    char alias[512];assert(snprintf(alias,sizeof(alias),"%s/.",root)>0);
    assert(sandbox3d_game_authoring_open_scene_with_engine(alias,"scene.hscene",engine,&warm_scene,&warm)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(warm,id,&warm_entity)==HENKA_SUCCESS && test_native_section_asset(warm_scene,warm_entity,slot)==loaded);
    sandbox3d_game_authoring_destroy(warm);henka_scene_destroy(warm_scene);
    /* Same relative material identity in another project is not the same source. */
    henka_scene* rejected=NULL;sandbox3d_game_authoring* rejected_coordinator=NULL;
    assert(sandbox3d_game_authoring_open_scene_with_engine(other,"scene.hscene",engine,&rejected,&rejected_coordinator)!=HENKA_SUCCESS && !rejected && !rejected_coordinator);
    assert(henka_assets_get_material_asset_material(loaded,&got)==HENKA_SUCCESS && got.roughness==.375f);
    /* Missing file during warm reload must leave the live scene untouched. */
    assert(snprintf(path,sizeof(path),"%s/finish.material",root)>0);
    assert(snprintf(saved,sizeof(saved),"%s/finish.backup",root)>0);
    assert(rename(path,saved)==0);
    const uint64_t revision=henka_scene_get_render_revision(scene);
    assert(sandbox3d_game_authoring_reload(coordinator,root)!=HENKA_SUCCESS);
    henka_mesh* unchanged=NULL;
    assert(henka_scene_get_entity_mesh(scene,entity,&unchanged)==HENKA_SUCCESS && unchanged==mesh && henka_scene_get_render_revision(scene)==revision);
    assert(rename(saved,path)==0);
    sandbox3d_game_authoring_destroy(coordinator);henka_scene_destroy(scene);henka_engine_destroy(engine);engine=NULL;
    /* Editor restore is also a separate cold path: no game load warmed it. */
    assert(henka_engine_create(&cfg,&engine)==HENKA_SUCCESS);
    assets=henka_engine_get_asset_manager(engine);loaded=NULL;
    assert(henka_assets_get_material_asset_for_path(assets,"finish.material",&loaded)==HENKA_ERROR_UNKNOWN);
    henka_scene* editable_scene=NULL;assert(henka_scene_create(&editable_scene)==HENKA_SUCCESS);
    const henka_entity editable_entity=henka_scene_create_entity_named(editable_scene,"Editable slot");
    sandbox3d_authoring_object* editable=NULL;
    assert(sandbox3d_authoring_object_restore_scene_geometry(engine,editable_scene,editable_entity,root,&doc,8,&editable)==HENKA_SUCCESS);
    henka_authoring_material_slot_id actual=0;
    assert(henka_authoring_mesh_get_region_material_slot(sandbox3d_authoring_object_get_mesh(editable),17,&actual)==HENKA_SUCCESS && actual==slot);
    assert(henka_assets_get_material_asset_for_path(assets,"finish.material",&loaded)==HENKA_SUCCESS && test_native_section_asset(editable_scene,editable_entity,slot)==loaded);
    sandbox3d_authoring_object_destroy(editable);henka_scene_destroy(editable_scene);henka_engine_destroy(engine);engine=NULL;
    /* The separate editable asset-document loader starts with a cold manager too. */
    assert(henka_engine_create(&cfg,&engine)==HENKA_SUCCESS);
    assets=henka_engine_get_asset_manager(engine);loaded=NULL;asset_scene=NULL;asset_doc=NULL;
    assert(henka_assets_get_material_asset_for_path(assets,"finish.material",&loaded)==HENKA_ERROR_UNKNOWN);
    assert(henka_scene_create(&asset_scene)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_asset_document_load(engine,asset_scene,root,"section.asset",8,NULL,&asset_doc)==HENKA_SUCCESS);
    part=sandbox3d_authoring_asset_document_get_part(asset_doc,0);assert(part);
    assert(henka_assets_get_material_asset_for_path(assets,"finish.material",&loaded)==HENKA_SUCCESS &&
        test_native_section_asset(asset_scene,sandbox3d_authoring_object_get_entity(part),slot)==loaded);
    sandbox3d_authoring_asset_document_destroy(asset_doc);henka_scene_destroy(asset_scene);henka_engine_destroy(engine);
    const char* asset_files[]={"section.asset","authored_assets/SectionAsset/rev1/SectionPart.hams","authored_assets/SectionAsset/rev1/SectionPart.material"};
    for(size_t i=0;i<3;++i){assert(snprintf(path,sizeof(path),"%s/%s",root,asset_files[i])>0 && remove(path)==0);}
    const char* asset_dirs[]={"authored_assets/SectionAsset/rev1","authored_assets/SectionAsset","authored_assets"};
    for(size_t i=0;i<3;++i){assert(snprintf(path,sizeof(path),"%s/%s",root,asset_dirs[i])>0 && REMOVE_DIRECTORY(path)==0);}
    const char* files[]={"finish.tga","finish.material","mesh.hams","scene.hscene"};
    for(size_t i=0;i<4;++i){assert(snprintf(path,sizeof(path),"%s/%s",root,files[i])>0 && remove(path)==0);}
    for(size_t i=1;i<4;++i){assert(snprintf(path,sizeof(path),"%s/%s",other,files[i])>0 && remove(path)==0);}
    assert(remove(legacy)==0 && remove(legacy_generation)==0);
    assert(REMOVE_DIRECTORY(root)==0 && REMOVE_DIRECTORY(other)==0);
    assert(henka_memory_get_allocation_count()==before);
    printf("Cold section material runtime, editor and editable asset slot, exact texture identity, warm reuse, missing and mismatched rejection PASS\n");
}

static void test_default_native_material(const char* parent)
{
    char root[256],path[512];
    assert(snprintf(root,sizeof(root),"%s/default-material",parent)>0);
    assert(CREATE_DIRECTORY(root)==0);
    henka_authoring_mesh* source=NULL;
    assert(henka_authoring_mesh_create_box(&(henka_authoring_mesh_desc){32,64,32,8},2,2,2,&source)==HENKA_SUCCESS);
    assert(snprintf(path,sizeof(path),"%s/cover.hams",root)>0);
    assert(henka_authoring_mesh_save_file(source,path)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    henka_scene_document* document=NULL;
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    henka_scene_document_object cover=henka_scene_document_object_default(),target=cover;
    (void)snprintf(cover.name,sizeof(cover.name),"Native default cover");cover.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    (void)snprintf(cover.source.path,sizeof(cover.source.path),"cover.hams");
    (void)snprintf(target.name,sizeof(target.name),"Primitive default target");target.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
    target.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;target.transform.position.z=-3.0f;
    henka_scene_document_id cover_id=0,target_id=0;
    assert(henka_scene_document_add_object(document,&cover,&cover_id)==HENKA_SUCCESS);
    assert(henka_scene_document_add_object(document,&target,&target_id)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_orthographic(5,1,0.1f,20.0f);camera.position.z=5;
    assert(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    assert(henka_scene_document_set_camera(document,&camera)==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(document,root,"default.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(document);
    henka_engine_config cfg={0};cfg.application_name="Native implicit material regression";cfg.asset_base_path=".";
    cfg.user_data_base_path=root;cfg.window_width=320;cfg.window_height=240;cfg.window_start_hidden=true;
    henka_engine* engine=NULL;henka_scene* scene=NULL;sandbox3d_game_authoring* authoring=NULL;
    assert(henka_engine_create(&cfg,&engine)==HENKA_SUCCESS);
    test_interaction_geometry_gap(engine);
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"default.hscene",engine,&scene,&authoring)==HENKA_SUCCESS);
    henka_entity cover_entity=HENKA_INVALID_ENTITY,target_entity=HENKA_INVALID_ENTITY;
    assert(sandbox3d_game_authoring_get_entity_for_document_id(authoring,cover_id,&cover_entity)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(authoring,target_id,&target_entity)==HENKA_SUCCESS);
    henka_material material=henka_material_default();
    assert(henka_scene_get_entity_material(scene,cover_entity,&material)==HENKA_SUCCESS && material.shader);
    assert(henka_scene_get_entity_material(scene,target_entity,&material)==HENKA_SUCCESS && material.shader);
    henka_scene_occlusion_sample sample={0};
    assert(henka_camera_screen_pick_segment(&camera,320,240,(henka_vec2){160,120},&sample.ray,&sample.maximum_distance)==HENKA_SUCCESS);
    assert(henka_scene_test_opaque_occlusion(scene,&camera,target_entity,HENKA_INVALID_ENTITY,&sample,1)==HENKA_SUCCESS && sample.occluded);
    bool dirty=true;
    assert(sandbox3d_game_authoring_has_unsaved_changes(authoring,&dirty)==HENKA_SUCCESS && !dirty);
    assert(sandbox3d_game_authoring_start_play(authoring)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(authoring);
    assert(play && play!=scene && henka_scene_get_entity_material(play,cover_entity,&material)==HENKA_SUCCESS && material.shader);
    sample.occluded=false;
    assert(henka_scene_test_opaque_occlusion(play,&camera,target_entity,HENKA_INVALID_ENTITY,&sample,1)==HENKA_SUCCESS && sample.occluded);
    assert(sandbox3d_game_authoring_stop_play(authoring)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_has_unsaved_changes(authoring,&dirty)==HENKA_SUCCESS && !dirty);
    assert(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(document,root,"default.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_get_object(document,cover_id,&cover)==HENKA_SUCCESS && !cover.renderer.material_override && !cover.renderer.material_path[0]);
    assert(henka_scene_document_get_object(document,target_id,&target)==HENKA_SUCCESS && !target.renderer.material_override && !target.renderer.material_path[0]);
    henka_scene_document_destroy(document);document=NULL;
    /* Real edits on the implicit default become explicit material overrides
     * instead of being lost under the canonical default preservation rule. */
    assert(henka_scene_get_entity_material(scene,cover_entity,&material)==HENKA_SUCCESS);
    material.base_color=(henka_vec4){0.2f,0.4f,0.6f,1.0f};
    assert(henka_scene_set_entity_material(scene,cover_entity,material)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_has_unsaved_changes(authoring,&dirty)==HENKA_SUCCESS && dirty);
    assert(sandbox3d_game_authoring_save(authoring,root)==HENKA_SUCCESS);
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(document,root,"default.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_get_object(document,cover_id,&cover)==HENKA_SUCCESS && cover.renderer.material_override && cover.renderer.base_color.x==0.2f);
    assert(henka_scene_document_get_object(document,target_id,&target)==HENKA_SUCCESS && !target.renderer.material_override);
    henka_scene_document_destroy(document);
    sandbox3d_game_authoring_destroy(authoring);henka_scene_destroy(scene);henka_engine_destroy(engine);
    assert(snprintf(path,sizeof(path),"%s/cover.hams",root)>0);assert(remove(path)==0);
    assert(snprintf(path,sizeof(path),"%s/default.hscene",root)>0);assert(remove(path)==0);
    assert(snprintf(path,sizeof(path),"%s/henka.project",root)>0);assert(remove(path)==0);
    assert(REMOVE_DIRECTORY(root)==0);
    puts("Implicit native material shader, real opaque occlusion and no override/dirty mutation PASS");
}
#endif

#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
/* Engine shutdown reports the process-wide allocation counter, including
 * caller-owned objects intentionally surviving an engine restart. Check the
 * exact external baseline rather than suppressing that diagnostic or relying
 * only on final process cleanup. */
static void test_engine_external_allocations(size_t expected,const char* phase)
{
    const size_t observed=henka_memory_get_allocation_count();
    printf("Engine external-owner allocations: %s expected=%zu observed=%zu\n",phase,expected,observed);
    assert(observed==expected);
}

static void test_persisted_obj_make_editable(const char* root)
{
    char obj_root[256];
    assert(snprintf(obj_root,sizeof(obj_root),"%s/obj",root)>0);
    assert(CREATE_DIRECTORY(obj_root)==0);
    root=obj_root;
    char path[512],relative[512],scene_path[512],edited_path[512];
    assert(snprintf(relative,sizeof(relative),"%s/editable-quad.obj",root)>0);
    assert(snprintf(scene_path,sizeof(scene_path),"%s/obj-scene.hscene",root)>0);
    assert(snprintf(edited_path,sizeof(edited_path),"%s/obj-edited.hscene",root)>0);
    FILE* file=NULL;
#ifdef _WIN32
    assert(fopen_s(&file,relative,"wbx")==0);
#else
    file=fopen(relative,"wbx");
#endif
    assert(file);
    const char quad[]="v 0 0 0\nv 2 0 0\nv 2 2 0\nv 0 2 0\nf 1 2 3 4\n";
    assert(fwrite(quad,1,sizeof(quad)-1U,file)==sizeof(quad)-1U && fclose(file)==0);
    henka_scene_document* document=NULL;
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    henka_scene_document_object entry=henka_scene_document_object_default();
    (void)snprintf(entry.name,sizeof(entry.name),"Editable OBJ");
    entry.transform.position=(henka_vec3){3,4,5};
    entry.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
    entry.source.asset_kind=HENKA_SCENE_DOCUMENT_ASSET_MESH;
    (void)snprintf(entry.source.path,sizeof(entry.source.path),"%s",relative);
    entry.renderer.material_override=true;
    entry.renderer.base_color=(henka_vec4){0.25f,0.5f,0.75f,1.0f};
    assert(sandbox3d_project_native_geometry_import_source_supported(&entry));
    henka_scene_document_object unsupported=entry;
    unsupported.source.asset_kind=HENKA_SCENE_DOCUMENT_ASSET_PREFAB;
    assert(!sandbox3d_project_native_geometry_import_source_supported(&unsupported));
    unsupported=entry; (void)snprintf(unsupported.source.path,sizeof(unsupported.source.path),"example.gltf");
    assert(!sandbox3d_project_native_geometry_import_source_supported(&unsupported));
    henka_scene_document_id id=HENKA_INVALID_SCENE_DOCUMENT_ID;
    assert(henka_scene_document_add_object(document,&entry,&id)==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(document,root,"obj-scene.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(document);
    henka_engine* engine=NULL;
    henka_engine_config config={0};
    config.application_name="Persisted OBJ Make Editable";
    config.asset_base_path=".";
    config.user_data_base_path=root;
    config.window_width=320; config.window_height=240; config.window_start_hidden=true;
    const size_t external_baseline=henka_memory_get_allocation_count();
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    henka_scene* scene=NULL;
    sandbox3d_game_authoring* coordinator=NULL;
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"obj-scene.hscene",engine,
        &scene,&coordinator)==HENKA_SUCCESS);
    henka_entity entity=HENKA_INVALID_ENTITY;
    assert(sandbox3d_game_authoring_get_entity_for_document_id(coordinator,id,&entity)==HENKA_SUCCESS);
    const char* source=NULL;
    assert(sandbox3d_game_authoring_get_editable_obj_source(coordinator,entity,&source)==HENKA_SUCCESS);
    assert(source && !strcmp(source,relative));
    char* resolved=NULL;
    assert(sandbox3d_game_authoring_resolve_editable_obj_source(coordinator,entity,&resolved)==HENKA_SUCCESS);
    henka_mesh *imported=NULL,*mesh=NULL,*other=NULL;
    assert(henka_scene_get_entity_mesh(scene,entity,&imported)==HENKA_SUCCESS && imported);
    henka_material material_before,material_after;
    assert(henka_scene_get_entity_material(scene,entity,&material_before)==HENKA_SUCCESS);
    assert(henka_mesh_create_cube(engine,&other)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_mesh(scene,entity,other)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_editable_obj_source(coordinator,entity,&source)!=HENKA_SUCCESS && !source);
    assert(henka_scene_set_entity_mesh(scene,entity,imported)==HENKA_SUCCESS);
    henka_mesh_destroy(other);
    henka_authoring_mesh* unsanctioned=NULL;
    henka_authoring_mesh_desc mesh_desc=henka_authoring_mesh_desc_default();
    assert(henka_authoring_mesh_create_plane(&mesh_desc,2,2,&unsanctioned)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry invalid={id,unsanctioned,NULL,imported};
    assert(sandbox3d_game_authoring_save_as_native_geometry(coordinator,root,"obj-edited.hscene",&invalid,1U)!=HENKA_SUCCESS);
    henka_authoring_mesh_destroy(unsanctioned);
    assert(sandbox3d_game_authoring_get_editable_obj_source(coordinator,HENKA_INVALID_ENTITY,&source)!=HENKA_SUCCESS && !source);
    /* Cached asset remains visible if its authorized file disappears. */
    assert(snprintf(path,sizeof(path),"%s/held.obj",root)>0);
    assert(rename(relative,path)==0);
    char* missing=NULL;
    assert(sandbox3d_game_authoring_resolve_editable_obj_source(coordinator,entity,&missing)!=HENKA_SUCCESS && !missing);
    sandbox3d_authoring_object* owner=NULL;
    assert(sandbox3d_authoring_object_create_from_obj(engine,scene,entity,resolved,0U,&owner)!=HENKA_SUCCESS && !owner);
    assert(henka_scene_get_entity_mesh(scene,entity,&mesh)==HENKA_SUCCESS && mesh==imported);
    assert(rename(path,relative)==0);
    assert(sandbox3d_authoring_object_create_from_obj(engine,scene,entity,resolved,0U,&owner)==HENKA_SUCCESS);
    henka_free(resolved); resolved=NULL;
    assert(owner && sandbox3d_authoring_object_get_previous_scene_mesh(owner)==imported);
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(owner));
    assert(counts.vertices==4U && counts.edges==4U && counts.faces==1U);
    assert(henka_scene_get_entity_material(scene,entity,&material_after)==HENKA_SUCCESS);
    assert(material_after.base_color.x==material_before.base_color.x &&
           material_after.base_color.y==material_before.base_color.y &&
           material_after.base_color.z==material_before.base_color.z);
    assert(sandbox3d_game_authoring_get_editable_obj_source(coordinator,entity,&source)!=HENKA_SUCCESS);
    henka_scene_document_object bound;
    assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,entity,&id,&bound)==HENKA_SUCCESS);
    assert(!bound.physics.enabled);
    /* The actual saved-box policy must not create a hidden body for this
       ordinary planar render-only asset. */
    henka_physics_world* world=NULL;
    assert(henka_physics_world_create(&world)==HENKA_SUCCESS);
    henka_physics_body_id body=HENKA_INVALID_PHYSICS_BODY_ID;
    assert(sandbox3d_native_editor_attach_saved_box(scene,world,owner,&bound,&body)==HENKA_SUCCESS);
    assert(body==HENKA_INVALID_PHYSICS_BODY_ID);
    henka_physics_world_destroy(world);
    henka_authoring_face_id face=HENKA_AUTHORING_INVALID_ID;
    assert(henka_authoring_mesh_get_face_id_at(sandbox3d_authoring_object_get_mesh(owner),0U,&face)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_select_face(owner,face)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_move_selected_components(owner,(henka_vec3){0,0,1})==HENKA_SUCCESS);
    const henka_authoring_mesh* snapshot=NULL;
    henka_settings* metadata=NULL;
    assert(sandbox3d_authoring_object_get_scene_source_snapshot(owner,&bound,false,&snapshot,&metadata)==HENKA_SUCCESS && snapshot);
    const sandbox3d_project_native_geometry missing_witness={id,snapshot,metadata,NULL};
    assert(sandbox3d_game_authoring_save_as_native_geometry(coordinator,root,"obj-edited.hscene",&missing_witness,1U)!=HENKA_SUCCESS);
    const sandbox3d_project_native_geometry native={id,snapshot,metadata,imported};
    assert(sandbox3d_game_authoring_save_as_native_geometry(coordinator,root,"obj-edited.hscene",&native,1U)==HENKA_SUCCESS);
    henka_settings_destroy(metadata);
    assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,entity,&id,&bound)==HENKA_SUCCESS);
    assert(bound.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH && !bound.physics.enabled);
    char *native_path=NULL,*native_metadata_path=NULL;
    assert(henka_path_resolve_confined(root,bound.source.path,&native_path)==HENKA_SUCCESS);
    if (bound.source.native_metadata_path[0])
        assert(henka_path_resolve_confined(root,bound.source.native_metadata_path,&native_metadata_path)==HENKA_SUCCESS);
    sandbox3d_authoring_object_destroy(owner);
    sandbox3d_game_authoring_destroy(coordinator);
    henka_scene_destroy(scene);
    scene=NULL; coordinator=NULL; owner=NULL;
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"obj-edited.hscene",engine,&scene,&coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(coordinator,id,&entity)==HENKA_SUCCESS);
    assert(sandbox3d_authoring_object_restore_scene_geometry(engine,scene,entity,root,&bound,0U,&owner)==HENKA_SUCCESS);
    const henka_authoring_mesh_counts restored=henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(owner));
    assert(restored.vertices==4U && restored.edges==4U && restored.faces==1U);
    henka_vec3 center,extents;
    assert(henka_authoring_mesh_get_bounds(sandbox3d_authoring_object_get_mesh(owner),&center,&extents)==HENKA_SUCCESS);
    assert(center.z==1.0f && extents.z==0.0f);
    sandbox3d_authoring_object_destroy(owner);
    sandbox3d_game_authoring_destroy(coordinator);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
    test_engine_external_allocations(external_baseline+1U+(native_metadata_path?1U:0U),"OBJ retained source paths");
    assert(remove(native_path)==0);henka_free(native_path);
    if (native_metadata_path) {assert(remove(native_metadata_path)==0);henka_free(native_metadata_path);}
    test_engine_external_allocations(external_baseline,"OBJ paths released");
#ifdef _WIN32
    assert(fopen_s(&file,relative,"rb")==0);
#else
    file=fopen(relative,"rb");
#endif
    assert(file);
    char check[sizeof(quad)]={0};assert(fread(check,1,sizeof(quad)-1U,file)==sizeof(quad)-1U);
    assert(fclose(file)==0 && !memcmp(check,quad,sizeof(quad)-1U));
    assert(remove(relative)==0 && remove(scene_path)==0 && remove(edited_path)==0);
    assert(snprintf(path,sizeof(path),"%s/henka.project",root)>0);
    assert(remove(path)==0 && REMOVE_DIRECTORY(root)==0);
    puts("Persisted canonical OBJ Make Editable, native quad edit and reopen PASS");
}
#endif

static void test_native_surface_reload_ownership(void)
{
    sandbox3d_sculpt_capture sculpt={0};
    sandbox3d_projection_stroke projection={0};
    sculpt.viewport=true;
    assert(!sandbox3d_native_surface_busy(&sculpt,&projection,false,false,false));
    assert(sandbox3d_native_surface_busy(&sculpt,&projection,true,false,false));
    assert(sandbox3d_native_surface_busy(&sculpt,&projection,false,true,false));
    assert(sandbox3d_native_surface_busy(&sculpt,&projection,false,false,true));
    projection.active=true;
    assert(sandbox3d_native_surface_busy(&sculpt,&projection,false,false,false));
    projection.active=false;
    sculpt.armed=true;
    assert(sandbox3d_native_surface_busy(&sculpt,&projection,false,false,false));
    sculpt.armed=false;
    sculpt.active=true;
    assert(sandbox3d_native_surface_busy(&sculpt,&projection,false,false,false));
}

#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
#include "native_gait_fixture.inc"
#endif

int main(int argc,char** argv)
{
    test_native_surface_reload_ownership();
#ifdef _WIN32
    /* A failed assertion must terminate the hosted gate, not wait behind an
     * unattended Windows debug-runtime message box until CTest times out. */
    (void)_set_error_mode(_OUT_TO_STDERR);
#endif
#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
    if ((argc==3 && (!strcmp(argv[1],"--check-native-animation") ||
        !strcmp(argv[1],"--save-gait") || !strcmp(argv[1],"--save-rotated-gait"))) ||
        (argc==4 && (!strcmp(argv[1],"--check-gait") || !strcmp(argv[1],"--check-equipment-gait"))))
    {
        const size_t before=henka_memory_get_allocation_count();
        henka_engine_config cfg={0};
        cfg.application_name="Native Play animation";
        cfg.window_width=320;cfg.window_height=240;
        cfg.asset_base_path=".";
        henka_engine* client=NULL;
        assert(henka_engine_create(&cfg,&client)==HENKA_SUCCESS);
        if (!strcmp(argv[1],"--save-gait")) gait_save(client,argv[2],false);
        else if (!strcmp(argv[1],"--save-rotated-gait")) gait_save(client,argv[2],true);
        else if (argc==4) gait_play(client,argv[2],argv[3],!strcmp(argv[1],"--check-equipment-gait"));
        else test_native_play_animation(client,argv[2]);
        henka_engine_destroy(client);
        assert(henka_memory_get_allocation_count()==before);
        return 0;
    }
    if(argc==3 && !strcmp(argv[1],"--manager-renderer-preservation"))
    { test_native_manager_renderer_preservation(argv[2]); return 0; }
    if(argc==3 && !strcmp(argv[1],"--thin-glass-persistence"))
    { test_thin_glass_persistence(argv[2]); return 0; }
    if(argc==3 && !strcmp(argv[1],"--startup-material-transaction"))
    { test_startup_native_material_transaction(argv[2]); return 0; }
    if(argc==3 && !strcmp(argv[1],"--cold-native-slot"))
    { test_cold_native_section_material(argv[2]); return 0; }
    if(argc==3 && !strcmp(argv[1],"--retain-interaction-proxy"))
    {
        test_authored_interaction_proxy(argv[2],true);
        return 0;
    }
    if (argc==3 && !strcmp(argv[1],"--check-weather-shelter"))
    {
        const size_t weather_baseline=henka_memory_get_allocation_count();
        test_weather_shelter_capture(argv[2]);
        assert(henka_memory_get_allocation_count()==weather_baseline);
        return 0;
    }
    if (argc==3 && !strcmp(argv[1],"--check-store"))
    {
        verify_store_play(argv[2]);
        return 0;
    }
#else
    (void)argv;
#endif
    if (argc!=1) return 1;
    const size_t baseline=henka_memory_get_allocation_count();
    char root[96];
    unsigned int attempt=0;
    for (;attempt<128U;++attempt)
    {
        assert(snprintf(root,sizeof(root),"game-native-scene-%lu-%u",(unsigned long)PROCESS_ID(),attempt)>0);
        if (CREATE_DIRECTORY(root)==0) break;
    }
    assert(attempt<128U);
#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
    test_authored_weather_capture(root);
    test_weather_shelter_capture(root);
    test_authored_interaction_proxy(root,false);
    test_default_native_material(root);
    test_cold_native_section_material(root);
    test_startup_native_material_transaction(root);
    test_thin_glass_persistence(root);
    test_native_manager_renderer_preservation(root);
    test_persisted_obj_make_editable(root);
#endif

    henka_scene* scene=NULL;
    sandbox3d_game_authoring* coordinator=NULL;
    henka_authoring_mesh *box=NULL,*plane=NULL;
    henka_scene_document* disk=NULL;
    const henka_authoring_mesh_desc desc={16,32,16,4};
    assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_create(scene,"",&coordinator)==HENKA_SUCCESS);
    const henka_entity wall=henka_scene_create_entity_named(scene,"Wall");
    const henka_entity floor=henka_scene_create_entity_named(scene,"Floor");
    henka_scene_document_id wall_id=0,floor_id=0;
    assert(wall!=HENKA_INVALID_ENTITY && floor!=HENKA_INVALID_ENTITY);
    assert(sandbox3d_game_authoring_register_entity(coordinator,wall,&wall_id)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_register_entity(coordinator,floor,&floor_id)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_create_box(&desc,2,3,4,&box)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_create_plane(&desc,5,6,&plane)==HENKA_SUCCESS);
#if defined(HENKA_HEADLESS_NATIVE_TERRAIN_PROBE)
    int graphics_owner=0;
    test_native_terrain_reload((henka_engine*)&graphics_owner,root,box);
#endif
    const sandbox3d_project_native_geometry sources[]={{wall_id,box,NULL,NULL},{floor_id,plane,NULL,NULL}};
    assert(sandbox3d_game_authoring_save_as_native_geometry(coordinator,root,"scene.hscene",sources,2)==HENKA_SUCCESS);
    bool dirty=true;
    assert(sandbox3d_game_authoring_has_unsaved_changes(coordinator,&dirty)==HENKA_SUCCESS && !dirty);
    henka_scene_document_object old_wall,old_floor,current;
    assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,wall,&wall_id,&old_wall)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,floor,&floor_id,&old_floor)==HENKA_SUCCESS);
    assert(old_wall.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH);
    assert(old_floor.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH);
    char* old_wall_path=NULL;
    char* old_floor_path=NULL;
    assert(henka_path_resolve_confined(root,old_wall.source.path,&old_wall_path)==HENKA_SUCCESS);
    assert(henka_path_resolve_confined(root,old_floor.source.path,&old_floor_path)==HENKA_SUCCESS);
    /* Save As collision must restore the live document and saved snapshot. */
    henka_authoring_modifier_recipe working_recipe={0};
    sandbox3d_paint working_paint={0};
    working_paint.image.pixel[0][0]=7U;
    henka_settings* working_metadata=NULL;
    assert(sandbox3d_scene_metadata_encode(&working_recipe,&working_paint,NULL,&working_metadata)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry change={wall_id,plane,working_metadata,NULL};
    assert(sandbox3d_game_authoring_save_as_native_geometry(coordinator,root,"scene.hscene",&change,1)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,wall,&wall_id,&current)==HENKA_SUCCESS);
    assert(strcmp(current.source.path,old_wall.source.path)==0);
    assert(sandbox3d_game_authoring_has_unsaved_changes(coordinator,&dirty)==HENKA_SUCCESS && !dirty);
    assert(sandbox3d_game_authoring_save_native_geometry(coordinator,root,&change,1)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_has_unsaved_changes(coordinator,&dirty)==HENKA_SUCCESS && !dirty);
    assert(sandbox3d_game_authoring_get_object_for_entity(coordinator,wall,&wall_id,&current)==HENKA_SUCCESS);
    assert(strcmp(current.source.path,old_wall.source.path)!=0);
    char* new_wall_path=NULL;
    assert(henka_path_resolve_confined(root,current.source.path,&new_wall_path)==HENKA_SUCCESS);
    char* new_metadata_path=NULL;
    assert(henka_path_resolve_confined(root,current.source.native_metadata_path,&new_metadata_path)==HENKA_SUCCESS);
    /* Unchanged source must not re-publish an externally corrupted sidecar. */
    henka_settings* corrupted=NULL;
    assert(henka_settings_create(&corrupted)==HENKA_SUCCESS);
    assert(henka_settings_load_file(corrupted,new_metadata_path)==HENKA_SUCCESS);
    assert(henka_settings_set_string(corrupted,"unknown.field","invalid")==HENKA_SUCCESS);
    assert(henka_settings_save_file(corrupted,new_metadata_path)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_save(coordinator,root)!=HENKA_SUCCESS);
    henka_settings_destroy(corrupted);
    assert(henka_settings_save_file(working_metadata,new_metadata_path)==HENKA_SUCCESS);
    henka_settings_destroy(working_metadata);
    assert(sandbox3d_game_authoring_save(coordinator,root)==HENKA_SUCCESS);
    assert(henka_scene_document_create(&disk)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    henka_scene_document_object actual;
    assert(henka_scene_document_get_object(disk,wall_id,&actual)==HENKA_SUCCESS);
    assert(strcmp(actual.source.path,current.source.path)==0);
    assert(henka_scene_document_get_object(disk,floor_id,&actual)==HENKA_SUCCESS);
    assert(strcmp(actual.source.path,old_floor.source.path)==0);
    henka_authoring_mesh *restored=NULL;
    assert(henka_authoring_mesh_load_file_new(new_wall_path,&restored)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_get_counts(restored).vertices==4);
    henka_authoring_mesh_destroy(restored); restored=NULL;
    assert(henka_authoring_mesh_load_file_new(old_wall_path,&restored)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_get_counts(restored).vertices==8);
    henka_authoring_mesh_destroy(restored);
#ifndef HENKA_HEADLESS_COORDINATOR_PROBE
    /* Hosted client lane rematerializes real render assets, then exercises
     * the actual Play clone. This is runtime ownership proof, not a visual
     * quality judgment or a complete game. */
    henka_engine_config config={0};
    config.application_name="Native scene geometry materialization";
    config.window_width=320;config.window_height=240;config.enable_vsync=false;
    /* CTest runs from the canonical build root, with assets staged there.
     * Do not resolve from the test executable's per-config directory. */
    config.asset_base_path=".";
    henka_engine* engine=NULL;
    henka_scene* reopened_scene=NULL;
    sandbox3d_game_authoring* reopened=NULL;
    /* Outer scene, coordinator, disk document, two source meshes and four
     * cleanup paths intentionally remain live across all three engines. */
    const size_t external_baseline=henka_memory_get_allocation_count();
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    test_native_terrain_reload(engine,root,box);
    test_native_source_transaction_sharing(engine,root);
    test_native_play_animation(engine,root);
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,
        &reopened_scene,&reopened)==HENKA_SUCCESS);
    henka_entity reopened_wall=HENKA_INVALID_ENTITY,reopened_floor=HENKA_INVALID_ENTITY;
    henka_mesh *wall_render=NULL,*floor_render=NULL;
    assert(sandbox3d_game_authoring_get_entity_for_document_id(reopened,wall_id,&reopened_wall)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(reopened,floor_id,&reopened_floor)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_mesh(reopened_scene,reopened_wall,&wall_render)==HENKA_SUCCESS && wall_render);
    assert(henka_scene_get_entity_mesh(reopened_scene,reopened_floor,&floor_render)==HENKA_SUCCESS && floor_render);
    assert(sandbox3d_game_authoring_start_play(reopened)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(reopened);
    henka_mesh* play_wall=NULL;
    assert(play && play!=reopened_scene);
    assert(henka_scene_get_entity_mesh(play,reopened_wall,&play_wall)==HENKA_SUCCESS && play_wall==wall_render);
    assert(sandbox3d_game_authoring_stop_play(reopened)==HENKA_SUCCESS);
    /* Use a durable file-backed material definition and an immutable
     * independent applied tile. Reopen with a fresh asset manager. */
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_material material=henka_material_default();
    assert(henka_assets_load_shader(assets,"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&material.shader)==HENKA_SUCCESS);
    assert(henka_assets_save_native_material_file(assets,root,"native.material",&material)==HENKA_SUCCESS);
    henka_material_asset* material_asset=NULL;
    assert(henka_assets_load_native_material_asset(assets,root,"native.material",&material,&material_asset)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_material_asset(reopened_scene,reopened_wall,material_asset)==HENKA_SUCCESS);
    sandbox3d_tile painted={0};
    painted.pixel[0][0]=9U;
    henka_texture* texture=NULL;
    assert(sandbox3d_paint_texture(engine,&painted,NULL,&texture)==HENKA_SUCCESS);
    henka_material effective=material;
    effective.base_color_texture=texture;
    effective.use_texture=true;
    assert(henka_scene_apply_material_asset_override(reopened_scene,reopened_wall,material_asset,effective)==HENKA_SUCCESS);
    sandbox3d_paint editable={0};
    editable.image.pixel[0][0]=7U;
    henka_authoring_modifier_recipe recipe={0};
    henka_settings* metadata=NULL;
    assert(sandbox3d_scene_metadata_encode(&recipe,&editable,&painted,&metadata)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry painted_source={wall_id,plane,metadata,NULL};
    assert(sandbox3d_game_authoring_save_native_geometry(reopened,root,&painted_source,1)==HENKA_SUCCESS);
    henka_settings_destroy(metadata);
    henka_scene_document_object painted_doc;
    assert(sandbox3d_game_authoring_get_object_for_entity(reopened,reopened_wall,&wall_id,&painted_doc)==HENKA_SUCCESS);
    char *painted_mesh_path=NULL,*painted_metadata_path=NULL;
    assert(henka_path_resolve_confined(root,painted_doc.source.path,&painted_mesh_path)==HENKA_SUCCESS);
    assert(henka_path_resolve_confined(root,painted_doc.source.native_metadata_path,&painted_metadata_path)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(reopened);
    henka_scene_destroy(reopened_scene);
    henka_engine_destroy(engine);
    test_engine_external_allocations(external_baseline+2U,"first engine + painted source paths");
    engine=NULL;reopened=NULL;reopened_scene=NULL;material_asset=NULL;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assets=henka_engine_get_asset_manager(engine);
    const henka_material_asset* absent_material=NULL;
    assert(henka_assets_get_material_asset_for_path(assets,"native.material",&absent_material)!=HENKA_SUCCESS);
    henka_asset_metadata absent={0};
    assert(henka_assets_get_texture_metadata_for_path(assets,painted_doc.renderer.base_color_texture_path,&absent)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&reopened_scene,&reopened)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(reopened,wall_id,&reopened_wall)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_material(reopened_scene,reopened_wall,&effective)==HENKA_SUCCESS && effective.base_color_texture);
    const void* restored_tile=NULL;size_t tile_bytes=0;
    assert(henka_assets_get_runtime_texture_recipe(assets,effective.base_color_texture,&restored_tile,&tile_bytes)==HENKA_SUCCESS);
    assert(tile_bytes==sizeof(painted) && memcmp(restored_tile,&painted,sizeof(painted))==0);
    assert(sandbox3d_game_authoring_start_play(reopened)==HENKA_SUCCESS);
    play=sandbox3d_game_authoring_get_play_scene(reopened);
    assert(henka_scene_get_entity_material(play,reopened_wall,&material)==HENKA_SUCCESS);
    assert(material.base_color_texture==effective.base_color_texture);
    assert(sandbox3d_game_authoring_stop_play(reopened)==HENKA_SUCCESS);
    /* Runtime definitions are separate from instance overrides. Save exact
     * base schema + applied paint and reopen with no cached definition. */
    const henka_material_asset* previous_definition=NULL;
    assert(henka_scene_get_entity_material_asset(reopened_scene,reopened_wall,&previous_definition)==HENKA_SUCCESS && previous_definition);
    assert(!sandbox3d_native_editable_material_asset(assets,reopened_scene,reopened_wall));
    henka_material runtime_base={0};
    assert(henka_assets_get_material_asset_material(previous_definition,&runtime_base)==HENKA_SUCCESS);
    runtime_base.roughness=0.25f;
    char temporary_name[]="Material";
    runtime_base.name=temporary_name;
    const char runtime_identity[]="runtime/native-authoring/fixture/material";
    henka_material_asset* runtime_asset=NULL;
    assert(henka_assets_adopt_runtime_material(assets,runtime_identity,&runtime_base,&runtime_asset)==HENKA_SUCCESS);
    temporary_name[0]='X';
    assert(henka_assets_get_material_asset_material(runtime_asset,&runtime_base)==HENKA_SUCCESS && !strcmp(runtime_base.name,"Material"));
    henka_material runtime_override=runtime_base;
    runtime_override.roughness=0.75f;
    runtime_override.base_color_texture=effective.base_color_texture;
    runtime_override.use_texture=true;
    assert(henka_scene_apply_material_asset_override(reopened_scene,reopened_wall,runtime_asset,runtime_override)==HENKA_SUCCESS);
    bool applied_runtime=false;
    sandbox3d_tile applied_runtime_tile={0};
    henka_settings* definition_settings=NULL;
    char identity[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    assert(sandbox3d_capture_scene_material(engine,reopened_scene,reopened_wall,&applied_runtime,&applied_runtime_tile,
        &definition_settings,identity,sizeof(identity))==HENKA_SUCCESS);
    assert(applied_runtime && definition_settings && !strcmp(identity,runtime_identity));
    henka_material decoded_base={0};
    assert(henka_assets_decode_native_material_settings(assets,definition_settings,&runtime_base,&decoded_base)==HENKA_SUCCESS);
    assert(decoded_base.roughness==0.25f && !decoded_base.base_color_texture);
    assert(henka_settings_set_string(definition_settings,"unknown.key","loss")==HENKA_SUCCESS);
    assert(henka_assets_decode_native_material_settings(assets,definition_settings,&runtime_base,&decoded_base)!=HENKA_SUCCESS);
    assert(decoded_base.roughness==0.25f);
    assert(henka_settings_remove(definition_settings,"unknown.key")==HENKA_SUCCESS);
    /* Exercise the exact real manager-owned material encoding, not a
     * fabricated version-only sidecar. Static source colliders accept its
     * material-only form but reject canonical paint and modifier variants. */
    {
        henka_settings* material_only=NULL;
        sandbox3d_native_scene_metadata decoded={0};
        sandbox3d_paint no_layers={0};
        assert(sandbox3d_scene_metadata_encode_full(&recipe,&no_layers,NULL,definition_settings,identity,&material_only)==HENKA_SUCCESS);
        assert(sandbox3d_scene_metadata_decode_mesh(material_only,plane,&decoded)==HENKA_SUCCESS);
        assert(sandbox3d_scene_metadata_validate_static_triangle(material_only,&decoded)==HENKA_SUCCESS);
        sandbox3d_scene_metadata_destroy(&decoded);
        /* A separate canonical project exercises actual client material
         * rematerialization, the saved inspector hint, and isolated Play. */
        char collider_root[256];
        assert(snprintf(collider_root,sizeof(collider_root),"%s/material-collider",root)>0 &&
            CREATE_DIRECTORY(collider_root)==0);
        henka_scene_document *collider_doc=NULL,*saved_collider=NULL;
        henka_settings* collider_manifest=NULL;
        henka_scene_document_object collider=henka_scene_document_object_default();
        collider.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
        memcpy(collider.source.path,"surface.hams",sizeof("surface.hams"));
        memcpy(collider.renderer.material_path,identity,strlen(identity)+1U);
        collider.physics.enabled=true;
        collider.physics.shape=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
        henka_scene_document_id collider_id=0;
        assert(henka_scene_document_create(&collider_doc)==HENKA_SUCCESS);
        assert(henka_scene_document_add_object(collider_doc,&collider,&collider_id)==HENKA_SUCCESS);
        assert(henka_settings_create(&collider_manifest)==HENKA_SUCCESS);
        assert(henka_settings_set_int(collider_manifest,"schema_version",1)==HENKA_SUCCESS);
        assert(henka_settings_set_string(collider_manifest,"startup_scene","scene.hscene")==HENKA_SUCCESS);
        const sandbox3d_project_native_geometry material_source={collider_id,plane,material_only,NULL};
        assert(sandbox3d_project_save_native_geometry_transaction(collider_doc,collider_manifest,
            collider_root,"scene.hscene","henka.project",false,&material_source,1,&saved_collider)==HENKA_SUCCESS);
        assert(henka_scene_document_get_object(saved_collider,collider_id,&collider)==HENKA_SUCCESS);
        char *collider_hams=NULL,*collider_metadata=NULL,*collider_scene_path=NULL,*collider_manifest_path=NULL;
        assert(henka_path_resolve_confined(collider_root,collider.source.path,&collider_hams)==HENKA_SUCCESS);
        assert(henka_path_resolve_confined(collider_root,collider.source.native_metadata_path,&collider_metadata)==HENKA_SUCCESS);
        assert(henka_path_resolve_confined(collider_root,"scene.hscene",&collider_scene_path)==HENKA_SUCCESS);
        assert(henka_path_resolve_confined(collider_root,"henka.project",&collider_manifest_path)==HENKA_SUCCESS);
        henka_scene* collider_scene=NULL;
        sandbox3d_game_authoring* collider_authoring=NULL;
        assert(sandbox3d_game_authoring_open_scene_with_engine(collider_root,"scene.hscene",engine,
            &collider_scene,&collider_authoring)==HENKA_SUCCESS);
        henka_entity collider_entity=HENKA_INVALID_ENTITY;
        assert(sandbox3d_game_authoring_get_entity_for_document_id(collider_authoring,collider_id,&collider_entity)==HENKA_SUCCESS);
        henka_material surfaced={0};
        assert(henka_scene_get_entity_material(collider_scene,collider_entity,&surfaced)==HENKA_SUCCESS);
        assert(surfaced.roughness==decoded_base.roughness && surfaced.base_color_texture==NULL);
        sandbox3d_authoring_object* collider_owner=NULL;
        assert(sandbox3d_authoring_object_restore_scene_geometry(engine,collider_scene,collider_entity,
            collider_root,&collider,8U,&collider_owner)==HENKA_SUCCESS);
        assert(sandbox3d_authoring_object_saved_material_triangle_candidate(collider_owner,&collider));
        henka_scene_document_object different=collider;
        memcpy(different.source.native_metadata_path,"other.native-settings",sizeof("other.native-settings"));
        assert(!sandbox3d_authoring_object_saved_material_triangle_candidate(collider_owner,&different));
        sandbox3d_authoring_object_destroy(collider_owner);
        assert(sandbox3d_game_authoring_start_play(collider_authoring)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_tick_play(collider_authoring)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_stop_play(collider_authoring)==HENKA_SUCCESS);
        /* Even a repeated identical key is not the canonical file form.
         * Recheck on Play rather than trusting the former successful load. */
        FILE* repeated=NULL;
#if defined(_WIN32)
        assert(fopen_s(&repeated,collider_metadata,"ab")==0);
#else
        repeated=fopen(collider_metadata,"ab");
#endif
        assert(repeated!=NULL);
        assert(fputs("\nnative_scene.version=3\n",repeated)>=0 && fclose(repeated)==0);
        assert(sandbox3d_game_authoring_start_play(collider_authoring)!=HENKA_SUCCESS);
        assert(!sandbox3d_game_authoring_is_play_locked(collider_authoring));
        sandbox3d_game_authoring_destroy(collider_authoring);henka_scene_destroy(collider_scene);
        henka_scene_document_destroy(saved_collider);henka_scene_document_destroy(collider_doc);
        henka_settings_destroy(collider_manifest);
        assert(remove(collider_hams)==0 && remove(collider_metadata)==0 &&
            remove(collider_scene_path)==0 && remove(collider_manifest_path)==0);
        henka_free(collider_hams);henka_free(collider_metadata);henka_free(collider_scene_path);henka_free(collider_manifest_path);
        assert(REMOVE_DIRECTORY(collider_root)==0);
        assert(henka_settings_set_string(material_only,"unexpected.field","reject")==HENKA_SUCCESS);
        assert(sandbox3d_scene_metadata_decode_mesh(material_only,plane,&decoded)!=HENKA_SUCCESS);
        henka_settings_destroy(material_only);material_only=NULL;
        assert(sandbox3d_scene_metadata_encode_full(&recipe,&editable,&applied_runtime_tile,definition_settings,identity,&material_only)==HENKA_SUCCESS);
        assert(sandbox3d_scene_metadata_decode_mesh(material_only,plane,&decoded)==HENKA_SUCCESS);
        assert(sandbox3d_scene_metadata_validate_static_triangle(material_only,&decoded)==HENKA_ERROR_ASSET_SOURCE);
        sandbox3d_scene_metadata_destroy(&decoded);henka_settings_destroy(material_only);material_only=NULL;
        henka_authoring_modifier_recipe modified={0};
        const henka_authoring_modifier mirror={.type=HENKA_AUTHORING_MODIFIER_MIRROR,.axis=HENKA_AUTHORING_MODIFIER_X,.enabled=true};
        assert(henka_authoring_modifier_recipe_insert(&modified,0,&mirror)==HENKA_SUCCESS);
        assert(sandbox3d_scene_metadata_encode_full(&modified,&no_layers,NULL,definition_settings,identity,&material_only)==HENKA_SUCCESS);
        assert(sandbox3d_scene_metadata_decode_mesh(material_only,plane,&decoded)==HENKA_SUCCESS);
        assert(sandbox3d_scene_metadata_validate_static_triangle(material_only,&decoded)==HENKA_ERROR_ASSET_SOURCE);
        sandbox3d_scene_metadata_destroy(&decoded);henka_settings_destroy(material_only);
    }
    metadata=NULL;
    assert(sandbox3d_scene_metadata_encode_full(&recipe,&editable,&applied_runtime_tile,definition_settings,identity,&metadata)==HENKA_SUCCESS);
    henka_settings_destroy(definition_settings);
    const sandbox3d_project_native_geometry runtime_source={wall_id,plane,metadata,NULL};
    assert(sandbox3d_game_authoring_save_native_geometry(reopened,root,&runtime_source,1)==HENKA_SUCCESS);
    henka_settings_destroy(metadata);
    henka_scene_document_object runtime_doc;
    assert(sandbox3d_game_authoring_get_object_for_entity(reopened,reopened_wall,&wall_id,&runtime_doc)==HENKA_SUCCESS);
    char *runtime_mesh_path=NULL,*runtime_metadata_path=NULL;
    assert(henka_path_resolve_confined(root,runtime_doc.source.path,&runtime_mesh_path)==HENKA_SUCCESS);
    assert(henka_path_resolve_confined(root,runtime_doc.source.native_metadata_path,&runtime_metadata_path)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(reopened);
    henka_scene_destroy(reopened_scene);
    henka_engine_destroy(engine);
    test_engine_external_allocations(external_baseline+4U,"second engine + painted/runtime paths");
    engine=NULL;reopened=NULL;reopened_scene=NULL;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assets=henka_engine_get_asset_manager(engine);
    absent_material=NULL;
    assert(henka_assets_get_material_asset_for_path(assets,runtime_identity,&absent_material)!=HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&reopened_scene,&reopened)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_get_entity_for_document_id(reopened,wall_id,&reopened_wall)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_material_asset(reopened_scene,reopened_wall,&previous_definition)==HENKA_SUCCESS && previous_definition);
    assert(sandbox3d_native_editable_material_asset(assets,reopened_scene,reopened_wall)==previous_definition);
    assert(henka_assets_get_material_asset_material(previous_definition,&runtime_base)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_material(reopened_scene,reopened_wall,&runtime_override)==HENKA_SUCCESS);
    assert(runtime_base.roughness==0.25f && !runtime_base.base_color_texture &&
        runtime_override.roughness==0.75f && runtime_override.base_color_texture);
    assert(henka_assets_get_runtime_texture_recipe(assets,runtime_override.base_color_texture,&restored_tile,&tile_bytes)==HENKA_SUCCESS);
    assert(tile_bytes==sizeof(painted) && !memcmp(restored_tile,&painted,sizeof(painted)));
    henka_material_instance reopened_instance;
    assert(henka_assets_capture_material_instance(reopened_scene,reopened_wall,&reopened_instance)==HENKA_SUCCESS);
    assert(reopened_instance.material.roughness==0.75f && reopened_instance.material.base_color_texture==runtime_override.base_color_texture);
    assert(henka_assets_material_instance_set_float(&reopened_instance,HENKA_MATERIAL_INSTANCE_METALLIC,0.5f)==HENKA_SUCCESS);
    assert(reopened_instance.material.roughness==0.75f && reopened_instance.material.base_color_texture==runtime_override.base_color_texture);
    assert(henka_assets_material_instance_reset_override(&reopened_instance,HENKA_MATERIAL_INSTANCE_ROUGHNESS)==HENKA_SUCCESS);
    assert(reopened_instance.material.roughness==0.25f && reopened_instance.material.base_color_texture==runtime_override.base_color_texture);
    /* A conflicting checkpoint may not replace a cached definition. */
    sandbox3d_native_scene_metadata conflict={0};
    henka_settings* runtime_settings=NULL;
    assert(sandbox3d_scene_metadata_load(root,&runtime_doc,&runtime_settings,&conflict)==HENKA_SUCCESS);
    assert(henka_settings_set_string(conflict.definition,"part.0.material.roughness","0.5")==HENKA_SUCCESS);
    assert(sandbox3d_restore_scene_material_definition(assets,root,&conflict,&runtime_base)!=HENKA_SUCCESS);
    assert(henka_assets_get_material_asset_material(previous_definition,&runtime_base)==HENKA_SUCCESS && runtime_base.roughness==0.25f);
    sandbox3d_scene_metadata_destroy(&conflict);henka_settings_destroy(runtime_settings);
    /* Entity identifiers can repeat across scenes. Content-derived definition
     * indexes reuse only exact base settings, independent of entity ID. */
    henka_material_asset *content_a=NULL,*content_b=NULL,*content_c=NULL;
    assert(sandbox3d_adopt_scene_editable_material(assets,&runtime_base,reopened_wall,&content_a)==HENKA_SUCCESS);
    assert(sandbox3d_adopt_scene_editable_material(assets,&runtime_base,reopened_floor,&content_b)==HENKA_SUCCESS && content_a==content_b);
    runtime_base.roughness=0.5f;
    assert(sandbox3d_adopt_scene_editable_material(assets,&runtime_base,reopened_wall,&content_c)==HENKA_SUCCESS && content_c!=content_a);
    assert(remove(runtime_mesh_path)==0 && remove(runtime_metadata_path)==0);
    henka_free(runtime_mesh_path);henka_free(runtime_metadata_path);
    assert(remove(painted_mesh_path)==0 && remove(painted_metadata_path)==0);
    henka_free(painted_mesh_path);henka_free(painted_metadata_path);
    char material_path[256];assert(snprintf(material_path,sizeof(material_path),"%s/native.material",root)>0);
    assert(remove(material_path)==0);
    sandbox3d_game_authoring_destroy(reopened);
    henka_scene_destroy(reopened_scene);
    henka_engine_destroy(engine);
    test_engine_external_allocations(external_baseline,"third engine, added paths released");
#endif
    assert(remove(old_wall_path)==0 && remove(old_floor_path)==0 && remove(new_wall_path)==0 && remove(new_metadata_path)==0);
    henka_free(new_metadata_path);
    henka_free(old_wall_path);henka_free(old_floor_path);henka_free(new_wall_path);
    char path[256];
    assert(snprintf(path,sizeof(path),"%s/scene.hscene",root)>0);assert(remove(path)==0);
    assert(snprintf(path,sizeof(path),"%s/henka.project",root)>0);assert(remove(path)==0);
    assert(REMOVE_DIRECTORY(root)==0);
    henka_scene_document_destroy(disk);
    sandbox3d_game_authoring_destroy(coordinator);
    henka_scene_destroy(scene);
    henka_authoring_mesh_destroy(box);henka_authoring_mesh_destroy(plane);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("Game Authoring native geometry save and rollback PASS");
    return 0;
}
