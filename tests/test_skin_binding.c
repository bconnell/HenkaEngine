#include <henka/authoring_modifiers.h>
#include <henka/skin_binding.h>
#include "../engine/src/mesh/skin_binding_internal.h"
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Skin binding regression line %d: %s\n", \
    __LINE__,#x); return false; } } while (0)

static bool make_skeleton(henka_skeleton* s,size_t count)
{
    for (size_t i=0U;i<count;++i)
    {
        henka_skeleton_bone b={0};
        (void)snprintf(b.name,sizeof(b.name),"bone%zu",i);
        b.parent=HENKA_SKELETON_NO_PARENT;
        b.rest=henka_transform_identity();
        b.rest.position.x=(float)i*2.0f;
        b.length=1.0f;
        uint32_t index;
        CHECK(henka_skeleton_append(s,&b,&index)==HENKA_SUCCESS);
    }
    return true;
}

static bool make_source_with_capacity(
    henka_authoring_mesh** out,henka_authoring_vertex_id ids[3],
    size_t vertex_capacity)
{
    const henka_authoring_mesh_desc d={vertex_capacity,16U,8U,4U};
    CHECK(henka_authoring_mesh_create(&d,out)==HENKA_SUCCESS);
    const henka_vec3 positions[]={{0,0,0},{2,0,0},{1,1,0}};
    for (size_t i=0U;i<3U;++i)
        CHECK(henka_authoring_mesh_add_vertex(*out,positions[i],(henka_vec2){0.25f,0.5f},0U,&ids[i])==HENKA_SUCCESS);
    henka_authoring_face_id face;
    CHECK(henka_authoring_mesh_add_face(*out,ids,3U,0U,true,&face)==HENKA_SUCCESS);
    return true;
}

static bool make_source(henka_authoring_mesh** out,henka_authoring_vertex_id ids[3])
{
    return make_source_with_capacity(out,ids,8U);
}

static bool closef(float a,float b)
{return fabsf(a-b)<0.00001f;}

static bool test_binding_and_pose(void)
{
    henka_skeleton skeleton={0};
    CHECK(make_skeleton(&skeleton,2U));
    henka_authoring_mesh* source=NULL,*posed=NULL;
    henka_authoring_vertex_id ids[3];
    CHECK(make_source(&source,ids));
    henka_skin_binding* binding=NULL;
    CHECK(henka_skin_binding_create(source,&skeleton,2U,&binding)==HENKA_SUCCESS);
    henka_skin_weights w;
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&w)==HENKA_SUCCESS);
    CHECK(w.count==1U && w.influences[0].bone==0U && w.influences[0].weight==1.0f);
    CHECK(henka_skin_binding_get_weights(binding,ids[1],&w)==HENKA_SUCCESS);
    CHECK(w.count==1U && w.influences[0].bone==1U && w.influences[0].weight==1.0f);
    CHECK(henka_skin_binding_get_weights(binding,ids[2],&w)==HENKA_SUCCESS);
    CHECK(w.count==2U && w.influences[0].bone==0U && w.influences[1].bone==1U &&
        w.influences[0].weight==0.5f && w.influences[1].weight==0.5f);
    const henka_skin_weights manual={2U,(const henka_skin_influence[]){{1U,3.0f},{0U,1.0f}}};
    CHECK(henka_skin_binding_set_weights(binding,ids[2],&manual)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weights(binding,ids[2],&w)==HENKA_SUCCESS);
    CHECK(w.influences[0].bone==0U && w.influences[0].weight==0.25f && w.influences[1].weight==0.75f);
    const henka_skin_weights duplicate={2U,(const henka_skin_influence[]){{1U,0.5f},{1U,0.5f}}};
    CHECK(henka_skin_binding_set_weights(binding,ids[2],&duplicate)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_skin_binding_get_weights(binding,ids[2],&w)==HENKA_SUCCESS && w.influences[1].weight==0.75f);
    CHECK(henka_skin_binding_get_weights(binding,HENKA_AUTHORING_INVALID_ID,&w)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_skin_binding_evaluate(binding,NULL,&posed)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_vertex(posed,ids[2])->position.y==1.0f);
    henka_authoring_mesh_destroy(posed);posed=NULL;
    henka_skeleton_pose pose={0};
    CHECK(henka_skeleton_rest_pose(henka_skin_binding_get_skeleton(binding),&pose)==HENKA_SUCCESS);
    pose.local[1].position.y=2.0f;
    CHECK(henka_skin_binding_evaluate(binding,&pose,&posed)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_vertex(posed,ids[0])->position.y==0.0f);
    CHECK(henka_authoring_mesh_get_vertex(posed,ids[1])->position.y==2.0f);
    CHECK(closef(henka_authoring_mesh_get_vertex(posed,ids[2])->position.y,2.5f));
    CHECK(henka_authoring_mesh_get_counts(posed).faces==1U);
    CHECK(henka_authoring_mesh_get_vertex(posed,ids[2])->uv.x==0.25f);
    CHECK(henka_authoring_mesh_get_vertex(source,ids[2])->position.y==1.0f);
    henka_authoring_mesh_destroy(posed);posed=NULL;
    henka_skeleton_palette palette={0};
    CHECK(henka_skin_binding_apply_evaluated_pose(binding,&palette,&posed)==HENKA_ERROR_INVALID_ARGUMENT && !posed);
    CHECK(henka_skeleton_evaluate(henka_skin_binding_get_skeleton(binding),&pose,&palette)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0U);
    const henka_result injected=henka_skin_binding_apply_evaluated_pose(binding,&palette,&posed);
    henka_memory_test_disable_failures();
    CHECK(injected==HENKA_ERROR_OUT_OF_MEMORY && !posed);
    CHECK(henka_skin_binding_apply_evaluated_pose(binding,&palette,&posed)==HENKA_SUCCESS);
    henka_skeleton_palette_destroy(&palette);
    CHECK(closef(henka_authoring_mesh_get_vertex(posed,ids[2])->position.y,2.5f));
    CHECK(henka_authoring_mesh_get_vertex(posed,ids[2])->uv.x==0.25f);
    henka_authoring_mesh_destroy(posed);posed=NULL;
    /* Caller mutation cannot replace the bind source or joint definition. */
    CHECK(henka_authoring_mesh_set_vertex_position(source,ids[2],(henka_vec3){1,99,0})==HENKA_SUCCESS);
    skeleton.bones[1].rest.position.x=7.0f;
    CHECK(henka_skin_binding_evaluate(binding,&pose,&posed)==HENKA_SUCCESS);
    CHECK(closef(henka_authoring_mesh_get_vertex(posed,ids[2])->position.y,2.5f));
    CHECK(henka_skin_binding_get_skeleton(binding)->bones[1].rest.position.x==2.0f);
    henka_authoring_mesh_destroy(posed);posed=NULL;
    pose.count=1U;
    CHECK(henka_skin_binding_evaluate(binding,&pose,&posed)==HENKA_ERROR_INVALID_ARGUMENT && !posed);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(source);
    henka_skeleton_pose_destroy(&pose);
    henka_skeleton_destroy(&skeleton);
    return true;
}

