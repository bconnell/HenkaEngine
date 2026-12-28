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
    "function OnInteract(other, kind) State.SetI32(90, kind) end\n"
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
    const henka_script_api_function* functions=NULL;size_t count=0U;
    assert(henka_script_api_schema_get(&functions,&count)==HENKA_SUCCESS);
    for(size_t i=0U;i<count;++i)
    {
        size_t at;
        assert(henka_script_host_bind_api(f->host,functions[i].id,&at)==HENKA_SUCCESS);
    }
    assert(henka_scene_behavior_runtime_create_with_host(f->document,root,1024U,f->host,&f->runtime)==HENKA_SUCCESS);
    assert(henka_scene_behavior_runtime_dispatch(f->runtime,HENKA_SCRIPT_LIFECYCLE_CREATE,0,0,NULL)==HENKA_SUCCESS);
    assert(henka_scene_behavior_runtime_dispatch(f->runtime,HENKA_SCRIPT_LIFECYCLE_START,0,0,NULL)==HENKA_SUCCESS);
    assert(henka_dialogue_create(&graph,&f->dialogue)==HENKA_SUCCESS);
}
static void destroy_fixture(fixture* f)
{
    henka_dialogue_destroy(f->dialogue);
    henka_scene_behavior_runtime_destroy(f->runtime);
    henka_script_host_destroy(f->host);
    henka_script_state_store_destroy(f->store);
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
    test_success(root);
    test_failed_batch(root,"fail.lua",HENKA_SCRIPT_LANGUAGE_LUA);
    test_failed_batch(root,"effects.lua",HENKA_SCRIPT_LANGUAGE_LUA);
    test_failed_batch(root,"unsupported.hks",HENKA_SCRIPT_LANGUAGE_HENKASCRIPT);
    test_unadmitted_consequence(root);
    test_ignored_capacity_failure(root);
    const char* files[]={"good.lua","fail.lua","effects.lua","unsupported.hks","capacity.lua"};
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
