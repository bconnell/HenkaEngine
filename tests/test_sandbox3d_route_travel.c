#include "../examples/sandbox3d/project_route_travel.h"
#include "../engine/src/core/memory_internal.h"
#include <henka/memory.h>
#include <henka/persistence.h>
#include <math.h>
#include <stdio.h>

#define VERIFY(v) do {if (!(v)) {fprintf(stderr,"route travel contract line %d: %s\n",__LINE__,#v);goto cleanup;}} while(0)

static henka_script_state_value boolean(bool value)
{
    return (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=value}};
}

static henka_script_state_value integer(int32_t value)
{
    return (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=value}};
}

static henka_result field(sandbox3d_route_travel* d,const char* key,const char* value)
{
    bool handled=false;
    const henka_result result=sandbox3d_route_travel_field(d,key,value,&handled);
    return handled?result:HENKA_ERROR_UNKNOWN;
}

static henka_result compile_pair(const char* first,const char* second,henka_camera_path** out)
{
    sandbox3d_route_travel d={0};
    henka_result r=field(&d,"travel.key.0",first);
    if (r==HENKA_SUCCESS) r=field(&d,"travel.key.1",second);
    if (r==HENKA_SUCCESS) r=sandbox3d_route_travel_compile(&d,out);
    sandbox3d_route_travel_dispose(&d);
    return r;
}


