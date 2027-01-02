/* Synthetic articulated fit and contact witness, authored entirely through
 * the editable mesh, rig, skin and scene APIs. No likeness or game assets. */
#include <henka/input.h>

typedef struct gait_part
{
    uint32_t joint;
    float x,y,z,width,height,depth,lower,upper;
} gait_part;

static const gait_part gait_parts[]={
    {0,0,-.035f,0,.36f,.21f,.24f,.88f,.97f},
    {1,0,.26f,0,.44f,.55f,.28f,.80f,.94f},
    {1,0,.49f,.075f,.36f,.18f,.23f,.88f,.78f},
    {1,0,.54f,0,.15f,.16f,.15f,.91f,.95f},
    {2,0,.705f,-.014f,.205f,.265f,.222f,.65f,.72f},
    {3,-.103f,-.225f,0,.191f,.49f,.205f,.72f,1},
    {4,-.103f,-.675f,0,.151f,.47f,.166f,.78f,.93f},
    {5,-.103f,-.92f,-.049f,.164f,.16f,.28f,1,.64f},
    {6,.103f,-.225f,0,.191f,.49f,.205f,.72f,1},
    {7,.103f,-.675f,0,.151f,.47f,.166f,.78f,.93f},
    {8,.103f,-.92f,-.049f,.164f,.16f,.28f,1,.64f},
    {9,-.253f,.345f,0,.143f,.365f,.166f,.78f,.82f},
    {10,-.253f,.046f,-.021f,.121f,.30f,.14f,.67f,.95f},
    {10,-.253f,-.147f,-.052f,.083f,.149f,.114f,.68f,.92f},
    {11,.253f,.345f,0,.143f,.365f,.166f,.78f,.82f},
    {12,.253f,.046f,-.021f,.121f,.30f,.14f,.67f,.95f},
    {12,.253f,-.147f,-.052f,.083f,.149f,.114f,.68f,.92f},
    {1,0,.19f,-.135f,.30f,.13f,.045f,.95f,.78f}
};

enum { GAIT_SIDES=8, GAIT_RINGS=3, GAIT_VERTICES=GAIT_SIDES*GAIT_RINGS };
static void gait_part_add(henka_authoring_mesh* mesh,const gait_part* part,henka_authoring_vertex_id* ids)
{
    henka_authoring_face_id face;
    for (size_t row=0;row<GAIT_RINGS;++row)
        for (size_t i=0;i<GAIT_SIDES;++i)
        {
            const float angle=6.28318530718f*(float)i/GAIT_SIDES;
            const float r=.5f*(row==0?part->lower:row==1?1.0f:part->upper);
            const henka_vec3 pos={part->x+r*cosf(angle)*part->width,
                part->y+((float)row-1.0f)*part->height*.5f,part->z+r*sinf(angle)*part->depth};
            assert(henka_authoring_mesh_add_vertex(mesh,pos,
                (henka_vec2){(float)i/GAIT_SIDES,(float)row*.5f},0U,&ids[row*GAIT_SIDES+i])==HENKA_SUCCESS);
        }
    henka_authoring_vertex_id top[GAIT_SIDES];
    for (size_t i=0;i<GAIT_SIDES;++i)
    {
        top[i]=ids[GAIT_VERTICES-1U-i];
        for (size_t row=0;row+1U<GAIT_RINGS;++row)
        {
            size_t a=row*GAIT_SIDES+i,b=row*GAIT_SIDES+(i+1U)%GAIT_SIDES;
            const henka_authoring_vertex_id corners[]={ids[a],ids[a+GAIT_SIDES],ids[b+GAIT_SIDES],ids[b]};
            assert(henka_authoring_mesh_add_face(mesh,corners,4U,0U,true,&face)==HENKA_SUCCESS);
        }
    }
    assert(henka_authoring_mesh_add_face(mesh,ids,GAIT_SIDES,0U,false,&face)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_add_face(mesh,top,GAIT_SIDES,0U,false,&face)==HENKA_SUCCESS);
}

static void gait_bone(henka_skeleton* rig,const char* name,uint32_t parent,float x,float y,float length)
{
    henka_skeleton_bone b={0};
    b.rest=henka_transform_identity();
    b.rest.position=(henka_vec3){x,y,0};
    b.parent=parent;b.length=length;
    assert(snprintf(b.name,sizeof(b.name),"%s",name)>0);
    uint32_t index;
    assert(henka_skeleton_append(rig,&b,&index)==HENKA_SUCCESS);
}