static bool test_paint(void)
{
    henka_skeleton skeleton={0};
    CHECK(make_skeleton(&skeleton,5U));
    henka_authoring_mesh* source=NULL;
    henka_authoring_vertex_id ids[3];
    CHECK(make_source(&source,ids));
    henka_skin_binding* binding=NULL;
    CHECK(henka_skin_binding_create(source,&skeleton,4U,&binding)==HENKA_SUCCESS);
    const henka_skin_weights manual={4U,(const henka_skin_influence[]){{0U,1},{1U,1},{2U,1},{3U,1}}};
    CHECK(henka_skin_binding_set_weights(binding,ids[0],&manual)==HENKA_SUCCESS);
    henka_skin_brush brush={{0,0,0},0.5f,0.5f,1.0f,4U};
    size_t changed=0U;
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_SUCCESS && changed==1U);
    henka_skin_weights w;
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&w)==HENKA_SUCCESS);
    CHECK(w.count==5U && w.influences[0].bone==0U && w.influences[1].bone==1U && w.influences[2].bone==2U && w.influences[3].bone==3U && w.influences[4].bone==4U);
    CHECK(closef(w.influences[4].weight,0.5f) && closef(w.influences[0].weight,1.0f/8.0f));
    CHECK(henka_skin_binding_get_weights(binding,ids[1],&w)==HENKA_SUCCESS &&
        w.count==1U && w.influences[0].bone==1U);
    brush.target=0.0f;brush.strength=1.0f;
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_SUCCESS && changed==1U);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&w)==HENKA_SUCCESS &&
        w.count==4U && closef(w.influences[0].weight,1.0f/4.0f));
    brush.target=1.0f;
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_SUCCESS && changed==1U);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&w)==HENKA_SUCCESS &&
        w.count==1U && w.influences[0].bone==4U && w.influences[0].weight==1.0f);
    brush.target=0.0f;
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_SUCCESS && changed==0U);
    brush.bone=5U;
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_ERROR_INVALID_ARGUMENT && changed==0U);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&w)==HENKA_SUCCESS &&
        w.count==1U && w.influences[0].bone==4U);
    brush.bone=0U;brush.radius=0.0f;
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(source);
    henka_skeleton_destroy(&skeleton);
    return true;
}

static bool test_numeric_range(void)
{
    henka_skeleton skeleton={0};
    CHECK(make_skeleton(&skeleton,1U));
    henka_authoring_mesh* source=NULL,*posed=NULL;
    henka_authoring_vertex_id ids[3];
    CHECK(make_source(&source,ids));
    CHECK(henka_authoring_mesh_set_vertex_position(source,ids[2],(henka_vec3){FLT_MAX,1,0})==HENKA_SUCCESS);
    henka_skin_binding* binding=NULL;
    CHECK(henka_skin_binding_create(source,&skeleton,1U,&binding)==HENKA_SUCCESS);
    henka_skeleton_pose pose={0};
    CHECK(henka_skeleton_rest_pose(&skeleton,&pose)==HENKA_SUCCESS);
    pose.local[0].position.x=FLT_MAX;
    CHECK(henka_skin_binding_evaluate(binding,&pose,&posed)==HENKA_ERROR_NUMERIC_RANGE && !posed);
    CHECK(henka_authoring_mesh_get_vertex(henka_skin_binding_get_rest_mesh(binding),ids[2])->position.x==FLT_MAX);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(source);
    henka_skeleton_pose_destroy(&pose);
    henka_skeleton_destroy(&skeleton);
    return true;
}

static FILE* skin_test_open(const char* path,const char* mode)
{
#ifdef _WIN32
    FILE* file=NULL;
    return fopen_s(&file,path,mode)==0?file:NULL;
#else
    return fopen(path,mode);
#endif
}

