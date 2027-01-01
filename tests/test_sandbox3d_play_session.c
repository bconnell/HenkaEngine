#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>

#include <henka/audio.h>
#include <henka/authoring_mesh.h>
#include <henka/assets.h>
#include <henka/character_controller.h>
#include <henka/input.h>
#include <henka/memory.h>
#include <henka/physics.h>
#include <henka/scene.h>
#include <henka/scene_document.h>

#include "../examples/sandbox3d/play_session.h"
#include "../engine/src/henka_internal.h"
#include "../engine/src/core/memory_internal.h"

typedef struct test_character_controller_input
{
    bool forward;
    bool jump;
    size_t query_count;
} test_character_controller_input;

static bool test_character_controller_input_query(
    void* user_data,
    uint32_t action_id)
{
    test_character_controller_input* input =
        (test_character_controller_input*)user_data;
    if (input == NULL)
    {
        return false;
    }
    ++input->query_count;
    if (action_id == HENKA_INPUT_ACTION_MOVE_FORWARD)
    {
        return input->forward;
    }
    if (action_id == HENKA_INPUT_ACTION_MOVE_UP)
    {
        return input->jump;
    }
    return false;
}

static bool test_character_controller_play_integration(bool advanced, bool owned, bool moving_deck)
{
    henka_scene_document* document = NULL;
    sandbox3d_scene_document_bridge* bridge = NULL;
    sandbox3d_play_session* session = NULL;
    henka_scene* scene = NULL;
    henka_physics_world* physics_world = NULL;
    henka_scene_document_object ground = henka_scene_document_object_default();
    henka_scene_document_object player = henka_scene_document_object_default();
    henka_scene_document_id ground_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id player_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity ground_entity = HENKA_INVALID_ENTITY;
    henka_entity player_entity = HENKA_INVALID_ENTITY;
    henka_entity other_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id other_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_transform initial_transform = {0};
    henka_transform moved_transform = {0};
    henka_transform jump_transform = {0};
    test_character_controller_input input = {false, false, 0U};
    size_t tick_index = 0U;
    bool success = false;
    const char* failure_phase = "scene setup";
    henka_skeleton rig={0};
    henka_skeletal_clip* stride=NULL;
    henka_skeleton_pose sample={0};
    henka_skeletal_player cursor={0};
    sandbox3d_stride_clock clock={0};

    ground.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
    ground.source.primitive = HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
    ground.source.primitive_dimensions = (henka_vec3){40.0f, 1.0f, 40.0f};
    ground.physics.enabled = true;
    ground.physics.body_type = moving_deck ? HENKA_PHYSICS_BODY_KINEMATIC : HENKA_PHYSICS_BODY_STATIC;
    ground.physics.shape = HENKA_PHYSICS_SHAPE_BOX;
    ground.physics.box_half_extents = (henka_vec3){20.0f, 0.5f, 20.0f};
    ground.physics.mass = 0.0f;
    ground.transform.position = (henka_vec3){0.0f, -0.5f, 0.0f};
    player.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
    player.source.primitive = HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
    player.source.primitive_dimensions = (henka_vec3){1.0f, 2.0f, 1.0f};
    player.transform.position = (henka_vec3){0.0f, 2.0f, 0.0f};
    player.character_controller.enabled = true;
    player.character_controller.radius = 0.45f;
    player.character_controller.half_height = 0.5f;
    player.character_controller.max_speed = 2.0f;
    player.character_controller.jump_speed = 4.0f;
    player.character_controller.slope_limit_degrees = 45.0f;
    (void)snprintf(ground.name, sizeof(ground.name), "%s", "Controller Ground");
    (void)snprintf(player.name, sizeof(player.name), "%s", "Controller Player");

    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_physics_world_create(&physics_world) != HENKA_SUCCESS ||
        henka_scene_document_add_object(document, &ground, &ground_id) != HENKA_SUCCESS ||
        henka_scene_document_add_object(document, &player, &player_id) != HENKA_SUCCESS ||
        (ground_entity = henka_scene_create_entity_named(scene, ground.name)) == HENKA_INVALID_ENTITY ||
        (player_entity = henka_scene_create_entity_named(scene, player.name)) == HENKA_INVALID_ENTITY ||
        sandbox3d_scene_document_bridge_create(document, scene, &bridge) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, ground_id, ground_entity) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, player_id, player_entity) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_object(bridge, ground_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_object(bridge, player_id) != HENKA_SUCCESS ||
        sandbox3d_play_session_create(bridge, physics_world, &session) != HENKA_SUCCESS ||
        sandbox3d_play_session_set_input_context(
            session,
            test_character_controller_input_query,
            &input,
            (henka_vec3){0.0f, 1.0f, 4.0f}) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    if (owned)
    {
        failure_phase = "explicit ownership";
        henka_camera camera=henka_camera_create_perspective(1.0f,1.0f,0.1f,100.0f);
        henka_scene_document_object other = player;
        other.transform.position = (henka_vec3){0.0f,2.0f,8.0f};
        (void)snprintf(other.name,sizeof(other.name),"%s","Other Controller");
        if (henka_scene_document_add_object(document,&other,&other_id)!=HENKA_SUCCESS ||
            (other_entity=henka_scene_create_entity_named(scene,other.name))==HENKA_INVALID_ENTITY ||
            sandbox3d_scene_document_bridge_bind(bridge,other_id,other_entity)!=HENKA_SUCCESS ||
            sandbox3d_scene_document_bridge_apply_object(bridge,other_id)!=HENKA_SUCCESS ||
            sandbox3d_play_session_set_player_controller(session,ground_id,0.6f)!=HENKA_ERROR_INVALID_ARGUMENT ||
            sandbox3d_play_session_set_player_controller(session,player_id,NAN)!=HENKA_ERROR_INVALID_ARGUMENT ||
            sandbox3d_play_session_set_player_controller(session,player_id,0.6f)!=HENKA_SUCCESS) goto cleanup;
        camera.yaw_radians = 0.0f;
        camera.pitch_radians = 0.5f;
        if (henka_scene_set_camera(scene,&camera)!=HENKA_SUCCESS) goto cleanup;
    }
    if (advanced)
    {
        failure_phase = "advanced controller configuration";
        const sandbox3d_play_character_controller_config config={
            .document_id=player_id,.radius=0.45f,.half_height=0.5f,.max_speed=2,.jump_speed=4,
            .air_control=1,.slope_limit_degrees=45,.layer=1,.mask=HENKA_PHYSICS_ALL_LAYERS,
            .step_height=0.3f,.ground_snap=0.3f,.tangent_slopes=true};
        if (sandbox3d_play_session_set_physics_mode(session,SANDBOX3D_PLAY_PHYSICS_TRANSLATION)!=HENKA_SUCCESS ||
            sandbox3d_play_session_set_character_controller(session,&config)!=HENKA_SUCCESS ||
            henka_physics_world_get_continuous_collision(physics_world)) goto cleanup;
    }
    failure_phase = "explicit player eye output contract";
    {
        henka_scene_document_id eye_id = player_id;
        henka_vec3 eye = {11.0f, 22.0f, 33.0f};
        const henka_result eye_result = sandbox3d_play_session_get_player_eye(session, &eye_id, &eye);
        if (eye_result != (owned ? HENKA_ERROR_INVALID_STATE : HENKA_SUCCESS) ||
            eye_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
            eye.x != 11.0f || eye.y != 22.0f || eye.z != 33.0f) goto cleanup;
    }
    sandbox3d_character_motion motion={0};
    if (sandbox3d_play_session_get_character_motion(session,player_id,&motion)!=HENKA_ERROR_INVALID_STATE)
        goto cleanup;
    failure_phase = "Play start and collision mode";
    if (henka_scene_get_entity_transform(scene, player_entity, &initial_transform) != HENKA_SUCCESS ||
        sandbox3d_play_session_start(session) != HENKA_SUCCESS ||
        henka_physics_world_get_continuous_collision(physics_world)!=advanced)
    {
        goto cleanup;
    }

    if (moving_deck)
    {
        failure_phase = "kinematic support stride";
        input.forward=false;
        for (tick_index=0;tick_index<90;++tick_index)
            if (sandbox3d_play_session_tick(session)!=HENKA_SUCCESS) goto cleanup;
        size_t count=0;
        const henka_physics_contact* contacts=henka_physics_world_get_contacts(physics_world,&count);
        henka_physics_body_state first;
        if (!count || !contacts || henka_physics_body_get_state(physics_world,contacts[0].body_a,&first)!=HENKA_SUCCESS)
            goto cleanup;
        const henka_physics_body_id platform=first.type==HENKA_PHYSICS_BODY_KINEMATIC?
            first.id:contacts[0].body_b;
        henka_transform start,end;
        if (henka_scene_get_entity_transform(scene,player_entity,&start)!=HENKA_SUCCESS ||
            henka_physics_body_set_linear_velocity(physics_world,platform,(henka_vec3){1,0,0})!=HENKA_SUCCESS)
            goto cleanup;
        double idle=0,walk=0;
        for (tick_index=0;tick_index<120;++tick_index)
        {
            input.forward=tick_index>=60;
            if (sandbox3d_play_session_tick(session)!=HENKA_SUCCESS ||
                sandbox3d_play_session_get_character_motion(session,player_id,&motion)!=HENKA_SUCCESS ||
                !motion.grounded) goto cleanup;
            if (input.forward) walk+=motion.grounded_distance;
            else idle+=motion.grounded_distance;
        }
        if (henka_scene_get_entity_transform(scene,player_entity,&end)!=HENKA_SUCCESS) goto cleanup;
        fprintf(stderr,"support carry=%.8f idle=%.8f walk=%.8f heading=%.8f\n",
            end.position.x-start.position.x,idle,walk,motion.travel_heading);
        if (fabs(end.position.x-start.position.x-2.0)>1e-4 || idle>1e-5 ||
            walk<1.9 || fabs(walk+end.position.z-start.position.z)>1e-5 || fabs(motion.travel_heading)>1e-5 ||
            sandbox3d_play_session_stop(session)!=HENKA_SUCCESS ||
            sandbox3d_play_session_start(session)!=HENKA_SUCCESS) goto cleanup;
    }
    if (owned)
    {
        /* A genuine fixed-step character controller receives fractional
         * camera-relative speed, not a digital threshold. Invalid context
         * replacement must retain the admitted previous input. */
        failure_phase = "analog movement ownership and neutralization";
        for (tick_index=0;tick_index<90U;++tick_index)
            if (sandbox3d_play_session_tick(session)!=HENKA_SUCCESS) goto cleanup;
        const henka_vec3 observer={0.0f,1.0f,4.0f};
        henka_transform before,after,other;
        if (henka_scene_get_entity_transform(scene,player_entity,&before)!=HENKA_SUCCESS ||
            sandbox3d_play_session_set_input_context_with_stick(session,test_character_controller_input_query,
                &input,observer,(henka_vec2){0.0f,-0.5f},false)!=HENKA_SUCCESS ||
            sandbox3d_play_session_set_input_context_with_stick(session,NULL,NULL,observer,
                (henka_vec2){NAN,0.0f},false)!=HENKA_ERROR_INVALID_ARGUMENT ||
            sandbox3d_play_session_set_input_context_with_stick(session,NULL,NULL,observer,
                (henka_vec2){1.0f,1.0f},false)!=HENKA_ERROR_INVALID_ARGUMENT) goto cleanup;
        for (tick_index=0;tick_index<60U;++tick_index)
            if (sandbox3d_play_session_tick(session)!=HENKA_SUCCESS) goto cleanup;
        if (henka_scene_get_entity_transform(scene,player_entity,&after)!=HENKA_SUCCESS ||
            henka_scene_get_entity_transform(scene,other_entity,&other)!=HENKA_SUCCESS ||
            sandbox3d_play_session_get_character_motion(session,player_id,&motion)!=HENKA_SUCCESS) goto cleanup;
        fprintf(stderr,"Analog measured dx=%.9f dz=%.9f forward=%.9f other=(%.6f,%.6f)\n",
            (double)after.position.x-before.position.x,(double)after.position.z-before.position.z,
            motion.forward_speed,(double)other.position.x,(double)other.position.z);
        if (fabs((double)after.position.x-before.position.x-1.0)>0.02 ||
            fabs((double)after.position.z-before.position.z)>0.001 ||
            motion.forward_speed<=0.0 || motion.forward_speed>=2.0 || fabs(other.position.x)>0.001 ||
            fabs(other.position.z-8.0)>0.001) goto cleanup;
        fprintf(stderr,"Analog half stick: measured forward speed %.6f, travel %.6f\n",
            motion.forward_speed,(double)after.position.x-before.position.x);
        /* Digital forward wins over the opposing full stick. */
        const double half_distance=(double)after.position.x-before.position.x;
        before=after;
        input.forward=true;
        if (sandbox3d_play_session_set_input_context_with_stick(session,test_character_controller_input_query,
                &input,observer,(henka_vec2){0.0f,1.0f},false)!=HENKA_SUCCESS) goto cleanup;
        for (tick_index=0;tick_index<60U;++tick_index)
            if(sandbox3d_play_session_tick(session)!=HENKA_SUCCESS) goto cleanup;
        if (henka_scene_get_entity_transform(scene,player_entity,&after)!=HENKA_SUCCESS ||
            sandbox3d_play_session_get_character_motion(session,player_id,&motion)!=HENKA_SUCCESS ||
            fabs((double)after.position.x-before.position.x-2.0)>0.02 ||
            fabs(2.0*half_distance-((double)after.position.x-before.position.x))>0.03 ||
            motion.forward_speed<=0.0) goto cleanup;
        input.forward=false;
        if (sandbox3d_play_session_set_input_context(session,NULL,NULL,observer)!=HENKA_SUCCESS ||
            sandbox3d_play_session_tick(session)!=HENKA_SUCCESS ||
            henka_scene_get_entity_transform(scene,player_entity,&before)!=HENKA_SUCCESS) goto cleanup;
        for (tick_index=0;tick_index<60U;++tick_index)
            if(sandbox3d_play_session_tick(session)!=HENKA_SUCCESS) goto cleanup;
        if (henka_scene_get_entity_transform(scene,player_entity,&after)!=HENKA_SUCCESS ||
            fabs((double)after.position.x-before.position.x)>0.001 ||
            fabs((double)after.position.z-before.position.z)>0.001 ||
            sandbox3d_play_session_get_character_motion(session,player_id,&motion)!=HENKA_SUCCESS ||
            motion.planar_speed>0.001) goto cleanup;
        failure_phase="owner-only controller jump";
        if (sandbox3d_play_session_set_input_context_with_stick(session,NULL,NULL,observer,
                (henka_vec2){0.0f,0.0f},true)!=HENKA_SUCCESS ||
            sandbox3d_play_session_tick(session)!=HENKA_SUCCESS ||
            sandbox3d_play_session_get_character_motion(session,player_id,&motion)!=HENKA_SUCCESS ||
            motion.grounded||motion.velocity.y<=0.0f||
            henka_scene_get_entity_transform(scene,other_entity,&other)!=HENKA_SUCCESS||
            fabs(other.position.y-before.position.y)>0.01f||
            sandbox3d_play_session_stop(session)!=HENKA_SUCCESS ||
            sandbox3d_play_session_set_input_context(session,test_character_controller_input_query,&input,observer)!=HENKA_SUCCESS ||
            sandbox3d_play_session_start(session)!=HENKA_SUCCESS) goto cleanup;
    }
    failure_phase = "stride activation";
    henka_skeleton_bone bone={0};
    (void)snprintf(bone.name,sizeof(bone.name),"pelvis");
    bone.rest=henka_transform_identity();
    bone.parent=HENKA_SKELETON_NO_PARENT;
    bone.length=1.0f;
    uint32_t joint;
    henka_skeletal_key origin={0U,0U,bone.rest,HENKA_SKELETAL_LINEAR};
    henka_skeletal_key endpoint=origin;
    endpoint.tick=1000U;
    endpoint.local.position.x=1.25f;
    if (henka_skeleton_append(&rig,&bone,&joint)!=HENKA_SUCCESS ||
        henka_skeletal_clip_create(&rig,1000U,&stride)!=HENKA_SUCCESS ||
        henka_skeletal_clip_set_key(stride,&origin)!=HENKA_SUCCESS ||
        henka_skeletal_clip_set_key(stride,&endpoint)!=HENKA_SUCCESS ||
        henka_skeletal_player_start(&cursor,stride,HENKA_SKELETAL_LOOP,0U,true,&sample)!=HENKA_SUCCESS ||
        sandbox3d_play_session_bind_stride(session,player_id,&clock)!=HENKA_SUCCESS) goto cleanup;
    double traveled=0.0;
    henka_vec3 previous=initial_transform.position;
    failure_phase = "movement ticks";
    input.forward = true;
    for (tick_index = 0U; tick_index < 180U; ++tick_index)
    {
        if (sandbox3d_play_session_tick(session) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        henka_transform current;
        if (henka_scene_get_entity_transform(scene,player_entity,&current)!=HENKA_SUCCESS ||
            sandbox3d_play_session_get_character_motion(session,player_id,&motion)!=HENKA_SUCCESS) goto cleanup;
        if (motion.grounded) traveled+=hypot((double)current.position.x-previous.x,
            (double)current.position.z-previous.z);
        previous=current.position;
        if (!tick_index)
        {
            henka_skeleton_pose empty={0};
            henka_memory_test_fail_after(0U);
            const henka_result failed=sandbox3d_play_session_advance_stride(session,&clock,&cursor,1.25,0.0,&empty);
            henka_memory_test_disable_failures();
            henka_skeleton_pose_destroy(&empty);
            if (failed!=HENKA_ERROR_OUT_OF_MEMORY || clock.fixed_tick || cursor.active_phase) goto cleanup;
        }
        if (sandbox3d_play_session_advance_stride(session,&clock,&cursor,1.25,0.0,&sample)!=HENKA_SUCCESS ||
            sandbox3d_play_session_advance_stride(session,&clock,&cursor,1.25,0.0,&sample)!=HENKA_ERROR_INVALID_STATE ||
            fabs((double)sample.local[0].position.x-
                ((double)cursor.active_phase+clock.active_fraction)*.00125)>1e-6 ||
            fabs(remainder((double)cursor.active_phase+clock.active_fraction-traveled*800.0,1000.0))>1e-5)
            goto cleanup;
    }
    fprintf(stderr,"Grounded path %.9f stride phase %llu + %.9f\n",traveled,
        (unsigned long long)cursor.active_phase,clock.active_fraction);
    input.forward = false;
    failure_phase = "movement result";
    if (henka_scene_get_entity_transform(scene, player_entity, &moved_transform) != HENKA_SUCCESS ||
        (!owned && moved_transform.position.z >= initial_transform.position.z - 0.5f) ||
        (owned && (moved_transform.position.x <= initial_transform.position.x+0.5f ||
            fabsf(moved_transform.position.z-initial_transform.position.z)>0.01f)) ||
        moved_transform.position.y < 0.8f ||
        input.query_count == 0U)
    {
        goto cleanup;
    }

    if (owned)
    {
        henka_vec3 eye;
        henka_scene_document_id actor;
        henka_transform other_transform;
        failure_phase = "isolated owner movement and eye";
        if (sandbox3d_play_session_get_player_eye(session,&actor,&eye)!=HENKA_SUCCESS ||
            actor!=player_id || fabsf(eye.y-moved_transform.position.y-0.6f)>0.01f ||
            fabsf(eye.x-moved_transform.position.x)>0.01f ||
            henka_scene_get_entity_transform(scene,other_entity,&other_transform)!=HENKA_SUCCESS ||
            fabsf(other_transform.position.x)>0.01f ||
            fabsf(other_transform.position.z-8.0f)>0.01f || other_transform.position.y>=1.9f)
            goto cleanup;
    }
    failure_phase = "resolved grounded movement";
    /* Query after input release but before the next tick. The body is
     * still moving and animation must not substitute the new intent. */
    if (sandbox3d_play_session_get_character_motion(session,player_id,&motion)!=HENKA_SUCCESS ||
        !motion.grounded || motion.ground_normal.y<0.99f || motion.forward_speed<=0.0 ||
        fabs(motion.right_speed)>0.001 || fabs(motion.forward_speed-motion.planar_speed)>0.001)
        goto cleanup;
    if (sandbox3d_play_session_get_character_motion(session,ground_id,&motion)!=HENKA_ERROR_INVALID_ARGUMENT ||
        motion.planar_speed!=0.0 || motion.grounded) goto cleanup;
    failure_phase = "jump action";
    input.jump = true;
    if (sandbox3d_play_session_tick(session) != HENKA_SUCCESS ||
        henka_scene_get_entity_transform(scene, player_entity, &jump_transform) != HENKA_SUCCESS ||
        jump_transform.position.y <= moved_transform.position.y + 0.01f)
    {
        goto cleanup;
    }
    if (sandbox3d_play_session_get_character_motion(session,player_id,&motion)!=HENKA_SUCCESS ||
        motion.grounded || motion.velocity.y<=0.0f) goto cleanup;
    const uint64_t held=cursor.active_phase;
    if (sandbox3d_play_session_advance_stride(session,&clock,&cursor,1.25,0.0,&sample)!=HENKA_SUCCESS ||
        held!=cursor.active_phase) goto cleanup;
    input.jump = false;
    failure_phase = "Play stop and state restoration";
    if (sandbox3d_play_session_stop(session) != HENKA_SUCCESS ||
        henka_physics_world_get_continuous_collision(physics_world) ||
        henka_physics_world_get_body_count(physics_world) != 0U ||
        henka_scene_get_entity_transform(scene, player_entity, &jump_transform) != HENKA_SUCCESS ||
        jump_transform.position.x != initial_transform.position.x ||
        jump_transform.position.y != initial_transform.position.y ||
        jump_transform.position.z != initial_transform.position.z)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    if (!success)
    {
        fprintf(stderr,
            "character controller Play integration failed: phase=%s advanced=%u ticks=%zu queries=%zu initial=(%.4f,%.4f,%.4f) moved=(%.4f,%.4f,%.4f)\n",
            failure_phase,
            advanced ? 1U : 0U,
            tick_index,
            input.query_count,
            initial_transform.position.x,
            initial_transform.position.y,
            initial_transform.position.z,
            moved_transform.position.x,
            moved_transform.position.y,
            moved_transform.position.z);
    }
    henka_skeleton_pose_destroy(&sample);
    henka_skeletal_clip_destroy(stride);
    henka_skeleton_destroy(&rig);
    sandbox3d_play_session_destroy(session);
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(physics_world);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(document);
    return success;
}

static bool test_advanced_physics_play_overrides(void)
{
    henka_scene_document* document=NULL;
    henka_scene* scene=NULL;
    henka_physics_world* world=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;
    sandbox3d_play_session* session=NULL;
    henka_scene_document_id ids[2]={0};
    henka_entity entities[2]={0};
    bool success=false;
    if (henka_scene_document_create(&document)!=HENKA_SUCCESS ||
        henka_scene_create(&scene)!=HENKA_SUCCESS ||
        henka_physics_world_create(&world)!=HENKA_SUCCESS ||
        henka_physics_world_set_gravity(world,(henka_vec3){0,0,0})!=HENKA_SUCCESS) goto cleanup;
    for (size_t i=0;i<2;++i)
    {
        henka_scene_document_object object=henka_scene_document_object_default();
        (void)snprintf(object.name,sizeof(object.name),"Advanced physics %zu",i);
        object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
        object.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
        object.source.primitive_dimensions=(henka_vec3){1,1,1};
        object.transform.position.x=i?3.0f:0.0f;
        object.physics.enabled=true;object.physics.body_type=i?HENKA_PHYSICS_BODY_DYNAMIC:HENKA_PHYSICS_BODY_STATIC;
        object.physics.shape=HENKA_PHYSICS_SHAPE_BOX;
        object.physics.box_half_extents=(henka_vec3){0.5f,0.5f,0.5f};
        object.physics.mass=i?1.0f:0.0f;
        object.physics.material=(henka_physics_material){0,0,0,0,0};
        if (henka_scene_document_add_object(document,&object,&ids[i])!=HENKA_SUCCESS ||
            (entities[i]=henka_scene_create_entity_named(scene,object.name))==HENKA_INVALID_ENTITY) goto cleanup;
    }
    if (sandbox3d_scene_document_bridge_create(document,scene,&bridge)!=HENKA_SUCCESS) goto cleanup;
    for (size_t i=0;i<2;++i)
        if (sandbox3d_scene_document_bridge_bind(bridge,ids[i],entities[i])!=HENKA_SUCCESS ||
            sandbox3d_scene_document_bridge_apply_object(bridge,ids[i])!=HENKA_SUCCESS) goto cleanup;
    if (sandbox3d_play_session_create(bridge,world,&session)!=HENKA_SUCCESS) goto cleanup;
    sandbox3d_play_collider_override values[2]={0};
    values[0].document_id=ids[0];values[0].collider=henka_physics_collider_oriented_box((henka_vec3){0.3f,0.5f,0.5f});
    values[1].document_id=ids[1];
    henka_physics_compound_part parts[2]={0};
    for (size_t i=0;i<2;++i)
    {
        parts[i].shape=HENKA_PHYSICS_SHAPE_SPHERE;parts[i].rotation=henka_quat_identity();
        parts[i].position.x=i?0.5f:-0.5f;parts[i].radius=0.2f;
    }
    if (henka_physics_collider_compound(parts,2,&values[1].collider)!=HENKA_SUCCESS ||
        sandbox3d_play_session_set_collider_overrides(session,values,2)!=HENKA_SUCCESS) goto cleanup;
    sandbox3d_play_collider_override duplicate[2]={values[0],values[0]};
    if (sandbox3d_play_session_set_collider_overrides(session,duplicate,2)!=HENKA_ERROR_INVALID_ARGUMENT) goto cleanup;
    sandbox3d_play_joint_config joint={0};
    joint.document_a=ids[0];joint.document_b=ids[1];
    joint.joint.type=HENKA_PHYSICS_JOINT_DISTANCE;joint.joint.rest_length=3;
    if (sandbox3d_play_session_set_joints(session,&joint,1)!=HENKA_SUCCESS) goto cleanup;
    joint.document_b=ids[0];
    if (sandbox3d_play_session_set_joints(session,&joint,1)!=HENKA_ERROR_INVALID_ARGUMENT) goto cleanup;
    if (sandbox3d_play_session_set_physics_mode(session,SANDBOX3D_PLAY_PHYSICS_ANGULAR)!=HENKA_SUCCESS ||
        sandbox3d_play_session_start(session)!=HENKA_SUCCESS ||
        !henka_physics_world_get_angular_collision(world) ||
        henka_physics_world_get_joint_count(world)!=1 ||
        henka_physics_world_get_debug_shape_count(world)!=3 ||
        henka_physics_world_get_body_count(world)!=2) goto cleanup;
    if (sandbox3d_play_session_set_joints(session,NULL,0)!=HENKA_ERROR_INVALID_ARGUMENT) goto cleanup;
    henka_physics_body_id compound=0;
    size_t sphere_count=0,box_count=0;
    for (size_t i=0;i<3;++i)
    {
        henka_physics_debug_shape shape;
        if (henka_physics_world_get_debug_shape(world,i,&shape)!=HENKA_SUCCESS) goto cleanup;
        if (shape.collider.shape==HENKA_PHYSICS_SHAPE_SPHERE)
        {
            if (compound && compound!=shape.body) goto cleanup;
            compound=shape.body;++sphere_count;
        }
        else if (shape.collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX) ++box_count;
    }
    if (!compound || sphere_count!=2 || box_count!=1 ||
        henka_physics_body_set_linear_velocity(world,compound,(henka_vec3){4,0,0})!=HENKA_SUCCESS ||
        sandbox3d_play_session_tick(session)!=HENKA_SUCCESS) goto cleanup;
    henka_physics_body_state body;
    if (henka_physics_body_get_state(world,compound,&body)!=HENKA_SUCCESS ||
        fabsf(body.transform.position.x-3)>0.0001f || fabsf(body.linear_velocity.x)>0.0001f) goto cleanup;
    if (sandbox3d_play_session_stop(session)!=HENKA_SUCCESS ||
        henka_physics_world_get_continuous_collision(world) ||
        henka_physics_world_get_angular_collision(world) ||
        henka_physics_world_get_joint_count(world)!=0 ||
        henka_physics_world_get_body_count(world)!=0) goto cleanup;
    for (size_t i=0;i<2;++i)
    {
        henka_scene_document_object object;
        if (henka_scene_document_get_object(document,ids[i],&object)!=HENKA_SUCCESS ||
            object.physics.shape!=HENKA_PHYSICS_SHAPE_BOX) goto cleanup;
    }
    /* Restart proves runtime body IDs are resolved anew, not persisted. */
    if (sandbox3d_play_session_start(session)!=HENKA_SUCCESS ||
        henka_physics_world_get_joint_count(world)!=1 ||
        sandbox3d_play_session_stop(session)!=HENKA_SUCCESS) goto cleanup;
    success=true;
cleanup:
    sandbox3d_play_session_destroy(session);
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(world);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(document);
    return success;
}

static bool test_authored_capsule_persistence_and_play(void)
{
    const char* path = "build/test_tmp/play_session_authored_capsule.hscene";
    henka_scene_document* document = NULL;
    henka_scene_document* loaded_document = NULL;
    sandbox3d_scene_document_bridge* bridge = NULL;
    sandbox3d_play_session* session = NULL;
    henka_scene* scene = NULL;
    henka_physics_world* physics_world = NULL;
    henka_scene_document_object object = henka_scene_document_object_default();
    henka_scene_document_object loaded_object;
    henka_scene_document_object invalid_object;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_physics_body_desc body_desc;
    henka_physics_debug_shape debug_shape;
    size_t debug_shape_count;
    bool success = false;

    (void)snprintf(object.name, sizeof(object.name), "%s", "Authored Capsule");
    object.source.kind = HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
    object.source.primitive = HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
    object.source.primitive_dimensions = (henka_vec3){1.0f, 2.0f, 1.0f};
    object.transform.position = (henka_vec3){0.0f, 1.8f, 0.0f};
    object.physics.enabled = true;
    object.physics.body_type = HENKA_PHYSICS_BODY_DYNAMIC;
    object.physics.shape = HENKA_PHYSICS_SHAPE_CAPSULE;
    object.physics.capsule_radius = 0.45f;
    object.physics.capsule_half_height = 0.8f;
    object.physics.mass = 1.0f;

    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_document_create(&loaded_document) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_physics_world_create(&physics_world) != HENKA_SUCCESS ||
        henka_scene_document_add_object(document, &object, &object_id) != HENKA_SUCCESS ||
        henka_scene_document_save_file(document, ".", path) != HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded_document, ".", path) != HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded_document, object_id, &loaded_object) != HENKA_SUCCESS ||
        loaded_object.physics.shape != HENKA_PHYSICS_SHAPE_CAPSULE ||
        loaded_object.physics.capsule_radius != object.physics.capsule_radius ||
        loaded_object.physics.capsule_half_height != object.physics.capsule_half_height ||
        (invalid_object = loaded_object,
            invalid_object.physics.capsule_radius = 0.0f,
            henka_scene_document_set_object(
                loaded_document, &invalid_object) != HENKA_ERROR_INVALID_ARGUMENT) ||
        henka_scene_document_get_object(loaded_document, object_id, &invalid_object) != HENKA_SUCCESS ||
        invalid_object.physics.shape != HENKA_PHYSICS_SHAPE_CAPSULE ||
        invalid_object.physics.capsule_radius != object.physics.capsule_radius ||
        invalid_object.physics.capsule_half_height != object.physics.capsule_half_height ||
        (entity = henka_scene_create_entity_named(scene, loaded_object.name)) == HENKA_INVALID_ENTITY ||
        sandbox3d_scene_document_bridge_create(loaded_document, scene, &bridge) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, object_id, entity) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_object(bridge, object_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_make_physics_body_desc(bridge, object_id, &body_desc) != HENKA_SUCCESS ||
        body_desc.collider.shape != HENKA_PHYSICS_SHAPE_CAPSULE ||
        body_desc.collider.data.capsule.radius != object.physics.capsule_radius ||
        body_desc.collider.data.capsule.half_height != object.physics.capsule_half_height ||
        body_desc.linked_scene != scene || body_desc.linked_entity != entity ||
        sandbox3d_play_session_create(bridge, physics_world, &session) != HENKA_SUCCESS ||
        sandbox3d_play_session_start(session) != HENKA_SUCCESS ||
        henka_physics_world_get_body_count(physics_world) != 1U ||
        (debug_shape_count = henka_physics_world_get_debug_shape_count(physics_world)) != 1U ||
        henka_physics_world_get_debug_shape(physics_world, 0U, &debug_shape) != HENKA_SUCCESS ||
        debug_shape.collider.shape != HENKA_PHYSICS_SHAPE_CAPSULE ||
        debug_shape.collider.data.capsule.radius != object.physics.capsule_radius ||
        debug_shape.collider.data.capsule.half_height != object.physics.capsule_half_height ||
        debug_shape.body == HENKA_INVALID_PHYSICS_BODY_ID ||
        sandbox3d_play_session_stop(session) != HENKA_SUCCESS ||
        henka_physics_world_get_body_count(physics_world) != 0U)
    {
        goto cleanup;
    }
    success = true;

