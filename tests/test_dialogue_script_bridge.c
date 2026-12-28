#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <henka/memory.h>
#include <henka/dialogue.h>
#include <henka/scene_behavior_runtime.h>
#include "../engine/src/core/memory_internal.h"
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static const henka_dialogue_choice entry[]={{UINT64_MAX-3U,"Next",UINT64_MAX-2U},{88U,"End",0U}};
static const henka_dialogue_choice answer[]={{79U,"End",0U}};
static const henka_dialogue_node nodes[]={
    {UINT64_MAX-1U,"","Entry",entry,2U},{UINT64_MAX-2U,"","Answer",answer,1U}};
static const henka_dialogue_graph graph={UINT64_MAX,UINT64_MAX-1U,nodes,2U};
static void write_script(const char* root,const char* name,const char* source)
{
    char path[512];const int n=snprintf(path,sizeof(path),"%s/%s",root,name);
    assert(n>0 && (size_t)n<sizeof(path));
    FILE* file=NULL;
#ifdef _MSC_VER
    assert(fopen_s(&file,path,"wbx")==0);
#else
    file=fopen(path,"wbx");assert(file);
#endif
    assert(fwrite(source,1U,strlen(source),file)==strlen(source));
    assert(fclose(file)==0);
}
static const char good_script[]=
    "function OnInteract(other, kind) State.SetI32(90, kind); if kind==999 then pcall(function() ProjectState.GetI32(5) end) end end\n"
    "function OnDialogue(e)\n"
    " assert(type(e.graph_id)=='string' and e.graph_id=='18446744073709551615')\n"
    " assert(e.target_id=='1' and e.actor_id=='18446744073709551615')\n"
    " assert(type(e.revision)=='string' and type(e.from_node)=='string' and type(e.to_node)=='string')\n"
    " if e.kind==2 then assert(e.choice_id=='18446744073709551612' and e.from_node=='18446744073709551614' and e.to_node=='18446744073709551613') end\n"
    " if e.kind==3 then assert(e.choice_id=='79' and e.to_node=='0') end\n"
    " if e.kind==4 then assert(e.choice_id=='0' and e.to_node=='0') end\n"
    " local n,p=State.GetI32(101); if not p then n=0 end\n"
    " assert(State.SetI32(101,n+1)==0); assert(State.SetI32(102,e.kind)==0)\n"
    "end\n";
static const char fail_script[]=
    "function OnDialogue(e) State.SetI32(101,999); error('intentional callback failure') end";
static const char side_effect_script[]=
    "function OnDialogue(e) State.SetI32(101,999); pcall(function() Events.Emit(3,1) end); State.SetI32(102,888) end";
static const char hks_script[]="fn OnDialogue() { i32 x=1; }";
static const char capacity_script[]="function OnDialogue(e) State.SetI32(999,1) end";

typedef struct fixture
{
    henka_scene_document* document;
    henka_scene_behavior_runtime* runtime;
    henka_script_host* host;
    henka_script_state_store* store;
    henka_script_state_store* project_store;
    bool project_enabled,project_start_fails,automatic;
    henka_dialogue* dialogue;
    henka_scene_document_id target,other,good_behavior,second_behavior;
    uint64_t receipt;
} fixture;

