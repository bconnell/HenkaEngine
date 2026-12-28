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

int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    bool ok=false,handled=true,allowed=true,present=false;
    sandbox3d_route_travel declaration={0},legacy={0},bad={0};
    henka_camera_path *path=NULL,*preserved=NULL,*many=NULL,*entry_path=NULL;
    henka_script_state_store* store=NULL;
    henka_settings* settings=NULL;
    henka_scene* scene=NULL;
    henka_camera_path_player* player=NULL;
    const henka_script_state_identity requester={10,20},project={100,200};
    const henka_script_project_state_grant grants[]={
        {{10,20},{100,200},3,7,HENKA_SCRIPT_STATE_VALUE_BOOL,true},
        {{10,20},{100,200},4,8,HENKA_SCRIPT_STATE_VALUE_I32,false}};
    const char* key0="0,0,1.25,4,-1.5707963267948966,0,0,linear";
    const char* key1="2,2,1.25,4,-1.5707963267948966,0,0,ease";
    const char* key2="4,2,1.25,0,-1.5707963267948966,0,0,linear";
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
    ok=true;
cleanup:
    henka_memory_test_disable_failures();
    if(player){(void)henka_camera_path_player_abandon(player);(void)henka_camera_path_player_destroy(player);}
    henka_scene_destroy(scene);
    henka_camera_path_destroy(path);
    henka_camera_path_destroy(many);
    henka_camera_path_destroy(entry_path);
    sandbox3d_route_travel_dispose(&declaration);
    sandbox3d_route_travel_dispose(&legacy);
    sandbox3d_route_travel_dispose(&bad);
    henka_settings_destroy(settings);
    henka_script_state_store_destroy(store);
    if(henka_memory_get_allocation_count()!=baseline)ok=false;
    if(ok)puts("route travel contract PASS");
    return ok?0:1;
}