cleanup:
    sandbox3d_play_session_destroy(session);
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(physics_world);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(loaded_document);
    henka_scene_document_destroy(document);
    return success;
}

static bool test_play_session_stop_retry_after_body_failure(void)
{
    enum { TEST_OBJECT_COUNT = 9 };
    static const henka_vec3 static_positions[TEST_OBJECT_COUNT - 1U] = {
        {2.4f, 0.0f, 0.0f},
        {-2.4f, 0.0f, 0.0f},
        {0.0f, 0.0f, 2.4f},
        {0.0f, 0.0f, -2.4f},
        {1.7f, 0.0f, 1.7f},
        {-1.7f, 0.0f, 1.7f},
        {1.7f, 0.0f, -1.7f},
        {-1.7f, 0.0f, -1.7f}};
    henka_scene_document* document = NULL;
    sandbox3d_scene_document_bridge* bridge = NULL;
    sandbox3d_play_session* session = NULL;
    henka_scene* scene = NULL;
    henka_physics_world* physics_world = NULL;
    henka_scene_document_id object_ids[TEST_OBJECT_COUNT] = {0};
    henka_entity entities[TEST_OBJECT_COUNT] = {0};
    henka_transform initial_transform;
    henka_transform restored_transform;
    henka_result first_stop_result;
    size_t event_count = 0U;
    size_t index;
    bool success = false;

    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_physics_world_create(&physics_world) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < TEST_OBJECT_COUNT; ++index)
    {
        henka_scene_document_object object = henka_scene_document_object_default();
        object.physics.enabled = true;
        object.physics.body_type = index == 0U
            ? HENKA_PHYSICS_BODY_DYNAMIC
            : HENKA_PHYSICS_BODY_STATIC;
        object.physics.shape = HENKA_PHYSICS_SHAPE_SPHERE;
        object.physics.sphere_radius = index == 0U ? 2.0f : 0.5f;
        object.physics.mass = index == 0U ? 1.0f : 0.0f;
        object.transform.position = index == 0U
            ? (henka_vec3){0.0f, 0.0f, 0.0f}
            : static_positions[index - 1U];
        if (snprintf(
                object.name,
                sizeof(object.name),
                "Stop Failure Object %zu",
                index) < 0 ||
            henka_scene_document_add_object(
                document, &object, &object_ids[index]) != HENKA_SUCCESS ||
            (entities[index] = henka_scene_create_entity_named(scene, object.name)) ==
                HENKA_INVALID_ENTITY)
        {
            goto cleanup;
        }
    }
    if (sandbox3d_scene_document_bridge_create(document, scene, &bridge) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (index = 0U; index < TEST_OBJECT_COUNT; ++index)
    {
        if (sandbox3d_scene_document_bridge_bind(
                bridge, object_ids[index], entities[index]) != HENKA_SUCCESS ||
            sandbox3d_scene_document_bridge_apply_object(
                bridge, object_ids[index]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    if (henka_scene_get_entity_transform(
            scene, entities[0], &initial_transform) != HENKA_SUCCESS ||
        sandbox3d_play_session_create(bridge, physics_world, &session) != HENKA_SUCCESS ||
        sandbox3d_play_session_start(session) != HENKA_SUCCESS ||
        sandbox3d_play_session_tick(session) != HENKA_SUCCESS ||
        henka_physics_world_get_events(physics_world, &event_count) == NULL ||
        event_count != TEST_OBJECT_COUNT - 1U ||
        henka_physics_world_get_body_count(physics_world) != TEST_OBJECT_COUNT)
    {
        goto cleanup;
    }

    henka_memory_test_fail_after(0U);
    first_stop_result = sandbox3d_play_session_stop(session);
    if (first_stop_result != HENKA_ERROR_OUT_OF_MEMORY)
    {
        henka_memory_test_disable_failures();
        goto cleanup;
    }
    henka_memory_test_disable_failures();
    if (sandbox3d_play_session_get_state(session) != SANDBOX3D_PLAY_SESSION_FAILED ||
        henka_physics_world_get_body_count(physics_world) != TEST_OBJECT_COUNT ||
        !sandbox3d_scene_document_bridge_is_play_locked(bridge) ||
        henka_scene_get_entity_transform(
            scene, entities[0], &restored_transform) != HENKA_SUCCESS ||
        memcmp(&restored_transform, &initial_transform, sizeof(initial_transform)) != 0 ||
        sandbox3d_play_session_stop(session) != HENKA_SUCCESS ||
        sandbox3d_play_session_get_state(session) != SANDBOX3D_PLAY_SESSION_STOPPED ||
        henka_physics_world_get_body_count(physics_world) != 0U ||
        sandbox3d_scene_document_bridge_is_play_locked(bridge))
    {
        goto cleanup;
    }
    success = true;

cleanup:
    henka_memory_test_disable_failures();
    sandbox3d_play_session_destroy(session);
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(physics_world);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(document);
    return success;
}

static void test_write_u16(unsigned char* bytes, size_t offset, uint16_t value)
{
    bytes[offset] = (unsigned char)(value & 0xffU);
    bytes[offset + 1U] = (unsigned char)((value >> 8U) & 0xffU);
}

static void test_write_u32(unsigned char* bytes, size_t offset, uint32_t value)
{
    bytes[offset] = (unsigned char)(value & 0xffU);
    bytes[offset + 1U] = (unsigned char)((value >> 8U) & 0xffU);
    bytes[offset + 2U] = (unsigned char)((value >> 16U) & 0xffU);
    bytes[offset + 3U] = (unsigned char)((value >> 24U) & 0xffU);
}

static bool test_reserve_audio_path(char* path, size_t size)
{
    for (uint32_t i = 0U; ; ++i)
    {
        const int n = snprintf(path, size, "build/test_tmp/play_owned_%llu_%u.wav",
            (unsigned long long)time(NULL), (unsigned)i);
        if (n <= 0 || (size_t)n >= size) return false;
        FILE* file = NULL;
#if defined(_WIN32)
        const int error = fopen_s(&file, path, "wbx");
#else
        errno = 0;
        file = fopen(path, "wbx");
        const int error = errno;
#endif
        if (file)
        {
            if (fclose(file) == 0) return true;
            (void)remove(path);
            return false;
        }
        if (error != EEXIST || i == UINT32_MAX) return false;
    }
}

static bool test_write_audio_fixture(const char* path)
{
    const size_t frame_count = 128U;
    const size_t data_size = frame_count * sizeof(int16_t);
    const size_t file_size = 44U + data_size;
    unsigned char* bytes = (unsigned char*)calloc(1U, file_size);
    FILE* file = NULL;
    size_t frame_index;
    bool success;
    if (bytes == NULL)
    {
        return false;
    }
    memcpy(bytes, "RIFF", 4U);
    test_write_u32(bytes, 4U, (uint32_t)(file_size - 8U));
    memcpy(bytes + 8U, "WAVEfmt ", 8U);
    test_write_u32(bytes, 16U, 16U);
    test_write_u16(bytes, 20U, 1U);
    test_write_u16(bytes, 22U, 1U);
    test_write_u32(bytes, 24U, HENKA_AUDIO_DEFAULT_SAMPLE_RATE);
    test_write_u32(bytes, 28U, HENKA_AUDIO_DEFAULT_SAMPLE_RATE * 2U);
    test_write_u16(bytes, 32U, 2U);
    test_write_u16(bytes, 34U, 16U);
    memcpy(bytes + 36U, "data", 4U);
    test_write_u32(bytes, 40U, (uint32_t)data_size);
    for (frame_index = 0U; frame_index < frame_count; ++frame_index)
    {
        test_write_u16(bytes, 44U + frame_index * 2U, 8192U);
    }
#if defined(_WIN32)
    if (fopen_s(&file, path, "wb") != 0)
    {
        file = NULL;
    }
#else
    file = fopen(path, "wb");
#endif
    success = file != NULL && fwrite(bytes, 1U, file_size, file) == file_size;
    if (file != NULL && fclose(file) != 0)
    {
        success = false;
    }
    free(bytes);
    return success;
}

static bool test_native_interaction_signal(void)
{
    henka_scene_document* doc=NULL;
    henka_scene_document* loaded=NULL;
    char persisted_path[160]={0};
    bool own_persisted_path=false;
    henka_scene* scene=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;
    henka_physics_world* world=NULL;
    sandbox3d_play_session* session=NULL;
    henka_script_state_store* store=NULL;
    henka_scene_document_id ids[4]={0};
    henka_entity entities[4]={0};
    henka_scene_document_behavior_id behavior_id=0;
    henka_script_state_value value={0};
    sandbox3d_play_interaction_target target;
    const henka_ray ray={{0,0,0},{0,0,1}};
    const henka_bounds bounds={{0,0,0},{0.2f,0.2f,0.2f}};
    bool present=false,success=false;
    const char* phase="setup";
    #define VERIFY(v) do {if (!(v)) goto cleanup;} while (0)
    VERIFY(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    VERIFY(henka_scene_create(&scene)==HENKA_SUCCESS);
    VERIFY(henka_physics_world_create(&world)==HENKA_SUCCESS);
    VERIFY(henka_script_state_store_create(&store)==HENKA_SUCCESS);
    const char* names[]={"Actor","Target","Occluder","Checkout entry logic volume"};
    for (size_t i=0;i<4;++i)
    {
        henka_scene_document_object o=henka_scene_document_object_default();
        snprintf(o.name,sizeof(o.name),"%s",names[i]);
        o.transform.position.z=i==1?2.0f:(i==2?1.0f:(i==3?0.7f:0.0f));
        o.visible=i!=2;
        if(i==1){o.interaction.enabled=true;o.interaction.max_distance=3.0f;memcpy(o.interaction.prompt,"Use target",sizeof("Use target"));}
        if(i==3)
        {
            o.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
            o.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
            o.source.primitive_dimensions=(henka_vec3){.4f,.4f,.4f};
            o.renderer.enabled=false;
            o.physics.enabled=true;
            o.physics.body_type=HENKA_PHYSICS_BODY_STATIC;
            o.physics.shape=HENKA_PHYSICS_SHAPE_BOX;
            o.physics.box_half_extents=bounds.extents;
            o.physics.is_trigger=true;
        }
        VERIFY(henka_scene_document_add_object(doc,&o,&ids[i])==HENKA_SUCCESS);
        entities[i]=henka_scene_create_entity_named(scene,names[i]);
        VERIFY(entities[i]!=HENKA_INVALID_ENTITY);
    }
    henka_scene_document_behavior b=henka_scene_document_behavior_default();
    b.language=HENKA_SCRIPT_LANGUAGE_LUA;
    memcpy(b.asset_path,"tests/fixtures/scripts/interaction_signal.lua",sizeof("tests/fixtures/scripts/interaction_signal.lua"));
    VERIFY(henka_scene_document_add_behavior(doc,ids[1],&b,&behavior_id)==HENKA_SUCCESS);
    phase="persisted checkout trigger";
    /* Atomically reserve an owned fixture path; failed and concurrent test
     * runs must not overwrite unrelated saved scenes. */
    for (uint32_t ordinal=0;;++ordinal)
    {
        const int n=snprintf(persisted_path,sizeof(persisted_path),
            "build/test_tmp/play_interaction_trigger_%llu_%u.hscene",
            (unsigned long long)time(NULL),(unsigned)ordinal);
        VERIFY(n>0 && (size_t)n<sizeof(persisted_path));
        FILE* reserved=NULL;
#ifdef _WIN32
        const int error=fopen_s(&reserved,persisted_path,"wbx");
#else
        errno=0;
        reserved=fopen(persisted_path,"wbx");
        const int error=errno;
#endif
        if (reserved)
        {
            own_persisted_path=true;
            VERIFY(fclose(reserved)==0);
            break;
        }
        VERIFY(error==EEXIST && ordinal<UINT32_MAX);
    }
    VERIFY(henka_scene_document_save_file(doc,".",persisted_path)==HENKA_SUCCESS);
    VERIFY(henka_scene_document_create(&loaded)==HENKA_SUCCESS);
    VERIFY(henka_scene_document_load_file(loaded,".",persisted_path)==HENKA_SUCCESS);
    henka_scene_document_object restored_trigger = {0};
    VERIFY(henka_scene_document_get_object(loaded,ids[3],&restored_trigger)==HENKA_SUCCESS);
    VERIFY(restored_trigger.visible && !restored_trigger.renderer.enabled &&
        restored_trigger.physics.enabled && restored_trigger.physics.is_trigger);
    VERIFY(sandbox3d_scene_document_bridge_create(loaded,scene,&bridge)==HENKA_SUCCESS);
    for(size_t i=0;i<4;++i)
    {
        VERIFY(sandbox3d_scene_document_bridge_bind(bridge,ids[i],entities[i])==HENKA_SUCCESS);
        VERIFY(sandbox3d_scene_document_bridge_apply_object(bridge,ids[i])==HENKA_SUCCESS);
        VERIFY(henka_scene_set_entity_local_bounds(scene,entities[i],bounds)==HENKA_SUCCESS);
    }
    /* A visible editor helper must not swallow a real gameplay ray. */
    {
        henka_entity helper=henka_scene_create_entity_named(scene,"Editor-only helper");
        henka_transform t=henka_transform_identity();t.position.z=0.5f;
        VERIFY(helper!=HENKA_INVALID_ENTITY);
        VERIFY(henka_scene_set_entity_transform(scene,helper,t)==HENKA_SUCCESS);
        VERIFY(henka_scene_set_entity_local_bounds(scene,helper,bounds)==HENKA_SUCCESS);
        VERIFY(henka_scene_set_entity_flags(scene,helper,HENKA_SCENE_ENTITY_FLAG_HELPER)==HENKA_SUCCESS);
    }
    VERIFY(sandbox3d_play_session_create(bridge,world,&session)==HENKA_SUCCESS);
    VERIFY(sandbox3d_play_session_set_script_state_store(session,store)==HENKA_SUCCESS);
    VERIFY(sandbox3d_play_session_set_input_context(session,NULL,NULL,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    VERIFY(sandbox3d_play_session_interact(session,ray,ids[0],&target)==HENKA_ERROR_INVALID_STATE);
    VERIFY(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    VERIFY(!henka_scene_is_entity_renderer_enabled(scene,entities[3]));
    VERIFY(henka_physics_world_get_debug_shape_count(world)==1U);
    henka_physics_debug_shape trigger_shape = {0};
    VERIFY(henka_physics_world_get_debug_shape(world,0,&trigger_shape)==HENKA_SUCCESS &&
        trigger_shape.collider.is_trigger);
    phase="actor and target through persisted trigger";
    VERIFY(sandbox3d_play_session_query_interaction(session,ray,ids[0],&target)==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_AVAILABLE && target.document_id==ids[1]);
    VERIFY(sandbox3d_play_session_interact(session,ray,ids[0],&target)==HENKA_SUCCESS);
    VERIFY(henka_script_state_store_get(store,(henka_script_state_identity){ids[1],behavior_id},201U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==1);
    VERIFY(henka_script_state_store_get(store,(henka_script_state_identity){ids[1],behavior_id},202U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==HENKA_INTERACTION_RESULT_AVAILABLE);
    VERIFY(henka_script_state_store_get(store,(henka_script_state_identity){ids[1],behavior_id},203U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==(int32_t)ids[0]);
    phase="occlusion and absent actor";
    VERIFY(henka_scene_set_entity_visible(scene,entities[2],true)==HENKA_SUCCESS);
    VERIFY(sandbox3d_play_session_interact(session,ray,ids[0],&target)==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_DISABLED && target.document_id==0);
    phase="renderer-disabled logic proxy";
    VERIFY(henka_scene_set_entity_renderer_enabled(scene,entities[2],false)==HENKA_SUCCESS);
    VERIFY(sandbox3d_play_session_query_interaction(session,ray,ids[0],&target)==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_AVAILABLE && target.document_id==ids[1]);
    VERIFY(sandbox3d_play_session_interact(session,ray,ids[0],&target)==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_AVAILABLE && target.document_id==ids[1]);
    VERIFY(henka_script_state_store_get(store,(henka_script_state_identity){ids[1],behavior_id},201U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==2);
    VERIFY(henka_scene_set_entity_renderer_enabled(scene,entities[2],true)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_visible(scene,entities[2],false)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_visible(scene,entities[0],false)==HENKA_SUCCESS);
    VERIFY(sandbox3d_play_session_set_input_context(session,NULL,NULL,(henka_vec3){0,0,-5})==HENKA_SUCCESS);
    VERIFY(sandbox3d_play_session_interact(session,ray,0,&target)==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_OUT_OF_RANGE && target.document_id==0);
    VERIFY(sandbox3d_play_session_interact(session,ray,999U,&target)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(sandbox3d_play_session_query_interaction(session,(henka_ray){{0,0,0},{0,0,0}},0,&target)==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_UNAVAILABLE && target.document_id==0);
    VERIFY(sandbox3d_play_session_query_interaction(session,(henka_ray){{0,0,0},{0,0,-1}},0,&target)==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_UNAVAILABLE && target.document_id==0);
    VERIFY(henka_script_state_store_get(store,(henka_script_state_identity){ids[1],behavior_id},201U,&value,&present)==HENKA_SUCCESS && value.as.i32==2);
    VERIFY(sandbox3d_play_session_set_input_context(session,NULL,NULL,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    VERIFY(sandbox3d_play_session_pause(session)==HENKA_SUCCESS);
    VERIFY(sandbox3d_play_session_interact(session,ray,0,&target)==HENKA_ERROR_INVALID_STATE);
    VERIFY(sandbox3d_play_session_resume(session)==HENKA_SUCCESS);
    VERIFY(sandbox3d_play_session_interact(session,ray,0,&target)==HENKA_SUCCESS && target.result==HENKA_INTERACTION_RESULT_AVAILABLE);
    VERIFY(henka_script_state_store_get(store,(henka_script_state_identity){ids[1],behavior_id},201U,&value,&present)==HENKA_SUCCESS && value.as.i32==3);
    VERIFY(henka_script_state_store_get(store,(henka_script_state_identity){ids[1],behavior_id},203U,&value,&present)==HENKA_SUCCESS && value.as.i32==0);
    VERIFY(sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    VERIFY(henka_scene_is_entity_visible(scene,entities[0]));
    VERIFY(!henka_scene_is_entity_visible(scene,entities[2]));
    VERIFY(henka_scene_is_entity_visible(scene,entities[3]) &&
        !henka_scene_is_entity_renderer_enabled(scene,entities[3]));
    success=true;
cleanup:
    if (!success) fprintf(stderr,"native interaction test failed: %s\n",phase);
    sandbox3d_play_session_destroy(session);
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(world);
    henka_script_state_store_destroy(store);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(doc);
    henka_scene_document_destroy(loaded);
    if (own_persisted_path && remove(persisted_path)!=0) success=false;
    #undef VERIFY
    return success;
}

/* Persisted OBB matches the existing runtime shape, not an editor AABB
 * proxy or a transient collider override. Real Play ray/sweep/controller
 * collision and late candidate failure share the same body authority. */
static bool test_persisted_oriented_box_play(void)
{
    const char* path="build/test_tmp/play_oriented_box.hscene";
    henka_scene_document *document=NULL,*loaded=NULL,*prior=NULL;
    henka_scene* scene=NULL;henka_physics_world* world=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;sandbox3d_play_session* session=NULL;
    henka_scene_document_id ids[3]={0};henka_entity entities[3]={0};
    henka_scene_document_object object[3];
    henka_camera camera=henka_camera_create_perspective(1.0f,1.0f,0.1f,100.0f);
    test_character_controller_input input={true,false,0};
    henka_physics_body_id blocker=HENKA_INVALID_PHYSICS_BODY_ID,actor=HENKA_INVALID_PHYSICS_BODY_ID;
    bool success=false,equal=false;
    const size_t baseline=henka_memory_get_allocation_count();
#define PLAY_OBB_CHECK(e) do{if(!(e)){fprintf(stderr,"persisted OBB Play %d: %s\n",__LINE__,#e);goto cleanup;}}while(0)
    PLAY_OBB_CHECK(henka_scene_document_create(&document)==HENKA_SUCCESS&&henka_scene_document_create(&loaded)==HENKA_SUCCESS&&henka_scene_document_create(&prior)==HENKA_SUCCESS&&henka_scene_create(&scene)==HENKA_SUCCESS&&henka_physics_world_create(&world)==HENKA_SUCCESS&&henka_physics_world_set_gravity(world,(henka_vec3){0,0,0})==HENKA_SUCCESS);
    for(size_t i=0;i<3U;++i)
    {
        object[i]=henka_scene_document_object_default();
        (void)snprintf(object[i].name,sizeof(object[i].name),"Persisted OBB fixture %zu",i);
        object[i].source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
        object[i].source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
    }
    object[0].physics.enabled=true;
    object[0].physics.shape=HENKA_PHYSICS_SHAPE_ORIENTED_BOX;
    object[0].physics.box_half_extents=(henka_vec3){1.5f,0.8f,0.15f};
    object[0].physics.collider_offset=(henka_vec3){0.3f,0.0f,0.1f};
    object[0].physics.layer=2U;object[0].physics.mask=1U;
    object[0].transform.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},1.57079632679f);
    object[1].character_controller.enabled=true;
    object[1].character_controller.radius=0.32f;
    object[1].character_controller.half_height=0.48f;
    object[1].character_controller.max_speed=2.0f;
    object[1].character_controller.layer=1U;object[1].character_controller.mask=2U;
    object[1].transform.position=(henka_vec3){-3,0,0.1f};
    /* Existing legacy AABB rotation is rejected by body creation. Place
     * it after the valid OBB and controller to prove candidate rollback. */
    object[2].physics.enabled=true;
    object[2].physics.shape=HENKA_PHYSICS_SHAPE_BOX;
    object[2].transform.position=(henka_vec3){10,0,0};
    object[2].transform.rotation=henka_quat_from_axis_angle((henka_vec3){0,1,0},0.5f);
    for(size_t i=0;i<3U;++i)
        PLAY_OBB_CHECK(henka_scene_document_add_object(document,&object[i],&ids[i])==HENKA_SUCCESS);
    PLAY_OBB_CHECK(henka_scene_document_save_file(document,".",path)==HENKA_SUCCESS&&henka_scene_document_load_file(loaded,".",path)==HENKA_SUCCESS&&henka_scene_document_content_equal(document,loaded,&equal)==HENKA_SUCCESS&&equal);
    PLAY_OBB_CHECK(sandbox3d_scene_document_bridge_create(loaded,scene,&bridge)==HENKA_SUCCESS);
    for(size_t i=0;i<3U;++i)
    {
        entities[i]=henka_scene_create_entity_named(scene,object[i].name);
        PLAY_OBB_CHECK(entities[i]!=HENKA_INVALID_ENTITY&&sandbox3d_scene_document_bridge_bind(bridge,ids[i],entities[i])==HENKA_SUCCESS&&sandbox3d_scene_document_bridge_apply_object(bridge,ids[i])==HENKA_SUCCESS);
    }
    PLAY_OBB_CHECK(sandbox3d_play_session_create(bridge,world,&session)==HENKA_SUCCESS);
    PLAY_OBB_CHECK(sandbox3d_play_session_get_last_collider_failure_document_id(session)==HENKA_INVALID_SCENE_DOCUMENT_ID);
    PLAY_OBB_CHECK(sandbox3d_play_session_start(session)==HENKA_ERROR_INVALID_ARGUMENT);
    PLAY_OBB_CHECK(sandbox3d_play_session_get_last_collider_failure_document_id(session)==ids[2]);
    PLAY_OBB_CHECK(henka_physics_world_get_body_count(world)==0U&&!sandbox3d_scene_document_bridge_is_play_locked(bridge)&&sandbox3d_play_session_get_state(session)==SANDBOX3D_PLAY_SESSION_STOPPED);
    PLAY_OBB_CHECK(henka_scene_document_content_equal(document,loaded,&equal)==HENKA_SUCCESS&&equal);
    PLAY_OBB_CHECK(henka_scene_document_get_object(loaded,ids[2],&object[2])==HENKA_SUCCESS);
    object[2].physics.enabled=false;object[2].physics.shape=HENKA_PHYSICS_SHAPE_ORIENTED_BOX;
    PLAY_OBB_CHECK(henka_scene_document_set_object(loaded,&object[2])==HENKA_SUCCESS&&sandbox3d_scene_document_bridge_apply_object(bridge,ids[2])==HENKA_SUCCESS&&henka_scene_document_copy(prior,loaded)==HENKA_SUCCESS);
    camera.yaw_radians=0;
    PLAY_OBB_CHECK(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS&&sandbox3d_play_session_set_player_controller(session,ids[1],0.6f)==HENKA_SUCCESS&&sandbox3d_play_session_set_input_context(session,test_character_controller_input_query,&input,(henka_vec3){-3,0.6f,0.1f})==HENKA_SUCCESS);
    PLAY_OBB_CHECK(sandbox3d_play_session_start(session)==HENKA_SUCCESS&&henka_physics_world_get_body_count(world)==2U);
    PLAY_OBB_CHECK(sandbox3d_play_session_get_last_collider_failure_document_id(session)==HENKA_INVALID_SCENE_DOCUMENT_ID);
    for(size_t i=0;i<henka_physics_world_get_debug_shape_count(world);++i)
    {
        henka_physics_debug_shape shape;
        PLAY_OBB_CHECK(henka_physics_world_get_debug_shape(world,i,&shape)==HENKA_SUCCESS);
        if(shape.collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX)
        {
            blocker=shape.body;
            PLAY_OBB_CHECK(shape.collider.offset.x==0.3f&&shape.collider.offset.z==0.1f&&shape.collider.data.box.half_extents.x==1.5f);
        }
        else if(shape.collider.shape==HENKA_PHYSICS_SHAPE_CAPSULE) actor=shape.body;
    }
    PLAY_OBB_CHECK(blocker!=HENKA_INVALID_PHYSICS_BODY_ID&&actor!=HENKA_INVALID_PHYSICS_BODY_ID);
    henka_physics_raycast_hit ray={0};
    PLAY_OBB_CHECK(henka_physics_world_raycast(world,(henka_ray){{-3,0,0.1f},{1,0,0}},6.0f,2U,&ray)==HENKA_SUCCESS&&ray.hit&&ray.body==blocker&&fabsf(ray.point.x-0.15f)<0.001f);
    PLAY_OBB_CHECK(henka_physics_world_raycast(world,(henka_ray){{1,0,4},{0,0,-1}},8.0f,2U,&ray)==HENKA_SUCCESS&&!ray.hit);
    henka_physics_sweep_hit sweep={0};
    PLAY_OBB_CHECK(henka_physics_world_sweep_body(world,actor,(henka_vec3){6,0,0},false,&sweep)==HENKA_SUCCESS&&sweep.hit&&sweep.body==blocker&&fabs(sweep.fraction-(2.83/6.0))<0.001);
    for(size_t i=0U;i<180U;++i)PLAY_OBB_CHECK(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    henka_physics_body_state body={0};
    PLAY_OBB_CHECK(henka_physics_body_get_state(world,actor,&body)==HENKA_SUCCESS);
    fprintf(stderr,"persisted OBB real Play actor x=%.5f sweep=%.5f\n",(double)body.transform.position.x,sweep.fraction);
    PLAY_OBB_CHECK(body.transform.position.x>-0.3f&&body.transform.position.x<=-0.15f);
    sandbox3d_character_motion blocked;
    PLAY_OBB_CHECK(sandbox3d_play_session_get_character_motion(session,ids[1],&blocked)==HENKA_SUCCESS);
    fprintf(stderr,"Held movement at wall: forward %.8g right %.8g speed %.8g\n",
        blocked.forward_speed,blocked.right_speed,blocked.planar_speed);
    PLAY_OBB_CHECK(input.forward && blocked.planar_speed<0.00001 &&
        fabs(blocked.forward_speed-body.linear_velocity.x)<0.00001);
    PLAY_OBB_CHECK(sandbox3d_play_session_pause(session)==HENKA_SUCCESS);
    sandbox3d_character_motion paused;
    PLAY_OBB_CHECK(sandbox3d_play_session_get_character_motion(session,ids[1],&paused)==HENKA_SUCCESS &&
        paused.planar_speed==blocked.planar_speed && paused.grounded==blocked.grounded);
    PLAY_OBB_CHECK(sandbox3d_play_session_stop(session)==HENKA_SUCCESS&&henka_physics_world_get_body_count(world)==0U&&!sandbox3d_scene_document_bridge_is_play_locked(bridge));
    PLAY_OBB_CHECK(henka_scene_document_content_equal(prior,loaded,&equal)==HENKA_SUCCESS&&equal);
    henka_transform restored;
    PLAY_OBB_CHECK(henka_scene_get_entity_transform(scene,entities[1],&restored)==HENKA_SUCCESS&&restored.position.x==-3);
    success=true;
cleanup:
    sandbox3d_play_session_destroy(session);sandbox3d_scene_document_bridge_destroy(bridge);henka_physics_world_destroy(world);henka_scene_destroy(scene);
    henka_scene_document_destroy(prior);henka_scene_document_destroy(loaded);henka_scene_document_destroy(document);(void)remove(path);
    return success&&henka_memory_get_allocation_count()==baseline;
#undef PLAY_OBB_CHECK
}

static bool test_authored_hinged_door_play(void)
{
    henka_scene_document* doc=NULL;henka_scene* scene=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;henka_physics_world* world=NULL;
    sandbox3d_play_session* session=NULL;henka_script_state_store* store=NULL,*project=NULL;
    henka_scene_document_object object=henka_scene_document_object_default();
    henka_scene_document_id id=0;henka_scene_document_behavior_id behavior=0;
    henka_physics_body_id blocker=0;henka_entity entity=HENKA_INVALID_ENTITY;
    henka_transform closed,test_pose;
    sandbox3d_play_interaction_target target;
    henka_script_state_value value={0};bool present=false,ok=false;
    const henka_vec3 half={.5f,.9f,.04f};
    const henka_ray ray={{.3f,1,0},{0,0,1}};
    const size_t baseline=henka_memory_get_allocation_count();
#define DOOR_PLAY(e) do{if(!(e)){fprintf(stderr,"hinged door Play %d: %s\n",__LINE__,#e);goto done;}}while(0)
    DOOR_PLAY(henka_scene_document_create(&doc)==HENKA_SUCCESS&&henka_scene_create(&scene)==HENKA_SUCCESS&&
        henka_physics_world_create(&world)==HENKA_SUCCESS&&henka_script_state_store_create(&store)==HENKA_SUCCESS&&henka_script_state_store_create(&project)==HENKA_SUCCESS);
    object.transform.position=(henka_vec3){0,1,2};
    object.physics.enabled=true;object.physics.body_type=HENKA_PHYSICS_BODY_KINEMATIC;
    object.physics.shape=HENKA_PHYSICS_SHAPE_ORIENTED_BOX;object.physics.box_half_extents=half;
    object.interaction.enabled=true;object.interaction.max_distance=4;
    object.hinged_door=(henka_scene_document_hinged_door){true,{-.5f,0,-.04f},{0,1.57079632679f,0},15};
    DOOR_PLAY(henka_scene_document_add_object(doc,&object,&id)==HENKA_SUCCESS);
    henka_scene_document_behavior b=henka_scene_document_behavior_default();b.language=HENKA_SCRIPT_LANGUAGE_LUA;
    memcpy(b.asset_path,"tests/fixtures/scripts/interaction_signal.lua",sizeof("tests/fixtures/scripts/interaction_signal.lua"));
    DOOR_PLAY(henka_scene_document_add_behavior(doc,id,&b,&behavior)==HENKA_SUCCESS);
    entity=henka_scene_create_entity(scene);
    DOOR_PLAY(entity!=HENKA_INVALID_ENTITY&&sandbox3d_scene_document_bridge_create(doc,scene,&bridge)==HENKA_SUCCESS);
    DOOR_PLAY(sandbox3d_scene_document_bridge_bind(bridge,id,entity)==HENKA_SUCCESS&&sandbox3d_scene_document_bridge_apply_object(bridge,id)==HENKA_SUCCESS);
    DOOR_PLAY(henka_scene_set_entity_local_bounds(scene,entity,(henka_bounds){{0,0,0},half})==HENKA_SUCCESS);
    DOOR_PLAY(sandbox3d_play_session_create(bridge,world,&session)==HENKA_SUCCESS&&sandbox3d_play_session_set_script_state_store(session,store)==HENKA_SUCCESS);
    const sandbox3d_door_state_binding binding={id,{700,701},12};
    DOOR_PLAY(sandbox3d_play_session_set_project_state(session,project,NULL,0)==HENKA_SUCCESS);
    DOOR_PLAY(sandbox3d_play_session_set_door_states(session,&binding,1)==HENKA_SUCCESS);
    DOOR_PLAY(sandbox3d_play_session_set_input_context(session,NULL,NULL,ray.origin)==HENKA_SUCCESS);
    DOOR_PLAY(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    DOOR_PLAY(henka_scene_get_entity_transform(scene,entity,&closed)==HENKA_SUCCESS);
    henka_script_api_value args[2]={
        {HENKA_SCRIPT_API_VALUE_ENTITY,{.entity=id},false},
        {HENKA_SCRIPT_API_VALUE_VEC3,{.vec3={1,1,1}},false}};
    henka_script_api_value output;
    DOOR_PLAY(henka_script_host_invoke(sandbox3d_play_session_get_script_host(session),
        HENKA_SCRIPT_API_TRANSFORM_SET_POSITION,args,2,&output)==HENKA_SUCCESS&&
        output.type==HENKA_SCRIPT_API_VALUE_RESULT&&output.as.result==HENKA_ERROR_INVALID_STATE);
    DOOR_PLAY(henka_scene_get_entity_transform(scene,entity,&test_pose)==HENKA_SUCCESS&&
        memcmp(&test_pose,&closed,sizeof(closed))==0);
    henka_physics_body_desc capsule={0};capsule.type=HENKA_PHYSICS_BODY_KINEMATIC;
    capsule.transform=henka_transform_identity();capsule.transform.position=(henka_vec3){.02f,1,1.5f};
    capsule.collider=henka_physics_collider_capsule(.12f,.4f);capsule.material=henka_physics_material_default();
    DOOR_PLAY(henka_physics_body_create(world,&capsule,&blocker)==HENKA_SUCCESS);
    DOOR_PLAY(sandbox3d_play_session_interact(session,ray,0,&target)==HENKA_SUCCESS&&target.document_id==id);
    for(size_t i=0;i<15;++i)DOOR_PLAY(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    DOOR_PLAY(henka_scene_get_entity_transform(scene,entity,&test_pose)==HENKA_SUCCESS&&memcmp(&test_pose,&closed,sizeof(closed))==0);
    DOOR_PLAY(henka_script_state_store_get(store,(henka_script_state_identity){id,behavior},201,&value,&present)==HENKA_SUCCESS&&!present);
    DOOR_PLAY(henka_script_state_store_get(project,binding.project,binding.key,&value,&present)==HENKA_SUCCESS&&!present);
    DOOR_PLAY(henka_physics_body_destroy(world,blocker)==HENKA_SUCCESS);blocker=0;
    DOOR_PLAY(sandbox3d_play_session_interact(session,ray,0,&target)==HENKA_SUCCESS&&target.document_id==id);
    for(size_t i=0;i<14;++i)DOOR_PLAY(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    DOOR_PLAY(henka_script_state_store_get(project,binding.project,binding.key,&value,&present)==HENKA_SUCCESS&&
        present&&value.type==HENKA_SCRIPT_STATE_VALUE_BOOL&&!value.as.boolean);
    DOOR_PLAY(henka_script_state_store_get(store,(henka_script_state_identity){id,behavior},201,&value,&present)==HENKA_SUCCESS&&!present);
    DOOR_PLAY(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    DOOR_PLAY(henka_script_state_store_get(project,binding.project,binding.key,&value,&present)==HENKA_SUCCESS&&
        present&&value.type==HENKA_SCRIPT_STATE_VALUE_BOOL&&value.as.boolean);
    DOOR_PLAY(henka_scene_get_entity_transform(scene,entity,&test_pose)==HENKA_SUCCESS&&fabsf(test_pose.position.x+.46f)<.0001f&&fabsf(test_pose.position.z-1.46f)<.0001f);
    DOOR_PLAY(henka_script_state_store_get(store,(henka_script_state_identity){id,behavior},201,&value,&present)==HENKA_SUCCESS&&present&&value.as.i32==1);
    DOOR_PLAY(sandbox3d_play_session_interact(session,(henka_ray){{-.46f,1,0},{0,0,1}},0,&target)==HENKA_SUCCESS);
    for(size_t i=0;i<15;++i)DOOR_PLAY(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    DOOR_PLAY(henka_script_state_store_get(store,(henka_script_state_identity){id,behavior},201,&value,&present)==HENKA_SUCCESS&&present&&value.as.i32==1);
    DOOR_PLAY(sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    DOOR_PLAY(henka_scene_get_entity_transform(scene,entity,&test_pose)==HENKA_SUCCESS&&memcmp(&test_pose,&closed,sizeof(closed))==0);
    /* Fresh runtime restores physical open pose from the existing true
     * receipt, without redispatching the endpoint callback. */
    DOOR_PLAY(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    DOOR_PLAY(henka_scene_get_entity_transform(scene,entity,&test_pose)==HENKA_SUCCESS&&
        fabsf(test_pose.position.x+.46f)<.0001f&&fabsf(test_pose.position.z-1.46f)<.0001f);
    DOOR_PLAY(sandbox3d_play_session_interact(session,(henka_ray){{-.46f,1,0},{0,0,1}},0,&target)==HENKA_SUCCESS);
    for(size_t i=0;i<15;++i)DOOR_PLAY(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    DOOR_PLAY(henka_script_state_store_get(store,(henka_script_state_identity){id,behavior},201,&value,&present)==HENKA_SUCCESS&&present&&value.as.i32==1);
    DOOR_PLAY(sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    /* A corrupt type or newly present solid must never masquerade as a
     * restored physically open door. The existing true receipt is retained. */
    DOOR_PLAY(henka_script_state_store_set(project,binding.project,binding.key,
        (henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_I32,.as.i32=1})==HENKA_SUCCESS);
    DOOR_PLAY(sandbox3d_play_session_start(session)==HENKA_ERROR_INVALID_STATE);
    DOOR_PLAY(henka_scene_get_entity_transform(scene,entity,&test_pose)==HENKA_SUCCESS&&memcmp(&test_pose,&closed,sizeof(closed))==0);
    DOOR_PLAY(henka_script_state_store_set(project,binding.project,binding.key,
        (henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_BOOL,.as.boolean=true})==HENKA_SUCCESS);
    DOOR_PLAY(henka_physics_body_create(world,&capsule,&blocker)==HENKA_SUCCESS);
    DOOR_PLAY(sandbox3d_play_session_start(session)==HENKA_ERROR_INVALID_STATE);
    DOOR_PLAY(henka_scene_get_entity_transform(scene,entity,&test_pose)==HENKA_SUCCESS&&memcmp(&test_pose,&closed,sizeof(closed))==0);
    DOOR_PLAY(henka_script_state_store_get(project,binding.project,binding.key,&value,&present)==HENKA_SUCCESS&&present&&value.as.boolean);
    DOOR_PLAY(henka_physics_body_destroy(world,blocker)==HENKA_SUCCESS);blocker=0;
    DOOR_PLAY(sandbox3d_play_session_start(session)==HENKA_SUCCESS&&sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    DOOR_PLAY(henka_script_state_store_remove(project,binding.project,binding.key)==HENKA_SUCCESS);
    for(uint32_t k=1;k<=HENKA_SCRIPT_STATE_MAX_VALUES;++k)
        DOOR_PLAY(henka_script_state_store_set(project,(henka_script_state_identity){800,801},k,
            (henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_BOOL,.as.boolean=false})==HENKA_SUCCESS);
    DOOR_PLAY(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    DOOR_PLAY(sandbox3d_play_session_interact(session,ray,0,&target)==HENKA_ERROR_LIMIT);
    DOOR_PLAY(henka_scene_get_entity_transform(scene,entity,&test_pose)==HENKA_SUCCESS&&memcmp(&test_pose,&closed,sizeof(closed))==0);
    DOOR_PLAY(henka_script_state_store_get(project,binding.project,binding.key,&value,&present)==HENKA_SUCCESS&&!present);
    DOOR_PLAY(sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    ok=true;
done:
    if(blocker&&world)(void)henka_physics_body_destroy(world,blocker);
    sandbox3d_play_session_destroy(session);sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(world);henka_script_state_store_destroy(store);henka_script_state_store_destroy(project);
    henka_scene_destroy(scene);henka_scene_document_destroy(doc);
    return ok&&henka_memory_get_allocation_count()==baseline;
#undef DOOR_PLAY
}

static bool test_project_audio_source(bool streaming, bool use_engine_fallback)
{
    const size_t baseline = henka_memory_get_allocation_count();
    char path[96];
    bool owned = false;
    henka_engine engine = {0};
    henka_asset_manager* assets = henka_calloc(1U, sizeof(*assets));
    henka_scene_document* doc = NULL;
    henka_scene* scene = NULL;
    henka_physics_world* world = NULL;
    henka_audio_system* system = NULL;
    sandbox3d_scene_document_bridge* bridge = NULL;
    sandbox3d_play_session* session = NULL;
    henka_scene_document_object object = henka_scene_document_object_default();
    henka_scene_document_id id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity entity = HENKA_INVALID_ENTITY;
    float samples[HENKA_AUDIO_OUTPUT_CHANNELS] = {0};
    bool ok = false;
    if (!assets) return false;
    engine.asset_base_path = use_engine_fallback ? "build/test_tmp" : ".";
    assets->engine = &engine;
    object.audio.enabled = true;
    object.audio.streaming = streaming;
    object.audio.looping = true;
    owned = test_reserve_audio_path(path, sizeof(path));
    if (!owned) goto cleanup;
    const char* relative = path + sizeof("build/test_tmp/") - 1U;
    if (strlen(relative) >= sizeof(object.audio.clip_path)) goto cleanup;
    memcpy(object.audio.clip_path, relative, strlen(relative) + 1U);
    if (!test_write_audio_fixture(path) ||
        henka_scene_document_create(&doc) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_physics_world_create(&world) != HENKA_SUCCESS ||
        henka_audio_system_create(&(henka_audio_system_config){0U}, &system) != HENKA_SUCCESS ||
        henka_scene_document_add_object(doc, &object, &id) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(scene, "Project sound")) == HENKA_INVALID_ENTITY ||
        sandbox3d_scene_document_bridge_create(doc, scene, &bridge) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, id, entity) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_object(bridge, id) != HENKA_SUCCESS ||
        sandbox3d_play_session_create_with_project_root(bridge, world,
            use_engine_fallback ? "." : "build/test_tmp", &session) != HENKA_SUCCESS ||
        sandbox3d_play_session_set_audio_system(session, system) != HENKA_SUCCESS ||
        sandbox3d_play_session_set_audio_asset_manager(session, assets) != HENKA_SUCCESS ||
        sandbox3d_play_session_start(session) != HENKA_SUCCESS ||
        henka_audio_system_get_active_voice_count(system) != 1U ||
        henka_audio_system_mix(system, samples, 1U) != HENKA_SUCCESS ||
        fabsf(samples[0]) <= 0.0001f || fabsf(samples[1]) <= 0.0001f ||
        assets->audio_count != (use_engine_fallback ? 1U : 0U) ||
        sandbox3d_play_session_stop(session) != HENKA_SUCCESS ||
        henka_audio_system_get_active_voice_count(system) != 0U) goto cleanup;
    ok = true;
cleanup:
    sandbox3d_play_session_destroy(session);
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(world);
    henka_audio_system_destroy(system);
    henka_asset_manager_destroy(assets);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(doc);
    if (owned && remove(path) != 0) ok = false;
    return ok && henka_memory_get_allocation_count() == baseline;
}

static bool test_native_static_mesh_play(void)
{
    const char* path="test-play-native-triangle-surface.hams";
    henka_scene_document *doc=NULL,*prior=NULL;
    henka_scene* scene=NULL;henka_physics_world* world=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;sandbox3d_play_session* session=NULL;
    henka_authoring_mesh* mesh=NULL;bool owned=false,pass=false,equal=false;
    const size_t baseline=henka_memory_get_allocation_count();
    henka_scene_document_object o[3];
    henka_scene_document_id ids[3]={0};henka_entity entities[3]={0};
#define NATIVE_PLAY(c) do {if(!(c)){fprintf(stderr,"native mesh Play line %d: %s\n",__LINE__,#c);goto done_native_play;}}while(0)
    NATIVE_PLAY(henka_scene_document_create(&doc)==HENKA_SUCCESS&&henka_scene_document_create(&prior)==HENKA_SUCCESS);
    NATIVE_PLAY(henka_scene_create(&scene)==HENKA_SUCCESS&&henka_physics_world_create(&world)==HENKA_SUCCESS);
    for(unsigned i=0;i<3;++i)o[i]=henka_scene_document_object_default();
    o[0].source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    (void)snprintf(o[0].source.path,sizeof o[0].source.path,"%s",path);
    o[0].physics.enabled=true;o[0].physics.shape=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
    o[0].physics.layer=4;o[0].physics.mask=8;
    for(unsigned i=1;i<3;++i){
        o[i].physics.enabled=true;o[i].physics.body_type=HENKA_PHYSICS_BODY_DYNAMIC;
        o[i].physics.shape=HENKA_PHYSICS_SHAPE_SPHERE;o[i].physics.sphere_radius=.1f;
        o[i].physics.mass=1;o[i].physics.layer=8;o[i].physics.mask=4;
        o[i].transform.position=(henka_vec3){i==1?1.f:0.f,1,0};
    }
    for(unsigned i=0;i<3;++i)NATIVE_PLAY(henka_scene_document_add_object(doc,&o[i],&ids[i])==HENKA_SUCCESS);
    NATIVE_PLAY(henka_scene_document_copy(prior,doc)==HENKA_SUCCESS);
    NATIVE_PLAY(sandbox3d_scene_document_bridge_create(doc,scene,&bridge)==HENKA_SUCCESS);
    NATIVE_PLAY(sandbox3d_scene_document_bridge_set_project_assets(bridge,NULL,".")==HENKA_SUCCESS);
    for(unsigned i=0;i<3;++i){
        entities[i]=henka_scene_create_entity(scene);
        NATIVE_PLAY(entities[i]!=HENKA_INVALID_ENTITY&&sandbox3d_scene_document_bridge_bind(bridge,ids[i],entities[i])==HENKA_SUCCESS);
        NATIVE_PLAY(sandbox3d_scene_document_bridge_apply_object(bridge,ids[i])==HENKA_SUCCESS);
    }
    NATIVE_PLAY(sandbox3d_play_session_create_with_project_root(bridge,world,".",&session)==HENKA_SUCCESS);
    /* Missing source fails actual Play atomically and identifies the object. */
    NATIVE_PLAY(sandbox3d_play_session_start(session)!=HENKA_SUCCESS&&sandbox3d_play_session_get_last_collider_failure_document_id(session)==ids[0]);
    NATIVE_PLAY(henka_physics_world_get_body_count(world)==0&&!sandbox3d_scene_document_bridge_is_play_locked(bridge));
    const henka_authoring_mesh_desc limits={4,4,1,4};
    NATIVE_PLAY(henka_authoring_mesh_create(&limits,&mesh)==HENKA_SUCCESS);
    const henka_vec3 vertices[]={{.5f,0,-1},{.5f,0,1},{1.5f,0,1},{1.5f,0,-1}};
    henka_authoring_vertex_id v[4];henka_authoring_face_id face;
    for(unsigned j=0;j<4;++j)NATIVE_PLAY(henka_authoring_mesh_add_vertex(mesh,vertices[j],(henka_vec2){0,0},0,&v[j])==HENKA_SUCCESS);
    NATIVE_PLAY(henka_authoring_mesh_add_face(mesh,v,4,0,false,&face)==HENKA_SUCCESS);
    NATIVE_PLAY(henka_authoring_mesh_save_file_new(mesh,path)==HENKA_SUCCESS);owned=true;
    henka_authoring_mesh_destroy(mesh);mesh=NULL;
    NATIVE_PLAY(sandbox3d_play_session_start(session)==HENKA_SUCCESS&&henka_physics_world_get_body_count(world)==3);
    for(unsigned i=0;i<120;++i)NATIVE_PLAY(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    henka_transform supported,unsupported;
    NATIVE_PLAY(henka_scene_get_entity_transform(scene,entities[1],&supported)==HENKA_SUCCESS);
    NATIVE_PLAY(henka_scene_get_entity_transform(scene,entities[2],&unsupported)==HENKA_SUCCESS);
    NATIVE_PLAY(fabsf(supported.position.y-.1f)<.035f&&unsupported.position.y<-3.f);
    NATIVE_PLAY(sandbox3d_play_session_stop(session)==HENKA_SUCCESS&&henka_physics_world_get_body_count(world)==0);
    NATIVE_PLAY(henka_scene_document_content_equal(prior,doc,&equal)==HENKA_SUCCESS&&equal);
    for(unsigned i=1;i<3;++i){henka_transform t;NATIVE_PLAY(henka_scene_get_entity_transform(scene,entities[i],&t)==HENKA_SUCCESS&&t.position.y==1);}
    pass=true;
done_native_play:
    sandbox3d_play_session_destroy(session);sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(world);henka_scene_destroy(scene);
    henka_scene_document_destroy(doc);henka_scene_document_destroy(prior);
    henka_authoring_mesh_destroy(mesh);if(owned)(void)remove(path);
    return pass&&henka_memory_get_allocation_count()==baseline;
#undef NATIVE_PLAY
}

static bool test_billiards_native_round(void)
{
    const char* path="test-billiards-native-surface.hams";
    henka_scene_document *doc=NULL,*prior=NULL;
    henka_scene* scene=NULL;henka_physics_world* world=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;sandbox3d_play_session* session=NULL;
    henka_authoring_mesh* mesh=NULL;bool owned=false,pass=false,equal=false;
    henka_script_state_store *store=NULL,*restored=NULL;
    const char* state_path="test-billiards-round.hstate";
    bool state_owned=false;
    const size_t baseline=henka_memory_get_allocation_count();
    sandbox3d_billiards_binding binding={0};
    sandbox3d_billiards_view view={0};
    henka_scene_document_id actor=0;
    henka_entity cue_entity=HENKA_INVALID_ENTITY;
    henka_scene_document_object o;
    const henka_authoring_mesh_desc limits={4,4,1,4};
#define BILLIARDS_TEST(c) do {if(!(c)){fprintf(stderr,"billiards Play line %d: %s\n",__LINE__,#c);goto done_billiards;} }while(0)
    BILLIARDS_TEST(henka_scene_document_create(&doc)==HENKA_SUCCESS&&henka_scene_document_create(&prior)==HENKA_SUCCESS);
    BILLIARDS_TEST(henka_scene_create(&scene)==HENKA_SUCCESS&&henka_physics_world_create(&world)==HENKA_SUCCESS);
    BILLIARDS_TEST(henka_authoring_mesh_create(&limits,&mesh)==HENKA_SUCCESS);
    const henka_vec3 verts[]={{-2,0,-1.5f},{-2,0,1.5f},{2,0,1.5f},{2,0,-1.5f}};
    henka_authoring_vertex_id v[4];henka_authoring_face_id face;
    for(unsigned j=0;j<4;++j)BILLIARDS_TEST(henka_authoring_mesh_add_vertex(mesh,verts[j],(henka_vec2){0,0},0,&v[j])==HENKA_SUCCESS);
    BILLIARDS_TEST(henka_authoring_mesh_add_face(mesh,v,4,0,false,&face)==HENKA_SUCCESS);
    BILLIARDS_TEST(henka_authoring_mesh_save_file_new(mesh,path)==HENKA_SUCCESS);owned=true;
    henka_authoring_mesh_destroy(mesh);mesh=NULL;
    o=henka_scene_document_object_default();o.transform.position=(henka_vec3){-3,.2f,0};
    BILLIARDS_TEST(henka_scene_document_add_object(doc,&o,&actor)==HENKA_SUCCESS);
    o=henka_scene_document_object_default();o.transform.position=(henka_vec3){-2.5f,.2f,0};
    o.interaction.enabled=true;o.interaction.max_distance=1.0f;
    memcpy(o.interaction.prompt,"Play pool",sizeof("Play pool"));
    BILLIARDS_TEST(henka_scene_document_add_object(doc,&o,&binding.table)==HENKA_SUCCESS);
    o=henka_scene_document_object_default();o.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    (void)snprintf(o.source.path,sizeof o.source.path,"%s",path);
    o.visible=false;o.renderer.enabled=false;o.physics.enabled=true;
    o.physics.shape=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;o.physics.layer=4;o.physics.mask=8;
    o.physics.material.static_friction=.3f;o.physics.material.dynamic_friction=.2f;
    BILLIARDS_TEST(henka_scene_document_add_object(doc,&o,&binding.surface)==HENKA_SUCCESS);
    for(unsigned i=0;i<6;++i){
        o.transform.position=(henka_vec3){-1.5f+(float)(i%3)*1.5f,-.4f,i<3?1.8f:-1.8f};
        o.transform.scale=(henka_vec3){.1f,1,.1f};
        BILLIARDS_TEST(henka_scene_document_add_object(doc,&o,&binding.pockets[i])==HENKA_SUCCESS);
    }
    for(unsigned i=0;i<16;++i){
        o=henka_scene_document_object_default();o.physics.enabled=true;
        o.physics.body_type=HENKA_PHYSICS_BODY_DYNAMIC;o.physics.shape=HENKA_PHYSICS_SHAPE_SPHERE;
        o.physics.sphere_radius=.1f;o.physics.mass=.17f;o.physics.layer=8;o.physics.mask=4|8;
        o.physics.material=(henka_physics_material){.static_friction=.3f,.dynamic_friction=.2f,.linear_damping=1,.angular_damping=1};
        o.transform.position=(henka_vec3){i==0?-1.5f:-.4f+(float)(i%5)*.24f,.1f,(float)(i/5)*.3f-.4f};
        if(i==15)o.transform.position=(henka_vec3){0,.2f,1.8f};
        BILLIARDS_TEST(henka_scene_document_add_object(doc,&o,&binding.balls[i])==HENKA_SUCCESS);
    }
    BILLIARDS_TEST(henka_scene_document_copy(prior,doc)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_scene_document_bridge_create(doc,scene,&bridge)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_scene_document_bridge_set_project_assets(bridge,NULL,".")==HENKA_SUCCESS);
    for(size_t i=0;i<henka_scene_document_get_object_count(doc);++i){
        BILLIARDS_TEST(henka_scene_document_get_object_at(doc,i,&o)==HENKA_SUCCESS);
        henka_entity entity=henka_scene_create_entity(scene);
        BILLIARDS_TEST(entity!=HENKA_INVALID_ENTITY&&sandbox3d_scene_document_bridge_bind(bridge,o.id,entity)==HENKA_SUCCESS);
        BILLIARDS_TEST(sandbox3d_scene_document_bridge_apply_object(bridge,o.id)==HENKA_SUCCESS);
        if(o.id==binding.table)BILLIARDS_TEST(henka_scene_set_entity_local_bounds(scene,entity,(henka_bounds){{0,0,0},{.1f,.1f,.1f}})==HENKA_SUCCESS);
        if(o.id==binding.balls[0])cue_entity=entity;
    }
    BILLIARDS_TEST(sandbox3d_play_session_create_with_project_root(bridge,world,".",&session)==HENKA_SUCCESS);
    sandbox3d_billiards_binding invalid=binding;invalid.balls[1]=invalid.balls[0];
    BILLIARDS_TEST(sandbox3d_play_session_set_billiards(session,&invalid)==HENKA_ERROR_INVALID_ARGUMENT);
    BILLIARDS_TEST(sandbox3d_play_session_set_billiards(session,&binding)==HENKA_SUCCESS);
    BILLIARDS_TEST(henka_script_state_store_create(&store)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_set_script_state_store(session,store)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_shoot(session,(henka_vec3){1,0,0},.5f)!=HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_open(session,(henka_ray){{-3,.2f,0},{-1,0,0}},actor)!=HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_open(session,(henka_ray){{-3,.2f,0},{1,0,0}},actor)==HENKA_SUCCESS);
    for(unsigned i=0;i<120;++i)BILLIARDS_TEST(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_get_view(session,&view)==HENKA_SUCCESS&&view.active&&view.ready&&view.pocketed_mask==(UINT32_C(1)<<15)&&view.shots==0);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_shoot(session,(henka_vec3){1,0,0},NAN)!=HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_shoot(session,(henka_vec3){1,0,0},.8f)==HENKA_SUCCESS);
    henka_physics_body_state cue={0};bool have=false;
    for(size_t i=0;i<henka_physics_world_get_debug_shape_count(world);++i){
        henka_physics_debug_shape sh;BILLIARDS_TEST(henka_physics_world_get_debug_shape(world,i,&sh)==HENKA_SUCCESS);
        henka_physics_body_state b;BILLIARDS_TEST(henka_physics_body_get_state(world,sh.body,&b)==HENKA_SUCCESS);
        if(b.linked_entity==cue_entity){cue=b;have=true;break;}
    }
    BILLIARDS_TEST(have&&cue.linear_velocity.x>1.4f&&cue.angular_velocity.z<0);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_get_view(session,&view)==HENKA_SUCCESS&&view.shots==1&&!view.ready);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_shoot(session,(henka_vec3){1,0,0},.8f)!=HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_close(session)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_get_view(session,&view)==HENKA_SUCCESS&&!view.active&&view.shots==1);
    BILLIARDS_TEST(sandbox3d_play_session_stop(session)==HENKA_SUCCESS&&henka_physics_world_get_body_count(world)==0);
    BILLIARDS_TEST(henka_scene_document_content_equal(prior,doc,&equal)==HENKA_SUCCESS&&equal);
    BILLIARDS_TEST(henka_script_state_store_get_count(store)>0U);
    BILLIARDS_TEST(henka_script_state_store_save_file(store,".",state_path)==HENKA_SUCCESS);
    state_owned=true;
    BILLIARDS_TEST(henka_script_state_store_create(&restored)==HENKA_SUCCESS);
    BILLIARDS_TEST(henka_script_state_store_load_file(restored,".",state_path)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_set_script_state_store(session,restored)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_get_view(session,&view)==HENKA_SUCCESS&&
        !view.active&&view.moving&&view.shots==1&&view.pocketed_mask==(UINT32_C(1)<<15));
    have=false;
    for(size_t i=0;i<henka_physics_world_get_debug_shape_count(world);++i){
        henka_physics_debug_shape sh;BILLIARDS_TEST(henka_physics_world_get_debug_shape(world,i,&sh)==HENKA_SUCCESS);
        henka_physics_body_state b;BILLIARDS_TEST(henka_physics_body_get_state(world,sh.body,&b)==HENKA_SUCCESS);
        if(b.linked_entity==cue_entity){
            BILLIARDS_TEST(!memcmp(&b.transform.position,&cue.transform.position,sizeof(henka_vec3)));
            BILLIARDS_TEST(!memcmp(&b.linear_velocity,&cue.linear_velocity,sizeof(henka_vec3)));
            BILLIARDS_TEST(!memcmp(&b.angular_velocity,&cue.angular_velocity,sizeof(henka_vec3)));
            cue=b;have=true;break;
        }
    }
    BILLIARDS_TEST(have);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_open(session,(henka_ray){{-3,.2f,0},{1,0,0}},actor)==HENKA_SUCCESS);
    /* Controlled native drop into a real pocket plate verifies scratch
     * scoring and the safe authored cue spot without fabricating contacts. */
    henka_transform drop=cue.transform;drop.position=(henka_vec3){-1.5f,.2f,1.8f};
    BILLIARDS_TEST(henka_physics_body_set_transform(world,cue.id,drop,true)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_respot(session)!=HENKA_SUCCESS);
    for(unsigned i=0;i<120;++i)BILLIARDS_TEST(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_get_view(session,&view)==HENKA_SUCCESS&&view.scratch&&
        !view.moving&&!view.ready&&view.scratches==1&&view.pocketed_mask==(UINT32_C(1)<<15));
    BILLIARDS_TEST(sandbox3d_play_session_billiards_respot(session)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_get_view(session,&view)==HENKA_SUCCESS&&
        !view.scratch&&view.scratches==1&&view.ready&&view.cue_position.x==-1.5f);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_shoot(session,(henka_vec3){1,0,0},.8f)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_new_rack(session)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_get_view(session,&view)==HENKA_SUCCESS&&
        !view.scratch&&!view.moving&&view.ready&&view.shots==0&&view.scratches==0&&view.pocketed_mask==0);
    BILLIARDS_TEST(sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_billiards_get_view(session,&view)==HENKA_SUCCESS&&
        !view.active&&!view.scratch&&!view.moving&&view.shots==0&&view.scratches==0&&view.pocketed_mask==0);
    BILLIARDS_TEST(sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    BILLIARDS_TEST(henka_script_state_store_remove(restored,(henka_script_state_identity){binding.table,UINT64_MAX},1)==HENKA_SUCCESS);
    BILLIARDS_TEST(sandbox3d_play_session_start(session)!=HENKA_SUCCESS&&henka_physics_world_get_body_count(world)==0);
    BILLIARDS_TEST(henka_scene_document_content_equal(prior,doc,&equal)==HENKA_SUCCESS&&equal);
    pass=true;
done_billiards:
    sandbox3d_play_session_destroy(session);sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(world);henka_scene_destroy(scene);
    henka_scene_document_destroy(doc);henka_scene_document_destroy(prior);
    henka_authoring_mesh_destroy(mesh);
    henka_script_state_store_destroy(restored);henka_script_state_store_destroy(store);
    if(state_owned)(void)remove(state_path);
    if(owned)(void)remove(path);
    return pass&&henka_memory_get_allocation_count()==baseline;
#undef BILLIARDS_TEST
}


static bool test_air_hockey_native_practice(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_scene_document* doc=NULL,*prior=NULL;
    henka_scene* scene=NULL;henka_physics_world* world=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;sandbox3d_play_session* session=NULL;
    henka_script_state_store* store=NULL;
    sandbox3d_air_hockey_binding binding={0};
    sandbox3d_air_hockey_view view={0},saved={0};
    henka_scene_document_id actor=0;henka_entity entities[13]={0};henka_scene_document_id ids[13]={0};
    bool pass=false,equal=false;
#define AIR_TEST(c) do{if(!(c)){fprintf(stderr,"air hockey Play line %d: %s\n",__LINE__,#c);goto air_done;}}while(0)
    AIR_TEST(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    AIR_TEST(henka_scene_document_create(&prior)==HENKA_SUCCESS);
    AIR_TEST(henka_scene_create(&scene)==HENKA_SUCCESS);
    AIR_TEST(henka_physics_world_create(&world)==HENKA_SUCCESS);
    const henka_vec3 positions[13]={{0,.8f,.35f},{0,-.01f,0},
        {0,.01f,0},{0,.02f,.60f},{0,.02f,-.60f},
        {-.575f,.03f,0},{.575f,.03f,0},
        {-.375f,.03f,-.925f},{.375f,.03f,-.925f},
        {-.375f,.03f,.925f},{.375f,.03f,.925f},{0,.02f,-.98f},{0,.02f,.98f}};
    const henka_vec3 half[13]={{.05f,.05f,.05f},{.55f,.01f,.9f},
        {.04f,.01f,.04f},{.075f,.02f,.075f},{.075f,.02f,.075f},
        {.025f,.03f,.925f},{.025f,.03f,.925f},{.175f,.03f,.025f},{.175f,.03f,.025f},
        {.175f,.03f,.025f},{.175f,.03f,.025f},{.20f,.02f,.08f},{.20f,.02f,.08f}};
    for(size_t i=0;i<13;++i)
    {
        henka_scene_document_object o=henka_scene_document_object_default();
        o.transform.position=positions[i];
        if(i>=1U&&i<=10U){o.interaction.enabled=true;o.interaction.max_distance=1.2f;memcpy(o.interaction.prompt,"Air hockey",sizeof("Air hockey"));}
        if(i>=11U){o.visible=false;o.renderer.enabled=false;}
        AIR_TEST(henka_scene_document_add_object(doc,&o,&ids[i])==HENKA_SUCCESS);
    }
    actor=ids[0];binding.table=ids[1];for(size_t i=0;i<11;++i)binding.bodies[i]=ids[i+2U];
    AIR_TEST(henka_scene_document_copy(prior,doc)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_scene_document_bridge_create(doc,scene,&bridge)==HENKA_SUCCESS);
    for(size_t i=0;i<13U;++i){
        entities[i]=henka_scene_create_entity(scene);
        AIR_TEST(entities[i]!=HENKA_INVALID_ENTITY&&sandbox3d_scene_document_bridge_bind(bridge,ids[i],entities[i])==HENKA_SUCCESS&&
            sandbox3d_scene_document_bridge_apply_object(bridge,ids[i])==HENKA_SUCCESS);
        AIR_TEST(henka_scene_set_entity_local_bounds(scene,entities[i],(henka_bounds){{0,0,0},half[i]})==HENKA_SUCCESS);
    }
    AIR_TEST(sandbox3d_play_session_create(bridge,world,&session)==HENKA_SUCCESS);
    sandbox3d_air_hockey_binding bad=binding;bad.bodies[10]=bad.bodies[9];
    AIR_TEST(sandbox3d_play_session_set_air_hockey(session,&bad)!=HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_set_air_hockey(session,&binding)==HENKA_SUCCESS);
    AIR_TEST(henka_script_state_store_create(&store)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_set_script_state_store(session,store)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_air_hockey_input(session,(henka_vec2){0,-1})!=HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_air_hockey_open(session,(henka_ray){{0,.8f,.35f},{0,1,0}},actor)!=HENKA_SUCCESS);
    sandbox3d_play_interaction_target target={0};
    AIR_TEST(sandbox3d_play_session_query_interaction(session,(henka_ray){{0,.8f,0},{0,-1,0}},actor,&target)==HENKA_SUCCESS&&
        target.result==HENKA_INTERACTION_RESULT_AVAILABLE&&target.document_id==binding.table);
    AIR_TEST(sandbox3d_play_session_air_hockey_open(session,(henka_ray){{0,.8f,0},{0,-1,0}},actor)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_air_hockey_input(session,(henka_vec2){0,-1})==HENKA_SUCCESS);
    for(unsigned i=0;i<30;++i)AIR_TEST(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_air_hockey_get_view(session,&view)==HENKA_SUCCESS&&view.active&&view.player_position.z<.15f);
    AIR_TEST(hypotf(view.puck_velocity.x,view.puck_velocity.y)>.03f||fabsf(view.puck_position.z)>.03f);
    AIR_TEST(sandbox3d_play_session_air_hockey_close(session)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_air_hockey_get_view(session,&saved)==HENKA_SUCCESS&&!saved.active);
    for(unsigned i=0;i<10;++i)AIR_TEST(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_air_hockey_get_view(session,&view)==HENKA_SUCCESS&&
        view.puck_position.x==saved.puck_position.x&&view.puck_position.z==saved.puck_position.z);
    AIR_TEST(sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    AIR_TEST(henka_scene_document_content_equal(doc,prior,&equal)==HENKA_SUCCESS&&equal);
    AIR_TEST(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_air_hockey_get_view(session,&view)==HENKA_SUCCESS&&!view.active&&
        view.puck_position.x==saved.puck_position.x&&view.puck_position.z==saved.puck_position.z&&
        view.puck_velocity.x==saved.puck_velocity.x&&view.puck_velocity.y==saved.puck_velocity.y);
    AIR_TEST(sandbox3d_play_session_air_hockey_open(session,(henka_ray){{0,.8f,.35f},{0,-1,0}},actor)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_air_hockey_reset(session)==HENKA_SUCCESS);
    AIR_TEST(sandbox3d_play_session_air_hockey_get_view(session,&view)==HENKA_SUCCESS&&view.player_score==0&&
        view.opponent_score==0&&fabsf(view.puck_position.z)<.001f);
    AIR_TEST(sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    pass=true;
air_done:
    sandbox3d_play_session_destroy(session);sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(world);henka_scene_destroy(scene);henka_scene_document_destroy(doc);henka_scene_document_destroy(prior);
    henka_script_state_store_destroy(store);
    return pass&&henka_memory_get_allocation_count()==baseline;
#undef AIR_TEST
}
static bool test_foosball_native_practice(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_scene_document *doc=NULL,*prior=NULL;henka_scene* scene=NULL;henka_physics_world* world=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;sandbox3d_play_session* session=NULL;
    henka_script_state_store* store=NULL;sandbox3d_foosball_binding b={0};
    sandbox3d_foosball_view view={0},saved={0};bool ok=false,equal=false;
    enum {N=SANDBOX3D_FOOS_BINDING_IDS+1};
    henka_scene_document_id ids[N]={0};henka_entity entities[N]={0};
    henka_vec3 pos[N]={{0,.8f,.35f},{0,-.01f,0},{0,.0175f,0},
        {-.515f,.028f,0},{.515f,.028f,0},{-.325f,.043f,-.875f},{.325f,.043f,-.875f},
        {-.325f,.043f,.875f},{.325f,.043f,.875f},{0,.045f,-.88f},{0,.045f,.88f}};
    henka_vec3 half[N]={{.05f,.05f,.05f},{.495f,.01f,.84f},{.0175f,.0175f,.0175f},
        {.035f,.07f,.91f},{.035f,.07f,.91f},{.17f,.07f,.035f},{.17f,.07f,.035f},
        {.17f,.07f,.035f},{.17f,.07f,.035f},{.155f,.08f,.04f},{.155f,.08f,.04f}};
    const unsigned counts[]={1U,2U,3U,5U,5U,3U,2U,1U};
    const bool handles[]={false,false,true,false,true,false,true,true};
    const float spacing[]={0.f,.32f,.26f,.16f,.16f,.26f,.32f,0.f};
    for(unsigned row=0;row<SANDBOX3D_FOOS_ROWS;++row)
    {
        const unsigned i=11U+sandbox3d_foos_row_first(row);const float z=-.73f+.208f*(float)row;
        pos[i]=(henka_vec3){0,.098f,z};half[i]=(henka_vec3){.79f,.0105f,.0105f};
        pos[i+1U]=(henka_vec3){handles[row]?.735f:-.735f,.098f,z};half[i+1U]=(henka_vec3){.062f,.024f,.024f};
        for(unsigned j=0;j<counts[row];++j)
        {
            pos[i+2U+j]=(henka_vec3){((float)j-((float)counts[row]-1.f)*.5f)*spacing[row],.098f,z};
            half[i+2U+j]=(henka_vec3){.03f,.09f,.027f};
        }
    }
#define FOOS_TEST(x) do{if(!(x)){fprintf(stderr,"Foosball Play line %d: %s\n",__LINE__,#x);goto done_foos;}}while(0)
    FOOS_TEST(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    FOOS_TEST(henka_scene_document_create(&prior)==HENKA_SUCCESS);
    FOOS_TEST(henka_scene_create(&scene)==HENKA_SUCCESS);
    FOOS_TEST(henka_physics_world_create(&world)==HENKA_SUCCESS);
    for(unsigned i=0;i<N;++i)
    {
        henka_scene_document_object o=henka_scene_document_object_default();o.transform.position=pos[i];
        if(i==9U||i==10U){o.visible=false;o.renderer.enabled=false;}
        else if(i){o.interaction.enabled=true;o.interaction.max_distance=1.5f;memcpy(o.interaction.prompt,"Foosball",sizeof("Foosball"));}
        FOOS_TEST(henka_scene_document_add_object(doc,&o,&ids[i])==HENKA_SUCCESS);
    }
    b.table=ids[1];b.ball=ids[2];
    for(unsigned i=0;i<8;++i)b.boxes[i]=ids[i+3U];
    for(unsigned i=0;i<SANDBOX3D_FOOS_ACTORS;++i)b.actors[i]=ids[i+11U];
    FOOS_TEST(henka_scene_document_copy(prior,doc)==HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_scene_document_bridge_create(doc,scene,&bridge)==HENKA_SUCCESS);
    for(unsigned i=0;i<N;++i)
    {
        entities[i]=henka_scene_create_entity(scene);
        FOOS_TEST(entities[i]!=HENKA_INVALID_ENTITY&&sandbox3d_scene_document_bridge_bind(bridge,ids[i],entities[i])==HENKA_SUCCESS&&
            sandbox3d_scene_document_bridge_apply_object(bridge,ids[i])==HENKA_SUCCESS);
        FOOS_TEST(henka_scene_set_entity_local_bounds(scene,entities[i],(henka_bounds){{0,0,0},half[i]})==HENKA_SUCCESS);
    }
    FOOS_TEST(sandbox3d_play_session_create(bridge,world,&session)==HENKA_SUCCESS);
    sandbox3d_foosball_binding bad=b;bad.actors[1]=bad.actors[0];
    FOOS_TEST(sandbox3d_play_session_set_foosball(session,&bad)!=HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_set_foosball(session,&b)==HENKA_SUCCESS);
    FOOS_TEST(henka_script_state_store_create(&store)==HENKA_SUCCESS);
    const henka_script_state_identity other={ids[0],2U};
    FOOS_TEST(henka_script_state_store_set(store,other,1U,(henka_script_state_value){.type=HENKA_SCRIPT_STATE_VALUE_I32,.as.i32=77})==HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_set_script_state_store(session,store)==HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    const henka_ray ray={{0,.8f,0},{0,-1,0}};
    FOOS_TEST(sandbox3d_play_session_foosball_open(session,(henka_ray){{0,.8f,0},{0,1,0}},ids[0])!=HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_foosball_serve(session)!=HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_foosball_open(session,ray,ids[0])==HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_foosball_input(session,8U,(henka_vec2){0})!=HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_foosball_serve(session)==HENKA_SUCCESS);
    bool struck=false;
    for(unsigned tick=0;tick<80U;++tick)
    {
        FOOS_TEST(sandbox3d_play_session_foosball_get_view(session,&view)==HENKA_SUCCESS&&view.active);
        const float rel=view.state.ball.position.z-pos[11U+sandbox3d_foos_row_first(3U)].z;
        henka_vec2 input={0,rel<.063f&&rel>.033f?-1.f:0.f};
        FOOS_TEST(sandbox3d_play_session_foosball_input(session,3U,input)==HENKA_SUCCESS);
        FOOS_TEST(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
        FOOS_TEST(sandbox3d_play_session_foosball_get_view(session,&view)==HENKA_SUCCESS);
        if(view.state.ball_velocity.z>.3f){struck=true;break;}
    }
    FOOS_TEST(struck);
    FOOS_TEST(sandbox3d_play_session_foosball_close(session)==HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_foosball_get_view(session,&saved)==HENKA_SUCCESS&&!saved.active);
    for(unsigned i=0;i<5U;++i)FOOS_TEST(sandbox3d_play_session_tick(session)==HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_foosball_get_view(session,&view)==HENKA_SUCCESS&&
        !memcmp(&view.state.ball,&saved.state.ball,sizeof(saved.state.ball)));
    FOOS_TEST(sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    FOOS_TEST(henka_scene_document_content_equal(doc,prior,&equal)==HENKA_SUCCESS&&equal);
    henka_script_state_value value={0};bool present=false;
    FOOS_TEST(henka_script_state_store_get(store,other,1U,&value,&present)==HENKA_SUCCESS&&present&&value.as.i32==77);
    FOOS_TEST(sandbox3d_play_session_start(session)==HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_foosball_get_view(session,&view)==HENKA_SUCCESS&&!view.active&&
        fabsf(view.state.ball.position.z-saved.state.ball.position.z)<.000001f&&
        fabsf(view.state.ball_velocity.z-saved.state.ball_velocity.z)<.000001f&&
        fabsf(view.state.angles[3]-saved.state.angles[3])<.00001f);
    FOOS_TEST(sandbox3d_play_session_foosball_open(session,ray,ids[0])==HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_foosball_reset(session)==HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_foosball_get_view(session,&view)==HENKA_SUCCESS&&view.state.awaiting_serve&&
        !view.state.scores[0]&&!view.state.scores[1]&&fabsf(view.state.ball.position.z)<.00001f);
    FOOS_TEST(sandbox3d_play_session_stop(session)==HENKA_SUCCESS);
    const henka_script_state_identity native={b.table,UINT64_MAX};
    FOOS_TEST(henka_script_state_store_remove(store,native,1U)==HENKA_SUCCESS);
    FOOS_TEST(sandbox3d_play_session_start(session)==HENKA_ERROR_INVALID_ARGUMENT&&
        sandbox3d_play_session_get_state(session)==SANDBOX3D_PLAY_SESSION_STOPPED&&
        !sandbox3d_scene_document_bridge_is_play_locked(bridge));
    ok=true;
done_foos:
    sandbox3d_play_session_destroy(session);sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(world);henka_scene_destroy(scene);henka_scene_document_destroy(doc);henka_scene_document_destroy(prior);
    henka_script_state_store_destroy(store);
    return ok&&henka_memory_get_allocation_count()==baseline;
#undef FOOS_TEST
}

static bool test_dynamic_play_inventory(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_scene_document* doc=NULL;henka_scene* scene=NULL;henka_physics_world* world=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;sandbox3d_play_session* play=NULL;
    bool ok=false;
#define INVENTORY_CHECK(x) do{if(!(x)){fprintf(stderr,"Dynamic Play inventory line %d: %s\n",__LINE__,#x);goto done;}}while(0)
    INVENTORY_CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    INVENTORY_CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    INVENTORY_CHECK(henka_physics_world_create(&world)==HENKA_SUCCESS);
    INVENTORY_CHECK(sandbox3d_scene_document_bridge_create(doc,scene,&bridge)==HENKA_SUCCESS);
    unsigned growth_failures=0;
    for(unsigned i=0;i<1200U;++i)
    {
        henka_scene_document_object o=henka_scene_document_object_default();henka_scene_document_id id=0;
        o.transform.position.x=(float)i*.001f;
        INVENTORY_CHECK(henka_scene_document_add_object(doc,&o,&id)==HENKA_SUCCESS);
        henka_entity entity=henka_scene_create_entity(scene);INVENTORY_CHECK(entity!=HENKA_INVALID_ENTITY);
        henka_memory_test_fail_after(0U);
        henka_result r=sandbox3d_scene_document_bridge_bind(bridge,id,entity);
        henka_memory_test_disable_failures();
        if(r==HENKA_ERROR_OUT_OF_MEMORY)
        {
            ++growth_failures;
            INVENTORY_CHECK(sandbox3d_scene_document_bridge_get_binding_count(bridge)==i);
            r=sandbox3d_scene_document_bridge_bind(bridge,id,entity);
        }
        INVENTORY_CHECK(r==HENKA_SUCCESS);
        INVENTORY_CHECK(sandbox3d_scene_document_bridge_apply_object(bridge,id)==HENKA_SUCCESS);
    }
    INVENTORY_CHECK(growth_failures>0U&&sandbox3d_scene_document_bridge_validate(bridge)==HENKA_SUCCESS);
    INVENTORY_CHECK(sandbox3d_play_session_create(bridge,world,&play)==HENKA_SUCCESS);
    henka_memory_test_fail_after(1U);
    henka_result start=sandbox3d_play_session_start(play);
    henka_memory_test_disable_failures();
    INVENTORY_CHECK(start==HENKA_ERROR_OUT_OF_MEMORY);
    INVENTORY_CHECK(sandbox3d_play_session_get_state(play)==SANDBOX3D_PLAY_SESSION_STOPPED);
    INVENTORY_CHECK(!sandbox3d_scene_document_bridge_is_play_locked(bridge));
    INVENTORY_CHECK(sandbox3d_play_session_start(play)==HENKA_SUCCESS);
    INVENTORY_CHECK(sandbox3d_play_session_tick(play)==HENKA_SUCCESS);
    INVENTORY_CHECK(sandbox3d_play_session_stop(play)==HENKA_SUCCESS);
    for(unsigned i=0;i<1200U;++i)
    {
        henka_entity entity=HENKA_INVALID_ENTITY;henka_transform t={0};
        INVENTORY_CHECK(sandbox3d_scene_document_bridge_get_entity(bridge,i+1U,&entity)==HENKA_SUCCESS);
        INVENTORY_CHECK(henka_scene_get_entity_transform(scene,entity,&t)==HENKA_SUCCESS&&t.position.x==(float)i*.001f);
    }
    ok=true;
done:
    henka_memory_test_disable_failures();
    sandbox3d_play_session_destroy(play);sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(world);henka_scene_destroy(scene);henka_scene_document_destroy(doc);
    return ok&&henka_memory_get_allocation_count()==baseline;
#undef INVENTORY_CHECK
}

int main(void)
{
    if(!test_dynamic_play_inventory())return 1;
    if(!test_foosball_native_practice())return 1;
    if(!test_air_hockey_native_practice())return 1;
    if(!test_billiards_native_round())return 1;
    if(!test_native_static_mesh_play())return 1;
    if (!test_project_audio_source(false, false) || !test_project_audio_source(true, false) ||
        !test_project_audio_source(false, true) || !test_project_audio_source(true, true))
    {
        fprintf(stderr, "Project audio ownership regression failed.\n");
        return 1;
    }
    if(!test_persisted_oriented_box_play())return 1;
    if(!test_authored_hinged_door_play())return 1;
    char audio_path[96];
    bool owns_audio = false;
    henka_scene_document* document = NULL;
    sandbox3d_scene_document_bridge* bridge = NULL;
    sandbox3d_play_session* session = NULL;
    henka_scene* scene = NULL;
    henka_physics_world* physics_world = NULL;
    henka_audio_system* audio_system = NULL;
    henka_engine asset_engine;
    henka_asset_manager* asset_manager = NULL;
    henka_scene_document_object object = henka_scene_document_object_default();
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_audio_listener authored_listener = henka_audio_listener_default();
    henka_audio_listener runtime_listener;
    henka_transform transform;
    henka_transform stepped_transform;
    henka_script_host* script_host;
    henka_script_state_store* script_state_store = NULL;
    henka_script_state_value state_value = {0};
    henka_script_api_value arguments[2];
    henka_script_api_value output;
    henka_script_event script_event;
    henka_script_source_diagnostic reload_diagnostic;
    bool state_present = false;
    henka_result tick_result = HENKA_SUCCESS;
    size_t tick_count;
    int exit_code = 1;

    if (!test_native_interaction_signal()) return 1;

    if (!test_authored_capsule_persistence_and_play())
    {
        fprintf(stderr, "authored capsule persistence and Play integration test failed\n");
        return 1;
    }
    if (!test_character_controller_play_integration(false,false,false) ||
        !test_character_controller_play_integration(true,false,false) ||
        !test_character_controller_play_integration(false,true,false) ||
        !test_character_controller_play_integration(false,false,true))
    {
        fprintf(stderr, "character controller Play integration test failed\n");
        return 1;
    }
    if (!test_advanced_physics_play_overrides())
    {
        fprintf(stderr,"advanced physics Play override test failed\n");
        return 1;
    }
    if (!test_play_session_stop_retry_after_body_failure())
    {
        fprintf(stderr, "Play stop retry after body failure test failed\n");
        return 1;
    }

    object.behavior_count = 2U;
    object.behaviors[0] = henka_scene_document_behavior_default();
    object.behaviors[0].id = 10U;
    object.behaviors[0].language = HENKA_SCRIPT_LANGUAGE_HENKASCRIPT;
    (void)snprintf(
        object.behaviors[0].asset_path,
        sizeof(object.behaviors[0].asset_path),
        "%s",
        "tests/fixtures/scripts/publisher.hks");
    object.behaviors[1] = henka_scene_document_behavior_default();
    object.behaviors[1].id = 11U;
    object.behaviors[1].language = HENKA_SCRIPT_LANGUAGE_LUA;
    (void)snprintf(
        object.behaviors[1].asset_path,
        sizeof(object.behaviors[1].asset_path),
        "%s",
        "tests/fixtures/scripts/subscriber.lua");

    object.audio.enabled = true;
    object.audio.looping = true;
    object.audio.spatial = true;
    object.audio.streaming = true;
    owns_audio = test_reserve_audio_path(audio_path, sizeof(audio_path));
    if (!owns_audio) goto cleanup;
    (void)snprintf(object.audio.clip_path, sizeof(object.audio.clip_path), "%s", audio_path);

    memset(&asset_engine, 0, sizeof(asset_engine));
    asset_engine.asset_base_path = ".";
    asset_manager = (henka_asset_manager*)henka_malloc(sizeof(*asset_manager));
    if (asset_manager != NULL)
    {
        memset(asset_manager, 0, sizeof(*asset_manager));
        asset_manager->engine = &asset_engine;
    }
    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_physics_world_create(&physics_world) != HENKA_SUCCESS ||
        henka_script_state_store_create(&script_state_store) != HENKA_SUCCESS ||
        !test_write_audio_fixture(audio_path) ||
        henka_audio_system_create(&(henka_audio_system_config){0U}, &audio_system) != HENKA_SUCCESS ||
        asset_manager == NULL)
    {
        goto cleanup;
    }
    authored_listener.position = (henka_vec3){3.0f, 4.0f, -5.0f};
    authored_listener.forward = (henka_vec3){0.0f, 0.0f, -1.0f};
    authored_listener.up = (henka_vec3){0.0f, 1.0f, 0.0f};
    if (henka_scene_document_set_audio_listener(document, authored_listener) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    object.transform.position = (henka_vec3){0.0f, 5.0f, 0.0f};
    object.physics.enabled = true;
    object.physics.body_type = HENKA_PHYSICS_BODY_DYNAMIC;
    object.physics.shape = HENKA_PHYSICS_SHAPE_SPHERE;
    object.physics.sphere_radius = 0.5f;
    object.physics.mass = 1.0f;
    if (henka_scene_document_add_object(document, &object, &object_id) != HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(scene, "Play Object")) == HENKA_INVALID_ENTITY ||
        sandbox3d_scene_document_bridge_create(document, scene, &bridge) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, object_id, entity) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_object(bridge, object_id) != HENKA_SUCCESS ||
        sandbox3d_play_session_create(bridge, physics_world, &session) != HENKA_SUCCESS ||
        sandbox3d_play_session_set_script_state_store(session, script_state_store) != HENKA_SUCCESS ||
        sandbox3d_play_session_set_audio_system(session, audio_system) != HENKA_SUCCESS ||
        sandbox3d_play_session_set_audio_asset_manager(session, asset_manager) != HENKA_SUCCESS ||
        sandbox3d_play_session_get_state(session) != SANDBOX3D_PLAY_SESSION_STOPPED ||
        sandbox3d_play_session_start(session) != HENKA_SUCCESS ||
        sandbox3d_play_session_get_state(session) != SANDBOX3D_PLAY_SESSION_RUNNING ||
        henka_audio_system_get_active_voice_count(audio_system) != 1U ||
        henka_audio_system_get_listener(audio_system, &runtime_listener) != HENKA_SUCCESS ||
        runtime_listener.position.x != authored_listener.position.x ||
        runtime_listener.position.y != authored_listener.position.y ||
        runtime_listener.position.z != authored_listener.position.z ||
        runtime_listener.forward.y != authored_listener.forward.y ||
        runtime_listener.up.z != authored_listener.up.z ||
        (script_host = sandbox3d_play_session_get_script_host(session)) == NULL)
    {
        goto cleanup;
    }
    {
        float audio_samples[HENKA_AUDIO_OUTPUT_CHANNELS];
        if (henka_audio_system_mix(audio_system, audio_samples, 1U) != HENKA_SUCCESS ||
            fabsf(audio_samples[0]) <= 0.0001f || fabsf(audio_samples[1]) <= 0.0001f ||
            sandbox3d_play_session_pause(session) != HENKA_SUCCESS ||
            henka_audio_system_mix(audio_system, audio_samples, 1U) != HENKA_SUCCESS ||
            fabsf(audio_samples[0]) > 0.0001f || fabsf(audio_samples[1]) > 0.0001f ||
            sandbox3d_play_session_resume(session) != HENKA_SUCCESS ||
            henka_audio_system_mix(audio_system, audio_samples, 1U) != HENKA_SUCCESS ||
            fabsf(audio_samples[0]) <= 0.0001f || fabsf(audio_samples[1]) <= 0.0001f)
        {
            goto cleanup;
        }
    }
    arguments[0] = (henka_script_api_value){
        HENKA_SCRIPT_API_VALUE_ENTITY, {.entity = object_id}, false};
    if (henka_script_host_invoke(
            script_host,
            HENKA_SCRIPT_API_AUDIO_STOP,
            arguments,
            1U,
            &output) != HENKA_SUCCESS ||
        output.type != HENKA_SCRIPT_API_VALUE_RESULT ||
        output.as.result != HENKA_SUCCESS ||
        henka_audio_system_get_active_voice_count(audio_system) != 0U ||
        henka_script_host_invoke(
            script_host,
            HENKA_SCRIPT_API_AUDIO_IS_PLAYING,
            arguments,
            1U,
            &output) != HENKA_SUCCESS ||
        output.type != HENKA_SCRIPT_API_VALUE_BOOL || output.as.boolean ||
        henka_script_host_invoke(
            script_host,
            HENKA_SCRIPT_API_AUDIO_RESTART,
            arguments,
            1U,
            &output) != HENKA_SUCCESS ||
        output.type != HENKA_SCRIPT_API_VALUE_RESULT ||
        output.as.result != HENKA_SUCCESS ||
        henka_audio_system_get_active_voice_count(audio_system) != 1U ||
        henka_script_host_invoke(
            script_host,
            HENKA_SCRIPT_API_AUDIO_IS_PLAYING,
            arguments,
            1U,
            &output) != HENKA_SUCCESS ||
        output.type != HENKA_SCRIPT_API_VALUE_BOOL || !output.as.boolean)
    {
        goto cleanup;
    }
    if (sandbox3d_play_session_reload_behavior(
            session, object_id, 10U, &reload_diagnostic) != HENKA_SUCCESS ||
        reload_diagnostic.result != HENKA_SUCCESS ||
        reload_diagnostic.message[0] != '\0' ||
        sandbox3d_play_session_reload_behavior(
            session, object_id, 999U, &reload_diagnostic) !=
            HENKA_ERROR_INVALID_ARGUMENT ||
        reload_diagnostic.result != HENKA_ERROR_INVALID_ARGUMENT ||
        reload_diagnostic.message[0] == '\0' ||
        sandbox3d_play_session_reload_behavior(
            session, object_id, 11U, &reload_diagnostic) != HENKA_SUCCESS ||
        reload_diagnostic.result != HENKA_SUCCESS ||
        henka_script_state_store_get(
            script_state_store,
            (henka_script_state_identity){object_id, 11U},
            90U,
            &state_value,
            &state_present) != HENKA_SUCCESS ||
        !state_present || state_value.type != HENKA_SCRIPT_STATE_VALUE_I32 ||
        state_value.as.i32 != 7)
    {
        goto cleanup;
    }
    if (henka_script_state_store_get(
            script_state_store,
            (henka_script_state_identity){object_id, 11U},
            90U,
            &state_value,
            &state_present) != HENKA_SUCCESS ||
        !state_present || state_value.type != HENKA_SCRIPT_STATE_VALUE_I32 ||
        state_value.as.i32 != 7)
    {
        goto cleanup;
    }
    arguments[0] = (henka_script_api_value){
        HENKA_SCRIPT_API_VALUE_ENTITY, {.entity = object_id}, false};
    arguments[1] = (henka_script_api_value){
        HENKA_SCRIPT_API_VALUE_VEC3, {.vec3 = {1.0f, 4.0f, 0.0f}}, false};
    if (henka_script_host_invoke(
            script_host,
            HENKA_SCRIPT_API_TRANSFORM_SET_POSITION,
            arguments,
            2U,
            &output) != HENKA_SUCCESS ||
        output.type != HENKA_SCRIPT_API_VALUE_RESULT ||
        output.as.result != HENKA_SUCCESS ||
        henka_script_host_invoke(
            script_host,
            HENKA_SCRIPT_API_TRANSFORM_GET_POSITION,
            arguments,
            1U,
            &output) != HENKA_SUCCESS ||
        output.type != HENKA_SCRIPT_API_VALUE_VEC3 ||
        output.as.vec3.x != 1.0f || output.as.vec3.y != 4.0f ||
        output.as.vec3.z != 0.0f)
    {
        goto cleanup;
    }
    if (henka_script_host_invoke(
            script_host,
            HENKA_SCRIPT_API_ENTITY_IS_VALID,
            arguments,
            1U,
            &output) != HENKA_SUCCESS ||
        output.type != HENKA_SCRIPT_API_VALUE_BOOL || !output.as.boolean)
    {
        goto cleanup;
    }
    arguments[1].as.vec3 = (henka_vec3){0.0f, -1.0f, 0.0f};
    if (henka_script_host_invoke(
            script_host,
            HENKA_SCRIPT_API_PHYSICS_APPLY_IMPULSE,
            arguments,
            2U,
            &output) != HENKA_SUCCESS ||
        output.type != HENKA_SCRIPT_API_VALUE_RESULT ||
        output.as.result != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    arguments[0].type = HENKA_SCRIPT_API_VALUE_EVENT_ID;
    arguments[0].as.event_id = 7U;
    arguments[1].type = HENKA_SCRIPT_API_VALUE_ENTITY;
    arguments[1].as.entity = object_id;
    if (henka_script_host_invoke(
            script_host,
            HENKA_SCRIPT_API_EVENTS_EMIT,
            arguments,
            2U,
            &output) != HENKA_SUCCESS ||
        output.type != HENKA_SCRIPT_API_VALUE_RESULT ||
        output.as.result != HENKA_SUCCESS ||
        henka_script_host_poll_event(
            script_host, &script_event) != HENKA_SUCCESS ||
        script_event.event_id != 7U || script_event.source_entity != object_id ||
        henka_script_host_get_pending_event_count(script_host) != 0U)
    {
        goto cleanup;
    }
    if (sandbox3d_scene_document_bridge_apply_object(bridge, object_id) != HENKA_ERROR_INVALID_ARGUMENT ||
        !sandbox3d_scene_document_bridge_is_play_locked(bridge) ||
        sandbox3d_play_session_pause(session) != HENKA_SUCCESS ||
        sandbox3d_play_session_step_fixed(session) != HENKA_SUCCESS ||
        sandbox3d_play_session_get_state(session) != SANDBOX3D_PLAY_SESSION_PAUSED ||
        henka_scene_get_entity_transform(scene, entity, &stepped_transform) != HENKA_SUCCESS ||
        stepped_transform.position.y >= 5.0f ||
        sandbox3d_play_session_reload_behavior(
            session, object_id, 10U, &reload_diagnostic) != HENKA_SUCCESS ||
        reload_diagnostic.result != HENKA_SUCCESS ||
        sandbox3d_play_session_resume(session) != HENKA_SUCCESS ||
        sandbox3d_play_session_tick(session) != HENKA_SUCCESS ||
        sandbox3d_play_session_get_state(session) != SANDBOX3D_PLAY_SESSION_RUNNING ||
        henka_scene_get_entity_transform(scene, entity, &transform) != HENKA_SUCCESS ||
        transform.position.y >= stepped_transform.position.y ||
        henka_scene_set_entity_visible(scene, entity, false) != HENKA_SUCCESS ||
        sandbox3d_play_session_stop(session) != HENKA_SUCCESS ||
        sandbox3d_play_session_get_state(session) != SANDBOX3D_PLAY_SESSION_STOPPED ||
        sandbox3d_scene_document_bridge_is_play_locked(bridge) ||
        henka_scene_get_entity_transform(scene, entity, &transform) != HENKA_SUCCESS ||
        transform.position.y != 5.0f ||
        !henka_scene_is_entity_visible(scene, entity) ||
        henka_audio_system_get_active_voice_count(audio_system) != 0U ||
        sandbox3d_play_session_set_audio_system(session, NULL) != HENKA_SUCCESS ||
        sandbox3d_play_session_start(session) != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_play_session_get_state(session) != SANDBOX3D_PLAY_SESSION_STOPPED ||
        henka_audio_system_get_active_voice_count(audio_system) != 0U ||
        sandbox3d_play_session_set_audio_system(session, audio_system) != HENKA_SUCCESS ||
        henka_physics_world_set_gravity(
            physics_world,
            (henka_vec3){0.0f, FLT_MAX, 0.0f}) != HENKA_SUCCESS ||
        sandbox3d_play_session_start(session) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    for (tick_count = 0U;
         tick_count < 4096U &&
             sandbox3d_play_session_get_state(session) == SANDBOX3D_PLAY_SESSION_RUNNING;
         ++tick_count)
    {
        tick_result = sandbox3d_play_session_tick(session);
    }
    if (tick_result == HENKA_SUCCESS ||
        sandbox3d_play_session_get_state(session) != SANDBOX3D_PLAY_SESSION_PAUSED_ERROR ||
        sandbox3d_play_session_get_last_error(session) == HENKA_SUCCESS ||
        sandbox3d_play_session_stop(session) != HENKA_SUCCESS ||
        sandbox3d_play_session_get_state(session) != SANDBOX3D_PLAY_SESSION_STOPPED ||
        sandbox3d_scene_document_bridge_is_play_locked(bridge))
    {
        goto cleanup;
    }
    henka_scene_destroy_entity(scene, entity);
    {
        const henka_result failed_start = sandbox3d_play_session_start(session);
        const sandbox3d_play_session_state failed_state =
            sandbox3d_play_session_get_state(session);
        const henka_result failed_error = sandbox3d_play_session_get_last_error(session);
        const bool failed_locked = sandbox3d_scene_document_bridge_is_play_locked(bridge);
        if (failed_start != HENKA_ERROR_INVALID_ARGUMENT ||
            failed_state != SANDBOX3D_PLAY_SESSION_STOPPED ||
            failed_error != HENKA_ERROR_INVALID_ARGUMENT ||
            failed_locked)
        {
            goto cleanup;
        }
    }
    exit_code = 0;

cleanup:
    sandbox3d_play_session_destroy(session);
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_physics_world_destroy(physics_world);
    henka_script_state_store_destroy(script_state_store);
    henka_audio_system_destroy(audio_system);
    henka_asset_manager_destroy(asset_manager);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(document);
    if (owns_audio && remove(audio_path) != 0) exit_code = 1;
    return exit_code;
}
