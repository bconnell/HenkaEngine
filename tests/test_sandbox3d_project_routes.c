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
#include <henka/dialogue_asset.h>
#include <henka/persistence.h>
#include <henka/scene_document.h>
#include "../examples/sandbox3d/project_routes.h"
#include "../examples/sandbox3d/project_dialogue_summary.h"
#include "../examples/sandbox3d/project_state_hud.h"
#include "../engine/src/core/memory_internal.h"
#include "../engine/src/ui/ui_internal.h"

static float hud_width(sandbox3d_project_hud_runtime* hud,const sandbox3d_runtime_scene* scene,
    henka_script_state_store* store,henka_ui_context* ui)
{
    assert(sandbox3d_project_hud_prepare(hud,scene,store)==HENKA_SUCCESS);
    const henka_ui_frame_desc frame={.framebuffer_width=1280,.framebuffer_height=720};
    assert(henka_ui_begin_frame(ui,&frame)==HENKA_SUCCESS);
    assert(sandbox3d_project_hud_draw(hud,ui,(henka_ui_rect){8,8,1264,704})==HENKA_SUCCESS);
    assert(ui->draw_rect_count>0U&&!henka_ui_get_wants_mouse(ui));
    const float width=ui->draw_rects[0].bounds.width;
    assert(henka_ui_end_frame(ui)==HENKA_SUCCESS);
    return width;
}

