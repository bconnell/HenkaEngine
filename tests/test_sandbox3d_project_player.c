/* Exercise the actual project player callback with a real bounded SDL
 * audio output queue and native Play coordinator. No synthetic audio or
 * renderer results are substituted. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <errno.h>
#include <time.h>
#include "../engine/src/henka_internal.h"
#if defined(_WIN32)
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
#include <henka/engine.h>
#include <henka/camera.h>
#include <henka/input.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include <henka/dialogue_asset.h>
#include "../examples/sandbox3d/game_authoring.h"
#include "../examples/sandbox3d/audio_runtime.h"
#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

/* The production include borrows only the editor's standard input query and
 * sensitivity; this isolated test does not inject interaction inputs. */
static const float g_default_mouse_look_sensitivity = 0.0025f;
static bool sandbox3d_query_game_authoring_input(void* input, uint32_t action)
{
    return input && action > (uint32_t)HENKA_INPUT_ACTION_UNKNOWN &&
        action < (uint32_t)HENKA_INPUT_ACTION_COUNT &&
        henka_input_action_is_down(input, (henka_input_action)action);
}
static bool sandbox3d_automation_input_is_owned(void) { return false; }

#include "../examples/sandbox3d/project_player.inc"

static void wait_for_audio_device(void)
{
#if defined(_WIN32)
    Sleep(1000U);
#else
    const struct timespec delay={1,0};
    (void)nanosleep(&delay,NULL);
#endif
}

static FILE* owned_file(const char* path,const char* mode)
{
    FILE* file=NULL;
#if defined(_WIN32)
    if (fopen_s(&file,path,mode)!=0) return NULL;
#else
    file=fopen(path,mode);
#endif
    return file;
}
static void write_owned(const char* path,const char* contents)
{
    FILE* file=owned_file(path,"wbx");
    assert(file);
    assert(fwrite(contents,1,strlen(contents),file)==strlen(contents));
    assert(fclose(file)==0);
}
static size_t read_exact(const char* path,unsigned char* bytes,size_t capacity)
{
    FILE* file=owned_file(path,"rb");
    assert(file);
    const size_t count=fread(bytes,1,capacity,file);
    assert(count<capacity && feof(file) && !ferror(file));
    assert(fclose(file)==0);
    return count;
}
static void reset_fixture_input(henka_engine* engine)
{
    memset(engine->input.keys_pressed,0,sizeof(engine->input.keys_pressed));
    memset(engine->input.keys_released,0,sizeof(engine->input.keys_released));
    memset(engine->input.mouse_buttons_pressed,0,sizeof(engine->input.mouse_buttons_pressed));
    memset(engine->input.mouse_buttons_released,0,sizeof(engine->input.mouse_buttons_released));
    engine->input.mouse_delta=(henka_vec2){0};
}
static void fixture_event_frame(henka_engine* engine,sandbox3d_project_player* player,const char* action)
{
    reset_fixture_input(engine);
    if (action) assert(henka_input_automation_apply_event(&engine->input,action));
    sandbox3d_project_player_frame(engine,1.0/60.0,player);
    assert(player->result==HENKA_SUCCESS);
}
static void replace_owned_manifest(const char* path,const char* text)
{
    FILE* file=owned_file(path,"wb");
    assert(file && fwrite(text,1U,strlen(text),file)==strlen(text) && fclose(file)==0);
}

/* Explicit progress ownership is checked without touching an OS user's
 * real preference directory. The production resolver is tested separately. */
static void test_progress_lock_and_paths(void)
{
    char base[256], project[280], pref[280], nested[300], slot_path[340];
    for (unsigned i=0U;;++i)
    {
        (void)snprintf(base,sizeof(base),"progress-lock-%llu-%u",(unsigned long long)time(NULL),i);
#ifdef _WIN32
        const int made=_mkdir(base);
#else
        const int made=mkdir(base,0700);
#endif
        if (made==0) break;
        assert(errno==EEXIST && i<1000U);
    }
    (void)snprintf(project,sizeof(project),"%s/project",base);
    (void)snprintf(pref,sizeof(pref),"%s/pref",base);
    (void)snprintf(nested,sizeof(nested),"%s/missing/path",project);
#ifdef _WIN32
    assert(_mkdir(project)==0 && _mkdir(pref)==0);
#else
    assert(mkdir(project,0700)==0 && mkdir(pref,0700)==0);
#endif
    assert(sandbox3d_project_progress_validate_options("shop-project","chapter")==HENKA_SUCCESS);
    assert(sandbox3d_project_progress_validate_options("Shop-project","chapter")!=HENKA_SUCCESS);
    assert(sandbox3d_project_progress_validate_options("shop-project","../chapter")!=HENKA_SUCCESS);
    assert(sandbox3d_project_progress_validate_disjoint(project,nested,true)!=HENKA_SUCCESS);
    assert(sandbox3d_project_progress_validate_disjoint(project,base,false)!=HENKA_SUCCESS);
    assert(sandbox3d_project_progress_validate_disjoint(project,pref,false)==HENKA_SUCCESS);
    sandbox3d_project_progress_lock *first=NULL,*second=NULL;
    assert(sandbox3d_project_progress_lock_acquire(project,pref,"chapter",&first)==HENKA_SUCCESS && first);
    assert(sandbox3d_project_progress_lock_acquire(project,pref,"chapter",&second)!=HENKA_SUCCESS && !second);
    sandbox3d_project_progress_lock_release(first);
    assert(sandbox3d_project_progress_lock_acquire(project,pref,"chapter",&second)==HENKA_SUCCESS && second);
    sandbox3d_project_progress_lock_release(second);
    (void)snprintf(slot_path,sizeof(slot_path),"%s/saves/chapter.save.lock",pref);
    FILE* lock=owned_file(slot_path,"rb");
    assert(lock && fgetc(lock)==EOF && !ferror(lock) && fclose(lock)==0);
    /* A foreign file occupying the reserved name is neither truncated nor
     * removed by a failed lock acquisition. */
    lock=owned_file(slot_path,"wb");
    assert(lock && fputs("foreign",lock)>=0 && fclose(lock)==0);
    second=NULL;
    assert(sandbox3d_project_progress_lock_acquire(project,pref,"chapter",&second)!=HENKA_SUCCESS && !second);
    char sentinel[8]={0};
    lock=owned_file(slot_path,"rb");
    assert(lock && fread(sentinel,1U,7U,lock)==7U && fclose(lock)==0 && !strcmp(sentinel,"foreign"));
    assert(remove(slot_path)==0);
    (void)snprintf(slot_path,sizeof(slot_path),"%s/saves",pref);
#ifdef _WIN32
    assert(_rmdir(slot_path)==0 && _rmdir(pref)==0 && _rmdir(project)==0 && _rmdir(base)==0);
#else
    const char* alias_name="alias";
    char alias[300];
    (void)snprintf(alias,sizeof(alias),"%s/%s",base,alias_name);
    assert(symlink("project",alias)==0);
    assert(sandbox3d_project_progress_validate_disjoint(project,alias,false)!=HENKA_SUCCESS);
    assert(remove(alias)==0);
    assert(rmdir(slot_path)==0 && rmdir(pref)==0 && rmdir(project)==0 && rmdir(base)==0);
#endif
}