static henka_scene_document_id add_behavior(fixture* f,henka_scene_document_id entity,const char* path,henka_script_language language)
{
    henka_scene_document_behavior b=henka_scene_document_behavior_default();
    b.language=language;
    (void)snprintf(b.asset_path,sizeof(b.asset_path),"%s",path);
    henka_scene_document_id id=0U;
    assert(henka_scene_document_add_behavior(f->document,entity,&b,&id)==HENKA_SUCCESS);
    return id;
}
static void make_fixture(fixture* f,const char* root,const char* second,henka_script_language lang)
{
    assert(henka_scene_document_create(&f->document)==HENKA_SUCCESS);
    henka_scene_document_object object=henka_scene_document_object_default();
    memcpy(object.name,"Target",sizeof("Target"));
    assert(henka_scene_document_add_object(f->document,&object,&f->target)==HENKA_SUCCESS && f->target==1U);
    memcpy(object.name,"Other",sizeof("Other"));
    assert(henka_scene_document_add_object(f->document,&object,&f->other)==HENKA_SUCCESS);
    f->good_behavior=add_behavior(f,f->target,"good.lua",HENKA_SCRIPT_LANGUAGE_LUA);
    if(second)f->second_behavior=add_behavior(f,f->target,second,lang);
    (void)add_behavior(f,f->other,"good.lua",HENKA_SCRIPT_LANGUAGE_LUA);
    assert(henka_script_host_create(&f->host)==HENKA_SUCCESS);
    assert(henka_script_state_store_create(&f->store)==HENKA_SUCCESS);
    assert(henka_script_host_set_state_store(f->host,f->store)==HENKA_SUCCESS);
    if (f->project_enabled)
    {
        assert(henka_script_state_store_create(&f->project_store)==HENKA_SUCCESS);
        const henka_script_project_state_grant grants[]={
            {{f->target,f->second_behavior},{UINT64_MAX,UINT64_MAX-1U},5U,17U,HENKA_SCRIPT_STATE_VALUE_I32,true},
            {{f->target,f->second_behavior},{UINT64_MAX,UINT64_MAX-1U},6U,18U,HENKA_SCRIPT_STATE_VALUE_BOOL,false},
            {{f->target,f->second_behavior},{UINT64_MAX,UINT64_MAX-1U},7U,19U,HENKA_SCRIPT_STATE_VALUE_BOOL,false},
            {{f->target,f->second_behavior},{UINT64_MAX,UINT64_MAX-1U},8U,20U,HENKA_SCRIPT_STATE_VALUE_BOOL,false}};
        const size_t grant_count=f->automatic?4U:2U;
        assert(henka_script_host_set_project_state(f->host,f->project_store,grants,grant_count)==HENKA_SUCCESS);
        henka_script_project_state_grant invalid[2]={grants[0],grants[0]};
        assert(henka_script_host_set_project_state(f->host,f->project_store,invalid,2U)==HENKA_ERROR_INVALID_ARGUMENT);
        henka_memory_test_fail_after(0U);
        assert(henka_script_host_set_project_state(f->host,f->project_store,grants,grant_count)==HENKA_ERROR_OUT_OF_MEMORY);
        henka_memory_test_disable_failures();
    }
    const henka_script_api_function* functions=NULL;size_t count=0U;
    assert(henka_script_api_schema_get(&functions,&count)==HENKA_SUCCESS);
    for(size_t i=0U;i<count;++i)
    {
        size_t at;
        assert(henka_script_host_bind_api(f->host,functions[i].id,&at)==HENKA_SUCCESS);
    }
    assert(henka_scene_behavior_runtime_create_with_host(f->document,root,1024U,f->host,&f->runtime)==HENKA_SUCCESS);
    assert(henka_scene_behavior_runtime_dispatch(f->runtime,HENKA_SCRIPT_LIFECYCLE_CREATE,0,0,NULL)==HENKA_SUCCESS);
    const henka_result start=henka_scene_behavior_runtime_dispatch(f->runtime,HENKA_SCRIPT_LIFECYCLE_START,0,0,NULL);
    assert(f->project_start_fails ? start!=HENKA_SUCCESS : start==HENKA_SUCCESS);
    assert(henka_dialogue_create(&graph,&f->dialogue)==HENKA_SUCCESS);
}
static void destroy_fixture(fixture* f)
{
    henka_dialogue_destroy(f->dialogue);
    henka_scene_behavior_runtime_destroy(f->runtime);
    henka_script_host_destroy(f->host);
    henka_script_state_store_destroy(f->store);
    henka_script_state_store_destroy(f->project_store);
    henka_scene_document_destroy(f->document);
}
static henka_result deliver(fixture* f,henka_dialogue_event event)
{
    return henka_scene_behavior_runtime_dispatch_dialogue(f->runtime,f->target,UINT64_MAX,
        f->dialogue,&event,&f->receipt,7U,NULL);
}
static void state_equals(fixture* f,henka_scene_document_id behavior,uint32_t key,bool present_expected,int32_t number)
{
    henka_script_state_value value;
    bool present=false;
    assert(henka_script_state_store_get(f->store,(henka_script_state_identity){f->target,behavior},key,&value,&present)==HENKA_SUCCESS);
    assert(present==present_expected && (!present || (value.type==HENKA_SCRIPT_STATE_VALUE_I32 && value.as.i32==number)));
}
static void test_success(const char* root)
{
    fixture f={0};make_fixture(&f,root,NULL,HENKA_SCRIPT_LANGUAGE_NONE);
    henka_dialogue_event event;
    assert(henka_scene_behavior_runtime_dispatch_signal_for_entity(f.runtime,f.target,HENKA_SCRIPT_LIFECYCLE_INTERACT,
        0,1U,0U,1U,1U,3U,NULL)==HENKA_SUCCESS);
    state_equals(&f,f.good_behavior,90U,true,3);
    assert(henka_scene_behavior_runtime_dispatch(f.runtime,HENKA_SCRIPT_LIFECYCLE_DIALOGUE,0,1U,NULL)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_scene_behavior_runtime_dispatch_signal_for_entity(f.runtime,f.target,HENKA_SCRIPT_LIFECYCLE_DIALOGUE,
        0,1U,0U,1U,1U,3U,NULL)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_dialogue_start(f.dialogue,&event)==HENKA_SUCCESS);
    assert(deliver(&f,event)==HENKA_SUCCESS && f.receipt==1U);
    assert(deliver(&f,event)==HENKA_ERROR_INVALID_STATE && f.receipt==1U);
    state_equals(&f,f.good_behavior,101U,false,0);
    assert(henka_dialogue_choose(f.dialogue,1U,UINT64_MAX-3U,&event)==HENKA_SUCCESS);
    henka_dialogue_event forged=event;forged.choice_id=999U;
    assert(deliver(&f,forged)==HENKA_ERROR_INVALID_STATE && f.receipt==1U);
    assert(deliver(&f,event)==HENKA_SUCCESS && f.receipt==2U);
    state_equals(&f,f.good_behavior,101U,true,1);
    assert(deliver(&f,event)==HENKA_ERROR_INVALID_STATE);
    assert(henka_dialogue_choose(f.dialogue,2U,79U,&event)==HENKA_SUCCESS);
    assert(deliver(&f,event)==HENKA_SUCCESS && f.receipt==3U);
    state_equals(&f,f.good_behavior,101U,true,2);
    state_equals(&f,f.good_behavior,102U,true,3);
    assert(henka_dialogue_start(f.dialogue,&event)==HENKA_SUCCESS && deliver(&f,event)==HENKA_SUCCESS);
    assert(henka_dialogue_cancel(f.dialogue,event.revision,&event)==HENKA_SUCCESS && deliver(&f,event)==HENKA_SUCCESS && f.receipt==5U);
    state_equals(&f,f.good_behavior,101U,true,3);
    state_equals(&f,f.good_behavior,102U,true,4);
    assert(henka_script_state_store_get_count(f.store)==3U); /* other target never invoked */
    assert(henka_script_host_get_pending_event_count(f.host)==0U);
    destroy_fixture(&f);
}
static void test_failed_batch(const char* root,const char* second,henka_script_language lang)
{
    fixture f={0};make_fixture(&f,root,second,lang);
    assert(henka_script_state_store_set(f.store,(henka_script_state_identity){f.target,f.good_behavior},101U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=7}})==HENKA_SUCCESS);
    assert(henka_script_state_store_set(f.store,(henka_script_state_identity){f.target,f.second_behavior},101U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=11}})==HENKA_SUCCESS);
    henka_dialogue_event event;
    assert(henka_dialogue_start(f.dialogue,&event)==HENKA_SUCCESS && deliver(&f,event)==HENKA_SUCCESS);
    assert(henka_dialogue_choose(f.dialogue,1U,UINT64_MAX-3U,&event)==HENKA_SUCCESS);
    assert(deliver(&f,event)!=HENKA_SUCCESS && f.receipt==2U);
    state_equals(&f,f.good_behavior,101U,true,7);
    state_equals(&f,f.second_behavior,101U,true,11);
    state_equals(&f,f.good_behavior,102U,false,0);
    state_equals(&f,f.second_behavior,102U,false,0);
    assert(henka_script_host_get_pending_event_count(f.host)==0U);
    assert(deliver(&f,event)==HENKA_ERROR_INVALID_STATE);
    destroy_fixture(&f);
}
static void test_unadmitted_consequence(const char* root)
{
    fixture f={0};make_fixture(&f,root,NULL,HENKA_SCRIPT_LANGUAGE_NONE);
    henka_dialogue_event event;
    assert(henka_dialogue_start(f.dialogue,&event)==HENKA_SUCCESS && deliver(&f,event)==HENKA_SUCCESS);
    assert(henka_dialogue_choose(f.dialogue,1U,UINT64_MAX-3U,&event)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0U);
    const henka_result result=deliver(&f,event);
    henka_memory_test_disable_failures();
    assert(result==HENKA_ERROR_OUT_OF_MEMORY && f.receipt==2U);
    state_equals(&f,f.good_behavior,101U,false,0);
    assert(deliver(&f,event)==HENKA_ERROR_INVALID_STATE);
    destroy_fixture(&f);
}