static void persistent_hud_width_test(const sandbox3d_runtime_scene* scene)
{
    henka_script_state_store* state=NULL;
    henka_ui_context* ui=NULL;
    assert(henka_script_state_store_create(&state)==HENKA_SUCCESS);
    assert(henka_ui_create(&ui)==HENKA_SUCCESS);
    henka_ui_set_visible(ui,true);
    sandbox3d_project_hud_runtime hud={0};
    const henka_script_state_identity id={900U,901U};
    const float initial=hud_width(&hud,scene,state,ui);
    assert(henka_script_state_store_set(state,id,18U,(henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}})==HENKA_SUCCESS);
    assert(henka_script_state_store_set(state,id,17U,(henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=INT32_MIN}})==HENKA_SUCCESS);
    assert(hud_width(&hud,scene,state,ui)==initial);
    assert(henka_script_state_store_set(state,id,17U,(henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=1}})==HENKA_SUCCESS);
    assert(hud_width(&hud,scene,state,ui)==initial);
    sandbox3d_project_hud_release(&hud);henka_ui_destroy(ui);henka_script_state_store_destroy(state);
    puts("Persistent project HUD status and numeric value changes preserve layout.");
}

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
static void billiards_manifest_test(const char* root)
{
    char path[160];assert(snprintf(path,sizeof path,"%s/pool.hscene",root)>0);
    henka_scene_document* d=NULL;assert(henka_scene_document_create(&d)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(d,root,"home.hscene")==HENKA_SUCCESS);
    sandbox3d_billiards_binding binding={0};
    henka_scene_document_object o=henka_scene_document_object_default();
    o.interaction.enabled=true;o.interaction.max_distance=2;
    memcpy(o.interaction.prompt,"Play pool",sizeof("Play pool"));
    assert(henka_scene_document_add_object(d,&o,&binding.table)==HENKA_SUCCESS);
    o=henka_scene_document_object_default();
    o.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    memcpy(o.source.path,"test.hams",sizeof("test.hams"));o.physics.enabled=true;
    o.physics.shape=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;o.physics.layer=4;o.physics.mask=8;
    assert(henka_scene_document_add_object(d,&o,&binding.surface)==HENKA_SUCCESS);
    for(unsigned i=0;i<6;++i)assert(henka_scene_document_add_object(d,&o,&binding.pockets[i])==HENKA_SUCCESS);
    o=henka_scene_document_object_default();o.physics.enabled=true;
    o.physics.body_type=HENKA_PHYSICS_BODY_DYNAMIC;o.physics.shape=HENKA_PHYSICS_SHAPE_SPHERE;
    o.physics.mass=.17f;o.physics.sphere_radius=.03f;o.physics.layer=8;o.physics.mask=4|8;
    for(unsigned i=0;i<16;++i)assert(henka_scene_document_add_object(d,&o,&binding.balls[i])==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(d,root,"pool.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(d);
    henka_settings* m=manifest();
    set(m,"runtime_scene.home.path","pool.hscene");
    char key[100],value[32];
    snprintf(value,sizeof value,"%llu",(unsigned long long)binding.table);set(m,"runtime_scene.home.billiards.table",value);
    snprintf(value,sizeof value,"%llu",(unsigned long long)binding.surface);set(m,"runtime_scene.home.billiards.surface",value);
    snprintf(value,sizeof value,"%llu",(unsigned long long)binding.balls[0]);set(m,"runtime_scene.home.billiards.cue",value);
    for(unsigned i=1;i<16;++i){snprintf(key,sizeof key,"runtime_scene.home.billiards.ball.%u",i);
        snprintf(value,sizeof value,"%llu",(unsigned long long)binding.balls[i]);set(m,key,value);}
    for(unsigned i=1;i<=6;++i){snprintf(key,sizeof key,"runtime_scene.home.billiards.pocket.%u",i);
        snprintf(value,sizeof value,"%llu",(unsigned long long)binding.pockets[i-1]);set(m,key,value);}
    sandbox3d_project_routes* routes=NULL;
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_SUCCESS&&routes);
    const sandbox3d_runtime_scene* scene=sandbox3d_project_routes_find_scene(routes,"pool.hscene");
    assert(scene&&scene->billiards.table==binding.table&&scene->billiards.balls[15]==binding.balls[15]);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    assert(henka_settings_remove(m,"runtime_scene.home.billiards.ball.15")==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    snprintf(value,sizeof value,"%llu",(unsigned long long)binding.balls[0]);set(m,"runtime_scene.home.billiards.ball.15",value);
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    snprintf(value,sizeof value,"%llu",(unsigned long long)binding.balls[15]);set(m,"runtime_scene.home.billiards.ball.15",value);
    set(m,"runtime_scene.home.billiards.pocket.7","12");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    assert(henka_settings_remove(m,"runtime_scene.home.billiards.pocket.7")==HENKA_SUCCESS);
    set(m,"runtime_scene.home.Billiards.ball.0","12");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    henka_settings_destroy(m);assert(remove(path)==0);
}

static void foosball_manifest_test(const char* root)
{
    char path[160];assert(snprintf(path,sizeof path,"%s/foosball.hscene",root)>0);
    henka_scene_document* d=NULL;assert(henka_scene_document_create(&d)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(d,root,"home.hscene")==HENKA_SUCCESS);
    henka_scene_document_id ids[SANDBOX3D_FOOS_BINDING_IDS]={0};
    henka_scene_document_object o=henka_scene_document_object_default();
    o.interaction.enabled=true;o.interaction.max_distance=2.f;memcpy(o.interaction.prompt,"Foosball",sizeof("Foosball"));
    assert(henka_scene_document_add_object(d,&o,&ids[0])==HENKA_SUCCESS);
    o=henka_scene_document_object_default();
    for(unsigned i=1U;i<SANDBOX3D_FOOS_BINDING_IDS;++i)
    {
        o.visible=i!=8U&&i!=9U;o.renderer.enabled=o.visible;
        assert(henka_scene_document_add_object(d,&o,&ids[i])==HENKA_SUCCESS);
    }
    assert(henka_scene_document_save_file(d,root,"foosball.hscene")==HENKA_SUCCESS);henka_scene_document_destroy(d);
    henka_settings* m=manifest();set(m,"runtime_scene.home.path","foosball.hscene");
    char key[128],value[32];
    for(unsigned i=0;i<SANDBOX3D_FOOS_BINDING_IDS;++i)
    {
        snprintf(value,sizeof value,"%llu",(unsigned long long)ids[i]);
        if(i==0U)snprintf(key,sizeof key,"runtime_scene.home.foosball.table");
        else if(i==1U)snprintf(key,sizeof key,"runtime_scene.home.foosball.ball");
        else if(i<8U)snprintf(key,sizeof key,"runtime_scene.home.foosball.rail.%u",i-1U);
        else if(i<10U)snprintf(key,sizeof key,"runtime_scene.home.foosball.goal.%u",i-7U);
        else snprintf(key,sizeof key,"runtime_scene.home.foosball.actor.%u",i-9U);
        set(m,key,value);
    }
    sandbox3d_project_routes* routes=NULL;
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_SUCCESS&&routes);
    const sandbox3d_runtime_scene* scene=sandbox3d_project_routes_find_scene(routes,"foosball.hscene");
    assert(scene&&scene->foosball_declared&&scene->foosball.table==ids[0]&&scene->foosball.actors[37]==ids[47]);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    assert(henka_settings_remove(m,"runtime_scene.home.foosball.actor.38")==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    snprintf(value,sizeof value,"%llu",(unsigned long long)ids[46]);set(m,"runtime_scene.home.foosball.actor.38",value);
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    snprintf(value,sizeof value,"%llu",(unsigned long long)ids[47]);set(m,"runtime_scene.home.foosball.actor.38",value);
    set(m,"runtime_scene.home.foosball.actor.39","13");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    assert(henka_settings_remove(m,"runtime_scene.home.foosball.actor.39")==HENKA_SUCCESS);
    snprintf(key,sizeof key,"runtime_scene.home.dialogue.%llu",(unsigned long long)ids[1]);
    set(m,key,"checkout.hdlg");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    henka_settings_destroy(m);assert(remove(path)==0);
}

static void air_hockey_manifest_test(const char* root)
{
    char path[160];assert(snprintf(path,sizeof path,"%s/hockey.hscene",root)>0);
    henka_scene_document* d=NULL;assert(henka_scene_document_create(&d)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(d,root,"home.hscene")==HENKA_SUCCESS);
    sandbox3d_air_hockey_binding binding={0};
    henka_scene_document_object o=henka_scene_document_object_default();
    o.interaction.enabled=true;o.interaction.max_distance=2;
    memcpy(o.interaction.prompt,"Air hockey",sizeof("Air hockey"));
    assert(henka_scene_document_add_object(d,&o,&binding.table)==HENKA_SUCCESS);
    o=henka_scene_document_object_default();
    for(unsigned i=0;i<SANDBOX3D_AIR_HOCKEY_BODIES;++i){
        o.visible=i<9U;o.renderer.enabled=i<9U;
        assert(henka_scene_document_add_object(d,&o,&binding.bodies[i])==HENKA_SUCCESS);
    }
    assert(henka_scene_document_save_file(d,root,"hockey.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(d);
    henka_settings* m=manifest();set(m,"runtime_scene.home.path","hockey.hscene");
    char value[32],key[100];
    snprintf(value,sizeof value,"%llu",(unsigned long long)binding.table);set(m,"runtime_scene.home.air_hockey.table",value);
    const char* names[]={"puck","player","opponent","rail.1","rail.2","rail.3","rail.4","rail.5","rail.6","goal.1","goal.2"};
    for(unsigned i=0;i<SANDBOX3D_AIR_HOCKEY_BODIES;++i){
        snprintf(value,sizeof value,"%llu",(unsigned long long)binding.bodies[i]);
        snprintf(key,sizeof key,"runtime_scene.home.air_hockey.%s",names[i]);set(m,key,value);
    }
    sandbox3d_project_routes* routes=NULL;
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_SUCCESS&&routes);
    const sandbox3d_runtime_scene* scene=sandbox3d_project_routes_find_scene(routes,"hockey.hscene");
    assert(scene&&scene->air_hockey_declared&&scene->air_hockey.table==binding.table&&scene->air_hockey.bodies[10]==binding.bodies[10]);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    assert(henka_settings_remove(m,"runtime_scene.home.air_hockey.goal.2")==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    snprintf(value,sizeof value,"%llu",(unsigned long long)binding.bodies[9]);set(m,"runtime_scene.home.air_hockey.goal.2",value);
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    snprintf(value,sizeof value,"%llu",(unsigned long long)binding.bodies[10]);set(m,"runtime_scene.home.air_hockey.goal.2",value);
    set(m,"runtime_scene.home.air_hockey.rail.7","13");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    assert(henka_settings_remove(m,"runtime_scene.home.air_hockey.rail.7")==HENKA_SUCCESS);
    set(m,"runtime_scene.home.air_hockey.goal.0","13");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    assert(henka_settings_remove(m,"runtime_scene.home.air_hockey.goal.0")==HENKA_SUCCESS);
    snprintf(key,sizeof key,"runtime_scene.home.dialogue.%llu",(unsigned long long)binding.bodies[0]);
    set(m,key,"checkout.hdlg");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    assert(henka_settings_remove(m,key)==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_SUCCESS&&routes);
    sandbox3d_project_routes_destroy(routes);henka_settings_destroy(m);assert(remove(path)==0);
}

static void screen_manifest_test(const char* root)
{
    char scene_path[160],media_path[160],key[120],audio_key[120],loop_key[120];
    assert(snprintf(scene_path,sizeof scene_path,"%s/screen.hscene",root)>0);
    assert(snprintf(media_path,sizeof media_path,"%s/local.avi",root)>0);
    FILE* f=NULL;
#ifdef _WIN32
    assert(fopen_s(&f,media_path,"wbx")==0);
#else
    f=fopen(media_path,"wbx");assert(f);
#endif
    assert(fputc(0,f)==0&&fclose(f)==0);
    henka_scene_document* d=NULL;assert(henka_scene_document_create(&d)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(d,root,"home.hscene")==HENKA_SUCCESS);
    henka_scene_document_object o=henka_scene_document_object_default();
    o.visible=true;o.renderer.enabled=true;
    o.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
    o.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
    o.interaction.enabled=true;o.interaction.max_distance=2;
    memcpy(o.interaction.prompt,"Power screen",sizeof("Power screen"));
    henka_scene_document_id id=0U;assert(henka_scene_document_add_object(d,&o,&id)==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(d,root,"screen.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(d);
    assert(snprintf(key,sizeof key,"runtime_scene.home.screen.%llu.video",(unsigned long long)id)>0);
    assert(snprintf(audio_key,sizeof audio_key,"runtime_scene.home.screen.%llu.audio",(unsigned long long)id)>0);
    assert(snprintf(loop_key,sizeof loop_key,"runtime_scene.home.screen.%llu.loop",(unsigned long long)id)>0);
    henka_settings* m=manifest();set(m,"runtime_scene.home.path","screen.hscene");
    set(m,key,"local.avi");set(m,loop_key,"false");
    sandbox3d_project_routes* routes=NULL;
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_SUCCESS&&routes);
    const sandbox3d_runtime_scene* scene=sandbox3d_project_routes_find_scene(routes,"screen.hscene");
    assert(scene&&sandbox3d_project_scene_find_screen(scene,id)==&scene->screens[0]&&
        !sandbox3d_project_scene_find_screen(scene,2U)&&scene->screen_count==1U&&scene->screens[0].screen==id&&
        !scene->screens[0].looping&&!strcmp(scene->screens[0].video,"local.avi"));
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    set(m,key,"../local.avi");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    set(m,key,"missing.avi");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    set(m,key,"local.avi");set(m,audio_key,"local.avi");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    assert(henka_settings_remove(m,audio_key)==HENKA_SUCCESS);
    set(m,loop_key,"yes");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    set(m,loop_key,"true");
    set(m,"runtime_scene.home.screen.2.video","local.avi");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    henka_settings_destroy(m);assert(remove(media_path)==0&&remove(scene_path)==0);
}

/* Thirteen actual required flags are independent; two optional possessions
 * make no difference. Exercise every omission and revocation, not just count. */
static void required_route_state_test(const char* root)
{
    henka_settings* m=manifest();
    set(m,"project_state_enabled","true");
    set(m,"runtime_route.checkout.condition_object","1");
    set(m,"runtime_route.checkout.condition_behavior","2");
    set(m,"runtime_route.checkout.condition_key","5");
    set(m,"runtime_route.checkout.condition_scope","project");
    set(m,"runtime_scene.shop.project_state.1.2.5","900:901:17:i32:rw");
    static const unsigned required[]={1,2,5,6,7,8,9,10,11,12,13,14,15};
    for(size_t i=0;i<sizeof required/sizeof required[0];++i)
    {
        char key[128],value[80];
        assert(snprintf(key,sizeof key,"runtime_scene.shop.project_state.1.2.%u",100U+required[i])>0);
        assert(snprintf(value,sizeof value,"900:901:%u:bool:r",100U+required[i])>0);set(m,key,value);
        assert(snprintf(key,sizeof key,"runtime_route.checkout.condition_all.%u",100U+required[i])>0);set(m,key,"true");
    }
    sandbox3d_project_routes* routes=NULL;
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_SUCCESS&&routes);
    const sandbox3d_runtime_route* route=&routes->routes[0];
    const sandbox3d_runtime_scene* source=&routes->scenes[route->source];
    assert(route->required_true_count==13U);
    henka_script_state_store* store=NULL;assert(henka_script_state_store_create(&store)==HENKA_SUCCESS);
    const henka_script_state_identity domain={900U,901U};
    const henka_script_state_value paid={HENKA_SCRIPT_STATE_VALUE_I32,{.i32=-7}};
    const henka_script_state_value yes={HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}};
    const henka_script_state_value no={HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=false}};
    bool allowed=true;
    assert(henka_script_state_store_set(store,domain,17U,paid)==HENKA_SUCCESS);
    for(size_t i=0;i<sizeof required/sizeof required[0];++i)
    {
        assert(sandbox3d_project_route_project_allowed(route,source,true,store,&allowed)==HENKA_SUCCESS&&!allowed);
        assert(henka_script_state_store_set(store,domain,100U+required[i],yes)==HENKA_SUCCESS);
    }
    assert(sandbox3d_project_route_project_allowed(route,source,true,store,&allowed)==HENKA_SUCCESS&&allowed);
    for(size_t i=0;i<sizeof required/sizeof required[0];++i)
    {
        assert(henka_script_state_store_set(store,domain,100U+required[i],no)==HENKA_SUCCESS);
        assert(sandbox3d_project_route_project_allowed(route,source,true,store,&allowed)==HENKA_SUCCESS&&!allowed);
        assert(henka_script_state_store_set(store,domain,100U+required[i],yes)==HENKA_SUCCESS);
    }
    assert(sandbox3d_project_route_project_allowed(route,source,true,store,&allowed)==HENKA_SUCCESS&&allowed);
    assert(henka_script_state_store_set(store,domain,17U,(henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=0}})==HENKA_SUCCESS);
    assert(sandbox3d_project_route_project_allowed(route,source,true,store,&allowed)==HENKA_SUCCESS&&!allowed);
    henka_script_state_store_destroy(store);sandbox3d_project_routes_destroy(routes);routes=NULL;
    set(m,"runtime_route.checkout.condition_all.101","false");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    set(m,"runtime_route.checkout.condition_all.101","true");
    set(m,"runtime_route.checkout.condition_all.0101","true");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    assert(henka_settings_remove(m,"runtime_route.checkout.condition_all.0101")==HENKA_SUCCESS);
    set(m,"runtime_route.checkout.condition_all.103","true"); /* optional but undeclared */
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    assert(henka_settings_remove(m,"runtime_route.checkout.condition_all.103")==HENKA_SUCCESS);
    set(m,"runtime_scene.shop.project_state.1.2.101","900:901:102:bool:r"); /* alias */
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    set(m,"runtime_scene.shop.project_state.1.2.101","900:901:101:bool:r");
    set(m,"runtime_route.checkout.condition_scope","scene");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    henka_settings_destroy(m);
    puts("REQUIRED-ROUTE-STATE-PASS");
}

/* A route commitment has two explicit, separately owned Boolean grants.
 * A missing clue is not a route denial; it records a hidden cutoff. */
static void route_cutoff_test(const char* root)
{
    henka_settings* m=manifest();
    set(m,"project_state_enabled","true");
    set(m,"runtime_route.checkout.condition_object","1");
    set(m,"runtime_route.checkout.condition_behavior","2");
    set(m,"runtime_route.checkout.condition_key","5");
    set(m,"runtime_route.checkout.condition_scope","project");
    set(m,"runtime_scene.shop.project_state.1.2.5","900:901:17:i32:rw");
    set(m,"runtime_scene.shop.project_state.1.2.731","900:901:731:bool:r");
    set(m,"runtime_scene.shop.project_state.1.2.641","900:901:641:bool:r");
    set(m,"runtime_scene.shop.project_state.1.2.732","900:901:732:bool:r");
    set(m,"runtime_scene.shop.project_state.1.2.642","900:901:642:bool:r");
    set(m,"runtime_route.checkout.cutoff.641","731");
    set(m,"runtime_route.checkout.cutoff.642","732");
    sandbox3d_project_routes* routes=NULL;
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_SUCCESS&&routes);
    const sandbox3d_runtime_route* route=&routes->routes[0];
    const sandbox3d_runtime_scene* source=&routes->scenes[route->source];
    assert(route->cutoff_count==2U);
    henka_script_state_store* store=NULL;assert(henka_script_state_store_create(&store)==HENKA_SUCCESS);
    const henka_script_state_identity domain={900U,901U};
    const henka_script_state_value paid={HENKA_SCRIPT_STATE_VALUE_I32,{.i32=-7}};
    const henka_script_state_value yes={HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}};
    const henka_script_state_value no={HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=false}};
    henka_script_state_value observed={0};bool present=false;
    assert(sandbox3d_project_route_apply_cutoffs(route,source,store)==HENKA_ERROR_INVALID_STATE);
    assert(henka_script_state_store_get_count(store)==0U);
    assert(henka_script_state_store_set(store,domain,17U,paid)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(store,domain,732U,yes)==HENKA_SUCCESS);
    assert(sandbox3d_project_route_apply_cutoffs(route,source,store)==HENKA_SUCCESS);
    assert(henka_script_state_store_get(store,domain,641U,&observed,&present)==HENKA_SUCCESS&&present&&observed.as.boolean);
    assert(henka_script_state_store_get(store,domain,642U,&observed,&present)==HENKA_SUCCESS&&present&&!observed.as.boolean);
    /* Later changes cannot reopen a locked path or retroactively close an
       earlier eligible path. Values remain independent and sticky. */
    assert(henka_script_state_store_set(store,domain,731U,yes)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(store,domain,732U,no)==HENKA_SUCCESS);
    assert(sandbox3d_project_route_apply_cutoffs(route,source,store)==HENKA_SUCCESS);
    assert(henka_script_state_store_get(store,domain,641U,&observed,&present)==HENKA_SUCCESS&&present&&observed.as.boolean);
    assert(henka_script_state_store_get(store,domain,642U,&observed,&present)==HENKA_SUCCESS&&present&&!observed.as.boolean);
    assert(henka_script_state_store_save_file(store,root,"cutoffs.state")==HENKA_SUCCESS);
    henka_script_state_store* restored=NULL;
    assert(henka_script_state_store_create(&restored)==HENKA_SUCCESS);
    assert(henka_script_state_store_load_file(restored,root,"cutoffs.state")==HENKA_SUCCESS);
    assert(henka_script_state_store_get(restored,domain,641U,&observed,&present)==HENKA_SUCCESS&&present&&observed.as.boolean);
    assert(henka_script_state_store_get(restored,domain,642U,&observed,&present)==HENKA_SUCCESS&&present&&!observed.as.boolean);
    henka_script_state_store_destroy(restored);
    char save_path[160];assert(snprintf(save_path,sizeof save_path,"%s/cutoffs.state",root)>0);assert(remove(save_path)==0);
    /* Wrong type in the second rule rolls back the first staged write. */
    henka_script_state_store_clear(store);
    assert(henka_script_state_store_set(store,domain,17U,paid)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(store,domain,732U,paid)==HENKA_SUCCESS);
    assert(sandbox3d_project_route_apply_cutoffs(route,source,store)==HENKA_ERROR_INVALID_STATE);
    assert(henka_script_state_store_get_count(store)==2U);
    assert(henka_script_state_store_get(store,domain,641U,&observed,&present)==HENKA_SUCCESS&&!present);
    henka_script_state_store_destroy(store);sandbox3d_project_routes_destroy(routes);routes=NULL;
    set(m,"runtime_scene.shop.project_state.1.2.641","900:901:641:bool:rw");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    set(m,"runtime_scene.shop.project_state.1.2.641","900:901:641:bool:r");
    set(m,"runtime_scene.shop.project_state.1.2.642","900:901:641:bool:r");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    set(m,"runtime_scene.shop.project_state.1.2.642","900:901:642:bool:r");
    set(m,"runtime_route.checkout.cutoff.0642","731");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    assert(henka_settings_remove(m,"runtime_route.checkout.cutoff.0642")==HENKA_SUCCESS);
    set(m,"runtime_route.checkout.cutoff.642","641");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    set(m,"runtime_route.checkout.cutoff.642","732");
    set(m,"runtime_route.checkout.cutoff.642","642");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    set(m,"runtime_route.checkout.cutoff.642","999");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    set(m,"runtime_route.checkout.cutoff.642","732");
    set(m,"runtime_scene.shop.hud.spoiler.identity","900:901:641");
    set(m,"runtime_scene.shop.hud.spoiler.type","bool");
    set(m,"runtime_scene.shop.hud.spoiler.label","Hidden cutoff");
    set(m,"runtime_scene.shop.hud.spoiler.missing","Unknown");
    set(m,"runtime_scene.shop.hud.spoiler.true","Locked");
    set(m,"runtime_scene.shop.hud.spoiler.false","Open");
    assert(sandbox3d_project_routes_load(root,m,"shop.hscene",&routes)==HENKA_ERROR_INVALID_ARGUMENT&&!routes);
    henka_settings_destroy(m);
    puts("ROUTE-CUTOFF-MANIFEST-STATE-PERSISTENCE-PASS");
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
    henka_scene_document_object object=henka_scene_document_object_default();
    memcpy(object.name,"Inventory owner",sizeof("Inventory owner"));
    henka_scene_document_id owner=0U;
    assert(henka_scene_document_add_object(doc,&object,&owner)==HENKA_SUCCESS && owner==1U);
    henka_scene_document_behavior behavior=henka_scene_document_behavior_default();
    behavior.language=HENKA_SCRIPT_LANGUAGE_LUA;
    memcpy(behavior.asset_path,"inventory.lua",sizeof("inventory.lua"));
    henka_scene_document_behavior_id behavior_id=0U;
    assert(henka_scene_document_add_behavior(doc,owner,&behavior,&behavior_id)==HENKA_SUCCESS && behavior_id==2U);
    henka_scene_document_id automatic_owner=0U,automatic_behavior=0U;
    memcpy(object.name,"Automatic owner",sizeof("Automatic owner"));
    assert(henka_scene_document_add_object(doc,&object,&automatic_owner)==HENKA_SUCCESS && automatic_owner==3U);
    assert(henka_scene_document_add_behavior(doc,automatic_owner,&behavior,&automatic_behavior)==HENKA_SUCCESS && automatic_behavior==4U);
    henka_scene_document_id timed_owner=0U,timed_behavior=0U,second_timed_owner=0U,second_timed_behavior=0U;
    memcpy(object.name,"Timed owner",sizeof("Timed owner"));
    assert(henka_scene_document_add_object(doc,&object,&timed_owner)==HENKA_SUCCESS && timed_owner==5U);
    assert(henka_scene_document_add_behavior(doc,timed_owner,&behavior,&timed_behavior)==HENKA_SUCCESS && timed_behavior==6U);
    memcpy(object.name,"Second timed owner",sizeof("Second timed owner"));
    assert(henka_scene_document_add_object(doc,&object,&second_timed_owner)==HENKA_SUCCESS && second_timed_owner==7U);
    assert(henka_scene_document_add_behavior(doc,second_timed_owner,&behavior,&second_timed_behavior)==HENKA_SUCCESS && second_timed_behavior==8U);
    henka_scene_document_object door=henka_scene_document_object_default();
    door.physics.enabled=true;door.physics.body_type=HENKA_PHYSICS_BODY_KINEMATIC;
    door.physics.shape=HENKA_PHYSICS_SHAPE_ORIENTED_BOX;door.physics.box_half_extents=(henka_vec3){.5f,1,.04f};
    door.interaction.enabled=true;door.interaction.max_distance=3;
    door.hinged_door=(henka_scene_document_hinged_door){true,{-.5f,0,-.04f},{0,1.57f,0},60};
    henka_scene_document_id door_id=0;
    assert(henka_scene_document_add_object(doc,&door,&door_id)==HENKA_SUCCESS&&door_id==9U);
    assert(henka_scene_document_save_file(doc,root,"shop.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(doc,root,"home.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(doc);
    billiards_manifest_test(root);
    air_hockey_manifest_test(root);
    foosball_manifest_test(root);
    screen_manifest_test(root);
    required_route_state_test(root);
    route_cutoff_test(root);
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
    henka_settings* project=manifest();
    set(project,"project_state_enabled","true");
    set(project,"runtime_scene.shop.project_state.1.2.5","900:901:17:i32:rw");
    set(project,"runtime_scene.home.project_state.1.2.7","900:901:17:i32:r");
    assert(sandbox3d_project_routes_load(root,project,"shop.hscene",&routes)==HENKA_SUCCESS && routes->project_state_enabled);
    source=sandbox3d_project_routes_find_scene(routes,"shop.hscene");
    destination=sandbox3d_project_routes_find_scene(routes,"home.hscene");
    assert(source->project_grant_count==1U && destination->project_grant_count==1U &&
        source->project_grants[0].write && !destination->project_grants[0].write &&
        source->project_grants[0].project.entity_id==900U && destination->project_grants[0].project_key==17U);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    henka_settings* native_door=manifest();
    set(native_door,"project_state_enabled","true");
    set(native_door,"runtime_scene.home.door_state.9","700:701:12");
    assert(sandbox3d_project_routes_load(root,native_door,"shop.hscene",&routes)==HENKA_SUCCESS&&routes);
    destination=sandbox3d_project_routes_find_scene(routes,"home.hscene");
    assert(destination->door_state_count==1U&&destination->door_states[0].door_id==9U);
    henka_script_state_store* door_state=NULL;
    assert(henka_script_state_store_create(&door_state)==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_validate_door_state(routes,door_state)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(door_state,(henka_script_state_identity){700,701},12,
        (henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_BOOL,.as.boolean=true})==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_validate_door_state(routes,door_state)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(door_state,(henka_script_state_identity){700,701},12,
        (henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_I32,.as.i32=1})==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_validate_door_state(routes,door_state)==HENKA_ERROR_INVALID_STATE);
    henka_script_state_store_destroy(door_state);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    set(native_door,"runtime_scene.shop.project_state.1.2.5","700:701:12:bool:r");
    assert(sandbox3d_project_routes_load(root,native_door,"shop.hscene",&routes)==HENKA_SUCCESS&&routes);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    set(native_door,"runtime_scene.shop.project_state.1.2.5","700:701:12:bool:rw");
    assert(sandbox3d_project_routes_load(root,native_door,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    set(native_door,"runtime_scene.shop.project_state.1.2.5","700:701:12:i32:r");
    assert(sandbox3d_project_routes_load(root,native_door,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    assert(henka_settings_remove(native_door,"runtime_scene.shop.project_state.1.2.5")==HENKA_SUCCESS);
    set(native_door,"runtime_scene.shop.door_state.9","700:701:12");
    assert(sandbox3d_project_routes_load(root,native_door,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    assert(henka_settings_remove(native_door,"runtime_scene.shop.door_state.9")==HENKA_SUCCESS);
    set(native_door,"runtime_scene.home.door_state.1","800:801:12");
    assert(sandbox3d_project_routes_load(root,native_door,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    assert(henka_settings_remove(native_door,"runtime_scene.home.door_state.1")==HENKA_SUCCESS);
    set(native_door,"runtime_scene.home.door_state.09","800:801:13");
    assert(sandbox3d_project_routes_load(root,native_door,"shop.hscene",&routes)!=HENKA_SUCCESS&&!routes);
    henka_settings_destroy(native_door);
    const char* grant_key="runtime_scene.home.project_state.1.2.7";
    set(project,grant_key,"900:901:17:bool:r"); /* same domain key, conflicting type */
    assert(sandbox3d_project_routes_load(root,project,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(project,grant_key,"900:901:17:i32:r");
    assert(henka_settings_remove(project,"project_state_enabled")==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,project,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(project,"project_state_enabled","true");
    assert(henka_settings_remove(project,grant_key)==HENKA_SUCCESS);
    set(project,"runtime_scene.home.project_state.9.2.7","900:901:17:i32:r"); /* unbound owner */
    assert(sandbox3d_project_routes_load(root,project,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(project,"runtime_scene.home.project_state.9.2.7")==HENKA_SUCCESS);
    set(project,"runtime_scene.home.project_state.01.2.7","900:901:17:i32:r"); /* alias */
    assert(sandbox3d_project_routes_load(root,project,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(project,"runtime_scene.home.project_state.01.2.7")==HENKA_SUCCESS);
    set(project,grant_key,"900:901:17:i32:write"); /* malformed direction */
    assert(sandbox3d_project_routes_load(root,project,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    henka_settings_destroy(project);
    henka_settings* travel=manifest();
    set(travel,"project_state_enabled","true");
    set(travel,"runtime_scene.shop.project_state.1.2.5","900:901:17:i32:rw");
    set(travel,"runtime_route.checkout.condition_object","1");
    set(travel,"runtime_route.checkout.condition_behavior","2");
    set(travel,"runtime_route.checkout.condition_key","5");
    set(travel,"runtime_route.checkout.condition_scope","project");
    set(travel,"runtime_route.checkout.travel.key.1","2,1,1,2,0,0,0,linear");
    set(travel,"runtime_route.checkout.travel.key.0","0,1,1,0,0,0,0,ease");
    set(travel,"runtime_route.checkout.travel.entry_seconds","0.5");
    assert(sandbox3d_project_routes_load(root,travel,"shop.hscene",&routes)==HENKA_SUCCESS && routes);
    route=&routes->routes[0];source=&routes->scenes[route->source];
    assert(route->travel.project_condition && route->travel.key_count==2U &&
        route->travel.entry_declared && route->travel.entry_seconds==0.5);
    henka_script_state_store* route_state=NULL;
    assert(henka_script_state_store_create(&route_state)==HENKA_SUCCESS);
    bool allowed=true;
    assert(sandbox3d_route_travel_project_condition(&route->travel,true,source->project_grants,
        source->project_grant_count,route_state,route->condition_identity,route->condition_key,
        route->condition_value,&allowed)==HENKA_SUCCESS && !allowed);
    const henka_script_state_identity domain={900U,901U};
    const henka_script_state_value paid={HENKA_SCRIPT_STATE_VALUE_I32,{.i32=-7}};
    assert(henka_script_state_store_set(route_state,domain,17U,paid)==HENKA_SUCCESS);
    assert(sandbox3d_route_travel_project_condition(&route->travel,true,source->project_grants,
        source->project_grant_count,route_state,route->condition_identity,route->condition_key,
        route->condition_value,&allowed)==HENKA_SUCCESS && allowed);
    assert(sandbox3d_route_travel_project_condition(&route->travel,true,NULL,0U,
        route_state,route->condition_identity,route->condition_key,route->condition_value,&allowed)!=HENKA_SUCCESS && !allowed);
    henka_script_state_store_destroy(route_state);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    static const struct {const char* key;const char* invalid;const char* valid;} bad_travel[]={
        {"runtime_route.checkout.condition_scope","global","project"},
        {"runtime_route.checkout.condition_key","6","5"},
        {"runtime_route.checkout.condition_behavior","4","2"},
        {"runtime_scene.shop.project_state.1.2.5","900:901:17:bool:r","900:901:17:i32:rw"},
        {"runtime_route.checkout.travel.key.1","0,1,1,2,0,0,0,linear","2,1,1,2,0,0,0,linear"},
        {"runtime_route.checkout.travel.key.1","2,1,1,0,0,0,0,linear","2,1,1,2,0,0,0,linear"},
        {"runtime_route.checkout.travel.entry_seconds","0","0.5"}};
    for(size_t i=0U;i<sizeof(bad_travel)/sizeof(bad_travel[0]);++i)
    {
        set(travel,bad_travel[i].key,bad_travel[i].invalid);
        assert(sandbox3d_project_routes_load(root,travel,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
        set(travel,bad_travel[i].key,bad_travel[i].valid);
    }
    set(travel,"runtime_route.checkout.travel.key.02","3,1,1,3,0,0,0,ease");
    assert(sandbox3d_project_routes_load(root,travel,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(travel,"runtime_route.checkout.travel.key.02")==HENKA_SUCCESS);
    assert(henka_settings_remove(travel,"runtime_scene.shop.project_state.1.2.5")==HENKA_SUCCESS);
    set(travel,"runtime_scene.home.project_state.1.2.5","900:901:17:i32:rw");
    assert(sandbox3d_project_routes_load(root,travel,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(travel,"runtime_scene.shop.project_state.1.2.5","900:901:17:i32:rw");
    const size_t travel_allocations=henka_memory_get_allocation_count();
    bool travel_loaded=false;
    for(size_t i=0U;i<512U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=sandbox3d_project_routes_load(root,travel,"shop.hscene",&routes);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS){assert(routes);travel_loaded=true;break;}
        assert(!routes && henka_memory_get_allocation_count()==travel_allocations);
    }
    assert(travel_loaded);sandbox3d_project_routes_destroy(routes);routes=NULL;
    henka_settings_destroy(travel);
    henka_settings* single_scene=NULL;
    assert(henka_settings_create(&single_scene)==HENKA_SUCCESS);
    set(single_scene,"schema_version","1");set(single_scene,"startup_scene","shop.hscene");
    set(single_scene,"player_mode","controller");set(single_scene,"player_controller_id","1");
    set(single_scene,"player_eye_height","0.6");set(single_scene,"runtime_scene.shop.path","shop.hscene");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(single_scene,"project_state_enabled","true");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(single_scene,"runtime_scene.shop.project_state.1.2.5","900:901:17:i32:rw");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)==HENKA_SUCCESS &&
        routes->project_state_enabled && routes->scene_count==1U && routes->route_count==0U && routes->startup==0U &&
        routes->scenes[0].hud_count==0U);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    set(single_scene,"runtime_scene.shop.project_state.1.2.6","900:901:18:bool:rw");
    set(single_scene,"runtime_scene.shop.hud.02-owned.label","Blue enamel owned");
    set(single_scene,"runtime_scene.shop.hud.02-owned.identity","900:901:17");
    set(single_scene,"runtime_scene.shop.hud.02-owned.missing","0");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes); /* no type */
    set(single_scene,"runtime_scene.shop.hud.02-owned.type","i32");
    set(single_scene,"runtime_scene.shop.hud.01-cart.label","Cart");
    set(single_scene,"runtime_scene.shop.hud.01-cart.identity","900:901:18");
    set(single_scene,"runtime_scene.shop.hud.01-cart.type","bool");
    set(single_scene,"runtime_scene.shop.hud.01-cart.missing","Not selected");
    set(single_scene,"runtime_scene.shop.hud.01-cart.true","Selected");
    set(single_scene,"runtime_scene.shop.hud.01-cart.false","Not selected");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)==HENKA_SUCCESS &&
        routes->scenes[0].hud_count==2U && !strcmp(routes->scenes[0].hud[0].token,"01-cart") &&
        !strcmp(routes->scenes[0].hud[1].token,"02-owned") && routes->scenes[0].hud[1].key==17U);
    persistent_hud_width_test(&routes->scenes[0]);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    /* A real project-state notice is an edge-triggered presentation, not
       a duplicate persistent achievement variable. A restored true is quiet. */
    set(single_scene,"runtime_scene.shop.hud.01-cart.presentation","notice");
    set(single_scene,"runtime_scene.shop.hud.02-owned.presentation","notice");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(single_scene,"runtime_scene.shop.hud.02-owned.presentation")==HENKA_SUCCESS);
    set(single_scene,"runtime_scene.shop.hud.01-cart.presentation","unsupported");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(single_scene,"runtime_scene.shop.hud.01-cart.presentation","notice");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)==HENKA_SUCCESS && routes);
    assert(routes->scenes[0].hud[0].edge_notice && !routes->scenes[0].hud[1].edge_notice);
    henka_script_state_store* notice_state=NULL;
    assert(henka_script_state_store_create(&notice_state)==HENKA_SUCCESS);
    sandbox3d_project_hud_runtime display={0};
    const henka_script_state_identity notice_identity={900U,901U};
    const sandbox3d_runtime_scene* notice_scene=&routes->scenes[0];
    assert(sandbox3d_project_hud_prepare(&display,notice_scene,notice_state)==HENKA_SUCCESS &&
        display.row_count==1U && !display.observations[0].notice_pending);
    assert(henka_script_state_store_set(notice_state,notice_identity,18U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}})==HENKA_SUCCESS);
    assert(sandbox3d_project_hud_prepare(&display,notice_scene,notice_state)==HENKA_SUCCESS &&
        display.row_count==2U && display.observations[0].notice_pending &&
        !strcmp(display.rows[0].value,"Selected"));
    sandbox3d_project_hud_report(&display,false,false);
    sandbox3d_project_hud_advance(&display,10.0,false);
    assert(display.observations[0].notice_pending && !display.observations[0].notice_logged);
    sandbox3d_project_hud_report(&display,true,false);
    assert(!display.observations[0].notice_logged); /* no claim before next rendered frame */
    sandbox3d_project_hud_advance(&display,0.25,false);
    assert(display.observations[0].notice_logged && display.observations[0].notice_pending);
    /* Hidden/modal viewing time does not count. */
    sandbox3d_project_hud_report(&display,false,false);
    sandbox3d_project_hud_advance(&display,10.0,false);
    assert(display.observations[0].notice_pending);
    sandbox3d_project_hud_report(&display,true,false);
    sandbox3d_project_hud_advance(&display,5.0,false);
    assert(sandbox3d_project_hud_prepare(&display,notice_scene,notice_state)==HENKA_SUCCESS &&
        display.row_count==1U && !display.observations[0].notice_pending);
    sandbox3d_project_hud_release(&display);
    assert(sandbox3d_project_hud_prepare(&display,notice_scene,notice_state)==HENKA_SUCCESS &&
        display.row_count==1U && !display.observations[0].notice_pending);
    sandbox3d_project_hud_release(&display);
    henka_script_state_store_destroy(notice_state);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    assert(henka_settings_remove(single_scene,"runtime_scene.shop.hud.01-cart.presentation")==HENKA_SUCCESS);
    puts("Read-only state notice edge, render receipt, hidden time, and restored-state suppression PASS");
    static const struct {const char* key;const char* invalid;const char* valid;} bad_hud[]={
        {"runtime_scene.shop.hud.02-owned.label"," ","Blue enamel owned"},
        {"runtime_scene.shop.hud.02-owned.label","\xc0\xaf","Blue enamel owned"},
        {"runtime_scene.shop.hud.02-owned.label","A\xe2\x80\xa8" "B","Blue enamel owned"},
        {"runtime_scene.shop.hud.02-owned.label","A\xc2\x85" "B","Blue enamel owned"},
        {"runtime_scene.shop.hud.02-owned.identity","0900:901:17","900:901:17"},
        {"runtime_scene.shop.hud.02-owned.identity","900:901:99","900:901:17"},
        {"runtime_scene.shop.hud.02-owned.type","float","i32"},
        {"runtime_scene.shop.hud.01-cart.true","Not selected","Selected"},
        {"runtime_scene.shop.hud.01-cart.type","i32","bool"}};
    /* The shared settings boundary itself rejects embedded line controls. */
    assert(henka_settings_set_string(single_scene,"runtime_scene.shop.hud.02-owned.label","A\nB")==HENKA_ERROR_INVALID_ARGUMENT);
    for (size_t i=0U;i<sizeof(bad_hud)/sizeof(bad_hud[0]);++i)
    {
        set(single_scene,bad_hud[i].key,bad_hud[i].invalid);
        assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
        set(single_scene,bad_hud[i].key,bad_hud[i].valid);
    }
    set(single_scene,"runtime_scene.shop.hud.03-other.label","Duplicate");
    set(single_scene,"runtime_scene.shop.hud.03-other.type","i32");
    set(single_scene,"runtime_scene.shop.hud.03-other.identity","900:901:17");
    set(single_scene,"runtime_scene.shop.hud.03-other.missing","0");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(single_scene,"runtime_scene.shop.hud.03-other.label")==HENKA_SUCCESS);
    assert(henka_settings_remove(single_scene,"runtime_scene.shop.hud.03-other.type")==HENKA_SUCCESS);
    assert(henka_settings_remove(single_scene,"runtime_scene.shop.hud.03-other.identity")==HENKA_SUCCESS);
    assert(henka_settings_remove(single_scene,"runtime_scene.shop.hud.03-other.missing")==HENKA_SUCCESS);
    assert(henka_settings_remove(single_scene,"project_state_enabled")==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(single_scene,"project_state_enabled","true");
    set(single_scene,"runtime_scene.shop.path","home.hscene");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(single_scene,"runtime_scene.shop.path","shop.hscene");
    set(single_scene,"runtime_scene.home.path","home.hscene");
    set(single_scene,"runtime_scene.home.player_mode","controller");
    set(single_scene,"runtime_scene.home.player_controller_id","2");
    set(single_scene,"runtime_scene.home.player_eye_height","0.6");
    assert(sandbox3d_project_routes_load(root,single_scene,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    henka_settings* automatic=manifest();
    set(automatic,"project_state_enabled","true");
    set(automatic,"runtime_scene.shop.project_state.3.4.6","990:991:1:bool:r");
    set(automatic,"runtime_scene.shop.project_state.3.4.7","990:991:2:bool:r");
    set(automatic,"runtime_scene.shop.project_state.3.4.8","990:991:3:bool:r");
    set(automatic,"runtime_scene.shop.automatic_dialogue.owner","3");
    set(automatic,"runtime_scene.shop.automatic_dialogue.behavior","4");
    set(automatic,"runtime_scene.shop.automatic_dialogue.graph","automatic.hdlg");
    set(automatic,"runtime_scene.shop.automatic_dialogue.threshold","2");
    set(automatic,"runtime_scene.shop.automatic_dialogue.once_key","8");
    set(automatic,"runtime_scene.shop.automatic_dialogue.condition.6","true");
    set(automatic,"runtime_scene.shop.automatic_dialogue.condition.7","true");
    set(automatic,"runtime_scene.shop.automatic_dialogue.dispatch_started","true");
    const henka_dialogue_choice auto_choices[]={{1U,"End",0U}};
    const henka_dialogue_node auto_nodes[]={{1U,"Guide","Automatic",auto_choices,1U}};
    const henka_dialogue_graph auto_graph={1U,1U,auto_nodes,1U};
    assert(henka_dialogue_asset_save_file(&auto_graph,root,"automatic.hdlg")==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)==HENKA_SUCCESS && routes);
    source=sandbox3d_project_routes_find_scene(routes,"shop.hscene");
    assert(source->automatic_dialogue_declared && source->automatic_dialogue.threshold==2U &&
        source->automatic_dialogue.condition_count==2U && source->automatic_dialogue.dispatch_started &&
        source->automatic_dialogue.requester.entity_id==3U && source->automatic_dialogue.once_key==8U);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    static const struct {const char* key,*bad,*good;} bad_auto[]={
        {"runtime_scene.shop.automatic_dialogue.owner","1","3"},
        {"runtime_scene.shop.automatic_dialogue.owner","03","3"},
        {"runtime_scene.shop.automatic_dialogue.behavior","2","4"},
        {"runtime_scene.shop.automatic_dialogue.threshold","3","2"},
        {"runtime_scene.shop.automatic_dialogue.threshold","0","2"},
        {"runtime_scene.shop.automatic_dialogue.once_key","6","8"},
        {"runtime_scene.shop.automatic_dialogue.graph","../automatic.hdlg","automatic.hdlg"},
        {"runtime_scene.shop.automatic_dialogue.graph","missing.hdlg","automatic.hdlg"},
        {"runtime_scene.shop.automatic_dialogue.condition.6","false","true"},
        {"runtime_scene.shop.automatic_dialogue.dispatch_started","yes","true"},
        {"runtime_scene.shop.project_state.3.4.7","990:991:1:bool:r","990:991:2:bool:r"},
        {"runtime_scene.shop.project_state.3.4.8","990:991:3:bool:rw","990:991:3:bool:r"},
        {"runtime_scene.shop.project_state.3.4.8","990:991:3:i32:r","990:991:3:bool:r"}};
    for(size_t i=0U;i<sizeof(bad_auto)/sizeof(bad_auto[0]);++i)
    {
        set(automatic,bad_auto[i].key,bad_auto[i].bad);
        assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
        set(automatic,bad_auto[i].key,bad_auto[i].good);
    }
    set(automatic,"runtime_scene.home.project_state.1.2.7","990:991:3:bool:r");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(automatic,"runtime_scene.home.project_state.1.2.7")==HENKA_SUCCESS);
    set(automatic,"dialogue.3","automatic.hdlg");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(automatic,"dialogue.3")==HENKA_SUCCESS);
    set(automatic,"runtime_scene.shop.automatic_dialogue.condition.06","true");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(automatic,"runtime_scene.shop.automatic_dialogue.condition.06")==HENKA_SUCCESS);
    set(automatic,"runtime_scene.shop.hud.once.label","Once");
    set(automatic,"runtime_scene.shop.hud.once.identity","990:991:3");
    set(automatic,"runtime_scene.shop.hud.once.type","bool");
    set(automatic,"runtime_scene.shop.hud.once.true","True");
    set(automatic,"runtime_scene.shop.hud.once.false","False");
    set(automatic,"runtime_scene.shop.hud.once.missing","Missing");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(automatic,"runtime_scene.shop.hud.once.identity","990:991:1"); /* explicit condition HUD allowed */
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)==HENKA_SUCCESS && routes);
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    const size_t auto_allocations=henka_memory_get_allocation_count();
    bool auto_loaded=false;
    for(size_t i=0U;i<512U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS){assert(routes);auto_loaded=true;break;}
        assert(!routes && henka_memory_get_allocation_count()==auto_allocations);
    }
    assert(auto_loaded);sandbox3d_project_routes_destroy(routes);routes=NULL;
    set(automatic,"runtime_scene.shop.project_state.3.4.9","990:991:4:i32:r");
    set(automatic,"runtime_scene.shop.choice.3.1.1.graph_id","1");
    set(automatic,"runtime_scene.shop.choice.3.1.1.behavior","4");
    set(automatic,"runtime_scene.shop.choice.3.1.1.bool.6","true");
    set(automatic,"runtime_scene.shop.choice.3.1.1.bool.7","false");
    set(automatic,"runtime_scene.shop.choice.3.1.1.threshold","1");
    set(automatic,"runtime_scene.shop.choice.3.1.1.i32.9.ge","2");
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum.6","5");
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum.7","6");
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum_compare","le");
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum_budget_key","9");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)==HENKA_SUCCESS && routes);
    source=sandbox3d_project_routes_find_scene(routes,"shop.hscene");
    assert(sandbox3d_project_scene_has_choice_rules(source,3U));
    henka_script_state_store* choice_state=NULL;
    assert(henka_script_state_store_create(&choice_state)==HENKA_SUCCESS);
    bool available=true;
    assert(sandbox3d_project_scene_choice_available(source,choice_state,3U,1U,1U,1U,&available)==HENKA_SUCCESS && !available);
    const henka_script_state_identity identity={990U,991U};
    assert(henka_script_state_store_set(choice_state,identity,4U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=5}})==HENKA_SUCCESS);
    assert(henka_script_state_store_set(choice_state,identity,1U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}})==HENKA_SUCCESS);
    assert(sandbox3d_project_scene_choice_available(source,choice_state,3U,1U,1U,1U,&available)==HENKA_SUCCESS && available);
    assert(henka_script_state_store_set(choice_state,identity,2U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}})==HENKA_SUCCESS);
    assert(sandbox3d_project_scene_choice_available(source,choice_state,3U,1U,1U,1U,&available)==HENKA_SUCCESS && !available);
    assert(henka_script_state_store_set(choice_state,identity,4U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=11}})==HENKA_SUCCESS);
    assert(sandbox3d_project_scene_choice_available(source,choice_state,3U,1U,1U,1U,&available)==HENKA_SUCCESS && available);
    assert(henka_script_state_store_set(choice_state,identity,4U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}})==HENKA_SUCCESS);
    assert(sandbox3d_project_scene_choice_available(source,choice_state,3U,1U,1U,1U,&available)==HENKA_ERROR_INVALID_STATE && !available);
    assert(sandbox3d_project_scene_choice_available(source,choice_state,3U,2U,1U,1U,&available)==HENKA_ERROR_INVALID_ARGUMENT && !available);
    assert(sandbox3d_project_scene_choice_available(source,choice_state,3U,1U,1U,2U,&available)==HENKA_SUCCESS && available);
    sandbox3d_project_routes_destroy(routes);routes=NULL;henka_script_state_store_destroy(choice_state);choice_state=NULL;
    static const struct {const char* key,*bad,*good;} bad_choices[]={
        {"runtime_scene.shop.choice.3.1.1.graph_id","2","1"},
        {"runtime_scene.shop.choice.3.1.1.behavior","2","4"},
        {"runtime_scene.shop.choice.3.1.1.threshold","3","1"},
        {"runtime_scene.shop.choice.3.1.1.sum_compare","bad","le"},
        {"runtime_scene.shop.choice.3.1.1.sum.6","-1","5"},
        {"runtime_scene.shop.choice.3.1.1.sum_budget_key","6","9"},
        {"runtime_scene.shop.choice.3.1.1.sum_budget_key","8","9"},
        {"runtime_scene.shop.project_state.3.4.9","990:991:4:bool:r","990:991:4:i32:r"}};
    for(size_t i=0U;i<sizeof(bad_choices)/sizeof(bad_choices[0]);++i)
    {
        set(automatic,bad_choices[i].key,bad_choices[i].bad);
        assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
        set(automatic,bad_choices[i].key,bad_choices[i].good);
    }
    set(automatic,"runtime_scene.shop.choice.3.1.1.bool.8","true");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(automatic,"runtime_scene.shop.choice.3.1.1.bool.8")==HENKA_SUCCESS);
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum_budget","5");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(automatic,"runtime_scene.shop.choice.3.1.1.sum_budget_key")==HENKA_SUCCESS);
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum.6","2147483647");
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum.7","2147483647");
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum_budget","2147483647");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)==HENKA_SUCCESS && routes);
    source=sandbox3d_project_routes_find_scene(routes,"shop.hscene");
    assert(henka_script_state_store_create(&choice_state)==HENKA_SUCCESS);
    for(uint32_t k=1U;k<=2U;++k)
        assert(henka_script_state_store_set(choice_state,identity,k,
            (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}})==HENKA_SUCCESS);
    assert(henka_script_state_store_set(choice_state,identity,4U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=INT32_MAX}})==HENKA_SUCCESS);
    assert(sandbox3d_project_scene_choice_available(source,choice_state,3U,1U,1U,1U,&available)==HENKA_SUCCESS && !available);
    henka_script_state_store_destroy(choice_state);choice_state=NULL;
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    const size_t choice_allocations=henka_memory_get_allocation_count();
    bool choice_loaded=false;
    for(size_t i=0U;i<512U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS){assert(routes);choice_loaded=true;break;}
        assert(!routes && henka_memory_get_allocation_count()==choice_allocations);
    }
    assert(choice_loaded);sandbox3d_project_routes_destroy(routes);routes=NULL;
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum.6","500");
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum.7","625");
    assert(henka_settings_remove(automatic,"runtime_scene.shop.choice.3.1.1.sum_budget")==HENKA_SUCCESS);
    set(automatic,"runtime_scene.shop.choice.3.1.1.sum_budget_key","9");
    set(automatic,"runtime_scene.shop.summary.3.1.1.title","Selection");
    set(automatic,"runtime_scene.shop.summary.3.1.1.format","cents");
    set(automatic,"runtime_scene.shop.summary.3.1.1.prefix","$");
    set(automatic,"runtime_scene.shop.summary.3.1.1.total_label","Total");
    set(automatic,"runtime_scene.shop.summary.3.1.1.budget_label","Available");
    set(automatic,"runtime_scene.shop.summary.3.1.1.term.7","Second item");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(automatic,"runtime_scene.shop.summary.3.1.1.term.6","First item");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)==HENKA_SUCCESS && routes);
    source=sandbox3d_project_routes_find_scene(routes,"shop.hscene");
    const sandbox3d_dialogue_summary* summary=sandbox3d_project_scene_find_summary(source,3U,1U,1U);
    assert(summary && summary->label_count==2U && summary->cents &&
        !sandbox3d_project_scene_find_summary(source,3U,2U,1U));
    assert(henka_script_state_store_create(&choice_state)==HENKA_SUCCESS);
    sandbox3d_project_dialogue_summary_runtime presentation={0};
    assert(sandbox3d_project_dialogue_summary_prepare(&presentation,source,choice_state,summary)==HENKA_ERROR_INVALID_STATE);
    assert(!presentation.view.available && presentation.view.row_count==0U && !presentation.view.rows);
    const uint64_t missing_revision=presentation.view.revision;
    assert(henka_script_state_store_set(choice_state,identity,4U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=-123}})==HENKA_SUCCESS);
    assert(sandbox3d_project_dialogue_summary_prepare(&presentation,source,choice_state,summary)==HENKA_SUCCESS &&
        presentation.view.available && presentation.view.revision>missing_revision && presentation.view.row_count==2U);
    assert(!strcmp(presentation.view.rows[0].value,"0.00") && !strcmp(presentation.view.rows[1].value,"-1.23"));
    assert(henka_script_state_store_set(choice_state,identity,1U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}})==HENKA_SUCCESS);
    assert(sandbox3d_project_dialogue_summary_prepare(&presentation,source,choice_state,summary)==HENKA_SUCCESS &&
        presentation.view.row_count==3U && !strcmp(presentation.view.rows[0].label,"First item") &&
        !strcmp(presentation.view.rows[0].value,"5.00") && !strcmp(presentation.view.rows[1].value,"5.00"));
    const uint64_t first_revision=presentation.view.revision;
    assert(sandbox3d_project_dialogue_summary_prepare(&presentation,source,choice_state,summary)==HENKA_SUCCESS &&
        presentation.view.revision==first_revision);
    assert(henka_script_state_store_set(choice_state,identity,1U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=false}})==HENKA_SUCCESS);
    assert(henka_script_state_store_set(choice_state,identity,2U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}})==HENKA_SUCCESS);
    assert(sandbox3d_project_dialogue_summary_prepare(&presentation,source,choice_state,summary)==HENKA_SUCCESS &&
        presentation.view.revision>first_revision && presentation.view.row_count==3U &&
        !strcmp(presentation.view.rows[0].label,"Second item") && !strcmp(presentation.view.rows[1].value,"6.25"));
    assert(henka_script_state_store_set(choice_state,identity,2U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=1}})==HENKA_SUCCESS);
    assert(sandbox3d_project_dialogue_summary_prepare(&presentation,source,choice_state,summary)==HENKA_ERROR_INVALID_STATE &&
        !presentation.view.available && !presentation.view.rows);
    char formatted[32];
    assert(sandbox3d_project_dialogue_summary_format(formatted,INT64_MIN,true)==HENKA_SUCCESS && !strcmp(formatted,"-92233720368547758.08"));
    assert(sandbox3d_project_dialogue_summary_format(formatted,INT64_MAX,false)==HENKA_SUCCESS && !strcmp(formatted,"9223372036854775807"));
    sandbox3d_project_dialogue_summary_release(&presentation);
    assert(henka_script_state_store_set(choice_state,identity,2U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}})==HENKA_SUCCESS);
    for(size_t i=0U;i<4U;++i)
    {
        const size_t allocations=henka_memory_get_allocation_count();
        henka_memory_test_fail_after(i);
        const henka_result result=sandbox3d_project_dialogue_summary_prepare(&presentation,source,choice_state,summary);
        henka_memory_test_disable_failures();
        assert(result==HENKA_ERROR_OUT_OF_MEMORY && !presentation.view.available && !presentation.view.rows);
        sandbox3d_project_dialogue_summary_release(&presentation);
        assert(henka_memory_get_allocation_count()==allocations);
    }
    assert(sandbox3d_project_dialogue_summary_prepare(&presentation,source,choice_state,summary)==HENKA_SUCCESS && presentation.view.available);
    sandbox3d_project_dialogue_summary_release(&presentation);
    henka_script_state_store_destroy(choice_state);choice_state=NULL;
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    set(automatic,"runtime_scene.shop.summary.3.1.1.term.6","Second item");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(automatic,"runtime_scene.shop.summary.3.1.1.term.6","First item");
    set(automatic,"runtime_scene.shop.summary.3.1.1.term.8","Hidden claim");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(automatic,"runtime_scene.shop.summary.3.1.1.term.8")==HENKA_SUCCESS);
    set(automatic,"runtime_scene.shop.summary.3.1.2.title","Conflicting summary");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(automatic,"runtime_scene.shop.summary.3.1.2.title")==HENKA_SUCCESS);
    set(automatic,"runtime_scene.shop.summary.3.1.1.format","float");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(automatic,"runtime_scene.shop.summary.3.1.1.format","integer");
    const size_t summary_allocations=henka_memory_get_allocation_count();
    bool summary_loaded=false;
    for(size_t i=0U;i<512U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS){assert(routes);summary_loaded=true;break;}
        assert(!routes && henka_memory_get_allocation_count()==summary_allocations);
    }
    assert(summary_loaded);sandbox3d_project_routes_destroy(routes);routes=NULL;
    set(automatic,"runtime_scene.shop.clock.identity","880:881:1");
    set(automatic,"runtime_scene.shop.project_state.5.6.1","880:882:1:bool:r");
    set(automatic,"runtime_scene.shop.project_state.7.8.1","880:882:2:bool:r");
    set(automatic,"runtime_scene.shop.automatic_event.later.owner","5");
    set(automatic,"runtime_scene.shop.automatic_event.later.behavior","6");
    set(automatic,"runtime_scene.shop.automatic_event.later.graph","automatic.hdlg");
    set(automatic,"runtime_scene.shop.automatic_event.later.once_key","1");
    set(automatic,"runtime_scene.shop.automatic_event.later.order","20");
    set(automatic,"runtime_scene.shop.automatic_event.later.after_ms","1000");
    set(automatic,"runtime_scene.shop.automatic_event.earlier.owner","7");
    set(automatic,"runtime_scene.shop.automatic_event.earlier.behavior","8");
    set(automatic,"runtime_scene.shop.automatic_event.earlier.graph","automatic.hdlg");
    set(automatic,"runtime_scene.shop.automatic_event.earlier.once_key","1");
    set(automatic,"runtime_scene.shop.automatic_event.earlier.order","10");
    set(automatic,"runtime_scene.shop.automatic_event.earlier.after_ms","1000");
    /* Original route fixture exit 5 now deliberately conflicts with named
     * owner 5. Reject, then use a different authored exit in this parser fixture. */
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(automatic,"runtime_route.checkout.exit_id","99");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)==HENKA_SUCCESS && routes);
    source=sandbox3d_project_routes_find_scene(routes,"shop.hscene");
    assert(source->clock_key==1U && source->clock_identity.entity_id==880U &&
        sandbox3d_project_scene_automatic_count(source)==3U);
    const henka_automatic_dialogue_trigger* timed=sandbox3d_project_scene_automatic_at(source,1U,NULL);
    assert(sandbox3d_project_scene_automatic_at(source,0U,NULL)->requester.entity_id==3U &&
        timed->requester.entity_id==7U && timed->after_nanoseconds==UINT64_C(1000000000) &&
        timed->clock_key==1U && sandbox3d_project_scene_automatic_at(source,2U,NULL)->requester.entity_id==5U);
    henka_script_state_store* clock_state=NULL;assert(henka_script_state_store_create(&clock_state)==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_validate_clock_state(routes,clock_state)==HENKA_SUCCESS);
    assert(henka_script_state_store_set_host_time_ns(clock_state,source->clock_identity,source->clock_key,42U)==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_validate_clock_state(routes,clock_state)==HENKA_SUCCESS);
    assert(henka_script_state_store_set_host_time_ns(clock_state,(henka_script_state_identity){1U,2U},9U,42U)==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_validate_clock_state(routes,clock_state)==HENKA_ERROR_INVALID_STATE);
    henka_script_state_store_destroy(clock_state);sandbox3d_project_routes_destroy(routes);routes=NULL;
    static const struct {const char* key,*bad,*good;} bad_timed[]={
        {"runtime_scene.shop.automatic_event.earlier.order","20","10"},
        {"runtime_scene.shop.automatic_event.earlier.order","0","10"},
        {"runtime_scene.shop.automatic_event.earlier.after_ms","0","1000"},
        {"runtime_scene.shop.automatic_event.earlier.after_ms","18446744073710","1000"},
        {"runtime_scene.shop.automatic_event.earlier.owner","5","7"},
        {"runtime_scene.shop.automatic_event.earlier.behavior","6","8"},
        {"runtime_scene.shop.automatic_event.earlier.once_key","2","1"},
        {"runtime_scene.shop.clock.identity","880:882:1","880:881:1"},
        {"runtime_scene.shop.clock.identity","0880:881:1","880:881:1"}};
    for(size_t i=0U;i<sizeof(bad_timed)/sizeof(bad_timed[0]);++i)
    {
        set(automatic,bad_timed[i].key,bad_timed[i].bad);
        assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
        set(automatic,bad_timed[i].key,bad_timed[i].good);
    }
    assert(henka_settings_remove(automatic,"runtime_scene.shop.clock.identity")==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    set(automatic,"runtime_scene.shop.clock.identity","880:881:1");
    set(automatic,"runtime_scene.home.clock.identity","880:881:1");
    assert(sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes)!=HENKA_SUCCESS && !routes);
    assert(henka_settings_remove(automatic,"runtime_scene.home.clock.identity")==HENKA_SUCCESS);
    const size_t timed_allocations=henka_memory_get_allocation_count();
    bool timed_loaded=false;
    for(size_t i=0U;i<512U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=sandbox3d_project_routes_load(root,automatic,"shop.hscene",&routes);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS){assert(routes);timed_loaded=true;break;}
        assert(!routes && henka_memory_get_allocation_count()==timed_allocations);
    }
    assert(timed_loaded);sandbox3d_project_routes_destroy(routes);routes=NULL;
    henka_settings_destroy(automatic);
    char auto_path[160];
    assert(snprintf(auto_path,sizeof(auto_path),"%s/automatic.hdlg",root)>0);
    assert(remove(auto_path)==0);
    henka_settings_destroy(single_scene);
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