static void gait_key(henka_skeletal_clip* clip,const henka_skeleton* rig,uint32_t bone,
    uint32_t tick,henka_vec3 axis,float angle,float height)
{
    henka_skeletal_key k={bone,tick,rig->bones[bone].rest,HENKA_SKELETAL_LINEAR};
    k.local.rotation=henka_quat_from_axis_angle(axis,angle);
    k.local.position.y+=height;
    assert(henka_skeletal_clip_set_key(clip,&k)==HENKA_SUCCESS);
}

static void gait_clips(henka_skeleton* rig,henka_skeletal_clip** clips)
{
    const henka_vec3 x={1,0,0},y={0,1,0};
    for (unsigned slot=0;slot<6;++slot)
    {
        const uint32_t duration=slot==0?2000U:slot==1?1000U:slot>=2 && slot<=4?640U:400U;
        const float cycle=slot==1?1.0f:slot>=2 && slot<=4?1.4f:0.0f;
        assert(henka_skeletal_clip_create(rig,duration,&clips[slot])==HENKA_SUCCESS);
        for (unsigned n=0;n<=40U;++n)
        {
            const uint32_t tick=n*duration/40U;
            const float t=(float)n/40.0f;
            const float swing=sinf(6.28318530718f*t);
            const float turn=slot==3?-.55f:slot==4?.55f:0.0f;
            const float lift=cycle>0.0f?-.08f-.015f*cosf(12.566370614f*t):-.04f;
            gait_key(clips[slot],rig,0,tick,y,0,lift);
            gait_key(clips[slot],rig,1,tick,y,turn*sinf(3.14159265f*t)+swing*.065f*cycle,slot?0:swing*.005f);
            gait_key(clips[slot],rig,2,tick,x,slot==5?.13f*sinf(3.14159265f*t):0,0);
            for (unsigned side=0;side<2U;++side)
            {
                const float phase=fmodf(t+.5f*side,1.0f);
                const float z=cycle*(phase<.5f?phase-.25f:.75f-phase);
                const float rise=phase>.5f?cycle*.135f*sinf(6.28318530718f*(phase-.5f)):0.0f;
                const float drop=.92f+lift-rise;
                const float reach=hypotf(z,drop);
                assert(reach<=.92f);
                const float bend=acosf(reach/.92f);
                const float thigh=atan2f(-z,drop)+bend;
                gait_key(clips[slot],rig,3U+side*3U,tick,x,thigh,0);
                gait_key(clips[slot],rig,4U+side*3U,tick,x,-2*bend,0);
                gait_key(clips[slot],rig,5U+side*3U,tick,x,2*bend-thigh,0);
                gait_key(clips[slot],rig,9U+side*2U,tick,x,
                    (side?1.0f:-1.0f)*cycle*.4f*cosf(6.28318530718f*t),0);
                gait_key(clips[slot],rig,10U+side*2U,tick,x,.16f+cycle*.25f,0);
            }
        }
    }
}
static void gait_save(henka_engine* engine,const char* root,bool rotated)
{
    enum { PARTS=sizeof(gait_parts)/sizeof(gait_parts[0]) };
    const henka_authoring_mesh_desc desc={GAIT_VERTICES*PARTS,GAIT_SIDES*5U*PARTS,
        (2U+GAIT_SIDES*2U)*PARTS,GAIT_SIDES};
    henka_authoring_vertex_id vertices[PARTS][GAIT_VERTICES];
    henka_authoring_mesh* mesh=NULL;
    assert(henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS);
    for (size_t i=0;i<PARTS;++i) gait_part_add(mesh,&gait_parts[i],vertices[i]);
    henka_skeleton rig={0};
    gait_bone(&rig,"hips",HENKA_SKELETON_NO_PARENT,0,0,.15f);
    gait_bone(&rig,"chest",0,0,.13f,.36f);
    gait_bone(&rig,"head",1,0,.47f,.22f);
    for (unsigned side=0;side<2U;++side)
    {
        gait_bone(&rig,side?"right_thigh":"left_thigh",0,side?.103f:-.103f,0,.46f);
        gait_bone(&rig,side?"right_shin":"left_shin",3U+3U*side,0,-.46f,.46f);
        gait_bone(&rig,side?"right_ankle":"left_ankle",4U+3U*side,0,-.46f,.15f);
    }
    for (unsigned side=0;side<2U;++side)
    {
        gait_bone(&rig,side?"right_sleeve":"left_sleeve",1,side?.253f:-.253f,.36f,.30f);
        gait_bone(&rig,side?"right_forearm":"left_forearm",9U+2U*side,0,-.30f,.34f);
    }
    /* Independent equipment anchor, translated off the actor axis. */
    if (rotated) gait_bone(&rig,"equipment",HENKA_SKELETON_NO_PARENT,.25f,.2f,.1f);
    henka_skin_binding* skin=NULL;
    assert(henka_skin_binding_create(mesh,&rig,1U,&skin)==HENKA_SUCCESS);
    for (size_t i=0;i<PARTS;++i)
    {
        const henka_skin_influence influence={gait_parts[i].joint,1.0f};
        const henka_skin_weights weights={1U,&influence};
        for (size_t j=0;j<GAIT_VERTICES;++j)
            assert(henka_skin_binding_set_weights(skin,vertices[i][j],&weights)==HENKA_SUCCESS);
    }
    henka_skeletal_clip* clips[6]={0};
    gait_clips(&rig,clips);
    henka_settings* metadata=NULL;
    sandbox3d_paint paint={0};
    henka_authoring_modifier_recipe recipe={0};
    assert(sandbox3d_scene_metadata_encode_rig(&recipe,&paint,NULL,NULL,NULL,&rig,&metadata)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_binding(metadata,skin)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_clips(metadata,clips,6U,0U)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_startup_clip(metadata,clips,6U,0U,HENKA_SKELETAL_LOOP)==HENKA_SUCCESS);
    sandbox3d_gait_profile profile={0,1,2,3,4,5,1.0,1.4,.001,1.75,.045,120};
    assert(sandbox3d_gait_metadata(metadata,NULL,&profile,clips,6U,0U,HENKA_SKELETAL_LOOP)==HENKA_SUCCESS);
    henka_scene* scene=NULL;
    sandbox3d_game_authoring* a=NULL;
    assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_perspective(.8f,4.0f/3.0f,.05f,100.0f);
    camera.position=(henka_vec3){3,1.4f,2};
    assert(henka_camera_look_at(&camera,(henka_vec3){0,1,0}));
    assert(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_create(scene,"",&a)==HENKA_SUCCESS);
    henka_material material=henka_material_default();
    assert(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&material.shader)==HENKA_SUCCESS);
    henka_scene_document_id ids[2]={0};
    for (unsigned i=0;i<2U;++i)
    {
        henka_entity e=henka_scene_create_entity_named(scene,i?"Floor":"Stride rig");
        henka_transform t=henka_transform_identity();
        if (!i && rotated)
            t.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},1.57079632679f);
        t.position.y=i?-.1f:1.0f;
        material.base_color=i?(henka_vec4){.26f,.28f,.32f,1}:(henka_vec4){.08f,.36f,.68f,1};
        assert(henka_scene_set_entity_transform(scene,e,t)==HENKA_SUCCESS);
        assert(henka_scene_set_entity_material(scene,e,material)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_register_entity(a,e,&ids[i])==HENKA_SUCCESS);
        henka_scene_document_object o;
        assert(sandbox3d_game_authoring_get_object_for_entity(a,e,&ids[i],&o)==HENKA_SUCCESS);
        if (i)
        {
            o.physics.enabled=true;
            o.physics.body_type=HENKA_PHYSICS_BODY_STATIC;
            o.physics.shape=HENKA_PHYSICS_SHAPE_BOX;
            o.physics.box_half_extents=(henka_vec3){12,.1f,12};
            o.physics.mass=0;
        }
        else
        {
            o.character_controller.enabled=true;
            o.character_controller.radius=.3f;
            o.character_controller.half_height=.7f;
            o.character_controller.max_speed=2.8f;
            o.character_controller.acceleration=7.8f;
            o.character_controller.deceleration=9;
            o.character_controller.jump_speed=4;
            o.character_controller.slope_limit_degrees=45;
        }
        assert(sandbox3d_game_authoring_update_object_for_entity(a,e,&o)==HENKA_SUCCESS);
    }
    const henka_authoring_mesh_desc box={16,32,16,4};
    henka_authoring_mesh* floor=NULL;
    assert(henka_authoring_mesh_create_box(&box,24,.2f,24,&floor)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry src[]={{ids[0],mesh,metadata,NULL},{ids[1],floor,NULL,NULL}};
    assert(sandbox3d_game_authoring_save_as_native_geometry(a,root,"scene.hscene",src,2U)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(a);
    henka_scene_destroy(scene);
    henka_settings_destroy(metadata);
    for (unsigned i=0;i<6U;++i) henka_skeletal_clip_destroy(clips[i]);
    henka_skin_binding_destroy(skin);
    henka_skeleton_destroy(&rig);
    henka_authoring_mesh_destroy(mesh);
    henka_authoring_mesh_destroy(floor);
}

typedef struct gait_input { bool forward,right,left; } gait_input;
static bool gait_query(void* user,uint32_t action)
{
    const gait_input* input=user;
    return (action==HENKA_INPUT_ACTION_MOVE_FORWARD && input->forward) ||
        (action==HENKA_INPUT_ACTION_MOVE_RIGHT && input->right) ||
        (action==HENKA_INPUT_ACTION_MOVE_LEFT && input->left);
}

/* A real controller reorientation can complete wholly during the initial
 * idle-to-walk fade, when the player cannot start another transition.
 * The signed authored turn must still be observed at the next boundary. */
static void gait_check_deferred_turn(sandbox3d_game_authoring* a, gait_input* input,
    henka_scene_document_id actor)
{
    for (unsigned side=0U;side<2U;++side)
    {
        assert(sandbox3d_game_authoring_start_play(a)==HENKA_SUCCESS);
        const size_t expected=side==0U?4U:3U;
        bool witnessed=false;
        double initial_yaw=0.0;
        sandbox3d_gait_observation observation;
        for (unsigned tick=0U;tick<20U;++tick)
        {
            *input=(gait_input){tick==0U,side==0U && tick>0U,side!=0U && tick>0U};
            assert(sandbox3d_game_authoring_tick_play(a)==HENKA_SUCCESS);
            assert(sandbox3d_game_authoring_observe_gait(a,actor,&observation));
            if (tick==0U) initial_yaw=observation.local_yaw;
            size_t slot;uint64_t phase;bool playing;
            assert(sandbox3d_game_authoring_get_native_clip_state(a,actor,&slot,&phase,&playing)==HENKA_SUCCESS);
            sandbox3d_native_fade fade;
            const bool fading=sandbox3d_game_authoring_get_native_fade(a,actor,&fade);
            if (slot==expected || (fading && fade.target_slot==expected)) witnessed=true;
            assert(slot!=(side==0U?3U:4U));
            if (fading) assert(fade.target_slot!=(side==0U?3U:4U));
        }
        const double change=remainder(observation.local_yaw-initial_yaw,2.0*acos(-1.0));
        /* Fixture turns approximately one quarter revolution; without the
         * deferred state both cases physically turn but never request a turn clip. */
        printf("deferred turn side=%u yaw_change=%.9g witnessed=%u\n",side,change,witnessed?1U:0U);
        fflush(stdout);
        assert(fabs(change)>1.5 && witnessed);
        *input=(gait_input){0};
        assert(sandbox3d_game_authoring_stop_play(a)==HENKA_SUCCESS);
    }
    /* Brake during the same initial fade. Deferred direction must be
     * discarded when the controller settles, never replayed on a later
     * straight restart. The actual actor position confirms the stop. */
    assert(sandbox3d_game_authoring_start_play(a)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(a);
    henka_entity entity=HENKA_INVALID_ENTITY;
    assert(sandbox3d_game_authoring_get_play_entity_for_document_id(a,actor,&entity)==HENKA_SUCCESS);
    henka_transform settled={0};
    for (unsigned tick=0U;tick<44U;++tick)
    {
        *input=(gait_input){tick==0U || tick>=24U,tick==1U,false};
        assert(sandbox3d_game_authoring_tick_play(a)==HENKA_SUCCESS);
        size_t slot;uint64_t phase;bool playing;
        assert(sandbox3d_game_authoring_get_native_clip_state(a,actor,&slot,&phase,&playing)==HENKA_SUCCESS);
        sandbox3d_native_fade fade;
        assert(slot!=3U && slot!=4U);
        if (sandbox3d_game_authoring_get_native_fade(a,actor,&fade))
            assert(fade.target_slot!=3U && fade.target_slot!=4U);
        henka_transform t;
        assert(henka_scene_get_entity_transform(play,entity,&t)==HENKA_SUCCESS);
        if (tick==7U) settled=t;
        if (tick==23U) assert(t.position.x==settled.position.x && t.position.z==settled.position.z);
    }
    *input=(gait_input){0};
    assert(sandbox3d_game_authoring_stop_play(a)==HENKA_SUCCESS);
    printf("deferred turn cancel on brake and straight restart: PASS\n");
}

static void gait_play(henka_engine* engine,const char* root,const char* output,bool equipment)
{
    henka_scene* scene=NULL;
    sandbox3d_game_authoring* a=NULL;
    assert(sandbox3d_game_authoring_open_scene_with_engine(root,"scene.hscene",engine,&scene,&a)==HENKA_SUCCESS);
    const henka_scene_document_id actor=1U;
    henka_entity live=0;
    assert(sandbox3d_game_authoring_get_entity_for_document_id(a,actor,&live)==HENKA_SUCCESS);
    henka_transform rest;
    assert(henka_scene_get_entity_transform(scene,live,&rest)==HENKA_SUCCESS);
    gait_input input={0};
    assert(sandbox3d_game_authoring_set_play_input_context(a,gait_query,&input,(henka_vec3){0,1,2})==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_start_play(a)==HENKA_SUCCESS);
    henka_scene* play=sandbox3d_game_authoring_get_play_scene(a);
    const sandbox3d_gait_profile profile={0,1,2,3,4,5,1.0,1.4,.001,1.75,.045,120};
    sandbox3d_gait_profile bad=profile;
    bad.walk=SIZE_MAX;
    assert(sandbox3d_game_authoring_bind_gait(a,actor,&bad)==HENKA_ERROR_ASSET_SOURCE);
    sandbox3d_gait_observation gait;
    assert(sandbox3d_game_authoring_observe_gait(a,actor,&gait) && !strcmp(gait.state,"idle"));
    assert(!sandbox3d_game_authoring_observe_gait(a,0U,&gait) && !gait.state);
    /* Activation must have come from the saved document alone. */
    assert(sandbox3d_game_authoring_transition_native_clip(a,actor,1U,HENKA_SKELETAL_LOOP,100U)==HENKA_ERROR_INVALID_STATE);
    assert(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    size_t last=SIZE_MAX;
    unsigned seen=0U;
    for (unsigned i=0;i<210;++i)
    {
        input.forward=i>=15 && i<98;
        input.right=i>=98 && i<140;
        if (i==42) assert(sandbox3d_game_authoring_pause_play(a)==HENKA_SUCCESS);

        const henka_result r=i==42?sandbox3d_game_authoring_step_play(a):sandbox3d_game_authoring_tick_play(a);
        assert(r==HENKA_SUCCESS);
        assert(henka_scene_is_entity_valid(play,live));
        if (i==42) assert(sandbox3d_game_authoring_resume_play(a)==HENKA_SUCCESS);
        henka_entity check;
        assert(sandbox3d_game_authoring_get_play_entity_for_document_id(a,actor,&check)==HENKA_SUCCESS && live==check);
        henka_transform t;
        assert(henka_scene_get_entity_transform(play,live,&t)==HENKA_SUCCESS);
        size_t slot;uint64_t phase;bool playing;
        assert(sandbox3d_game_authoring_get_native_clip_state(a,actor,&slot,&phase,&playing)==HENKA_SUCCESS);
        sandbox3d_native_fade fade;
        const char* const names[]={"idle","walk","run","turn_left","turn_right","stop"};
        assert(sandbox3d_game_authoring_observe_gait(a,actor,&gait));
        assert(slot<6U && !strcmp(gait.state,names[slot]) && gait.fixed_tick==(uint64_t)i+1U);
        assert(gait.phase_fraction>=0.0 && gait.phase_fraction<1.0 && isfinite(gait.local_yaw));
        const bool blending=sandbox3d_game_authoring_get_native_fade(a,actor,&fade);
        henka_mat4 l,rfoot;
        assert(sandbox3d_game_authoring_get_native_joint_model(a,actor,5U,&l)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_get_native_joint_model(a,actor,8U,&rfoot)==HENKA_SUCCESS);
        printf("step %u %zu %llu %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n",i,slot,
            (unsigned long long)phase,(int)blending,(double)t.position.x,(double)t.position.y,(double)t.position.z,
            (double)l.m[12],(double)l.m[13],(double)l.m[14],(double)rfoot.m[12],(double)rfoot.m[13],(double)rfoot.m[14]);
        if (i==75 || i==139)
        {
            henka_mat4 hips;
            assert(sandbox3d_game_authoring_get_native_joint_model(a,actor,0U,&hips)==HENKA_SUCCESS);
            const henka_vec3 facing=henka_quat_rotate_vec3(t.rotation,(henka_vec3){
                -hips.m[8]*t.scale.x,-hips.m[9]*t.scale.y,-hips.m[10]*t.scale.z});
            const double alignment=(i==75?-(double)facing.z:(double)facing.x)/hypot(facing.x,facing.z);
            printf("alignment %u %.9g\n",i,alignment);
            assert(alignment>.99999);
            if (equipment)
            {
                henka_mat4 anchor;
                assert(sandbox3d_game_authoring_get_native_joint_model(a,actor,13U,&anchor)==HENKA_SUCCESS);
                const double offset=hypot(anchor.m[12]-.25*hips.m[0],anchor.m[14]-.25*hips.m[2]);
                printf("anchor %u %.9g\n",i,offset);
                assert(offset<1e-6 && fabs(anchor.m[13]-.2)<1e-6);
                for (unsigned k=0;k<3;++k) assert(fabs(anchor.m[k]-hips.m[k])<1e-6);
            }
        }
        if (last!=slot || i==40 || i==75 || i==119 || i==209)
        {
            henka_camera camera=henka_camera_create_perspective(.83f,4.0f/3.0f,.05f,100);
            camera.position=(henka_vec3){t.position.x+2.65f,1.35f,t.position.z-1.45f};
            assert(henka_camera_look_at(&camera,(henka_vec3){t.position.x,1,t.position.z}));
            assert(henka_scene_set_camera(play,&camera)==HENKA_SUCCESS);
            char path[512];
            const int n=snprintf(path,sizeof(path),"%s/step-%03u.bmp",output,i);
            assert(n>0 && (size_t)n<sizeof(path));
            assert(fixture_render_capture(engine,play,path)==HENKA_SUCCESS);
        }
        seen|=1U<<slot;
        last=slot;
    }
    assert(sandbox3d_game_authoring_pause_play(a)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_play_native_clip(a,actor,SIZE_MAX,HENKA_SKELETAL_LOOP)==HENKA_ERROR_ASSET_SOURCE);
    assert(sandbox3d_game_authoring_observe_gait(a,actor,&gait) && gait.fixed_tick==210U);
    assert(sandbox3d_game_authoring_play_native_clip(a,actor,1U,HENKA_SKELETAL_LOOP)==HENKA_SUCCESS);
    assert(!sandbox3d_game_authoring_observe_gait(a,actor,&gait) && !gait.state);
    assert(sandbox3d_game_authoring_stop_play(a)==HENKA_SUCCESS);
    assert(!sandbox3d_game_authoring_observe_gait(a,actor,&gait));
    size_t retained=0U;
    for (unsigned cycle=0;cycle<4U;++cycle)
    {
        assert(sandbox3d_game_authoring_start_play(a)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_observe_gait(a,actor,&gait) && gait.fixed_tick==0U);
        assert(sandbox3d_game_authoring_tick_play(a)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_pause_play(a)==HENKA_SUCCESS);
        henka_mat4 before,query;
        assert(sandbox3d_game_authoring_get_native_joint_model(a,actor,5U,&before)==HENKA_SUCCESS);
        henka_memory_test_fail_after(0U);
        const henka_result failure=sandbox3d_game_authoring_play_native_clip(a,actor,1U,HENKA_SKELETAL_LOOP);
        const henka_result lookup=sandbox3d_game_authoring_get_native_joint_model(a,actor,5U,&query);
        henka_memory_test_disable_failures();
        assert(failure==HENKA_ERROR_OUT_OF_MEMORY && lookup==HENKA_SUCCESS);
        assert(!memcmp(before.m,query.m,sizeof(before.m)));
        assert(sandbox3d_game_authoring_observe_gait(a,actor,&gait) && gait.fixed_tick==1U);
        assert(sandbox3d_game_authoring_step_play(a)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_play_native_clip(a,actor,1U,HENKA_SKELETAL_LOOP)==HENKA_SUCCESS);
        assert(sandbox3d_game_authoring_stop_play(a)==HENKA_SUCCESS);
        const size_t count=henka_memory_get_allocation_count();
        printf("cycle %u retained %zu\n",cycle,count);
        if (cycle) assert(count==retained);
        retained=count;
    }
    henka_transform after;
    assert(henka_scene_get_entity_transform(scene,live,&after)==HENKA_SUCCESS);
    assert(rest.position.x==after.position.x && rest.position.y==after.position.y && rest.position.z==after.position.z);
    gait_check_deferred_turn(a,&input,actor);
    sandbox3d_game_authoring_destroy(a);
    henka_scene_destroy(scene);
    assert((seen&55U)==55U && (seen&24U)!=0U && last==0U);
}