static void test_ignored_capacity_failure(const char* root)
{
    fixture f={0};make_fixture(&f,root,"capacity.lua",HENKA_SCRIPT_LANGUAGE_LUA);
    /* First handler can overwrite its existing keys. Second handler's new
     * State.Set key fails at capacity but Lua deliberately ignores the
     * return code; the entire candidate must still be discarded. */
    assert(henka_script_state_store_set(f.store,(henka_script_state_identity){f.target,f.good_behavior},101U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=7}})==HENKA_SUCCESS);
    assert(henka_script_state_store_set(f.store,(henka_script_state_identity){f.target,f.good_behavior},102U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=9}})==HENKA_SUCCESS);
    for(uint32_t key=1U;key<=HENKA_SCRIPT_STATE_MAX_VALUES-2U;++key)
        assert(henka_script_state_store_set(f.store,(henka_script_state_identity){f.other,99U},key,
            (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=12}})==HENKA_SUCCESS);
    henka_dialogue_event event;
    assert(henka_dialogue_start(f.dialogue,&event)==HENKA_SUCCESS && deliver(&f,event)==HENKA_SUCCESS);
    assert(henka_dialogue_choose(f.dialogue,1U,UINT64_MAX-3U,&event)==HENKA_SUCCESS);
    assert(deliver(&f,event)!=HENKA_SUCCESS && f.receipt==2U);
    state_equals(&f,f.good_behavior,101U,true,7);
    state_equals(&f,f.good_behavior,102U,true,9);
    state_equals(&f,f.second_behavior,999U,false,0);
    assert(henka_script_state_store_get_count(f.store)==HENKA_SCRIPT_STATE_MAX_VALUES);
    destroy_fixture(&f);
}

