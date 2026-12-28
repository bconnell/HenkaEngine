#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define MAKE_DIR(p) _mkdir(p)
#define REMOVE_DIR(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define MAKE_DIR(p) mkdir(p,0700)
#define REMOVE_DIR(p) rmdir(p)
#endif
#include <henka/memory.h>
#include <henka/persistence.h>
#include <henka/scene_document.h>
#include "../examples/sandbox3d/project_routes.h"
#include "../engine/src/core/memory_internal.h"

static void set(henka_settings* s,const char* key,const char* value)
{
    assert(henka_settings_set_string(s,key,value)==HENKA_SUCCESS);
}
static henka_settings* manifest(void)
{
    henka_settings* s=NULL;
    assert(henka_settings_create(&s)==HENKA_SUCCESS);
    set(s,"schema_version","1");set(s,"startup_scene","shop.hscene");
    set(s,"player_mode","controller");set(s,"player_controller_id","1");set(s,"player_eye_height","0.6");
    set(s,"dialogue.4","checkout.hdlg");
    set(s,"runtime_scene.shop.path","shop.hscene");
    set(s,"runtime_scene.home.path","home.hscene");
    set(s,"runtime_scene.home.player_mode","controller");
    set(s,"runtime_scene.home.player_controller_id","2");
    set(s,"runtime_scene.home.player_eye_height","0.7");
    set(s,"runtime_route.checkout.source","shop");set(s,"runtime_route.checkout.destination","home");
    set(s,"runtime_route.checkout.exit_id","5");set(s,"runtime_route.checkout.condition_object","4");
    set(s,"runtime_route.checkout.condition_behavior","18446744073709551615");
    set(s,"runtime_route.checkout.condition_key","3");set(s,"runtime_route.checkout.condition_i32","-7");
    set(s,"runtime_route.checkout.spawn_id","2");
    return s;
}
int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    char root[128],shop[160],home[160];
    for (unsigned i=0U;;++i)
    {
        assert(snprintf(root,sizeof(root),"native-routes-%llu-%u",(unsigned long long)time(NULL),i)>0);
        if (MAKE_DIR(root)==0) break;
        assert(errno==EEXIST && i<1000U);
    }
    assert(snprintf(shop,sizeof(shop),"%s/shop.hscene",root)>0);
    assert(snprintf(home,sizeof(home),"%s/home.hscene",root)>0);
    henka_scene_document* doc=NULL;
    assert(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(doc,root,"shop.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(doc,root,"home.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(doc);
    sandbox3d_project_routes* routes=NULL;
    henka_settings* s=manifest();
    assert(sandbox3d_project_routes_load(root,s,"shop.hscene",&routes)==HENKA_SUCCESS && routes);
    assert(routes->scene_count==2U && routes->route_count==1U);
    const sandbox3d_runtime_scene* source=sandbox3d_project_routes_find_scene(routes,"shop.hscene");
    const sandbox3d_runtime_scene* destination=sandbox3d_project_routes_find_scene(routes,"home.hscene");
    assert(source && destination && source!=destination);
    assert(!strcmp(henka_settings_get_string(source->scope,"dialogue.4",""),"checkout.hdlg"));
    assert(!strcmp(henka_settings_get_string(destination->scope,"player_controller_id",""),"2"));
    assert(!henka_settings_has_key(destination->scope,"dialogue.4"));
    const sandbox3d_runtime_route* route=sandbox3d_project_routes_find_exit(routes,source,5U);
    assert(route && &routes->scenes[route->destination]==destination && route->spawn_id==2U &&
        route->condition_identity.entity_id==4U && route->condition_identity.behavior_id==UINT64_MAX &&
        route->condition_key==3U && route->condition_value.type==HENKA_SCRIPT_STATE_VALUE_I32 &&
        route->condition_value.as.i32==-7);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    static const struct {const char* key;const char* value;} bad[]={
        {"Runtime_scene.shop.path","shop.hscene"},{"runtime_scene.shop.unknown","1"},
        {"runtime_scene.shop.player_controller_id","1"},{"runtime_scene.home.path","../home.hscene"},
        {"runtime_scene.home.path","shop.hscene"},{"runtime_scene.home.path","/home.hscene"},
        {"runtime_scene.home.path","missing.hscene"},{"runtime_scene.home.player_mode","free_fly"},
        {"runtime_route.checkout.exit_id","05"},{"runtime_route.checkout.exit_id","4"},{"runtime_route.checkout.spawn_id","1"},
        {"runtime_route.checkout.destination","shop"},{"runtime_route.checkout.condition_key","0"},
        {"runtime_route.checkout.condition_behavior","18446744073709551616"},
        {"runtime_route.checkout.condition_bool","true"},{"runtime_route.checkout.condition_i32","2147483648"},
        {"runtime_route.checkout.condition_i32","-0"},{"runtime_route.checkout.unknown","1"},
        {"runtime_scene.Home.path","home.hscene"}};
    for (size_t i=0U;i<sizeof(bad)/sizeof(bad[0]);++i)
    {
        henka_settings* invalid=manifest();set(invalid,bad[i].key,bad[i].value);
        assert(sandbox3d_project_routes_load(root,invalid,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
        henka_settings_destroy(invalid);
    }
    char alias[160];
    assert(snprintf(alias,sizeof(alias),"%s/alias.hscene",root)>0);
#ifdef _WIN32
    const bool linked=CreateHardLinkA(alias,shop,NULL)!=0;
#else
    const bool linked=link(shop,alias)==0;
#endif
    if (linked)
    {
        henka_settings* invalid=manifest();set(invalid,"runtime_scene.home.path","alias.hscene");
        assert(sandbox3d_project_routes_load(root,invalid,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
        henka_settings_destroy(invalid);assert(remove(alias)==0);
    }
    const size_t manifest_allocations=henka_memory_get_allocation_count();
    bool eventually_loaded=false;
    for (size_t i=0U;i<512U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=sandbox3d_project_routes_load(root,s,"shop.hscene",&routes);
        henka_memory_test_disable_failures();
        if (result==HENKA_SUCCESS) { assert(routes);eventually_loaded=true;break; }
        assert(result==HENKA_ERROR_OUT_OF_MEMORY && !routes);
        assert(henka_memory_get_allocation_count()==manifest_allocations);
    }
    assert(eventually_loaded);sandbox3d_project_routes_destroy(routes);routes=NULL;
    assert(henka_settings_remove(s,"runtime_route.checkout.condition_key")==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,s,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    henka_settings_destroy(s);
    henka_settings* legacy=NULL;assert(henka_settings_create(&legacy)==HENKA_SUCCESS);
    set(legacy,"startup_scene","shop.hscene");
    assert(sandbox3d_project_routes_load(root,legacy,"shop.hscene",&routes)==HENKA_SUCCESS && !routes);
    henka_settings_destroy(legacy);
    assert(remove(shop)==0 && remove(home)==0 && REMOVE_DIR(root)==0);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("sandbox3d project routes: PASS");
    return 0;
}