static bool light_equal(henka_scene_light_desc a,henka_scene_light_desc b)
{
    return a.type==b.type && a.enabled==b.enabled && a.position.x==b.position.x &&
        a.position.y==b.position.y && a.position.z==b.position.z && a.direction.x==b.direction.x &&
        a.direction.y==b.direction.y && a.direction.z==b.direction.z && a.color.x==b.color.x &&
        a.color.y==b.color.y && a.color.z==b.color.z && a.intensity==b.intensity && a.range==b.range &&
        a.inner_cone_cosine==b.inner_cone_cosine && a.outer_cone_cosine==b.outer_cone_cosine &&
        a.upper_cutoff.enabled==b.upper_cutoff.enabled&&
        a.upper_cutoff.up.x==b.upper_cutoff.up.x&&a.upper_cutoff.up.y==b.upper_cutoff.up.y&&
        a.upper_cutoff.up.z==b.upper_cutoff.up.z&&
        a.upper_cutoff.fade_start_radians==b.upper_cutoff.fade_start_radians&&
        a.upper_cutoff.fade_end_radians==b.upper_cutoff.fade_end_radians;
}
int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    bool ok=false,handled=true,allowed=true,present=false;
    sandbox3d_route_travel declaration={0},legacy={0},bad={0},rig_desc={0};
    sandbox3d_route_visual_rig* rig=NULL;
    henka_camera_path *path=NULL,*preserved=NULL,*many=NULL,*entry_path=NULL;
    henka_script_state_store* store=NULL;
    henka_settings* settings=NULL;
    henka_scene* scene=NULL,*light_clone=NULL;
    henka_camera_path_player* player=NULL;
    const henka_script_state_identity requester={10,20},project={100,200};
    const henka_script_project_state_grant grants[]={
        {{10,20},{100,200},3,7,HENKA_SCRIPT_STATE_VALUE_BOOL,true},
        {{10,20},{100,200},4,8,HENKA_SCRIPT_STATE_VALUE_I32,false}};
    const char* key0="0,0,1.25,4,-1.5707963267948966,0,0,linear";
    const char* key1="2,2,1.25,4,-1.5707963267948966,0,0,ease";
    const char* key2="4,2,1.25,0,-1.5707963267948966,0,0,linear";
    double tuple[3]={4,5,6};
    VERIFY(sandbox3d_route_parse_decimal_list("1.25,-2.5,3.125e1",tuple,3)==HENKA_SUCCESS &&
        tuple[0]==1.25&&tuple[1]==-2.5&&tuple[2]==31.25);
    const char* invalid_tuples[]={"1,2","1,2,3,4","1, 2,3","1,nan,3","1,0x1p2,3","1,2,1e-999","1,2,3x"};
    for(size_t i=0;i<sizeof(invalid_tuples)/sizeof(invalid_tuples[0]);++i)
        VERIFY(sandbox3d_route_parse_decimal_list(invalid_tuples[i],tuple,3)!=HENKA_SUCCESS&&
            tuple[0]==1.25&&tuple[1]==-2.5&&tuple[2]==31.25);
    VERIFY(sandbox3d_route_travel_field(&legacy,"condition_bool","true",&handled)==HENKA_SUCCESS&&!handled);
    VERIFY(sandbox3d_route_travel_validate_condition(&legacy,false,NULL,0,requester,3,HENKA_SCRIPT_STATE_VALUE_BOOL)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile(&legacy,&path)==HENKA_SUCCESS&&path==NULL);
    VERIFY(field(&legacy,"condition_scope","scene")==HENKA_SUCCESS&&!legacy.project_condition);
    VERIFY(field(&legacy,"condition_scope","project")==HENKA_ERROR_INVALID_ARGUMENT&&!legacy.project_condition);
    VERIFY(field(&declaration,"Condition_Scope","project")==HENKA_ERROR_INVALID_ARGUMENT&&!declaration.scope_declared);
    VERIFY(field(&declaration,"condition_scope.extra","project")==HENKA_ERROR_INVALID_ARGUMENT&&!declaration.scope_declared);
    VERIFY(field(&declaration,"condition_scope","Project")==HENKA_ERROR_INVALID_ARGUMENT&&!declaration.scope_declared);
    VERIFY(field(&declaration,"condition_scope","project")==HENKA_SUCCESS&&declaration.project_condition);
    VERIFY(sandbox3d_route_travel_validate_condition(&declaration,false,grants,2,requester,3,HENKA_SCRIPT_STATE_VALUE_BOOL)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(sandbox3d_route_travel_validate_condition(&declaration,true,grants,2,requester,5,HENKA_SCRIPT_STATE_VALUE_BOOL)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(sandbox3d_route_travel_validate_condition(&declaration,true,grants,2,project,7,HENKA_SCRIPT_STATE_VALUE_BOOL)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(sandbox3d_route_travel_validate_condition(&declaration,true,grants,2,requester,3,HENKA_SCRIPT_STATE_VALUE_I32)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(sandbox3d_route_travel_validate_condition(&declaration,true,grants,2,requester,3,HENKA_SCRIPT_STATE_VALUE_BOOL)==HENKA_SUCCESS);
    const henka_script_project_state_grant duplicate[]={grants[0],grants[0]};
    VERIFY(sandbox3d_route_travel_validate_condition(&declaration,true,duplicate,2,requester,3,HENKA_SCRIPT_STATE_VALUE_BOOL)!=HENKA_SUCCESS);
    VERIFY(henka_script_state_store_create(&store)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_project_condition(&legacy,true,grants,2,store,requester,3,boolean(true),&allowed)!=HENKA_SUCCESS&&!allowed);
    VERIFY(sandbox3d_route_travel_project_condition(&declaration,true,grants,2,store,requester,3,boolean(false),&allowed)==HENKA_SUCCESS&&!allowed);
    VERIFY(henka_script_state_store_set(store,requester,3,boolean(true))==HENKA_SUCCESS); /* local shadow cannot authorize */
    VERIFY(sandbox3d_route_travel_project_condition(&declaration,true,grants,2,store,requester,3,boolean(true),&allowed)==HENKA_SUCCESS&&!allowed);
    VERIFY(henka_script_state_store_set(store,project,7,boolean(true))==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_project_condition(&declaration,true,grants,2,store,requester,3,boolean(true),&allowed)==HENKA_SUCCESS&&allowed);
    VERIFY(sandbox3d_route_travel_project_condition(&declaration,true,grants,2,store,requester,3,boolean(false),&allowed)==HENKA_SUCCESS&&!allowed);
    VERIFY(henka_script_state_store_set(store,project,8,integer(INT32_MIN))==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_project_condition(&declaration,true,grants,2,store,requester,4,integer(INT32_MIN),&allowed)==HENKA_SUCCESS&&allowed);
    VERIFY(sandbox3d_route_travel_project_condition(&declaration,true,grants,2,store,requester,4,integer(INT32_MAX),&allowed)==HENKA_SUCCESS&&!allowed);
    VERIFY(henka_script_state_store_set(store,project,7,integer(1))==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_project_condition(&declaration,true,grants,2,store,requester,3,boolean(true),&allowed)==HENKA_ERROR_INVALID_STATE&&!allowed);
    VERIFY(henka_script_state_store_set(store,project,7,boolean(true))==HENKA_SUCCESS);

    /* Existing settings authority supplies unique keys, in arbitrary order. */
    VERIFY(henka_settings_create(&settings)==HENKA_SUCCESS);
    VERIFY(henka_settings_set_string(settings,"travel.key.2",key2)==HENKA_SUCCESS);
    VERIFY(henka_settings_set_string(settings,"travel.key.0",key0)==HENKA_SUCCESS);
    VERIFY(henka_settings_set_string(settings,"travel.key.1",key1)==HENKA_SUCCESS);
    for (size_t i=0;i<henka_settings_get_entry_count(settings);++i)
    {
        const char *k=NULL,*v=NULL;
        VERIFY(henka_settings_get_entry_at(settings,i,&k,&v)==HENKA_SUCCESS);
        VERIFY(field(&declaration,k,v)==HENKA_SUCCESS);
    }
    VERIFY(sandbox3d_route_travel_compile(&declaration,&path)==HENKA_SUCCESS&&path);
    preserved=path;
    const char* invalid_fields[]={"Travel.key.0","travel.Key.0","travel","travel.key","travel.key.00","travel.key.-1","travel.key.1.extra","travel.key.184467440737095516160","travel.other"};
    for(size_t i=0;i<sizeof(invalid_fields)/sizeof(invalid_fields[0]);++i)
        VERIFY(field(&declaration,invalid_fields[i],key0)==HENKA_ERROR_INVALID_ARGUMENT);
    const char* invalid_values[]={
        "0,0,0,0,0,0,0,Linear","0,0,0,0,0,0,0,linear,",
        "0,0,0,0,0,0,linear","0,0,0,0,0,0,0,0,linear",
        "0,0,0,0,0,0,0, linear"," 0,0,0,0,0,0,0,linear",
        "0,0,0,0,0,0,nan,linear","0,0,0,0,0,0,inf,linear",
        "0,0x1,0,0,0,0,0,linear","0,1e999,0,0,0,0,0,linear",
        "0,1e-999,0,0,0,0,0,linear","0,1e-100,0,0,0,0,0,linear",
        "0,1e39,0,0,0,0,0,linear","0,.5,0,0,0,0,0,linear",
        "-1,0,0,0,0,0,0,linear","0,1.,0,0,0,0,0,linear",
        "0,1e+,0,0,0,0,0,linear","0,+1,0,0,0,0,0,linear"};
    for(size_t i=0;i<sizeof(invalid_values)/sizeof(invalid_values[0]);++i)
        VERIFY(field(&declaration,"travel.key.3",invalid_values[i])==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(declaration.key_count==3);
    for(size_t i=513;i>0;--i)
    {
        char field_name[48],value[96];
        const int field_n=snprintf(field_name,sizeof(field_name),"travel.key.%zu",i-1);
        const int value_n=snprintf(value,sizeof(value),"%zu,%zu,1,0,0,0,0,linear",i-1,(i-1)%2);
        VERIFY(field_n>0&&(size_t)field_n<sizeof(field_name)&&value_n>0&&(size_t)value_n<sizeof(value));
        VERIFY(field(&bad,field_name,value)==HENKA_SUCCESS);
    }
    VERIFY(bad.key_count==513);
    VERIFY(sandbox3d_route_travel_compile(&bad,&many)==HENKA_SUCCESS);
    henka_camera many_camera=henka_camera_create_perspective(1,1,.1f,100);
    VERIFY(henka_camera_path_sample(many,511.5,&many_camera)==HENKA_SUCCESS&&many_camera.position.x==.5f);
    henka_camera_path_destroy(many);many=NULL;
    sandbox3d_route_travel_dispose(&bad);
    VERIFY(field(&bad,"travel.key.1",key1)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile(&bad,&path)==HENKA_ERROR_INVALID_ARGUMENT&&path==preserved);
    VERIFY(field(&bad,"travel.key.3",key2)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile(&bad,&path)==HENKA_ERROR_INVALID_ARGUMENT&&path==preserved);
    sandbox3d_route_travel_dispose(&bad);
    VERIFY(field(&bad,"travel.key.0",key0)==HENKA_SUCCESS);
    VERIFY(field(&bad,"travel.key.0",key1)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile(&bad,&path)==HENKA_ERROR_INVALID_ARGUMENT&&path==preserved);
    sandbox3d_route_travel_dispose(&bad);
    VERIFY(compile_pair(key0,"0,2,1.25,4,0,0,0,linear",&path)==HENKA_ERROR_INVALID_ARGUMENT&&path==preserved);
    VERIFY(compile_pair("1,0,0,0,0,0,0,linear",key1,&path)==HENKA_ERROR_INVALID_ARGUMENT&&path==preserved);
    VERIFY(compile_pair(key0,"2,0,1.25,4,0,0,0,linear",&path)==HENKA_ERROR_INVALID_ARGUMENT&&path==preserved);
    VERIFY(compile_pair(key0,"2,2,1.25,4,0,3.14,0,linear",&path)==HENKA_ERROR_INVALID_ARGUMENT&&path==preserved);
    const size_t allocations=henka_memory_get_allocation_count();
    for(size_t i=0;i<3;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result r=sandbox3d_route_travel_compile(&declaration,&path);
        henka_memory_test_disable_failures();
        VERIFY(r==HENKA_ERROR_OUT_OF_MEMORY&&path==preserved);
        VERIFY(henka_memory_get_allocation_count()==allocations);
    }
    henka_memory_test_fail_after(0);
    const henka_result field_failure=field(&bad,"travel.key.0",key0);
    henka_memory_test_disable_failures();
    VERIFY(field_failure==HENKA_ERROR_OUT_OF_MEMORY&&bad.key_count==0);
    VERIFY(henka_memory_get_allocation_count()==allocations);

    /* Actual camera path and lease, with a live project value removed during
     * travel. Admission re-evaluation denies arrival; source pose restored. */
    VERIFY(henka_scene_create(&scene)==HENKA_SUCCESS);
    henka_camera initial=henka_camera_create_perspective(1.0f,1.0f,.1f,100);
    VERIFY(henka_scene_set_camera(scene,&initial)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile_entry(&declaration,&initial,&entry_path)==HENKA_ERROR_INVALID_STATE&&entry_path==NULL);
    henka_camera matched=initial;
    VERIFY(henka_camera_path_sample(path,0,&matched)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile_entry(&declaration,&matched,&entry_path)==HENKA_SUCCESS&&entry_path);
    henka_camera_path_destroy(entry_path);entry_path=NULL;
    VERIFY(field(&declaration,"travel.entry_seconds","0")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&declaration,"travel.entry_seconds","-1")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&declaration,"travel.entry_seconds","1,5")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&declaration,"travel.Entry_seconds","1.5")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&declaration,"travel.entry_seconds","1.5")==HENKA_SUCCESS);
    VERIFY(field(&declaration,"travel.entry_seconds","2")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.entry_seconds","1e300")==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile(&bad,&entry_path)==HENKA_ERROR_INVALID_ARGUMENT&&entry_path==NULL);
    VERIFY(field(&bad,"travel.key.0",key0)==HENKA_SUCCESS);
    VERIFY(field(&bad,"travel.key.1",key1)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile(&bad,&entry_path)==HENKA_ERROR_INVALID_ARGUMENT&&entry_path==NULL);
    sandbox3d_route_travel_dispose(&bad);
    VERIFY(sandbox3d_route_travel_compile_entry(&declaration,&initial,&entry_path)==HENKA_SUCCESS);
    henka_camera first=initial;
    VERIFY(henka_camera_path_sample(entry_path,0,&first)==HENKA_SUCCESS&&henka_camera_equal(&first,&initial));
    VERIFY(henka_camera_path_sample(entry_path,.75,&first)==HENKA_SUCCESS&&first.position.z==4.25f);
    VERIFY(henka_camera_path_sample(entry_path,1.5,&first)==HENKA_SUCCESS&&henka_camera_equal(&first,&matched));
    VERIFY(sandbox3d_route_travel_project_condition(&declaration,true,grants,2,store,requester,3,boolean(true),&allowed)==HENKA_SUCCESS&&allowed);
    VERIFY(henka_camera_path_player_begin(entry_path,scene,&player)==HENKA_SUCCESS);
    henka_camera_path_player_state playback_state;double elapsed,duration;
    VERIFY(henka_camera_path_player_get(player,&playback_state,&elapsed,&duration)==HENKA_SUCCESS&&duration==5.5);
    VERIFY(henka_camera_path_player_advance(player,2.5)==HENKA_SUCCESS);
    henka_camera actual;
    VERIFY(henka_scene_get_camera(scene,&actual)==HENKA_SUCCESS&&actual.position.x==1&&actual.position.z==4);
    VERIFY(henka_script_state_store_remove(store,project,7)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_player_advance(player,3)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_camera(scene,&actual)==HENKA_SUCCESS&&actual.position.x==2&&actual.position.z==0);
    VERIFY(sandbox3d_route_travel_project_condition(&declaration,true,grants,2,store,requester,3,boolean(true),&allowed)==HENKA_SUCCESS&&!allowed);
    VERIFY(henka_camera_path_player_cancel(player)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_camera(scene,&actual)==HENKA_SUCCESS&&henka_camera_equal(&actual,&initial));
    VERIFY(henka_camera_path_player_destroy(player)==HENKA_SUCCESS);player=NULL;
    VERIFY(henka_script_state_store_get(store,project,7,&(henka_script_state_value){0},&present)==HENKA_SUCCESS&&!present);

    /* Explicit separately authored heading and calibrated relative seat. */
    /* The canonical authored articulation namespace must admit a finite
       periodic joint and reject aliases, duplicate IDs, invalid axes and
       periods before any runtime entity can be acquired. */
    VERIFY(field(&bad,"travel.rig.articulation.401","0,0.652,-0.759,-0.96,1.4")==HENKA_SUCCESS);
    VERIFY(field(&bad,"travel.rig.articulation.401","0,1,0,-1,2")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.rig.articulation.0402","0,1,0,-1,2")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.rig.articulation.0","0,1,0,-1,2")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.rig.articulation.402","0,0,0,-1,2")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.rig.articulation.402","0,1,0,-1,0")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.rig.articulation.402","0,1,0,-4,2")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.rig.articulation.402","0,1,0,NaN,2")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.rig.speed_indicator.402","0,0,1,-4.71238898,35.7632")==HENKA_SUCCESS);
    VERIFY(field(&bad,"travel.rig.articulation.402","0,1,0,-1,2")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.rig.speed_indicator.401","0,0,1,-1,10")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.rig.speed_indicator.403","0,0,1,-7,10")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&bad,"travel.rig.speed_indicator.403","0,0,1,-1,0")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(sandbox3d_route_travel_compile(&bad,&many)==HENKA_ERROR_INVALID_ARGUMENT && !many);
    sandbox3d_route_travel_dispose(&bad);
    VERIFY(field(&rig_desc,"travel.rig.root","10")==HENKA_SUCCESS);
    VERIFY(field(&rig_desc,"travel.rig.offset","0.25,1,0.5")==HENKA_SUCCESS);
    VERIFY(field(&rig_desc,"travel.rig.heading.1","1.5707963267948966")==HENKA_SUCCESS);
    VERIFY(field(&rig_desc,"travel.rig.heading.0","0")==HENKA_SUCCESS);
    VERIFY(field(&rig_desc,"travel.key.1","2,2,1,3,0.7,0,0,linear")==HENKA_SUCCESS);
    VERIFY(field(&rig_desc,"travel.key.0","0,0.25,1,0.5,-1.2,0,0,linear")==HENKA_SUCCESS);
    VERIFY(field(&rig_desc,"travel.entry_seconds","0.5")==HENKA_SUCCESS);
    VERIFY(field(&rig_desc,"travel.rig.light.5","0.5,1,-0.3,0,0,-1")==HENKA_SUCCESS);
    VERIFY(field(&rig_desc,"travel.rig.light.0","-0.5,1,-0.3,0,0,-1")==HENKA_SUCCESS);
    VERIFY(field(&rig_desc,"travel.rig.light.00","0,1,0,0,0,-1")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&rig_desc,"travel.rig.light.5","0,1,0,0,0,-1")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&rig_desc,"travel.rig.light.6","0,1,0,0,0,0")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&rig_desc,"travel.Rig.root","11")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(field(&rig_desc,"travel.rig.heading.02","0")==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(sandbox3d_route_travel_compile(&rig_desc,&many)==HENKA_SUCCESS && many);
    henka_camera_path_destroy(many);many=NULL;
    VERIFY(field(&bad,"travel.rig.root","10")==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile(&bad,&many)==HENKA_ERROR_INVALID_ARGUMENT && !many);
    sandbox3d_route_travel_dispose(&bad);
    const henka_entity rig_root=henka_scene_create_entity_named(scene,"Rig");
    const henka_entity rig_child=henka_scene_create_entity_named(scene,"Cabin");
    VERIFY(rig_root!=HENKA_INVALID_ENTITY && rig_child!=HENKA_INVALID_ENTITY);
    henka_transform child_pose=henka_transform_identity();child_pose.position=(henka_vec3){1,0,0};
    VERIFY(henka_scene_set_entity_transform(scene,rig_child,child_pose)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_local_bounds(scene,rig_child,(henka_bounds){{-0.5f,-0.5f,-0.5f},{0.5f,0.5f,0.5f}})==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_renderer_enabled(scene,rig_child,true)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_parent(scene,rig_child,rig_root,HENKA_SCENE_PARENT_KEEP_LOCAL)==HENKA_SUCCESS);
    henka_scene_light_desc original_lights[6]={{0}},seen_light={0};
    for(uint32_t i=0U;i<6U;++i)
    {
        henka_scene_light_desc light={HENKA_SCENE_LIGHT_SPOT,{i==0U?-0.5f:i==5U?0.5f:(float)i,1,-0.3f},
            {0,0,-1},{1,0.9f,0.8f},10,8,0.95f,0.8f,true, {0}};
        if(i==0||i==5)light.upper_cutoff=(henka_scene_spot_cutoff){true,{1,0,0},-.01f,.005f};
        uint32_t slot=UINT32_MAX;
        VERIFY(henka_scene_add_light(scene,light,&slot)==HENKA_SUCCESS && slot==i);
        VERIFY(henka_scene_get_light(scene,slot,&original_lights[i])==HENKA_SUCCESS);
    }
    henka_scene_light_pose_update updates[]={
        {0U,original_lights[0],{2,1,2},{0,0,-1},{1,0,0}},
        {5U,original_lights[5],{3,1,2},{-1,0,0},{0,0,-1}}};
    const uint64_t revision=henka_scene_get_render_revision(scene);
    updates[1].expected.intensity=2;
    VERIFY(henka_scene_update_light_poses(scene,updates,2U)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_scene_get_light(scene,0U,&seen_light)==HENKA_SUCCESS && light_equal(seen_light,original_lights[0]) &&
        henka_scene_get_render_revision(scene)==revision);
    updates[1].expected=original_lights[5];
    updates[1].expected.upper_cutoff.fade_end_radians=.01f;
    VERIFY(henka_scene_update_light_poses(scene,updates,2U)==HENKA_ERROR_INVALID_STATE &&
        henka_scene_get_render_revision(scene)==revision);
    updates[1].expected=original_lights[5];updates[1].direction=(henka_vec3){0,0,2};
    VERIFY(henka_scene_update_light_poses(scene,updates,2U)==HENKA_ERROR_INVALID_ARGUMENT &&
        henka_scene_get_render_revision(scene)==revision);
    updates[1].direction=(henka_vec3){-1,0,0};updates[1].index=0U;
    VERIFY(henka_scene_update_light_poses(scene,updates,2U)!=HENKA_SUCCESS && henka_scene_get_render_revision(scene)==revision);
    updates[1].index=5U;
    updates[1].upper_cutoff_up=(henka_vec3){-1,0,0};
    VERIFY(henka_scene_update_light_poses(scene,updates,2U)==HENKA_ERROR_INVALID_ARGUMENT &&
        henka_scene_get_render_revision(scene)==revision);
    updates[1].upper_cutoff_up=(henka_vec3){0,0,-1};
    henka_memory_test_fail_after(0);
    const henka_result batch=henka_scene_update_light_poses(scene,updates,2U);
    henka_memory_test_disable_failures();
    VERIFY(batch==HENKA_SUCCESS && henka_scene_get_render_revision(scene)==revision+1U);
    for(size_t i=0U;i<2U;++i)
    {
        VERIFY(henka_scene_get_light(scene,updates[i].index,&seen_light)==HENKA_SUCCESS &&
            seen_light.position.x==updates[i].position.x && seen_light.direction.x==updates[i].direction.x &&
            seen_light.upper_cutoff.up.x==updates[i].upper_cutoff_up.x &&
            seen_light.upper_cutoff.up.z==updates[i].upper_cutoff_up.z);
        updates[i].expected=seen_light;updates[i].position=original_lights[updates[i].index].position;
        updates[i].direction=original_lights[updates[i].index].direction;
        updates[i].upper_cutoff_up=original_lights[updates[i].index].upper_cutoff.up;
    }
    VERIFY(henka_scene_update_light_poses(scene,updates,2U)==HENKA_SUCCESS);
    for(uint32_t i=0U;i<6U;++i)VERIFY(henka_scene_get_light(scene,i,&seen_light)==HENKA_SUCCESS && light_equal(seen_light,original_lights[i]));
    VERIFY(sandbox3d_route_visual_rig_validate_light_sources(&rig_desc,scene,scene)==HENKA_SUCCESS);
    VERIFY(henka_scene_clone(scene,&light_clone)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_validate_light_sources(&rig_desc,scene,light_clone)==HENKA_SUCCESS);
    seen_light=original_lights[5];seen_light.intensity=2.0f;
    VERIFY(henka_scene_update_light(light_clone,5U,seen_light)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_validate_light_sources(&rig_desc,scene,light_clone)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_scene_get_light(scene,5U,&seen_light)==HENKA_SUCCESS && light_equal(seen_light,original_lights[5]));
    henka_scene_destroy(light_clone);light_clone=NULL;
    henka_camera seat=initial;seat.position=(henka_vec3){0.25f,1,0.5f};seat.yaw_radians=-1.2f;
    const size_t rig_baseline=henka_memory_get_allocation_count();
    bool rig_ready=false;
    for(size_t i=0U;i<64U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result r=sandbox3d_route_visual_rig_begin(&rig_desc,scene,rig_root,&seat,&rig);
        henka_memory_test_disable_failures();
        if(r==HENKA_SUCCESS){VERIFY(rig);rig_ready=true;break;}
        VERIFY(r==HENKA_ERROR_OUT_OF_MEMORY && !rig && henka_memory_get_allocation_count()==rig_baseline);
    }
    VERIFY(rig_ready);
    const henka_vec3 emission_point={1,0,0},emission_axis={0,0,1};
    sandbox3d_route_point_motion planned={0};
    const uint64_t pre_sample_revision=henka_scene_get_render_revision(scene);
    const size_t pre_sample_allocations=henka_memory_get_allocation_count();
    VERIFY(sandbox3d_route_visual_rig_sample_point_motion(rig,emission_point,emission_axis,2.5,&planned)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_render_revision(scene)==pre_sample_revision &&
        henka_memory_get_allocation_count()==pre_sample_allocations);
    VERIFY(planned.root_speed==0 && fabsf(planned.direction.x-1.0f)<0.00001f);
    VERIFY(sandbox3d_route_visual_rig_apply(rig,&seat,0.0)==HENKA_SUCCESS);
    seat.position=(henka_vec3){2,1,3};seat.yaw_radians=0.7f;
    VERIFY(sandbox3d_route_visual_rig_apply(rig,&seat,2.5)==HENKA_SUCCESS);
    henka_transform actual_root={0},actual_child={0};
    VERIFY(henka_scene_get_entity_transform(scene,rig_root,&actual_root)==HENKA_SUCCESS &&
        henka_scene_get_entity_transform(scene,rig_child,&actual_child)==HENKA_SUCCESS);
    VERIFY(fabsf(actual_root.position.x-1.5f)<0.00001f && fabsf(actual_root.position.z-3.25f)<0.00001f &&
        fabsf(actual_child.position.x-1.5f)<0.00001f && fabsf(actual_child.position.z-2.25f)<0.00001f);
    VERIFY(fabsf(planned.position.x-actual_child.position.x)<0.00001f &&
        fabsf(planned.position.y-actual_child.position.y)<0.00001f &&
        fabsf(planned.position.z-actual_child.position.z)<0.00001f);
    VERIFY(henka_scene_get_light(scene,0U,&seen_light)==HENKA_SUCCESS &&
        fabsf(seen_light.position.x-1.2f)<0.00001f && fabsf(seen_light.position.z-3.75f)<0.00001f &&
        fabsf(seen_light.direction.x+1.0f)<0.00001f && seen_light.intensity==original_lights[0].intensity);
    VERIFY(henka_scene_get_light(scene,5U,&seen_light)==HENKA_SUCCESS &&
        fabsf(seen_light.position.x-1.2f)<0.00001f && fabsf(seen_light.position.z-2.75f)<0.00001f &&
        fabsf(seen_light.direction.x+1.0f)<0.00001f &&
        seen_light.upper_cutoff.enabled&&fabsf(seen_light.upper_cutoff.up.z+1.0f)<0.00001f&&
        seen_light.upper_cutoff.fade_start_radians==-.01f);
    VERIFY(sandbox3d_route_visual_rig_restore(rig)==HENKA_SUCCESS);
    for(uint32_t i=0U;i<6U;++i)VERIFY(henka_scene_get_light(scene,i,&seen_light)==HENKA_SUCCESS && light_equal(seen_light,original_lights[i]));
    VERIFY(henka_scene_get_entity_transform(scene,rig_root,&actual_root)==HENKA_SUCCESS &&
        actual_root.position.x==0 && actual_root.position.y==0 && actual_root.position.z==0 &&
        actual_root.rotation.w==1);
    sandbox3d_route_visual_rig_destroy(rig);rig=NULL;
    rig_desc.entry_declared=false;rig_desc.entry_seconds=0.0;
    henka_transform rotated=henka_transform_identity();
    rotated.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},0.001f);
    VERIFY(henka_scene_set_entity_transform(scene,rig_root,rotated)==HENKA_SUCCESS);
    seat.position=henka_quat_rotate_vec3(rotated.rotation,(henka_vec3){0.25f,1,0.5f});
    VERIFY(sandbox3d_route_visual_rig_begin(&rig_desc,scene,rig_root,&seat,&rig)==HENKA_ERROR_INVALID_STATE && !rig);
    VERIFY(henka_scene_set_entity_transform(scene,rig_root,henka_transform_identity())==HENKA_SUCCESS);
    seat.position=(henka_vec3){0.25f,1,0.5f};
    VERIFY(sandbox3d_route_visual_rig_begin(&rig_desc,scene,rig_root,&seat,&rig)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_restore(rig)==HENKA_SUCCESS);
    sandbox3d_route_visual_rig_destroy(rig);rig=NULL;
    rig_desc.entry_declared=true;rig_desc.entry_seconds=0.5;
    seat.position=(henka_vec3){0.25f,1,0.6f};
    VERIFY(sandbox3d_route_visual_rig_begin(&rig_desc,scene,rig_root,&seat,&rig)==HENKA_ERROR_INVALID_STATE && !rig);
    seat.position.z=0.5f;
    VERIFY(sandbox3d_route_visual_rig_begin(&rig_desc,scene,rig_root,&seat,&rig)==HENKA_SUCCESS);
    child_pose.position.x=2.0f;
    VERIFY(henka_scene_set_entity_local_transform(scene,rig_child,child_pose)==HENKA_SUCCESS);
    const sandbox3d_route_point_motion untouched=planned;
    VERIFY(sandbox3d_route_visual_rig_sample_point_motion(rig,emission_point,emission_axis,1.0,&planned)==HENKA_ERROR_INVALID_STATE &&
        planned.position.x==untouched.position.x && planned.position.y==untouched.position.y &&
        planned.position.z==untouched.position.z && planned.root_speed==untouched.root_speed);
    VERIFY(sandbox3d_route_visual_rig_validate(rig)==HENKA_ERROR_INVALID_STATE &&
        sandbox3d_route_visual_rig_restore(rig)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_scene_get_entity_local_transform(scene,rig_child,&actual_child)==HENKA_SUCCESS && actual_child.position.x==2.0f);
    sandbox3d_route_visual_rig_destroy(rig);rig=NULL;
    child_pose.position.x=1.0f;
    VERIFY(henka_scene_set_entity_local_transform(scene,rig_child,child_pose)==HENKA_SUCCESS);
    /* Missing/disabled/wrong type and stale photometry fail closed; no
     * unrelated light or root is mutated during failed admission/restore. */
    VERIFY(field(&rig_desc,"travel.rig.light.9","0,1,0,0,0,-1")==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_begin(&rig_desc,scene,rig_root,&seat,&rig)==HENKA_ERROR_INVALID_STATE && !rig);
    --rig_desc.rig_light_count;
    seen_light=original_lights[5];seen_light.enabled=false;
    VERIFY(henka_scene_update_light(scene,5U,seen_light)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_begin(&rig_desc,scene,rig_root,&seat,&rig)==HENKA_ERROR_INVALID_STATE && !rig);
    seen_light=original_lights[5];seen_light.type=HENKA_SCENE_LIGHT_POINT;
    VERIFY(henka_scene_update_light(scene,5U,seen_light)==HENKA_ERROR_INVALID_ARGUMENT);
    seen_light.upper_cutoff=(henka_scene_spot_cutoff){0};
    VERIFY(henka_scene_update_light(scene,5U,seen_light)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_begin(&rig_desc,scene,rig_root,&seat,&rig)==HENKA_ERROR_INVALID_STATE && !rig);
    VERIFY(henka_scene_update_light(scene,5U,original_lights[5])==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_begin(&rig_desc,scene,rig_root,&seat,&rig)==HENKA_SUCCESS);
    seen_light=original_lights[5];seen_light.intensity=3;
    VERIFY(henka_scene_update_light(scene,5U,seen_light)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_validate(rig)==HENKA_ERROR_INVALID_STATE &&
        sandbox3d_route_visual_rig_restore(rig)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_scene_get_light(scene,5U,&seen_light)==HENKA_SUCCESS && seen_light.intensity==3);
    VERIFY(henka_scene_get_light(scene,0U,&seen_light)==HENKA_SUCCESS && light_equal(seen_light,original_lights[0]));
    sandbox3d_route_visual_rig_destroy(rig);rig=NULL;
    VERIFY(henka_scene_update_light(scene,5U,original_lights[5])==HENKA_SUCCESS);
    VERIFY(field(&rig_desc,"travel.rig.articulation.20","0,0,1,-0.96,1.4")==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_begin(&rig_desc,scene,rig_root,&seat,&rig)!=HENKA_SUCCESS && !rig);
    const henka_entity wrong_joint=rig_root;
    VERIFY(sandbox3d_route_visual_rig_begin_articulated(&rig_desc,scene,rig_root,&wrong_joint,1,&seat,&rig)!=HENKA_SUCCESS && !rig);
    VERIFY(sandbox3d_route_visual_rig_begin_articulated(&rig_desc,scene,rig_root,NULL,0,&seat,&rig)!=HENKA_SUCCESS && !rig);
    VERIFY(sandbox3d_route_visual_rig_begin_articulated(&rig_desc,scene,rig_root,&rig_child,1,&seat,&rig)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile_entry(&rig_desc,&seat,&many)==HENKA_SUCCESS);
    henka_camera sample=seat;
    VERIFY(henka_camera_path_sample(many,0.7,&sample)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0U);
    const henka_result articulation_oom=sandbox3d_route_visual_rig_apply(rig,&sample,0.7);
    henka_memory_test_disable_failures();
    VERIFY(articulation_oom==HENKA_ERROR_OUT_OF_MEMORY);
    VERIFY(sandbox3d_route_visual_rig_validate(rig)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_entity_local_transform(scene,rig_child,&actual_child)==HENKA_SUCCESS &&
        actual_child.rotation.w==1.0f && actual_child.rotation.z==0.0f);
    VERIFY(sandbox3d_route_visual_rig_apply(rig,&sample,0.7)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_entity_local_transform(scene,rig_child,&actual_child)==HENKA_SUCCESS &&
        fabsf(actual_child.rotation.z-sinf(-0.48f))<0.00001f &&
        fabsf(actual_child.rotation.w-cosf(-0.48f))<0.00001f &&
        actual_child.position.x==child_pose.position.x);
    VERIFY(sandbox3d_route_visual_rig_validate(rig)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_light(scene,0U,&seen_light)==HENKA_SUCCESS &&
        seen_light.intensity==original_lights[0].intensity);
    VERIFY(henka_camera_path_sample(many,1.4,&sample)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_apply(rig,&sample,1.4)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_entity_local_transform(scene,rig_child,&actual_child)==HENKA_SUCCESS &&
        actual_child.rotation.w==1.0f && actual_child.rotation.z==0.0f);
    VERIFY(sandbox3d_route_visual_rig_restore(rig)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_entity_local_transform(scene,rig_child,&actual_child)==HENKA_SUCCESS &&
        actual_child.rotation.w==1.0f && actual_child.rotation.z==0.0f &&
        actual_child.position.x==child_pose.position.x);
    for(uint32_t i=0U;i<6U;++i)VERIFY(henka_scene_get_light(scene,i,&seen_light)==HENKA_SUCCESS && light_equal(seen_light,original_lights[i]));
    sandbox3d_route_visual_rig_destroy(rig);rig=NULL;
    VERIFY(sandbox3d_route_visual_rig_begin_articulated(&rig_desc,scene,rig_root,&rig_child,1,&seat,&rig)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_sample(many,0.7,&sample)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_apply(rig,&sample,0.7)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_local_transform(scene,rig_child,child_pose)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_validate(rig)==HENKA_ERROR_INVALID_STATE &&
        sandbox3d_route_visual_rig_restore(rig)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_scene_get_entity_local_transform(scene,rig_child,&actual_child)==HENKA_SUCCESS &&
        actual_child.rotation.w==1.0f && actual_child.rotation.z==0.0f);
    sandbox3d_route_visual_rig_destroy(rig);rig=NULL;
    henka_camera_path_destroy(many);many=NULL;
    /* Existing independent rig lease now drives a needle with actual
       rigid-root path speed including angular seat-offset correction. */
    VERIFY(henka_scene_set_entity_transform(scene,rig_root,henka_transform_identity())==HENKA_SUCCESS);
    /* External mutation above intentionally rejected the old rig; restore
       its exact calibrated source for this independent candidate. */
    for(uint32_t i=0U;i<6U;++i)VERIFY(henka_scene_update_light(scene,i,original_lights[i])==HENKA_SUCCESS);
    rig_desc.rig_articulation_count=0U;
    VERIFY(field(&rig_desc,"travel.rig.speed_indicator.20","0,0,1,-4.71238898,4")==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_begin_articulated(&rig_desc,scene,rig_root,&rig_child,1,&seat,&rig)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_travel_compile_entry(&rig_desc,&seat,&many)==HENKA_SUCCESS);
    VERIFY(henka_camera_path_sample(many,1.5,&sample)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_apply(rig,&sample,1.5)==HENKA_SUCCESS);
    /* Analytic oracle: 0.875,0,1.25 camera velocity and pi/4 actor yaw rate.
       At pi/4 heading, rotated seat x=.75/sqrt2, z=.25/sqrt2. */
    const double vx=.875-0.7853981633974483*.25/sqrt(2.0);
    const double vz=1.25+0.7853981633974483*.75/sqrt(2.0);
    const double expected=-4.71238898*hypot(vx,vz)/4.0;
    VERIFY(henka_scene_get_entity_local_transform(scene,rig_child,&actual_child)==HENKA_SUCCESS &&
        fabs((double)actual_child.rotation.z-sin(expected*.5))<0.00001 &&
        fabs((double)actual_child.rotation.w-cos(expected*.5))<0.00001);
    VERIFY(henka_camera_path_sample(many,2.5,&sample)==HENKA_SUCCESS);
    VERIFY(sandbox3d_route_visual_rig_apply(rig,&sample,2.5)==HENKA_SUCCESS);
    VERIFY(henka_scene_get_entity_local_transform(scene,rig_child,&actual_child)==HENKA_SUCCESS &&
        actual_child.rotation.w==1.0f && actual_child.rotation.z==0.0f);
    VERIFY(sandbox3d_route_visual_rig_restore(rig)==HENKA_SUCCESS);
    sandbox3d_route_visual_rig_destroy(rig);rig=NULL;
    henka_camera_path_destroy(many);many=NULL;
    ok=true;
cleanup:
    henka_memory_test_disable_failures();
    if(player){(void)henka_camera_path_player_abandon(player);(void)henka_camera_path_player_destroy(player);}
    sandbox3d_route_visual_rig_destroy(rig);
    henka_scene_destroy(light_clone);
    henka_scene_destroy(scene);
    henka_camera_path_destroy(path);
    henka_camera_path_destroy(many);
    henka_camera_path_destroy(entry_path);
    sandbox3d_route_travel_dispose(&declaration);
    sandbox3d_route_travel_dispose(&legacy);
    sandbox3d_route_travel_dispose(&rig_desc);
    sandbox3d_route_travel_dispose(&bad);
    henka_settings_destroy(settings);
    henka_script_state_store_destroy(store);
    if(henka_memory_get_allocation_count()!=baseline)ok=false;
    if(ok)puts("route travel contract PASS");
    return ok?0:1;
}