static void project_quantity(fixture* f,bool expected,int32_t quantity)
{
    henka_script_state_value value={0};bool present=false;
    assert(henka_script_state_store_get(f->project_store,(henka_script_state_identity){UINT64_MAX,UINT64_MAX-1U},
        17U,&value,&present)==HENKA_SUCCESS);
    assert(present==expected && (!present || (value.type==HENKA_SCRIPT_STATE_VALUE_I32 && value.as.i32==quantity)));
}
static void test_project_granted_transactions(const char* root)
{
    fixture f={.project_enabled=true};make_fixture(&f,root,"project-good.lua",HENKA_SCRIPT_LANGUAGE_LUA);
    project_quantity(&f,false,0);
    assert(henka_scene_behavior_runtime_dispatch_signal_for_entity(f.runtime,f.target,HENKA_SCRIPT_LIFECYCLE_INTERACT,
        0,1U,0U,1U,1U,3U,NULL)==HENKA_SUCCESS);
    project_quantity(&f,true,3);
    state_equals(&f,f.good_behavior,90U,true,3);
    state_equals(&f,f.second_behavior,88U,true,3);
    henka_dialogue_event event;
    assert(henka_dialogue_start(f.dialogue,&event)==HENKA_SUCCESS && deliver(&f,event)==HENKA_SUCCESS);
    assert(henka_dialogue_choose(f.dialogue,1U,UINT64_MAX-3U,&event)==HENKA_SUCCESS && deliver(&f,event)==HENKA_SUCCESS);
    project_quantity(&f,true,4);
    state_equals(&f,f.good_behavior,101U,true,1);
    state_equals(&f,f.second_behavior,88U,true,4);
    assert(henka_script_state_store_get_count(f.project_store)==1U);
    /* Public context impersonation alone does not admit project operations. */
    assert(henka_script_host_set_execution_context(f.host,(henka_script_state_identity){f.target,f.second_behavior})==HENKA_SUCCESS);
    henka_script_api_value key={HENKA_SCRIPT_API_VALUE_STATE_KEY,{.state_key=5U},false},out={0};
    assert(henka_script_host_invoke(f.host,HENKA_SCRIPT_API_PROJECT_STATE_GET_I32,&key,1U,&out)!=HENKA_SUCCESS);
    assert(henka_script_host_set_execution_context(f.host,(henka_script_state_identity){0U,0U})==HENKA_SUCCESS);
    destroy_fixture(&f);
}
static void test_project_wrong_requester(const char* root)
{
    fixture f={.project_enabled=true};make_fixture(&f,root,"project-good.lua",HENKA_SCRIPT_LANGUAGE_LUA);
    assert(henka_scene_behavior_runtime_dispatch_signal_for_entity(f.runtime,f.target,HENKA_SCRIPT_LIFECYCLE_INTERACT,
        0,1U,0U,1U,1U,999U,NULL)!=HENKA_SUCCESS);
    project_quantity(&f,false,0);
    state_equals(&f,f.good_behavior,90U,false,0);
    state_equals(&f,f.second_behavior,88U,false,0);
    destroy_fixture(&f);
}
static void test_project_read_only_phase(const char* root,const char* script,henka_script_lifecycle_event event)
{
    fixture f={.project_enabled=true};make_fixture(&f,root,script,HENKA_SCRIPT_LANGUAGE_LUA);
    assert(henka_scene_behavior_runtime_dispatch(f.runtime,event,0,1U,NULL)!=HENKA_SUCCESS);
    project_quantity(&f,false,0);
    destroy_fixture(&f);
}
static void test_project_rejected_transactions(const char* root,const char* script,bool start_failure)
{
    fixture f={.project_enabled=true,.project_start_fails=start_failure};
    make_fixture(&f,root,script,HENKA_SCRIPT_LANGUAGE_LUA);
    project_quantity(&f,false,0);
    if (!start_failure)
    {
        assert(henka_scene_behavior_runtime_dispatch_signal_for_entity(f.runtime,f.target,HENKA_SCRIPT_LIFECYCLE_INTERACT,
            0,1U,0U,1U,1U,3U,NULL)!=HENKA_SUCCESS);
        /* First behavior's ordinary local mutation and later purchase both roll back. */
        state_equals(&f,f.good_behavior,90U,false,0);
        state_equals(&f,f.second_behavior,88U,false,0);
        project_quantity(&f,false,0);
    }
    assert(henka_script_host_get_pending_event_count(f.host)==0U);
    destroy_fixture(&f);
}