static bool test_asset_roundtrip(void)
{
    const char* path="henka_skin_binding_roundtrip.hskn";
    FILE* file=skin_test_open(path,"wbx");
    CHECK(file);
    bool ok=fclose(file)==0;
    henka_skeleton rig={0};
    henka_authoring_mesh* source=NULL,*posed=NULL;
    henka_skin_binding* binding=NULL,*loaded=NULL;
    henka_authoring_vertex_id ids[3]={0},hole=0U,tail=0U;
    if (ok) ok=make_skeleton(&rig,2U) && make_source(&source,ids);
    if (ok) ok=henka_authoring_mesh_add_vertex(source,(henka_vec3){9,0,0},(henka_vec2){0,0},0U,&hole)==HENKA_SUCCESS &&
        henka_authoring_mesh_add_vertex(source,(henka_vec3){4,2,0},(henka_vec2){0,0},0U,&tail)==HENKA_SUCCESS &&
        henka_authoring_mesh_remove_vertex(source,hole)==HENKA_SUCCESS;
    if (ok) ok=henka_skin_binding_create(source,&rig,2U,&binding)==HENKA_SUCCESS;
    const henka_skin_weights custom={2U,(const henka_skin_influence[]){{0U,0.13f},{1U,0.87f}}};
    henka_skin_weights expected={0},actual={0};
    if (ok) ok=henka_skin_binding_set_weights(binding,tail,&custom)==HENKA_SUCCESS &&
        henka_skin_binding_get_weights(binding,tail,&expected)==HENKA_SUCCESS &&
        henka_skin_binding_save_file(binding,path)==HENKA_SUCCESS;
    if (ok) ok=henka_skin_binding_load_file(path,&loaded)==HENKA_SUCCESS;
    if (ok) ok=henka_skin_binding_get_weights(loaded,tail,&actual)==HENKA_SUCCESS &&
        actual.count==expected.count && actual.influences[0].bone==expected.influences[0].bone &&
        actual.influences[1].bone==expected.influences[1].bone && actual.influences[0].weight==expected.influences[0].weight &&
        actual.influences[1].weight==expected.influences[1].weight &&
        henka_authoring_mesh_get_counts(henka_skin_binding_get_rest_mesh(loaded)).faces==1U &&
        henka_authoring_mesh_get_vertex(henka_skin_binding_get_rest_mesh(loaded),hole)==NULL;
    henka_skeleton_pose pose={0};
    if (ok) ok=henka_skeleton_rest_pose(&rig,&pose)==HENKA_SUCCESS;
    if (ok)
    {
        pose.local[1].position.y=2.0f;
        ok=henka_skin_binding_evaluate(loaded,&pose,&posed)==HENKA_SUCCESS &&
            closef(henka_authoring_mesh_get_vertex(posed,tail)->position.y,2.0f+2.0f*expected.influences[1].weight);
    }
    if (ok)
    {
        henka_skin_binding* retained=loaded;
        ok=henka_skin_binding_load_file(path,&loaded)==HENKA_ERROR_INVALID_ARGUMENT && loaded==retained;
    }
    henka_skin_binding_destroy(loaded);loaded=NULL;
    if (ok)
    {
        file=skin_test_open(path,"ab");
        if (!file) ok=false;
        else
        {
            if (fputc(1,file)==EOF) ok=false;
            if (fclose(file)!=0) ok=false;
        }
    }
    if (ok) ok=henka_skin_binding_load_file(path,&loaded)==HENKA_ERROR_ASSET_SOURCE && !loaded;
    if (ok) ok=henka_skin_binding_save_file(binding,path)==HENKA_SUCCESS &&
        henka_skin_binding_load_file(path,&loaded)==HENKA_SUCCESS;
    henka_skin_binding_destroy(loaded);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(posed);
    henka_authoring_mesh_destroy(source);
    henka_skeleton_pose_destroy(&pose);
    henka_skeleton_destroy(&rig);
    if (remove(path)!=0) ok=false;
    CHECK(ok);
    return true;
}

static bool test_weight_history(void)
{
    henka_skeleton rig={0};
    henka_authoring_mesh* mesh=NULL;
    henka_skin_binding* binding=NULL;
    henka_authoring_vertex_id ids[3];
    CHECK(make_skeleton(&rig,2U) && make_source(&mesh,ids));
    CHECK(henka_skin_binding_create(mesh,&rig,2U,&binding)==HENKA_SUCCESS);
    const henka_skin_weights a={1U,(const henka_skin_influence[]){{0U,1.0f}}},b={1U,(const henka_skin_influence[]){{1U,1.0f}}};
    henka_skin_weights w;
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_skin_binding_set_weights(binding,ids[0],&b)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_set_weights(binding,ids[1],&a)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_undo_weights(binding)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_skin_binding_commit_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_can_undo_weights(binding) && !henka_skin_binding_can_redo_weights(binding));
    CHECK(henka_skin_binding_undo_weights(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&w)==HENKA_SUCCESS && w.influences[0].bone==0U);
    CHECK(henka_skin_binding_get_weights(binding,ids[1],&w)==HENKA_SUCCESS && w.influences[0].bone==1U);
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_commit_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_can_redo_weights(binding));
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_set_weights(binding,ids[0],&b)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_cancel_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_can_redo_weights(binding));
    CHECK(henka_skin_binding_redo_weights(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&w)==HENKA_SUCCESS && w.influences[0].bone==1U);
    CHECK(henka_skin_binding_get_weights(binding,ids[1],&w)==HENKA_SUCCESS && w.influences[0].bone==0U);
    CHECK(henka_skin_binding_undo_weights(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_set_weights(binding,ids[2],&b)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_commit_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(!henka_skin_binding_can_redo_weights(binding));
    /* Earlier edits remain available across multiple metadata reallocations. */
    const size_t edits=64U;
    for (size_t i=0U;i<edits;++i)
    {
        CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
        CHECK(henka_skin_binding_set_weights(binding,ids[0],i%2U?&a:&b)==HENKA_SUCCESS);
        CHECK(henka_skin_binding_commit_weight_edit(binding)==HENKA_SUCCESS);
    }
    const henka_skin_weight_history_info info=henka_skin_binding_get_weight_history_info(binding);
    CHECK(info.undo_steps==edits+1U && info.redo_steps==0U);
    CHECK(info.payload_bytes<(edits+1U)*8U*sizeof(void*));
    size_t count=0U;
    while (henka_skin_binding_can_undo_weights(binding))
    {
        CHECK(count<edits+1U);
        CHECK(henka_skin_binding_undo_weights(binding)==HENKA_SUCCESS);
        ++count;
    }
    CHECK(count==edits+1U);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&w)==HENKA_SUCCESS && w.influences[0].bone==0U);
    CHECK(henka_skin_binding_get_weights(binding,ids[2],&w)==HENKA_SUCCESS && w.count==2U);
    CHECK(henka_skin_binding_can_redo_weights(binding));
    for (size_t i=0U;i<edits+1U;++i)
        CHECK(henka_skin_binding_redo_weights(binding)==HENKA_SUCCESS);
    CHECK(!henka_skin_binding_can_redo_weights(binding));
    CHECK(henka_skin_binding_get_weights(binding,ids[2],&w)==HENKA_SUCCESS &&
        w.count==1U && w.influences[0].bone==1U);
    CHECK(henka_skin_binding_undo_weights(binding)==HENKA_SUCCESS);
    /* Force an actual untracked mutation, not just a no-op. */
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&w)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_set_weights(binding,ids[0],w.influences[0].bone==0U?&b:&a)==HENKA_SUCCESS);
    CHECK(!henka_skin_binding_can_undo_weights(binding) && !henka_skin_binding_can_redo_weights(binding));
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(mesh);
    henka_skeleton_destroy(&rig);
    return true;
}

