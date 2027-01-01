#include <float.h>
#include <math.h>

#include <henka/character_controller.h>
#include <henka/memory.h>
#include "physics_internal.h"

struct henka_character_controller
{
    henka_physics_world* world;
    henka_physics_body_id body;
    float max_speed;
    float jump_speed;
    float acceleration;
    float deceleration;
    float air_control;
    float slope_limit_cosine;
    float step_height,ground_snap;
    bool tangent_slopes;
    henka_vec3 desired_velocity;
    bool jump_queued;
    bool grounded;
    henka_vec3 ground_normal;
    henka_physics_body_id ground_body;
    bool support_sample_valid;
    henka_vec3 synchronized_body, synchronized_transport, prepared_transport;
    float synchronized_support_y;
    henka_physics_body_id prepared_support;
    henka_vec3 prepared_origin, prepared_chord, planar_carry;
};

static bool henka_character_controller_vec3_finite(henka_vec3 value)
{
    return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

static bool henka_character_controller_double_fits_float(double value)
{
    return isfinite(value) && value >= -(double)FLT_MAX && value <= (double)FLT_MAX;
}

static bool henka_character_controller_slope_limit_cosine(
    float slope_limit_degrees,
    float* out_cosine)
{
    double radians;

    if (out_cosine == NULL || !isfinite(slope_limit_degrees) ||
        slope_limit_degrees < 0.0f || slope_limit_degrees > 90.0f)
    {
        return false;
    }
    radians = (double)slope_limit_degrees *
        3.14159265358979323846 / 180.0;
    if (!isfinite(radians) || !isfinite(cos(radians)))
    {
        return false;
    }
    *out_cosine = (float)cos(radians);
    return isfinite(*out_cosine);
}

static bool henka_character_controller_find_ground_contact(
    const henka_character_controller* controller,
    bool* out_grounded,
    henka_vec3* out_normal,
    henka_physics_body_id* out_body)
{
    const henka_physics_contact* contacts;
    size_t contact_count;
    float best_y = 0.0f;
    bool found = false;
    size_t index;

    if (controller == NULL || out_grounded == NULL || out_normal == NULL ||
        out_body == NULL)
    {
        return false;
    }
    *out_grounded = false;
    *out_normal = (henka_vec3){0.0f, 0.0f, 0.0f};
    *out_body = HENKA_INVALID_PHYSICS_BODY_ID;
    contacts = henka_physics_world_get_contacts(
        controller->world, &contact_count);
    if (contact_count > 0U && contacts == NULL)
    {
        return false;
    }
    for (index = 0U; index < contact_count; ++index)
    {
        henka_physics_contact contact = contacts[index];
        henka_vec3 support_normal;
        henka_physics_body_id support_body;
        double normal_length;

        if (contact.is_trigger ||
            (contact.body_a != controller->body &&
                contact.body_b != controller->body))
        {
            continue;
        }
        support_normal = contact.body_a == controller->body ?
            henka_vec3_scale(contact.normal, -1.0f) : contact.normal;
        support_body = contact.body_a == controller->body ?
            contact.body_b : contact.body_a;
        if (support_body == HENKA_INVALID_PHYSICS_BODY_ID)
        {
            return false;
        }
        normal_length = hypot(
            hypot((double)support_normal.x, (double)support_normal.y),
            (double)support_normal.z);
        if (!henka_character_controller_vec3_finite(support_normal) ||
            !isfinite(normal_length) || fabs(normal_length - 1.0) > 0.001 ||
            support_normal.y <= 0.0001f ||
            support_normal.y + 0.0001f < controller->slope_limit_cosine)
        {
            continue;
        }
        if (!found || support_normal.y > best_y)
        {
            found = true;
            best_y = support_normal.y;
            *out_normal = support_normal;
            *out_body = support_body;
        }
    }
    *out_grounded = found;
    return true;
}

static henka_result henka_character_controller_project_planar_velocity(
    const henka_character_controller* controller,
    henka_vec3 target_velocity,
    henka_vec3* out_velocity)
{
    const henka_physics_contact* contacts;
    size_t contact_count;
    size_t index;

    if (controller == NULL || controller->world == NULL ||
        out_velocity == NULL ||
        !henka_character_controller_vec3_finite(target_velocity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_velocity = target_velocity;
    contacts = henka_physics_world_get_contacts(
        controller->world, &contact_count);
    if (contact_count > 0U && contacts == NULL)
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    for (index = 0U; index < contact_count; ++index)
    {
        henka_physics_contact contact = contacts[index];
        henka_vec3 support_normal;
        double normal_length;
        double horizontal_length;
        double normal_x;
        double normal_z;
        double inward_velocity;
        double next_x;
        double next_z;

        if (contact.is_trigger ||
            (contact.body_a != controller->body &&
                contact.body_b != controller->body))
        {
            continue;
        }
        support_normal = contact.body_a == controller->body ?
            henka_vec3_scale(contact.normal, -1.0f) : contact.normal;
        normal_length = hypot(
            hypot((double)support_normal.x, (double)support_normal.y),
            (double)support_normal.z);
        if (!henka_character_controller_vec3_finite(support_normal) ||
            !isfinite(normal_length) || fabs(normal_length - 1.0) > 0.001)
        {
            return HENKA_ERROR_NUMERIC_RANGE;
        }
        if (support_normal.y + 0.0001f >= controller->slope_limit_cosine)
        {
            continue;
        }
        horizontal_length = hypot(
            (double)support_normal.x, (double)support_normal.z);
        if (!isfinite(horizontal_length))
        {
            return HENKA_ERROR_NUMERIC_RANGE;
        }
        if (horizontal_length <= 0.0001)
        {
            continue;
        }
        normal_x = (double)support_normal.x / horizontal_length;
        normal_z = (double)support_normal.z / horizontal_length;
        inward_velocity = (double)out_velocity->x * normal_x +
            (double)out_velocity->z * normal_z;
        if (!isfinite(inward_velocity) || inward_velocity >= 0.0)
        {
            continue;
        }
        next_x = (double)out_velocity->x - normal_x * inward_velocity;
        next_z = (double)out_velocity->z - normal_z * inward_velocity;
        if (!henka_character_controller_double_fits_float(next_x) ||
            !henka_character_controller_double_fits_float(next_z))
        {
            return HENKA_ERROR_NUMERIC_RANGE;
        }
        out_velocity->x = (float)next_x;
        out_velocity->z = (float)next_z;
    }
    return HENKA_SUCCESS;
}

static henka_result henka_character_controller_approach_planar_velocity(
    henka_vec3 current,
    henka_vec3 target,
    float rate,
    float timestep,
    henka_vec3* out_velocity)
{
    double delta_x;
    double delta_z;
    double delta_length;
    double maximum_delta;
    double scale;
    double next_x;
    double next_z;

    if (out_velocity == NULL || !henka_character_controller_vec3_finite(current) ||
        !henka_character_controller_vec3_finite(target) || !isfinite(rate) ||
        rate < 0.0f || !isfinite(timestep) || timestep <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    delta_x = (double)target.x - (double)current.x;
    delta_z = (double)target.z - (double)current.z;
    delta_length = hypot(delta_x, delta_z);
    if (!isfinite(delta_length))
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    if (delta_length <= 0.0)
    {
        *out_velocity = (henka_vec3){current.x, 0.0f, current.z};
        return HENKA_SUCCESS;
    }
    if (rate <= 0.0f)
    {
        *out_velocity = (henka_vec3){target.x, 0.0f, target.z};
        return HENKA_SUCCESS;
    }

    maximum_delta = (double)rate * (double)timestep;
    if (!isfinite(maximum_delta))
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    if (maximum_delta >= delta_length)
    {
        *out_velocity = (henka_vec3){target.x, 0.0f, target.z};
        return HENKA_SUCCESS;
    }

    scale = maximum_delta / delta_length;
    next_x = (double)current.x + delta_x * scale;
    next_z = (double)current.z + delta_z * scale;
    if (!henka_character_controller_double_fits_float(next_x) ||
        !henka_character_controller_double_fits_float(next_z))
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    *out_velocity = (henka_vec3){(float)next_x, 0.0f, (float)next_z};
    return HENKA_SUCCESS;
}

static bool henka_character_controller_desc_valid(
    const henka_character_controller_desc* desc)
{
    return desc != NULL && isfinite(desc->radius) && desc->radius > 0.0f &&
        isfinite(desc->half_height) && desc->half_height >= 0.0f &&
        isfinite(desc->max_speed) && desc->max_speed > 0.0f &&
        isfinite(desc->jump_speed) && desc->jump_speed >= 0.0f &&
        desc->layer != 0U && desc->mask != 0U;
}

henka_result henka_character_controller_create(
    henka_physics_world* world,
    const henka_character_controller_desc* desc,
    henka_character_controller** out_controller)
{
    henka_character_controller* controller;
    henka_physics_body_desc body_desc;
    henka_result body_result;

    if (out_controller == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_controller = NULL;
    if (world == NULL || !henka_character_controller_desc_valid(desc))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    controller = (henka_character_controller*)henka_malloc(sizeof(*controller));
    if (controller == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    body_desc = (henka_physics_body_desc){0};
    body_desc.type = HENKA_PHYSICS_BODY_DYNAMIC;
    body_desc.transform = desc->transform;
    body_desc.mass = 1.0f;
    body_desc.material = henka_physics_material_default();
    body_desc.collider = henka_physics_collider_capsule(
        desc->radius, desc->half_height);
    body_desc.collider.layer = desc->layer;
    body_desc.collider.mask = desc->mask;
    body_desc.linked_scene = desc->linked_scene;
    body_desc.linked_entity = desc->linked_entity;
    body_result = henka_physics_body_create(world, &body_desc, &controller->body);
    if (body_result != HENKA_SUCCESS)
    {
        henka_free(controller);
        return body_result;
    }

    controller->world = world;
    controller->max_speed = desc->max_speed;
    controller->jump_speed = desc->jump_speed;
    controller->acceleration = 0.0f;
    controller->deceleration = 0.0f;
    controller->air_control = 1.0f;
    controller->slope_limit_cosine = cosf(
        45.0f * 3.14159265358979323846f / 180.0f);
    controller->step_height=controller->ground_snap=0;
    controller->tangent_slopes=false;
    controller->desired_velocity = (henka_vec3){0.0f, 0.0f, 0.0f};
    controller->jump_queued = false;
    controller->prepared_support = HENKA_INVALID_PHYSICS_BODY_ID;
    controller->planar_carry = (henka_vec3){0};
    controller->support_sample_valid = false;
    controller->grounded = false;
    controller->ground_normal = (henka_vec3){0.0f, 0.0f, 0.0f};
    controller->ground_body = HENKA_INVALID_PHYSICS_BODY_ID;
    *out_controller = controller;
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_set_movement_tuning(
    henka_character_controller* controller,
    float acceleration,
    float deceleration)
{
    henka_physics_body_state body_state;

    if (controller == NULL || controller->world == NULL ||
        !isfinite(acceleration) || acceleration < 0.0f ||
        !isfinite(deceleration) || deceleration < 0.0f ||
        henka_physics_body_get_state(
            controller->world,
            controller->body,
            &body_state) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    controller->acceleration = acceleration;
    controller->deceleration = deceleration;
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_set_air_control(
    henka_character_controller* controller,
    float air_control)
{
    henka_physics_body_state body_state;

    if (controller == NULL || controller->world == NULL ||
        !isfinite(air_control) || air_control < 0.0f || air_control > 1.0f ||
        henka_physics_body_get_state(
            controller->world,
            controller->body,
            &body_state) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    controller->air_control = air_control;
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_set_slope_limit(
    henka_character_controller* controller,
    float slope_limit_degrees)
{
    float slope_limit_cosine;
    float previous_slope_limit_cosine;
    henka_physics_body_state body_state;
    bool grounded;
    henka_vec3 ground_normal;
    henka_physics_body_id ground_body;

    if (controller == NULL || controller->world == NULL ||
        !henka_character_controller_slope_limit_cosine(
            slope_limit_degrees, &slope_limit_cosine) ||
        henka_physics_body_get_state(
            controller->world,
            controller->body,
            &body_state) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    previous_slope_limit_cosine = controller->slope_limit_cosine;
    controller->slope_limit_cosine = slope_limit_cosine;
    if (!henka_character_controller_find_ground_contact(
            controller, &grounded, &ground_normal, &ground_body))
    {
        controller->slope_limit_cosine = previous_slope_limit_cosine;
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    if (!grounded || controller->ground_body != ground_body)
    {
        controller->prepared_support = HENKA_INVALID_PHYSICS_BODY_ID;
        controller->planar_carry = (henka_vec3){0};
        controller->support_sample_valid = false;
    }
    controller->grounded = grounded;
    controller->ground_normal = ground_normal;
    controller->ground_body = ground_body;
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_set_traversal(
    henka_character_controller* controller,float step_height,float ground_snap,bool tangent_slopes)
{
    henka_physics_body_state b;
    if (!controller || !controller->world || !isfinite(step_height) || !isfinite(ground_snap) ||
        step_height<0 || ground_snap<0 ||
        henka_physics_body_get_state(controller->world,controller->body,&b)!=HENKA_SUCCESS ||
        b.collider.shape!=HENKA_PHYSICS_SHAPE_CAPSULE || b.type!=HENKA_PHYSICS_BODY_DYNAMIC)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const double radius=(double)b.collider.data.capsule.radius*
        fmax(fabs(b.transform.scale.x),fabs(b.transform.scale.z));
    const double half=(double)b.collider.data.capsule.half_height*fabs(b.transform.scale.y);
    if (step_height>2*(radius+half) || ground_snap>2*(radius+half))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if ((step_height>0 || ground_snap>0 || tangent_slopes) &&
        !henka_physics_world_get_continuous_collision(controller->world))
        return HENKA_ERROR_INVALID_STATE;
    controller->step_height=step_height;controller->ground_snap=ground_snap;
    controller->tangent_slopes=tangent_slopes;
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_teleport(
    henka_character_controller* controller,
    henka_transform transform,
    bool clear_velocity)
{
    henka_result result;

    if (controller == NULL || controller->world == NULL ||
        henka_physics_body_get_state(
            controller->world,
            controller->body,
            &(henka_physics_body_state){0}) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_physics_body_set_transform(
        controller->world,
        controller->body,
        transform,
        clear_velocity);
    if (result == HENKA_SUCCESS)
    {
        controller->prepared_support = HENKA_INVALID_PHYSICS_BODY_ID;
        controller->planar_carry = (henka_vec3){0};
        controller->support_sample_valid = false;
        controller->grounded = false;
        controller->ground_normal = (henka_vec3){0.0f, 0.0f, 0.0f};
        controller->ground_body = HENKA_INVALID_PHYSICS_BODY_ID;
    }
    return result;
}

henka_result henka_character_controller_destroy(
    henka_character_controller* controller)
{
    henka_result result;

    if (controller == NULL || controller->world == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_physics_body_destroy(controller->world, controller->body);
    if (result == HENKA_ERROR_INVALID_ARGUMENT)
    {
        controller->world = NULL;
        henka_free(controller);
        return HENKA_SUCCESS;
    }
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    controller->world = NULL;
    henka_free(controller);
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_set_planar_velocity(
    henka_character_controller* controller,
    henka_vec3 desired_velocity)
{
    henka_physics_body_state body_state;

    if (controller == NULL || !henka_character_controller_vec3_finite(desired_velocity) ||
        fabsf(desired_velocity.y) > 0.0001f ||
        controller->world == NULL ||
        henka_physics_body_get_state(
            controller->world,
            controller->body,
            &body_state) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    controller->desired_velocity = (henka_vec3){
        desired_velocity.x,
        0.0f,
        desired_velocity.z};
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_queue_jump(
    henka_character_controller* controller)
{
    henka_physics_body_state body_state;

    if (controller == NULL || controller->world == NULL ||
        henka_physics_body_get_state(
            controller->world,
            controller->body,
            &body_state) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    controller->jump_queued = true;
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_prepare_step(
    henka_character_controller* controller)
{
    henka_physics_body_state body_state;
    henka_vec3 velocity;
    double planar_length;
    double planar_scale;
    double vertical_velocity;
    float fixed_timestep;
    henka_vec3 target_planar_velocity;
    henka_vec3 planar_velocity;
    henka_vec3 traversal_drive;
    henka_vec3 support_velocity = {0.0f, 0.0f, 0.0f};
    bool apply_jump;
    bool inherit_support_motion = false;
    henka_vec3 origin = {0}, chord = {0};
    henka_result result;

    if (controller == NULL || controller->world == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_physics_body_get_state(
            controller->world,
            controller->body,
            &body_state) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Scene hierarchy edits are an explicit input to the controller before
     * the next simulation step. Physics remains authoritative after the
     * step, while this bridge prevents a valid parent move from being
     * overwritten by the controller's stale body transform. */
    if (body_state.linked_scene != NULL &&
        body_state.linked_entity != HENKA_INVALID_ENTITY &&
        henka_scene_is_entity_valid(
            body_state.linked_scene,
            body_state.linked_entity) &&
        !henka_scene_is_entity_helper(
            body_state.linked_scene,
            body_state.linked_entity))
    {
        if (henka_physics_body_sync_from_scene(
                controller->world,
                controller->body,
                false) != HENKA_SUCCESS ||
            henka_physics_body_get_state(
                controller->world,
                controller->body,
                &body_state) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    if (controller->grounded &&
        controller->ground_body != HENKA_INVALID_PHYSICS_BODY_ID)
    {
        henka_physics_body_state support_state;

        if (henka_physics_body_get_state(
                controller->world,
                controller->ground_body,
                &support_state) == HENKA_SUCCESS &&
            support_state.id != controller->body &&
            support_state.type == HENKA_PHYSICS_BODY_KINEMATIC)
        {
            if (!henka_character_controller_vec3_finite(
                    support_state.linear_velocity))
            {
                return HENKA_ERROR_NUMERIC_RANGE;
            }
            support_velocity = support_state.linear_velocity;
            origin = support_state.transform.position;
            /* Yaw-only upright kinematic platforms have an invariant
             * vertical contact normal. While grounded, inherit the finite
             * horizontal chord of the support's rotation, not a tangent
             * approximation that accumulates radial drift. A jump inherits
             * instantaneous tangential velocity at departure instead.
             * The angular CCD solver certifies the flat interior region. */
            if (henka_physics_world_get_angular_collision(controller->world) &&
                support_state.collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX &&
                support_state.angular_velocity.x==0 && support_state.angular_velocity.z==0 &&
                support_state.angular_velocity.y!=0 && controller->ground_normal.y>=0.99999f)
            {
                const henka_vec3 up=henka_quat_rotate_vec3(support_state.transform.rotation,
                    (henka_vec3){0,1,0});
                if (up.x==0 && up.z==0 && fabsf(up.y)>0.99999f)
                {
                    const double x=(double)body_state.transform.position.x+body_state.collider.offset.x-
                        support_state.transform.position.x-support_state.collider.offset.x;
                    const double z=(double)body_state.transform.position.z+body_state.collider.offset.z-
                        support_state.transform.position.z-support_state.collider.offset.z;
                    const double omega=support_state.angular_velocity.y;
                    const double dt=henka_physics_world_get_fixed_timestep(controller->world);
                    if (!(dt>0) || !isfinite(dt)) return HENKA_ERROR_NUMERIC_RANGE;
                    const double angle=omega*dt;
                    /* Stable evaluation of cos(angle)-1 for small angles. */
                    const double half_sine=sin(0.5*angle);
                    const double c_minus_one=-2*half_sine*half_sine, sine=sin(angle);
                    const double vx=controller->jump_queued?omega*z:
                        (c_minus_one*x+sine*z)/dt;
                    const double vz=controller->jump_queued?-omega*x:
                        (-sine*x+c_minus_one*z)/dt;
                    const double sx=(double)support_velocity.x+vx,sz=(double)support_velocity.z+vz;
                    if (!henka_character_controller_double_fits_float(sx) ||
                        !henka_character_controller_double_fits_float(sz)) return HENKA_ERROR_NUMERIC_RANGE;
                    if (!henka_character_controller_double_fits_float(vx*dt) ||
                        !henka_character_controller_double_fits_float(vz*dt)) return HENKA_ERROR_NUMERIC_RANGE;
                    chord=(henka_vec3){(float)(vx*dt),0,(float)(vz*dt)};
                    support_velocity.x=(float)sx;
                    support_velocity.z=(float)sz;
                }
            }
            inherit_support_motion = true;
        }
    }

    planar_length = hypot(
        (double)controller->desired_velocity.x,
        (double)controller->desired_velocity.z);
    if (!isfinite(planar_length))
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    planar_scale = planar_length > (double)controller->max_speed ?
        (double)controller->max_speed / planar_length : 1.0;
    vertical_velocity = body_state.linear_velocity.y;
    if (inherit_support_motion)
    {
        /* The body carries the support's inherited world-space vertical
         * motion, plus any support-relative motion such as climbing a slope.
         * Remove only the inherited component before applying grounded and
         * jump rules, then add the current support velocity exactly once. */
        /* The last solved body velocity includes the old support speed.
         * If a caller supplied a new world velocity after sync, respect it
         * in the current support frame instead. */
        const bool unchanged = controller->support_sample_valid &&
            body_state.linear_velocity.y == controller->synchronized_body.y;
        vertical_velocity -= unchanged ? (double)controller->synchronized_support_y
                                       : (double)support_velocity.y;
    }
    if (controller->grounded && vertical_velocity < 0.0)
    {
        vertical_velocity = 0.0;
    }
    apply_jump = controller->jump_queued && controller->grounded;
    if (apply_jump)
    {
        vertical_velocity = (double)controller->jump_speed;
    }
    if (inherit_support_motion)
    {
        vertical_velocity += (double)support_velocity.y;
    }
    if (!henka_character_controller_double_fits_float(vertical_velocity) ||
        !henka_character_controller_double_fits_float(
            (double)controller->desired_velocity.x * planar_scale) ||
        !henka_character_controller_double_fits_float(
            (double)controller->desired_velocity.z * planar_scale))
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    target_planar_velocity = (henka_vec3){
        (float)((double)controller->desired_velocity.x * planar_scale),
        0.0f,
        (float)((double)controller->desired_velocity.z * planar_scale)};
    if (inherit_support_motion)
    {
        double support_x =
            (double)target_planar_velocity.x + (double)support_velocity.x;
        double support_z =
            (double)target_planar_velocity.z + (double)support_velocity.z;

        if (!henka_character_controller_double_fits_float(support_x) ||
            !henka_character_controller_double_fits_float(support_z))
        {
            return HENKA_ERROR_NUMERIC_RANGE;
        }
        target_planar_velocity.x = (float)support_x;
        target_planar_velocity.z = (float)support_z;
    }
    if (!controller->grounded && controller->air_control < 1.0f)
    {
        const double current_x = (double)body_state.linear_velocity.x;
        const double current_z = (double)body_state.linear_velocity.z;
        const double control = (double)controller->air_control;
        const double next_x = current_x +
            ((double)target_planar_velocity.x - current_x) * control;
        const double next_z = current_z +
            ((double)target_planar_velocity.z - current_z) * control;

        if (!henka_character_controller_double_fits_float(next_x) ||
            !henka_character_controller_double_fits_float(next_z))
        {
            return HENKA_ERROR_NUMERIC_RANGE;
        }
        target_planar_velocity.x = (float)next_x;
        target_planar_velocity.z = (float)next_z;
    }
    /* Preserve solved relative motion across platform starts, reversals and
     * turns. An explicit external velocity edit is already in world space. */
    henka_vec3 response_start = {body_state.linear_velocity.x, 0, body_state.linear_velocity.z};
    if (inherit_support_motion && controller->support_sample_valid &&
        (controller->acceleration > 0 || controller->deceleration > 0))
    {
        const henka_vec3 old = controller->synchronized_transport;
        const double x = response_start.x == controller->synchronized_body.x ?
            ((double)response_start.x - old.x) + support_velocity.x : response_start.x;
        const double z = response_start.z == controller->synchronized_body.z ?
            ((double)response_start.z - old.z) + support_velocity.z : response_start.z;
        if (!henka_character_controller_double_fits_float(x) ||
            !henka_character_controller_double_fits_float(z)) return HENKA_ERROR_NUMERIC_RANGE;
        response_start = (henka_vec3){(float)x, 0, (float)z};
    }
    traversal_drive=target_planar_velocity;
    if (controller->step_height>0 && (controller->acceleration>0 || controller->deceleration>0))
    {
        result=henka_character_controller_approach_planar_velocity(
            response_start,
            target_planar_velocity,
            target_planar_velocity.x!=support_velocity.x || target_planar_velocity.z!=support_velocity.z ?controller->acceleration:controller->deceleration,
            henka_physics_world_get_fixed_timestep(controller->world),&traversal_drive);
        if (result!=HENKA_SUCCESS) return result;
    }
    result = henka_character_controller_project_planar_velocity(
        controller,
        target_planar_velocity,
        &target_planar_velocity);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    velocity = target_planar_velocity;
    if (controller->acceleration > 0.0f || controller->deceleration > 0.0f)
    {
        fixed_timestep = henka_physics_world_get_fixed_timestep(controller->world);
        if (!isfinite(fixed_timestep) || fixed_timestep <= 0.0f)
        {
            return HENKA_ERROR_NUMERIC_RANGE;
        }
        result = henka_character_controller_approach_planar_velocity(
            response_start,
            target_planar_velocity,
            target_planar_velocity.x != support_velocity.x || target_planar_velocity.z != support_velocity.z ?
                controller->acceleration : controller->deceleration,
            fixed_timestep,
            &planar_velocity);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        velocity.x = planar_velocity.x;
        velocity.z = planar_velocity.z;
    }
    velocity.y = (float)vertical_velocity;
    const bool traversal=controller->step_height>0 || controller->ground_snap>0 || controller->tangent_slopes;
    if (traversal && !henka_physics_world_get_continuous_collision(controller->world))
        return HENKA_ERROR_INVALID_STATE;
    if (controller->tangent_slopes && controller->grounded && !apply_jump && controller->ground_normal.y>0.0001f)
    {
        const henka_vec3 n=controller->ground_normal;
        const double x=(double)velocity.x-support_velocity.x,z=(double)velocity.z-support_velocity.z;
        const double y=-(x*n.x+z*n.z)/n.y;
        const double planar=hypot(x,z),length=hypot(planar,y);
        const double factor=length>0?planar/length:0;
        const double vx=x*factor+support_velocity.x,vy=y*factor+support_velocity.y,vz=z*factor+support_velocity.z;
        if (!henka_character_controller_double_fits_float(vx) ||
            !henka_character_controller_double_fits_float(vy) ||
            !henka_character_controller_double_fits_float(vz)) return HENKA_ERROR_NUMERIC_RANGE;
        velocity=(henka_vec3){(float)vx,(float)vy,(float)vz};
    }
    const henka_physics_traversal_request request={
        traversal && !apply_jump && (controller->step_height>0 || controller->ground_snap>0),
        controller->step_height,controller->ground_snap,controller->slope_limit_cosine,traversal_drive,
        apply_jump ? 0 : support_velocity.x, apply_jump ? 0 : support_velocity.z};
    result=henka_physics_prepare_character_motion(controller->world,controller->body,velocity,request);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    controller->prepared_support = inherit_support_motion && !apply_jump ?
        controller->ground_body : HENKA_INVALID_PHYSICS_BODY_ID;
    controller->prepared_transport = support_velocity;
    controller->prepared_origin = origin;
    controller->prepared_chord = chord;
    if (apply_jump)
    {
        controller->jump_queued = false;
    }
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_sync_after_step(
    henka_character_controller* controller)
{
    henka_physics_body_state body_state;
    bool grounded;
    henka_vec3 ground_normal;
    henka_physics_body_id ground_body;

    if (controller == NULL || controller->world == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_physics_body_get_state(
            controller->world,
            controller->body,
            &body_state) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_character_controller_find_ground_contact(
            controller, &grounded, &ground_normal, &ground_body))
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    henka_physics_body_state support = {0};
    const bool supported = grounded &&
        ground_body != HENKA_INVALID_PHYSICS_BODY_ID &&
        henka_physics_body_get_state(controller->world, ground_body, &support) == HENKA_SUCCESS &&
        support.type == HENKA_PHYSICS_BODY_KINEMATIC;
    henka_vec3 carry = {0};
    const bool persistent = supported && ground_body == controller->prepared_support;
    if (persistent)
    {
        const double x = (double)support.transform.position.x - controller->prepared_origin.x +
            controller->prepared_chord.x;
        const double z = (double)support.transform.position.z - controller->prepared_origin.z +
            controller->prepared_chord.z;
        if (!henka_character_controller_double_fits_float(x) ||
            !henka_character_controller_double_fits_float(z)) return HENKA_ERROR_NUMERIC_RANGE;
        carry = (henka_vec3){(float)x, 0, (float)z};
    }
    controller->prepared_support = HENKA_INVALID_PHYSICS_BODY_ID;
    controller->planar_carry = carry;
    controller->support_sample_valid = supported;
    if (supported)
    {
        controller->synchronized_body = body_state.linear_velocity;
        controller->synchronized_transport = persistent ? controller->prepared_transport : support.linear_velocity;
        controller->synchronized_support_y = support.linear_velocity.y;
    }
    controller->grounded = grounded;
    controller->ground_normal = ground_normal;
    controller->ground_body = ground_body;
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_get_planar_carry(
    const henka_character_controller* controller, henka_vec3* out_displacement)
{
    if (!controller || !out_displacement) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_displacement = controller->planar_carry;
    return HENKA_SUCCESS;
}

henka_result henka_character_controller_get_state(
    const henka_character_controller* controller,
    henka_character_controller_state* out_state)
{
    henka_physics_body_state body_state;

    if (out_state == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_state = (henka_character_controller_state){0};
    out_state->body = HENKA_INVALID_PHYSICS_BODY_ID;
    if (controller == NULL || controller->world == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (henka_physics_body_get_state(
            controller->world,
            controller->body,
            &body_state) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_state = (henka_character_controller_state){
        body_state.id,
        body_state.transform,
        body_state.linear_velocity,
        controller->grounded,
        controller->jump_queued,
        controller->ground_normal};
    return HENKA_SUCCESS;
}