static void test_saved_controller_player(bool with_dialogue)
{
    char root[256],manifest[320],scene_path[320],script_path[320],state_path[320],dialogue_path[320],text[512];
    for (unsigned int suffix=0;;++suffix)
    {
        (void)snprintf(root,sizeof(root),"native-player-%llu-%u",(unsigned long long)time(NULL),suffix);
#if defined(_WIN32)
        const int made=_mkdir(root);
#else
        const int made=mkdir(root,0700);
#endif
        if (made==0) break;
        assert(errno==EEXIST && suffix<1000U);
    }
    (void)snprintf(manifest,sizeof(manifest),"%s/henka.project",root);
    (void)snprintf(scene_path,sizeof(scene_path),"%s/main.hscene",root);
    (void)snprintf(script_path,sizeof(script_path),"%s/checkout.lua",root);
    (void)snprintf(state_path,sizeof(state_path),"%s/main.hscene.hstate",root);
    (void)snprintf(dialogue_path,sizeof(dialogue_path),"%s/checkout.hdlg",root);
    write_owned(script_path,"function OnInteract(other_entity, event_type) State.SetI32(201, other_entity) local n,p=State.GetI32(202) if not p then n=0 end State.SetI32(202,n+1) end\n"
        "function OnStart() local n,p=State.GetI32(205) if not p then n=0 end assert(State.SetI32(205,n+1)==0) end\n"
        "function OnDialogue(e) assert(e.graph_id=='18446744073709551615' and e.target_id=='4' and e.actor_id=='1') local n,p=State.GetI32(203) if not p then n=0 end assert(State.SetI32(203,n+1)==0) State.SetI32(204,e.kind) end\n");
    henka_scene_document* doc=NULL;
    assert(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_perspective(1.0f,1.0f,0.1f,100.0f);
    assert(henka_camera_look_at(&camera,(henka_vec3){0,0,-1}));
    assert(henka_scene_document_set_camera(doc,&camera)==HENKA_SUCCESS);
    henka_scene_document_id ids[4]={0},behavior=0;
    for (unsigned int i=0;i<4;++i)
    {
        henka_scene_document_object object=henka_scene_document_object_default();
        (void)snprintf(object.name,sizeof(object.name),"Actor%u",i);
        object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
        object.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
        object.source.primitive_dimensions=(henka_vec3){1,2,1};
        if (i<2U)
        {
            object.transform.position=(henka_vec3){0,2,i==0U?0.0f:8.0f};
            object.character_controller.enabled=true;
            object.character_controller.radius=0.45f;
            object.character_controller.half_height=0.5f;
            object.character_controller.max_speed=2.0f;
            object.character_controller.jump_speed=4.0f;
            object.character_controller.slope_limit_degrees=45.0f;
        }
        else
        {
            object.physics.enabled=true;
            object.physics.body_type=HENKA_PHYSICS_BODY_STATIC;
            object.physics.shape=HENKA_PHYSICS_SHAPE_BOX;
            if (i==2U)
            {
                object.transform.position=(henka_vec3){0,-0.5f,0};
                object.source.primitive_dimensions=(henka_vec3){40,1,40};
                object.physics.box_half_extents=(henka_vec3){20,0.5f,20};
            }
            else
            {
                object.transform.position=(henka_vec3){3,1.5f,-2};
                object.source.primitive_dimensions=(henka_vec3){1,3,8};
                object.physics.box_half_extents=(henka_vec3){0.5f,1.5f,4};
                object.interaction.enabled=true;
                object.interaction.max_distance=3.0f;
                memcpy(object.interaction.prompt,"Checkout",sizeof("Checkout"));
            }
        }
        assert(henka_scene_document_add_object(doc,&object,&ids[i])==HENKA_SUCCESS);
    }
    henka_scene_document_behavior b=henka_scene_document_behavior_default();
    b.language=HENKA_SCRIPT_LANGUAGE_LUA;
    memcpy(b.asset_path,"checkout.lua",sizeof("checkout.lua"));
    assert(henka_scene_document_add_behavior(doc,ids[3],&b,&behavior)==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(doc,root,"main.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(doc);
    (void)snprintf(text,sizeof(text),"schema_version=1\nstartup_scene=main.hscene\nplayer_mode=controller\nplayer_controller_id=%llu\nplayer_eye_height=0.6\n",(unsigned long long)ids[0]);
    if (with_dialogue)
    {
        const size_t used=strlen(text);
        (void)snprintf(text+used,sizeof(text)-used,"dialogue.%llu=checkout.hdlg\n",(unsigned long long)ids[3]);
        char oversized[6001];memset(oversized,'x',sizeof(oversized)-1U);oversized[sizeof(oversized)-1U]='\0';
        const henka_dialogue_choice entry_choices[]={{71U,"Read",20U},{42U,"Finish",0U}};
        const henka_dialogue_choice oversized_choices[]={{93U,"Back",10U},{99U,"End",0U}};
        const henka_dialogue_node dialogue_nodes[]={{10U,"Guide","Checkout \xe2\x80\x94 choose an option.",entry_choices,2U},
            {20U,"Guide",oversized,oversized_choices,2U}};
        const henka_dialogue_graph graph={UINT64_MAX,10U,dialogue_nodes,2U};
        assert(henka_dialogue_asset_save_file(&graph,root,"checkout.hdlg")==HENKA_SUCCESS);
    }
    write_owned(manifest,text);
    const size_t capacity=128U*1024U;
    unsigned char* original=malloc(capacity),*observed=malloc(capacity);
    unsigned char manifest_before[512],script_before[1024],dialogue_before[8192];
    assert(original && observed);
    const size_t scene_size=read_exact(scene_path,original,capacity);
    const size_t manifest_size=read_exact(manifest,manifest_before,sizeof(manifest_before));
    const size_t script_size=read_exact(script_path,script_before,sizeof(script_before));
    const size_t dialogue_size=with_dialogue?read_exact(dialogue_path,dialogue_before,sizeof(dialogue_before)):0U;
    sandbox3d_project_player player={0};
    henka_engine_config config={0};
    config.application_name="Native saved player controller";config.asset_base_path=".";
    config.window_width=with_dialogue?640:320;config.window_height=with_dialogue?480:240;config.window_start_hidden=true;
    henka_engine* engine=NULL;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_open_project_with_engine(root,engine,&player.edit,&player.coordinator)==HENKA_SUCCESS);
    if (with_dialogue)
    {
        static const char* invalid_lines[]={
            "dialogue.4=checkout.hdlg\n", " dialogue.4 = checkout.hdlg\n",
            "dialogue.04=checkout.hdlg\n","dialogue.0=checkout.hdlg\n",
            "Dialogue.4=checkout.hdlg\n","dialogue=checkout.hdlg\n",
            "dialogue.18446744073709551616=checkout.hdlg\n","dialogue.2=checkout.hdlg\n",
            "dialogue.9=checkout.hdlg\n","dialogue.8=../checkout.hdlg\n",
            "dialogue.8=missing.hdlg\n"};
        for(size_t i=0U;i<sizeof(invalid_lines)/sizeof(invalid_lines[0]);++i)
        {
            char invalid[768];(void)snprintf(invalid,sizeof(invalid),"%s%s",text,invalid_lines[i]);
            replace_owned_manifest(manifest,invalid);
            sandbox3d_game_dialogue_binding* bindings=NULL;
            size_t count=0U;
            assert(sandbox3d_game_authoring_load_dialogue_bindings(player.coordinator,&bindings,&count)!=HENKA_SUCCESS &&
                !bindings && !count);
        }
        /* Dialogue binding alone (without an explicit player) prevents
         * scene-local IDs from silently changing scope on startup switch. */
        char alternate[320];
        (void)snprintf(alternate,sizeof(alternate),"%s/alternate.hscene",root);
        FILE* alternate_file=owned_file(alternate,"wbx");
        assert(alternate_file && fwrite(original,1U,scene_size,alternate_file)==scene_size &&
            fclose(alternate_file)==0);
        replace_owned_manifest(manifest,"schema_version=1\nstartup_scene=main.hscene\ndialogue.4=checkout.hdlg\n");
        assert(sandbox3d_game_authoring_set_startup_scene(player.coordinator,root,"alternate.hscene")==HENKA_ERROR_INVALID_STATE);
        assert(remove(alternate)==0);
        replace_owned_manifest(manifest,text);
    }
    assert(sandbox3d_project_player_setup_dialogue(engine,&player)==HENKA_SUCCESS);
    assert(player.dialogue.binding_count==(with_dialogue?1U:0U));
    assert(sandbox3d_game_authoring_start_play(player.coordinator)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(player.coordinator);
    assert(henka_engine_set_scene(engine,play)==HENKA_SUCCESS);
    /* Native engine input parser and production frame callback, not manually
     * setting actor transforms or invoking script signal/interaction helpers. */
    engine->input.automation_input_owned=true;
    assert(player.dialogue_ui!=NULL);
    sandbox3d_project_player_frame(engine,1.0/60.0,&player);
    assert(player.result==HENKA_SUCCESS && player.hint_target==HENKA_INVALID_SCENE_DOCUMENT_ID &&
        !henka_ui_is_visible(player.dialogue_ui));
    /* Keyboard-only look follows the canonical live camera, with no mouse
     * button held. Equal opposite key durations restore the original view. */
    henka_camera keyboard_start;
    assert(henka_scene_get_camera(play,&keyboard_start)==HENKA_SUCCESS);
    fixture_event_frame(engine,&player,"key LEFT down");
    for(unsigned i=0U;i<9U;++i) fixture_event_frame(engine,&player,NULL);
    assert(henka_scene_get_camera(play,&camera)==HENKA_SUCCESS);
    assert(fabsf(camera.yaw_radians-keyboard_start.yaw_radians-((float)HENKA_PI/12.0f))<0.001f);
    assert(fabsf(camera.position.x-keyboard_start.position.x)<0.01f &&
        fabsf(camera.position.z-keyboard_start.position.z)<0.01f);
    fixture_event_frame(engine,&player,"key LEFT up");
    fixture_event_frame(engine,&player,"key RIGHT down");
    for(unsigned i=0U;i<9U;++i) fixture_event_frame(engine,&player,NULL);
    fixture_event_frame(engine,&player,"key RIGHT up");
    assert(henka_scene_get_camera(play,&camera)==HENKA_SUCCESS);
    assert(fabsf(camera.yaw_radians-keyboard_start.yaw_radians)<0.001f);
    /* A still-held look input must not leak across a route release boundary. */
    player.route_release_input=true;
    fixture_event_frame(engine,&player,"key UP down");
    assert(player.route_release_input && henka_scene_get_camera(play,&camera)==HENKA_SUCCESS);
    assert(camera.pitch_radians==keyboard_start.pitch_radians);
    fixture_event_frame(engine,&player,"key UP up");
    assert(!player.route_release_input);
    /* Tab admits real SDL relative capture without holding RMB. The first
     * press of Escape releases it, never requests a progress save or exit. */
    fixture_event_frame(engine,&player,"key TAB down");
    assert(henka_engine_is_mouse_captured(engine));
    fixture_event_frame(engine,&player,"key TAB up");
    assert(henka_scene_get_camera(play,&keyboard_start)==HENKA_SUCCESS);
    fixture_event_frame(engine,&player,"move 100 0");
    assert(henka_scene_get_camera(play,&camera)==HENKA_SUCCESS);
    assert(fabsf(camera.yaw_radians-keyboard_start.yaw_radians+0.25f)<0.001f);
    fixture_event_frame(engine,&player,"move 0 0");
    assert(henka_scene_get_camera(play,&camera)==HENKA_SUCCESS);
    assert(fabsf(camera.yaw_radians-keyboard_start.yaw_radians)<0.001f);
    fixture_event_frame(engine,&player,"key ESCAPE down");
    assert(!henka_engine_is_mouse_captured(engine) && !player.progress_exit_requested &&
        !henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE));
    fixture_event_frame(engine,&player,"key ESCAPE up");
    assert(henka_input_automation_apply_event(&engine->input,"key W down"));
    for (unsigned int i=0;i<60U;++i)
    {
        sandbox3d_project_player_frame(engine,1.0/60.0,&player);
        assert(player.result==HENKA_SUCCESS);
    }
    assert(henka_scene_get_camera(play,&camera)==HENKA_SUCCESS);
    assert(camera.position.z<-1.0f && fabsf(camera.position.x)<0.1f);
    const float z_before=camera.position.z;
    assert(henka_input_automation_apply_event(&engine->input,"button right down 0 0"));
    assert(henka_input_automation_apply_event(&engine->input,"move -628 0"));
    sandbox3d_project_player_frame(engine,1.0/60.0,&player);
    assert(player.result==HENKA_SUCCESS);
    assert(henka_input_automation_apply_event(&engine->input,"button right up -628 0"));
    for(unsigned int i=0;i<180U;++i)
    {
        sandbox3d_project_player_frame(engine,1.0/60.0,&player);
        assert(player.result==HENKA_SUCCESS);
    }
    assert(henka_scene_get_camera(play,&camera)==HENKA_SUCCESS);
    fprintf(stderr,"controller wall camera=(%f,%f,%f) yaw=%f\n",(double)camera.position.x,(double)camera.position.y,(double)camera.position.z,(double)camera.yaw_radians);
    assert(camera.position.x>1.0f && camera.position.x<2.2f && fabsf(camera.position.z-z_before)<0.15f);
    henka_entity other;
    henka_transform other_transform;
    assert(sandbox3d_game_authoring_get_entity_for_document_id(player.coordinator,ids[1],&other)==HENKA_SUCCESS);
    assert(henka_scene_get_entity_transform(play,other,&other_transform)==HENKA_SUCCESS);
    assert(fabsf(other_transform.position.x)<0.01f && fabsf(other_transform.position.z-8)<0.01f &&
        other_transform.position.y<1.9f);
    /* Actual player frame produces a visible nonempty shared hint at the same
     * target as F, including an interaction-only project without dialogue. */
    assert(player.hint_target==ids[3] && henka_ui_is_visible(player.dialogue_ui) &&
        henka_ui_get_draw_rect_count(player.dialogue_ui)>0U);
    assert(henka_input_automation_apply_event(&engine->input,"key W up"));
    /* Exercise the actual standalone scaled frame callback and nonmodal
     * coexistence independently of the already-tested manifest parser. */
    sandbox3d_project_hud_field hud_fields[2]={
        {.project={900U,901U},.key=17U,.type=HENKA_SCRIPT_STATE_VALUE_BOOL,
            .label="Cart",.missing="None",.when_true="Selected",.when_false="None"},
        {.project={900U,901U},.key=18U,.type=HENKA_SCRIPT_STATE_VALUE_I32,
            .label="Owned",.missing="0"}};
    memcpy(hud_fields[0].token,"cart",sizeof("cart"));
    memcpy(hud_fields[1].token,"owned",sizeof("owned"));
    sandbox3d_runtime_scene hud_scene={.hud=hud_fields,.hud_count=2U};
    assert(henka_script_state_store_create(&player.project_state)==HENKA_SUCCESS);
    player.route_scene=&hud_scene;
    fixture_event_frame(engine,&player,NULL);
    assert(player.state_hud.displayed && player.hint_target==ids[3] &&
        henka_ui_is_visible(player.dialogue_ui) && !henka_ui_get_wants_mouse(player.dialogue_ui));
    assert(!strcmp(player.state_hud.rows[0].value,"None") && !strcmp(player.state_hud.rows[1].value,"0"));
    assert(henka_script_state_store_set(player.project_state,(henka_script_state_identity){900U,901U},17U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}})==HENKA_SUCCESS);
    assert(henka_script_state_store_set(player.project_state,(henka_script_state_identity){900U,901U},18U,
        (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=1}})==HENKA_SUCCESS);
    fixture_event_frame(engine,&player,NULL);
    assert(player.state_hud.displayed && !strcmp(player.state_hud.rows[0].value,"Selected") &&
        !strcmp(player.state_hud.rows[1].value,"1") && player.hint_target==ids[3]);
    /* A whole-overlay presentation failure keeps the genuine F hint and
     * does not mutate authoritative State or block the engine. */
    char oversized[800];memset(oversized,'W',sizeof(oversized)-1U);oversized[sizeof(oversized)-1U]='\0';
    hud_fields[1].label=oversized;
    fixture_event_frame(engine,&player,NULL);
    assert(!player.state_hud.displayed && player.state_hud.error_reported && player.hint_target==ids[3] &&
        henka_ui_is_visible(player.dialogue_ui) && player.result==HENKA_SUCCESS);
    hud_fields[1].label="Owned";
    fixture_event_frame(engine,&player,NULL);
    assert(player.state_hud.displayed && !player.state_hud.error_reported && player.hint_target==ids[3]);
    /* An inconsistent field view cannot mislabel the live authoritative
     * value; the real prompt still paints, and normal display recovers. */
    hud_fields[1].type=HENKA_SCRIPT_STATE_VALUE_BOOL;
    fixture_event_frame(engine,&player,NULL);
    assert(!player.state_hud.displayed && player.state_hud.error_reported && player.hint_target==ids[3]);
    hud_fields[1].type=HENKA_SCRIPT_STATE_VALUE_I32;
    fixture_event_frame(engine,&player,NULL);
    assert(player.state_hud.displayed && !strcmp(player.state_hud.rows[1].value,"1") && player.hint_target==ids[3]);
    if(with_dialogue)
    {
        fixture_event_frame(engine,&player,"key TAB down");
        assert(henka_engine_is_mouse_captured(engine));
        fixture_event_frame(engine,&player,"key TAB up");
    }
    assert(henka_input_automation_apply_event(&engine->input,"key F down"));
    sandbox3d_project_player_frame(engine,1.0/60.0,&player);
    assert(player.result==HENKA_SUCCESS);
    assert(henka_input_automation_apply_event(&engine->input,"key F up"));
    if (with_dialogue)
    {
        assert(player.dialogue.active && player.dialogue.last_event.kind==HENKA_DIALOGUE_EVENT_STARTED &&
            player.dialogue.last_event.graph_id==UINT64_MAX && player.dialogue.last_target==ids[3]);
        assert(!henka_engine_is_mouse_captured(engine));
        assert(player.hint_target==HENKA_INVALID_SCENE_DOCUMENT_ID && !player.state_hud.displayed);
        henka_camera before_modal;
        assert(henka_scene_get_camera(play,&before_modal)==HENKA_SUCCESS);
        fixture_event_frame(engine,&player,"key W down");
        fixture_event_frame(engine,&player,"button right down -628 0");
        fixture_event_frame(engine,&player,"move 400 0");
        fixture_event_frame(engine,&player,"key F down");
        fixture_event_frame(engine,&player,"key F up");
        for(unsigned int i=0U;i<30U;++i) fixture_event_frame(engine,&player,NULL);
        assert(henka_scene_get_camera(play,&camera)==HENKA_SUCCESS);
        assert(fabsf(camera.position.x-before_modal.position.x)<0.01f &&
            fabsf(camera.position.z-before_modal.position.z)<0.01f &&
            fabsf(camera.yaw_radians-before_modal.yaw_radians)<0.001f);
        assert(player.dialogue.last_event.kind==HENKA_DIALOGUE_EVENT_STARTED && player.dialogue.last_event.revision==1U);
        fixture_event_frame(engine,&player,"key W up");
        fixture_event_frame(engine,&player,"button right up 400 0");
        fixture_event_frame(engine,&player,"key DOWN down");
        fixture_event_frame(engine,&player,"key DOWN up");
        assert(henka_scene_get_camera(play,&camera)==HENKA_SUCCESS &&
            camera.pitch_radians==before_modal.pitch_radians &&
            fabsf(camera.yaw_radians-before_modal.yaw_radians)<0.001f);
        fixture_event_frame(engine,&player,"key ENTER down");
        assert(player.dialogue.last_event.kind==HENKA_DIALOGUE_EVENT_CHOICE &&
            player.dialogue.last_event.choice_id==71U && player.dialogue.last_event.to_node==20U);
        fixture_event_frame(engine,&player,"key ENTER up");
        assert(player.dialogue_presentation_error_reported && player.dialogue.active);
        fixture_event_frame(engine,&player,"key W down");
        fixture_event_frame(engine,&player,"key F down");
        fixture_event_frame(engine,&player,"key F up");
        assert(player.dialogue.active && player.dialogue.last_event.choice_id==71U);
        fixture_event_frame(engine,&player,"key ESCAPE down");
        /* The engine polls Escape after the app update; the modal owns and consumes it. */
        assert(!henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE));
        assert(!player.dialogue.active && player.dialogue.last_event.kind==HENKA_DIALOGUE_EVENT_CANCELLED);
        assert(player.hint_target==HENKA_INVALID_SCENE_DOCUMENT_ID && !henka_ui_is_visible(player.dialogue_ui));
        assert(henka_scene_get_camera(play,&camera)==HENKA_SUCCESS &&
            fabsf(camera.position.x-before_modal.position.x)<0.01f &&
            fabsf(camera.position.z-before_modal.position.z)<0.01f);
        fixture_event_frame(engine,&player,"key ESCAPE up");
        fixture_event_frame(engine,&player,"key W up");
        fixture_event_frame(engine,&player,"key F down");
        assert(player.dialogue.active && player.dialogue.last_event.kind==HENKA_DIALOGUE_EVENT_STARTED &&
            player.dialogue.last_event.revision==4U);
        fixture_event_frame(engine,&player,"key F up");
        fixture_event_frame(engine,&player,"key DOWN down");
        fixture_event_frame(engine,&player,"key DOWN up");
        fixture_event_frame(engine,&player,"key DOWN down");
        fixture_event_frame(engine,&player,"key DOWN up");
        fixture_event_frame(engine,&player,"key ENTER down");
        assert(!player.dialogue.active && player.dialogue.last_event.kind==HENKA_DIALOGUE_EVENT_ENDED &&
            player.dialogue.last_event.choice_id==42U && player.dialogue.last_event.revision==5U);
        fixture_event_frame(engine,&player,"key ENTER up");
        assert(read_exact(dialogue_path,observed,capacity)==dialogue_size && memcmp(dialogue_before,observed,dialogue_size)==0);
    }
    sandbox3d_project_player_release_dialogue(engine,&player);
    assert(!player.state_hud.rows && !player.state_hud.observations);
    henka_script_state_store_destroy(player.project_state);player.project_state=NULL;player.route_scene=NULL;
    assert(henka_engine_set_scene(engine,NULL)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stop_play(player.coordinator)==HENKA_SUCCESS);
    assert(read_exact(scene_path,observed,capacity)==scene_size && memcmp(original,observed,scene_size)==0);
    assert(read_exact(manifest,observed,capacity)==manifest_size && memcmp(manifest_before,observed,manifest_size)==0);
    assert(read_exact(script_path,observed,capacity)==script_size && memcmp(script_before,observed,script_size)==0);
    if (with_dialogue)
    {
        char pref[300],save_path[400],lock_path[400],save_dir[400];
        (void)snprintf(pref,sizeof(pref),"%s-progress-user",root);
#ifdef _WIN32
        assert(_mkdir(pref)==0);
#else
        assert(mkdir(pref,0700)==0);
#endif
        sandbox3d_project_progress_lock* lock=NULL;
        assert(sandbox3d_project_progress_lock_acquire(root,pref,"chapter",&lock)==HENKA_SUCCESS);
        char canonical[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        assert(sandbox3d_project_progress_canonical_scene(root,sandbox3d_game_authoring_get_relative_path(player.coordinator),canonical)==HENKA_SUCCESS);
        assert(!strcmp(canonical,"main.hscene"));
        const char* io_root=sandbox3d_project_progress_lock_get_io_root(lock);
        assert(sandbox3d_game_authoring_save_restart_checkpoint(player.coordinator,io_root,"chapter","native-test",canonical)==HENKA_SUCCESS);
        /* A fresh coordinator and genuine Lua OnStart read the retained State.
         * The old coordinator remains intact for the existing editor checks. */
        henka_scene* reopened_scene=NULL;
        sandbox3d_game_authoring* reopened=NULL;
        assert(sandbox3d_game_authoring_open_project_with_engine(root,engine,&reopened_scene,&reopened)==HENKA_SUCCESS);
        bool restored=false;
        assert(sandbox3d_game_authoring_load_restart_checkpoint(reopened,io_root,"chapter","wrong-testx",canonical,&restored)!=HENKA_SUCCESS && !restored);
        assert(sandbox3d_game_authoring_load_restart_checkpoint(reopened,io_root,"chapter","native-test",canonical,&restored)==HENKA_SUCCESS && restored);
        henka_script_state_value restored_value={0};
        assert(sandbox3d_game_authoring_get_script_state_value(reopened,(henka_script_state_identity){ids[3],behavior},203U,&restored_value,&restored)==HENKA_SUCCESS &&
            restored && restored_value.as.i32==3);
        assert(sandbox3d_game_authoring_get_script_state_value(reopened,(henka_script_state_identity){ids[3],behavior},205U,&restored_value,&restored)==HENKA_SUCCESS &&
            restored && restored_value.as.i32==1);
        assert(sandbox3d_game_authoring_save_restart_checkpoint(reopened,io_root,"chapter","native-test",canonical)!=HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_start_play(reopened)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_save_restart_checkpoint(reopened,io_root,"chapter","native-test",canonical)!=HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_stop_play(reopened)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_save_restart_checkpoint(reopened,io_root,"chapter","native-test",canonical)==HENKA_SUCCESS);
        henka_script_state_store* witness=NULL;
        assert(henka_script_state_store_create(&witness)==HENKA_SUCCESS);
        assert(henka_script_state_checkpoint_load(witness,io_root,"chapter","native-test",canonical,&restored)==HENKA_SUCCESS && restored);
        assert(henka_script_state_store_get(witness,(henka_script_state_identity){ids[3],behavior},205U,&restored_value,&restored)==HENKA_SUCCESS &&
            restored && restored_value.as.i32==2);
        henka_script_state_store_destroy(witness);
        sandbox3d_game_authoring_destroy(reopened);
        henka_scene_destroy(reopened_scene);
        sandbox3d_project_progress_lock_release(lock);
        (void)snprintf(save_path,sizeof(save_path),"%s/saves/chapter.save",pref);
        (void)snprintf(lock_path,sizeof(lock_path),"%s/saves/chapter.save.lock",pref);
        (void)snprintf(save_dir,sizeof(save_dir),"%s/saves",pref);
        assert(remove(save_path)==0 && remove(lock_path)==0);
#ifdef _WIN32
        assert(_rmdir(save_dir)==0 && _rmdir(pref)==0);
#else
        assert(rmdir(save_dir)==0 && rmdir(pref)==0);
#endif
        assert(!owned_file(state_path,"rb")); /* no authored .hstate */
        assert(read_exact(scene_path,observed,capacity)==scene_size && memcmp(original,observed,scene_size)==0);
        assert(read_exact(manifest,observed,capacity)==manifest_size && memcmp(manifest_before,observed,manifest_size)==0);
        assert(read_exact(script_path,observed,capacity)==script_size && memcmp(script_before,observed,script_size)==0);
        assert(read_exact(dialogue_path,observed,capacity)==dialogue_size && memcmp(dialogue_before,observed,dialogue_size)==0);
        puts("Explicit native restart restored accepted dialogue State before OnStart PASS");
    }
    /* Explicitly inspect the retained Play state only after proving normal
     * exit was read-only. This additional state file belongs to the fixture. */
    assert(sandbox3d_game_authoring_save_play_state(player.coordinator,root)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_load_play_state(player.coordinator,root)==HENKA_SUCCESS);
    henka_script_state_value value;
    bool present=false;
    assert(sandbox3d_game_authoring_get_script_state_value(player.coordinator,
        (henka_script_state_identity){ids[3],behavior},201,&value,&present)==HENKA_SUCCESS &&
        present && value.as.i32==(int32_t)ids[0]);
    assert(sandbox3d_game_authoring_get_script_state_value(player.coordinator,
        (henka_script_state_identity){ids[3],behavior},202,&value,&present)==HENKA_SUCCESS &&
        present && value.as.i32==(with_dialogue?2:1));
    assert(sandbox3d_game_authoring_get_script_state_value(player.coordinator,
        (henka_script_state_identity){ids[3],behavior},203,&value,&present)==HENKA_SUCCESS &&
        present==with_dialogue && (!present || value.as.i32==3));
    if (with_dialogue)
        assert(sandbox3d_game_authoring_get_script_state_value(player.coordinator,
            (henka_script_state_identity){ids[3],behavior},204,&value,&present)==HENKA_SUCCESS &&
            present && value.as.i32==(int32_t)HENKA_DIALOGUE_EVENT_ENDED);
    sandbox3d_game_authoring_destroy(player.coordinator);
    henka_scene_destroy(player.edit);
    henka_engine_destroy(engine);
    free(original);free(observed);
    assert(remove(manifest)==0 && remove(scene_path)==0 && remove(script_path)==0 &&
        remove(state_path)==0);
    if(with_dialogue) assert(remove(dialogue_path)==0);
#if defined(_WIN32)
    assert(_rmdir(root)==0);
#else
    assert(rmdir(root)==0);
#endif
    puts("Saved player owner, yaw, wall collision, F dispatch and source bytes PASS");
}