static bool test_weight_history_resource_failure(void)
{
    const size_t before_allocations=henka_memory_get_allocation_count();
    henka_skeleton rig={0};
    henka_authoring_mesh* mesh=NULL;
    henka_skin_binding* binding=NULL;
    henka_authoring_vertex_id ids[3];
    CHECK(make_skeleton(&rig,2U) && make_source(&mesh,ids));
    CHECK(henka_skin_binding_create(mesh,&rig,2U,&binding)==HENKA_SUCCESS);
    const henka_skin_weights b={1U,(const henka_skin_influence[]){{1U,1.0f}}};
    henka_skin_weights actual;
    /* Metadata reservation failure precedes any publication. */
    henka_memory_test_fail_after(0U);
    henka_result r=henka_skin_binding_begin_weight_edit(binding);
    henka_memory_test_disable_failures();
    CHECK(r==HENKA_ERROR_OUT_OF_MEMORY && !henka_skin_binding_weight_edit_active(binding));
    CHECK(henka_skin_binding_get_weight_history_info(binding).metadata_bytes==0U);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS &&
        actual.count==1U && actual.influences[0].bone==0U);
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_clear_weight_history(binding)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_skin_binding_get_weight_history_info(binding).pending_snapshot_bytes==0U);
    /* Candidate row succeeds, but first-touch journal growth fails. */
    henka_memory_test_fail_after(1U);
    r=henka_skin_binding_set_weights(binding,ids[0],&b);
    henka_memory_test_disable_failures();
    CHECK(r==HENKA_ERROR_OUT_OF_MEMORY && henka_skin_binding_weight_edit_active(binding));
    CHECK(henka_skin_binding_get_weight_history_info(binding).pending_snapshot_bytes==0U);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS &&
        actual.count==1U && actual.influences[0].bone==0U);
    CHECK(henka_skin_binding_set_weights(binding,ids[0],&b)==HENKA_SUCCESS);
    const size_t sparse_bytes=henka_skin_binding_get_weight_history_info(binding).pending_snapshot_bytes;
    CHECK(sparse_bytes>0U && sparse_bytes<8U*sizeof(void*));
    /* Commit must not need any additional allocation. */
    henka_memory_test_fail_after(0U);
    r=henka_skin_binding_commit_weight_edit(binding);
    henka_memory_test_disable_failures();
    CHECK(r==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weight_history_info(binding).payload_bytes==sparse_bytes);
    henka_memory_test_fail_after(0U);
    r=henka_skin_binding_undo_weights(binding);
    const henka_result redo=henka_skin_binding_redo_weights(binding);
    henka_memory_test_disable_failures();
    CHECK(r==HENKA_SUCCESS && redo==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS &&
        actual.count==1U && actual.influences[0].bone==1U);
    /* Repeated touches retain the first original and cancellation is allocation-free. */
    const henka_skin_weights a={1U,(const henka_skin_influence[]){{0U,1.0f}}};
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_set_weights(binding,ids[0],&a)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_set_weights(binding,ids[0],&b)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weight_history_info(binding).pending_snapshot_bytes==sparse_bytes);
    henka_memory_test_fail_after(0U);
    r=henka_skin_binding_commit_weight_edit(binding);
    henka_memory_test_disable_failures();
    CHECK(r==HENKA_SUCCESS && henka_skin_binding_get_weight_history_info(binding).undo_steps==1U);
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_set_weights(binding,ids[0],&a)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0U);
    r=henka_skin_binding_cancel_weight_edit(binding);
    henka_memory_test_disable_failures();
    CHECK(r==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS &&
        actual.count==1U && actual.influences[0].bone==1U);
    CHECK(henka_skin_binding_clear_weight_history(binding)==HENKA_SUCCESS);
    const henka_skin_weight_history_info empty=henka_skin_binding_get_weight_history_info(binding);
    CHECK(!empty.undo_steps && !empty.redo_steps && !empty.metadata_bytes && !empty.payload_bytes);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS &&
        actual.count==1U && actual.influences[0].bone==1U);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(mesh);
    henka_skeleton_destroy(&rig);
    CHECK(henka_memory_get_allocation_count()==before_allocations);
    return true;
}

static bool test_expandable_influences(void)
{
    const char* path="henka_skin_expandable_influences.hskn";
    const size_t baseline=henka_memory_get_allocation_count();
    henka_skeleton rig={0};
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_mesh* posed=NULL;
    henka_skin_binding* binding=NULL;
    henka_skin_binding* loaded=NULL;
    henka_authoring_vertex_id ids[3];
    henka_skin_influence values[12];
    henka_skin_weights view;
    henka_skeleton_pose pose={0};
    size_t changed=0U;
    bool passed=false;
    FILE* fixture=skin_test_open(path,"wbx");
    if (!fixture) return false; /* Never remove a pre-existing file. */
    if (fclose(fixture)!=0) goto cleanup;
#define EXPAND_CHECK(condition) do { if (!(condition)) { fprintf(stderr,"Expanded influence regression line %d: %s\n",__LINE__,#condition); goto cleanup; } } while (0)
    EXPAND_CHECK(make_skeleton(&rig,16U) && make_source(&mesh,ids));
    EXPAND_CHECK(henka_skin_binding_create(mesh,&rig,16U,&binding)==HENKA_SUCCESS);
    EXPAND_CHECK(henka_skin_binding_get_weights(binding,ids[2],&view)==HENKA_SUCCESS && view.count==16U);
    for (size_t i=0U;i<12U;++i) values[i]=(henka_skin_influence){(uint32_t)i,1.0f};
    const henka_skin_weights manual={12U,values};
    EXPAND_CHECK(henka_skin_binding_set_weights(binding,ids[0],&manual)==HENKA_SUCCESS);
    EXPAND_CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    henka_skin_brush brush={{0,0,0},0.5f,0.5f,1.0f,12U};
    henka_memory_test_fail_after(1U);
    henka_result r=henka_skin_binding_paint(binding,&brush,&changed);
    henka_memory_test_disable_failures();
    EXPAND_CHECK(r==HENKA_ERROR_OUT_OF_MEMORY && changed==0U);
    EXPAND_CHECK(henka_skin_binding_get_weights(binding,ids[0],&view)==HENKA_SUCCESS && view.count==12U);
    EXPAND_CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_SUCCESS && changed==1U);
    EXPAND_CHECK(henka_skin_binding_get_weights(binding,ids[0],&view)==HENKA_SUCCESS && view.count==13U);
    EXPAND_CHECK(closef(view.influences[12].weight,0.5f));
    for (size_t i=0U;i<12U;++i)
        EXPAND_CHECK(view.influences[i].bone==i && closef(view.influences[i].weight,0.5f/12.0f));
    EXPAND_CHECK(henka_skin_binding_commit_weight_edit(binding)==HENKA_SUCCESS);
    EXPAND_CHECK(henka_skin_binding_undo_weights(binding)==HENKA_SUCCESS);
    EXPAND_CHECK(henka_skin_binding_get_weights(binding,ids[0],&view)==HENKA_SUCCESS && view.count==12U);
    EXPAND_CHECK(henka_skin_binding_redo_weights(binding)==HENKA_SUCCESS);
    EXPAND_CHECK(henka_skin_binding_save_file(binding,path)==HENKA_SUCCESS);
    EXPAND_CHECK(henka_skin_binding_load_file(path,&loaded)==HENKA_SUCCESS);
    EXPAND_CHECK(henka_skin_binding_get_weights(loaded,ids[0],&view)==HENKA_SUCCESS &&
        view.count==13U && closef(view.influences[12].weight,0.5f));
    EXPAND_CHECK(henka_skeleton_rest_pose(&rig,&pose)==HENKA_SUCCESS);
    pose.local[12].position.y=4.0f;
    EXPAND_CHECK(henka_skin_binding_evaluate(loaded,&pose,&posed)==HENKA_SUCCESS);
    EXPAND_CHECK(closef(henka_authoring_mesh_get_vertex(posed,ids[0])->position.y,2.0f));
    passed=true;