static const henka_script_state_identity automatic_project={UINT64_MAX,UINT64_MAX-1U};
static void auto_bool(fixture* f,uint32_t key,bool value)
{
    assert(henka_script_state_store_set(f->project_store,automatic_project,key,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=value}})==HENKA_SUCCESS);
}
static void auto_check(fixture* f,uint32_t key,bool expected_present,bool expected_value)
{
    henka_script_state_value value={0};bool present=false;
    assert(henka_script_state_store_get(f->project_store,automatic_project,key,&value,&present)==HENKA_SUCCESS);
    assert(present==expected_present && (!present || (value.type==HENKA_SCRIPT_STATE_VALUE_BOOL && value.as.boolean==expected_value)));
}
static henka_result auto_start(fixture* f,const henka_automatic_dialogue_trigger* trigger,henka_dialogue_event* event)
{
    return henka_scene_behavior_runtime_try_automatic_dialogue(f->runtime,f->target,UINT64_MAX,
        f->dialogue,&f->receipt,7U,trigger,event);
}
static void test_automatic_dialogue(const char* root,const char* script,bool callback,bool fails)
{
    fixture f={.project_enabled=true,.automatic=true};
    make_fixture(&f,root,script,HENKA_SCRIPT_LANGUAGE_LUA);
    uint32_t keys[]={6U,7U};
    henka_automatic_dialogue_trigger trigger={.requester={f.target,f.second_behavior},.condition_keys=keys,
        .condition_count=2U,.threshold=2U,.once_key=8U,.dispatch_started=callback};
    henka_dialogue_event event;
    assert(auto_start(&f,&trigger,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE && f.receipt==0U);
    auto_bool(&f,18U,true);
    assert(auto_start(&f,&trigger,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE);
    auto_bool(&f,19U,false);
    assert(auto_start(&f,&trigger,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE);
    auto_bool(&f,19U,true);
    keys[1]=6U;
    assert(auto_start(&f,&trigger,&event)==HENKA_ERROR_INVALID_ARGUMENT && f.receipt==0U);
    keys[1]=8U;
    assert(auto_start(&f,&trigger,&event)==HENKA_ERROR_INVALID_ARGUMENT && f.receipt==0U);
    keys[1]=7U;
    assert(henka_script_state_store_set(f.project_store,automatic_project,19U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=1}})==HENKA_SUCCESS);
    assert(auto_start(&f,&trigger,&event)==HENKA_ERROR_INVALID_STATE && f.receipt==0U);
    auto_bool(&f,19U,true);
    for(size_t i=0U;i<2U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=auto_start(&f,&trigger,&event);
        henka_memory_test_disable_failures();
        assert(result==HENKA_ERROR_OUT_OF_MEMORY && event.kind==HENKA_DIALOGUE_EVENT_NONE && f.receipt==0U);
        auto_check(&f,20U,false,false);
    }
    const henka_result start=auto_start(&f,&trigger,&event);
    if(fails)
    {
        assert(start!=HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE && f.receipt==1U);
        auto_check(&f,20U,false,false);project_quantity(&f,false,0);
        state_equals(&f,f.good_behavior,101U,false,0);
        state_equals(&f,f.second_behavior,88U,false,0);
    }
    else
    {
        assert(start==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_STARTED && f.receipt==1U);
        auto_check(&f,20U,true,true);project_quantity(&f,callback,callback?42:0);
        state_equals(&f,f.good_behavior,101U,callback,callback?1:0);
        assert(henka_dialogue_cancel(f.dialogue,event.revision,&event)==HENKA_SUCCESS && deliver(&f,event)==HENKA_SUCCESS);
        assert(auto_start(&f,&trigger,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE && f.receipt==2U);
        /* New runtime/graph, restored project scope still owns the once key. */
        fixture restored={.project_enabled=true,.automatic=true};
        make_fixture(&restored,root,script,HENKA_SCRIPT_LANGUAGE_LUA);
        auto_bool(&restored,18U,true);auto_bool(&restored,19U,true);auto_bool(&restored,20U,true);
        trigger.requester=(henka_script_state_identity){restored.target,restored.second_behavior};
        assert(auto_start(&restored,&trigger,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE && restored.receipt==0U);
        destroy_fixture(&restored);
    }
    destroy_fixture(&f);
}

static void test_timed_automatic_dialogue(const char* root,bool callback_failure)
{
    fixture f={.project_enabled=true,.automatic=true};
    make_fixture(&f,root,callback_failure?"automatic-fail.lua":"automatic-good.lua",HENKA_SCRIPT_LANGUAGE_LUA);
    const henka_script_state_identity clock_id={888U,999U};
    henka_automatic_dialogue_trigger trigger={.requester={f.target,f.second_behavior},.once_key=8U,
        .dispatch_started=true,.clock_identity=clock_id,.clock_key=7U,.after_nanoseconds=UINT64_C(1000000000)};
    henka_dialogue_event event;
    assert(auto_start(&f,&trigger,&event)==HENKA_ERROR_INVALID_STATE && f.receipt==0U);
    assert(henka_script_state_store_set_host_time_ns(f.project_store,clock_id,7U,UINT64_C(999999999))==HENKA_SUCCESS);
    assert(auto_start(&f,&trigger,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE && f.receipt==0U);
    assert(henka_script_state_store_set_host_time_ns(f.project_store,clock_id,7U,UINT64_C(1000000000))==HENKA_SUCCESS);
    const uint32_t key=6U;
    trigger.condition_keys=&key;trigger.condition_count=1U;trigger.threshold=1U;
    assert(auto_start(&f,&trigger,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE && f.receipt==0U);
    auto_bool(&f,18U,true);
    henka_memory_test_fail_after(0U);
    assert(auto_start(&f,&trigger,&event)==HENKA_ERROR_OUT_OF_MEMORY && f.receipt==0U);
    henka_memory_test_disable_failures();
    auto_check(&f,20U,false,false);
    const henka_result result=auto_start(&f,&trigger,&event);
    uint64_t actual=0U;bool present=false;
    assert(henka_script_state_store_get_host_time_ns(f.project_store,clock_id,7U,&actual,&present)==HENKA_SUCCESS &&
        present && actual==UINT64_C(1000000000));
    if(callback_failure)
    {
        assert(result!=HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE && f.receipt==1U);
        auto_check(&f,20U,false,false);project_quantity(&f,false,0);
        state_equals(&f,f.good_behavior,101U,false,0);
    }
    else
    {
        assert(result==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_STARTED && f.receipt==1U);
        auto_check(&f,20U,true,true);
        assert(henka_dialogue_cancel(f.dialogue,event.revision,&event)==HENKA_SUCCESS && deliver(&f,event)==HENKA_SUCCESS);
        assert(auto_start(&f,&trigger,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_NONE && f.receipt==2U);
    }
    destroy_fixture(&f);
}

int main(void)
{
    const size_t before=henka_memory_get_allocation_count();
    char root[256];
    for(unsigned i=0U;;++i)
    {
        (void)snprintf(root,sizeof(root),"dialogue-script-%llu-%u",(unsigned long long)time(NULL),i);
#ifdef _WIN32
        int r=_mkdir(root);
#else
        int r=mkdir(root,0700);
#endif
        if (!r)break;
        assert(errno==EEXIST && i<1000U);
    }
    write_script(root,"good.lua",good_script);
    write_script(root,"fail.lua",fail_script);
    write_script(root,"effects.lua",side_effect_script);
    write_script(root,"unsupported.hks",hks_script);
    write_script(root,"capacity.lua",capacity_script);
    write_script(root,"project-good.lua",
        "function OnStart() local v,p=ProjectState.GetI32(5); assert(v==0 and not p) end\n"
        "function OnInteract(other,kind) assert(ProjectState.SetI32(5,3)==0); assert(State.SetI32(88,3)==0) end\n"
        "function OnDialogue(e) local n,p=ProjectState.GetI32(5); assert(p and n==3); assert(ProjectState.SetI32(5,n+1)==0); State.SetI32(88,n+1) end");
    write_script(root,"project-throw.lua",
        "function OnInteract() ProjectState.SetI32(5,3); State.SetI32(88,3); error('rollback') end");
    write_script(root,"project-effect.lua",
        "function OnInteract() ProjectState.SetI32(5,3); State.SetI32(88,3); pcall(function() Audio.Play('malformed') end) end");
    write_script(root,"project-ungranted.lua",
        "function OnInteract() ProjectState.SetI32(5,3); State.SetI32(88,3); pcall(function() ProjectState.SetI32(7,8) end) end");
    write_script(root,"project-wrong-type.lua",
        "function OnInteract() ProjectState.SetI32(5,3); State.SetI32(88,3); pcall(function() ProjectState.SetBool(5,true) end) end");
    write_script(root,"project-readonly.lua",
        "function OnInteract() ProjectState.SetI32(5,3); State.SetI32(88,3); pcall(function() ProjectState.SetBool(6,true) end) end");
    write_script(root,"project-start-write.lua",
        "function OnStart() pcall(function() ProjectState.SetI32(5,99) end) end");
    write_script(root,"project-update-write.lua",
        "function OnUpdate() pcall(function() ProjectState.SetI32(5,99) end) end");
    write_script(root,"project-stop-write.lua",
        "function OnStop() pcall(function() ProjectState.SetI32(5,99) end) end");
    write_script(root,"automatic-good.lua",
        "function OnDialogue(e) if e.kind==1 then local v,p=ProjectState.GetBool(8); assert(v and p); "
        "assert(ProjectState.SetI32(5,42)==0); assert(State.SetI32(88,42)==0) end end");
    write_script(root,"automatic-fail.lua",
        "function OnDialogue(e) if e.kind==1 then ProjectState.SetI32(5,42); State.SetI32(88,42); error('rollback') end end");
    write_script(root,"automatic-effect.lua",
        "function OnDialogue(e) if e.kind==1 then ProjectState.SetI32(5,42); State.SetI32(88,42); "
        "pcall(function() Events.Emit(3,1) end) end end");
    write_script(root,"automatic-claim-write.lua",
        "function OnDialogue(e) if e.kind==1 then ProjectState.SetI32(5,42); State.SetI32(88,42); "
        "pcall(function() ProjectState.SetBool(8,false) end) end end");
    test_automatic_dialogue(root,"automatic-good.lua",false,false);
    test_automatic_dialogue(root,"automatic-good.lua",true,false);
    test_automatic_dialogue(root,"automatic-fail.lua",true,true);
    test_automatic_dialogue(root,"automatic-effect.lua",true,true);
    test_automatic_dialogue(root,"automatic-claim-write.lua",true,true);
    test_timed_automatic_dialogue(root,false);
    test_timed_automatic_dialogue(root,true);
    test_project_granted_transactions(root);
    test_project_wrong_requester(root);
    test_project_read_only_phase(root,"project-update-write.lua",HENKA_SCRIPT_LIFECYCLE_UPDATE);
    test_project_read_only_phase(root,"project-stop-write.lua",HENKA_SCRIPT_LIFECYCLE_STOP);
    test_project_rejected_transactions(root,"project-throw.lua",false);
    test_project_rejected_transactions(root,"project-effect.lua",false);
    test_project_rejected_transactions(root,"project-ungranted.lua",false);
    test_project_rejected_transactions(root,"project-wrong-type.lua",false);
    test_project_rejected_transactions(root,"project-readonly.lua",false);
    test_project_rejected_transactions(root,"project-start-write.lua",true);
    test_success(root);
    test_failed_batch(root,"fail.lua",HENKA_SCRIPT_LANGUAGE_LUA);
    test_failed_batch(root,"effects.lua",HENKA_SCRIPT_LANGUAGE_LUA);
    test_failed_batch(root,"unsupported.hks",HENKA_SCRIPT_LANGUAGE_HENKASCRIPT);
    test_unadmitted_consequence(root);
    test_ignored_capacity_failure(root);
    const char* files[]={"good.lua","fail.lua","effects.lua","unsupported.hks","capacity.lua",
        "project-good.lua","project-throw.lua","project-effect.lua","project-ungranted.lua",
        "project-wrong-type.lua","project-readonly.lua","project-start-write.lua",
        "project-update-write.lua","project-stop-write.lua","automatic-good.lua","automatic-fail.lua",
        "automatic-effect.lua","automatic-claim-write.lua"};
    for(size_t i=0U;i<sizeof(files)/sizeof(files[0]);++i)
    {
        char path[512];(void)snprintf(path,sizeof(path),"%s/%s",root,files[i]);
        assert(remove(path)==0);
    }
#ifdef _WIN32
    assert(_rmdir(root)==0);
#else
    assert(rmdir(root)==0);
#endif
    assert(henka_memory_get_allocation_count()==before);
    puts("Dialogue exact script IDs, receipt, transactional State, prohibited effects, rollback PASS");
    return 0;
}
