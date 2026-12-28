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
    unsigned char manifest_before[512],script_before[512],dialogue_before[8192];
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
    assert(player.dialogue_binding_count==(with_dialogue?1U:0U));
    assert(sandbox3d_game_authoring_start_play(player.coordinator)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(player.coordinator);
    assert(henka_engine_set_scene(engine,play)==HENKA_SUCCESS);
    /* Native engine input parser and production frame callback, not manually
     * setting actor transforms or invoking script signal/interaction helpers. */
    engine->input.automation_input_owned=true;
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
    assert(henka_input_automation_apply_event(&engine->input,"key W up"));
    assert(henka_input_automation_apply_event(&engine->input,"key F down"));
    sandbox3d_project_player_frame(engine,1.0/60.0,&player);
    assert(player.result==HENKA_SUCCESS);
    assert(henka_input_automation_apply_event(&engine->input,"key F up"));
    if (with_dialogue)
    {
        assert(player.active_dialogue && player.last_dialogue_event.kind==HENKA_DIALOGUE_EVENT_STARTED &&
            player.last_dialogue_event.graph_id==UINT64_MAX && player.last_dialogue_target==ids[3]);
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
        assert(player.last_dialogue_event.kind==HENKA_DIALOGUE_EVENT_STARTED && player.last_dialogue_event.revision==1U);
        fixture_event_frame(engine,&player,"key W up");
        fixture_event_frame(engine,&player,"button right up 400 0");
        fixture_event_frame(engine,&player,"key DOWN down");
        fixture_event_frame(engine,&player,"key DOWN up");
        fixture_event_frame(engine,&player,"key ENTER down");
        assert(player.last_dialogue_event.kind==HENKA_DIALOGUE_EVENT_CHOICE &&
            player.last_dialogue_event.choice_id==71U && player.last_dialogue_event.to_node==20U);
        fixture_event_frame(engine,&player,"key ENTER up");
        assert(player.dialogue_presentation_error_reported && player.active_dialogue);
        fixture_event_frame(engine,&player,"key W down");
        fixture_event_frame(engine,&player,"key F down");
        fixture_event_frame(engine,&player,"key F up");
        assert(player.active_dialogue && player.last_dialogue_event.choice_id==71U);
        fixture_event_frame(engine,&player,"key ESCAPE down");
        /* The engine polls Escape after the app update; the modal owns and consumes it. */
        assert(!henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE));
        assert(!player.active_dialogue && player.last_dialogue_event.kind==HENKA_DIALOGUE_EVENT_CANCELLED);
        assert(henka_scene_get_camera(play,&camera)==HENKA_SUCCESS &&
            fabsf(camera.position.x-before_modal.position.x)<0.01f &&
            fabsf(camera.position.z-before_modal.position.z)<0.01f);
        fixture_event_frame(engine,&player,"key ESCAPE up");
        fixture_event_frame(engine,&player,"key W up");
        fixture_event_frame(engine,&player,"key F down");
        assert(player.active_dialogue && player.last_dialogue_event.kind==HENKA_DIALOGUE_EVENT_STARTED &&
            player.last_dialogue_event.revision==4U);
        fixture_event_frame(engine,&player,"key F up");
        fixture_event_frame(engine,&player,"key DOWN down");
        fixture_event_frame(engine,&player,"key DOWN up");
        fixture_event_frame(engine,&player,"key DOWN down");
        fixture_event_frame(engine,&player,"key DOWN up");
        fixture_event_frame(engine,&player,"key ENTER down");
        assert(!player.active_dialogue && player.last_dialogue_event.kind==HENKA_DIALOGUE_EVENT_ENDED &&
            player.last_dialogue_event.choice_id==42U && player.last_dialogue_event.revision==5U);
        fixture_event_frame(engine,&player,"key ENTER up");
        assert(read_exact(dialogue_path,observed,capacity)==dialogue_size && memcmp(dialogue_before,observed,dialogue_size)==0);
    }
    sandbox3d_project_player_release_dialogue(engine,&player);
    assert(henka_engine_set_scene(engine,NULL)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stop_play(player.coordinator)==HENKA_SUCCESS);
    assert(read_exact(scene_path,observed,capacity)==scene_size && memcmp(original,observed,scene_size)==0);
    assert(read_exact(manifest,observed,capacity)==manifest_size && memcmp(manifest_before,observed,manifest_size)==0);
    assert(read_exact(script_path,observed,capacity)==script_size && memcmp(script_before,observed,script_size)==0);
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

int main(int argc,char** argv)
{
    /* Also exercise the native hidden player check on an owner-supplied
     * project without loading editor UI or changing the project. */
    if (argc==3 && !strcmp(argv[1],"--check-project"))
        return sandbox3d_run_project(argv[2],true);
    assert(argc==1);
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
        sandbox3d_audio_runtime_get_system_if_available(player.audio))==HENKA_SUCCESS);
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