cleanup:
    henka_authoring_mesh_destroy(posed);
    henka_skin_binding_destroy(loaded);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(mesh);
    if (remove(path)!=0) passed=false;
    henka_skeleton_pose_destroy(&pose);
    henka_skeleton_destroy(&rig);
    if (henka_memory_get_allocation_count()!=baseline) passed=false;
#undef EXPAND_CHECK
    return passed;
}

static bool test_ordered_paint_insertion(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_skeleton rig={0};
    henka_authoring_mesh* mesh=NULL;
    henka_skin_binding* binding=NULL;
    henka_authoring_vertex_id ids[3];
    CHECK(make_skeleton(&rig,8U) && make_source(&mesh,ids));
    CHECK(henka_skin_binding_create(mesh,&rig,8U,&binding)==HENKA_SUCCESS);
    /* Manual input deliberately unordered; the same canonical contract
     * must still hold for external input and for every brush insertion. */
    const henka_skin_influence initial[]={{5U,1.0f},{1U,1.0f},{3U,1.0f}};
    const henka_skin_weights input={3U,initial};
    CHECK(henka_skin_binding_set_weights(binding,ids[0],&input)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    henka_skin_brush brush={{0,0,0},0.5f,0.5f,1.0f,2U};
    size_t changed=0U;
    henka_skin_weights actual;
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_SUCCESS && changed==1U);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS && actual.count==4U);
    CHECK(actual.influences[0].bone==1U && actual.influences[1].bone==2U &&
        actual.influences[2].bone==3U && actual.influences[3].bone==5U);
    CHECK(closef(actual.influences[1].weight,0.5f));
    brush.bone=0U;
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_SUCCESS && changed==1U);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS &&
        actual.count==5U && actual.influences[0].bone==0U);
    brush.bone=7U;
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_SUCCESS && changed==1U);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS &&
        actual.count==6U && actual.influences[5].bone==7U);
    brush.bone=3U;brush.target=0.0f;brush.strength=1.0f;
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_SUCCESS && changed==1U);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS && actual.count==5U);
    const uint32_t expected[]={0U,1U,2U,5U,7U};
    double total=0.0;
    for (size_t i=0U;i<5U;++i)
    {
        CHECK(actual.influences[i].bone==expected[i] && actual.influences[i].weight>0.0f);
        total+=actual.influences[i].weight;
    }
    CHECK(closef((float)total,1.0f));
    CHECK(henka_skin_binding_cancel_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS && actual.count==3U);
    CHECK(actual.influences[0].bone==1U && actual.influences[1].bone==3U &&
        actual.influences[2].bone==5U);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(mesh);
    henka_skeleton_destroy(&rig);
    CHECK(henka_memory_get_allocation_count()==baseline);
    return true;
}