static void write_automatic_project(const char* root)
{
#ifdef _WIN32
    assert(_mkdir(root)==0);
#else
    assert(mkdir(root,0700)==0);
#endif
    char manifest[512],switch_script[512],logic_script[512];
    assert(snprintf(manifest,sizeof(manifest),"%s/henka.project",root)>0);
    assert(snprintf(switch_script,sizeof(switch_script),"%s/switch.lua",root)>0);
    assert(snprintf(logic_script,sizeof(logic_script),"%s/logic.lua",root)>0);
    write_owned(switch_script,
        "function OnInteract() local v,p=ProjectState.GetBool(1); if v and p then "
        "assert(ProjectState.SetBool(2,true)==0) else assert(ProjectState.SetBool(1,true)==0) end end");
    write_owned(logic_script,
        "function OnDialogue(e) if e.kind==1 then assert(e.target_id=='4' and e.actor_id=='1'); "
        "local v,p=ProjectState.GetBool(3); assert(v and p); assert(State.SetI32(100,1)==0) end end");
    henka_scene_document* document=NULL;
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_perspective(1.0f,1.0f,0.1f,100.0f);
    assert(henka_camera_look_at(&camera,(henka_vec3){0,0,-1}));
    assert(henka_scene_document_set_camera(document,&camera)==HENKA_SUCCESS);
    henka_scene_document_id ids[4]={0};
    for(unsigned i=0U;i<4U;++i)
    {
        henka_scene_document_object object=henka_scene_document_object_default();
        (void)snprintf(object.name,sizeof(object.name),"Automatic fixture %u",i);
        if(i!=3U)
        {
            object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
            object.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
            object.source.primitive_dimensions=(henka_vec3){1,2,1};
        }
        if(i==0U)
        {
            object.transform.position=(henka_vec3){0,1.0f,0};
            object.character_controller.enabled=true;
            object.character_controller.radius=0.45f;
            object.character_controller.half_height=0.5f;
            object.character_controller.max_speed=2.0f;
            object.character_controller.jump_speed=4.0f;
            object.character_controller.slope_limit_degrees=45.0f;
        }
        if(i==1U)
        {
            object.transform.position=(henka_vec3){0,-0.5f,0};
            object.source.primitive_dimensions=(henka_vec3){40,1,40};
            object.physics.enabled=true;object.physics.body_type=HENKA_PHYSICS_BODY_STATIC;
            object.physics.shape=HENKA_PHYSICS_SHAPE_BOX;
            object.physics.box_half_extents=(henka_vec3){20,0.5f,20};
        }
        if(i==2U)
        {
            object.transform.position=(henka_vec3){0,1.4f,-2};
            object.interaction.enabled=true;object.interaction.max_distance=3.0f;
            memcpy(object.interaction.prompt,"Switch",sizeof("Switch"));
        }
        assert(henka_scene_document_add_object(document,&object,&ids[i])==HENKA_SUCCESS && ids[i]==i+1U);
    }
    henka_scene_document_behavior behavior=henka_scene_document_behavior_default();
    behavior.language=HENKA_SCRIPT_LANGUAGE_LUA;
    henka_scene_document_behavior_id switch_id=0U,logic_id=0U;
    memcpy(behavior.asset_path,"switch.lua",sizeof("switch.lua"));
    assert(henka_scene_document_add_behavior(document,ids[2],&behavior,&switch_id)==HENKA_SUCCESS && switch_id==5U);
    memcpy(behavior.asset_path,"logic.lua",sizeof("logic.lua"));
    assert(henka_scene_document_add_behavior(document,ids[3],&behavior,&logic_id)==HENKA_SUCCESS && logic_id==6U);
    assert(henka_scene_document_save_file(document,root,"main.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(document);
    const henka_dialogue_choice choices[]={{1U,"Finish",0U}};
    const henka_dialogue_node nodes[]={{1U,"Guide","The task is complete.",choices,1U}};
    const henka_dialogue_graph graph={42U,1U,nodes,1U};
    assert(henka_dialogue_asset_save_file(&graph,root,"automatic.hdlg")==HENKA_SUCCESS);
    write_owned(manifest,
        "schema_version=1\nstartup_scene=main.hscene\nplayer_mode=controller\nplayer_controller_id=1\nplayer_eye_height=0.6\n"
        "project_state_enabled=true\nruntime_scene.main.path=main.hscene\n"
        "runtime_scene.main.project_state.3.5.1=900:901:1:bool:rw\nruntime_scene.main.project_state.3.5.2=900:901:2:bool:rw\n"
        "runtime_scene.main.project_state.4.6.1=900:901:1:bool:r\nruntime_scene.main.project_state.4.6.2=900:901:2:bool:r\n"
        "runtime_scene.main.project_state.4.6.3=900:901:3:bool:r\nruntime_scene.main.automatic_dialogue.owner=4\n"
        "runtime_scene.main.automatic_dialogue.behavior=6\nruntime_scene.main.automatic_dialogue.graph=automatic.hdlg\n"
        "runtime_scene.main.automatic_dialogue.threshold=2\nruntime_scene.main.automatic_dialogue.once_key=3\n"
        "runtime_scene.main.automatic_dialogue.condition.1=true\nruntime_scene.main.automatic_dialogue.condition.2=true\n"
        "runtime_scene.main.automatic_dialogue.dispatch_started=true\n");
}

/* Optional real standalone two-scene fixture. The same switch is also
 * an authored exit, but its local route condition only becomes true on the
 * third interaction, after the independent automatic threshold succeeds. */
static void write_automatic_routed_project(const char* root)
{
    write_automatic_project(root);
    char path[512];
    (void)snprintf(path,sizeof(path),"%s/switch.lua",root);
    replace_owned_manifest(path,
        "function OnInteract() local a,ap=ProjectState.GetBool(1); local b,bp=ProjectState.GetBool(2); "
        "if a and ap and b and bp then assert(State.SetBool(50,true)==0) "
        "elseif a and ap then assert(ProjectState.SetBool(2,true)==0) "
        "else assert(ProjectState.SetBool(1,true)==0) end end");
    (void)snprintf(path,sizeof(path),"%s/return.lua",root);
    write_owned(path,"function OnInteract() assert(State.SetBool(50,true)==0) end");
    henka_scene_document* document=NULL;
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(document,root,"main.hscene")==HENKA_SUCCESS);
    henka_scene_document_behavior behavior;
    assert(henka_scene_document_get_behavior(document,3U,5U,&behavior)==HENKA_SUCCESS);
    memcpy(behavior.asset_path,"return.lua",sizeof("return.lua"));
    assert(henka_scene_document_set_behavior(document,3U,&behavior)==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(document,root,"home.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(document);
    (void)snprintf(path,sizeof(path),"%s/henka.project",root);
    FILE* manifest=owned_file(path,"ab");
    assert(manifest);
    const char* routes=
        "runtime_scene.home.path=home.hscene\nruntime_scene.home.player_mode=controller\n"
        "runtime_scene.home.player_controller_id=1\nruntime_scene.home.player_eye_height=0.6\n"
        "runtime_route.out.source=main\nruntime_route.out.destination=home\nruntime_route.out.exit_id=3\n"
        "runtime_route.out.spawn_id=1\nruntime_route.out.condition_object=3\n"
        "runtime_route.out.condition_behavior=5\nruntime_route.out.condition_key=50\nruntime_route.out.condition_bool=true\n"
        "runtime_route.back.source=home\nruntime_route.back.destination=main\nruntime_route.back.exit_id=3\n"
        "runtime_route.back.spawn_id=1\nruntime_route.back.condition_object=3\n"
        "runtime_route.back.condition_behavior=5\nruntime_route.back.condition_key=50\nruntime_route.back.condition_bool=true\n";
    assert(fwrite(routes,1U,strlen(routes),manifest)==strlen(routes) && fclose(manifest)==0);
}

/* A distinct graph on an ordinary F target changes its eligible set
 * after each genuine authored interaction, with the same visible count.
 * No stored total/can-pay flag exists. */
static void write_conditioned_project(const char* root)
{
    write_automatic_project(root);
    const henka_dialogue_choice choices[]={{1U,"Continue",0U},{2U,"Adjust",0U},{3U,"Leave",0U}};
    const henka_dialogue_node nodes[]={{1U,"Guide","Choose an option.",choices,3U}};
    const henka_dialogue_graph graph={42U,1U,nodes,1U};
    assert(henka_dialogue_asset_save_file(&graph,root,"automatic.hdlg")==HENKA_SUCCESS);
    char path[512];(void)snprintf(path,sizeof(path),"%s/henka.project",root);
    replace_owned_manifest(path,
        "schema_version=1\nstartup_scene=main.hscene\nplayer_mode=controller\nplayer_controller_id=1\nplayer_eye_height=0.6\n"
        "dialogue.3=automatic.hdlg\nproject_state_enabled=true\nruntime_scene.main.path=main.hscene\n"
        "runtime_scene.main.project_state.3.5.1=900:901:1:bool:rw\nruntime_scene.main.project_state.3.5.2=900:901:2:bool:rw\n"
        "runtime_scene.main.choice.3.1.1.graph_id=42\nruntime_scene.main.choice.3.1.1.behavior=5\n"
        "runtime_scene.main.choice.3.1.1.bool.1=true\nruntime_scene.main.choice.3.1.1.bool.2=true\n"
        "runtime_scene.main.choice.3.1.2.graph_id=42\nruntime_scene.main.choice.3.1.2.behavior=5\n"
        "runtime_scene.main.choice.3.1.2.sum.1=300\nruntime_scene.main.choice.3.1.2.sum.2=300\n"
        "runtime_scene.main.choice.3.1.2.sum_budget=500\nruntime_scene.main.choice.3.1.2.sum_compare=le\n"
        "runtime_scene.main.summary.3.1.2.title=Selection\nruntime_scene.main.summary.3.1.2.format=cents\n"
        "runtime_scene.main.summary.3.1.2.prefix=$\nruntime_scene.main.summary.3.1.2.total_label=Total\n"
        "runtime_scene.main.summary.3.1.2.budget_label=Available\nruntime_scene.main.summary.3.1.2.term.1=First item\n"
        "runtime_scene.main.summary.3.1.2.term.2=Second item\n");
}

static void test_conditioned_player(void)
{
    char root[256];(void)snprintf(root,sizeof(root),"native-conditioned-player-%llu",(unsigned long long)time(NULL));
    write_conditioned_project(root);
    sandbox3d_project_player player={0};
    henka_engine_config config={0};
    config.application_name="Native conditioned choice fixture";config.asset_base_path=".";
    config.window_width=640;config.window_height=480;config.window_start_hidden=true;
    henka_engine* engine=NULL;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_open_project_with_engine(root,engine,&player.edit,&player.coordinator)==HENKA_SUCCESS);
    henka_settings* manifest=NULL;sandbox3d_project_routes* routes=NULL;
    assert(sandbox3d_game_authoring_read_runtime_manifest(player.coordinator,&manifest)==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,manifest,"main.hscene",&routes)==HENKA_SUCCESS);
    henka_settings_destroy(manifest);
    player.routes=routes;player.route_scene=&routes->scenes[routes->startup];player.route_project_root=root;
    assert(henka_script_state_store_create(&player.project_state)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_configure_runtime_scope(player.coordinator,player.route_scene->scope)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_configure_project_state(player.coordinator,player.project_state,
        player.route_scene->project_grants,player.route_scene->project_grant_count)==HENKA_SUCCESS);
    assert(sandbox3d_project_player_setup_dialogue(engine,&player)==HENKA_SUCCESS);
    assert(player.dialogue.binding_count==1U && henka_dialogue_has_choice_gate(player.dialogue.bindings[0].dialogue));
    assert(sandbox3d_game_authoring_start_play(player.coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_project_player_set_spawn_camera(engine,player.coordinator,1U)==HENKA_SUCCESS);
    assert(henka_engine_set_scene(engine,sandbox3d_game_authoring_get_play_scene(player.coordinator))==HENKA_SUCCESS);
    engine->input.automation_input_owned=true;
    fixture_event_frame(engine,&player,NULL);
    for(unsigned i=0U;i<2U;++i)
    {
        fixture_event_frame(engine,&player,"key F down");
        fixture_event_frame(engine,&player,"key F up");
        assert(player.dialogue.active && player.dialogue.last_event.kind==HENKA_DIALOGUE_EVENT_STARTED);
        const uint64_t revision=player.dialogue.last_event.revision;
        bool available=true;henka_dialogue_event rejected;
        const size_t hidden=i==0U?0U:1U;
        assert(henka_dialogue_choice_available_at(player.dialogue.active,revision,hidden,&available)==HENKA_SUCCESS && !available);
        assert(henka_dialogue_choose(player.dialogue.active,revision,hidden+1U,&rejected)==HENKA_ERROR_INVALID_STATE &&
            rejected.kind==HENKA_DIALOGUE_EVENT_NONE);
        assert(player.dialogue.widget.eligible_count==2U && player.dialogue.widget.eligible_indices[0]==(i==0U?1U:0U) &&
            player.dialogue.widget.eligible_indices[1]==2U);
        assert(player.summary.view.available && player.summary.view.row_count==(i==0U?3U:4U) &&
            !strcmp(player.summary.view.rows[0].label,"First item") &&
            !strcmp(player.summary.view.rows[i==0U?1U:2U].value,i==0U?"3.00":"6.00") &&
            !strcmp(player.summary.view.rows[i==0U?2U:3U].value,"5.00"));
        fixture_event_frame(engine,&player,"key DOWN down");
        fixture_event_frame(engine,&player,"key DOWN up");
        fixture_event_frame(engine,&player,"key ENTER down");
        assert(!player.dialogue.active && player.dialogue.last_event.kind==HENKA_DIALOGUE_EVENT_ENDED &&
            player.dialogue.last_event.choice_id==(i==0U?2U:1U));
        fixture_event_frame(engine,&player,"key ENTER up");
    }
    assert(henka_script_state_store_get_count(player.project_state)==2U);
    sandbox3d_project_player_release_dialogue(engine,&player);
    assert(henka_engine_set_scene(engine,NULL)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stop_play(player.coordinator)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(player.coordinator);henka_scene_destroy(player.edit);
    henka_script_state_store_destroy(player.project_state);sandbox3d_project_routes_destroy(routes);
    henka_engine_destroy(engine);
    static const char* files[]={"henka.project","main.hscene","switch.lua","logic.lua","automatic.hdlg"};
    for(size_t i=0U;i<sizeof(files)/sizeof(files[0]);++i)
    {
        char path[512];(void)snprintf(path,sizeof(path),"%s/%s",root,files[i]);assert(remove(path)==0);
    }
#ifdef _WIN32
    assert(_rmdir(root)==0);
#else
    assert(rmdir(root)==0);
#endif
    puts("Conditioned dialogue actual F, hidden direct-choice denial and keyboard alternatives PASS");
}


static void test_automatic_player(void)
{
    char root[256];
    (void)snprintf(root,sizeof(root),"native-auto-player-%llu",(unsigned long long)time(NULL));
    write_automatic_project(root);
    sandbox3d_project_player player={0};
    henka_engine_config config={0};
    config.application_name="Native automatic dialogue fixture";config.asset_base_path=".";
    config.window_width=640;config.window_height=480;config.window_start_hidden=true;
    henka_engine* engine=NULL;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_open_project_with_engine(root,engine,&player.edit,&player.coordinator)==HENKA_SUCCESS);
    henka_settings* manifest=NULL;sandbox3d_project_routes* routes=NULL;
    assert(sandbox3d_game_authoring_read_runtime_manifest(player.coordinator,&manifest)==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,manifest,"main.hscene",&routes)==HENKA_SUCCESS);
    henka_settings_destroy(manifest);
    player.routes=routes;player.route_scene=&routes->scenes[routes->startup];
    player.route_project_root=root;
    assert(henka_script_state_store_create(&player.project_state)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_configure_runtime_scope(player.coordinator,player.route_scene->scope)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_configure_project_state(player.coordinator,player.project_state,
        player.route_scene->project_grants,player.route_scene->project_grant_count)==HENKA_SUCCESS);
    assert(sandbox3d_project_player_setup_dialogue(engine,&player)==HENKA_SUCCESS);
    assert(player.dialogue.binding_count==1U && player.dialogue.bindings[0].automatic_only &&
        !sandbox3d_project_player_has_dialogue(&player,4U));
    assert(sandbox3d_game_authoring_start_play(player.coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_project_player_set_spawn_camera(engine,player.coordinator,1U)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(player.coordinator);
    assert(henka_engine_set_scene(engine,play)==HENKA_SUCCESS);
    engine->input.automation_input_owned=true;
    fixture_event_frame(engine,&player,NULL);
    assert(!player.dialogue.active && player.hint_target==3U);
    fixture_event_frame(engine,&player,"key F down");
    fixture_event_frame(engine,&player,"key F up");
    assert(!player.dialogue.active);
    henka_script_state_value value={0};bool present=false;
    assert(henka_script_state_store_get(player.project_state,(henka_script_state_identity){900U,901U},1U,&value,&present)==HENKA_SUCCESS &&
        present && value.type==HENKA_SCRIPT_STATE_VALUE_BOOL && value.as.boolean);
    fixture_event_frame(engine,&player,"key F down");
    assert(!player.dialogue.active);
    fixture_event_frame(engine,&player,"key F up");
    assert(player.dialogue.active && player.dialogue.last_event.kind==HENKA_DIALOGUE_EVENT_STARTED &&
        player.dialogue.last_event.graph_id==42U && player.dialogue.last_target==4U &&
        player.hint_target==HENKA_INVALID_SCENE_DOCUMENT_ID);
    assert(henka_script_state_store_get(player.project_state,(henka_script_state_identity){900U,901U},3U,&value,&present)==HENKA_SUCCESS &&
        present && value.type==HENKA_SCRIPT_STATE_VALUE_BOOL && value.as.boolean);
    assert(sandbox3d_game_authoring_read_live_state(player.coordinator,(henka_script_state_identity){4U,6U},100U,&value,&present)==HENKA_SUCCESS &&
        present && value.type==HENKA_SCRIPT_STATE_VALUE_I32 && value.as.i32==1);
    henka_camera camera_before,camera_after;assert(henka_scene_get_camera(play,&camera_before)==HENKA_SUCCESS);
    fixture_event_frame(engine,&player,"key W down");
    for(unsigned i=0U;i<15U;++i) fixture_event_frame(engine,&player,NULL);
    assert(player.dialogue.active && henka_ui_is_visible(player.dialogue_ui) && henka_ui_get_draw_rect_count(player.dialogue_ui)>0U);
    assert(henka_scene_get_camera(play,&camera_after)==HENKA_SUCCESS &&
        fabsf(camera_after.position.z-camera_before.position.z)<0.01f);
    fixture_event_frame(engine,&player,"key W up");
    fixture_event_frame(engine,&player,"key ESCAPE down");
    assert(!player.dialogue.active && player.dialogue.last_event.kind==HENKA_DIALOGUE_EVENT_CANCELLED &&
        !henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE));
    fixture_event_frame(engine,&player,"key ESCAPE up");
    for(unsigned i=0U;i<15U;++i) fixture_event_frame(engine,&player,NULL);
    assert(!player.dialogue.active && player.dialogue.last_event.revision==2U);
    sandbox3d_project_player_release_dialogue(engine,&player);
    assert(henka_engine_set_scene(engine,NULL)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stop_play(player.coordinator)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(player.coordinator);henka_scene_destroy(player.edit);
    player.coordinator=NULL;player.edit=NULL;
    /* Restored project scope survives a completely fresh coordinator and
     * graph, not just a per-instance transient cursor latch. */
    assert(sandbox3d_game_authoring_open_project_with_engine(root,engine,&player.edit,&player.coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_configure_runtime_scope(player.coordinator,player.route_scene->scope)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_configure_project_state(player.coordinator,player.project_state,
        player.route_scene->project_grants,player.route_scene->project_grant_count)==HENKA_SUCCESS);
    assert(sandbox3d_project_player_setup_dialogue(engine,&player)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_start_play(player.coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_project_player_set_spawn_camera(engine,player.coordinator,1U)==HENKA_SUCCESS);
    assert(henka_engine_set_scene(engine,sandbox3d_game_authoring_get_play_scene(player.coordinator))==HENKA_SUCCESS);
    for(unsigned i=0U;i<15U;++i) fixture_event_frame(engine,&player,NULL);
    assert(!player.dialogue.active && player.dialogue.bindings[0].delivered_revision==0U);
    sandbox3d_project_player_release_dialogue(engine,&player);
    assert(henka_engine_set_scene(engine,NULL)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stop_play(player.coordinator)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(player.coordinator);henka_scene_destroy(player.edit);
    henka_script_state_store_destroy(player.project_state);sandbox3d_project_routes_destroy(routes);
    henka_engine_destroy(engine);
    static const char* files[]={"henka.project","main.hscene","switch.lua","logic.lua","automatic.hdlg"};
    for(size_t i=0U;i<sizeof(files)/sizeof(files[0]);++i)
    {
        char path[512];(void)snprintf(path,sizeof(path),"%s/%s",root,files[i]);assert(remove(path)==0);
    }
#ifdef _WIN32
    assert(_rmdir(root)==0);
#else
    assert(rmdir(root)==0);
#endif
    puts("Automatic dialogue physical F threshold, modal capture, cancel and fresh owner PASS");
}

static void test_residence_clock(void)
{
    uint64_t number=0U,now=0U,later=0U;
    assert(henka_time_counter_to_nanoseconds(1U,3U,&number)==HENKA_SUCCESS && number==333333333U);
    assert(henka_time_counter_to_nanoseconds(UINT64_MAX-1U,UINT64_MAX,&number)==HENKA_SUCCESS && number==999999999U);
    assert(henka_time_counter_to_nanoseconds(UINT64_MAX,UINT64_MAX,&number)==HENKA_SUCCESS && number==1000000000U);
    assert(henka_time_counter_to_nanoseconds(UINT64_MAX,1U,&number)==HENKA_ERROR_NUMERIC_RANGE && number==0U);
    assert(henka_time_counter_to_nanoseconds(1U,0U,&number)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_time_monotonic_now_ns(&now)==HENKA_SUCCESS && henka_time_monotonic_now_ns(&later)==HENKA_SUCCESS && later>=now);
    sandbox3d_runtime_scene source={.clock_identity={800U,801U},.clock_key=1U};
    sandbox3d_runtime_scene destination={.clock_identity={800U,801U},.clock_key=2U};
    henka_script_state_store *state=NULL,*mirror=NULL;
    assert(henka_script_state_store_create(&state)==HENKA_SUCCESS);
    assert(sandbox3d_project_residence_prepare(&source,state)==HENKA_SUCCESS);
    sandbox3d_project_residence_clock clock={0};
    assert(sandbox3d_project_residence_sample(&clock,&source,state,100U,NULL)==HENKA_SUCCESS);
    /* A two-second renderer stall still advances real residence two seconds;
     * fixed simulation admission is not the source of this clock. */
    assert(sandbox3d_project_residence_sample(&clock,&source,state,UINT64_C(2000000100),NULL)==HENKA_SUCCESS);
    bool present=false;
    assert(henka_script_state_store_get_host_time_ns(state,source.clock_identity,source.clock_key,&number,&present)==HENKA_SUCCESS &&
        present && number==UINT64_C(2000000000));
    assert(sandbox3d_project_residence_sample(&clock,&source,state,99U,NULL)==HENKA_ERROR_INVALID_STATE);
    sandbox3d_project_residence_pause(&clock);
    /* Explicit inactive/test Step time contributes zero; new anchor only. */
    assert(sandbox3d_project_residence_sample(&clock,&source,state,UINT64_C(9000000100),NULL)==HENKA_SUCCESS);
    assert(henka_script_state_store_get_host_time_ns(state,source.clock_identity,source.clock_key,&number,&present)==HENKA_SUCCESS &&
        number==UINT64_C(2000000000));
    assert(henka_script_state_store_clone(state,&mirror)==HENKA_SUCCESS);
    assert(sandbox3d_project_residence_prepare(&destination,mirror)==HENKA_SUCCESS);
    /* A failed candidate mirror is never a second time accumulator. */
    assert(henka_script_state_store_remove(mirror,source.clock_identity,source.clock_key)==HENKA_SUCCESS);
    assert(sandbox3d_project_residence_sample(&clock,&source,state,UINT64_C(10000000100),mirror)==HENKA_ERROR_INVALID_STATE);
    assert(henka_script_state_store_get_host_time_ns(state,source.clock_identity,source.clock_key,&number,&present)==HENKA_SUCCESS &&
        number==UINT64_C(2000000000));
    henka_script_state_store_destroy(mirror);mirror=NULL;
    assert(henka_script_state_store_clone(state,&mirror)==HENKA_SUCCESS);
    assert(sandbox3d_project_residence_prepare(&destination,mirror)==HENKA_SUCCESS);
    assert(sandbox3d_project_residence_sample(&clock,&source,state,UINT64_C(11000000100),mirror)==HENKA_SUCCESS);
    assert(henka_script_state_store_get_host_time_ns(state,source.clock_identity,source.clock_key,&number,&present)==HENKA_SUCCESS &&
        number==UINT64_C(4000000000));
    assert(henka_script_state_store_get_host_time_ns(mirror,source.clock_identity,source.clock_key,&number,&present)==HENKA_SUCCESS &&
        number==UINT64_C(4000000000));
    sandbox3d_project_residence_pause(&clock);
    assert(sandbox3d_project_residence_sample(&clock,&destination,mirror,UINT64_C(15000000100),NULL)==HENKA_SUCCESS);
    assert(sandbox3d_project_residence_sample(&clock,&destination,mirror,UINT64_C(16000000100),NULL)==HENKA_SUCCESS);
    assert(henka_script_state_store_get_host_time_ns(mirror,destination.clock_identity,destination.clock_key,&number,&present)==HENKA_SUCCESS &&
        number==UINT64_C(1000000000));
    assert(henka_script_state_store_get_host_time_ns(mirror,source.clock_identity,source.clock_key,&number,&present)==HENKA_SUCCESS &&
        number==UINT64_C(4000000000));
    assert(henka_script_state_store_set_host_time_ns(mirror,destination.clock_identity,destination.clock_key,UINT64_MAX)==HENKA_SUCCESS);
    assert(sandbox3d_project_residence_sample(&clock,&destination,mirror,UINT64_C(16000000101),NULL)==HENKA_ERROR_NUMERIC_RANGE);
    henka_script_state_store_destroy(state);henka_script_state_store_destroy(mirror);
    puts("Exact monotonic counter conversion, residence stall/pause/route/overflow PASS");
}

/* Real standalone fixture: two independent timed events intentionally
 * declare reverse lexical priority, share the same due time, and use
 * distinct authored non-interactable owners. */
static void write_timed_project(const char* root)
{
    write_automatic_project(root);
    henka_scene_document* document=NULL;
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(document,root,"main.hscene")==HENKA_SUCCESS);
    henka_scene_document_object object=henka_scene_document_object_default();
    memcpy(object.name,"Second timed owner",sizeof("Second timed owner"));
    henka_scene_document_id id=0U;henka_scene_document_behavior_id behavior_id=0U;
    assert(henka_scene_document_add_object(document,&object,&id)==HENKA_SUCCESS && id==7U);
    henka_scene_document_behavior behavior=henka_scene_document_behavior_default();
    behavior.language=HENKA_SCRIPT_LANGUAGE_LUA;memcpy(behavior.asset_path,"logic.lua",sizeof("logic.lua"));
    assert(henka_scene_document_add_behavior(document,id,&behavior,&behavior_id)==HENKA_SUCCESS && behavior_id==8U);
    assert(henka_scene_document_save_file(document,root,"main.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(document);
    char path[512];(void)snprintf(path,sizeof(path),"%s/henka.project",root);
    replace_owned_manifest(path,
        "schema_version=1\nstartup_scene=main.hscene\nplayer_mode=controller\nplayer_controller_id=1\nplayer_eye_height=0.6\n"
        "project_state_enabled=true\nruntime_scene.main.path=main.hscene\nruntime_scene.main.clock.identity=800:801:1\n"
        "runtime_scene.main.project_state.4.6.3=900:901:3:bool:r\nruntime_scene.main.project_state.7.8.4=900:901:4:bool:r\n"
        "runtime_scene.main.automatic_event.a-later.owner=4\nruntime_scene.main.automatic_event.a-later.behavior=6\n"
        "runtime_scene.main.automatic_event.a-later.graph=automatic.hdlg\nruntime_scene.main.automatic_event.a-later.once_key=3\n"
        "runtime_scene.main.automatic_event.a-later.order=20\nruntime_scene.main.automatic_event.a-later.after_ms=300\n"
        "runtime_scene.main.automatic_event.z-earlier.owner=7\nruntime_scene.main.automatic_event.z-earlier.behavior=8\n"
        "runtime_scene.main.automatic_event.z-earlier.graph=automatic.hdlg\nruntime_scene.main.automatic_event.z-earlier.once_key=4\n"
        "runtime_scene.main.automatic_event.z-earlier.order=10\nruntime_scene.main.automatic_event.z-earlier.after_ms=300\n");
}

static void write_timed_routed_project(const char* root,bool broken)
{
    write_timed_project(root);
    char path[512];(void)snprintf(path,sizeof(path),"%s/switch.lua",root);
    replace_owned_manifest(path,"function OnInteract() assert(State.SetBool(50,true)==0) end");
    (void)snprintf(path,sizeof(path),"%s/return.lua",root);
    write_owned(path,"function OnInteract() assert(State.SetBool(50,true)==0) end");
    henka_scene_document* document=NULL;
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(document,root,"main.hscene")==HENKA_SUCCESS);
    henka_scene_document_behavior behavior={0};
    assert(henka_scene_document_get_behavior(document,3U,5U,&behavior)==HENKA_SUCCESS);
    memcpy(behavior.asset_path,"return.lua",sizeof("return.lua"));
    assert(henka_scene_document_set_behavior(document,3U,&behavior)==HENKA_SUCCESS);
    if(broken)
    {
        henka_scene_document_object object={0};
        assert(henka_scene_document_get_object(document,1U,&object)==HENKA_SUCCESS);
        object.character_controller.enabled=false;
        assert(henka_scene_document_set_object(document,&object)==HENKA_SUCCESS);
    }
    assert(henka_scene_document_save_file(document,root,"home.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(document);
    (void)snprintf(path,sizeof(path),"%s/henka.project",root);
    FILE* manifest=owned_file(path,"ab");assert(manifest);
    const char* routes=
        "runtime_scene.home.path=home.hscene\nruntime_scene.home.player_mode=controller\n"
        "runtime_scene.home.player_controller_id=1\nruntime_scene.home.player_eye_height=0.6\n"
        "runtime_scene.home.clock.identity=800:801:2\n"
        "runtime_route.out.source=main\nruntime_route.out.destination=home\nruntime_route.out.exit_id=3\n"
        "runtime_route.out.spawn_id=1\nruntime_route.out.condition_object=3\n"
        "runtime_route.out.condition_behavior=5\nruntime_route.out.condition_key=50\nruntime_route.out.condition_bool=true\n"
        "runtime_route.back.source=home\nruntime_route.back.destination=main\nruntime_route.back.exit_id=3\n"
        "runtime_route.back.spawn_id=1\nruntime_route.back.condition_object=3\n"
        "runtime_route.back.condition_behavior=5\nruntime_route.back.condition_key=50\nruntime_route.back.condition_bool=true\n";
    assert(fwrite(routes,1U,strlen(routes),manifest)==strlen(routes) && fclose(manifest)==0);
}

/* Generic, native authored travel witness. The same real F interaction
 * publishes the project receipt (success), or only a local shadow (denied).
 * Local-State revocation uses a permitted OnUpdate phase; project writes
 * are deliberately confined to OnInteract. */
static void write_travel_project_duration(const char* root,unsigned mode,const char* entry,const char* endpoint)
{
    write_automatic_project(root);
    char path[512];(void)snprintf(path,sizeof(path),"%s/switch.lua",root);
    if(mode==1U)
        replace_owned_manifest(path,"function OnInteract() assert(State.SetBool(1,true)==0) end");
    else if(mode==2U)
        replace_owned_manifest(path,
            "function OnInteract() assert(State.SetBool(50,true)==0) end "
            "function OnUpdate(dt) local v,p=State.GetBool(50); if v and p then "
            "assert(State.SetBool(50,false)==0) end end");
    else
        replace_owned_manifest(path,
            "function OnInteract() local n,p=State.GetI32(60); "
            "assert(State.SetI32(60,(p and n or 0)+1)==0); assert(ProjectState.SetBool(1,true)==0) end");
    (void)snprintf(path,sizeof(path),"%s/logic.lua",root);
    replace_owned_manifest(path,"-- No autonomous dialogue in this travel fixture.\n");
    (void)snprintf(path,sizeof(path),"%s/return.lua",root);
    write_owned(path,mode==3U?"function OnStart() error('fixture destination rejected') end":
        "function OnStart() assert(State.SetI32(61,1)==0) end");
    henka_scene_document* document=NULL;
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(document,root,"main.hscene")==HENKA_SUCCESS);
    henka_scene_document_behavior behavior={0};
    assert(henka_scene_document_get_behavior(document,3U,5U,&behavior)==HENKA_SUCCESS);
    memcpy(behavior.asset_path,"return.lua",sizeof("return.lua"));
    assert(henka_scene_document_set_behavior(document,3U,&behavior)==HENKA_SUCCESS);
    assert(henka_scene_document_save_file(document,root,"home.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(document);
    (void)snprintf(path,sizeof(path),"%s/henka.project",root);
    char manifest[4096];
    const int n=snprintf(manifest,sizeof(manifest),
        "schema_version=1\nstartup_scene=main.hscene\nplayer_mode=controller\nplayer_controller_id=1\nplayer_eye_height=0.6\n"
        "project_state_enabled=true\nruntime_scene.main.path=main.hscene\n"
        "runtime_scene.main.clock.identity=800:801:1\n"
        "runtime_scene.main.project_state.3.5.1=900:901:1:bool:rw\n"
        "runtime_scene.home.path=home.hscene\nruntime_scene.home.player_mode=controller\n"
        "runtime_scene.home.player_controller_id=1\nruntime_scene.home.player_eye_height=0.6\n"
        "runtime_scene.home.clock.identity=800:801:2\n"
        "runtime_route.out.source=main\nruntime_route.out.destination=home\nruntime_route.out.exit_id=3\n"
        "runtime_route.out.spawn_id=1\nruntime_route.out.condition_object=3\nruntime_route.out.condition_behavior=5\n"
        "runtime_route.out.condition_key=%u\nruntime_route.out.condition_bool=true\n"
        "runtime_route.out.condition_scope=%s\nruntime_route.out.travel.entry_seconds=%s\n"
        "runtime_route.out.travel.key.0=0,0,1.6,0,-1.5707963267948966,0,0,linear\n"
        "runtime_route.out.travel.key.1=%s,2,1.6,2,-1.5707963267948966,0,0,linear\n",
        mode==2U?50U:1U,mode==2U?"scene":"project",entry,endpoint);
    assert(n>0 && (size_t)n<sizeof(manifest));
    replace_owned_manifest(path,manifest);
}

static void write_travel_project(const char* root,unsigned mode)
{
    write_travel_project_duration(root,mode,"1","4");
}


static void write_visual_rig_fixture(const char* root,bool lights,bool articulated)
{
    henka_scene_document* document=NULL;
    assert(henka_scene_document_create(&document)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(document,root,"main.hscene")==HENKA_SUCCESS);
    henka_scene_document_object object=henka_scene_document_object_default();
    memcpy(object.name,"Native travel cabin root",sizeof("Native travel cabin root"));
    object.transform.position=(henka_vec3){-0.2f,0.99817486f,-0.1f};
    henka_scene_document_id root_id=0U,child_id=0U,gauge_id=0U;
    assert(henka_scene_document_add_object(document,&object,&root_id)==HENKA_SUCCESS);
    object=henka_scene_document_object_default();
    memcpy(object.name,"Native cabin dashboard",sizeof("Native cabin dashboard"));
    object.parent_id=root_id;object.transform.position=(henka_vec3){0.5f,0.55f,-1.5f};
    object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
    object.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
    object.source.primitive_dimensions=(henka_vec3){0.15f,0.2f,0.3f};
    assert(henka_scene_document_add_object(document,&object,&child_id)==HENKA_SUCCESS && child_id!=root_id);
    if(articulated)
    {
        memcpy(object.name,"Native path speed dial",sizeof("Native path speed dial"));
        object.transform.position=(henka_vec3){-0.5f,0.55f,-1.5f};
        assert(henka_scene_document_add_object(document,&object,&gauge_id)==HENKA_SUCCESS && gauge_id!=child_id);
    }
    if(lights)
    {
        for(uint32_t i=0U;i<5U;++i)
        {
            const bool attached=i==0U || i==4U;
            const float local_x=i==0U?-0.3f:0.3f;
            henka_scene_light_desc light={attached?HENKA_SCENE_LIGHT_SPOT:HENKA_SCENE_LIGHT_POINT,
                {-0.2f+local_x,0.99817486f+0.3f,-0.1f-0.6f},{0,-0.2f,-1},
                {1,0.9f,0.8f},10,8,0.96f,0.85f,attached, {0}};
            uint32_t slot=UINT32_MAX;
            assert(henka_scene_document_add_light(document,light,&slot)==HENKA_SUCCESS && slot==i);
        }
    }
    assert(henka_scene_document_save_file(document,root,"main.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(document);
    char path[512];(void)snprintf(path,sizeof(path),"%s/henka.project",root);
    FILE* manifest=owned_file(path,"ab");assert(manifest);
    assert(fprintf(manifest,
        "runtime_route.out.travel.rig.root=%llu\nruntime_route.out.travel.rig.offset=0.2,0.55,0.1\n"
        "runtime_route.out.travel.rig.heading.0=0\nruntime_route.out.travel.rig.heading.1=0.5\n",
        (unsigned long long)root_id)>0);
    if(lights)assert(fputs("runtime_route.out.travel.rig.light.0=-0.3,0.3,-0.6,0,-0.2,-1\n"
        "runtime_route.out.travel.rig.light.4=0.3,0.3,-0.6,0,-0.2,-1\n",manifest)>=0);
    if(articulated)assert(fprintf(manifest,
        "runtime_route.out.travel.rig.articulation.%llu=0,0,1,-0.8,0.3\n"
        "runtime_route.out.travel.rig.speed_indicator.%llu=0,0,1,-4.71238898,4\n",
        (unsigned long long)child_id,(unsigned long long)gauge_id)>0);
    assert(fclose(manifest)==0);
}
static bool travel_fixture_light_equal(henka_scene_light_desc a,henka_scene_light_desc b)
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
typedef struct travel_test_run
{
    sandbox3d_project_player player;
    unsigned mode,phase;
    uint64_t started_ns,deadline_ns,source_clock;
    henka_camera original;
    henka_vec3 original_eye;
    bool endpoint_rendered,finished,rig,lights,articulated,joint_moved,gauge_moved;
    henka_entity rig_root,rig_child,gauge;
    henka_transform original_rig,original_child,original_gauge;
    henka_scene_light_desc original_lights[5];
} travel_test_run;

static void travel_test_assert_rendered(henka_engine* engine)
{
    henka_engine_diagnostics diagnostics={0};
    assert(henka_engine_get_diagnostics(engine,&diagnostics)==HENKA_SUCCESS &&
        diagnostics.viewport_shading_mode==HENKA_VIEWPORT_SHADING_RENDERED &&
        diagnostics.rendered_scene_draw_calls>0U && diagnostics.rendered_scene_budget_dropped_entities==0U);
}

/* Called by the actual engine loop between renderer frames. The test
 * issues ordinary native input edges, never substitutes frame time,
 * diagnostics, camera sampling, interaction hits or State. */
static void travel_test_update(henka_engine* engine,double elapsed,void* data)
{
    travel_test_run* test=data;
    sandbox3d_project_player* player=&test->player;
    uint64_t now=0U;
    assert(henka_time_monotonic_now_ns(&now)==HENKA_SUCCESS && now<test->deadline_ns);
    if(test->phase==0U)
    {
        if(!test->rig)assert(henka_input_automation_apply_event(&engine->input,"key TAB down"));
        sandbox3d_project_player_frame(engine,elapsed,player);
        assert(player->result==HENKA_SUCCESS && player->submitted && player->hint_target==3U);
        if(!test->rig)
        {
            assert(henka_engine_is_mouse_captured(engine));
            assert(henka_input_automation_apply_event(&engine->input,"key TAB up"));
        }
        if(test->rig)
        {
            henka_camera current={0};
            assert(henka_scene_get_camera(sandbox3d_game_authoring_get_play_scene(player->coordinator),&current)==HENKA_SUCCESS);
            /* Actual actor settles on the authored floor before taking the
             * calibrated seat. No injected pose or elapsed time. */
            if(fabsf(current.position.y-1.54817486f)>0.0000005f)return;
        }
        test->phase=1U;return;
    }
    if(test->phase==1U)
    {
        travel_test_assert_rendered(engine);
        henka_scene* scene=sandbox3d_game_authoring_get_play_scene(player->coordinator);
        henka_scene_document_id actor=0U;
        assert(henka_scene_get_camera(scene,&test->original)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_get_player_eye(player->coordinator,&actor,&test->original_eye)==HENKA_SUCCESS && actor==1U);
        if(test->rig)
        {
            const sandbox3d_runtime_route* route=sandbox3d_project_routes_find_exit(player->routes,player->route_scene,3U);
            assert(route && sandbox3d_game_authoring_resolve_visual_rig(player->coordinator,route->travel.rig_root,true,&test->rig_root)==HENKA_SUCCESS);
            assert(henka_scene_get_entity_child_at_index(scene,test->rig_root,0U,&test->rig_child)==HENKA_SUCCESS);
            assert(henka_scene_get_entity_local_transform(scene,test->rig_root,&test->original_rig)==HENKA_SUCCESS &&
                henka_scene_get_entity_local_transform(scene,test->rig_child,&test->original_child)==HENKA_SUCCESS);
            if(test->articulated)
            {
                assert(route->travel.rig_articulation_count==2U);
                assert(sandbox3d_game_authoring_resolve_visual_rig_joint(player->coordinator,route->travel.rig_root,
                    route->travel.rig_articulations[1].document_id,true,&test->gauge)==HENKA_SUCCESS);
                assert(henka_scene_get_entity_local_transform(scene,test->gauge,&test->original_gauge)==HENKA_SUCCESS);
            }
            if(test->lights)
            {
                assert(henka_scene_get_light_count(scene)==5U);
                for(uint32_t i=0U;i<5U;++i)
                    assert(henka_scene_get_light(scene,i,&test->original_lights[i])==HENKA_SUCCESS);
            }
        }
        assert(henka_input_automation_apply_event(&engine->input,"key F down"));
        assert(henka_input_automation_apply_event(&engine->input,"key W down"));
        test->started_ns=now;
        sandbox3d_project_player_frame(engine,elapsed,player);
        assert(player->result==HENKA_SUCCESS && !player->dialogue.active);
        assert((player->travel_route!=NULL)==(test->mode!=1U));
        if(!test->rig)assert(henka_engine_is_mouse_captured(engine)==(test->mode==1U));
        if(test->mode!=1U)
        {
            henka_camera initial={0};
            assert(henka_scene_get_camera(scene,&initial)==HENKA_SUCCESS &&
                initial.position.x==test->original.position.x && initial.position.y==test->original.position.y &&
                initial.position.z==test->original.position.z &&
                initial.yaw_radians==test->original.yaw_radians &&
                initial.pitch_radians==test->original.pitch_radians &&
                initial.roll_radians==test->original.roll_radians);
            assert(!player->travel_final_submitted && player->hint_target==HENKA_INVALID_SCENE_DOCUMENT_ID);
            assert((player->travel_rig!=NULL)==test->rig);
            if(test->rig)
            {
                henka_transform live={0};
                assert(henka_scene_get_entity_local_transform(scene,test->rig_root,&live)==HENKA_SUCCESS &&
                    !memcmp(&live,&test->original_rig,sizeof(live)));
            }
        }
        test->phase=2U;return;
    }
    if(test->phase==2U)
    {
        if(test->mode==1U)
        {
            assert(henka_input_automation_apply_event(&engine->input,"key F up"));
            assert(henka_input_automation_apply_event(&engine->input,"key W up"));
            sandbox3d_project_player_frame(engine,elapsed,player);
            assert(player->result==HENKA_SUCCESS && !player->travel_route && !strcmp(player->route_scene->path,"main.hscene"));
            test->phase=3U;return;
        }
        assert(player->travel_route && !player->dialogue.active);
        henka_scene_document_id actor=0U;henka_vec3 eye={0};
        assert(sandbox3d_game_authoring_get_player_eye(player->coordinator,&actor,&eye)==HENKA_SUCCESS && actor==1U &&
            fabsf(eye.x-test->original_eye.x)<0.01f && fabsf(eye.z-test->original_eye.z)<0.01f);
        if(test->articulated && test->mode==4U)
        {
            const henka_scene* scene=sandbox3d_game_authoring_get_play_scene(player->coordinator);
            henka_transform current={0},gauge={0};
            assert(henka_scene_get_entity_local_transform(scene,test->rig_child,&current)==HENKA_SUCCESS &&
                henka_scene_get_entity_local_transform(scene,test->gauge,&gauge)==HENKA_SUCCESS);
            test->joint_moved=test->joint_moved||fabsf(current.rotation.z-test->original_child.rotation.z)>0.00001f;
            test->gauge_moved=test->gauge_moved||fabsf(gauge.rotation.z-test->original_gauge.rotation.z)>0.00001f;
        }
        if(test->mode==4U && (!test->articulated || (test->joint_moved && test->gauge_moved)))
            assert(henka_input_automation_apply_event(&engine->input,"key ESCAPE down"));
        if(player->travel_final_submitted)
        {
            const henka_scene* scene=sandbox3d_game_authoring_get_play_scene(player->coordinator);
            henka_camera final={0};
            assert(test->mode!=4U && !test->endpoint_rendered);
            travel_test_assert_rendered(engine);
            assert(henka_scene_get_camera(scene,&final)==HENKA_SUCCESS &&
                fabsf(final.position.x-2.0f)<0.0001f && fabsf(final.position.y-1.6f)<0.0001f &&
                fabsf(final.position.z-2.0f)<0.0001f);
            assert(now-test->started_ns>=UINT64_C(150000000));
            henka_engine_diagnostics receipt={0};
            assert(henka_engine_get_diagnostics(engine,&receipt)==HENKA_SUCCESS);
            if(test->rig)
            {
                henka_transform rig_pose={0},child_pose={0},child_local={0};
                assert(henka_scene_get_entity_world_transform(scene,test->rig_root,&rig_pose)==HENKA_SUCCESS &&
                    henka_scene_get_entity_world_transform(scene,test->rig_child,&child_pose)==HENKA_SUCCESS &&
                    henka_scene_get_entity_local_transform(scene,test->rig_child,&child_local)==HENKA_SUCCESS);
                const henka_quat heading=henka_quat_from_axis_angle((henka_vec3){0,1,0},0.5f);
                const henka_vec3 seat=henka_vec3_add(rig_pose.position,henka_quat_rotate_vec3(rig_pose.rotation,(henka_vec3){0.2f,0.55f,0.1f}));
                const henka_vec3 child_expected=henka_vec3_add(rig_pose.position,henka_quat_rotate_vec3(rig_pose.rotation,test->original_child.position));
                assert(henka_vec3_length(henka_vec3_subtract(seat,final.position))<0.00001f &&
                    henka_vec3_length(henka_vec3_subtract(child_expected,child_pose.position))<0.00001f &&
                    fabsf(rig_pose.rotation.y-heading.y)<0.00001f && fabsf(rig_pose.rotation.w-heading.w)<0.00001f &&
                    fabsf(final.yaw_radians+1.57079632679f)<0.00001f &&
                    receipt.rendered_scene_draw_calls>=4U);
                if(test->articulated)
                {
                    const henka_quat expected=henka_quat_from_axis_angle((henka_vec3){0,0,1},-0.8f);
                    assert(fabsf(child_local.rotation.z-expected.z)<0.00001f &&
                        fabsf(child_local.rotation.w-expected.w)<0.00001f &&
                        !memcmp(&child_local.position,&test->original_child.position,sizeof(child_local.position)) &&
                        !memcmp(&child_local.scale,&test->original_child.scale,sizeof(child_local.scale)));
                    henka_transform gauge={0};
                    assert(henka_scene_get_entity_local_transform(scene,test->gauge,&gauge)==HENKA_SUCCESS &&
                        !memcmp(&gauge,&test->original_gauge,sizeof(gauge)));
                    puts("Rendered native route articulation reached authored sweep; speed gauge stopped PASS");
                }
                else assert(!memcmp(&child_local,&test->original_child,sizeof(child_local)));
                if(test->lights)
                {
                    assert(henka_scene_get_light_count(scene)==5U);
                    for(uint32_t i=0U;i<5U;++i)
                    {
                        henka_scene_light_desc seen={0};
                        assert(henka_scene_get_light(scene,i,&seen)==HENKA_SUCCESS);
                        if(i==0U || i==4U)
                        {
                            henka_scene_light_desc expected=test->original_lights[i];
                            const henka_vec3 position=henka_vec3_add(rig_pose.position,
                                henka_quat_rotate_vec3(rig_pose.rotation,(henka_vec3){i==0U?-0.3f:0.3f,0.3f,-0.6f}));
                            const henka_vec3 direction=henka_vec3_normalize(henka_quat_rotate_vec3(rig_pose.rotation,
                                henka_vec3_normalize((henka_vec3){0,-0.2f,-1})));
                            assert(henka_vec3_length(henka_vec3_subtract(position,seen.position))<0.00001f &&
                                henka_vec3_length(henka_vec3_subtract(direction,seen.direction))<0.00001f);
                            expected.position=seen.position;expected.direction=seen.direction;
                            assert(travel_fixture_light_equal(seen,expected));
                        }
                        else assert(travel_fixture_light_equal(seen,test->original_lights[i]));
                    }
                    puts("Native inline+extended attached spot positions/directions and photometry PASS");
                }
                printf("Native cabin endpoint world seat=(%.6f,%.6f,%.6f) heading=%.6f independent camera yaw=%.6f draws=%u\n",
                    (double)seat.x,(double)seat.y,(double)seat.z,0.5,(double)final.yaw_radians,receipt.rendered_scene_draw_calls);
            }
            printf("Rendered travel endpoint mode=%u draws=%u dropped=%u elapsed_ns=%llu\n",
                test->mode,receipt.rendered_scene_draw_calls,receipt.rendered_scene_budget_dropped_entities,
                (unsigned long long)(now-test->started_ns));
            test->endpoint_rendered=true;
        }
        sandbox3d_project_player_frame(engine,elapsed,player);
        assert(player->result==HENKA_SUCCESS && !player->dialogue.active);
        if(player->travel_route)return;
        assert(test->endpoint_rendered==(test->mode!=4U));
        if(test->mode==0U)
        {
            bool present=false;uint64_t destination_clock=1U;
            assert(!strcmp(player->route_scene->path,"home.hscene") && player->route_render_pending);
            assert(henka_script_state_store_get_host_time_ns(player->project_state,
                (henka_script_state_identity){800U,801U},1U,&test->source_clock,&present)==HENKA_SUCCESS &&
                present && test->source_clock>=UINT64_C(150000000));
            assert(henka_script_state_store_get_host_time_ns(player->project_state,
                (henka_script_state_identity){800U,801U},2U,&destination_clock,&present)==HENKA_SUCCESS &&
                present && destination_clock==0U);
        }
        else
        {
            henka_scene* scene=sandbox3d_game_authoring_get_play_scene(player->coordinator);
            henka_camera restored={0};
            assert(!strcmp(player->route_scene->path,"main.hscene") &&
                henka_scene_get_camera(scene,&restored)==HENKA_SUCCESS &&
                restored.position.x==test->original.position.x && restored.position.y==test->original.position.y &&
                restored.position.z==test->original.position.z &&
                restored.yaw_radians==test->original.yaw_radians &&
                restored.pitch_radians==test->original.pitch_radians &&
                restored.roll_radians==test->original.roll_radians);
            assert(!henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE));
            if(test->rig)
            {
                henka_transform root_pose={0},child_pose={0};
                assert(henka_scene_get_entity_local_transform(scene,test->rig_root,&root_pose)==HENKA_SUCCESS &&
                    henka_scene_get_entity_local_transform(scene,test->rig_child,&child_pose)==HENKA_SUCCESS &&
                    !memcmp(&root_pose,&test->original_rig,sizeof(root_pose)) &&
                    !memcmp(&child_pose,&test->original_child,sizeof(child_pose)));
                if(test->articulated && test->mode==4U)
                {
                    henka_transform gauge={0};
                    assert(test->joint_moved && test->gauge_moved &&
                        henka_scene_get_entity_local_transform(scene,test->gauge,&gauge)==HENKA_SUCCESS &&
                        !memcmp(&gauge,&test->original_gauge,sizeof(gauge)));
                    puts("Cancelled moving articulation and speed dial; exact original poses restored PASS");
                }
                if(test->lights)
                {
                    assert(henka_scene_get_light_count(scene)==5U);
                    for(uint32_t i=0U;i<5U;++i)
                    {
                        henka_scene_light_desc seen={0};
                        assert(henka_scene_get_light(scene,i,&seen)==HENKA_SUCCESS &&
                            travel_fixture_light_equal(seen,test->original_lights[i]));
                    }
                }
            }
        }
        assert(player->route_release_input && !player->travel_player && !player->travel_path && !player->travel_rig);
        test->phase=3U;return;
    }
    if(test->phase==3U)
    {
        /* The destination (or restored source on failures) has now rendered
         * through the actual engine. Held F/W must not cause reactivation. */
        travel_test_assert_rendered(engine);
        sandbox3d_project_player_frame(engine,elapsed,player);
        assert(player->result==HENKA_SUCCESS && !player->travel_route && !player->dialogue.active);
        assert(!strcmp(player->route_scene->path,test->mode==0U?"home.hscene":"main.hscene"));
        assert(henka_input_automation_apply_event(&engine->input,"key F up"));
        assert(henka_input_automation_apply_event(&engine->input,"key W up"));
        if(test->mode==4U)assert(henka_input_automation_apply_event(&engine->input,"key ESCAPE up"));
        test->phase=4U;return;
    }
    assert(test->phase==4U);
    const bool was_captured=henka_engine_is_mouse_captured(engine);
    assert(henka_input_automation_apply_event(&engine->input,"key ESCAPE down"));
    sandbox3d_project_player_frame(engine,elapsed,player);
    if(was_captured)
    {
        /* A denied route retains the user's opt-in capture. Escape releases
         * capture, then a fresh Escape edge performs the existing save-exit. */
        assert(test->mode==1U && !test->rig && player->result==HENKA_SUCCESS &&
            !henka_engine_is_mouse_captured(engine) && !player->progress_exit_requested &&
            !henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE));
        assert(henka_input_automation_apply_event(&engine->input,"key ESCAPE up"));
        return;
    }
    assert(player->result==HENKA_SUCCESS && player->progress_exit_requested && player->submitted);
    test->finished=true;
}

static void test_travel_case(unsigned mode,bool rig,bool lights,bool articulated)
{
    char root[256],path[512];
    (void)snprintf(root,sizeof(root),"native-travel-%llu-%u-%u",(unsigned long long)time(NULL),mode,articulated?3U:lights?2U:rig?1U:0U);
    /* Short expressly test-only authored key times; production fixture
     * exports and actual monotonic execution remain unchanged. */
    write_travel_project_duration(root,mode==4U?0U:mode,"0.05",articulated && mode==4U?"4":"0.1");
    if(rig)write_visual_rig_fixture(root,lights,articulated);
    static const char* authored[]={"henka.project","main.hscene","home.hscene","switch.lua","logic.lua","return.lua","automatic.hdlg"};
    unsigned char before[sizeof(authored)/sizeof(authored[0])][8192];
    size_t sizes[sizeof(authored)/sizeof(authored[0])];
    for(size_t i=0U;i<sizeof(authored)/sizeof(authored[0]);++i)
    {
        (void)snprintf(path,sizeof(path),"%s/%s",root,authored[i]);
        sizes[i]=read_exact(path,before[i],sizeof(before[i]));
    }
    const size_t baseline=henka_memory_get_allocation_count();
    travel_test_run test={0};test.mode=mode;test.rig=rig;test.lights=lights;test.articulated=articulated;
    sandbox3d_project_player* player=&test.player;
    henka_engine_config config={0};
    config.application_name="Native rendered route travel fixture";config.asset_base_path=".";
    config.window_width=320;config.window_height=240;config.window_start_hidden=true;
    config.on_update=travel_test_update;config.user_data=&test;
    henka_engine* engine=NULL;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_open_project_with_engine(root,engine,&player->edit,&player->coordinator)==HENKA_SUCCESS);
    henka_settings* manifest=NULL;sandbox3d_project_routes* routes=NULL;
    assert(sandbox3d_game_authoring_read_runtime_manifest(player->coordinator,&manifest)==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,manifest,"main.hscene",&routes)==HENKA_SUCCESS);
    henka_settings_destroy(manifest);
    player->routes=routes;player->route_scene=&routes->scenes[routes->startup];player->route_project_root=root;
    assert(henka_script_progress_create(routes->scene_count,&player->snapshots)==HENKA_SUCCESS);
    assert(henka_script_progress_enable_project_state(player->snapshots)==HENKA_SUCCESS);
    assert(henka_script_state_store_create(&player->project_state)==HENKA_SUCCESS);
    assert(sandbox3d_project_residence_prepare(player->route_scene,player->project_state)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_configure_runtime_scope(player->coordinator,player->route_scene->scope)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_configure_project_state(player->coordinator,player->project_state,
        player->route_scene->project_grants,player->route_scene->project_grant_count)==HENKA_SUCCESS);
    assert(henka_script_progress_put_project_state(player->snapshots,player->project_state)==HENKA_SUCCESS);
    assert(sandbox3d_project_player_validate_routes(routes,player->route_scene,player->coordinator,player->edit)==HENKA_SUCCESS);
    if(rig)
    {
        henka_entity rejected=HENKA_INVALID_ENTITY;
        assert(sandbox3d_game_authoring_resolve_visual_rig(player->coordinator,1U,false,&rejected)!=HENKA_SUCCESS &&
            rejected==HENKA_INVALID_ENTITY); /* actual controller */
        assert(sandbox3d_game_authoring_resolve_visual_rig(player->coordinator,2U,false,&rejected)!=HENKA_SUCCESS &&
            rejected==HENKA_INVALID_ENTITY); /* actual static collider */
        assert(sandbox3d_game_authoring_resolve_visual_rig(player->coordinator,3U,false,&rejected)!=HENKA_SUCCESS &&
            rejected==HENKA_INVALID_ENTITY); /* actual authored behavior */
        if(articulated)
        {
            const sandbox3d_runtime_route* route=sandbox3d_project_routes_find_exit(
                player->routes,player->route_scene,3U);
            assert(route && route->travel.rig_articulation_count==2U);
            assert(sandbox3d_game_authoring_resolve_visual_rig_joint(player->coordinator,route->travel.rig_root,
                route->travel.rig_articulations[0].document_id,false,&rejected)==HENKA_SUCCESS &&
                rejected!=HENKA_INVALID_ENTITY);
            assert(sandbox3d_game_authoring_resolve_visual_rig_joint(player->coordinator,route->travel.rig_root,
                route->travel.rig_root,false,&rejected)!=HENKA_SUCCESS && rejected==HENKA_INVALID_ENTITY);
            assert(sandbox3d_game_authoring_resolve_visual_rig_joint(player->coordinator,route->travel.rig_root,
                3U,false,&rejected)!=HENKA_SUCCESS && rejected==HENKA_INVALID_ENTITY);
            assert(sandbox3d_game_authoring_resolve_visual_rig_joint(player->coordinator,route->travel.rig_root,
                route->travel.rig_articulations[0].document_id,true,&rejected)!=HENKA_SUCCESS &&
                rejected==HENKA_INVALID_ENTITY);
        }
    }
    assert(sandbox3d_project_player_setup_dialogue(engine,player)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_start_play(player->coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_project_player_set_spawn_camera(engine,player->coordinator,1U)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stage_progress_snapshot(player->coordinator,player->snapshots,"main.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_set_active_scene(player->snapshots,"main.hscene")==HENKA_SUCCESS);
    assert(henka_engine_set_scene(engine,sandbox3d_game_authoring_get_play_scene(player->coordinator))==HENKA_SUCCESS);
    assert(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    engine->input.automation_input_owned=true;
    uint64_t start=0U;
    assert(henka_time_monotonic_now_ns(&start)==HENKA_SUCCESS);
    test.deadline_ns=start+UINT64_C(30000000000);
    assert(sandbox3d_project_residence_now(&player->residence,player->route_scene,player->project_state,NULL)==HENKA_SUCCESS);
    assert(henka_engine_run(engine)==HENKA_SUCCESS && test.finished && player->result==HENKA_SUCCESS);
    assert(!player->travel_player && !player->travel_route);
    assert(sandbox3d_project_player_release_look(engine)==HENKA_SUCCESS);
    sandbox3d_project_player_release_dialogue(engine,player);
    assert(henka_engine_set_scene(engine,NULL)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stop_play(player->coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_commit_progress_snapshot(player->coordinator,player->snapshots,player->route_scene->path)==HENKA_SUCCESS);
    assert(henka_script_progress_replace_existing_project_state(player->snapshots,player->project_state)==HENKA_SUCCESS);
    /* Explicit owned checkpoint, fresh decoded collection, no synthetic
     * progress records. Failed candidates never register a destination. */
    assert(henka_script_progress_save(player->snapshots,root,"travel","fixture",NULL)==HENKA_SUCCESS);
    henka_script_progress* restored=NULL;bool present=false;
    assert(henka_script_progress_create(routes->scene_count,&restored)==HENKA_SUCCESS);
    assert(henka_script_progress_enable_project_state(restored)==HENKA_SUCCESS);
    assert(henka_script_progress_load(restored,root,"travel","fixture",NULL,&present)==HENKA_SUCCESS && present);
    assert(!strcmp(henka_script_progress_get_active_scene(restored),mode==0U?"home.hscene":"main.hscene") &&
        henka_script_progress_get_scene_count(restored)==(mode==0U?2U:1U));
    henka_script_state_store* project=NULL,*source=NULL,*destination=NULL;
    assert(henka_script_progress_clone_project_state(restored,&project,&present)==HENKA_SUCCESS && present);
    uint64_t source_ns=0U,destination_ns=0U;
    assert(henka_script_state_store_get_host_time_ns(project,(henka_script_state_identity){800U,801U},1U,&source_ns,&present)==HENKA_SUCCESS &&
        present && source_ns>0U && (mode!=0U || source_ns==test.source_clock));
    assert(henka_script_state_store_get_host_time_ns(project,(henka_script_state_identity){800U,801U},2U,&destination_ns,&present)==HENKA_SUCCESS &&
        present==(mode==0U));
    henka_script_state_value value={0};
    assert(henka_script_state_store_get(project,(henka_script_state_identity){900U,901U},1U,&value,&present)==HENKA_SUCCESS &&
        present==(mode!=1U && mode!=2U));
    if(present)assert(value.type==HENKA_SCRIPT_STATE_VALUE_BOOL && value.as.boolean);
    assert(henka_script_progress_clone_scene(restored,"main.hscene",&source,&present)==HENKA_SUCCESS && present);
    assert(henka_script_state_store_get(source,(henka_script_state_identity){3U,5U},mode==1U?1U:mode==2U?50U:60U,&value,&present)==HENKA_SUCCESS && present);
    if(mode==1U || mode==2U)assert(value.type==HENKA_SCRIPT_STATE_VALUE_BOOL && value.as.boolean==(mode==1U));
    else assert(value.type==HENKA_SCRIPT_STATE_VALUE_I32 && value.as.i32==1);
    assert(henka_script_progress_clone_scene(restored,"home.hscene",&destination,&present)==HENKA_SUCCESS && present==(mode==0U));
    if(present)assert(henka_script_state_store_get(destination,(henka_script_state_identity){3U,5U},61U,&value,&present)==HENKA_SUCCESS &&
        present && value.type==HENKA_SCRIPT_STATE_VALUE_I32 && value.as.i32==1);
    henka_script_state_store_destroy(project);henka_script_state_store_destroy(source);henka_script_state_store_destroy(destination);
    henka_script_progress_destroy(restored);
    sandbox3d_game_authoring_destroy(player->coordinator);sandbox3d_audio_runtime_destroy(player->audio);henka_scene_destroy(player->edit);
    henka_script_state_store_destroy(player->project_state);henka_script_progress_destroy(player->snapshots);sandbox3d_project_routes_destroy(routes);
    henka_engine_destroy(engine);
    assert(henka_memory_get_allocation_count()==baseline);
    unsigned char after[sizeof(before[0])];
    for(size_t i=0U;i<sizeof(authored)/sizeof(authored[0]);++i)
    {
        (void)snprintf(path,sizeof(path),"%s/%s",root,authored[i]);
        assert(read_exact(path,after,sizeof(after))==sizes[i] && memcmp(before[i],after,sizes[i])==0);
        assert(remove(path)==0);
    }
    (void)snprintf(path,sizeof(path),"%s/saves/travel.save",root);assert(remove(path)==0);
    (void)snprintf(path,sizeof(path),"%s/saves",root);
#ifdef _WIN32
    assert(_rmdir(path)==0 && _rmdir(root)==0);
#else
    assert(rmdir(path)==0 && rmdir(root)==0);
#endif
    printf("Rendered route mode %u PASS; source ns=%llu destination ns=%llu\n",mode,
        (unsigned long long)source_ns,(unsigned long long)destination_ns);
}

/* Genuine routed player input and coordinator, deterministic 60 Hz fixture
 * updates and native renderer frames. Both HCP2 and HCP3 use the production
 * scene-snapshot ownership path; no direct mutation of live script State. */
static void routed_weather_write(const char* root,henka_weather_track tracks[2],bool global)
{
    write_automatic_project(root);
    char path[512];
    (void)snprintf(path,sizeof(path),"%s/switch.lua",root);
    replace_owned_manifest(path,global?
        "function OnInteract() local n,p=State.GetI32(60); n=(p and n or 0)+1; "
        "assert(State.SetI32(60,n)==0); assert(State.SetBool(50,n>=2)==0); "
        "if n>=2 then assert(ProjectState.SetBool(1,true)==0) end end":
        "function OnInteract() local n,p=State.GetI32(60); "
        "n=(p and n or 0)+1; assert(State.SetI32(60,n)==0); assert(State.SetBool(50,n>=2)==0) end");
    (void)snprintf(path,sizeof(path),"%s/logic.lua",root);
    replace_owned_manifest(path,"-- No autonomous dialogue in this fixture.\n");
    (void)snprintf(path,sizeof(path),"%s/return.lua",root);
    write_owned(path,"function OnInteract() assert(State.SetBool(50,true)==0) end");
    (void)snprintf(path,sizeof(path),"%s/henka.project",root);
    char manifest[2048];
    const int n=snprintf(manifest,sizeof(manifest),
        "schema_version=1\nstartup_scene=main.hscene\nplayer_mode=controller\nplayer_controller_id=1\nplayer_eye_height=0.6\n"
        "%sruntime_scene.main.path=main.hscene\n"
        "runtime_scene.home.path=home.hscene\nruntime_scene.home.player_mode=controller\n"
        "runtime_scene.home.player_controller_id=1\nruntime_scene.home.player_eye_height=0.6\n"
        "runtime_route.out.source=main\nruntime_route.out.destination=home\nruntime_route.out.exit_id=3\n"
        "runtime_route.out.spawn_id=1\nruntime_route.out.condition_object=3\nruntime_route.out.condition_behavior=5\n"
        "runtime_route.out.condition_key=50\nruntime_route.out.condition_bool=true\n"
        "runtime_route.back.source=home\nruntime_route.back.destination=main\nruntime_route.back.exit_id=3\n"
        "runtime_route.back.spawn_id=1\nruntime_route.back.condition_object=3\nruntime_route.back.condition_behavior=5\n"
        "runtime_route.back.condition_key=50\nruntime_route.back.condition_bool=true\n",
        global?"project_state_enabled=true\nruntime_scene.main.project_state.3.5.1=900:901:1:bool:rw\n":"");
    assert(n>0&&(size_t)n<sizeof(manifest));replace_owned_manifest(path,manifest);
    henka_scene_document* doc=NULL;
    assert(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(doc,root,"main.hscene")==HENKA_SUCCESS);
    henka_scene_environment_desc env=henka_scene_environment_default();env.mode=HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    env.time_of_day_hours=16.0f;
    assert(henka_scene_document_set_environment(doc,env)==HENKA_SUCCESS);
    unsigned char bytes[HENKA_WEATHER_TRACK_MAX_BYTES];
    for(size_t i=0;i<2U;++i)
    {
        henka_weather_track* track=&tracks[i];
        track->ticks_per_second=i?37U:100U;track->count=3U;
        track->keys[0].curve=HENKA_SCENE_WEATHER_HOLD;
        track->keys[1].tick=i?7U:10U;track->keys[1].curve=HENKA_SCENE_WEATHER_LINEAR;
        track->keys[1].state.precipitation.rain=i?0.6f:0.1f;
        track->keys[2].tick=10000U;track->keys[2].state.precipitation.rain=i?0.3f:0.9f;
        track->keys[2].state.precipitation.rain_offset.x=i?2.0f:19.0f;
        const char* asset=i?"home.hwtk":"main.hwtk";
        assert(henka_weather_track_save(track,root,asset,bytes,sizeof(bytes))==HENKA_SUCCESS);
        assert(henka_scene_document_bind_weather(doc,root,asset,track->keys[1].tick)==HENKA_SUCCESS);
        if(i)
        {
            henka_scene_document_behavior behavior;
            assert(henka_scene_document_get_behavior(doc,3U,5U,&behavior)==HENKA_SUCCESS);
            memcpy(behavior.asset_path,"return.lua",sizeof("return.lua"));
            assert(henka_scene_document_set_behavior(doc,3U,&behavior)==HENKA_SUCCESS);
        }
        assert(henka_scene_document_save_file(doc,root,i?"home.hscene":"main.hscene")==HENKA_SUCCESS);
    }
    henka_scene_document_destroy(doc);
}
static sandbox3d_play_weather_view routed_weather_view(sandbox3d_project_player* player,const henka_weather_track* track)
{
    sandbox3d_play_weather_view view;henka_scene_weather_state actual,expected;
    assert(sandbox3d_game_authoring_get_play_weather(player->coordinator,&view)==HENKA_SUCCESS&&view.bound&&
        view.ticks_per_second==track->ticks_per_second);
    assert(henka_scene_get_weather(sandbox3d_game_authoring_get_play_scene(player->coordinator),&actual)==HENKA_SUCCESS&&
        henka_scene_weather_sample(track->keys,track->count,0U,view.tick,&expected)==HENKA_SUCCESS&&
        actual.precipitation.rain==expected.precipitation.rain&&
        actual.precipitation.rain_offset.x==expected.precipitation.rain_offset.x);
    return view;
}
static void routed_weather_match(sandbox3d_play_weather_view a,sandbox3d_play_weather_view b)
{
    assert(a.tick==b.tick&&a.sub_tick_numerator==b.sub_tick_numerator&&a.ticks_per_second==b.ticks_per_second);
}
static void routed_weather_advance(sandbox3d_play_weather_view a,sandbox3d_play_weather_view b,uint64_t steps)
{
    const uint64_t total=a.sub_tick_numerator+steps*a.ticks_per_second;
    assert(b.tick==a.tick+total/60U&&b.sub_tick_numerator==total%60U&&a.ticks_per_second==b.ticks_per_second);
}
static void routed_weather_render(henka_engine* engine,sandbox3d_project_player* player,const char* root,const char* name)
{
    char path[512];
    const int n=snprintf(path,sizeof(path),"%s/%s",root,name);assert(n>0&&(size_t)n<sizeof(path));
    assert(henka_engine_request_frame_capture(engine,path)==HENKA_SUCCESS);
    assert(henka_renderer_begin_frame(engine->renderer)==HENKA_SUCCESS);
    henka_renderer_clear_frame(engine->renderer);
    assert(henka_renderer_draw_scene(engine->renderer,sandbox3d_game_authoring_get_play_scene(player->coordinator))==HENKA_SUCCESS);
    assert(henka_renderer_end_frame(engine->renderer)==HENKA_SUCCESS);
    travel_test_assert_rendered(engine);
}
static void routed_weather_start(henka_engine* engine,const char* root,sandbox3d_project_player* player,
    sandbox3d_project_routes* routes,bool global,bool resume)
{
    player->routes=routes;player->route_project_root=root;
    bool present=false;
    assert(henka_script_progress_create(routes->scene_count,&player->snapshots)==HENKA_SUCCESS);
    if(global)assert(henka_script_progress_enable_project_state(player->snapshots)==HENKA_SUCCESS);
    if(resume)assert(henka_script_progress_load(player->snapshots,root,"weather","native-weather",NULL,&present)==HENKA_SUCCESS&&present);
    player->route_scene=&routes->scenes[routes->startup];
    if(resume)
    {
        const char* active=henka_script_progress_get_active_scene(player->snapshots);
        for(size_t i=0;i<routes->scene_count;++i)
            if(!strcmp(active,routes->scenes[i].path))player->route_scene=&routes->scenes[i];
        assert(!strcmp(player->route_scene->path,active));
    }
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,player->route_scene->path,engine,
        &player->edit,&player->coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_configure_runtime_scope(player->coordinator,player->route_scene->scope)==HENKA_SUCCESS);
    if(global)
    {
        if(resume)assert(henka_script_progress_clone_project_state(player->snapshots,&player->project_state,&present)==HENKA_SUCCESS&&present);
        else assert(henka_script_state_store_create(&player->project_state)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_configure_project_state(player->coordinator,player->project_state,
            player->route_scene->project_grants,player->route_scene->project_grant_count)==HENKA_SUCCESS);
        assert(henka_script_progress_put_project_state(player->snapshots,player->project_state)==HENKA_SUCCESS);
    }
    assert(sandbox3d_project_player_validate_routes(routes,player->route_scene,player->coordinator,player->edit)==HENKA_SUCCESS);
    if(resume)assert(sandbox3d_game_authoring_restore_progress_snapshot(player->coordinator,player->snapshots,
        player->route_scene->path,&present)==HENKA_SUCCESS&&present);
    assert(sandbox3d_project_player_setup_dialogue(engine,player)==HENKA_SUCCESS);
    assert(sandbox3d_audio_runtime_create(player->edit,&player->audio)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_set_audio_system(player->coordinator,sandbox3d_audio_runtime_get_system(player->audio))==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_set_audio_asset_manager(player->coordinator,henka_engine_get_asset_manager(engine))==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_start_play(player->coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_project_player_set_spawn_camera(engine,player->coordinator,1U)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stage_progress_snapshot(player->coordinator,player->snapshots,player->route_scene->path)==HENKA_SUCCESS);
    assert(henka_script_progress_set_active_scene(player->snapshots,player->route_scene->path)==HENKA_SUCCESS);
    assert(henka_engine_set_scene(engine,sandbox3d_game_authoring_get_play_scene(player->coordinator))==HENKA_SUCCESS);
    assert(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    engine->input.automation_input_owned=true;
}
static void routed_weather_exit(henka_engine* engine,const char* root,sandbox3d_project_player* player,bool global)
{
    fixture_event_frame(engine,player,"key ESCAPE down");
    assert(player->progress_exit_requested&&player->submitted);
    assert(sandbox3d_project_player_release_look(engine)==HENKA_SUCCESS);
    sandbox3d_project_player_release_dialogue(engine,player);
    assert(henka_engine_set_scene(engine,NULL)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stop_play(player->coordinator)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_commit_progress_snapshot(player->coordinator,player->snapshots,player->route_scene->path)==HENKA_SUCCESS);
    if(global)assert(henka_script_progress_replace_existing_project_state(player->snapshots,player->project_state)==HENKA_SUCCESS);
    assert(henka_script_progress_save(player->snapshots,root,"weather","native-weather",NULL)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(player->coordinator);sandbox3d_audio_runtime_destroy(player->audio);
    henka_scene_destroy(player->edit);henka_script_state_store_destroy(player->project_state);
    henka_script_progress_destroy(player->snapshots);*player=(sandbox3d_project_player){0};
    reset_fixture_input(engine);
    assert(henka_input_automation_apply_event(&engine->input,"key ESCAPE up"));
}
static void routed_weather_load_routes(const char* root,sandbox3d_project_routes** routes)
{
    char path[512];henka_settings* manifest=NULL;
    assert(henka_settings_create(&manifest)==HENKA_SUCCESS);
    const int n=snprintf(path,sizeof(path),"%s/henka.project",root);assert(n>0&&(size_t)n<sizeof(path));
    assert(henka_settings_load_file(manifest,path)==HENKA_SUCCESS);
    assert(sandbox3d_project_routes_load(root,manifest,"main.hscene",routes)==HENKA_SUCCESS);
    henka_settings_destroy(manifest);
}
static void test_routed_weather(bool global,const char* retained)
{
    char owned[256],path[512];
    (void)snprintf(owned,sizeof(owned),"native-routed-weather-%llu-%u",(unsigned long long)time(NULL),global?3U:2U);
    const char* root=retained?retained:owned;
    henka_weather_track tracks[2]={0};routed_weather_write(root,tracks,global);
    static const char* authored[]={"henka.project","main.hscene","home.hscene","switch.lua","logic.lua","return.lua",
        "automatic.hdlg","main.hwtk","home.hwtk"};
    unsigned char before[sizeof(authored)/sizeof(authored[0])][8192];size_t sizes[sizeof(authored)/sizeof(authored[0])];
    for(size_t i=0;i<sizeof(authored)/sizeof(authored[0]);++i)
    {
        (void)snprintf(path,sizeof(path),"%s/%s",root,authored[i]);sizes[i]=read_exact(path,before[i],sizeof(before[i]));
    }
    const size_t baseline=henka_memory_get_allocation_count();
    henka_engine_config config={0};config.application_name="Native routed bound weather";
    config.asset_base_path=".";config.window_width=320;config.window_height=240;config.window_start_hidden=true;
    henka_engine* engine=NULL;assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    sandbox3d_project_routes* routes=NULL;routed_weather_load_routes(root,&routes);
    sandbox3d_project_player player={0};routed_weather_start(engine,root,&player,routes,global,false);
    assert(routed_weather_view(&player,&tracks[0]).tick==10U);
    fixture_event_frame(engine,&player,NULL);
    assert(player.hint_target==3U);
    sandbox3d_game_authoring* original=player.coordinator;
    const sandbox3d_play_weather_view before_denied=routed_weather_view(&player,&tracks[0]);
    fixture_event_frame(engine,&player,"key F down");
    assert(player.coordinator==original&&!strcmp(player.route_scene->path,"main.hscene")&&
        henka_script_progress_get_scene_count(player.snapshots)==1U);
    routed_weather_advance(before_denied,routed_weather_view(&player,&tracks[0]),1U);
    fixture_event_frame(engine,&player,"key F up");
    fixture_event_frame(engine,&player,NULL);
    const sandbox3d_play_weather_view main_cursor=routed_weather_view(&player,&tracks[0]);
    assert(main_cursor.sub_tick_numerator!=0U);
    routed_weather_render(engine,&player,root,"main-before.bmp");
    fixture_event_frame(engine,&player,"key F down");
    assert(player.coordinator!=original&&!strcmp(player.route_scene->path,"home.hscene")&&
        henka_script_progress_get_scene_count(player.snapshots)==2U);
    sandbox3d_play_weather_view home_initial=routed_weather_view(&player,&tracks[1]);
    assert(home_initial.tick==7U&&home_initial.sub_tick_numerator==0U);
    fixture_event_frame(engine,&player,"key F up");
    for(size_t i=0;i<5U;++i)fixture_event_frame(engine,&player,NULL);
    routed_weather_render(engine,&player,root,"home-before.bmp");
    const sandbox3d_play_weather_view home_before_exit=routed_weather_view(&player,&tracks[1]);
    routed_weather_exit(engine,root,&player,global);
    /* Nonmodal Escape exits before another simulation tick; read exactly
     * what the real save owner committed. */
    henka_script_progress* witness=NULL;bool present=false;henka_script_state_store* saved=NULL;
    assert(henka_script_progress_create(2U,&witness)==HENKA_SUCCESS);
    if(global)assert(henka_script_progress_enable_project_state(witness)==HENKA_SUCCESS);
    assert(henka_script_progress_load(witness,root,"weather","native-weather",NULL,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_progress_clone_scene(witness,"home.hscene",&saved,&present)==HENKA_SUCCESS&&present);
    henka_script_weather_checkpoint persisted={0};
    assert(henka_script_state_store_get_weather_checkpoint(saved,&persisted)==HENKA_SUCCESS);
    sandbox3d_play_weather_view home_saved={true,persisted.tick,persisted.ticks_per_second,persisted.sub_tick_numerator};
    routed_weather_match(home_before_exit,home_saved);
    henka_script_state_store_destroy(saved);henka_script_progress_destroy(witness);
    /* Fresh native engine, no retained editor, scene, coordinator or route snapshot. */
    unsigned char initial_save[8192],retained_save[8192];
    (void)snprintf(path,sizeof(path),"%s/saves/weather.save",root);
    const size_t initial_save_size=read_exact(path,initial_save,sizeof(initial_save));
    if(retained)
    {
        char first_path[512];(void)snprintf(first_path,sizeof(first_path),"%s/first-save.bin",root);
        FILE* first=owned_file(first_path,"wbx");assert(first&&fwrite(initial_save,1U,initial_save_size,first)==initial_save_size&&fclose(first)==0);
    }
    sandbox3d_project_routes_destroy(routes);routes=NULL;
    henka_engine_destroy(engine);engine=NULL;
    assert(henka_memory_get_allocation_count()==baseline);
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    routed_weather_load_routes(root,&routes);
    routed_weather_start(engine,root,&player,routes,global,true);
    assert(!strcmp(player.route_scene->path,"home.hscene"));
    if(global)
    {
        henka_script_state_value value;
        assert(henka_script_state_store_get(player.project_state,(henka_script_state_identity){900U,901U},1U,&value,&present)==HENKA_SUCCESS&&
            present&&value.type==HENKA_SCRIPT_STATE_VALUE_BOOL&&value.as.boolean);
    }
    routed_weather_match(routed_weather_view(&player,&tracks[1]),home_saved);
    routed_weather_render(engine,&player,root,"home-resumed.bmp");
    fixture_event_frame(engine,&player,NULL);
    assert(player.hint_target==3U);
    /* Changed future key retains the admitted authored initial sample, but
     * the saved prior scene's track identity must not alias it. */
    unsigned char bytes[HENKA_WEATHER_TRACK_MAX_BYTES];
    tracks[0].keys[2].state.precipitation.rain=0.5f;
    assert(henka_weather_track_save(&tracks[0],root,"main.hwtk",bytes,sizeof(bytes))==HENKA_SUCCESS);
    original=player.coordinator;
    sandbox3d_play_weather_view stale_before=routed_weather_view(&player,&tracks[1]);
    fixture_event_frame(engine,&player,"key F down");
    assert(player.coordinator==original&&!strcmp(player.route_scene->path,"home.hscene")&&
        !strcmp(henka_script_progress_get_active_scene(player.snapshots),"home.hscene"));
    routed_weather_advance(stale_before,routed_weather_view(&player,&tracks[1]),1U);
    assert(read_exact(path,retained_save,sizeof(retained_save))==initial_save_size&&!memcmp(initial_save,retained_save,initial_save_size));
    fixture_event_frame(engine,&player,"key F up");
    tracks[0].keys[2].state.precipitation.rain=0.9f;
    assert(henka_weather_track_save(&tracks[0],root,"main.hwtk",bytes,sizeof(bytes))==HENKA_SUCCESS);
    const sandbox3d_play_weather_view home_return=routed_weather_view(&player,&tracks[1]);
    routed_weather_render(engine,&player,root,"home-return.bmp");
    fixture_event_frame(engine,&player,"key F down");
    assert(!strcmp(player.route_scene->path,"main.hscene"));
    routed_weather_match(routed_weather_view(&player,&tracks[0]),main_cursor);
    routed_weather_render(engine,&player,root,"main-resumed.bmp");
    fixture_event_frame(engine,&player,"key F up");
    const sandbox3d_play_weather_view main_final=routed_weather_view(&player,&tracks[0]);
    routed_weather_advance(main_cursor,main_final,1U);
    routed_weather_exit(engine,root,&player,global);
    sandbox3d_project_routes_destroy(routes);henka_engine_destroy(engine);
    assert(henka_memory_get_allocation_count()==baseline);
    unsigned char after[sizeof(before[0])];
    for(size_t i=0;i<sizeof(authored)/sizeof(authored[0]);++i)
    {
        (void)snprintf(path,sizeof(path),"%s/%s",root,authored[i]);
        assert(read_exact(path,after,sizeof(after))==sizes[i]&&!memcmp(after,before[i],sizes[i]));
        if(!retained)assert(remove(path)==0);
    }
    (void)snprintf(path,sizeof(path),"%s/saves/weather.save",root);
    const size_t count=read_exact(path,after,sizeof(after));
    assert(count>32U&&!memcmp(after,global?"HCP3":"HCP2",4U));
    witness=NULL;saved=NULL;
    assert(henka_script_progress_create(2U,&witness)==HENKA_SUCCESS);
    if(global)assert(henka_script_progress_enable_project_state(witness)==HENKA_SUCCESS);
    assert(henka_script_progress_load(witness,root,"weather","native-weather",NULL,&present)==HENKA_SUCCESS&&present);
    assert(!strcmp(henka_script_progress_get_active_scene(witness),"main.hscene")&&
        henka_script_progress_get_scene_count(witness)==2U);
    for(size_t i=0;i<2U;++i)
    {
        assert(henka_script_progress_clone_scene(witness,i?"home.hscene":"main.hscene",&saved,&present)==HENKA_SUCCESS&&present);
        assert(henka_script_state_store_get_weather_checkpoint(saved,&persisted)==HENKA_SUCCESS&&
            !strcmp(persisted.relative_path,i?"home.hwtk":"main.hwtk")&&persisted.initial_tick==(i?7U:10U));
        const sandbox3d_play_weather_view final_view={true,persisted.tick,persisted.ticks_per_second,persisted.sub_tick_numerator};
        routed_weather_match(final_view,i?home_return:main_final);
        henka_script_state_store_destroy(saved);saved=NULL;
    }
    henka_script_progress_destroy(witness);assert(henka_memory_get_allocation_count()==baseline);
    printf("Native routed weather HCP%u: denied/stale retained, main saved/resumed=%llu/%u, home cold=%llu/%u return=%llu/%u, authored bytes exact\n",
        global?3U:2U,(unsigned long long)main_cursor.tick,main_cursor.sub_tick_numerator,
        (unsigned long long)home_saved.tick,home_saved.sub_tick_numerator,
        (unsigned long long)home_return.tick,home_return.sub_tick_numerator);
    if(!retained)
    {
        assert(remove(path)==0);
        static const char* captures[]={"main-before.bmp","home-before.bmp","home-resumed.bmp","home-return.bmp","main-resumed.bmp"};
        for(size_t i=0;i<sizeof(captures)/sizeof(captures[0]);++i)
        {(void)snprintf(path,sizeof(path),"%s/%s",root,captures[i]);assert(remove(path)==0);}
        (void)snprintf(path,sizeof(path),"%s/saves",root);
#if defined(_WIN32)
        assert(_rmdir(path)==0&&_rmdir(root)==0);
#else
        assert(rmdir(path)==0&&rmdir(root)==0);
#endif
    }
}

static void test_native_billiards_camera_framing(void)
{
    const sandbox3d_billiards_view view={.table_center={-1.4f,-2.128f,-2.91f},
        .table_half_extents={1.32f,.02f,.72f}};
    const int dims[][2]={{1280,720},{640,480},{320,640}};
    for(size_t i=0;i<sizeof dims/sizeof dims[0];++i)
    {
        henka_camera camera;
        assert(sandbox3d_pool_camera(&view,dims[i][0],dims[i][1],&camera)==HENKA_SUCCESS);
        assert(camera.projection_mode==HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC&&henka_camera_is_valid(&camera));
        for(int x=-1;x<=1;x+=2)for(int z=-1;z<=1;z+=2)
        {
            henka_vec2 screen;
            const henka_vec3 p={view.table_center.x+x*view.table_half_extents.x,view.table_center.y,
                view.table_center.z+z*view.table_half_extents.z};
            assert(henka_camera_world_to_screen(&camera,dims[i][0],dims[i][1],p,&screen,NULL)==HENKA_SUCCESS);
            assert(screen.x>0&&screen.x<dims[i][0]&&screen.y>0&&screen.y<dims[i][1]);
        }
    }
}

static void test_owned_pose_observation(void)
{
    sandbox3d_project_pose_observation observation={0};
    sandbox3d_runtime_scene one={0},two={0};
    henka_camera camera=henka_camera_create_perspective(60.0f*HENKA_DEG_TO_RAD,1.0f,.1f,100.0f);
    assert(!sandbox3d_project_pose_observe(&observation,false,&one,97U,&camera,0U));
    assert(!observation.valid);
    assert(sandbox3d_project_pose_observe(&observation,true,&one,97U,&camera,0U));
    assert(!sandbox3d_project_pose_observe(&observation,true,&one,97U,&camera,0U));
    camera.position.z+=.59f;
    assert(sandbox3d_project_pose_observe(&observation,true,&one,97U,&camera,0U));
    assert(observation.camera.position.z==camera.position.z);
    assert(sandbox3d_project_pose_observe(&observation,true,&one,97U,&camera,1062U));
    assert(sandbox3d_project_pose_observe(&observation,true,&one,97U,&camera,0U));
    camera.yaw_radians+=.2f;
    assert(sandbox3d_project_pose_observe(&observation,true,&one,97U,&camera,0U));
    assert(sandbox3d_project_pose_observe(&observation,true,&two,97U,&camera,0U));
    assert(sandbox3d_project_pose_observe(&observation,true,&two,98U,&camera,0U));
    assert(!sandbox3d_project_pose_observe(&observation,true,&two,98U,&camera,0U));
    camera.position.z=NAN;
    assert(!sandbox3d_project_pose_observe(&observation,true,&two,98U,&camera,0U));
}

int main(int argc,char** argv)
{
    test_owned_pose_observation();
    test_native_billiards_camera_framing();
    /* Also exercise the native hidden player check on an owner-supplied
     * project without loading editor UI or changing the project. */
    if (argc==3 && !strcmp(argv[1],"--check-project"))
        return sandbox3d_run_project(argv[2],true);
    if(argc==3 && !strcmp(argv[1],"--retain-automatic-dialogue"))
    { write_automatic_project(argv[2]);return 0; }
    if(argc==3 && !strcmp(argv[1],"--retain-routed-automatic-dialogue"))
    { write_automatic_routed_project(argv[2]);return 0; }
    if(argc==3 && !strcmp(argv[1],"--retain-conditioned-dialogue"))
    { write_conditioned_project(argv[2]);return 0; }
    if(argc==3 && !strcmp(argv[1],"--retain-timed-dialogue"))
    {write_timed_project(argv[2]);return 0;}
    if(argc==3 && !strcmp(argv[1],"--retain-timed-routed-dialogue"))
    {write_timed_routed_project(argv[2],false);return 0;}
    if(argc==3 && !strcmp(argv[1],"--retain-timed-broken-route"))
    {write_timed_routed_project(argv[2],true);return 0;}
    if(argc==3 && !strcmp(argv[1],"--retain-travel-project"))
    {write_travel_project(argv[2],0U);return 0;}
    if(argc==3 && !strcmp(argv[1],"--retain-travel-denied"))
    {write_travel_project(argv[2],1U);return 0;}
    if(argc==3 && !strcmp(argv[1],"--retain-travel-revoked"))
    {write_travel_project(argv[2],2U);return 0;}
    if(argc==3 && !strcmp(argv[1],"--retain-travel-broken"))
    {write_travel_project(argv[2],3U);return 0;}
    if(argc==2&&!strcmp(argv[1],"--test-routed-weather"))
    {test_routed_weather(false,NULL);test_routed_weather(true,NULL);return 0;}
    if(argc==3&&!strcmp(argv[1],"--retain-routed-weather-hcp2"))
    {test_routed_weather(false,argv[2]);return 0;}
    if(argc==3&&!strcmp(argv[1],"--retain-routed-weather-hcp3"))
    {test_routed_weather(true,argv[2]);return 0;}
    if(argc==2 && !strcmp(argv[1],"--test-route-travel"))
    {for(unsigned mode=0U;mode<5U;++mode)test_travel_case(mode,false,false,false);return 0;}
    if(argc==2 && !strcmp(argv[1],"--test-route-visual-rig"))
    {for(unsigned mode=0U;mode<5U;++mode)if(mode!=1U)test_travel_case(mode,true,false,false);return 0;}
    if(argc==2 && !strcmp(argv[1],"--test-route-rig-lights"))
    {for(unsigned mode=0U;mode<5U;++mode)if(mode!=1U)test_travel_case(mode,true,true,false);return 0;}
    if(argc==2 && !strcmp(argv[1],"--test-route-rig-articulation"))
    {for(unsigned mode=0U;mode<5U;++mode)if(mode!=1U)test_travel_case(mode,true,true,true);return 0;}
    assert(argc==1);
    test_progress_lock_and_paths();
    test_residence_clock();
    test_automatic_player();
    test_conditioned_player();
    assert(!sandbox3d_automation_input_is_owned());
    const size_t baseline=henka_memory_get_allocation_count();
    sandbox3d_project_player player={0};
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    config.application_name="Native project player bounded audio";
    config.window_width=320;
    config.window_height=240;
    config.window_start_hidden=true;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(henka_scene_create(&player.edit)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_create_with_engine(player.edit,"",engine,&player.coordinator)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_perspective(1.0f,4.0f/3.0f,0.1f,100.0f);
    camera.position=(henka_vec3){0.0f,0.0f,5.0f};
    assert(henka_camera_look_at(&camera,(henka_vec3){0.0f,0.0f,0.0f}));
    assert(henka_scene_set_camera(player.edit,&camera)==HENKA_SUCCESS);
    assert(sandbox3d_audio_runtime_create(player.edit,&player.audio)==HENKA_SUCCESS);
    assert(sandbox3d_audio_runtime_is_output_available(player.audio));
    assert(sandbox3d_game_authoring_set_audio_system(player.coordinator,
        sandbox3d_audio_runtime_get_system(player.audio))==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_set_audio_asset_manager(player.coordinator,
        henka_engine_get_asset_manager(engine))==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_start_play(player.coordinator)==HENKA_SUCCESS);
    assert(henka_engine_set_scene(engine,sandbox3d_game_authoring_get_play_scene(player.coordinator))==HENKA_SUCCESS);
    /* Pump faster than device consumption, but always through the real
     * runtime's default bounded queue. The OS audio thread may consume
     * between setup and player frame, so require an observed rejection in
     * the player frame itself rather than assume queue pressure persists. */
    bool observed=false;
    for (unsigned attempt=0U;attempt<16U && !observed;++attempt)
    {
        bool saturated=false;
        for (unsigned i=0U;i<200U;++i)
        {
            const henka_result r=sandbox3d_audio_runtime_pump(player.audio,0.25);
            if (r==HENKA_ERROR_LIMIT) {saturated=true;break;}
            assert(r==HENKA_SUCCESS);
        }
        assert(saturated);
        henka_audio_output_info before={0},after={0};
        assert(sandbox3d_audio_runtime_get_output_info(player.audio,&before)==HENKA_SUCCESS);
        sandbox3d_project_player_frame(engine,0.25,&player);
        assert(sandbox3d_audio_runtime_get_output_info(player.audio,&after)==HENKA_SUCCESS);
        observed=after.rejected_frames>before.rejected_frames;
        /* In particular the old implementation fails here on LIMIT. */
        assert(player.result==HENKA_SUCCESS);
        assert(player.submitted);
        assert(sandbox3d_game_authoring_get_play_state(player.coordinator)==SANDBOX3D_PLAY_SESSION_RUNNING);
    }
    assert(observed);
    wait_for_audio_device();
    henka_audio_output_info before={0},after={0};
    assert(sandbox3d_audio_runtime_get_output_info(player.audio,&before)==HENKA_SUCCESS);
    sandbox3d_project_player_frame(engine,0.001,&player);
    assert(player.result==HENKA_SUCCESS);
    assert(sandbox3d_audio_runtime_get_output_info(player.audio,&after)==HENKA_SUCCESS);
    assert(after.pumped_frames>before.pumped_frames && after.rejected_frames==before.rejected_frames);
    /* Negative control: a genuine simulation contract failure remains
     * fatal rather than being misclassified as optional audio pressure. */
    sandbox3d_project_player_frame(engine,-1.0,&player);
    assert(player.result==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_engine_set_scene(engine,NULL)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stop_play(player.coordinator)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(player.coordinator);
    sandbox3d_audio_runtime_destroy(player.audio);
    henka_scene_destroy(player.edit);
    henka_engine_destroy(engine);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("Project player real audio backpressure, recovery and fatal simulation control PASS");
    test_saved_controller_player(false);
    test_saved_controller_player(true);
    assert(henka_memory_get_allocation_count()==baseline);
    return 0;
}