static bool test_nearest_selection_order(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_skeleton rig={0};
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_vertex_id ids[3];
    henka_skin_binding* binding=NULL;
    henka_skin_weights w;
    CHECK(make_skeleton(&rig,8U) && make_source(&mesh,ids));
    /* Closest candidates arrive late; ties at the selection boundary must
     * prefer the lower bone index, independent of heap layout. */
    const float x[]={10,8,6,4,0,2,0,2};
    for (size_t i=0U;i<8U;++i) rig.bones[i].rest.position.x=x[i];
    CHECK(henka_skin_binding_create(mesh,&rig,3U,&binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&w)==HENKA_SUCCESS);
    CHECK(w.count==2U && w.influences[0].bone==4U && w.influences[1].bone==6U);
    CHECK(w.influences[0].weight==0.5f && w.influences[1].weight==0.5f);
    CHECK(henka_skin_binding_get_weights(binding,ids[2],&w)==HENKA_SUCCESS && w.count==3U);
    for (size_t i=0U;i<3U;++i)
        CHECK(w.influences[i].bone==4U+i && closef(w.influences[i].weight,1.0f/3.0f));
    henka_skin_binding_destroy(binding);binding=NULL;
    CHECK(henka_skin_binding_create(mesh,&rig,5U,&binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weights(binding,ids[2],&w)==HENKA_SUCCESS && w.count==5U);
    CHECK(w.influences[0].bone==3U && closef(w.influences[0].weight,1.0f/37.0f));
    for (size_t i=1U;i<5U;++i)
        CHECK(w.influences[i].bone==3U+i && closef(w.influences[i].weight,9.0f/37.0f));
    henka_skin_binding_destroy(binding);binding=NULL;
    CHECK(henka_skin_binding_create(mesh,&rig,1U,&binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weights(binding,ids[2],&w)==HENKA_SUCCESS);
    CHECK(w.count==1U && w.influences[0].bone==4U && w.influences[0].weight==1.0f);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(mesh);
    henka_skeleton_destroy(&rig);
    CHECK(henka_memory_get_allocation_count()==baseline);
    return true;
}

static bool test_sparse_dab_atomicity(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_skeleton rig={0};
    henka_authoring_mesh* mesh=NULL;
    henka_skin_binding* binding=NULL;
    henka_authoring_vertex_id ids[3];
    henka_skin_weights before[3],actual;
    CHECK(make_skeleton(&rig,3U) && make_source(&mesh,ids));
    CHECK(henka_skin_binding_create(mesh,&rig,3U,&binding)==HENKA_SUCCESS);
    for (size_t i=0U;i<3U;++i)
        CHECK(henka_skin_binding_get_weights(binding,ids[i],&before[i])==HENKA_SUCCESS);
    const size_t block_bytes=henka_skin_binding_get_weight_history_info(binding).influence_block_bytes;
    const size_t allocations=henka_memory_get_allocation_count();
    size_t changed=0U;
    henka_skin_brush brush={{100,0,0},0.5f,1.0f,1.0f,2U};
    /* No affected vertex means no temporary row or transaction allocation. */
    henka_memory_test_fail_after(0U);
    henka_result r=henka_skin_binding_paint(binding,&brush,&changed);
    henka_memory_test_disable_failures();
    CHECK(r==HENKA_SUCCESS && changed==0U);
    brush.center=(henka_vec3){0,0,0};brush.radius=10.0f;
    /* First changed row and its metadata succeed; the second row fails. */
    henka_memory_test_fail_after(2U);
    r=henka_skin_binding_paint(binding,&brush,&changed);
    henka_memory_test_disable_failures();
    CHECK(r==HENKA_ERROR_OUT_OF_MEMORY && changed==0U);
    CHECK(henka_memory_get_allocation_count()==allocations);
    CHECK(henka_skin_binding_get_weight_history_info(binding).influence_block_bytes==block_bytes);
    for (size_t i=0U;i<3U;++i)
    {
        CHECK(henka_skin_binding_get_weights(binding,ids[i],&actual)==HENKA_SUCCESS);
        CHECK(actual.count==before[i].count && actual.influences==before[i].influences);
    }
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    /* Three prepared rows plus candidate metadata succeed; journal growth fails. */
    henka_memory_test_fail_after(4U);
    r=henka_skin_binding_paint(binding,&brush,&changed);
    henka_memory_test_disable_failures();
    CHECK(r==HENKA_ERROR_OUT_OF_MEMORY && changed==0U);
    CHECK(henka_skin_binding_get_weight_history_info(binding).pending_snapshot_bytes==0U);
    for (size_t i=0U;i<3U;++i)
    {
        CHECK(henka_skin_binding_get_weights(binding,ids[i],&actual)==HENKA_SUCCESS);
        CHECK(actual.count==before[i].count && actual.influences==before[i].influences);
    }
    CHECK(henka_skin_binding_paint(binding,&brush,&changed)==HENKA_SUCCESS && changed==3U);
    CHECK(henka_skin_binding_commit_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_undo_weights(binding)==HENKA_SUCCESS);
    for (size_t i=0U;i<3U;++i)
    {
        CHECK(henka_skin_binding_get_weights(binding,ids[i],&actual)==HENKA_SUCCESS);
        CHECK(actual.count==before[i].count && actual.influences==before[i].influences);
    }
    CHECK(henka_skin_binding_redo_weights(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_get_weights(binding,ids[0],&actual)==HENKA_SUCCESS);
    CHECK(actual.count==1U && actual.influences[0].bone==2U && actual.influences[0].weight==1.0f);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(mesh);
    henka_skeleton_destroy(&rig);
    CHECK(henka_memory_get_allocation_count()==baseline);
    return true;
}

static bool test_spatial_brush_equivalence(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_skeleton rig={0};
    henka_authoring_mesh* mesh=NULL;
    henka_skin_binding* indexed=NULL,*fallback=NULL;
    henka_authoring_vertex_id ids[3]={0},hole=0U,edge=0U,inside=0U,off_axis[6]={0};
    const size_t fixture_vertices=3U+3U+sizeof(off_axis)/sizeof(off_axis[0]);
    CHECK(make_skeleton(&rig,3U) &&
        make_source_with_capacity(&mesh,ids,fixture_vertices));
    CHECK(henka_authoring_mesh_add_vertex(mesh,(henka_vec3){0,20,0},(henka_vec2){0,0},0U,&hole)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_add_vertex(mesh,(henka_vec3){0,50,0},(henka_vec2){0,0},0U,&edge)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_add_vertex(mesh,(henka_vec3){0,49,0},(henka_vec2){0,0},0U,&inside)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_remove_vertex(mesh,hole)==HENKA_SUCCESS);
    /* The widest axis is Y, but these same-Y vertices can be excluded
     * by the X slab when multi-axis acceleration is available. */
    for (size_t i=0U;i<6U;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,(henka_vec3){20.0f+(float)i,49,0},
            (henka_vec2){0,0},0U,&off_axis[i])==HENKA_SUCCESS);
    const size_t before=henka_memory_get_allocation_count();
    CHECK(henka_skin_binding_create(mesh,&rig,3U,&indexed)==HENKA_SUCCESS);
    const size_t full=henka_skin_binding_set_spatial_budget(indexed,SIZE_MAX);
    CHECK(full>0U && full%3U==0U);
    const size_t indexed_allocations=henka_memory_get_allocation_count()-before;
    /* For this small fixture, locate the first successful creation under
     * injected allocation pressure. The optional final index allocation
     * is denied, while every authoritative allocation must succeed. */
    const size_t with_index=henka_memory_get_allocation_count();
    for (size_t allowed=0U;allowed<128U && !fallback;++allowed)
    {
        henka_memory_test_fail_after(allowed);
        const henka_result r=henka_skin_binding_create(mesh,&rig,3U,&fallback);
        henka_memory_test_disable_failures();
        if (r!=HENKA_SUCCESS)
        {
            CHECK(!fallback);
            CHECK(henka_memory_get_allocation_count()==with_index);
        }
    }
    CHECK(fallback && henka_memory_get_allocation_count()-with_index+1U==indexed_allocations);
    CHECK(henka_skin_binding_get_spatial_index_bytes(fallback)==0U);
    CHECK(henka_skin_binding_set_spatial_budget(indexed,full/3U)==full/3U);
    henka_memory_test_fail_after(0U);
    const size_t denied=henka_skin_binding_set_spatial_budget(indexed,SIZE_MAX);
    henka_memory_test_disable_failures();
    CHECK(denied==full/3U);
    CHECK(henka_skin_binding_set_spatial_budget(indexed,SIZE_MAX)==full);
    CHECK(henka_skin_binding_set_spatial_budget(indexed,0U)==0U);
    CHECK(henka_skin_binding_set_spatial_budget(indexed,full/3U)==full/3U);
    CHECK(henka_skin_binding_set_spatial_budget(fallback,SIZE_MAX)==full);
    CHECK(henka_skin_binding_set_spatial_budget(fallback,0U)==0U);
    const henka_skin_brush brush={{0,49,0},1.0f,1.0f,1.0f,2U};
    size_t a=0U,b=0U;
    CHECK(henka_skin_binding_paint(indexed,&brush,&a)==HENKA_SUCCESS && a==1U);
    CHECK(henka_skin_binding_paint(fallback,&brush,&b)==HENKA_SUCCESS && b==a);
    const henka_authoring_vertex_id live[]={ids[0],ids[1],ids[2],edge,inside,
        off_axis[0],off_axis[1],off_axis[2],off_axis[3],off_axis[4],off_axis[5]};
    for (size_t i=0U;i<sizeof(live)/sizeof(live[0]);++i)
    {
        henka_skin_weights wa,wb;
        CHECK(henka_skin_binding_get_weights(indexed,live[i],&wa)==HENKA_SUCCESS);
        CHECK(henka_skin_binding_get_weights(fallback,live[i],&wb)==HENKA_SUCCESS);
        CHECK(wa.count==wb.count);
        for (size_t j=0U;j<wa.count;++j)
            CHECK(wa.influences[j].bone==wb.influences[j].bone &&
                wa.influences[j].weight==wb.influences[j].weight);
        if (live[i]==inside)
            CHECK(wa.count==1U && wa.influences[0].bone==2U && wa.influences[0].weight==1.0f);
    }
    /* Rebuild the three-axis cache, and compare another actual mutation
     * with the exact scan after a failed downgrade allocation. */
    CHECK(henka_skin_binding_set_spatial_budget(indexed,SIZE_MAX)==full);
    CHECK(henka_skin_binding_set_spatial_budget(fallback,SIZE_MAX)==full);
    henka_memory_test_fail_after(0U);
    const size_t trimmed=henka_skin_binding_set_spatial_budget(fallback,full/3U);
    henka_memory_test_disable_failures();
    CHECK(trimmed==0U);
    henka_skin_brush next=brush;
    next.bone=0U;
    CHECK(henka_skin_binding_paint(indexed,&next,&a)==HENKA_SUCCESS && a==1U);
    CHECK(henka_skin_binding_paint(fallback,&next,&b)==HENKA_SUCCESS && b==a);
    for (size_t i=0U;i<sizeof(live)/sizeof(live[0]);++i)
    {
        henka_skin_weights wa,wb;
        CHECK(henka_skin_binding_get_weights(indexed,live[i],&wa)==HENKA_SUCCESS);
        CHECK(henka_skin_binding_get_weights(fallback,live[i],&wb)==HENKA_SUCCESS);
        CHECK(wa.count==wb.count);
        for (size_t j=0U;j<wa.count;++j)
            CHECK(wa.influences[j].bone==wb.influences[j].bone &&
                wa.influences[j].weight==wb.influences[j].weight);
    }
    henka_skin_binding_destroy(fallback);
    henka_skin_binding_destroy(indexed);
    henka_authoring_mesh_destroy(mesh);
    henka_skeleton_destroy(&rig);
    CHECK(henka_memory_get_allocation_count()==baseline);
    return true;
}

static bool test_large_rig_binding(void)
{
    const char* path="henka_skin_large_rig.hskn";
    const size_t before=henka_memory_get_allocation_count();
    FILE* file=skin_test_open(path,"wbx");
    if (!file) return false;
    bool ok=fclose(file)==0;
    henka_skeleton rig={0};
    henka_skeleton_pose pose={0};
    henka_authoring_mesh* mesh=NULL,*posed=NULL;
    henka_skin_binding* binding=NULL,*loaded=NULL;
    henka_authoring_vertex_id ids[3];
    if (ok) ok=make_skeleton(&rig,300U) && make_source(&mesh,ids);
    if (ok) ok=henka_skin_binding_create(mesh,&rig,1U,&binding)==HENKA_SUCCESS;
    const henka_skin_influence high={299U,1.0f};
    const henka_skin_weights weights={1U,&high};
    if (ok) ok=henka_skin_binding_set_weights(binding,ids[0],&weights)==HENKA_SUCCESS &&
        henka_skin_binding_save_file(binding,path)==HENKA_SUCCESS;
    if (ok) ok=henka_skin_binding_load_file(path,&loaded)==HENKA_SUCCESS &&
        henka_skin_binding_get_skeleton(loaded)->count==300U;
    henka_skin_weights actual={0};
    if (ok) ok=henka_skin_binding_get_weights(loaded,ids[0],&actual)==HENKA_SUCCESS &&
        actual.count==1U && actual.influences[0].bone==299U;
    if (ok) ok=henka_skeleton_rest_pose(&rig,&pose)==HENKA_SUCCESS;
    if (ok)
    {
        pose.local[299U].position.y+=5.0f;
        ok=henka_skin_binding_evaluate(loaded,&pose,&posed)==HENKA_SUCCESS &&
            closef(henka_authoring_mesh_get_vertex(posed,ids[0])->position.y,5.0f);
    }
    henka_authoring_mesh_destroy(posed);
    henka_skin_binding_destroy(loaded);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(mesh);
    henka_skeleton_pose_destroy(&pose);
    henka_skeleton_destroy(&rig);
    if (remove(path)!=0) ok=false;
    return ok && henka_memory_get_allocation_count()==before;
}

/* A generated midpoint must survive the complete binding path even after
 * the modifier output, the original rig and the editing session are gone. */
static bool test_refined_binding(void)
{
    const size_t initial=henka_memory_get_allocation_count();
    const char* path="henka_refined_binding_test.hskn";
    henka_authoring_mesh *source=NULL,*refined=NULL,*posed=NULL;
    henka_authoring_vertex_id vertices[3];
    CHECK(make_source(&source,vertices));
    const henka_authoring_modifier refine={.type=HENKA_AUTHORING_MODIFIER_REFINE,
        .amount=1.5f,.enabled=true};
    CHECK(henka_authoring_modifier_stack_evaluate(source,&refine,1,&refined,NULL)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(refined);
    CHECK(counts.vertices==4 && counts.edges==5 && counts.faces==2);
    henka_authoring_vertex_id mid=HENKA_AUTHORING_INVALID_ID;
    for (size_t slot=0;slot<henka_authoring_mesh_get_desc(refined).max_vertices;++slot)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(refined,slot,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 p=henka_authoring_mesh_get_vertex(refined,id)->position;
        if (p.x==1.0f && p.y==0.0f) mid=id;
    }
    CHECK(mid!=HENKA_AUTHORING_INVALID_ID);
    henka_skeleton rig={0};
    henka_skin_binding *binding=NULL,*loaded=NULL;
    CHECK(make_skeleton(&rig,2));
    CHECK(henka_skin_binding_create(refined,&rig,2,&binding)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(refined);
    henka_skeleton_destroy(&rig);
    const henka_skin_influence values[]={{0,0.25f},{1,0.75f}};
    const henka_skin_weights weights={2,values};
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_set_weights(binding,mid,&weights)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_commit_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_can_undo_weights(binding));
    CHECK(henka_skin_binding_undo_weights(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_redo_weights(binding)==HENKA_SUCCESS);
    FILE* owned=skin_test_open(path,"wbx");
    CHECK(owned && fclose(owned)==0);
    CHECK(henka_skin_binding_save_file(binding,path)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    const henka_skin_weights pending={1,values};
    CHECK(henka_skin_binding_set_weights(binding,mid,&pending)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_save_file(binding,path)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_skin_binding_cancel_weight_edit(binding)==HENKA_SUCCESS);
    henka_skin_binding_destroy(binding);
    CHECK(henka_skin_binding_load_file(path,&loaded)==HENKA_SUCCESS);
    CHECK(remove(path)==0);
    CHECK(!henka_skin_binding_can_undo_weights(loaded) && !henka_skin_binding_can_redo_weights(loaded));
    henka_skin_weights readback={0};
    CHECK(henka_skin_binding_get_weights(loaded,mid,&readback)==HENKA_SUCCESS);
    CHECK(readback.count==2 && readback.influences[0].weight==0.25f &&
        readback.influences[1].weight==0.75f);
    henka_skeleton_pose pose={0};
    CHECK(henka_skeleton_rest_pose(henka_skin_binding_get_skeleton(loaded),&pose)==HENKA_SUCCESS);
    pose.local[1].position.z=2;
    CHECK(henka_skin_binding_evaluate(loaded,&pose,&posed)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_vertex(henka_skin_binding_get_rest_mesh(loaded),mid)->position.z==0);
    henka_skeleton_pose_destroy(&pose);
    henka_skin_binding_destroy(loaded);
    CHECK(henka_authoring_mesh_validate(posed));
    const henka_authoring_vertex* result=henka_authoring_mesh_get_vertex(posed,mid);
    CHECK(result && closef(result->position.z,1.5f) && result->position.x==1.0f);
    CHECK(result->uv.x==0.25f && result->uv.y==0.5f);
    henka_authoring_mesh_destroy(posed);
    CHECK(henka_memory_get_allocation_count()==initial);
    return true;
}

static bool test_scene_weight_rows(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_skeleton rig={0};
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_vertex_id ids[3];
    henka_skin_binding *binding=NULL,*copy=NULL;
    henka_settings* settings=NULL;
    CHECK(make_skeleton(&rig,64U) && make_source(&mesh,ids));
    CHECK(henka_skin_binding_create(mesh,&rig,64U,&binding)==HENKA_SUCCESS);
    CHECK(henka_settings_create(&settings)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_begin_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_write_weights(binding,settings)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_skin_binding_cancel_weight_edit(binding)==HENKA_SUCCESS);
    CHECK(henka_skin_binding_write_weights(binding,settings)==HENKA_SUCCESS);
    CHECK(henka_settings_has_key(settings,"skin.words.1"));
    const size_t before=henka_memory_get_allocation_count();
    for (size_t i=0;;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=henka_skin_binding_read_weights(settings,mesh,&rig,&copy);
        henka_memory_test_disable_failures();
        if (result==HENKA_SUCCESS)
        {
            printf("Scene weight decode reached first success after %zu allocation failures\n",i);
            break;
        }
        CHECK(result==HENKA_ERROR_OUT_OF_MEMORY && !copy && henka_memory_get_allocation_count()==before);
    }
    for (size_t i=0;i<3U;++i)
    {
        henka_skin_weights a,b;
        CHECK(henka_skin_binding_get_weights(binding,ids[i],&a)==HENKA_SUCCESS);
        CHECK(henka_skin_binding_get_weights(copy,ids[i],&b)==HENKA_SUCCESS && a.count==b.count);
        for (size_t j=0;j<a.count;++j)
            CHECK(a.influences[j].bone==b.influences[j].bone && a.influences[j].weight==b.influences[j].weight);
    }
    henka_skin_binding_destroy(copy);copy=NULL;
    CHECK(henka_settings_set_string(settings,"skin.words.1","fff")==HENKA_SUCCESS);
    CHECK(henka_skin_binding_read_weights(settings,mesh,&rig,&copy)==HENKA_ERROR_ASSET_SOURCE && !copy);
    henka_settings_destroy(settings);
    henka_skin_binding_destroy(binding);
    henka_authoring_mesh_destroy(mesh);
    henka_skeleton_destroy(&rig);
    CHECK(henka_memory_get_allocation_count()==baseline);
    return true;
}

int main(void)
{
    return test_scene_weight_rows() && test_refined_binding() && test_binding_and_pose() && test_paint() && test_numeric_range() && test_asset_roundtrip() && test_weight_history() && test_weight_history_resource_failure() && test_expandable_influences() && test_ordered_paint_insertion() && test_nearest_selection_order() && test_sparse_dab_atomicity() && test_spatial_brush_equivalence() && test_large_rig_binding()?EXIT_SUCCESS:EXIT_FAILURE;
}
