#include <henka/physics.h>

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <henka/memory.h>

#include "checked.h"
#include "physics_internal.h"
#include "../scene/scene_internal.h"

typedef struct henka_physics_body_record
{
    bool active;
    henka_physics_body_state state;
    henka_vec3 force;
    henka_vec3 torque;
    int32_t* owned_heightfield_heights_millimeters;
    size_t owned_heightfield_sample_count;
    henka_vec3* owned_triangle_mesh_vertices;
    uint32_t* owned_triangle_mesh_indices;
    size_t owned_triangle_mesh_vertex_count;
    size_t owned_triangle_mesh_index_count;
    bool scene_link_registered;
    henka_physics_traversal_request traversal;
} henka_physics_body_record;

typedef struct henka_physics_pair
{
    henka_physics_contact contact;
} henka_physics_pair;

struct physics_global_contact;
struct physics_traversal_tick;
struct physics_contact_group;
/* Previous committed final-contact impulses. The candidate borrows the
 * immutable source for one substep and owns a distinct replacement. */
#define PHYSICS_WARM_MAX_POINTS 8U
typedef struct physics_warm_point
{
    henka_vec3 anchor_a,anchor_b;
    henka_vec3 impulse;
} physics_warm_point;
typedef struct physics_warm_pair
{
    henka_physics_body_id a,b;
    henka_vec3 normal;
    size_t count;
    physics_warm_point points[PHYSICS_WARM_MAX_POINTS];
} physics_warm_pair;

struct henka_physics_world
{
    henka_physics_body_record* bodies;
    size_t body_capacity;
    size_t body_count;
    henka_physics_body_id next_body_id;
    henka_vec3 gravity;
    float fixed_timestep;
    float accumulator;
    bool continuous_collision;
    bool angular_collision;
    henka_physics_joint_id next_joint_id;
    size_t joint_count;
    henka_physics_joint_state joints[HENKA_PHYSICS_MAX_JOINTS];
    henka_physics_contact* contacts;
    size_t contact_count;
    size_t contact_capacity;
    henka_physics_pair* current_pairs;
    size_t current_pair_count;
    size_t current_pair_capacity;
    henka_physics_pair* previous_pairs;
    size_t previous_pair_count;
    size_t previous_pair_capacity;
    henka_physics_event* events;
    size_t event_count;
    size_t event_capacity;
    struct physics_global_contact* global_contact_scratch;
    size_t global_contact_scratch_capacity;
    /* Reusable workspace owned by the live world. Candidate copies never own it. */
    struct physics_traversal_tick* ccd_traversal_scratch;
    size_t ccd_traversal_scratch_capacity;
    physics_warm_pair* warm_cache;
    size_t warm_count;
    const physics_warm_pair* warm_source;
    size_t warm_source_count;
    henka_physics_contact_solver_stats solver_stats;
    henka_physics_contact* ccd_impact_scratch;
    size_t ccd_impact_scratch_capacity;
    struct physics_contact_group* contact_group_scratch;
    size_t contact_group_scratch_capacity;
    bool* warm_match_scratch;
    size_t warm_match_scratch_capacity;
    /* Optional derived index; exclusively owned by the live world. */
    void* broadphase_scratch;
    size_t broadphase_scratch_capacity;
};

static void physics_warm_clear(henka_physics_world* world)
{
    henka_free(world->warm_cache);
    world->warm_cache=NULL;
    world->warm_count=0;
}

static void physics_warm_invalidate_body(henka_physics_world* world,henka_physics_body_id body)
{
    size_t write=0;
    for (size_t i=0;i<world->warm_count;++i)
    {
        const physics_warm_pair* pair=&world->warm_cache[i];
        if (pair->a==body || pair->b==body) continue;
        if (write!=i) world->warm_cache[write]=*pair;
        ++write;
    }
    world->warm_count=write;
    if (!write) physics_warm_clear(world);
}

static void henka_physics_release_body_owned_data(
    henka_physics_body_record* body)
{
    if (body == NULL)
    {
        return;
    }
    henka_free(body->owned_heightfield_heights_millimeters);
    henka_free(body->owned_triangle_mesh_vertices);
    henka_free(body->owned_triangle_mesh_indices);
    body->owned_heightfield_heights_millimeters = NULL;
    body->owned_heightfield_sample_count = 0U;
    body->owned_triangle_mesh_vertices = NULL;
    body->owned_triangle_mesh_indices = NULL;
    body->owned_triangle_mesh_vertex_count = 0U;
    body->owned_triangle_mesh_index_count = 0U;
}

static bool henka_physics_double_fits_float(double value);

static bool henka_physics_is_finite_vec3(henka_vec3 value)
{
    return isfinite(value.x) && isfinite(value.y) && isfinite(value.z);
}

static bool henka_physics_try_float(double value, float* out_value)
{
    if (out_value == NULL || !henka_physics_double_fits_float(value))
    {
        return false;
    }
    *out_value = (float)value;
    return true;
}

static bool henka_physics_try_vec3(
    double x,
    double y,
    double z,
    henka_vec3* out_value)
{
    if (out_value == NULL ||
        !henka_physics_double_fits_float(x) ||
        !henka_physics_double_fits_float(y) ||
        !henka_physics_double_fits_float(z))
    {
        return false;
    }
    *out_value = (henka_vec3){(float)x, (float)y, (float)z};
    return true;
}

static bool henka_physics_try_scale_vec3(
    henka_vec3 value,
    double scale,
    henka_vec3* out_value)
{
    return isfinite(scale) && henka_physics_try_vec3(
        (double)value.x * scale,
        (double)value.y * scale,
        (double)value.z * scale,
        out_value);
}

static bool henka_physics_try_add_scaled_vec3(
    henka_vec3 value,
    henka_vec3 addend,
    double scale,
    henka_vec3* out_value)
{
    return isfinite(scale) && henka_physics_try_vec3(
        (double)value.x + (double)addend.x * scale,
        (double)value.y + (double)addend.y * scale,
        (double)value.z + (double)addend.z * scale,
        out_value);
}

static bool henka_physics_quaternion_valid(henka_quat value)
{
    double maximum;
    double x;
    double y;
    double z;
    double w;
    double norm;

    if (!isfinite(value.x) || !isfinite(value.y) ||
        !isfinite(value.z) || !isfinite(value.w))
    {
        return false;
    }
    maximum = fmax(fabs((double)value.x), fmax(
        fabs((double)value.y), fmax(
            fabs((double)value.z), fabs((double)value.w))));
    if (maximum <= 0.000001)
    {
        return false;
    }
    x = (double)value.x / maximum;
    y = (double)value.y / maximum;
    z = (double)value.z / maximum;
    w = (double)value.w / maximum;
    norm = sqrt(x * x + y * y + z * z + w * w) * maximum;
    return isfinite(norm) && norm > 0.000001;
}

static bool henka_physics_quaternion_normalized(henka_quat value)
{
    double norm;

    if (!henka_physics_quaternion_valid(value))
    {
        return false;
    }
    norm = hypot(
        hypot((double)value.x, (double)value.y),
        hypot((double)value.z, (double)value.w));
    return isfinite(norm) && fabs(norm - 1.0) <= 0.001;
}

static bool henka_physics_try_add_vec3(henka_vec3 left, henka_vec3 right, henka_vec3* out_value)
{
    henka_vec3 result;

    if (out_value == NULL)
    {
        return false;
    }

    result = henka_vec3_add(left, right);
    if (!henka_physics_is_finite_vec3(result))
    {
        return false;
    }

    *out_value = result;
    return true;
}

static float henka_physics_abs(float value)
{
    return value < 0.0f ? -value : value;
}

static henka_vec3 henka_physics_abs_vec3(henka_vec3 value)
{
    return (henka_vec3){henka_physics_abs(value.x), henka_physics_abs(value.y), henka_physics_abs(value.z)};
}

static henka_vec3 henka_physics_collider_center(const henka_physics_body_state* body)
{
    return henka_vec3_add(body->transform.position, body->collider.offset);
}

static henka_vec3 henka_physics_plane_world_normal(const henka_physics_body_state* body)
{
    henka_vec3 local_normal;

    local_normal = henka_vec3_normalize(body->collider.data.plane.normal);
    return henka_vec3_normalize(henka_quat_rotate_vec3(body->transform.rotation, local_normal));
}

static float henka_physics_plane_world_offset(
    const henka_physics_body_state* body,
    henka_vec3 normalized_world_normal)
{
    return body->collider.data.plane.offset +
        henka_vec3_dot(normalized_world_normal, henka_physics_collider_center(body));
}

static henka_vec3 henka_physics_box_extents(const henka_physics_body_state* body)
{
    henka_vec3 scale = henka_physics_abs_vec3(body->transform.scale);
    return (henka_vec3){
        body->collider.data.box.half_extents.x * scale.x,
        body->collider.data.box.half_extents.y * scale.y,
        body->collider.data.box.half_extents.z * scale.z};
}

static float henka_physics_sphere_radius(const henka_physics_body_state* body)
{
    henka_vec3 scale = henka_physics_abs_vec3(body->transform.scale);
    float maximum = scale.x > scale.y ? scale.x : scale.y;
    maximum = maximum > scale.z ? maximum : scale.z;
    return body->collider.data.sphere.radius * maximum;
}

static bool henka_physics_capsule_transform_is_upright(henka_transform transform)
{
    henka_vec3 axis = henka_vec3_normalize(henka_quat_rotate_vec3(
        transform.rotation, (henka_vec3){0.0f, 1.0f, 0.0f}));

    return henka_vec3_length(axis) > 0.0001f &&
        henka_physics_abs(axis.x) <= 0.0001f &&
        henka_physics_abs(axis.z) <= 0.0001f &&
        henka_physics_abs(henka_physics_abs(axis.y) - 1.0f) <= 0.0001f;
}

static bool henka_physics_transform_is_unrotated(henka_transform transform)
{
    return henka_physics_abs(transform.rotation.x) <= 0.0001f &&
        henka_physics_abs(transform.rotation.y) <= 0.0001f &&
        henka_physics_abs(transform.rotation.z) <= 0.0001f &&
        henka_physics_abs(henka_physics_abs(transform.rotation.w) - 1.0f) <= 0.0001f;
}

static float henka_physics_capsule_radius(const henka_physics_body_state* body)
{
    henka_vec3 scale = henka_physics_abs_vec3(body->transform.scale);
    float maximum = scale.x > scale.z ? scale.x : scale.z;
    return body->collider.data.capsule.radius * maximum;
}

static float henka_physics_capsule_half_height(const henka_physics_body_state* body)
{
    return body->collider.data.capsule.half_height *
        henka_physics_abs(body->transform.scale.y);
}

static bool henka_physics_heightfield_dimensions_valid(
    const henka_physics_collider_desc* collider,
    size_t* out_sample_count)
{
    size_t sample_count;

    if (collider == NULL || out_sample_count == NULL ||
        collider->data.heightfield.samples_x < 2U ||
        collider->data.heightfield.samples_z < 2U ||
        collider->data.heightfield.samples_x > 4096U ||
        collider->data.heightfield.samples_z > 4096U ||
        collider->data.heightfield.heights_millimeters == NULL ||
        !isfinite(collider->data.heightfield.cell_spacing) ||
        collider->data.heightfield.cell_spacing <= 0.0f ||
        !henka_physics_is_finite_vec3(collider->data.heightfield.origin))
    {
        return false;
    }
    if (!henka_checked_size_multiply(
            (size_t)collider->data.heightfield.samples_x,
            (size_t)collider->data.heightfield.samples_z,
            &sample_count))
    {
        return false;
    }
    *out_sample_count = sample_count;
    return true;
}

static bool henka_physics_triangle_mesh_data_valid(
    const henka_physics_collider_desc* collider,
    size_t* out_vertex_bytes,
    size_t* out_index_bytes)
{
    size_t vertex_bytes;
    size_t index_bytes;
    uint32_t vertex_index;
    uint32_t index_index;

    if (collider == NULL || out_vertex_bytes == NULL || out_index_bytes == NULL ||
        collider->data.triangle_mesh.vertices == NULL ||
        collider->data.triangle_mesh.indices == NULL ||
        collider->data.triangle_mesh.vertex_count < 3U ||
        collider->data.triangle_mesh.vertex_count > HENKA_PHYSICS_MAX_TRIANGLE_MESH_VERTICES ||
        collider->data.triangle_mesh.index_count < 3U ||
        collider->data.triangle_mesh.index_count > HENKA_PHYSICS_MAX_TRIANGLE_MESH_INDICES ||
        collider->data.triangle_mesh.index_count % 3U != 0U ||
        !henka_checked_size_multiply(
            (size_t)collider->data.triangle_mesh.vertex_count,
            sizeof(*collider->data.triangle_mesh.vertices),
            &vertex_bytes) ||
        !henka_checked_size_multiply(
            (size_t)collider->data.triangle_mesh.index_count,
            sizeof(*collider->data.triangle_mesh.indices),
            &index_bytes))
    {
        return false;
    }

    for (vertex_index = 0U;
        vertex_index < collider->data.triangle_mesh.vertex_count;
        ++vertex_index)
    {
        if (!henka_physics_is_finite_vec3(
                collider->data.triangle_mesh.vertices[vertex_index]))
        {
            return false;
        }
    }
    for (index_index = 0U;
        index_index < collider->data.triangle_mesh.index_count;
        index_index += 3U)
    {
        if (collider->data.triangle_mesh.indices[index_index] >=
                collider->data.triangle_mesh.vertex_count ||
            collider->data.triangle_mesh.indices[index_index + 1U] >=
                collider->data.triangle_mesh.vertex_count ||
            collider->data.triangle_mesh.indices[index_index + 2U] >=
                collider->data.triangle_mesh.vertex_count)
        {
            return false;
        }
        {
            const henka_vec3 a = collider->data.triangle_mesh.vertices[
                collider->data.triangle_mesh.indices[index_index]];
            const henka_vec3 b = collider->data.triangle_mesh.vertices[
                collider->data.triangle_mesh.indices[index_index + 1U]];
            const henka_vec3 c = collider->data.triangle_mesh.vertices[
                collider->data.triangle_mesh.indices[index_index + 2U]];
            const double abx = (double)b.x - (double)a.x;
            const double aby = (double)b.y - (double)a.y;
            const double abz = (double)b.z - (double)a.z;
            const double acx = (double)c.x - (double)a.x;
            const double acy = (double)c.y - (double)a.y;
            const double acz = (double)c.z - (double)a.z;
            const double nx = aby * acz - abz * acy;
            const double ny = abz * acx - abx * acz;
            const double nz = abx * acy - aby * acx;
            const double area = hypot(hypot(nx, ny), nz);

            if (!isfinite(area) || area <= 0.00000001)
            {
                return false;
            }
        }
    }

    *out_vertex_bytes = vertex_bytes;
    *out_index_bytes = index_bytes;
    return true;
}

static bool henka_physics_triangle_mesh_world_vertex(
    henka_transform transform,
    henka_vec3 collider_offset,
    henka_vec3 local_vertex,
    double* out_x,
    double* out_y,
    double* out_z)
{
    const double qx = (double)transform.rotation.x;
    const double qy = (double)transform.rotation.y;
    const double qz = (double)transform.rotation.z;
    const double qw = (double)transform.rotation.w;
    const double vx = (double)local_vertex.x * (double)transform.scale.x;
    const double vy = (double)local_vertex.y * (double)transform.scale.y;
    const double vz = (double)local_vertex.z * (double)transform.scale.z;
    const double tx = 2.0 * (qy * vz - qz * vy);
    const double ty = 2.0 * (qz * vx - qx * vz);
    const double tz = 2.0 * (qx * vy - qy * vx);
    const double rx = vx + qw * tx + qy * tz - qz * ty;
    const double ry = vy + qw * ty + qz * tx - qx * tz;
    const double rz = vz + qw * tz + qx * ty - qy * tx;

    if (out_x == NULL || out_y == NULL || out_z == NULL ||
        !isfinite(rx) || !isfinite(ry) || !isfinite(rz))
    {
        return false;
    }
    *out_x = (double)transform.position.x + (double)collider_offset.x + rx;
    *out_y = (double)transform.position.y + (double)collider_offset.y + ry;
    *out_z = (double)transform.position.z + (double)collider_offset.z + rz;
    return henka_physics_double_fits_float(*out_x) &&
        henka_physics_double_fits_float(*out_y) &&
        henka_physics_double_fits_float(*out_z);
}

/* Certify whole-mesh separation from a query AABB using the exact
 * transformed vertex authority. A triangle is inside its vertex bounds.
 * Early stop when all six candidate separating sides are disproven; an
 * uncertain or unrepresentable bound must fall through to the exact
 * narrowphase. This is vertex broadphase work, not a triangle visit. */
static bool physics_mesh_bounds_clear(const henka_physics_body_state* mesh,
    const double lower[3],const double upper[3])
{
    unsigned sides=0x3fU;
    if (mesh->collider.shape!=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH) return false;
    for (size_t k=0;k<3U;++k)
        if (!isfinite(lower[k]) || !isfinite(upper[k]) || lower[k]>upper[k]) return false;
    for (uint32_t i=0;i<mesh->collider.data.triangle_mesh.vertex_count;++i)
    {
        double p[3];
        if (!henka_physics_triangle_mesh_world_vertex(mesh->transform,mesh->collider.offset,
            mesh->collider.data.triangle_mesh.vertices[i],&p[0],&p[1],&p[2])) return false;
        for (size_t k=0;k<3U;++k)
        {
            if (p[k]>=lower[k]) sides&=~(1U<<(2U*k));
            if (p[k]<=upper[k]) sides&=~(2U<<(2U*k));
        }
        if (!sides) return false;
    }
    return sides!=0U;
}

static bool henka_physics_transform_supports_heightfield(henka_transform transform)
{
    return fabsf(transform.scale.x - 1.0f) <= 0.0001f &&
        fabsf(transform.scale.y - 1.0f) <= 0.0001f &&
        fabsf(transform.scale.z - 1.0f) <= 0.0001f &&
        fabsf(transform.rotation.x) <= 0.0001f &&
        fabsf(transform.rotation.y) <= 0.0001f &&
        fabsf(transform.rotation.z) <= 0.0001f &&
        fabsf(transform.rotation.w - 1.0f) <= 0.0001f;
}

static float henka_physics_inverse_mass(const henka_physics_body_state* body)
{
    if (body->type != HENKA_PHYSICS_BODY_DYNAMIC || body->mass <= 0.0f)
    {
        return 0.0f;
    }
    return 1.0f / body->mass;
}

static bool henka_physics_material_valid(henka_physics_material material)
{
    return isfinite(material.restitution) && isfinite(material.static_friction) &&
        isfinite(material.dynamic_friction) && isfinite(material.linear_damping) &&
        isfinite(material.angular_damping) && material.restitution >= 0.0f &&
        material.restitution <= 1.0f && material.static_friction >= 0.0f &&
        material.dynamic_friction >= 0.0f && material.linear_damping >= 0.0f &&
        material.angular_damping >= 0.0f;
}

static bool physics_compound_valid(const henka_physics_collider_desc* collider)
{
    const size_t count=collider->data.compound.count;
    if (!count || count>HENKA_PHYSICS_MAX_COMPOUND_PARTS ||
        collider->offset.x!=0 || collider->offset.y!=0 || collider->offset.z!=0) return false;
    double total=0,center[3]={0},extent=0;
    for (size_t i=0;i<count;++i)
    {
        const henka_physics_compound_part* p=&collider->data.compound.parts[i];
        if (!henka_physics_is_finite_vec3(p->position) || !henka_physics_quaternion_normalized(p->rotation))
            return false;
        double volume,radius;
        if (p->shape==HENKA_PHYSICS_SHAPE_SPHERE)
        {
            if (!isfinite(p->radius) || p->radius<=0) return false;
            const double r=p->radius;
            volume=4.1887902047863909846*r*r*r;radius=r;
        }
        else if (p->shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX)
        {
            if (!henka_physics_is_finite_vec3(p->half_extents) || p->half_extents.x<=0 ||
                p->half_extents.y<=0 || p->half_extents.z<=0) return false;
            volume=8.0*p->half_extents.x*p->half_extents.y*p->half_extents.z;
            radius=hypot(hypot(p->half_extents.x,p->half_extents.y),p->half_extents.z);
        }
        else return false;
        total+=volume;
        center[0]+=volume*p->position.x;center[1]+=volume*p->position.y;center[2]+=volume*p->position.z;
        extent=fmax(extent,hypot(hypot(p->position.x,p->position.y),p->position.z)+radius);
    }
    return isfinite(total) && total>0 && isfinite(extent) &&
        hypot(hypot(center[0]/total,center[1]/total),center[2]/total)<=extent*1e-6;
}

static bool henka_physics_collider_valid(henka_physics_collider_desc collider)
{
    if (!henka_physics_is_finite_vec3(collider.offset) || collider.layer == 0U)
    {
        return false;
    }
    switch (collider.shape)
    {
        case HENKA_PHYSICS_SHAPE_SPHERE:
            return isfinite(collider.data.sphere.radius) && collider.data.sphere.radius > 0.0f;
        case HENKA_PHYSICS_SHAPE_CAPSULE:
            return isfinite(collider.data.capsule.radius) &&
                collider.data.capsule.radius > 0.0f &&
                isfinite(collider.data.capsule.half_height) &&
                collider.data.capsule.half_height >= 0.0f;
        case HENKA_PHYSICS_SHAPE_ORIENTED_BOX:
        case HENKA_PHYSICS_SHAPE_BOX:
            return henka_physics_is_finite_vec3(collider.data.box.half_extents) &&
                collider.data.box.half_extents.x > 0.0f && collider.data.box.half_extents.y > 0.0f &&
                collider.data.box.half_extents.z > 0.0f;
        case HENKA_PHYSICS_SHAPE_COMPOUND:
            return physics_compound_valid(&collider);
        case HENKA_PHYSICS_SHAPE_PLANE:
            return henka_physics_is_finite_vec3(collider.data.plane.normal) &&
                henka_vec3_length(collider.data.plane.normal) > 0.0001f && isfinite(collider.data.plane.offset);
        case HENKA_PHYSICS_SHAPE_HEIGHTFIELD:
            return henka_physics_heightfield_dimensions_valid(&collider, &(size_t){0});
        case HENKA_PHYSICS_SHAPE_TRIANGLE_MESH:
            return henka_physics_triangle_mesh_data_valid(
                &collider,
                &(size_t){0U},
                &(size_t){0U});
        default:
            return false;
    }
}

static const float g_henka_physics_minimum_scale_magnitude = 0.01f;

static bool henka_scale_component_is_valid(float value)
{
    return isfinite(value) && henka_physics_abs(value) >= g_henka_physics_minimum_scale_magnitude;
}

static bool henka_physics_transform_valid(henka_transform transform)
{
    return henka_physics_is_finite_vec3(transform.position) &&
        henka_scale_component_is_valid(transform.scale.x) &&
        henka_scale_component_is_valid(transform.scale.y) &&
        henka_scale_component_is_valid(transform.scale.z) &&
        henka_physics_quaternion_valid(transform.rotation);
}

static bool henka_physics_double_fits_float(double value)
{
    return isfinite(value) && value >= -(double)FLT_MAX && value <= (double)FLT_MAX;
}

static bool henka_physics_geometry_valid(
    henka_transform transform,
    henka_physics_collider_desc collider)
{
    double center_x;
    double center_y;
    double center_z;
    double extent_x;
    double extent_y;
    double extent_z;

    center_x = (double)transform.position.x + (double)collider.offset.x;
    center_y = (double)transform.position.y + (double)collider.offset.y;
    center_z = (double)transform.position.z + (double)collider.offset.z;
    if (!henka_physics_double_fits_float(center_x) ||
        !henka_physics_double_fits_float(center_y) ||
        !henka_physics_double_fits_float(center_z))
    {
        return false;
    }

    switch (collider.shape)
    {
        case HENKA_PHYSICS_SHAPE_SPHERE:
        {
            double maximum_scale;

            maximum_scale = fmax(
                fabs((double)transform.scale.x),
                fmax(
                    fabs((double)transform.scale.y),
                    fabs((double)transform.scale.z)));
            extent_x = (double)collider.data.sphere.radius * maximum_scale;
            extent_y = extent_x;
            extent_z = extent_x;
            break;
        }

        case HENKA_PHYSICS_SHAPE_CAPSULE:
        {
            henka_vec3 scale;
            double maximum_horizontal_scale;
            double radius;
            double half_height;

            if (!henka_physics_capsule_transform_is_upright(transform))
            {
                return false;
            }
            scale = henka_physics_abs_vec3(transform.scale);
            maximum_horizontal_scale = scale.x > scale.z ? scale.x : scale.z;
            radius = (double)collider.data.capsule.radius * maximum_horizontal_scale;
            half_height = (double)collider.data.capsule.half_height * (double)scale.y;
            extent_x = radius;
            extent_z = radius;
            extent_y = radius + half_height;
            break;
        }

        case HENKA_PHYSICS_SHAPE_BOX:
            if (!henka_physics_transform_is_unrotated(transform))
            {
                return false;
            }
            extent_x = (double)collider.data.box.half_extents.x *
                fabs((double)transform.scale.x);
            extent_y = (double)collider.data.box.half_extents.y *
                fabs((double)transform.scale.y);
            extent_z = (double)collider.data.box.half_extents.z *
                fabs((double)transform.scale.z);
            break;

        case HENKA_PHYSICS_SHAPE_COMPOUND:
        {
            const double scale=transform.scale.x;
            if (!(scale>0) || transform.scale.y!=scale || transform.scale.z!=scale ||
                !physics_compound_valid(&collider)) return false;
            double bound=0;
            for (size_t i=0;i<collider.data.compound.count;++i)
            {
                const henka_physics_compound_part* p=&collider.data.compound.parts[i];
                const double r=p->shape==HENKA_PHYSICS_SHAPE_SPHERE?p->radius:
                    hypot(hypot(p->half_extents.x,p->half_extents.y),p->half_extents.z);
                bound=fmax(bound,(hypot(hypot(p->position.x,p->position.y),p->position.z)+r)*scale);
                const double min_dimension=p->shape==HENKA_PHYSICS_SHAPE_SPHERE?p->radius:
                    fmin(p->half_extents.x,fmin(p->half_extents.y,p->half_extents.z));
                if (min_dimension*scale<FLT_MIN) return false;
            }
            extent_x=extent_y=extent_z=bound;
            break;
        }
        case HENKA_PHYSICS_SHAPE_ORIENTED_BOX:
        {
            const double x=(double)collider.data.box.half_extents.x*fabs(transform.scale.x);
            const double y=(double)collider.data.box.half_extents.y*fabs(transform.scale.y);
            const double z=(double)collider.data.box.half_extents.z*fabs(transform.scale.z);
            const double radius=hypot(hypot(x,y),z);
            if (x<FLT_MIN || y<FLT_MIN || z<FLT_MIN) return false;
            extent_x=extent_y=extent_z=radius;
            break;
        }
        case HENKA_PHYSICS_SHAPE_PLANE:
        {
            double world_offset;
            henka_vec3 local_normal;
            henka_vec3 world_normal;

            local_normal = henka_vec3_normalize(collider.data.plane.normal);
            world_normal = henka_vec3_normalize(
                henka_quat_rotate_vec3(transform.rotation, local_normal));
            if (henka_vec3_length(local_normal) <= 0.0001f ||
                henka_vec3_length(world_normal) <= 0.0001f)
            {
                return false;
            }

            world_offset = (double)collider.data.plane.offset +
                (double)world_normal.x * center_x +
                (double)world_normal.y * center_y +
                (double)world_normal.z * center_z;
            return henka_physics_double_fits_float(world_offset);
        }

        case HENKA_PHYSICS_SHAPE_HEIGHTFIELD:
        {
            size_t sample_count;
            double width;
            double depth;

            if (!henka_physics_heightfield_dimensions_valid(&collider, &sample_count) ||
                !henka_physics_transform_supports_heightfield(transform))
            {
                return false;
            }
            (void)sample_count;
            width = (double)(collider.data.heightfield.samples_x - 1U) *
                (double)collider.data.heightfield.cell_spacing;
            depth = (double)(collider.data.heightfield.samples_z - 1U) *
                (double)collider.data.heightfield.cell_spacing;
            return henka_physics_double_fits_float(width) && width > 0.0 &&
                henka_physics_double_fits_float(depth) && depth > 0.0 &&
                henka_physics_double_fits_float(
                    center_x + (double)collider.data.heightfield.origin.x + width) &&
                henka_physics_double_fits_float(
                    center_z + (double)collider.data.heightfield.origin.z + depth) &&
                henka_physics_double_fits_float(
                    center_y + (double)collider.data.heightfield.origin.y);
        }

        case HENKA_PHYSICS_SHAPE_TRIANGLE_MESH:
        {
            uint32_t vertex_index;

            if (!henka_physics_triangle_mesh_data_valid(
                    &collider,
                    &(size_t){0U},
                    &(size_t){0U}))
            {
                return false;
            }
            for (vertex_index = 0U;
                vertex_index < collider.data.triangle_mesh.vertex_count;
                ++vertex_index)
            {
                double world_x;
                double world_y;
                double world_z;

                if (!henka_physics_triangle_mesh_world_vertex(
                        transform,
                        collider.offset,
                        collider.data.triangle_mesh.vertices[vertex_index],
                        &world_x,
                        &world_y,
                        &world_z))
                {
                    return false;
                }
            }
            return true;
        }

        default:
            return false;
    }

    return extent_x >= (double)FLT_MIN &&
        extent_y >= (double)FLT_MIN &&
        extent_z >= (double)FLT_MIN &&
        henka_physics_double_fits_float(extent_x) &&
        henka_physics_double_fits_float(extent_y) &&
        henka_physics_double_fits_float(extent_z) &&
        henka_physics_double_fits_float(center_x - extent_x) &&
        henka_physics_double_fits_float(center_x + extent_x) &&
        henka_physics_double_fits_float(center_y - extent_y) &&
        henka_physics_double_fits_float(center_y + extent_y) &&
        henka_physics_double_fits_float(center_z - extent_z) &&
        henka_physics_double_fits_float(center_z + extent_z);
}

static henka_result henka_physics_copy_triangle_mesh(
    const henka_physics_collider_desc* collider,
    henka_vec3** out_vertices,
    uint32_t** out_indices,
    size_t* out_vertex_count,
    size_t* out_index_count)
{
    size_t vertex_bytes;
    size_t index_bytes;
    henka_vec3* vertices;
    uint32_t* indices;

    if (out_vertices == NULL || out_indices == NULL ||
        out_vertex_count == NULL || out_index_count == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_vertices = NULL;
    *out_indices = NULL;
    *out_vertex_count = 0U;
    *out_index_count = 0U;
    if (!henka_physics_triangle_mesh_data_valid(
            collider,
            &vertex_bytes,
            &index_bytes))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    vertices = henka_malloc(vertex_bytes);
    if (vertices == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    indices = henka_malloc(index_bytes);
    if (indices == NULL)
    {
        henka_free(vertices);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    memcpy(vertices, collider->data.triangle_mesh.vertices, vertex_bytes);
    memcpy(indices, collider->data.triangle_mesh.indices, index_bytes);
    *out_vertices = vertices;
    *out_indices = indices;
    *out_vertex_count = collider->data.triangle_mesh.vertex_count;
    *out_index_count = collider->data.triangle_mesh.index_count;
    return HENKA_SUCCESS;
}

static bool henka_physics_body_candidate_valid(
    const henka_physics_body_record* body)
{
    return body != NULL && body->active &&
        body->state.type >= HENKA_PHYSICS_BODY_STATIC &&
        body->state.type <= HENKA_PHYSICS_BODY_KINEMATIC &&
        henka_physics_transform_valid(body->state.transform) &&
        henka_physics_transform_valid(body->state.initial_transform) &&
        henka_physics_quaternion_normalized(
            body->state.transform.rotation) &&
        henka_physics_quaternion_normalized(
            body->state.initial_transform.rotation) &&
        henka_physics_is_finite_vec3(body->state.linear_velocity) &&
        henka_physics_is_finite_vec3(body->state.angular_velocity) &&
        henka_physics_is_finite_vec3(body->force) &&
        henka_physics_is_finite_vec3(body->torque) &&
        henka_physics_material_valid(body->state.material) &&
        henka_physics_collider_valid(body->state.collider) &&
        (body->state.type != HENKA_PHYSICS_BODY_DYNAMIC ||
            (isfinite(body->state.mass) && body->state.mass > 0.0f &&
                isfinite(1.0f / body->state.mass))) &&
        henka_physics_geometry_valid(
            body->state.transform,
            body->state.collider) &&
        (body->state.collider.shape != HENKA_PHYSICS_SHAPE_HEIGHTFIELD ||
            (body->owned_heightfield_heights_millimeters != NULL &&
                body->owned_heightfield_sample_count > 0U &&
                body->state.collider.data.heightfield.heights_millimeters ==
                    body->owned_heightfield_heights_millimeters)) &&
        (body->state.collider.shape != HENKA_PHYSICS_SHAPE_TRIANGLE_MESH ||
            (body->owned_triangle_mesh_vertices != NULL &&
                body->owned_triangle_mesh_indices != NULL &&
                body->owned_triangle_mesh_vertex_count > 0U &&
                body->owned_triangle_mesh_index_count > 0U &&
                body->state.collider.data.triangle_mesh.vertices ==
                    body->owned_triangle_mesh_vertices &&
                body->state.collider.data.triangle_mesh.indices ==
                    body->owned_triangle_mesh_indices &&
                body->state.collider.data.triangle_mesh.vertex_count ==
                    body->owned_triangle_mesh_vertex_count &&
                body->state.collider.data.triangle_mesh.index_count ==
                    body->owned_triangle_mesh_index_count));
}

static henka_physics_body_record* henka_physics_find_body(henka_physics_world* world, henka_physics_body_id id)
{
    size_t index;
    if (world == NULL || id == HENKA_INVALID_PHYSICS_BODY_ID)
    {
        return NULL;
    }
    for (index = 0U; index < world->body_capacity; ++index)
    {
        if (world->bodies[index].active && world->bodies[index].state.id == id)
        {
            return &world->bodies[index];
        }
    }
    return NULL;
}

static const henka_physics_body_record* henka_physics_find_body_const(const henka_physics_world* world, henka_physics_body_id id)
{
    return henka_physics_find_body((henka_physics_world*)world, id);
}

static bool henka_physics_reserve(void** values, size_t element_size, size_t* capacity, size_t required)
{
    size_t allocation_size;
    size_t next_capacity;
    void* resized;

    if (values == NULL || capacity == NULL || element_size == 0U ||
        !henka_checked_array_capacity(*capacity, required, 8U, element_size, SIZE_MAX, &next_capacity) ||
        !henka_checked_size_multiply(element_size, next_capacity, &allocation_size))
    {
        return false;
    }

    if (next_capacity == *capacity)
    {
        return true;
    }

    resized = henka_realloc(*values, allocation_size);
    if (resized == NULL)
    {
        return false;
    }

    *values = resized;
    *capacity = next_capacity;
    return true;
}

static bool henka_physics_push_contact(henka_physics_world* world, henka_physics_contact contact)
{
    size_t required;

    if (world == NULL || !henka_checked_size_add(world->contact_count, 1U, &required) ||
        !henka_physics_reserve((void**)&world->contacts, sizeof(*world->contacts), &world->contact_capacity, required))
    {
        return false;
    }

    world->contacts[world->contact_count] = contact;
    ++world->contact_count;
    return true;
}

static bool henka_physics_push_pair(henka_physics_world* world, henka_physics_contact contact)
{
    size_t required;

    if (world == NULL || !henka_checked_size_add(world->current_pair_count, 1U, &required) ||
        !henka_physics_reserve((void**)&world->current_pairs, sizeof(*world->current_pairs), &world->current_pair_capacity, required))
    {
        return false;
    }

    world->current_pairs[world->current_pair_count].contact = contact;
    ++world->current_pair_count;
    return true;
}

static bool henka_physics_push_event(henka_physics_world* world, henka_physics_event_type type, henka_physics_contact contact)
{
    size_t required;

    if (world == NULL || !henka_checked_size_add(world->event_count, 1U, &required) ||
        !henka_physics_reserve((void**)&world->events, sizeof(*world->events), &world->event_capacity, required))
    {
        return false;
    }

    world->events[world->event_count] = (henka_physics_event){type, contact};
    ++world->event_count;
    return true;
}

static bool henka_physics_pair_matches(henka_physics_contact first, henka_physics_contact second)
{
    return first.body_a == second.body_a && first.body_b == second.body_b && first.is_trigger == second.is_trigger;
}

static bool henka_physics_contact_involves_body(
    henka_physics_contact contact,
    henka_physics_body_id body)
{
    return contact.body_a == body || contact.body_b == body;
}

static bool henka_physics_contact_involves_pair(
    henka_physics_contact contact,
    henka_physics_body_id first,
    henka_physics_body_id second)
{
    return (contact.body_a == first && contact.body_b == second) ||
        (contact.body_a == second && contact.body_b == first);
}

static bool henka_physics_scene_link_is_live(
    const henka_physics_body_record* body)
{
    return body != NULL && body->scene_link_registered &&
        body->state.linked_scene != NULL &&
        body->state.linked_entity != HENKA_INVALID_ENTITY &&
        !henka_scene_is_destroyed(body->state.linked_scene) &&
        henka_scene_is_entity_valid(
            body->state.linked_scene,
            body->state.linked_entity) &&
        !henka_scene_is_entity_helper(
            body->state.linked_scene,
            body->state.linked_entity);
}

static henka_result henka_physics_sync_scene_transform(
    henka_scene* scene,
    henka_entity entity,
    henka_transform transform)
{
    henka_scene_entity_transform_update update;

    if (scene == NULL || entity == HENKA_INVALID_ENTITY ||
        henka_scene_is_destroyed(scene) ||
        !henka_scene_is_entity_valid(scene, entity) ||
        henka_scene_is_entity_helper(scene, entity))
    {
        return HENKA_SUCCESS;
    }

    update.scene = scene;
    update.entity = entity;
    update.transform = transform;
    return henka_scene_apply_entity_transform_updates(&update, 1U);
}

static henka_result henka_physics_collect_scene_transform_updates(
    const henka_physics_world* world,
    bool use_initial_transform,
    henka_scene_entity_transform_update** out_updates,
    size_t* out_update_count)
{
    size_t index;
    size_t update_count = 0U;
    size_t allocation_size;
    size_t write_index = 0U;

    if (world == NULL || out_updates == NULL || out_update_count == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_updates = NULL;
    *out_update_count = 0U;

    for (index = 0U; index < world->body_capacity; ++index)
    {
        if (henka_physics_scene_link_is_live(&world->bodies[index]))
        {
            if (update_count == SIZE_MAX)
            {
                return HENKA_ERROR_OUT_OF_MEMORY;
            }
            ++update_count;
        }
    }
    if (update_count == 0U)
    {
        return HENKA_SUCCESS;
    }
    if (!henka_checked_size_multiply(
            update_count,
            sizeof(**out_updates),
            &allocation_size))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    *out_updates = henka_malloc(allocation_size);
    if (*out_updates == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (index = 0U; index < world->body_capacity; ++index)
    {
        const henka_physics_body_record* body = &world->bodies[index];
        if (!henka_physics_scene_link_is_live(body))
        {
            continue;
        }
        (*out_updates)[write_index].scene = body->state.linked_scene;
        (*out_updates)[write_index].entity = body->state.linked_entity;
        (*out_updates)[write_index].transform = use_initial_transform
            ? body->state.initial_transform
            : body->state.transform;
        ++write_index;
    }
    *out_update_count = update_count;
    return HENKA_SUCCESS;
}

static henka_result henka_physics_sync_scene_transforms(
    const henka_physics_world* world,
    bool use_initial_transform)
{
    henka_scene_entity_transform_update* updates = NULL;
    size_t update_count = 0U;
    henka_result result;

    result = henka_physics_collect_scene_transform_updates(
        world,
        use_initial_transform,
        &updates,
        &update_count);
    if (result == HENKA_SUCCESS)
    {
        result = henka_scene_apply_entity_transform_updates(
            updates,
            update_count);
    }
    henka_free(updates);
    return result;
}

typedef enum henka_physics_contact_status
{
    HENKA_PHYSICS_CONTACT_NONE = 0,
    HENKA_PHYSICS_CONTACT_FOUND,
    HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE
} henka_physics_contact_status;

static bool henka_physics_contact_valid(const henka_physics_contact* contact)
{
    double normal_length;

    if (contact == NULL || !henka_physics_is_finite_vec3(contact->normal) ||
        !henka_physics_is_finite_vec3(contact->point) ||
        !isfinite(contact->penetration) || contact->penetration < 0.0f)
    {
        return false;
    }
    normal_length = hypot(
        hypot((double)contact->normal.x, (double)contact->normal.y),
        (double)contact->normal.z);
    return isfinite(normal_length) && fabs(normal_length - 1.0) <= 0.001;
}

static henka_physics_contact_status henka_physics_sphere_sphere(
    const henka_physics_body_state* a,
    const henka_physics_body_state* b,
    henka_physics_contact* contact)
{
    henka_vec3 a_center = henka_physics_collider_center(a);
    henka_vec3 b_center = henka_physics_collider_center(b);
    double dx = (double)b_center.x - (double)a_center.x;
    double dy = (double)b_center.y - (double)a_center.y;
    double dz = (double)b_center.z - (double)a_center.z;
    double radius_a = (double)henka_physics_sphere_radius(a);
    double radius_sum = radius_a + (double)henka_physics_sphere_radius(b);
    double distance = hypot(hypot(dx, dy), dz);
    if (distance >= radius_sum)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    if (distance > 0.0001)
    {
        if (!henka_physics_try_vec3(dx / distance, dy / distance, dz / distance, &contact->normal))
        {
            return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
        }
    }
    else
    {
        contact->normal = (henka_vec3){1.0f, 0.0f, 0.0f};
    }
    if (!henka_physics_try_float(radius_sum - distance, &contact->penetration) ||
        !henka_physics_try_vec3(
            (double)a_center.x + (double)contact->normal.x * radius_a,
            (double)a_center.y + (double)contact->normal.y * radius_a,
            (double)a_center.z + (double)contact->normal.z * radius_a,
            &contact->point))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static henka_physics_contact_status henka_physics_box_box(
    const henka_physics_body_state* a,
    const henka_physics_body_state* b,
    henka_physics_contact* contact)
{
    henka_vec3 a_center = henka_physics_collider_center(a);
    henka_vec3 b_center = henka_physics_collider_center(b);
    henka_vec3 a_extents = henka_physics_box_extents(a);
    henka_vec3 b_extents = henka_physics_box_extents(b);
    double dx = (double)b_center.x - (double)a_center.x;
    double dy = (double)b_center.y - (double)a_center.y;
    double dz = (double)b_center.z - (double)a_center.z;
    double x = (double)a_extents.x + (double)b_extents.x - fabs(dx);
    double y = (double)a_extents.y + (double)b_extents.y - fabs(dy);
    double z = (double)a_extents.z + (double)b_extents.z - fabs(dz);
    double penetration;
    henka_vec3 normal;
    if (x <= 0.0 || y <= 0.0 || z <= 0.0)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    penetration = x;
    normal = (henka_vec3){dx < 0.0 ? -1.0f : 1.0f, 0.0f, 0.0f};
    if (y < penetration)
    {
        penetration = y;
        normal = (henka_vec3){0.0f, dy < 0.0 ? -1.0f : 1.0f, 0.0f};
    }
    if (z < penetration)
    {
        penetration = z;
        normal = (henka_vec3){0.0f, 0.0f, dz < 0.0 ? -1.0f : 1.0f};
    }
    contact->normal = normal;
    if (!henka_physics_try_float(penetration, &contact->penetration) ||
        !henka_physics_try_vec3(
            (double)a_center.x + (double)normal.x * penetration * 0.5,
            (double)a_center.y + (double)normal.y * penetration * 0.5,
            (double)a_center.z + (double)normal.z * penetration * 0.5,
            &contact->point))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static henka_physics_contact_status henka_physics_sphere_box(
    const henka_physics_body_state* sphere,
    const henka_physics_body_state* box,
    henka_physics_contact* contact)
{
    henka_vec3 sphere_center = henka_physics_collider_center(sphere);
    henka_vec3 box_center = henka_physics_collider_center(box);
    henka_vec3 extents = henka_physics_box_extents(box);
    double rx = (double)sphere_center.x - (double)box_center.x;
    double ry = (double)sphere_center.y - (double)box_center.y;
    double rz = (double)sphere_center.z - (double)box_center.z;
    double cx = fmax(-(double)extents.x, fmin(rx, (double)extents.x));
    double cy = fmax(-(double)extents.y, fmin(ry, (double)extents.y));
    double cz = fmax(-(double)extents.z, fmin(rz, (double)extents.z));
    double wx = (double)box_center.x + cx;
    double wy = (double)box_center.y + cy;
    double wz = (double)box_center.z + cz;
    double dx = (double)sphere_center.x - wx;
    double dy = (double)sphere_center.y - wy;
    double dz = (double)sphere_center.z - wz;
    double radius = (double)henka_physics_sphere_radius(sphere);
    double distance = hypot(hypot(dx, dy), dz);
    double penetration;
    if (distance >= radius)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    if (distance > 0.0001)
    {
        if (!henka_physics_try_vec3(-dx / distance, -dy / distance, -dz / distance, &contact->normal))
        {
            return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
        }
        penetration = radius - distance;
    }
    else
    {
        double px = (double)extents.x - fabs(rx);
        double py = (double)extents.y - fabs(ry);
        double pz = (double)extents.z - fabs(rz);
        penetration = radius + px;
        contact->normal = (henka_vec3){rx < 0.0 ? 1.0f : -1.0f, 0.0f, 0.0f};
        if (py < px && py <= pz)
        {
            penetration = radius + py;
            contact->normal = (henka_vec3){0.0f, ry < 0.0 ? 1.0f : -1.0f, 0.0f};
        }
        else if (pz < px)
        {
            penetration = radius + pz;
            contact->normal = (henka_vec3){0.0f, 0.0f, rz < 0.0 ? 1.0f : -1.0f};
        }
    }
    if (!henka_physics_try_float(penetration, &contact->penetration) ||
        !henka_physics_try_vec3(wx, wy, wz, &contact->point))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static float henka_physics_capsule_like_radius(
    const henka_physics_body_state* body)
{
    return body->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE ?
        henka_physics_capsule_radius(body) : henka_physics_sphere_radius(body);
}

static float henka_physics_capsule_like_half_height(
    const henka_physics_body_state* body)
{
    return body->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE ?
        henka_physics_capsule_half_height(body) : 0.0f;
}

static henka_physics_contact_status henka_physics_capsule_capsule(
    const henka_physics_body_state* a,
    const henka_physics_body_state* b,
    henka_physics_contact* contact)
{
    henka_vec3 a_center = henka_physics_collider_center(a);
    henka_vec3 b_center = henka_physics_collider_center(b);
    double a_radius = (double)henka_physics_capsule_like_radius(a);
    double b_radius = (double)henka_physics_capsule_like_radius(b);
    double a_half_height = (double)henka_physics_capsule_like_half_height(a);
    double b_half_height = (double)henka_physics_capsule_like_half_height(b);
    double a_bottom = (double)a_center.y - a_half_height;
    double a_top = (double)a_center.y + a_half_height;
    double b_bottom = (double)b_center.y - b_half_height;
    double b_top = (double)b_center.y + b_half_height;
    double a_y;
    double b_y;
    double dx;
    double dy;
    double dz;
    double distance;
    double radius_sum = a_radius + b_radius;

    if (a_top < b_bottom)
    {
        a_y = a_top;
        b_y = b_bottom;
    }
    else if (b_top < a_bottom)
    {
        a_y = a_bottom;
        b_y = b_top;
    }
    else
    {
        double overlap_bottom = a_bottom > b_bottom ? a_bottom : b_bottom;
        double overlap_top = a_top < b_top ? a_top : b_top;
        a_y = (overlap_bottom + overlap_top) * 0.5;
        b_y = a_y;
    }
    dx = (double)b_center.x - (double)a_center.x;
    dy = b_y - a_y;
    dz = (double)b_center.z - (double)a_center.z;
    distance = hypot(hypot(dx, dy), dz);
    if (distance >= radius_sum)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    if (distance > 0.0001)
    {
        if (!henka_physics_try_vec3(
                dx / distance, dy / distance, dz / distance,
                &contact->normal))
        {
            return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
        }
    }
    else
    {
        contact->normal = (henka_vec3){1.0f, 0.0f, 0.0f};
    }
    if (!henka_physics_try_float(radius_sum - distance, &contact->penetration) ||
        !henka_physics_try_vec3(
            (double)a_center.x + (double)contact->normal.x * a_radius,
            a_y + (double)contact->normal.y * a_radius,
            (double)a_center.z + (double)contact->normal.z * a_radius,
            &contact->point))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static henka_physics_contact_status henka_physics_capsule_box(
    const henka_physics_body_state* capsule,
    const henka_physics_body_state* box,
    henka_physics_contact* contact)
{
    henka_vec3 capsule_center = henka_physics_collider_center(capsule);
    henka_vec3 box_center = henka_physics_collider_center(box);
    henka_vec3 extents = henka_physics_box_extents(box);
    double radius = (double)henka_physics_capsule_radius(capsule);
    double half_height = (double)henka_physics_capsule_half_height(capsule);
    double capsule_bottom = (double)capsule_center.y - half_height;
    double capsule_top = (double)capsule_center.y + half_height;
    double box_min_x = (double)box_center.x - (double)extents.x;
    double box_max_x = (double)box_center.x + (double)extents.x;
    double box_min_y = (double)box_center.y - (double)extents.y;
    double box_max_y = (double)box_center.y + (double)extents.y;
    double box_min_z = (double)box_center.z - (double)extents.z;
    double box_max_z = (double)box_center.z + (double)extents.z;
    double capsule_point_y;
    double box_point_y;
    double capsule_point_x = (double)capsule_center.x;
    double box_point_x = fmax(box_min_x, fmin((double)capsule_center.x, box_max_x));
    double capsule_point_z = (double)capsule_center.z;
    double box_point_z = fmax(box_min_z, fmin((double)capsule_center.z, box_max_z));
    double dx;
    double dy;
    double dz;
    double distance;
    double penetration;

    if (capsule_top < box_min_y)
    {
        capsule_point_y = capsule_top;
        box_point_y = box_min_y;
    }
    else if (capsule_bottom > box_max_y)
    {
        capsule_point_y = capsule_bottom;
        box_point_y = box_max_y;
    }
    else
    {
        capsule_point_y = fmax(
            capsule_bottom,
            fmin((double)box_center.y, capsule_top));
        box_point_y = capsule_point_y;
    }
    dx = capsule_point_x - box_point_x;
    dy = capsule_point_y - box_point_y;
    dz = capsule_point_z - box_point_z;
    distance = hypot(hypot(dx, dy), dz);
    if (distance >= radius)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    if (distance > 0.0001)
    {
        if (!henka_physics_try_vec3(
                -dx / distance, -dy / distance, -dz / distance,
                &contact->normal))
        {
            return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
        }
        penetration = radius - distance;
    }
    else
    {
        double distance_x = (double)extents.x - fabs((double)capsule_center.x - (double)box_center.x);
        double distance_y = (double)extents.y - fabs(capsule_point_y - (double)box_center.y);
        double distance_z = (double)extents.z - fabs((double)capsule_center.z - (double)box_center.z);

        penetration = radius + distance_x;
        contact->normal = (henka_vec3){
            capsule_center.x < box_center.x ? 1.0f : -1.0f, 0.0f, 0.0f};
        if (distance_y < distance_x && distance_y <= distance_z)
        {
            penetration = radius + distance_y;
            contact->normal = (henka_vec3){
                0.0f, capsule_point_y < box_center.y ? 1.0f : -1.0f, 0.0f};
        }
        else if (distance_z < distance_x)
        {
            penetration = radius + distance_z;
            contact->normal = (henka_vec3){
                0.0f, 0.0f, capsule_center.z < box_center.z ? 1.0f : -1.0f};
        }
    }
    if (!henka_physics_try_float(penetration, &contact->penetration) ||
        !henka_physics_try_vec3(
            box_point_x, box_point_y, box_point_z, &contact->point))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static henka_physics_contact_status henka_physics_shape_plane(
    const henka_physics_body_state* shape,
    const henka_physics_body_state* plane,
    henka_physics_contact* contact)
{
    henka_vec3 normal = henka_physics_plane_world_normal(plane);
    henka_vec3 center = henka_physics_collider_center(shape);
    double plane_center_x = (double)plane->transform.position.x + (double)plane->collider.offset.x;
    double plane_center_y = (double)plane->transform.position.y + (double)plane->collider.offset.y;
    double plane_center_z = (double)plane->transform.position.z + (double)plane->collider.offset.z;
    double offset = (double)plane->collider.data.plane.offset +
        (double)normal.x * plane_center_x +
        (double)normal.y * plane_center_y +
        (double)normal.z * plane_center_z;
    double radius;
    double distance;
    if (shape->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE)
    {
        radius = (double)henka_physics_sphere_radius(shape);
    }
    else if (shape->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE)
    {
        radius = (double)henka_physics_capsule_radius(shape) +
            (double)henka_physics_capsule_half_height(shape) * henka_physics_abs(normal.y);
    }
    else if (shape->collider.shape == HENKA_PHYSICS_SHAPE_BOX)
    {
        henka_vec3 extents = henka_physics_box_extents(shape);
        radius = fabs((double)normal.x) * (double)extents.x +
            fabs((double)normal.y) * (double)extents.y +
            fabs((double)normal.z) * (double)extents.z;
    }
    else
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    distance = (double)normal.x * (double)center.x +
        (double)normal.y * (double)center.y +
        (double)normal.z * (double)center.z - offset;
    if (distance >= radius)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    contact->normal = (henka_vec3){-normal.x, -normal.y, -normal.z};
    if (!henka_physics_try_float(radius - distance, &contact->penetration) ||
        !henka_physics_try_vec3(
            (double)center.x - (double)normal.x * distance,
            (double)center.y - (double)normal.y * distance,
            (double)center.z - (double)normal.z * distance,
            &contact->point))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static bool henka_physics_heightfield_sample(
    const henka_physics_body_state* body,
    float world_x,
    float world_z,
    float* out_height,
    henka_vec3* out_normal)
{
    const uint32_t samples_x = body->collider.data.heightfield.samples_x;
    const uint32_t samples_z = body->collider.data.heightfield.samples_z;
    const float spacing = body->collider.data.heightfield.cell_spacing;
    const henka_vec3 origin = henka_vec3_add(
        henka_physics_collider_center(body),
        body->collider.data.heightfield.origin);
    const int32_t* heights = body->collider.data.heightfield.heights_millimeters;
    const float width = (float)(samples_x - 1U) * spacing;
    const float depth = (float)(samples_z - 1U) * spacing;
    float local_x;
    float local_z;
    float grid_x;
    float grid_z;
    uint32_t x;
    uint32_t z;
    float tx;
    float tz;
    float h00;
    float h10;
    float h01;
    float h11;
    float left;
    float right;
    float down;
    float up;
    float normal_length;

    if (out_height == NULL || out_normal == NULL ||
        world_x < origin.x || world_x > origin.x + width ||
        world_z < origin.z || world_z > origin.z + depth)
    {
        return false;
    }
    local_x = (world_x - origin.x) / spacing;
    local_z = (world_z - origin.z) / spacing;
    grid_x = floorf(local_x);
    grid_z = floorf(local_z);
    x = (uint32_t)grid_x;
    z = (uint32_t)grid_z;
    if (x + 1U >= samples_x) x = samples_x - 2U;
    if (z + 1U >= samples_z) z = samples_z - 2U;
    tx = local_x - (float)x;
    tz = local_z - (float)z;
    h00 = (float)heights[z * samples_x + x] / 1000.0f + origin.y;
    h10 = (float)heights[z * samples_x + x + 1U] / 1000.0f + origin.y;
    h01 = (float)heights[(z + 1U) * samples_x + x] / 1000.0f + origin.y;
    h11 = (float)heights[(z + 1U) * samples_x + x + 1U] / 1000.0f + origin.y;
    *out_height = h00 + (h10 - h00) * tx + (h01 - h00) * tz +
        (h00 - h10 - h01 + h11) * tx * tz;

    left = (float)heights[z * samples_x + (x > 0U ? x - 1U : x)] / 1000.0f + origin.y;
    right = (float)heights[z * samples_x + (x + 1U < samples_x ? x + 1U : x)] / 1000.0f + origin.y;
    down = (float)heights[(z > 0U ? z - 1U : z) * samples_x + x] / 1000.0f + origin.y;
    up = (float)heights[(z + 1U < samples_z ? z + 1U : z) * samples_x + x] / 1000.0f + origin.y;
    *out_normal = henka_vec3_normalize((henka_vec3){left - right, 2.0f * spacing, down - up});
    normal_length = henka_vec3_length(*out_normal);
    return isfinite(*out_height) && isfinite(normal_length) && normal_length > 0.0001f;
}

static henka_physics_contact_status henka_physics_shape_heightfield(
    const henka_physics_body_state* shape,
    const henka_physics_body_state* heightfield,
    henka_physics_contact* contact)
{
    henka_vec3 center = henka_physics_collider_center(shape);
    henka_vec3 normal = {0.0f, 1.0f, 0.0f};
    float surface_height = -FLT_MAX;
    float gap;
    float support;
    float height;
    size_t sample_index;
    henka_vec3 sample_normal;

    if (shape->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE)
    {
        if (!henka_physics_heightfield_sample(
                heightfield, center.x, center.z, &surface_height, &normal))
        {
            return HENKA_PHYSICS_CONTACT_NONE;
        }
        support = henka_physics_sphere_radius(shape);
    }
    else if (shape->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE)
    {
        if (!henka_physics_heightfield_sample(
                heightfield, center.x, center.z, &surface_height, &normal))
        {
            return HENKA_PHYSICS_CONTACT_NONE;
        }
        support = henka_physics_capsule_radius(shape) +
            henka_physics_capsule_half_height(shape) * henka_physics_abs(normal.y);
    }
    else if (shape->collider.shape == HENKA_PHYSICS_SHAPE_BOX)
    {
        const henka_vec3 extents = henka_physics_box_extents(shape);
        const float offsets_x[2] = {-extents.x, extents.x};
        const float offsets_z[2] = {-extents.z, extents.z};
        bool found = false;
        for (sample_index = 0U; sample_index < 4U; ++sample_index)
        {
            const float sample_x = center.x + offsets_x[sample_index & 1U];
            const float sample_z = center.z + offsets_z[(sample_index >> 1U) & 1U];
            if (henka_physics_heightfield_sample(
                    heightfield, sample_x, sample_z, &height, &sample_normal) &&
                (!found || height > surface_height))
            {
                surface_height = height;
                normal = sample_normal;
                found = true;
            }
        }
        if (!found)
        {
            return HENKA_PHYSICS_CONTACT_NONE;
        }
        support = fabsf(normal.x) * extents.x + fabsf(normal.y) * extents.y +
            fabsf(normal.z) * extents.z;
    }
    else
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    gap = center.y - surface_height;
    if (!isfinite(gap) || gap >= support)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    contact->normal = henka_vec3_scale(normal, -1.0f);
    if (!henka_physics_try_float(support - gap, &contact->penetration) ||
        !henka_physics_try_vec3(
            (double)center.x - (double)normal.x * (double)gap,
            (double)center.y - (double)normal.y * (double)gap,
            (double)center.z - (double)normal.z * (double)gap,
            &contact->point))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static bool henka_physics_closest_point_triangle(
    double px,
    double py,
    double pz,
    double ax,
    double ay,
    double az,
    double bx,
    double by,
    double bz,
    double cx,
    double cy,
    double cz,
    double* out_x,
    double* out_y,
    double* out_z)
{
    const double abx = bx - ax;
    const double aby = by - ay;
    const double abz = bz - az;
    const double acx = cx - ax;
    const double acy = cy - ay;
    const double acz = cz - az;
    const double apx = px - ax;
    const double apy = py - ay;
    const double apz = pz - az;
    const double d1 = abx * apx + aby * apy + abz * apz;
    const double d2 = acx * apx + acy * apy + acz * apz;
    double d3;
    double d4;

    if (out_x == NULL || out_y == NULL || out_z == NULL ||
        !isfinite(d1) || !isfinite(d2))
    {
        return false;
    }
    if (d1 <= 0.0 && d2 <= 0.0)
    {
        *out_x = ax;
        *out_y = ay;
        *out_z = az;
        return true;
    }

    {
        const double bpx = px - bx;
        const double bpy = py - by;
        const double bpz = pz - bz;
        d3 = abx * bpx + aby * bpy + abz * bpz;
        d4 = acx * bpx + acy * bpy + acz * bpz;
        if (!isfinite(d3) || !isfinite(d4))
        {
            return false;
        }
        if (d3 >= 0.0 && d4 <= d3)
        {
            *out_x = bx;
            *out_y = by;
            *out_z = bz;
            return true;
        }

        {
            const double vc = d1 * d4 - d3 * d2;
            if (!isfinite(vc))
            {
                return false;
            }
            if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0)
            {
                const double denominator = d1 - d3;
                const double v = denominator != 0.0 ? d1 / denominator : 0.0;
                if (!isfinite(v))
                {
                    return false;
                }
                *out_x = ax + v * abx;
                *out_y = ay + v * aby;
                *out_z = az + v * abz;
                return isfinite(*out_x) && isfinite(*out_y) && isfinite(*out_z);
            }
        }
    }

    {
        const double cpx = px - cx;
        const double cpy = py - cy;
        const double cpz = pz - cz;
        const double d5 = abx * cpx + aby * cpy + abz * cpz;
        const double d6 = acx * cpx + acy * cpy + acz * cpz;
        if (!isfinite(d5) || !isfinite(d6))
        {
            return false;
        }
        if (d6 >= 0.0 && d5 <= d6)
        {
            *out_x = cx;
            *out_y = cy;
            *out_z = cz;
            return true;
        }

        {
            const double vb = d5 * d2 - d1 * d6;
            if (!isfinite(vb))
            {
                return false;
            }
            if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0)
            {
                const double denominator = d2 - d6;
                const double w = denominator != 0.0 ? d2 / denominator : 0.0;
                if (!isfinite(w))
                {
                    return false;
                }
                *out_x = ax + w * acx;
                *out_y = ay + w * acy;
                *out_z = az + w * acz;
                return isfinite(*out_x) && isfinite(*out_y) && isfinite(*out_z);
            }
        }

        {
            const double vc = d1 * d4 - d3 * d2;
            const double va = d3 * d6 - d5 * d4;
            const double vb = d5 * d2 - d1 * d6;
            if (!isfinite(va) || !isfinite(vb) || !isfinite(vc))
            {
                return false;
            }
            /* The remaining edge Voronoi region is BC. Without this
             * branch, the face barycentric projection can have a
             * negative A weight, producing a fictitious witness outside
             * finite triangle geometry (including physical holes). */
            if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0)
            {
                const double edge_denominator = (d4 - d3) + (d5 - d6);
                if (!isfinite(edge_denominator) || edge_denominator <= 0.0)
                {
                    return false;
                }
                const double w = (d4 - d3) / edge_denominator;
                *out_x = bx + w * (cx - bx);
                *out_y = by + w * (cy - by);
                *out_z = bz + w * (cz - bz);
                return isfinite(*out_x) && isfinite(*out_y) && isfinite(*out_z);
            }
            const double denominator = va + vb + vc;
            if (!isfinite(denominator) || fabs(denominator) <= 0.000000000001)
            {
                return false;
            }
            {
                const double v = vb / denominator;
                const double w = vc / denominator;
                const double u = 1.0 - v - w;
                *out_x = u * ax + v * bx + w * cx;
                *out_y = u * ay + v * by + w * cy;
                *out_z = u * az + v * bz + w * cz;
                return isfinite(*out_x) && isfinite(*out_y) && isfinite(*out_z);
            }
        }
    }
}

static bool henka_physics_triangle_mesh_world_triangle(
    const henka_physics_body_state* mesh,
    uint32_t index,
    double triangle[3][3])
{
    const uint32_t* indices = mesh->collider.data.triangle_mesh.indices;
    const henka_vec3* vertices = mesh->collider.data.triangle_mesh.vertices;
    double world_x;
    double world_y;
    double world_z;
    uint32_t vertex;

    for (vertex = 0U; vertex < 3U; ++vertex)
    {
        if (!henka_physics_triangle_mesh_world_vertex(
                mesh->transform,
                mesh->collider.offset,
                vertices[indices[index + vertex]],
                &world_x,
                &world_y,
                &world_z))
        {
            return false;
        }
        triangle[vertex][0] = world_x;
        triangle[vertex][1] = world_y;
        triangle[vertex][2] = world_z;
    }
    return true;
}

static bool henka_physics_triangle_overlap_axis(
    const double triangle[3][3],
    henka_vec3 center,
    henka_vec3 extents,
    double axis_x,
    double axis_y,
    double axis_z,
    double* out_overlap)
{
    const double length = hypot(hypot(axis_x, axis_y), axis_z);
    double minimum;
    double maximum;
    double radius;
    double projection;

    if (out_overlap == NULL || !isfinite(length)) return false;
    if (length <= 0.0000000001)
    {
        /* Degenerate separating axes impose no overlap constraint. */
        *out_overlap = DBL_MAX;
        return true;
    }
    axis_x /= length;
    axis_y /= length;
    axis_z /= length;
    projection = axis_x * (triangle[0][0] - (double)center.x) +
        axis_y * (triangle[0][1] - (double)center.y) +
        axis_z * (triangle[0][2] - (double)center.z);
    minimum = projection;
    maximum = projection;
    projection = axis_x * (triangle[1][0] - (double)center.x) +
        axis_y * (triangle[1][1] - (double)center.y) +
        axis_z * (triangle[1][2] - (double)center.z);
    minimum = fmin(minimum, projection);
    maximum = fmax(maximum, projection);
    projection = axis_x * (triangle[2][0] - (double)center.x) +
        axis_y * (triangle[2][1] - (double)center.y) +
        axis_z * (triangle[2][2] - (double)center.z);
    minimum = fmin(minimum, projection);
    maximum = fmax(maximum, projection);
    radius = fabs(axis_x) * (double)extents.x +
        fabs(axis_y) * (double)extents.y +
        fabs(axis_z) * (double)extents.z;
    if (!isfinite(minimum) || !isfinite(maximum) || !isfinite(radius) ||
        maximum < -radius || minimum > radius)
    {
        return false;
    }
    *out_overlap = fmin(maximum + radius, radius - minimum);
    return isfinite(*out_overlap) && *out_overlap >= 0.0;
}

static henka_physics_contact_status henka_physics_box_triangle(
    henka_vec3 center,
    henka_vec3 extents,
    const double triangle[3][3],
    henka_physics_contact* contact)
{
    const double edge0_x = triangle[1][0] - triangle[0][0];
    const double edge0_y = triangle[1][1] - triangle[0][1];
    const double edge0_z = triangle[1][2] - triangle[0][2];
    const double edge1_x = triangle[2][0] - triangle[1][0];
    const double edge1_y = triangle[2][1] - triangle[1][1];
    const double edge1_z = triangle[2][2] - triangle[1][2];
    const double edge2_x = triangle[0][0] - triangle[2][0];
    const double edge2_y = triangle[0][1] - triangle[2][1];
    const double edge2_z = triangle[0][2] - triangle[2][2];
    const double normal_x = edge0_y * edge1_z - edge0_z * edge1_y;
    const double normal_y = edge0_z * edge1_x - edge0_x * edge1_z;
    const double normal_z = edge0_x * edge1_y - edge0_y * edge1_x;
    const double normal_length = hypot(hypot(normal_x, normal_y), normal_z);
    double axes[13][3] = {
        {normal_x, normal_y, normal_z},
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
        {0.0, 0.0, 1.0}};
    const double edges[3][3] = {
        {edge0_x, edge0_y, edge0_z},
        {edge1_x, edge1_y, edge1_z},
        {edge2_x, edge2_y, edge2_z}};
    const double box_axes[3][3] = {
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
        {0.0, 0.0, 1.0}};
    double best_overlap = DBL_MAX;
    double best_axis_x = 0.0;
    double best_axis_y = 1.0;
    double best_axis_z = 0.0;
    double closest_x;
    double closest_y;
    double closest_z;
    size_t axis_index;
    size_t edge_index;
    size_t box_axis_index;

    if (contact == NULL || !isfinite(normal_length) || normal_length <= 0.0000000001)
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    axis_index = 4U;
    for (edge_index = 0U; edge_index < 3U; ++edge_index)
    {
        for (box_axis_index = 0U; box_axis_index < 3U; ++box_axis_index)
        {
            axes[axis_index][0] = edges[edge_index][1] * box_axes[box_axis_index][2] -
                edges[edge_index][2] * box_axes[box_axis_index][1];
            axes[axis_index][1] = edges[edge_index][2] * box_axes[box_axis_index][0] -
                edges[edge_index][0] * box_axes[box_axis_index][2];
            axes[axis_index][2] = edges[edge_index][0] * box_axes[box_axis_index][1] -
                edges[edge_index][1] * box_axes[box_axis_index][0];
            ++axis_index;
        }
    }
    for (axis_index = 0U; axis_index < 13U; ++axis_index)
    {
        double overlap;
        const double axis_length = hypot(
            hypot(axes[axis_index][0], axes[axis_index][1]),
            axes[axis_index][2]);

        if (!isfinite(axis_length))
        {
            return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
        }
        if (axis_length <= 0.0000000001)
        {
            continue;
        }
        if (!henka_physics_triangle_overlap_axis(
                triangle,
                center,
                extents,
                axes[axis_index][0],
                axes[axis_index][1],
                axes[axis_index][2],
                &overlap))
        {
            return HENKA_PHYSICS_CONTACT_NONE;
        }
        if (overlap < best_overlap)
        {
            best_overlap = overlap;
            best_axis_x = axes[axis_index][0] / axis_length;
            best_axis_y = axes[axis_index][1] / axis_length;
            best_axis_z = axes[axis_index][2] / axis_length;
        }
    }
    if (!isfinite(best_overlap) || best_overlap < 0.0 ||
        !henka_physics_closest_point_triangle(
            (double)center.x,
            (double)center.y,
            (double)center.z,
            triangle[0][0], triangle[0][1], triangle[0][2],
            triangle[1][0], triangle[1][1], triangle[1][2],
            triangle[2][0], triangle[2][1], triangle[2][2],
            &closest_x,
            &closest_y,
            &closest_z))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    if (best_axis_x * ((double)center.x - (triangle[0][0] + triangle[1][0] + triangle[2][0]) / 3.0) +
            best_axis_y * ((double)center.y - (triangle[0][1] + triangle[1][1] + triangle[2][1]) / 3.0) +
            best_axis_z * ((double)center.z - (triangle[0][2] + triangle[1][2] + triangle[2][2]) / 3.0) > 0.0)
    {
        best_axis_x = -best_axis_x;
        best_axis_y = -best_axis_y;
        best_axis_z = -best_axis_z;
    }
    contact->normal = (henka_vec3){
        (float)best_axis_x,
        (float)best_axis_y,
        (float)best_axis_z};
    if (!henka_physics_try_float(best_overlap, &contact->penetration) ||
        !henka_physics_try_vec3(closest_x, closest_y, closest_z, &contact->point))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static henka_physics_contact_status henka_physics_box_triangle_mesh(
    const henka_physics_body_state* box,
    const henka_physics_body_state* mesh,
    henka_physics_contact* contact)
{
    const henka_vec3 center = henka_physics_collider_center(box);
    const henka_vec3 extents = henka_physics_box_extents(box);
    henka_physics_contact best = {0};
    double best_penetration = -1.0;
    uint32_t index;

    if (box == NULL || mesh == NULL || contact == NULL ||
        box->collider.shape != HENKA_PHYSICS_SHAPE_BOX ||
        mesh->collider.shape != HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    for (index = 0U; index < mesh->collider.data.triangle_mesh.index_count; index += 3U)
    {
        double triangle[3][3];
        henka_physics_contact candidate = {0};
        henka_physics_contact_status status;

        if (!henka_physics_triangle_mesh_world_triangle(mesh, index, triangle))
        {
            return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
        }
        status = henka_physics_box_triangle(center, extents, (const double (*)[3])triangle, &candidate);
        if (status == HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE)
        {
            return status;
        }
        if (status == HENKA_PHYSICS_CONTACT_FOUND &&
            (best_penetration < 0.0 ||
                (double)candidate.penetration < best_penetration))
        {
            best = candidate;
            best_penetration = (double)candidate.penetration;
        }
    }
    if (best_penetration < 0.0)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    best.body_a = contact->body_a;
    best.body_b = contact->body_b;
    best.is_trigger = contact->is_trigger;
    *contact = best;
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static bool henka_physics_closest_segment_segment(
    const double a[3],
    const double b[3],
    const double c[3],
    const double d[3],
    double* out_a,
    double* out_b)
{
    const double ux = b[0] - a[0];
    const double uy = b[1] - a[1];
    const double uz = b[2] - a[2];
    const double vx = d[0] - c[0];
    const double vy = d[1] - c[1];
    const double vz = d[2] - c[2];
    const double wx = a[0] - c[0];
    const double wy = a[1] - c[1];
    const double wz = a[2] - c[2];
    const double aa = ux * ux + uy * uy + uz * uz;
    const double bb = ux * vx + uy * vy + uz * vz;
    const double cc = vx * vx + vy * vy + vz * vz;
    const double dd = ux * wx + uy * wy + uz * wz;
    const double ee = vx * wx + vy * wy + vz * wz;
    const double denominator = aa * cc - bb * bb;
    double s;
    double t;

    if (out_a == NULL || out_b == NULL || !isfinite(aa) || !isfinite(bb) ||
        !isfinite(cc) || !isfinite(dd) || !isfinite(ee) || aa <= 0.0000000001 ||
        cc <= 0.0000000001)
    {
        return false;
    }
    if (denominator > 0.0000000001)
    {
        s = (bb * ee - cc * dd) / denominator;
        s = fmax(0.0, fmin(1.0, s));
    }
    else
    {
        s = 0.0;
    }
    t = (bb * s + ee) / cc;
    if (t < 0.0)
    {
        t = 0.0;
        s = fmax(0.0, fmin(1.0, -dd / aa));
    }
    else if (t > 1.0)
    {
        t = 1.0;
        s = fmax(0.0, fmin(1.0, (bb - dd) / aa));
    }
    if (!isfinite(s) || !isfinite(t))
    {
        return false;
    }
    *out_a = s;
    *out_b = t;
    return true;
}

static bool henka_physics_closest_segment_triangle(
    const double segment_start[3],
    const double segment_end[3],
    const double triangle[3][3],
    double* out_segment_x,
    double* out_segment_y,
    double* out_segment_z,
    double* out_triangle_x,
    double* out_triangle_y,
    double* out_triangle_z,
    double* out_normal_x,
    double* out_normal_y,
    double* out_normal_z,
    double* out_distance)
{
    const double edge0_x = triangle[1][0] - triangle[0][0];
    const double edge0_y = triangle[1][1] - triangle[0][1];
    const double edge0_z = triangle[1][2] - triangle[0][2];
    const double edge1_x = triangle[2][0] - triangle[0][0];
    const double edge1_y = triangle[2][1] - triangle[0][1];
    const double edge1_z = triangle[2][2] - triangle[0][2];
    const double normal_x = edge0_y * edge1_z - edge0_z * edge1_y;
    const double normal_y = edge0_z * edge1_x - edge0_x * edge1_z;
    const double normal_z = edge0_x * edge1_y - edge0_y * edge1_x;
    const double normal_length = hypot(hypot(normal_x, normal_y), normal_z);
    const double segment_delta_x = segment_end[0] - segment_start[0];
    const double segment_delta_y = segment_end[1] - segment_start[1];
    const double segment_delta_z = segment_end[2] - segment_start[2];
    const double segment_length_squared =
        segment_delta_x * segment_delta_x +
        segment_delta_y * segment_delta_y +
        segment_delta_z * segment_delta_z;
    double best_distance = DBL_MAX;
    double best_segment[3] = {0.0, 0.0, 0.0};
    double best_triangle[3] = {0.0, 0.0, 0.0};
    bool found = false;
    size_t endpoint_index;
    size_t edge_index;

    if (out_segment_x == NULL || out_segment_y == NULL || out_segment_z == NULL ||
        out_triangle_x == NULL || out_triangle_y == NULL || out_triangle_z == NULL ||
        out_normal_x == NULL || out_normal_y == NULL || out_normal_z == NULL ||
        out_distance == NULL || !isfinite(normal_length) || normal_length <= 0.0000000001)
    {
        return false;
    }
    *out_normal_x = normal_x / normal_length;
    *out_normal_y = normal_y / normal_length;
    *out_normal_z = normal_z / normal_length;

    {
        const double start_distance =
            (segment_start[0] - triangle[0][0]) * *out_normal_x +
            (segment_start[1] - triangle[0][1]) * *out_normal_y +
            (segment_start[2] - triangle[0][2]) * *out_normal_z;
        const double end_distance =
            (segment_end[0] - triangle[0][0]) * *out_normal_x +
            (segment_end[1] - triangle[0][1]) * *out_normal_y +
            (segment_end[2] - triangle[0][2]) * *out_normal_z;
        const double denominator = start_distance - end_distance;

        if (isfinite(start_distance) && isfinite(end_distance) &&
            isfinite(denominator) && fabs(denominator) > 0.0000000001)
        {
            const double parameter = start_distance / denominator;
            double intersection[3];
            double closest_x;
            double closest_y;
            double closest_z;

            if (parameter >= 0.0 && parameter <= 1.0)
            {
                intersection[0] = segment_start[0] +
                    (segment_end[0] - segment_start[0]) * parameter;
                intersection[1] = segment_start[1] +
                    (segment_end[1] - segment_start[1]) * parameter;
                intersection[2] = segment_start[2] +
                    (segment_end[2] - segment_start[2]) * parameter;
                if (!henka_physics_closest_point_triangle(
                        intersection[0], intersection[1], intersection[2],
                        triangle[0][0], triangle[0][1], triangle[0][2],
                        triangle[1][0], triangle[1][1], triangle[1][2],
                        triangle[2][0], triangle[2][1], triangle[2][2],
                        &closest_x, &closest_y, &closest_z))
                {
                    return false;
                }
                if (hypot(hypot(
                        closest_x - intersection[0],
                        closest_y - intersection[1]),
                        closest_z - intersection[2]) <= 0.000001)
                {
                    memcpy(best_segment, intersection, sizeof(best_segment));
                    memcpy(best_triangle, intersection, sizeof(best_triangle));
                    best_distance = 0.0;
                    found = true;
                }
            }
        }
    }
    for (endpoint_index = 0U; endpoint_index < 2U && best_distance > 0.0; ++endpoint_index)
    {
        const double* endpoint = endpoint_index == 0U ? segment_start : segment_end;
        double closest_x;
        double closest_y;
        double closest_z;
        double distance;

        if (!henka_physics_closest_point_triangle(
                endpoint[0], endpoint[1], endpoint[2],
                triangle[0][0], triangle[0][1], triangle[0][2],
                triangle[1][0], triangle[1][1], triangle[1][2],
                triangle[2][0], triangle[2][1], triangle[2][2],
                &closest_x, &closest_y, &closest_z))
        {
            return false;
        }
        distance = hypot(hypot(
            closest_x - endpoint[0], closest_y - endpoint[1]),
            closest_z - endpoint[2]);
        if (!isfinite(distance))
        {
            return false;
        }
        if (distance < best_distance)
        {
            best_distance = distance;
            best_segment[0] = endpoint[0];
            best_segment[1] = endpoint[1];
            best_segment[2] = endpoint[2];
            best_triangle[0] = closest_x;
            best_triangle[1] = closest_y;
            best_triangle[2] = closest_z;
            found = true;
        }
    }
    for (edge_index = 0U;
         edge_index < 3U && best_distance > 0.0 && segment_length_squared > 0.0000000001;
         ++edge_index)
    {
        const size_t next_index = (edge_index + 1U) % 3U;
        const double edge_start[3] = {
            triangle[edge_index][0], triangle[edge_index][1], triangle[edge_index][2]};
        const double edge_end[3] = {
            triangle[next_index][0], triangle[next_index][1], triangle[next_index][2]};
        double segment_parameter;
        double edge_parameter;
        double segment_point[3];
        double edge_point[3];
        double distance;

        if (!henka_physics_closest_segment_segment(
                segment_start,
                segment_end,
                edge_start,
                edge_end,
                &segment_parameter,
                &edge_parameter))
        {
            return false;
        }
        segment_point[0] = segment_start[0] +
            (segment_end[0] - segment_start[0]) * segment_parameter;
        segment_point[1] = segment_start[1] +
            (segment_end[1] - segment_start[1]) * segment_parameter;
        segment_point[2] = segment_start[2] +
            (segment_end[2] - segment_start[2]) * segment_parameter;
        edge_point[0] = edge_start[0] +
            (edge_end[0] - edge_start[0]) * edge_parameter;
        edge_point[1] = edge_start[1] +
            (edge_end[1] - edge_start[1]) * edge_parameter;
        edge_point[2] = edge_start[2] +
            (edge_end[2] - edge_start[2]) * edge_parameter;
        distance = hypot(hypot(
            edge_point[0] - segment_point[0],
            edge_point[1] - segment_point[1]),
            edge_point[2] - segment_point[2]);
        if (!isfinite(distance))
        {
            return false;
        }
        if (distance < best_distance)
        {
            best_distance = distance;
            memcpy(best_segment, segment_point, sizeof(best_segment));
            memcpy(best_triangle, edge_point, sizeof(best_triangle));
            found = true;
        }
    }
    if (!found || !isfinite(best_distance))
    {
        return false;
    }
    *out_segment_x = best_segment[0];
    *out_segment_y = best_segment[1];
    *out_segment_z = best_segment[2];
    *out_triangle_x = best_triangle[0];
    *out_triangle_y = best_triangle[1];
    *out_triangle_z = best_triangle[2];
    *out_distance = best_distance;
    return true;
}

static henka_physics_contact_status henka_physics_capsule_triangle_mesh(
    const henka_physics_body_state* capsule,
    const henka_physics_body_state* mesh,
    henka_physics_contact* contact)
{
    const henka_vec3 center = henka_physics_collider_center(capsule);
    const double segment_start[3] = {
        (double)center.x,
        (double)center.y - (double)henka_physics_capsule_half_height(capsule),
        (double)center.z};
    const double segment_end[3] = {
        (double)center.x,
        (double)center.y + (double)henka_physics_capsule_half_height(capsule),
        (double)center.z};
    const double radius = (double)henka_physics_capsule_radius(capsule);
    double best_distance = DBL_MAX;
    double best_segment_x = 0.0;
    double best_segment_y = 0.0;
    double best_segment_z = 0.0;
    double best_triangle_x = 0.0;
    double best_triangle_y = 0.0;
    double best_triangle_z = 0.0;
    double best_normal_x = 0.0;
    double best_normal_y = 1.0;
    double best_normal_z = 0.0;
    uint32_t index;

    if (capsule == NULL || mesh == NULL || contact == NULL ||
        capsule->collider.shape != HENKA_PHYSICS_SHAPE_CAPSULE ||
        mesh->collider.shape != HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    for (index = 0U; index < mesh->collider.data.triangle_mesh.index_count; index += 3U)
    {
        double triangle[3][3];
        double segment_x;
        double segment_y;
        double segment_z;
        double triangle_x;
        double triangle_y;
        double triangle_z;
        double normal_x;
        double normal_y;
        double normal_z;
        double distance;

        if (!henka_physics_triangle_mesh_world_triangle(mesh, index, triangle) ||
            !henka_physics_closest_segment_triangle(
                segment_start,
                segment_end,
                (const double (*)[3])triangle,
                &segment_x,
                &segment_y,
                &segment_z,
                &triangle_x,
                &triangle_y,
                &triangle_z,
                &normal_x,
                &normal_y,
                &normal_z,
                &distance))
        {
            return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
        }
        if (distance < best_distance)
        {
            best_distance = distance;
            best_segment_x = segment_x;
            best_segment_y = segment_y;
            best_segment_z = segment_z;
            best_triangle_x = triangle_x;
            best_triangle_y = triangle_y;
            best_triangle_z = triangle_z;
            best_normal_x = normal_x;
            best_normal_y = normal_y;
            best_normal_z = normal_z;
        }
    }
    if (!isfinite(best_distance) || best_distance >= radius)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    if (best_distance > 0.0001)
    {
        contact->normal = (henka_vec3){
            (float)((best_triangle_x - best_segment_x) / best_distance),
            (float)((best_triangle_y - best_segment_y) / best_distance),
            (float)((best_triangle_z - best_segment_z) / best_distance)};
    }
    else
    {
        if (best_normal_x * ((double)center.x - best_triangle_x) +
                best_normal_y * ((double)center.y - best_triangle_y) +
                best_normal_z * ((double)center.z - best_triangle_z) > 0.0)
        {
            best_normal_x = -best_normal_x;
            best_normal_y = -best_normal_y;
            best_normal_z = -best_normal_z;
        }
        contact->normal = (henka_vec3){
            (float)best_normal_x,
            (float)best_normal_y,
            (float)best_normal_z};
    }
    if (!henka_physics_try_float(radius - best_distance, &contact->penetration) ||
        !henka_physics_try_vec3(
            best_triangle_x,
            best_triangle_y,
            best_triangle_z,
            &contact->point))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static henka_physics_contact_status henka_physics_sphere_triangle_mesh(
    const henka_physics_body_state* shape,
    const henka_physics_body_state* mesh,
    henka_physics_contact* contact)
{
    henka_vec3 center;
    double radius;
    double best_distance = DBL_MAX;
    double best_x = 0.0;
    double best_y = 0.0;
    double best_z = 0.0;
    double best_nx = 0.0;
    double best_ny = 1.0;
    double best_nz = 0.0;
    uint32_t index;
    bool found = false;

    if (shape == NULL || mesh == NULL || contact == NULL ||
        shape->collider.shape != HENKA_PHYSICS_SHAPE_SPHERE ||
        mesh->collider.shape != HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    center = henka_physics_collider_center(shape);
    radius = (double)henka_physics_sphere_radius(shape);
    const double center_values[3]={center.x,center.y,center.z};
    double lower[3],upper[3];
    for (size_t k=0;k<3U;++k)
    {
        const double padding=radius+32.0*DBL_EPSILON*(fabs(center_values[k])+radius)+DBL_MIN;
        lower[k]=center_values[k]-padding;upper[k]=center_values[k]+padding;
    }
    if (physics_mesh_bounds_clear(mesh,lower,upper)) return HENKA_PHYSICS_CONTACT_NONE;
    for (index = 0U; index < mesh->collider.data.triangle_mesh.index_count; index += 3U)
    {
        double ax;
        double ay;
        double az;
        double bx;
        double by;
        double bz;
        double cx;
        double cy;
        double cz;
        double closest_x;
        double closest_y;
        double closest_z;
        double dx;
        double dy;
        double dz;
        double distance;
        double nx;
        double ny;
        double nz;
        double normal_length;

        if (!henka_physics_triangle_mesh_world_vertex(
                mesh->transform,
                mesh->collider.offset,
                mesh->collider.data.triangle_mesh.vertices[
                    mesh->collider.data.triangle_mesh.indices[index]],
                &ax, &ay, &az) ||
            !henka_physics_triangle_mesh_world_vertex(
                mesh->transform,
                mesh->collider.offset,
                mesh->collider.data.triangle_mesh.vertices[
                    mesh->collider.data.triangle_mesh.indices[index + 1U]],
                &bx, &by, &bz) ||
            !henka_physics_triangle_mesh_world_vertex(
                mesh->transform,
                mesh->collider.offset,
                mesh->collider.data.triangle_mesh.vertices[
                    mesh->collider.data.triangle_mesh.indices[index + 2U]],
                &cx, &cy, &cz) ||
            !henka_physics_closest_point_triangle(
                (double)center.x,
                (double)center.y,
                (double)center.z,
                ax, ay, az,
                bx, by, bz,
                cx, cy, cz,
                &closest_x,
                &closest_y,
                &closest_z))
        {
            return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
        }
        dx = closest_x - (double)center.x;
        dy = closest_y - (double)center.y;
        dz = closest_z - (double)center.z;
        distance = hypot(hypot(dx, dy), dz);
        if (!isfinite(distance))
        {
            return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
        }
        if (distance < best_distance)
        {
            nx = (by - ay) * (cz - az) - (bz - az) * (cy - ay);
            ny = (bz - az) * (cx - ax) - (bx - ax) * (cz - az);
            nz = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
            normal_length = hypot(hypot(nx, ny), nz);
            if (!isfinite(normal_length) || normal_length <= 0.00000001)
            {
                return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
            }
            best_distance = distance;
            best_x = closest_x;
            best_y = closest_y;
            best_z = closest_z;
            best_nx = nx / normal_length;
            best_ny = ny / normal_length;
            best_nz = nz / normal_length;
            found = true;
        }
    }
    if (!found || best_distance >= radius)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    if (best_distance > 0.0001)
    {
        contact->normal = (henka_vec3){
            (float)((best_x - (double)center.x) / best_distance),
            (float)((best_y - (double)center.y) / best_distance),
            (float)((best_z - (double)center.z) / best_distance)};
    }
    else
    {
        contact->normal = (henka_vec3){
            (float)-best_nx,
            (float)-best_ny,
            (float)-best_nz};
    }
    if (!henka_physics_try_float(radius - best_distance, &contact->penetration) ||
        !henka_physics_try_vec3(best_x, best_y, best_z, &contact->point))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return HENKA_PHYSICS_CONTACT_FOUND;
}

static henka_physics_contact_status henka_physics_shape_triangle_mesh(
    const henka_physics_body_state* shape,
    const henka_physics_body_state* mesh,
    henka_physics_contact* contact)
{
    if (shape == NULL || mesh == NULL || contact == NULL)
    {
        return HENKA_PHYSICS_CONTACT_NONE;
    }
    if (shape->collider.shape == HENKA_PHYSICS_SHAPE_BOX)
    {
        return henka_physics_box_triangle_mesh(shape, mesh, contact);
    }
    if (shape->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE)
    {
        return henka_physics_capsule_triangle_mesh(shape, mesh, contact);
    }
    if (shape->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE)
    {
        return henka_physics_sphere_triangle_mesh(shape, mesh, contact);
    }
    return HENKA_PHYSICS_CONTACT_NONE;
}

static henka_physics_contact_status henka_physics_detect_contact(
    const henka_physics_body_state* a,
    const henka_physics_body_state* b,
    henka_physics_contact* contact)
{
    henka_physics_contact_status status = HENKA_PHYSICS_CONTACT_NONE;
    henka_physics_contact swapped;
    *contact = (henka_physics_contact){a->id, b->id, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.0f, a->collider.is_trigger || b->collider.is_trigger};
    if (a->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE && b->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE)
    {
        status = henka_physics_sphere_sphere(a, b, contact);
    }
    else if (a->collider.shape == HENKA_PHYSICS_SHAPE_BOX && b->collider.shape == HENKA_PHYSICS_SHAPE_BOX)
    {
        status = henka_physics_box_box(a, b, contact);
    }
    else if (a->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE && b->collider.shape == HENKA_PHYSICS_SHAPE_BOX)
    {
        status = henka_physics_sphere_box(a, b, contact);
    }
    else if (a->collider.shape == HENKA_PHYSICS_SHAPE_BOX && b->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE)
    {
        swapped = *contact;
        swapped.body_a = b->id;
        swapped.body_b = a->id;
        status = henka_physics_sphere_box(b, a, &swapped);
        if (status == HENKA_PHYSICS_CONTACT_FOUND)
        {
            contact->normal = henka_vec3_scale(swapped.normal, -1.0f);
            contact->penetration = swapped.penetration;
            contact->point = swapped.point;
        }
    }
    else if ((a->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE ||
              a->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE) &&
             (b->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE ||
              b->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE))
    {
        status = henka_physics_capsule_capsule(a, b, contact);
    }
    else if (a->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE &&
             b->collider.shape == HENKA_PHYSICS_SHAPE_BOX)
    {
        status = henka_physics_capsule_box(a, b, contact);
    }
    else if (a->collider.shape == HENKA_PHYSICS_SHAPE_BOX &&
             b->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE)
    {
        swapped = *contact;
        swapped.body_a = b->id;
        swapped.body_b = a->id;
        status = henka_physics_capsule_box(b, a, &swapped);
        if (status == HENKA_PHYSICS_CONTACT_FOUND)
        {
            contact->normal = henka_vec3_scale(swapped.normal, -1.0f);
            contact->penetration = swapped.penetration;
            contact->point = swapped.point;
        }
    }
    else if (b->collider.shape == HENKA_PHYSICS_SHAPE_PLANE)
    {
        status = henka_physics_shape_plane(a, b, contact);
    }
    else if (a->collider.shape == HENKA_PHYSICS_SHAPE_PLANE)
    {
        swapped = *contact;
        swapped.body_a = b->id;
        swapped.body_b = a->id;
        status = henka_physics_shape_plane(b, a, &swapped);
        if (status == HENKA_PHYSICS_CONTACT_FOUND)
        {
            contact->normal = henka_vec3_scale(swapped.normal, -1.0f);
            contact->penetration = swapped.penetration;
            contact->point = swapped.point;
        }
    }
    else if (b->collider.shape == HENKA_PHYSICS_SHAPE_HEIGHTFIELD)
    {
        status = henka_physics_shape_heightfield(a, b, contact);
    }
    else if (a->collider.shape == HENKA_PHYSICS_SHAPE_HEIGHTFIELD)
    {
        swapped = *contact;
        swapped.body_a = b->id;
        swapped.body_b = a->id;
        status = henka_physics_shape_heightfield(b, a, &swapped);
        if (status == HENKA_PHYSICS_CONTACT_FOUND)
        {
            contact->normal = henka_vec3_scale(swapped.normal, -1.0f);
            contact->penetration = swapped.penetration;
            contact->point = swapped.point;
        }
    }
    else if (a->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE &&
             b->collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        status = henka_physics_shape_triangle_mesh(a, b, contact);
    }
    else if (a->collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH &&
             b->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE)
    {
        swapped = *contact;
        swapped.body_a = b->id;
        swapped.body_b = a->id;
        status = henka_physics_shape_triangle_mesh(b, a, &swapped);
        if (status == HENKA_PHYSICS_CONTACT_FOUND)
        {
            contact->normal = henka_vec3_scale(swapped.normal, -1.0f);
            contact->penetration = swapped.penetration;
            contact->point = swapped.point;
        }
    }
    else if ((a->collider.shape == HENKA_PHYSICS_SHAPE_BOX ||
              a->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE) &&
             b->collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        status = henka_physics_shape_triangle_mesh(a, b, contact);
    }
    else if (a->collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH &&
             (b->collider.shape == HENKA_PHYSICS_SHAPE_BOX ||
              b->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE))
    {
        swapped = *contact;
        swapped.body_a = b->id;
        swapped.body_b = a->id;
        status = henka_physics_shape_triangle_mesh(b, a, &swapped);
        if (status == HENKA_PHYSICS_CONTACT_FOUND)
        {
            contact->normal = henka_vec3_scale(swapped.normal, -1.0f);
            contact->penetration = swapped.penetration;
            contact->point = swapped.point;
        }
    }
    if (status == HENKA_PHYSICS_CONTACT_FOUND &&
        !henka_physics_contact_valid(contact))
    {
        return HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE;
    }
    return status;
}

static bool physics_traversal_support_contact(const henka_physics_body_record* body,
    bool body_is_a,const henka_physics_contact* contact)
{
    const double support_normal_y=body_is_a?-(double)contact->normal.y:(double)contact->normal.y;
    return body->traversal.active && body->state.type==HENKA_PHYSICS_BODY_DYNAMIC &&
        body->state.collider.shape==HENKA_PHYSICS_SHAPE_CAPSULE && contact->penetration<=0.001f &&
        support_normal_y>0.0001 && support_normal_y+0.0001>=(double)body->traversal.slope_cosine;
}

static double physics_contact_restitution(const henka_physics_world* world,const henka_physics_body_record* a,
    const henka_physics_body_record* b,const henka_physics_contact* contact)
{
    if (physics_traversal_support_contact(a,true,contact) ||
        physics_traversal_support_contact(b,false,contact)) return 0.0;
    /* A gravity-sized impact on a static mesh support is a discrete
     * integration correction, not a new deliberate bounce. This guards
     * the spherical contact path at both CCD and final-pose resolution.
     * The threshold comes from this world's actual normal acceleration
     * and fixed timestep, not a material override or a global speed cap.
     * Sphere/sphere, side walls and higher-energy impacts retain the
     * authored restitution. */
    const henka_physics_body_state* sphere=NULL;
    double sign=1.0;
    if(a->state.type==HENKA_PHYSICS_BODY_DYNAMIC && a->state.collider.shape==HENKA_PHYSICS_SHAPE_SPHERE &&
        b->state.type==HENKA_PHYSICS_BODY_STATIC && b->state.collider.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
        sphere=&a->state;
    else if(b->state.type==HENKA_PHYSICS_BODY_DYNAMIC && b->state.collider.shape==HENKA_PHYSICS_SHAPE_SPHERE &&
        a->state.type==HENKA_PHYSICS_BODY_STATIC && a->state.collider.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {sphere=&b->state;sign=-1.0;}
    if(sphere && world)
    {
        const henka_vec3 n=contact->normal,g=world->gravity,v=sphere->linear_velocity;
        const double inward_acceleration=sign*((double)n.x*g.x+(double)n.y*g.y+(double)n.z*g.z);
        const double approach=sign*((double)n.x*v.x+(double)n.y*v.y+(double)n.z*v.z);
        const double gravity_tick=inward_acceleration*(double)world->fixed_timestep;
        if(gravity_tick>0.0 && approach>=0.0 &&
            approach<=gravity_tick*(1.0+8.0*(double)FLT_EPSILON))return 0.0;
    }
    return fmax(a->state.material.restitution,b->state.material.restitution);
}

/* Full spherical inertia already participates in joint/point impulse
 * rows. Use the same contact row for sphere/sphere and sphere/immobile
 * box, plane and triangle surfaces without changing the restricted AABB/capsule policy.
 * Other advanced-shape combinations retain their existing solver. */
static bool physics_sphere_contact_pair(const henka_physics_body_state* a,
    const henka_physics_body_state* b)
{
    const henka_physics_body_state* sphere=a;
    const henka_physics_body_state* other=b;
    if (sphere->collider.shape!=HENKA_PHYSICS_SHAPE_SPHERE ||
        sphere->type!=HENKA_PHYSICS_BODY_DYNAMIC)
    {
        sphere=b;other=a;
    }
    if (sphere->collider.shape!=HENKA_PHYSICS_SHAPE_SPHERE ||
        sphere->type!=HENKA_PHYSICS_BODY_DYNAMIC) return false;
    return other->collider.shape==HENKA_PHYSICS_SHAPE_SPHERE ||
        (other->type==HENKA_PHYSICS_BODY_STATIC &&
         (other->collider.shape==HENKA_PHYSICS_SHAPE_BOX ||
          other->collider.shape==HENKA_PHYSICS_SHAPE_PLANE ||
          other->collider.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH));
}

static bool physics_obb_resolve(const henka_physics_world* world,henka_physics_body_record* first,
    henka_physics_body_record* second,const henka_physics_contact* contact);

static bool henka_physics_resolve_contact(
    const henka_physics_world* world,henka_physics_body_record* a,
    henka_physics_body_record* b,
    const henka_physics_contact* contact)
{
    double inverse_a = (double)henka_physics_inverse_mass(&a->state);
    double inverse_b = (double)henka_physics_inverse_mass(&b->state);
    double inverse_sum = inverse_a + inverse_b;
    henka_vec3 relative_velocity;
    double normal_speed;
    double restitution;
    double normal_impulse;
    henka_vec3 tangent;
    double tangent_length;
    double tangent_impulse;
    double static_friction;
    double friction;
    henka_vec3 next_a;
    henka_vec3 next_b;
    if (!isfinite(inverse_sum) || inverse_sum < 0.0 ||
        !henka_physics_contact_valid(contact))
    {
        return false;
    }
    if (inverse_sum <= 0.0 || contact->is_trigger)
    {
        return true;
    }
    if (physics_sphere_contact_pair(&a->state,&b->state))
        return physics_obb_resolve(world,a,b,contact);
    {
        const double slop = 0.001;
        const double correction_percent = 0.75;
        double correction_depth = (double)contact->penetration > slop ?
            (double)contact->penetration - slop : 0.0;
        double correction_scale = correction_depth * correction_percent / inverse_sum;
        if (!isfinite(correction_scale) ||
            !henka_physics_try_add_scaled_vec3(
                a->state.transform.position,
                contact->normal,
                -correction_scale * inverse_a,
                &next_a) ||
            !henka_physics_try_add_scaled_vec3(
                b->state.transform.position,
                contact->normal,
                correction_scale * inverse_b,
                &next_b))
        {
            return false;
        }
        a->state.transform.position = next_a;
        b->state.transform.position = next_b;
    }
    if (!henka_physics_try_vec3(
            (double)b->state.linear_velocity.x - (double)a->state.linear_velocity.x,
            (double)b->state.linear_velocity.y - (double)a->state.linear_velocity.y,
            (double)b->state.linear_velocity.z - (double)a->state.linear_velocity.z,
            &relative_velocity))
    {
        return false;
    }
    normal_speed = (double)relative_velocity.x * (double)contact->normal.x +
        (double)relative_velocity.y * (double)contact->normal.y +
        (double)relative_velocity.z * (double)contact->normal.z;
    if (!isfinite(normal_speed))
    {
        return false;
    }
    if (normal_speed >= 0.0)
    {
        return true;
    }
    restitution = physics_contact_restitution(world,a,b,contact);
    normal_impulse = -(1.0 + restitution) * normal_speed / inverse_sum;
    if (!isfinite(normal_impulse) ||
        !henka_physics_try_add_scaled_vec3(
            a->state.linear_velocity,
            contact->normal,
            -normal_impulse * inverse_a,
            &next_a) ||
        !henka_physics_try_add_scaled_vec3(
            b->state.linear_velocity,
            contact->normal,
            normal_impulse * inverse_b,
            &next_b))
    {
        return false;
    }
    a->state.linear_velocity = next_a;
    b->state.linear_velocity = next_b;
    if (!henka_physics_try_vec3(
            (double)next_b.x - (double)next_a.x,
            (double)next_b.y - (double)next_a.y,
            (double)next_b.z - (double)next_a.z,
            &relative_velocity))
    {
        return false;
    }
    normal_speed = (double)relative_velocity.x * (double)contact->normal.x +
        (double)relative_velocity.y * (double)contact->normal.y +
        (double)relative_velocity.z * (double)contact->normal.z;
    if (!henka_physics_try_vec3(
            (double)relative_velocity.x - (double)contact->normal.x * normal_speed,
            (double)relative_velocity.y - (double)contact->normal.y * normal_speed,
            (double)relative_velocity.z - (double)contact->normal.z * normal_speed,
            &tangent))
    {
        return false;
    }
    tangent_length = hypot(hypot((double)tangent.x, (double)tangent.y), (double)tangent.z);
    if (!isfinite(tangent_length))
    {
        return false;
    }
    if (tangent_length <= 0.0001)
    {
        return true;
    }
    if (!henka_physics_try_scale_vec3(tangent, 1.0 / tangent_length, &tangent))
    {
        return false;
    }
    tangent_impulse = -(
        (double)relative_velocity.x * (double)tangent.x +
        (double)relative_velocity.y * (double)tangent.y +
        (double)relative_velocity.z * (double)tangent.z) / inverse_sum;
    static_friction = sqrt(
        (double)a->state.material.static_friction *
        (double)b->state.material.static_friction);
    friction = sqrt(
        (double)a->state.material.dynamic_friction *
        (double)b->state.material.dynamic_friction);
    if (!isfinite(tangent_impulse) || !isfinite(static_friction) || !isfinite(friction))
    {
        return false;
    }
    if (fabs(tangent_impulse) > normal_impulse * static_friction)
    {
        tangent_impulse = tangent_impulse < 0.0 ?
            -normal_impulse * friction : normal_impulse * friction;
    }
    if (!henka_physics_try_add_scaled_vec3(
            a->state.linear_velocity,
            tangent,
            -tangent_impulse * inverse_a,
            &next_a) ||
        !henka_physics_try_add_scaled_vec3(
            b->state.linear_velocity,
            tangent,
            tangent_impulse * inverse_b,
            &next_b))
    {
        return false;
    }
    a->state.linear_velocity = next_a;
    b->state.linear_velocity = next_b;
    return true;
}

/* Translation-only cast against a rounded box (Minkowski sum of the
 * existing primitive cores). All calculations are double precision. A
 * capsule core is a vertical segment; an AABB core is its box. */
typedef struct physics_ccd_shape
{
    double center[3],extent[3],radius,velocity[3];
} physics_ccd_shape;

static bool physics_ccd_primitive(const henka_physics_body_state* b,physics_ccd_shape* out)
{
    const henka_vec3 center=henka_physics_collider_center(b);
    physics_ccd_shape s={{center.x,center.y,center.z},{0,0,0},0,{0,0,0}};
    if (b->type!=HENKA_PHYSICS_BODY_STATIC)
    {
        s.velocity[0]=b->linear_velocity.x;s.velocity[1]=b->linear_velocity.y;s.velocity[2]=b->linear_velocity.z;
    }
    switch (b->collider.shape)
    {
        case HENKA_PHYSICS_SHAPE_SPHERE:s.radius=henka_physics_sphere_radius(b);break;
        case HENKA_PHYSICS_SHAPE_CAPSULE:
            s.radius=henka_physics_capsule_radius(b);s.extent[1]=henka_physics_capsule_half_height(b);break;
        case HENKA_PHYSICS_SHAPE_BOX:
        {
            const henka_vec3 e=henka_physics_box_extents(b);
            s.extent[0]=e.x;s.extent[1]=e.y;s.extent[2]=e.z;break;
        }
        default:return false;
    }
    *out=s;return true;
}

/* Squared distance to the Minkowski core, with derivative in normalized
 * segment time. The derivative is monotone, including at slab boundaries. */
static double physics_ccd_distance(const double p[3],const double v[3],const double e[3],
    double t,double* derivative)
{
    double squared=0,slope=0;
    for (size_t i=0;i<3U;++i)
    {
        const double q=p[i]+v[i]*t;
        const double outside=q-fmax(-e[i],fmin(e[i],q));
        squared+=outside*outside;slope+=outside*v[i];
    }
    if (derivative) *derivative=slope;
    return squared;
}

static bool physics_ccd_slab(const double p[3],const double v[3],const double e[3],
    double radius,double* enter,double* leave)
{
    *enter=0;*leave=1;
    for (size_t i=0;i<3U;++i)
    {
        const double extent=e[i]+radius;
        if (v[i]==0)
        {
            if (fabs(p[i])>extent) return false;
            continue;
        }
        const double a=(-extent-p[i])/v[i],b=(extent-p[i])/v[i];
        *enter=fmax(*enter,fmin(a,b));*leave=fmin(*leave,fmax(a,b));
        if (*enter>*leave) return false;
    }
    return true;
}

static bool physics_ccd_rounded_fraction(const double p[3],const double v[3],
    const double e[3],double radius,double* fraction)
{
    double enter,leave;
    if (!physics_ccd_slab(p,v,e,radius,&enter,&leave)) return false;
    if (radius==0) {*fraction=enter;return true;}
    const double r2=radius*radius;
    double derivative;
    if (physics_ccd_distance(p,v,e,0,&derivative)<=r2) {*fraction=0;return true;}
    if (derivative>=0) return false;
    double low=enter,high=leave;
    (void)physics_ccd_distance(p,v,e,leave,&derivative);
    if (derivative>0)
    {
        /* Find the closest point by monotone derivative, not time
         * sampling; a thin crossing cannot lie between samples. */
        for (unsigned i=0;i<64U;++i)
        {
            const double middle=(low+high)*0.5;
            (void)physics_ccd_distance(p,v,e,middle,&derivative);
            if (derivative<0) low=middle;else high=middle;
        }
        high=(low+high)*0.5;
    }
    if (physics_ccd_distance(p,v,e,high,NULL)>r2) return false;
    low=enter;
    for (unsigned i=0;i<64U;++i)
    {
        const double middle=(low+high)*0.5;
        if (physics_ccd_distance(p,v,e,middle,NULL)<=r2) high=middle;else low=middle;
    }
    *fraction=high;return true;
}

static double physics_ccd_dot(const double a[3],const double b[3])
{
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}

static henka_result physics_ccd_plane(const henka_physics_body_state* shape,
    const henka_physics_body_state* plane,const physics_ccd_shape* s,double duration,
    bool* hit,double* fraction,henka_physics_contact* contact)
{
    const henka_vec3 n=henka_physics_plane_world_normal(plane);
    const double normal[3]={n.x,n.y,n.z};
    const henka_vec3 center=henka_physics_collider_center(plane);
    const double origin[3]={center.x,center.y,center.z};
    const double support=s->radius+fabs(normal[0])*s->extent[0]+
        fabs(normal[1])*s->extent[1]+fabs(normal[2])*s->extent[2];
    const double distance=physics_ccd_dot(normal,s->center)-physics_ccd_dot(normal,origin)-
        plane->collider.data.plane.offset;
    const double speed=physics_ccd_dot(normal,s->velocity)*duration;
    const double gap=distance-support;
    const double skin=duration==0?1e-5:0;
    if (gap>skin && (speed>=0 || gap>-speed)) return HENKA_SUCCESS;
    *fraction=gap>skin?gap/-speed:0;
    const double t=*fraction*duration;
    *contact=(henka_physics_contact){shape->id,plane->id,{-n.x,-n.y,-n.z},{0,0,0},0,
        shape->collider.is_trigger || plane->collider.is_trigger};
    const double at=distance+speed*(*fraction);
    if (!henka_physics_try_vec3(s->center[0]+s->velocity[0]*t-normal[0]*at,
            s->center[1]+s->velocity[1]*t-normal[1]*at,
            s->center[2]+s->velocity[2]*t-normal[2]*at,&contact->point))
        return HENKA_ERROR_NUMERIC_RANGE;
    if (gap<0 && !henka_physics_try_float(-gap,&contact->penetration)) return HENKA_ERROR_NUMERIC_RANGE;
    *hit=true;return HENKA_SUCCESS;
}

static void physics_ccd_cross(const double a[3],const double b[3],double out[3])
{
    out[0]=a[1]*b[2]-a[2]*b[1];
    out[1]=a[2]*b[0]-a[0]*b[2];
    out[2]=a[0]*b[1]-a[1]*b[0];
}

/* Distance from the moving capsule's core segment (a point for spheres)
 * to a single triangle, using the production closest-feature routine.
 * Squared distance between convex sets under translation is convex; its
 * derivative is the separation vector dotted with relative displacement. */
static bool physics_ccd_triangle_distance(const physics_ccd_shape* shape,
    const double triangle[3][3],const double delta[3],double f,
    double* distance,double* derivative,double normal[3],double point[3])
{
    double start[3],end[3],closest[3],face[3];
    for (size_t i=0;i<3U;++i)
        start[i]=end[i]=shape->center[i]+delta[i]*f;
    start[1]-=shape->extent[1];end[1]+=shape->extent[1];
    if (!henka_physics_closest_segment_triangle(start,end,triangle,
        &closest[0],&closest[1],&closest[2],&point[0],&point[1],&point[2],
        &face[0],&face[1],&face[2],distance)) return false;
    for (size_t i=0;i<3U;++i) normal[i]=point[i]-closest[i];
    *derivative=-physics_ccd_dot(normal,delta);
    if (*distance>0)
        for (size_t i=0;i<3U;++i) normal[i]/=*distance;
    else
    {
        const double offset[3]={start[0]-triangle[0][0],
            (start[1]+end[1])*0.5-triangle[0][1],start[2]-triangle[0][2]};
        const double side=physics_ccd_dot(face,offset);
        const double sign=side>0?-1:side<0?1:physics_ccd_dot(face,delta)>0?1:-1;
        for (size_t i=0;i<3U;++i) normal[i]=face[i]*sign;
    }
    return isfinite(*derivative) && isfinite(*distance);
}

static henka_result physics_ccd_round_triangle(const physics_ccd_shape* shape,
    const double triangle[3][3],const double delta[3],double skin,
    bool* hit,double* fraction,double normal[3],double point[3],double* penetration)
{
    double distance,derivative;
    const double radius=shape->radius+skin;
    *hit=false;*penetration=0;
    if (!physics_ccd_triangle_distance(shape,triangle,delta,0,&distance,&derivative,normal,point))
        return HENKA_ERROR_NUMERIC_RANGE;
    if (distance<=radius)
    {
        *hit=true;*fraction=0;*penetration=fmax(0,shape->radius-distance);return HENKA_SUCCESS;
    }
    if (derivative>=0) return HENKA_SUCCESS;
    double low=0,high=1;
    if (!physics_ccd_triangle_distance(shape,triangle,delta,1,&distance,&derivative,normal,point))
        return HENKA_ERROR_NUMERIC_RANGE;
    if (derivative>0)
    {
        for (unsigned i=0;i<48U;++i)
        {
            const double m=(low+high)*0.5;
            if (!physics_ccd_triangle_distance(shape,triangle,delta,m,&distance,&derivative,normal,point))
                return HENKA_ERROR_NUMERIC_RANGE;
            if (derivative<0) low=m;else high=m;
        }
        high=(low+high)*0.5;
        if (!physics_ccd_triangle_distance(shape,triangle,delta,high,&distance,&derivative,normal,point))
            return HENKA_ERROR_NUMERIC_RANGE;
    }
    if (distance>radius) return HENKA_SUCCESS;
    low=0;
    for (unsigned i=0;i<48U;++i)
    {
        const double m=(low+high)*0.5;
        if (!physics_ccd_triangle_distance(shape,triangle,delta,m,&distance,&derivative,normal,point))
            return HENKA_ERROR_NUMERIC_RANGE;
        if (distance<=radius) high=m;else low=m;
    }
    if (!physics_ccd_triangle_distance(shape,triangle,delta,high,&distance,&derivative,normal,point))
        return HENKA_ERROR_NUMERIC_RANGE;
    *hit=true;*fraction=high;return HENKA_SUCCESS;
}

/* Exact swept SAT for a translating AABB and fixed triangle. The 13
 * axes are the same geometric families as the discrete narrowphase. */
static henka_result physics_ccd_box_triangle(const physics_ccd_shape* shape,
    const double triangle[3][3],const double delta[3],double skin,
    bool* hit,double* fraction,double normal[3],double point[3],double* penetration)
{
    double edges[3][3],axes[13][3]={{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
    for (size_t i=0;i<3U;++i)
        for (size_t j=0;j<3U;++j) edges[i][j]=triangle[(i+1U)%3U][j]-triangle[i][j];
    physics_ccd_cross(edges[0],edges[1],axes[0]);
    for (size_t i=0;i<3U;++i)
        for (size_t j=0;j<3U;++j) physics_ccd_cross(edges[i],axes[j+1U],axes[4U+3U*i+j]);
    double enter=0,leave=1,best_depth=DBL_MAX,initial_normal[3]={0,0,0};
    double entry_normal[3]={0,0,0};
    *hit=false;
    for (size_t i=0;i<13U;++i)
    {
        const double length=sqrt(physics_ccd_dot(axes[i],axes[i]));
        if (!isfinite(length)) return HENKA_ERROR_NUMERIC_RANGE;
        if (length<=1e-10)
        {
            if (i==0) return HENKA_ERROR_NUMERIC_RANGE;
            continue;
        }
        for (size_t j=0;j<3U;++j) axes[i][j]/=length;
        const double* axis=axes[i];
        double lo=DBL_MAX,hi=-DBL_MAX;
        for (size_t j=0;j<3U;++j)
        {
            const double p[3]={triangle[j][0]-shape->center[0],
                triangle[j][1]-shape->center[1],triangle[j][2]-shape->center[2]};
            const double projection=physics_ccd_dot(axis,p);
            lo=fmin(lo,projection);hi=fmax(hi,projection);
        }
        const double extent=fabs(axis[0])*shape->extent[0]+fabs(axis[1])*shape->extent[1]+
            fabs(axis[2])*shape->extent[2];
        const double radius=extent+skin;
        const double speed=physics_ccd_dot(axis,delta);
        const double left=lo-radius,right=hi+radius;
        const double depth=fmin(hi+extent,extent-lo);
        if (depth<best_depth)
        {
            best_depth=depth;
            const double sign=extent-lo<=hi+extent?1:-1;
            for (size_t j=0;j<3U;++j) initial_normal[j]=axis[j]*sign;
        }
        if (speed==0)
        {
            if (left>0 || right<0) return HENKA_SUCCESS;
            continue;
        }
        const double a=left/speed,b=right/speed;
        const double entry=fmin(a,b);
        if (entry>enter)
        {
            enter=entry;
            for (size_t j=0;j<3U;++j) entry_normal[j]=axis[j]*(speed>0?1:-1);
        }
        leave=fmin(leave,fmax(a,b));
        if (enter>leave) return HENKA_SUCCESS;
    }
    *fraction=enter;*penetration=enter==0?fmax(0,best_depth):0;
    memcpy(normal,enter==0?initial_normal:entry_normal,3U*sizeof(double));
    const double p[3]={shape->center[0]+delta[0]*enter,
        shape->center[1]+delta[1]*enter,shape->center[2]+delta[2]*enter};
    if (!henka_physics_closest_point_triangle(p[0],p[1],p[2],
        triangle[0][0],triangle[0][1],triangle[0][2],
        triangle[1][0],triangle[1][1],triangle[1][2],
        triangle[2][0],triangle[2][1],triangle[2][2],&point[0],&point[1],&point[2]))
        return HENKA_ERROR_NUMERIC_RANGE;
    *hit=true;return HENKA_SUCCESS;
}

typedef enum physics_ccd_mesh_policy
{
    PHYSICS_CCD_MESH_OBSERVE=0,
    PHYSICS_CCD_MESH_BLOCK,
    PHYSICS_CCD_MESH_QUERY
} physics_ccd_mesh_policy;

static henka_result physics_mesh_redundant_sphere_edge(const henka_physics_body_state* mesh,
    const physics_ccd_shape* shape,uint32_t index,const double triangle[3][3],
    const double normal[3],const double point[3],size_t* budget,bool* redundant);

static henka_result physics_ccd_mesh(const henka_physics_body_state* body,
    const henka_physics_body_state* mesh,const physics_ccd_shape* shape,double duration,
    physics_ccd_mesh_policy policy,size_t* budget,bool* hit,double* fraction,henka_physics_contact* contact)
{
    double delta[3];
    const double skin=duration==0?1e-5:0;
    for (size_t i=0;i<3U;++i) delta[i]=shape->velocity[i]*duration;
    *hit=false;*fraction=1;
    double lower[3],upper[3];
    for (size_t k=0;k<3U;++k)
    {
        const double end=shape->center[k]+delta[k];
        const double extent=shape->extent[k]+shape->radius+skin;
        const double pad=extent+32.0*DBL_EPSILON*
            (fabs(shape->center[k])+fabs(delta[k])+extent)+DBL_MIN;
        lower[k]=fmin(shape->center[k],end)-pad;
        upper[k]=fmax(shape->center[k],end)+pad;
    }
    if (physics_mesh_bounds_clear(mesh,lower,upper)) return HENKA_SUCCESS;
    for (uint32_t i=0;i<mesh->collider.data.triangle_mesh.index_count;i+=3U)
    {
        if (!*budget) return HENKA_ERROR_LIMIT;
        --*budget;
        double triangle[3][3];
        if (!henka_physics_triangle_mesh_world_triangle(mesh,i,triangle)) return HENKA_ERROR_NUMERIC_RANGE;
        bool overlap=true;
        for (size_t j=0;j<3U;++j)
        {
            const double low=fmin(triangle[0][j],fmin(triangle[1][j],triangle[2][j]));
            const double high=fmax(triangle[0][j],fmax(triangle[1][j],triangle[2][j]));
            const double extent=shape->extent[j]+shape->radius+skin;
            const double end=shape->center[j]+delta[j]*(*fraction);
            if (fmin(shape->center[j],end)-extent>high || fmax(shape->center[j],end)+extent<low)
            {overlap=false;break;}
        }
        if (!overlap) continue;
        const double feature=shape->radius>0?shape->radius:
            fmin(shape->extent[0],fmin(shape->extent[1],shape->extent[2]));
        for (size_t j=0;j<3U;++j)
            if (DBL_EPSILON*fmax(fabs(shape->center[j]),fabs(delta[j]))>feature*0.000001)
                return HENKA_ERROR_NUMERIC_RANGE;
        bool found;double f,normal[3],point[3],penetration;
        const henka_result r=shape->radius>0?
            physics_ccd_round_triangle(shape,(const double (*)[3])triangle,delta,skin,&found,&f,normal,point,&penetration):
            physics_ccd_box_triangle(shape,(const double (*)[3])triangle,delta,skin,&found,&f,normal,point,&penetration);
        if (r!=HENKA_SUCCESS) return r;
        if (!found) continue;
        const double inward=physics_ccd_dot(normal,shape->velocity);
        const bool trigger=body->collider.is_trigger || mesh->collider.is_trigger;
        if (policy==PHYSICS_CCD_MESH_BLOCK && inward<=1e-6) continue;
        if (policy==PHYSICS_CCD_MESH_BLOCK && body->collider.shape==HENKA_PHYSICS_SHAPE_SPHERE)
        {
            /* At the actual swept witness, a certified coplanar indexed
             * neighbor may supply the real surface instead of a spurious
             * interior edge. Reuse the final manifold's seam proof before
             * inserting a blocker, so the impact loop cannot repeatedly
             * demand resolution of a redundant wall. */
            physics_ccd_shape at_hit=*shape;
            for (size_t j=0;j<3U;++j) at_hit.center[j]+=delta[j]*f;
            bool redundant;
            const henka_result seam=physics_mesh_redundant_sphere_edge(mesh,&at_hit,i,
                (const double (*)[3])triangle,normal,point,budget,&redundant);
            if (seam!=HENKA_SUCCESS) return seam;
            if (redundant) continue;
        }
        if (policy==PHYSICS_CCD_MESH_QUERY && !trigger && f==0 && penetration==0 && inward<=0) continue;
        /* Stable triangle order for equal times, except a more deeply
         * penetrating initial contact is a better recovery witness. */
        if (*hit && (f>*fraction || (f==*fraction && penetration<=contact->penetration))) continue;
        henka_physics_contact next={body->id,mesh->id,{0,0,0},{0,0,0},0,trigger};
        if (!henka_physics_try_vec3(normal[0],normal[1],normal[2],&next.normal) ||
            !henka_physics_try_vec3(point[0],point[1],point[2],&next.point) ||
            !henka_physics_try_float(penetration,&next.penetration) || !henka_physics_contact_valid(&next))
            return HENKA_ERROR_NUMERIC_RANGE;
        *hit=true;*fraction=f;*contact=next;
    }
    return HENKA_SUCCESS;
}

#include "physics_heightfield_ccd.inc"
#include "physics_oriented_box.inc"
#include "physics_compound.inc"

/* This inexpensive rejection uses exactly the sphere centers and radii
 * used by the narrowphase. Only a stationary relative axis can certify
 * separation here; all other pairs retain the existing cast authority. */
static bool physics_sphere_pair_axis_clear(
    const henka_physics_body_state* a,
    const henka_physics_body_state* b,
    double duration,
    double skin)
{
    if (a->collider.shape!=HENKA_PHYSICS_SHAPE_SPHERE ||
        b->collider.shape!=HENKA_PHYSICS_SHAPE_SPHERE ||
        !isfinite(duration) || duration<0.0)
        return false;

    const henka_vec3 ca=henka_physics_collider_center(a);
    const henka_vec3 cb=henka_physics_collider_center(b);
    const double radius=(double)henka_physics_sphere_radius(a)+
        (double)henka_physics_sphere_radius(b);
    if (!henka_physics_is_finite_vec3(ca) ||
        !henka_physics_is_finite_vec3(cb) ||
        !isfinite(radius) || radius<=0.0)
        return false;

    /* Include the existing contact skin and a conservative roundoff
     * allowance. An uncertain pair is never rejected. */
    const double extent=(radius+skin)*(1.0+8.0*DBL_EPSILON);
    const henka_vec3 va=duration==0.0 || a->type==HENKA_PHYSICS_BODY_STATIC?
        (henka_vec3){0,0,0}:a->linear_velocity;
    const henka_vec3 vb=duration==0.0 || b->type==HENKA_PHYSICS_BODY_STATIC?
        (henka_vec3){0,0,0}:b->linear_velocity;
    if (!henka_physics_is_finite_vec3(va) ||
        !henka_physics_is_finite_vec3(vb))
        return false;

    return (va.x==vb.x && fabs((double)cb.x-ca.x)>extent) ||
        (va.y==vb.y && fabs((double)cb.y-ca.y)>extent) ||
        (va.z==vb.z && fabs((double)cb.z-ca.z)>extent);
}

static henka_result physics_ccd_cast_single(const henka_physics_body_state* a,const henka_physics_body_state* b,
    double duration,physics_ccd_mesh_policy policy,size_t* triangle_budget,
    bool* supported,bool* hit,double* fraction,henka_physics_contact* contact)
{
    physics_ccd_shape x,y;
    *hit=false;*supported=false;*fraction=0;
    if (physics_sphere_pair_axis_clear(a,b,duration,duration==0.0?1e-5:0.0))
    {
        *supported=true;
        return HENKA_SUCCESS;
    }
    const bool px=physics_ccd_primitive(a,&x),py=physics_ccd_primitive(b,&y);
    if (a->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX || b->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX)
        return physics_obb_cast(a,b,duration,policy,triangle_budget,supported,hit,fraction,contact);
    if (px && b->collider.shape==HENKA_PHYSICS_SHAPE_PLANE)
    {
        *supported=true;return physics_ccd_plane(a,b,&x,duration,hit,fraction,contact);
    }
    if (py && a->collider.shape==HENKA_PHYSICS_SHAPE_PLANE)
    {
        *supported=true;
        henka_result r=physics_ccd_plane(b,a,&y,duration,hit,fraction,contact);
        if (r==HENKA_SUCCESS && *hit)
        {
            contact->body_a=a->id;contact->body_b=b->id;
            contact->normal=henka_vec3_scale(contact->normal,-1);
        }
        return r;
    }
    if (px && b->collider.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        *supported=true;return physics_ccd_mesh(a,b,&x,duration,policy,triangle_budget,hit,fraction,contact);
    }
    if (py && a->collider.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        *supported=true;
        const henka_result r=physics_ccd_mesh(b,a,&y,duration,policy,triangle_budget,hit,fraction,contact);
        if (r==HENKA_SUCCESS && *hit)
        {
            contact->body_a=a->id;contact->body_b=b->id;
            contact->normal=henka_vec3_scale(contact->normal,-1);
        }
        return r;
    }
    if (px && b->collider.shape==HENKA_PHYSICS_SHAPE_HEIGHTFIELD)
    {
        *supported=true;return physics_ccd_heightfield(a,b,&x,duration,policy,triangle_budget,hit,fraction,contact);
    }
    if (py && a->collider.shape==HENKA_PHYSICS_SHAPE_HEIGHTFIELD)
    {
        *supported=true;
        const henka_result r=physics_ccd_heightfield(b,a,&y,duration,policy,triangle_budget,hit,fraction,contact);
        if (r==HENKA_SUCCESS && *hit)
        {
            contact->body_a=a->id;contact->body_b=b->id;
            contact->normal=henka_vec3_scale(contact->normal,-1);
        }
        return r;
    }
    if (!px || !py) return HENKA_SUCCESS;
    *supported=true;
    double p[3],v[3],e[3],normal[3]={0,0,0};
    for (size_t i=0;i<3U;++i)
    {
        p[i]=y.center[i]-x.center[i];v[i]=(y.velocity[i]-x.velocity[i])*duration;
        e[i]=x.extent[i]+y.extent[i];
    }
    const double radius=x.radius+y.radius;
    const double skin=duration==0?1e-5:0;
    /* Broadphase before the representability check, avoiding work on
     * disjoint pairs. Extremely thin features at excessive coordinate or
     * displacement magnitudes cannot certify TOI in double precision. */
    double enter,leave;
    if (!physics_ccd_slab(p,v,e,radius+skin,&enter,&leave)) return HENKA_SUCCESS;
    double feature=radius>0?radius:fmin(e[0],fmin(e[1],e[2]));
    for (size_t i=0;i<3U;++i)
        if (DBL_EPSILON*fmax(fabs(p[i]),fabs(v[i]))>feature*0.00001)
            return HENKA_ERROR_NUMERIC_RANGE;
    if (!physics_ccd_rounded_fraction(p,v,e,radius+skin,fraction)) return HENKA_SUCCESS;
    /* Existing overlapping pairs use the existing narrowphase manifold.
     * At exact touching or TOI construct the actual support normal. */
    if (*fraction==0)
    {
        const henka_physics_contact_status overlap=henka_physics_detect_contact(a,b,contact);
        if (overlap==HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE) return HENKA_ERROR_NUMERIC_RANGE;
        if (overlap==HENKA_PHYSICS_CONTACT_FOUND) {*hit=true;return HENKA_SUCCESS;}
    }
    double q[3],point[3];
    for (size_t i=0;i<3U;++i)
    {
        q[i]=p[i]+v[i]*(*fraction);
        normal[i]=q[i]-fmax(-e[i],fmin(e[i],q[i]));
    }
    const double length=sqrt(physics_ccd_dot(normal,normal));
    if (length>0)
        for (size_t i=0;i<3U;++i) normal[i]/=length;
    else
    {
        size_t axis=0;
        for (size_t i=1;i<3U;++i)
            if (e[i]-fabs(q[i])<e[axis]-fabs(q[axis])) axis=i;
        normal[axis]=q[axis]<0?-1:1;
    }
    for (size_t i=0;i<3U;++i)
    {
        const double ca=x.center[i]+x.velocity[i]*duration*(*fraction);
        const double cb=y.center[i]+y.velocity[i]*duration*(*fraction);
        const double lo=fmax(ca-x.extent[i],cb-y.extent[i]);
        const double hi=fmin(ca+x.extent[i],cb+y.extent[i]);
        /* Closest feature on A's core, including a common tangential
         * coordinate for overlapping core intervals. */
        point[i]=(lo<=hi?(lo+hi)*0.5:ca+(q[i]<0?-x.extent[i]:x.extent[i]))+
            normal[i]*x.radius;
    }
    *contact=(henka_physics_contact){a->id,b->id,{0,0,0},{0,0,0},0,
        a->collider.is_trigger || b->collider.is_trigger};
    if (!henka_physics_try_vec3(normal[0],normal[1],normal[2],&contact->normal) ||
        !henka_physics_try_vec3(point[0],point[1],point[2],&contact->point))
        return HENKA_ERROR_NUMERIC_RANGE;
    *hit=true;return HENKA_SUCCESS;
}

/* A compound is not a convex hull. Traverse actual child pairs and keep
 * the earliest blocking witness; no contact is generated across empty gaps. */
static henka_result physics_ccd_cast(const henka_physics_body_state* a,const henka_physics_body_state* b,
    double duration,physics_ccd_mesh_policy policy,size_t* budget,
    bool* supported,bool* hit,double* fraction,henka_physics_contact* contact)
{
    const bool ca=a->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND;
    const bool cb=b->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND;
    if (!ca && !cb) return physics_ccd_cast_single(a,b,duration,policy,budget,supported,hit,fraction,contact);
    *hit=false;*supported=true;*fraction=1;
    const size_t na=ca?a->collider.data.compound.count:1U,nb=cb?b->collider.data.compound.count:1U;
    for (size_t i=0;i<na;++i)
    {
        henka_physics_body_state x;
        if (!physics_compound_child(a,i,&x)) return HENKA_ERROR_NUMERIC_RANGE;
        for (size_t k=0;k<nb;++k)
        {
            if (!*budget) return HENKA_ERROR_LIMIT;
            --*budget;
            henka_physics_body_state y;
            if (!physics_compound_child(b,k,&y)) return HENKA_ERROR_NUMERIC_RANGE;
            bool available,found;double f;henka_physics_contact next;
            const henka_result r=physics_ccd_cast_single(&x,&y,duration,policy,budget,&available,&found,&f,&next);
            if (r!=HENKA_SUCCESS) return r;
            if (!available) {*supported=false;*hit=false;return HENKA_SUCCESS;}
            if (!found) continue;
            const henka_vec3 vx=x.type==HENKA_PHYSICS_BODY_STATIC?(henka_vec3){0,0,0}:x.linear_velocity;
            const henka_vec3 vy=y.type==HENKA_PHYSICS_BODY_STATIC?(henka_vec3){0,0,0}:y.linear_velocity;
            const double inward=physics_contact_dot(henka_vec3_subtract(vx,vy),next.normal);
            if (policy==PHYSICS_CCD_MESH_BLOCK && inward<=1e-6) continue;
            if (policy==PHYSICS_CCD_MESH_QUERY && !next.is_trigger && f==0 && next.penetration==0 && inward<=0)
                continue;
            if (!*hit || f<*fraction || (f==*fraction && next.penetration>contact->penetration))
            {
                *hit=true;*fraction=f;*contact=next;
            }
        }
    }
    return HENKA_SUCCESS;
}

#include "physics_angular_ccd.inc"

static bool physics_ccd_pair(const henka_physics_body_record* a,const henka_physics_body_record* b)
{
    return a->active && b->active &&
        (a->state.type!=HENKA_PHYSICS_BODY_STATIC || b->state.type!=HENKA_PHYSICS_BODY_STATIC) &&
        (a->state.collider.mask&b->state.collider.layer)!=0 &&
        (b->state.collider.mask&a->state.collider.layer)!=0;
}

static bool physics_ccd_observe(henka_physics_world* w,henka_physics_contact contact)
{
    for (size_t i=0;i<w->current_pair_count;++i)
        if (henka_physics_pair_matches(w->current_pairs[i].contact,contact)) return true;
    return henka_physics_push_pair(w,contact);
}

static double physics_ccd_inward(const henka_physics_body_state* a,const henka_physics_body_state* b,
    henka_vec3 normal)
{
    /* Static body velocity can be set through the legacy API. It is
     * not a prescribed trajectory and must not affect CCD geometry. */
    const henka_vec3 x=a->type==HENKA_PHYSICS_BODY_STATIC?(henka_vec3){0,0,0}:a->linear_velocity;
    const henka_vec3 y=b->type==HENKA_PHYSICS_BODY_STATIC?(henka_vec3){0,0,0}:b->linear_velocity;
    return ((double)x.x-y.x)*normal.x+((double)x.y-y.y)*normal.y+((double)x.z-y.z)*normal.z;
}

static henka_result physics_sweep_query(const henka_physics_body_record* source,
    const henka_physics_body_record* obstacle,henka_vec3 displacement,bool include_triggers,
    size_t* triangle_budget,henka_physics_sweep_hit* out)
{
    henka_physics_sweep_hit next={0};
    if ((source->state.collider.mask&obstacle->state.collider.layer)==0 ||
        (obstacle->state.collider.mask&source->state.collider.layer)==0 ||
        (!include_triggers && (source->state.collider.is_trigger || obstacle->state.collider.is_trigger)))
    {*out=next;return HENKA_SUCCESS;}
    henka_physics_body_state a=source->state,b=obstacle->state;
    physics_ccd_shape primitive;
    if (a.collider.shape!=HENKA_PHYSICS_SHAPE_ORIENTED_BOX && a.collider.shape!=HENKA_PHYSICS_SHAPE_COMPOUND && !physics_ccd_primitive(&a,&primitive)) return HENKA_ERROR_INVALID_STATE;
    a.type=HENKA_PHYSICS_BODY_KINEMATIC;a.linear_velocity=displacement;
    b.type=HENKA_PHYSICS_BODY_STATIC;b.linear_velocity=(henka_vec3){0,0,0};
    bool supported,hit;double fraction;henka_physics_contact contact;
    henka_result r=physics_ccd_cast(&a,&b,1,PHYSICS_CCD_MESH_QUERY,triangle_budget,&supported,&hit,&fraction,&contact);
    if (r!=HENKA_SUCCESS) return r;
    if (!supported) return HENKA_ERROR_INVALID_STATE;
    if (hit && (contact.is_trigger || fraction>0 || contact.penetration>0 ||
            physics_ccd_inward(&a,&b,contact.normal)>0))
    {
        next.hit=true;next.body=b.id;next.fraction=fraction;
        next.point=contact.point;next.normal=henka_vec3_scale(contact.normal,-1);
        next.penetration=contact.penetration;
    }
    *out=next;return HENKA_SUCCESS;
}

henka_result henka_physics_body_sweep_against(const henka_physics_world* w,
    henka_physics_body_id body,henka_physics_body_id obstacle,henka_vec3 displacement,
    bool include_triggers,henka_physics_sweep_hit* out)
{
    if (!w || !out || body==obstacle || !henka_physics_is_finite_vec3(displacement))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_physics_body_record* a=henka_physics_find_body_const(w,body);
    const henka_physics_body_record* b=henka_physics_find_body_const(w,obstacle);
    if (!a || !b) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t budget=HENKA_PHYSICS_CCD_MAX_TRIANGLE_VISITS;
    return physics_sweep_query(a,b,displacement,include_triggers,&budget,out);
}

henka_result henka_physics_world_sweep_body(const henka_physics_world* w,
    henka_physics_body_id body,henka_vec3 displacement,bool include_triggers,henka_physics_sweep_hit* out)
{
    if (!w || !out || !henka_physics_is_finite_vec3(displacement)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_physics_body_record* a=henka_physics_find_body_const(w,body);
    physics_ccd_shape primitive;
    if (!a) return HENKA_ERROR_INVALID_ARGUMENT;
    if (a->state.collider.shape!=HENKA_PHYSICS_SHAPE_ORIENTED_BOX && a->state.collider.shape!=HENKA_PHYSICS_SHAPE_COMPOUND && !physics_ccd_primitive(&a->state,&primitive)) return HENKA_ERROR_INVALID_STATE;
    henka_physics_sweep_hit best={0};
    size_t budget=HENKA_PHYSICS_CCD_MAX_TRIANGLE_VISITS;
    for (size_t i=0;i<w->body_capacity;++i)
    {
        const henka_physics_body_record* b=&w->bodies[i];
        if (!b->active || b==a) continue;
        henka_physics_sweep_hit next;
        const henka_result r=physics_sweep_query(a,b,displacement,include_triggers,&budget,&next);
        if (r!=HENKA_SUCCESS) return r;
        if (next.hit && (!best.hit || next.fraction<best.fraction ||
            (next.fraction==best.fraction && next.body<best.body))) best=next;
    }
    *out=best;return HENKA_SUCCESS;
}

/* Preserve the actual union of child contacts. Eight deterministic
 * tangent directions retain extremal witnesses when the union is larger
 * than the fixed patch capacity. No artificial hull contact is created. */
typedef struct physics_compound_patch_selection
{
    henka_vec3 points[PHYSICS_PATCH_MAX_POINTS];
    double scores[PHYSICS_PATCH_MAX_POINTS];
    bool present[PHYSICS_PATCH_MAX_POINTS];
} physics_compound_patch_selection;

static bool physics_compound_patch_offer(physics_compound_patch_selection* selection,
    henka_vec3 point,henka_vec3 center,henka_vec3 u,henka_vec3 v)
{
    const double x=((double)point.x-center.x)*u.x+((double)point.y-center.y)*u.y+
        ((double)point.z-center.z)*u.z;
    const double y=((double)point.x-center.x)*v.x+((double)point.y-center.y)*v.y+
        ((double)point.z-center.z)*v.z;
    const double scores[PHYSICS_PATCH_MAX_POINTS]={x,x+y,y,-x+y,-x,-x-y,-y,x-y};
    for (size_t i=0;i<PHYSICS_PATCH_MAX_POINTS;++i)
    {
        if (!isfinite(scores[i])) return false;
        if (!selection->present[i] || scores[i]>selection->scores[i])
        {
            selection->present[i]=true;
            selection->scores[i]=scores[i];
            selection->points[i]=point;
        }
    }
    return true;
}

static henka_result physics_compound_contact_patch(const henka_physics_body_state* a,
    const henka_physics_body_state* b,const henka_physics_contact* contact,size_t* budget,
    physics_contact_patch* out)
{
    out->count=0;
    const size_t na=a->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND?a->collider.data.compound.count:1U;
    const size_t nb=b->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND?b->collider.data.compound.count:1U;
    const henka_vec3 n=contact->normal;
    const henka_vec3 seed=fabsf(n.x)<0.7f?(henka_vec3){1,0,0}:(henka_vec3){0,1,0};
    const henka_vec3 cross=henka_vec3_cross(n,seed);
    const double length=hypot(hypot((double)cross.x,cross.y),cross.z);
    henka_vec3 u;
    if (!(length>0) || !henka_physics_try_scale_vec3(cross,1/length,&u))
        return HENKA_ERROR_NUMERIC_RANGE;
    const henka_vec3 v=henka_vec3_cross(n,u);
    physics_compound_patch_selection selection={0};
    for (size_t i=0;i<na;++i)
    {
        henka_physics_body_state x;
        if (!physics_compound_child(a,i,&x)) return HENKA_ERROR_NUMERIC_RANGE;
        for (size_t j=0;j<nb;++j)
        {
            if (!*budget) return HENKA_ERROR_LIMIT;
            --*budget;
            henka_physics_body_state y;
            if (!physics_compound_child(b,j,&y)) return HENKA_ERROR_NUMERIC_RANGE;
            bool supported,hit;
            double fraction;
            henka_physics_contact witness;
            const henka_result r=physics_ccd_cast_single(&x,&y,0,PHYSICS_CCD_MESH_OBSERVE,
                budget,&supported,&hit,&fraction,&witness);
            if (r!=HENKA_SUCCESS) return r;
            if (!supported || !hit) continue;
            /* A patch has one normal. Contacts with materially different
             * normals need separate manifold groups, not a blended normal. */
            if (physics_contact_dot(n,witness.normal)<0.99999) continue;
            physics_contact_patch local;
            if (!physics_patch_build(&x,&y,&witness,&local)) return HENKA_ERROR_NUMERIC_RANGE;
            if (!local.count)
            {
                local.count=1;
                local.points[0]=witness.point;
            }
            for (size_t k=0;k<local.count;++k)
                if (!physics_compound_patch_offer(&selection,local.points[k],contact->point,u,v))
                    return HENKA_ERROR_NUMERIC_RANGE;
        }
    }
    for (size_t i=0;i<PHYSICS_PATCH_MAX_POINTS;++i)
        if (selection.present[i])
        {
            const henka_vec3 point=selection.points[i];
            const double p[3]={point.x,point.y,point.z};
            if (!physics_patch_add(out,p)) return HENKA_ERROR_NUMERIC_RANGE;
        }
    return HENKA_SUCCESS;
}

static henka_result physics_ccd_resolve(const henka_physics_world* world,henka_physics_body_record* a,henka_physics_body_record* b,
    const henka_physics_contact* contact,size_t* budget)
{
    const bool compound=a->state.collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND ||
        b->state.collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND;
    if (contact->is_trigger || henka_physics_inverse_mass(&a->state)+henka_physics_inverse_mass(&b->state)<=0)
        return HENKA_SUCCESS;
    if (compound)
    {
        physics_contact_patch patch;
        const henka_result r=physics_compound_contact_patch(&a->state,&b->state,contact,budget,&patch);
        if (r!=HENKA_SUCCESS) return r;
        if (patch.count>=2U)
            return physics_patch_solve(&a->state,&b->state,&patch,contact,
                physics_contact_restitution(world,a,b,contact))?
                HENKA_SUCCESS:HENKA_ERROR_NUMERIC_RANGE;
    }
    if (compound || a->state.collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
        b->state.collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX)
        return physics_obb_resolve(world,a,b,contact)?HENKA_SUCCESS:HENKA_ERROR_NUMERIC_RANGE;
    const henka_vec3 va=a->state.linear_velocity,vb=b->state.linear_velocity;
    if (a->state.type==HENKA_PHYSICS_BODY_STATIC) a->state.linear_velocity=(henka_vec3){0,0,0};
    if (b->state.type==HENKA_PHYSICS_BODY_STATIC) b->state.linear_velocity=(henka_vec3){0,0,0};
    const bool ok=henka_physics_resolve_contact(world,a,b,contact);
    if (a->state.type==HENKA_PHYSICS_BODY_STATIC) a->state.linear_velocity=va;
    if (b->state.type==HENKA_PHYSICS_BODY_STATIC) b->state.linear_velocity=vb;
    return ok?HENKA_SUCCESS:HENKA_ERROR_NUMERIC_RANGE;
}

static henka_result physics_coupled_impact_solve(henka_physics_world* world,double dt,
    const henka_physics_contact* impact);

static henka_result physics_solve_impact_batch(henka_physics_world* world,henka_physics_world* scratch_owner,double dt,
    const henka_physics_contact* contacts,size_t count,size_t* budget,bool initial_contact);

/* The interval index accelerates only certified sphere bounds. Every
 * other shape has an unbounded interval and always reaches its existing
 * narrowphase. The index changes enumeration cost, never collision policy. */
typedef struct physics_broadphase_entry
{
    double lower[3],upper[3],subtree_max_x;
    size_t slot;
} physics_broadphase_entry;

typedef struct physics_broadphase
{
    physics_broadphase_entry* entries;
    size_t* slots;
    size_t count;
    double duration;
} physics_broadphase;

typedef struct physics_pair_cursor
{
    const size_t* slots;
    size_t count,position,next_slot,capacity;
} physics_pair_cursor;

static physics_broadphase_entry physics_broadphase_bounds(
    const henka_physics_body_state* body,size_t slot,double duration)
{
    physics_broadphase_entry entry={
        {-DBL_MAX,-DBL_MAX,-DBL_MAX},{DBL_MAX,DBL_MAX,DBL_MAX},DBL_MAX,slot};
    if (body->collider.shape!=HENKA_PHYSICS_SHAPE_SPHERE)
        return entry;

    const henka_vec3 center=henka_physics_collider_center(body);
    const henka_vec3 velocity=body->type==HENKA_PHYSICS_BODY_STATIC?
        (henka_vec3){0,0,0}:body->linear_velocity;
    const double radius=henka_physics_sphere_radius(body);
    if (!henka_physics_is_finite_vec3(center) ||
        !henka_physics_is_finite_vec3(velocity) ||
        !isfinite(radius) || radius<=0.0 ||
        !isfinite(duration) || duration<0.0)
        return entry;

    const double origin[3]={center.x,center.y,center.z};
    const double speed[3]={velocity.x,velocity.y,velocity.z};
    physics_broadphase_entry bounded=entry;
    for (size_t axis=0U;axis<3U;++axis)
    {
        const double motion=speed[axis]*duration;
        const double end=origin[axis]+motion;
        /* Include the existing final-contact skin even for swept bounds.
         * Absolute-magnitude padding covers independent endpoint rounding
         * versus the narrowphase's relative displacement arithmetic. */
        const double pad=radius+1e-5+32.0*DBL_EPSILON*
            (fabs(origin[axis])+fabs(motion)+radius+1e-5)+DBL_MIN;
        const double lo=fmin(origin[axis],end)-pad;
        const double hi=fmax(origin[axis],end)+pad;
        if (!isfinite(lo) || !isfinite(hi) || lo>hi)
            return entry;
        bounded.lower[axis]=lo;
        bounded.upper[axis]=hi;
    }
    bounded.subtree_max_x=bounded.upper[0];
    return bounded;
}

static int physics_broadphase_compare(const void* lhs,const void* rhs)
{
    const physics_broadphase_entry* a=lhs;
    const physics_broadphase_entry* b=rhs;
    if (a->lower[0]<b->lower[0]) return -1;
    if (a->lower[0]>b->lower[0]) return 1;
    return a->slot<b->slot?-1:a->slot>b->slot?1:0;
}

static int physics_broadphase_slot_compare(const void* lhs,const void* rhs)
{
    const size_t a=*(const size_t*)lhs,b=*(const size_t*)rhs;
    return a<b?-1:a>b?1:0;
}

/* A balanced implicit interval tree over the sorted array. Recursion
 * depth is logarithmic in the actual representable active body count. */
static double physics_broadphase_build_max(
    physics_broadphase_entry* entries,size_t start,size_t count)
{
    if (!count) return -DBL_MAX;
    const size_t left=count/2U,mid=start+left;
    const double lo=physics_broadphase_build_max(entries,start,left);
    const double hi=physics_broadphase_build_max(entries,mid+1U,count-left-1U);
    entries[mid].subtree_max_x=fmax(entries[mid].upper[0],fmax(lo,hi));
    return entries[mid].subtree_max_x;
}

static physics_broadphase physics_broadphase_prepare(
    const henka_physics_world* world,henka_physics_world* owner,double duration)
{
    physics_broadphase result={0};
    result.duration=duration;
    /* Use direct traversal for small worlds to avoid sort/setup overhead.
     * 64 is the first measured benchmark workload, not a capacity limit. */
    if (!owner || world->body_count<64U) return result;
    size_t spheres=0U,active=0U;
    for (size_t i=0U;i<world->body_capacity;++i)
        if (world->bodies[i].active)
        {
            ++active;
            if (world->bodies[i].state.collider.shape==HENKA_PHYSICS_SHAPE_SPHERE)
                ++spheres;
        }
    if (active!=world->body_count || spheres<2U) return result;

    /* One checked reusable allocation, linear in actual active bodies.
     * Entry alignment includes size_t, so the trailing slot array is
     * correctly aligned. Allocation failure simply retains direct traversal. */
    if (!henka_physics_reserve(&owner->broadphase_scratch,
        sizeof(physics_broadphase_entry)+sizeof(size_t),
        &owner->broadphase_scratch_capacity,active))
        return result;
    result.entries=owner->broadphase_scratch;
    result.slots=(size_t*)(result.entries+owner->broadphase_scratch_capacity);
    for (size_t i=0U;i<world->body_capacity;++i)
        if (world->bodies[i].active)
            result.entries[result.count++]=physics_broadphase_bounds(
                &world->bodies[i].state,i,duration);
    qsort(result.entries,result.count,sizeof(*result.entries),physics_broadphase_compare);
    (void)physics_broadphase_build_max(result.entries,0U,result.count);
    return result;
}

static void physics_broadphase_query(const physics_broadphase* index,
    const physics_broadphase_entry* query,size_t start,size_t count,size_t* found)
{
    if (!count) return;
    const size_t left=count/2U,mid=start+left;
    const physics_broadphase_entry* node=&index->entries[mid];
    if (index->entries[start].lower[0]>query->upper[0] ||
        node->subtree_max_x<query->lower[0])
        return;
    physics_broadphase_query(index,query,start,left,found);
    if (node->slot>query->slot &&
        node->lower[0]<=query->upper[0] && node->upper[0]>=query->lower[0] &&
        node->lower[1]<=query->upper[1] && node->upper[1]>=query->lower[1] &&
        node->lower[2]<=query->upper[2] && node->upper[2]>=query->lower[2])
        index->slots[(*found)++]=node->slot;
    physics_broadphase_query(index,query,mid+1U,count-left-1U,found);
}

static physics_pair_cursor physics_pair_cursor_begin(
    const henka_physics_world* world,const physics_broadphase* broadphase,size_t slot)
{
    physics_pair_cursor cursor={NULL,0U,0U,slot+1U,world->body_capacity};
    if (broadphase->entries)
    {
        const physics_broadphase_entry query=physics_broadphase_bounds(
            &world->bodies[slot].state,slot,broadphase->duration);
        physics_broadphase_query(broadphase,&query,0U,broadphase->count,&cursor.count);
        /* Restore canonical slot order for exact tie, event and solver
         * ordering. Never allocate an all-pairs list in dense worlds. */
        if (cursor.count>1U)
            qsort(broadphase->slots,cursor.count,sizeof(size_t),physics_broadphase_slot_compare);
        cursor.slots=broadphase->slots;
    }
    return cursor;
}

static size_t physics_pair_cursor_next(physics_pair_cursor* cursor)
{
    if (cursor->slots)
        return cursor->position<cursor->count?
            cursor->slots[cursor->position++]:cursor->capacity;
    return cursor->next_slot<cursor->capacity?cursor->next_slot++:cursor->capacity;
}

static henka_result physics_ccd_move(henka_physics_world* w,henka_physics_world* scratch_owner,double remaining,size_t* triangle_budget)
{
    const double dt=remaining;
    size_t angular_budget=HENKA_PHYSICS_ANGULAR_MAX_INTERVALS;
    bool observe_nonblocking=false;
    size_t sphere_count=0,stalled=0,impact_limit=HENKA_PHYSICS_CCD_MAX_IMPACTS;

    /* Body types and trigger flags are invariant during this candidate.
     * Without either a trigger or a kinematic body, every eligible pair
     * has a dynamic endpoint and belongs to the blocking traversal. */
    for (size_t index=0U;index<w->body_capacity;++index)
    {
        const henka_physics_body_record* body=&w->bodies[index];
        if (body->active && (body->state.collider.is_trigger ||
            body->state.type==HENKA_PHYSICS_BODY_KINEMATIC))
            observe_nonblocking=true;
        if(body->active && body->state.type==HENKA_PHYSICS_BODY_DYNAMIC &&
            !body->state.collider.is_trigger && body->state.collider.shape==HENKA_PHYSICS_SHAPE_SPHERE)
            ++sphere_count;
    }
    /* Preserve the established single-body cost guard, but budget
     * legitimate sequential impacts per actual dynamic sphere. A dense
     * rack's time-separated collisions cannot share a single 32-batch
     * allowance. Growth is linear in the live workload, with the same
     * independent surface-visit budget and unchanged failure atomicity.
     * Any sequence unable to reduce remaining time still has the old
     * bounded stagnation guard. */
    if(sphere_count>1U &&
        !henka_checked_size_multiply(sphere_count,HENKA_PHYSICS_CCD_MAX_IMPACTS,&impact_limit))
        return HENKA_ERROR_LIMIT;
    for (size_t impact=0;remaining>0;++impact)
    {
        if (impact>=impact_limit || stalled>=HENKA_PHYSICS_CCD_MAX_IMPACTS)
            return HENKA_ERROR_LIMIT;
        double travel=remaining;
        henka_physics_contact* earliest=scratch_owner->ccd_impact_scratch;
        size_t count=0;
        /* Rebuild after every resolved impact, since velocities and poses
         * can change. The shorter observation segment is a subset. */
        const physics_broadphase broadphase=physics_broadphase_prepare(w,scratch_owner,remaining);
        for (size_t i=0;i<w->body_capacity;++i)
        {
            if (!w->bodies[i].active) continue;
            physics_pair_cursor cursor=physics_pair_cursor_begin(w,&broadphase,i);
            for (size_t j=physics_pair_cursor_next(&cursor);j<w->body_capacity;
                 j=physics_pair_cursor_next(&cursor))
            {
                const henka_physics_body_record* a=&w->bodies[i],*b=&w->bodies[j];
                if (!physics_ccd_pair(a,b) || a->state.collider.is_trigger || b->state.collider.is_trigger ||
                    (a->state.type!=HENKA_PHYSICS_BODY_DYNAMIC && b->state.type!=HENKA_PHYSICS_BODY_DYNAMIC)) continue;
                bool supported,hit;double f;henka_physics_contact contact;
                const bool angular=w->angular_collision &&
                    (physics_angular_changes_geometry(&a->state) || physics_angular_changes_geometry(&b->state));
                const henka_result r=angular?
                    physics_angular_cast(&a->state,&b->state,remaining,true,triangle_budget,&angular_budget,&supported,&hit,&f,&contact):
                    physics_ccd_cast(&a->state,&b->state,remaining,PHYSICS_CCD_MESH_BLOCK,triangle_budget,&supported,&hit,&f,&contact);
                if (r!=HENKA_SUCCESS) return r;
                if (angular && !supported) return HENKA_ERROR_INVALID_STATE;
                if (!supported || !hit) continue;
                if (angular)
                {
                    double inward;
                    if (!physics_angular_inward(&a->state,&b->state,remaining*f,&contact,&inward))
                        return HENKA_ERROR_NUMERIC_RANGE;
                    /* Only a pair already observed in this candidate can
                     * take the post-impact separating proof. Initial or
                     * unresolved grazing contacts retain the old refusal. */
                    if (inward<=1e-6)
                    {
                        bool observed=false;
                        for (size_t pair=0;pair<w->current_pair_count;++pair)
                            if (henka_physics_pair_matches(w->current_pairs[pair].contact,contact))
                            {observed=true;break;}
                        if (observed && physics_angular_separating_after_impact(
                            &a->state,&b->state,contact.normal,remaining)) continue;
                        return HENKA_ERROR_LIMIT;
                    }
                }
                else if (physics_ccd_inward(&a->state,&b->state,contact.normal)<=1e-6) continue;
                const double time=f*remaining;
                if (!isfinite(time) || time<0 || time>remaining) return HENKA_ERROR_NUMERIC_RANGE;
                if (!count || time<travel)
                {
                    travel=time;count=0;
                }
                /* Exact time ties only. Later contacts are never solved
                 * early merely because their times are numerically close. */
                if (time==travel)
                {
                    size_t required;
                    if (!henka_checked_size_add(count,1U,&required) ||
                        !henka_physics_reserve(
                            (void**)&scratch_owner->ccd_impact_scratch,
                            sizeof(*scratch_owner->ccd_impact_scratch),
                            &scratch_owner->ccd_impact_scratch_capacity,
                            required))
                        return HENKA_ERROR_OUT_OF_MEMORY;
                    earliest=scratch_owner->ccd_impact_scratch;
                    earliest[count++]=contact;
                }
            }
        }
        /* Observe nonblocking swept contacts only along the segment that
         * will actually be traversed, not through the eventual blocker. */
        if (observe_nonblocking)
        {
            for (size_t i=0;i<w->body_capacity;++i)
            {
                if (!w->bodies[i].active) continue;
                physics_pair_cursor cursor=physics_pair_cursor_begin(w,&broadphase,i);
                for (size_t j=physics_pair_cursor_next(&cursor);j<w->body_capacity;
                     j=physics_pair_cursor_next(&cursor))
                {
                    const henka_physics_body_record* a=&w->bodies[i],*b=&w->bodies[j];
                    if (!physics_ccd_pair(a,b) ||
                        (!a->state.collider.is_trigger && !b->state.collider.is_trigger &&
                         (a->state.type==HENKA_PHYSICS_BODY_DYNAMIC || b->state.type==HENKA_PHYSICS_BODY_DYNAMIC))) continue;
                    bool supported,hit;double f;henka_physics_contact contact;
                    const bool angular=w->angular_collision &&
                        (physics_angular_changes_geometry(&a->state) || physics_angular_changes_geometry(&b->state));
                    const henka_result r=angular?
                        physics_angular_cast(&a->state,&b->state,travel,false,triangle_budget,&angular_budget,&supported,&hit,&f,&contact):
                        physics_ccd_cast(&a->state,&b->state,travel,PHYSICS_CCD_MESH_OBSERVE,triangle_budget,&supported,&hit,&f,&contact);
                    if (r!=HENKA_SUCCESS) return r;
                    if (angular && !supported) return HENKA_ERROR_INVALID_STATE;
                    if (supported && hit && !physics_ccd_observe(w,contact)) return HENKA_ERROR_OUT_OF_MEMORY;
                }
            }
        }
        for (size_t i=0;i<w->body_capacity;++i)
        {
            henka_physics_body_record* body=&w->bodies[i];
            if (!body->active || body->state.type==HENKA_PHYSICS_BODY_STATIC) continue;
            if (w->angular_collision)
            {
                henka_physics_body_state pose;
                if (!physics_angular_pose(&body->state,travel,&pose)) return HENKA_ERROR_NUMERIC_RANGE;
                body->state.transform=pose.transform;
            }
            else if (!henka_physics_try_add_scaled_vec3(body->state.transform.position,body->state.linear_velocity,
                    travel,&body->state.transform.position)) return HENKA_ERROR_NUMERIC_RANGE;
            if (!henka_physics_body_candidate_valid(body)) return HENKA_ERROR_NUMERIC_RANGE;
        }
        if (!count) return HENKA_SUCCESS;
        for (size_t i=0;i<count;++i)
            if (!physics_ccd_observe(w,earliest[i])) return HENKA_ERROR_OUT_OF_MEMORY;
        const bool initial_contact=impact==0U && travel==0;
        /* Only the first zero-time impact batch may seed the next tick.
         * Later impacts can change its support load or geometry. */
        if (!initial_contact) physics_warm_clear(w);
        const henka_result solved=physics_solve_impact_batch(w,scratch_owner,dt,earliest,count,triangle_budget,initial_contact);
        if (solved!=HENKA_SUCCESS) return solved;
        const double next=remaining-travel;
        stalled=next<remaining?0U:stalled+1U;
        remaining=next;
    }
    return HENKA_SUCCESS;
}

#include "physics_character_traversal.inc"

static bool henka_physics_emit_events(henka_physics_world* world)
{
    size_t current_index;
    size_t previous_index;
    for (current_index = 0U; current_index < world->current_pair_count; ++current_index)
    {
        bool existed = false;
        henka_physics_contact current = world->current_pairs[current_index].contact;
        for (previous_index = 0U; previous_index < world->previous_pair_count; ++previous_index)
        {
            if (henka_physics_pair_matches(current, world->previous_pairs[previous_index].contact))
            {
                existed = true;
                break;
            }
        }
        if (!henka_physics_push_event(
                world,
                current.is_trigger ?
                    (existed ? HENKA_PHYSICS_EVENT_TRIGGER_STAY : HENKA_PHYSICS_EVENT_TRIGGER_ENTER) :
                    (existed ? HENKA_PHYSICS_EVENT_COLLISION_STAY : HENKA_PHYSICS_EVENT_COLLISION_ENTER),
                current))
        {
            return false;
        }
    }
    for (previous_index = 0U; previous_index < world->previous_pair_count; ++previous_index)
    {
        bool still_exists = false;
        henka_physics_contact previous = world->previous_pairs[previous_index].contact;
        for (current_index = 0U; current_index < world->current_pair_count; ++current_index)
        {
            if (henka_physics_pair_matches(previous, world->current_pairs[current_index].contact))
            {
                still_exists = true;
                break;
            }
        }
        if (!still_exists && !henka_physics_push_event(
                world,
                previous.is_trigger ? HENKA_PHYSICS_EVENT_TRIGGER_EXIT : HENKA_PHYSICS_EVENT_COLLISION_EXIT,
                previous))
        {
            return false;
        }
    }
    if (!henka_physics_reserve((void**)&world->previous_pairs, sizeof(*world->previous_pairs), &world->previous_pair_capacity, world->current_pair_count))
    {
        return false;
    }
    if (world->current_pair_count > 0U)
    {
        memcpy(world->previous_pairs, world->current_pairs, sizeof(*world->current_pairs) * world->current_pair_count);
    }
    world->previous_pair_count = world->current_pair_count;
    return true;
}

static void henka_physics_release_candidate(henka_physics_world* candidate)
{
    size_t index;
    if (candidate == NULL)
    {
        return;
    }
    for (index = 0U; index < candidate->body_capacity; ++index)
    {
        henka_physics_release_body_owned_data(&candidate->bodies[index]);
    }
    henka_free(candidate->bodies);
    henka_free(candidate->contacts);
    henka_free(candidate->current_pairs);
    henka_free(candidate->previous_pairs);
    henka_free(candidate->events);
    physics_warm_clear(candidate);
    candidate->bodies = NULL;
    candidate->contacts = NULL;
    candidate->current_pairs = NULL;
    candidate->previous_pairs = NULL;
    candidate->events = NULL;
}

static henka_result henka_physics_prepare_candidate(
    const henka_physics_world* world,
    bool preserve_events,
    henka_physics_world* candidate)
{
    size_t allocation_size;

    if (world == NULL || candidate == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *candidate = *world;
    candidate->warm_source=world->warm_cache;
    candidate->warm_source_count=world->warm_count;
    candidate->warm_cache=NULL;
    candidate->warm_count=0;
    candidate->solver_stats=(henka_physics_contact_solver_stats){0};
    candidate->bodies = NULL;
    candidate->contacts = NULL;
    candidate->contact_count = 0U;
    candidate->contact_capacity = 0U;
    candidate->current_pairs = NULL;
    candidate->current_pair_count = 0U;
    candidate->current_pair_capacity = 0U;
    candidate->previous_pairs = NULL;
    candidate->previous_pair_count = 0U;
    candidate->previous_pair_capacity = 0U;
    candidate->events = NULL;
    candidate->event_count = 0U;
    candidate->event_capacity = 0U;
    candidate->global_contact_scratch = NULL;
    candidate->global_contact_scratch_capacity = 0U;
    candidate->ccd_traversal_scratch = NULL;
    candidate->ccd_traversal_scratch_capacity = 0U;
    candidate->ccd_impact_scratch = NULL;
    candidate->ccd_impact_scratch_capacity = 0U;
    candidate->contact_group_scratch = NULL;
    candidate->contact_group_scratch_capacity = 0U;
    candidate->warm_match_scratch = NULL;
    candidate->warm_match_scratch_capacity = 0U;
    candidate->broadphase_scratch = NULL;
    candidate->broadphase_scratch_capacity = 0U;

    if (world->body_capacity > 0U)
    {
        if (!henka_checked_size_multiply(
                world->body_capacity,
                sizeof(*world->bodies),
                &allocation_size))
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        candidate->bodies = henka_malloc(allocation_size);
        if (candidate->bodies == NULL)
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        memcpy(candidate->bodies, world->bodies, allocation_size);
        /* No candidate owns a borrowed pointer, even if a later allocation
         * fails before the remaining records have been copied. */
        for (size_t index=0U;index<world->body_capacity;++index)
        {
            candidate->bodies[index].owned_heightfield_heights_millimeters=NULL;
            candidate->bodies[index].owned_triangle_mesh_vertices=NULL;
            candidate->bodies[index].owned_triangle_mesh_indices=NULL;
        }
        for (size_t index = 0U; index < world->body_capacity; ++index)
        {
            henka_physics_body_record* body = &candidate->bodies[index];
            size_t bytes;
            henka_result copy_result;
            if (!body->active)
            {
                continue;
            }
            if (body->state.collider.shape == HENKA_PHYSICS_SHAPE_HEIGHTFIELD)
            {
                if (!henka_checked_size_multiply(
                        body->owned_heightfield_sample_count,
                        sizeof(int32_t),
                        &bytes))
                {
                    henka_physics_release_candidate(candidate);
                    return HENKA_ERROR_OUT_OF_MEMORY;
                }
                body->owned_heightfield_heights_millimeters = henka_malloc(bytes);
                if (body->owned_heightfield_heights_millimeters == NULL)
                {
                    henka_physics_release_candidate(candidate);
                    return HENKA_ERROR_OUT_OF_MEMORY;
                }
                memcpy(
                    body->owned_heightfield_heights_millimeters,
                    world->bodies[index].owned_heightfield_heights_millimeters,
                    bytes);
                body->state.collider.data.heightfield.heights_millimeters =
                    body->owned_heightfield_heights_millimeters;
                continue;
            }
            if (body->state.collider.shape != HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
            {
                continue;
            }
            copy_result = henka_physics_copy_triangle_mesh(
                &body->state.collider,
                &body->owned_triangle_mesh_vertices,
                &body->owned_triangle_mesh_indices,
                &body->owned_triangle_mesh_vertex_count,
                &body->owned_triangle_mesh_index_count);
            if (copy_result != HENKA_SUCCESS)
            {
                henka_physics_release_candidate(candidate);
                return copy_result;
            }
            body->state.collider.data.triangle_mesh.vertices =
                body->owned_triangle_mesh_vertices;
            body->state.collider.data.triangle_mesh.indices =
                body->owned_triangle_mesh_indices;
        }
    }

    if (world->previous_pair_count > 0U)
    {
        if (!henka_physics_reserve(
                (void**)&candidate->previous_pairs,
                sizeof(*candidate->previous_pairs),
                &candidate->previous_pair_capacity,
                world->previous_pair_count))
        {
            henka_physics_release_candidate(candidate);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        memcpy(
            candidate->previous_pairs,
            world->previous_pairs,
            sizeof(*candidate->previous_pairs) * world->previous_pair_count);
        candidate->previous_pair_count = world->previous_pair_count;
    }

    if (preserve_events && world->event_count > 0U)
    {
        if (!henka_physics_reserve(
                (void**)&candidate->events,
                sizeof(*candidate->events),
                &candidate->event_capacity,
                world->event_count))
        {
            henka_physics_release_candidate(candidate);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        memcpy(
            candidate->events,
            world->events,
            sizeof(*candidate->events) * world->event_count);
        candidate->event_count = world->event_count;
    }

    return HENKA_SUCCESS;
}

#include "physics_joints.inc"

/* Keep the pre-existing restricted shape policy for capsules/AABBs.
 * Full-rotation shapes share the same physical inverse inertia used by
 * the native constraint rows. */
static bool physics_body_has_full_rotational_inertia(const henka_physics_body_state* body)
{
    return body->collider.shape==HENKA_PHYSICS_SHAPE_SPHERE ||
        body->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
        body->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND;
}

static bool physics_body_torque_acceleration(const henka_physics_body_state* body,
    henka_vec3 torque,henka_vec3* out)
{
    if (physics_body_has_full_rotational_inertia(body))
        return physics_joint_inverse_inertia(body,torque,out);
    return henka_physics_try_scale_vec3(torque,henka_physics_inverse_mass(body),out);
}


/* Contact and hard-joint velocity projections share the final candidate
 * poses. Never repeat spring integration, restitution, positional
 * correction or event publication in these convergence passes. */
static henka_result physics_project_contact_velocity(henka_physics_world* world,
    const henka_physics_contact* contact)
{
    if (contact->is_trigger) return HENKA_SUCCESS;
    henka_physics_body_record* first=henka_physics_find_body(world,contact->body_a);
    henka_physics_body_record* second=henka_physics_find_body(world,contact->body_b);
    if (!first || !second || !henka_physics_contact_valid(contact))
        return HENKA_ERROR_INVALID_STATE;
    henka_physics_body_state* a=&first->state;
    henka_physics_body_state* b=&second->state;
    const double ma=henka_physics_inverse_mass(a),mb=henka_physics_inverse_mass(b);
    if (ma+mb<=0) return HENKA_SUCCESS;
    const bool angular=a->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
        b->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
        a->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND ||
        b->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND;
    const henka_vec3 n=contact->normal;
    if (angular)
    {
        const henka_vec3 ra=henka_vec3_subtract(contact->point,henka_physics_collider_center(a));
        const henka_vec3 rb=henka_vec3_subtract(contact->point,henka_physics_collider_center(b));
        const double speed=physics_contact_dot(henka_vec3_subtract(
            physics_contact_velocity(b,rb),physics_contact_velocity(a,ra)),n);
        if (!isfinite(speed)) return HENKA_ERROR_NUMERIC_RANGE;
        if (speed< -1e-6)
        {
            double impulse;
            if (!physics_obb_impulse(a,b,ra,rb,n,-speed,DBL_MAX,&impulse))
                return HENKA_ERROR_NUMERIC_RANGE;
        }
    }
    else
    {
        const double inward=physics_ccd_inward(a,b,n);
        if (!isfinite(inward)) return HENKA_ERROR_NUMERIC_RANGE;
        if (inward>1e-6)
        {
            const double impulse=inward/(ma+mb);
            henka_vec3 va,vb;
            if (!henka_physics_try_add_scaled_vec3(a->linear_velocity,n,-impulse*ma,&va) ||
                !henka_physics_try_add_scaled_vec3(b->linear_velocity,n,impulse*mb,&vb))
                return HENKA_ERROR_NUMERIC_RANGE;
            a->linear_velocity=va;
            b->linear_velocity=vb;
        }
    }
    return henka_physics_body_candidate_valid(first) && henka_physics_body_candidate_valid(second)?
        HENKA_SUCCESS:HENKA_ERROR_NUMERIC_RANGE;
}

static henka_result physics_coupled_contact_rows(henka_physics_world* world,double dt,
    const henka_physics_contact* contacts,size_t count,bool include_position_bias)
{
    if (!world->joint_count) return HENKA_SUCCESS;
    bool solid=false;
    for (size_t i=0;i<count;++i)
        if (!contacts[i].is_trigger) {solid=true;break;}
    if (!solid) return HENKA_SUCCESS;
    /* Only constraints witnessed at the current candidate pose participate.
     * Never replay earlier swept observations as persistent contacts. */
    for (unsigned iteration=0;iteration<HENKA_PHYSICS_JOINT_ITERATIONS;++iteration)
    {
        for (size_t i=0;i<world->joint_count;++i)
        {
            const henka_physics_joint_state* joint=&world->joints[i];
            if (joint->desc.type==HENKA_PHYSICS_JOINT_SPRING) continue;
            const henka_result r=physics_joint_rows(world,joint,dt,include_position_bias);
            if (r!=HENKA_SUCCESS) return r;
        }
        for (size_t i=0;i<count;++i)
        {
            const henka_result r=physics_project_contact_velocity(world,&contacts[i]);
            if (r!=HENKA_SUCCESS) return r;
        }
    }
    for (size_t i=0;i<world->body_capacity;++i)
        if (world->bodies[i].active && !henka_physics_body_candidate_valid(&world->bodies[i]))
            return HENKA_ERROR_NUMERIC_RANGE;
    return HENKA_SUCCESS;
}

/* Propagate the blocking impulse through hard joints before moving the
 * remaining portion of the tick. Do not repeat restitution, integrate
 * springs again, or publish an additional event. Any subsequent blocker
 * is discovered by the ordinary CCD loop at the updated velocities. */
static henka_result physics_coupled_impact_solve(henka_physics_world* world,double dt,
    const henka_physics_contact* impact)
{
    return physics_coupled_contact_rows(world,dt,impact,1U,true);
}

static henka_result physics_coupled_velocity_solve(henka_physics_world* world,double dt)
{
    return physics_coupled_contact_rows(world,dt,world->contacts,world->contact_count,false);
}

#include "physics_global_contacts.inc"

static henka_result henka_physics_simulate_candidate(
    henka_physics_world* world,
    henka_physics_world* scratch_owner,
    float delta_seconds)
{
    size_t index;
    size_t other_index;
    for (index = 0U; index < world->body_capacity; ++index)
    {
        henka_physics_body_record* body = &world->bodies[index];
        double inverse_mass;
        if (!body->active)
        {
            continue;
        }
        if (!henka_physics_body_candidate_valid(body))
        {
            return HENKA_ERROR_NUMERIC_RANGE;
        }
        body->state.colliding = false;
        body->state.grounded = false;
        inverse_mass = (double)henka_physics_inverse_mass(&body->state);
        if (body->state.type == HENKA_PHYSICS_BODY_DYNAMIC)
        {
            henka_vec3 acceleration;
            henka_vec3 angular_acceleration;
            henka_vec3 velocity;
            double linear_factor = 1.0 -
                (double)body->state.material.linear_damping *
                    (double)delta_seconds;
            double angular_factor = 1.0 -
                (double)body->state.material.angular_damping *
                    (double)delta_seconds;
            linear_factor = fmax(0.0, fmin(1.0, linear_factor));
            angular_factor = fmax(0.0, fmin(1.0, angular_factor));
            if (!physics_body_torque_acceleration(&body->state,body->torque,&angular_acceleration))
                return HENKA_ERROR_NUMERIC_RANGE;
            if (!henka_physics_try_vec3(
                    (double)world->gravity.x + (double)body->force.x * inverse_mass,
                    (double)world->gravity.y + (double)body->force.y * inverse_mass,
                    (double)world->gravity.z + (double)body->force.z * inverse_mass,
                    &acceleration) ||
                !henka_physics_try_add_scaled_vec3(
                    body->state.linear_velocity,
                    acceleration,
                    (double)delta_seconds,
                    &velocity) ||
                !henka_physics_try_vec3(
                    (double)velocity.x * linear_factor + body->traversal.carry_x * (1.0 - linear_factor),
                    (double)velocity.y * linear_factor,
                    (double)velocity.z * linear_factor + body->traversal.carry_z * (1.0 - linear_factor),
                    &body->state.linear_velocity) ||
                !henka_physics_try_add_scaled_vec3(
                    body->state.angular_velocity,
                    angular_acceleration,
                    (double)delta_seconds,
                    &velocity) ||
                !henka_physics_try_scale_vec3(
                    velocity,
                    angular_factor,
                    &body->state.angular_velocity))
            {
                return HENKA_ERROR_NUMERIC_RANGE;
            }
        }
    }
    if (world->joint_count)
    {
        const henka_result result=physics_joint_solve(world,delta_seconds);
        if (result!=HENKA_SUCCESS) return result;
    }
    for (index=0U;index<world->body_capacity;++index)
    {
        henka_physics_body_record* body=&world->bodies[index];
        if (!body->active) continue;
        if (body->state.type == HENKA_PHYSICS_BODY_DYNAMIC || body->state.type == HENKA_PHYSICS_BODY_KINEMATIC)
        {
            double angular_speed;
            double angular_delta;
            if (world->angular_collision &&
                ((body->state.collider.shape==HENKA_PHYSICS_SHAPE_BOX &&
                  physics_angular_length(body->state.angular_velocity)>0) ||
                 (body->state.collider.shape==HENKA_PHYSICS_SHAPE_CAPSULE &&
                  (body->state.angular_velocity.x!=0 || body->state.angular_velocity.z!=0))))
                return HENKA_ERROR_INVALID_STATE;
            if (!world->continuous_collision && !henka_physics_try_add_scaled_vec3(
                    body->state.transform.position,
                    body->state.linear_velocity,
                    (double)delta_seconds,
                    &body->state.transform.position))
            {
                return HENKA_ERROR_NUMERIC_RANGE;
            }
            angular_speed = hypot(
                hypot(
                    (double)body->state.angular_velocity.x,
                    (double)body->state.angular_velocity.y),
                (double)body->state.angular_velocity.z);
            angular_delta = angular_speed * (double)delta_seconds;
            if (!henka_physics_double_fits_float(angular_speed) ||
                !henka_physics_double_fits_float(angular_delta))
            {
                return HENKA_ERROR_NUMERIC_RANGE;
            }
            if (!world->angular_collision && angular_speed > 0.0001)
            {
                henka_vec3 axis;
                henka_quat delta_rotation;
                henka_quat rotation;
                if (!henka_physics_try_scale_vec3(
                        body->state.angular_velocity,
                        1.0 / angular_speed,
                        &axis))
                {
                    return HENKA_ERROR_NUMERIC_RANGE;
                }
                delta_rotation = henka_quat_from_axis_angle(
                    axis,
                    (float)angular_delta);
                if (!henka_physics_quaternion_valid(delta_rotation))
                {
                    return HENKA_ERROR_NUMERIC_RANGE;
                }
                rotation = henka_quat_multiply(
                    delta_rotation,
                    body->state.transform.rotation);
                if (!henka_physics_quaternion_valid(rotation))
                {
                    return HENKA_ERROR_NUMERIC_RANGE;
                }
                body->state.transform.rotation = rotation;
            }
        }
        body->force = (henka_vec3){0.0f, 0.0f, 0.0f};
        body->torque = (henka_vec3){0.0f, 0.0f, 0.0f};
        if (!henka_physics_body_candidate_valid(body))
        {
            return HENKA_ERROR_NUMERIC_RANGE;
        }
    }
    world->contact_count = 0U;
    world->current_pair_count = 0U;
    size_t triangle_budget=HENKA_PHYSICS_CCD_MAX_TRIANGLE_VISITS;
    const bool global_contacts=physics_global_contacts_enabled(world);
    if (world->continuous_collision)
    {
        physics_traversal_tick* traversal=NULL;
        size_t traversal_bytes=0U;
        if (world->body_capacity>0U)
        {
            if (scratch_owner==NULL) return HENKA_ERROR_INVALID_ARGUMENT;
            if (!henka_checked_size_multiply(
                    world->body_capacity,
                    sizeof(*traversal),
                    &traversal_bytes))
            {
                return HENKA_ERROR_OUT_OF_MEMORY;
            }
            if (!henka_physics_reserve(
                    (void**)&scratch_owner->ccd_traversal_scratch,
                    sizeof(*scratch_owner->ccd_traversal_scratch),
                    &scratch_owner->ccd_traversal_scratch_capacity,
                    world->body_capacity))
            {
                return HENKA_ERROR_OUT_OF_MEMORY;
            }
            traversal=(physics_traversal_tick*)scratch_owner->ccd_traversal_scratch;
            memset(traversal,0,traversal_bytes);
        }
        henka_result result=physics_traversal_begin(world,delta_seconds,&triangle_budget,traversal);
        if (result!=HENKA_SUCCESS) return result;
        result=physics_ccd_move(world,scratch_owner,delta_seconds,&triangle_budget);
        if (result!=HENKA_SUCCESS) return result;
        result=physics_traversal_end(world,&triangle_budget,traversal);
        if (result!=HENKA_SUCCESS) return result;
    }
    physics_broadphase broadphase=physics_broadphase_prepare(world,scratch_owner,0.0);
    for (index = 0U; index < world->body_capacity; ++index)
    {
        henka_physics_body_record* a = &world->bodies[index];
        if (!a->active)
        {
            continue;
        }
        physics_pair_cursor cursor=physics_pair_cursor_begin(world,&broadphase,index);
        for (other_index=physics_pair_cursor_next(&cursor);other_index<world->body_capacity;
             other_index=physics_pair_cursor_next(&cursor))
        {
            henka_physics_body_record* b = &world->bodies[other_index];
            henka_physics_contact contact={0};
            henka_physics_contact_status contact_status;
            if (!b->active || (a->state.type == HENKA_PHYSICS_BODY_STATIC && b->state.type == HENKA_PHYSICS_BODY_STATIC) ||
                (a->state.collider.mask & b->state.collider.layer) == 0U ||
                (b->state.collider.mask & a->state.collider.layer) == 0U)
            {
                continue;
            }
            /* Read current poses: a previous legacy contact response
             * can change either body's position during this traversal. */
            if (physics_sphere_pair_axis_clear(&a->state,&b->state,0.0,1e-5))
                continue;

            /* In continuous mode the heightfield cast is also the final
             * support authority, so CCD and resting contacts agree at
             * bilinear cell boundaries and on individual box probes. */
            const bool oriented=a->state.collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
                b->state.collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
                a->state.collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND || b->state.collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND;
            if (oriented || (world->continuous_collision &&
                (a->state.collider.shape==HENKA_PHYSICS_SHAPE_HEIGHTFIELD ||
                 b->state.collider.shape==HENKA_PHYSICS_SHAPE_HEIGHTFIELD)))
                contact_status=HENKA_PHYSICS_CONTACT_NONE;
            else contact_status = henka_physics_detect_contact(
                &a->state,
                &b->state,
                &contact);
            if (contact_status == HENKA_PHYSICS_CONTACT_NUMERIC_FAILURE)
            {
                return HENKA_ERROR_NUMERIC_RANGE;
            }
            if ((oriented || world->continuous_collision) && contact_status==HENKA_PHYSICS_CONTACT_NONE)
            {
                bool supported,hit;double fraction;
                const henka_result r=physics_ccd_cast(&a->state,&b->state,0,PHYSICS_CCD_MESH_OBSERVE,&triangle_budget,&supported,&hit,&fraction,&contact);
                if (r!=HENKA_SUCCESS) return r;
                if (supported && hit) contact_status=HENKA_PHYSICS_CONTACT_FOUND;
            }
            if (contact_status == HENKA_PHYSICS_CONTACT_FOUND)
            {
                if (!henka_physics_push_contact(world, contact) ||
                    !(world->continuous_collision?physics_ccd_observe(world,contact):henka_physics_push_pair(world,contact)))
                {
                    return HENKA_ERROR_OUT_OF_MEMORY;
                }
                a->state.colliding = true;
                b->state.colliding = true;
                if (!contact.is_trigger)
                {
                    if (contact.normal.y < -0.5f && a->state.type == HENKA_PHYSICS_BODY_DYNAMIC)
                    {
                        a->state.grounded = true;
                    }
                    if (contact.normal.y > 0.5f && b->state.type == HENKA_PHYSICS_BODY_DYNAMIC)
                    {
                        b->state.grounded = true;
                    }
                    /* Advanced worlds collect all final-pose constraints
                     * before any final response mutates a body. Legacy
                     * primitive-only worlds keep their established path. */
                    if (!global_contacts)
                    {
                        const henka_result resolved=(oriented || world->continuous_collision)?
                            physics_ccd_resolve(world,a,b,&contact,&triangle_budget):
                            (henka_physics_resolve_contact(world,a,b,&contact)?HENKA_SUCCESS:HENKA_ERROR_NUMERIC_RANGE);
                        if (resolved!=HENKA_SUCCESS) return resolved;
                        /* Legacy response can change a pose and create a
                         * later contact not present in the initial index.
                         * Resume exact direct traversal after this pair. */
                        broadphase.entries=NULL;
                        cursor.slots=NULL;
                        cursor.next_slot=other_index+1U;
                    }
                    if (!henka_physics_body_candidate_valid(a) ||
                        !henka_physics_body_candidate_valid(b))
                    {
                        return HENKA_ERROR_NUMERIC_RANGE;
                    }
                }
            }
        }
    }
    {
        const henka_result coupled=global_contacts?
            physics_global_contacts_solve(world,scratch_owner,delta_seconds,&triangle_budget):
            physics_coupled_velocity_solve(world,delta_seconds);
        if (coupled!=HENKA_SUCCESS) return coupled;
    }
    {
        const henka_result corrected=physics_joint_correct_supported_distance_positions(world,delta_seconds);
        if (corrected!=HENKA_SUCCESS) return corrected;
    }
    for (index=0;index<world->body_capacity;++index)
        world->bodies[index].traversal=(henka_physics_traversal_request){0};
    if (!henka_physics_emit_events(world))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    return HENKA_SUCCESS;
}

static void henka_physics_commit_candidate(
    henka_physics_world* world,
    henka_physics_world* candidate)
{
    henka_physics_body_record* old_bodies;
    henka_physics_contact* old_contacts;
    henka_physics_pair* old_current_pairs;
    henka_physics_event* old_events;
    henka_physics_pair* old_previous_pairs;
    size_t old_body_capacity;
    size_t index;

    old_bodies = world->bodies;
    old_body_capacity = world->body_capacity;
    old_contacts = world->contacts;
    old_current_pairs = world->current_pairs;
    old_previous_pairs = world->previous_pairs;
    old_events = world->events;

    world->bodies = candidate->bodies;
    world->body_capacity = candidate->body_capacity;
    world->contacts = candidate->contacts;
    world->contact_count = candidate->contact_count;
    world->contact_capacity = candidate->contact_capacity;
    world->current_pairs = candidate->current_pairs;
    world->current_pair_count = candidate->current_pair_count;
    world->current_pair_capacity = candidate->current_pair_capacity;
    world->previous_pairs = candidate->previous_pairs;
    world->previous_pair_count = candidate->previous_pair_count;
    world->previous_pair_capacity = candidate->previous_pair_capacity;
    world->events = candidate->events;
    world->event_count = candidate->event_count;
    world->event_capacity = candidate->event_capacity;
    physics_warm_clear(world);
    world->warm_cache=candidate->warm_cache;
    world->warm_count=candidate->warm_count;
    world->solver_stats=candidate->solver_stats;
    candidate->warm_cache=NULL;
    candidate->warm_count=0;
    candidate->warm_source=NULL;
    candidate->warm_source_count=0;

    candidate->bodies = NULL;
    candidate->contacts = NULL;
    candidate->current_pairs = NULL;
    candidate->previous_pairs = NULL;
    candidate->events = NULL;

    for (index = 0U; index < old_body_capacity; ++index)
    {
        henka_physics_release_body_owned_data(&old_bodies[index]);
    }
    henka_free(old_bodies);
    henka_free(old_contacts);
    henka_free(old_current_pairs);
    henka_free(old_previous_pairs);
    henka_free(old_events);
}

static bool physics_drive_has_body(const henka_physics_kinematic_drive* drives,size_t count,
    henka_physics_body_id body)
{
    for (size_t i=0;i<count;++i)
        if (drives[i].body==body) return true;
    return false;
}

static henka_result physics_drive_validate(const henka_physics_world* world,
    const henka_physics_kinematic_drive* drives,size_t count)
{
    if (!world || (count&&!drives) || count>world->body_count) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i)
    {
        const henka_physics_body_record* body=henka_physics_find_body_const(world,drives[i].body);
        if (!body || body->state.type!=HENKA_PHYSICS_BODY_KINEMATIC ||
            !henka_physics_is_finite_vec3(drives[i].linear_velocity) ||
            !henka_physics_is_finite_vec3(drives[i].angular_velocity) ||
            physics_drive_has_body(drives,i,drives[i].body))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

/* Match the ordinary velocity setters' warm invalidation, but only on
 * the private candidate. A failed tick must not invalidate live history.
 * Preserve all unaffected warm pairs in their existing order. */
static henka_result physics_drive_stage(henka_physics_world* candidate,
    const henka_physics_kinematic_drive* drives,size_t count,physics_warm_pair** filtered)
{
    *filtered=NULL;
    if (!count) return HENKA_SUCCESS;
    for (size_t i=0;i<count;++i)
    {
        henka_physics_body_record* body=henka_physics_find_body(candidate,drives[i].body);
        body->state.linear_velocity=drives[i].linear_velocity;
        body->state.angular_velocity=drives[i].angular_velocity;
        body->traversal=(henka_physics_traversal_request){0};
    }
    size_t retained=0;
    for (size_t i=0;i<candidate->warm_source_count;++i)
    {
        const physics_warm_pair* pair=&candidate->warm_source[i];
        if (!physics_drive_has_body(drives,count,pair->a)&&!physics_drive_has_body(drives,count,pair->b))
            ++retained;
    }
    if (retained==candidate->warm_source_count) return HENKA_SUCCESS;
    if (retained)
    {
        size_t bytes;
        if (!henka_checked_size_multiply(retained,sizeof(**filtered),&bytes))
            return HENKA_ERROR_OUT_OF_MEMORY;
        *filtered=henka_malloc(bytes);
        if (!*filtered) return HENKA_ERROR_OUT_OF_MEMORY;
        size_t write=0;
        for (size_t i=0;i<candidate->warm_source_count;++i)
        {
            const physics_warm_pair* pair=&candidate->warm_source[i];
            if (!physics_drive_has_body(drives,count,pair->a)&&!physics_drive_has_body(drives,count,pair->b))
                (*filtered)[write++]=*pair;
        }
    }
    candidate->warm_source=*filtered;
    candidate->warm_source_count=retained;
    return HENKA_SUCCESS;
}

static henka_result henka_physics_substep(
    henka_physics_world* world,
    float delta_seconds,
    bool preserve_events,
    const henka_physics_kinematic_drive* drives,size_t drive_count)
{
    henka_physics_world candidate;
    henka_result result;

    memset(&candidate, 0, sizeof(candidate));
    result = henka_physics_prepare_candidate(
        world,
        preserve_events,
        &candidate);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    physics_warm_pair* filtered=NULL;
    result=physics_drive_stage(&candidate,drives,drive_count,&filtered);
    if (result==HENKA_SUCCESS)
        result = henka_physics_simulate_candidate(&candidate,world,delta_seconds);
    henka_free(filtered);
    candidate.warm_source=NULL;
    candidate.warm_source_count=0;
    if (result != HENKA_SUCCESS)
    {
        henka_physics_release_candidate(&candidate);
        return result;
    }

    result = henka_physics_sync_scene_transforms(&candidate, false);
    if (result != HENKA_SUCCESS)
    {
        henka_physics_release_candidate(&candidate);
        return result;
    }

    henka_physics_commit_candidate(world, &candidate);
    return HENKA_SUCCESS;
}

henka_physics_material henka_physics_material_default(void)
{
    return (henka_physics_material){0.1f, 0.6f, 0.45f, 0.05f, 0.05f};
}

henka_physics_collider_desc henka_physics_collider_sphere(float radius)
{
    henka_physics_collider_desc collider = {0};
    collider.shape = HENKA_PHYSICS_SHAPE_SPHERE;
    collider.data.sphere.radius = radius;
    collider.layer = 1U;
    collider.mask = HENKA_PHYSICS_ALL_LAYERS;
    return collider;
}

henka_physics_collider_desc henka_physics_collider_capsule(
    float radius,
    float half_height)
{
    henka_physics_collider_desc collider = {0};
    collider.shape = HENKA_PHYSICS_SHAPE_CAPSULE;
    collider.data.capsule.radius = radius;
    collider.data.capsule.half_height = half_height;
    collider.layer = 1U;
    collider.mask = HENKA_PHYSICS_ALL_LAYERS;
    return collider;
}

henka_physics_collider_desc henka_physics_collider_box(henka_vec3 half_extents)
{
    henka_physics_collider_desc collider = {0};
    collider.shape = HENKA_PHYSICS_SHAPE_BOX;
    collider.data.box.half_extents = half_extents;
    collider.layer = 1U;
    collider.mask = HENKA_PHYSICS_ALL_LAYERS;
    return collider;
}

henka_physics_collider_desc henka_physics_collider_oriented_box(henka_vec3 half_extents)
{
    henka_physics_collider_desc collider=henka_physics_collider_box(half_extents);
    collider.shape=HENKA_PHYSICS_SHAPE_ORIENTED_BOX;
    return collider;
}

henka_result henka_physics_collider_validate(henka_physics_collider_desc collider,henka_transform transform)
{
    if (!henka_physics_transform_valid(transform) || !henka_physics_collider_valid(collider))
        return HENKA_ERROR_INVALID_ARGUMENT;
    transform.rotation=henka_quat_normalize(transform.rotation);
    return henka_physics_geometry_valid(transform,collider)?HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_physics_collider_compound(const henka_physics_compound_part* parts,size_t count,
    henka_physics_collider_desc* out)
{
    if (!parts || !out || !count || count>HENKA_PHYSICS_MAX_COMPOUND_PARTS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_physics_collider_desc next={0};
    next.shape=HENKA_PHYSICS_SHAPE_COMPOUND;next.layer=1U;next.mask=HENKA_PHYSICS_ALL_LAYERS;
    next.data.compound.count=(uint32_t)count;
    memcpy(next.data.compound.parts,parts,count*sizeof(*parts));
    if (!physics_compound_valid(&next)) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=next;return HENKA_SUCCESS;
}

henka_physics_collider_desc henka_physics_collider_plane(henka_vec3 normal, float offset)
{
    henka_physics_collider_desc collider = {0};
    collider.shape = HENKA_PHYSICS_SHAPE_PLANE;
    collider.data.plane.normal = henka_vec3_normalize(normal);
    collider.data.plane.offset = offset;
    collider.layer = 1U;
    collider.mask = HENKA_PHYSICS_ALL_LAYERS;
    return collider;
}

henka_physics_collider_desc henka_physics_collider_heightfield(
    uint32_t samples_x,
    uint32_t samples_z,
    float cell_spacing,
    int32_t* heights_millimeters,
    henka_vec3 origin)
{
    henka_physics_collider_desc collider = {0};
    collider.shape = HENKA_PHYSICS_SHAPE_HEIGHTFIELD;
    collider.data.heightfield.samples_x = samples_x;
    collider.data.heightfield.samples_z = samples_z;
    collider.data.heightfield.cell_spacing = cell_spacing;
    collider.data.heightfield.heights_millimeters = heights_millimeters;
    collider.data.heightfield.origin = origin;
    collider.layer = 1U;
    collider.mask = HENKA_PHYSICS_ALL_LAYERS;
    return collider;
}

henka_physics_collider_desc henka_physics_collider_triangle_mesh(
    const henka_vec3* vertices,
    uint32_t vertex_count,
    const uint32_t* indices,
    uint32_t index_count)
{
    henka_physics_collider_desc collider = {0};
    collider.shape = HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
    collider.data.triangle_mesh.vertices = vertices;
    collider.data.triangle_mesh.vertex_count = vertex_count;
    collider.data.triangle_mesh.indices = indices;
    collider.data.triangle_mesh.index_count = index_count;
    collider.layer = 1U;
    collider.mask = HENKA_PHYSICS_ALL_LAYERS;
    return collider;
}

henka_result henka_physics_world_create(henka_physics_world** out_world)
{
    henka_physics_world* world;

    if (out_world == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_world = NULL;
    world = henka_calloc(1U, sizeof(*world));
    if (world == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    world->gravity = (henka_vec3){0.0f, -9.81f, 0.0f};
    world->fixed_timestep = 1.0f / 60.0f;
    world->next_body_id = 1U;
    world->next_joint_id = 1U;
    *out_world = world;
    return HENKA_SUCCESS;
}

void henka_physics_world_destroy(henka_physics_world* world)
{
    size_t index;
    if (world == NULL)
    {
        return;
    }
    for (index = 0U; index < world->body_capacity; ++index)
    {
        if (world->bodies[index].scene_link_registered)
        {
            henka_scene* linked_scene = world->bodies[index].state.linked_scene;
            world->bodies[index].scene_link_registered = false;
            henka_scene_release_physics_link(linked_scene);
        }
        henka_physics_release_body_owned_data(&world->bodies[index]);
    }
    henka_free(world->bodies);
    henka_free(world->contacts);
    henka_free(world->current_pairs);
    henka_free(world->previous_pairs);
    henka_free(world->events);
    henka_free(world->global_contact_scratch);
    henka_free(world->ccd_traversal_scratch);
    physics_warm_clear(world);
    henka_free(world->ccd_impact_scratch);
    henka_free(world->contact_group_scratch);
    henka_free(world->warm_match_scratch);
    henka_free(world->broadphase_scratch);
    henka_free(world);
}

henka_result henka_physics_world_set_gravity(henka_physics_world* world, henka_vec3 gravity)
{
    if (world == NULL || !henka_physics_is_finite_vec3(gravity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    physics_warm_clear(world);
    world->gravity = gravity;
    return HENKA_SUCCESS;
}

henka_vec3 henka_physics_world_get_gravity(const henka_physics_world* world)
{
    return world != NULL ? world->gravity : (henka_vec3){0.0f, 0.0f, 0.0f};
}

henka_result henka_physics_world_set_fixed_timestep(henka_physics_world* world, float fixed_timestep)
{
    if (world == NULL || !isfinite(fixed_timestep) || fixed_timestep <= 0.0f || fixed_timestep > 1.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    physics_warm_clear(world);
    world->fixed_timestep = fixed_timestep;
    world->accumulator = 0.0f;
    return HENKA_SUCCESS;
}

float henka_physics_world_get_fixed_timestep(const henka_physics_world* world)
{
    return world != NULL ? world->fixed_timestep : 0.0f;
}

size_t henka_physics_world_get_body_count(const henka_physics_world* world)
{
    return world != NULL ? world->body_count : 0U;
}

henka_result henka_physics_body_create(
    henka_physics_world* world,
    const henka_physics_body_desc* desc,
    henka_physics_body_id* out_body)
{
    henka_physics_body_record* body;
    henka_transform normalized_transform;
    int32_t* heightfield_copy = NULL;
    size_t heightfield_sample_count = 0U;
    size_t heightfield_bytes = 0U;
    henka_vec3* triangle_mesh_vertices = NULL;
    uint32_t* triangle_mesh_indices = NULL;
    size_t triangle_mesh_vertex_count = 0U;
    size_t triangle_mesh_index_count = 0U;
    size_t index;
    size_t old_capacity;
    size_t required;
    henka_result scene_link_result;

    if (out_body == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_body = HENKA_INVALID_PHYSICS_BODY_ID;
    if (world == NULL || desc == NULL ||
        !henka_physics_transform_valid(desc->transform))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    normalized_transform = desc->transform;
    normalized_transform.rotation = henka_quat_normalize(
        normalized_transform.rotation);
    if (desc->type < HENKA_PHYSICS_BODY_STATIC || desc->type > HENKA_PHYSICS_BODY_KINEMATIC ||
        !henka_physics_is_finite_vec3(desc->linear_velocity) ||
        !henka_physics_is_finite_vec3(desc->angular_velocity) || !henka_physics_material_valid(desc->material) ||
        !henka_physics_collider_valid(desc->collider) ||
        !henka_physics_geometry_valid(normalized_transform, desc->collider) ||
        ((desc->collider.shape == HENKA_PHYSICS_SHAPE_PLANE ||
            desc->collider.shape == HENKA_PHYSICS_SHAPE_HEIGHTFIELD ||
            desc->collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH) &&
            desc->type != HENKA_PHYSICS_BODY_STATIC) ||
        (desc->type == HENKA_PHYSICS_BODY_DYNAMIC &&
            (!isfinite(desc->mass) || desc->mass <= 0.0f || !isfinite(1.0f / desc->mass))) ||
        world->next_body_id == UINT32_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < world->body_capacity; ++index)
    {
        if (!world->bodies[index].active)
        {
            break;
        }
    }

    old_capacity = world->body_capacity;
    if (index == world->body_capacity)
    {
        if (!henka_checked_size_add(world->body_capacity, 1U, &required) ||
            !henka_physics_reserve(
                (void**)&world->bodies,
                sizeof(*world->bodies),
                &world->body_capacity,
                required))
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
    }

    if (world->body_capacity > old_capacity)
    {
        size_t new_record_count;
        size_t new_record_bytes;

        new_record_count = world->body_capacity - old_capacity;
        if (!henka_checked_size_multiply(new_record_count, sizeof(*world->bodies), &new_record_bytes))
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }

        memset(&world->bodies[old_capacity], 0, new_record_bytes);
    }

    body = &world->bodies[index];
    if (desc->collider.shape == HENKA_PHYSICS_SHAPE_HEIGHTFIELD)
    {
        if (!henka_physics_heightfield_dimensions_valid(
                &desc->collider,
                &heightfield_sample_count) ||
            !henka_checked_size_multiply(
                heightfield_sample_count,
                sizeof(int32_t),
                &heightfield_bytes))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        heightfield_copy = henka_malloc(heightfield_bytes);
        if (heightfield_copy == NULL)
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        memcpy(
            heightfield_copy,
            desc->collider.data.heightfield.heights_millimeters,
            heightfield_bytes);
    }
    else if (desc->collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        scene_link_result = henka_physics_copy_triangle_mesh(
            &desc->collider,
            &triangle_mesh_vertices,
            &triangle_mesh_indices,
            &triangle_mesh_vertex_count,
            &triangle_mesh_index_count);
        if (scene_link_result != HENKA_SUCCESS)
        {
            return scene_link_result;
        }
    }
    scene_link_result = HENKA_SUCCESS;
    if (desc->linked_scene != NULL)
    {
        scene_link_result = henka_scene_acquire_physics_link(desc->linked_scene);
        if (scene_link_result != HENKA_SUCCESS)
        {
            henka_free(heightfield_copy);
            henka_free(triangle_mesh_vertices);
            henka_free(triangle_mesh_indices);
            return scene_link_result;
        }
    }
    scene_link_result = henka_physics_sync_scene_transform(
        desc->linked_scene,
        desc->linked_entity,
        normalized_transform);
    if (scene_link_result != HENKA_SUCCESS)
    {
        henka_scene_release_physics_link(desc->linked_scene);
        henka_free(heightfield_copy);
        henka_free(triangle_mesh_vertices);
        henka_free(triangle_mesh_indices);
        return scene_link_result;
    }

    memset(body, 0, sizeof(*body));
    body->active = true;
    body->state.id = world->next_body_id;
    ++world->next_body_id;
    body->state.type = desc->type;
    body->state.transform = normalized_transform;
    body->state.initial_transform = normalized_transform;
    body->state.mass = desc->type == HENKA_PHYSICS_BODY_DYNAMIC ? desc->mass : 0.0f;
    body->state.linear_velocity = desc->linear_velocity;
    body->state.angular_velocity = desc->angular_velocity;
    body->state.material = desc->material;
    body->state.collider = desc->collider;
    body->owned_heightfield_heights_millimeters = heightfield_copy;
    body->owned_heightfield_sample_count = heightfield_sample_count;
    body->owned_triangle_mesh_vertices = triangle_mesh_vertices;
    body->owned_triangle_mesh_indices = triangle_mesh_indices;
    body->owned_triangle_mesh_vertex_count = triangle_mesh_vertex_count;
    body->owned_triangle_mesh_index_count = triangle_mesh_index_count;
    if (heightfield_copy != NULL)
    {
        body->state.collider.data.heightfield.heights_millimeters = heightfield_copy;
    }
    if (triangle_mesh_vertices != NULL)
    {
        body->state.collider.data.triangle_mesh.vertices = triangle_mesh_vertices;
        body->state.collider.data.triangle_mesh.indices = triangle_mesh_indices;
    }
    body->scene_link_registered = desc->linked_scene != NULL;
    body->state.linked_scene = desc->linked_scene;
    body->state.linked_entity = desc->linked_entity;
    ++world->body_count;
    *out_body = body->state.id;
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_destroy(henka_physics_world* world, henka_physics_body_id body)
{
    size_t affected_pair_count;
    size_t index;
    size_t read_index;
    henka_physics_body_record* record;
    size_t required_event_count;
    size_t write_index;

    record = henka_physics_find_body(world, body);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    affected_pair_count = 0U;
    for (index = 0U; index < world->current_pair_count; ++index)
    {
        if (henka_physics_contact_involves_body(
                world->current_pairs[index].contact,
                body))
        {
            ++affected_pair_count;
        }
    }
    if (!henka_checked_size_add(
            world->event_count,
            affected_pair_count,
            &required_event_count) ||
        !henka_physics_reserve(
            (void**)&world->events,
            sizeof(*world->events),
            &world->event_capacity,
            required_event_count))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    for (index = 0U; index < world->body_capacity; ++index)
    {
        henka_physics_body_record* survivor;
        bool affected;

        survivor = &world->bodies[index];
        if (!survivor->active || survivor == record)
        {
            continue;
        }

        affected = false;
        for (read_index = 0U;
            read_index < world->contact_count;
            ++read_index)
        {
            if (henka_physics_contact_involves_pair(
                    world->contacts[read_index],
                    body,
                    survivor->state.id))
            {
                affected = true;
                break;
            }
        }
        if (!affected)
        {
            continue;
        }

        survivor->state.colliding = false;
        survivor->state.grounded = false;
        for (read_index = 0U;
            read_index < world->contact_count;
            ++read_index)
        {
            henka_physics_contact contact;

            contact = world->contacts[read_index];
            if (henka_physics_contact_involves_body(contact, body))
            {
                continue;
            }
            if (contact.body_a == survivor->state.id)
            {
                survivor->state.colliding = true;
                if (!contact.is_trigger &&
                    contact.normal.y < -0.5f &&
                    survivor->state.type == HENKA_PHYSICS_BODY_DYNAMIC)
                {
                    survivor->state.grounded = true;
                }
            }
            else if (contact.body_b == survivor->state.id)
            {
                survivor->state.colliding = true;
                if (!contact.is_trigger &&
                    contact.normal.y > 0.5f &&
                    survivor->state.type == HENKA_PHYSICS_BODY_DYNAMIC)
                {
                    survivor->state.grounded = true;
                }
            }
        }
    }

    write_index = 0U;
    for (read_index = 0U; read_index < world->contact_count; ++read_index)
    {
        if (!henka_physics_contact_involves_body(
                world->contacts[read_index],
                body))
        {
            world->contacts[write_index] = world->contacts[read_index];
            ++write_index;
        }
    }
    world->contact_count = write_index;

    write_index = 0U;
    for (read_index = 0U;
        read_index < world->current_pair_count;
        ++read_index)
    {
        henka_physics_contact contact;

        contact = world->current_pairs[read_index].contact;
        if (henka_physics_contact_involves_body(contact, body))
        {
            world->events[world->event_count] = (henka_physics_event){
                contact.is_trigger ?
                    HENKA_PHYSICS_EVENT_TRIGGER_EXIT :
                    HENKA_PHYSICS_EVENT_COLLISION_EXIT,
                contact};
            ++world->event_count;
        }
        else
        {
            world->current_pairs[write_index] =
                world->current_pairs[read_index];
            ++write_index;
        }
    }
    world->current_pair_count = write_index;

    write_index = 0U;
    for (read_index = 0U;
        read_index < world->previous_pair_count;
        ++read_index)
    {
        if (!henka_physics_contact_involves_body(
                world->previous_pairs[read_index].contact,
                body))
        {
            world->previous_pairs[write_index] =
                world->previous_pairs[read_index];
            ++write_index;
        }
    }
    world->previous_pair_count = write_index;

    if (record->scene_link_registered)
    {
        henka_scene* linked_scene = record->state.linked_scene;
        record->scene_link_registered = false;
        henka_scene_release_physics_link(linked_scene);
    }
    henka_physics_release_body_owned_data(record);
    physics_joint_remove_incident(world,body);
    physics_warm_invalidate_body(world,body);
    memset(record, 0, sizeof(*record));
    --world->body_count;
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_get_state(
    const henka_physics_world* world,
    henka_physics_body_id body,
    henka_physics_body_state* out_state)
{
    const henka_physics_body_record* record;

    if (out_state == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_state = (henka_physics_body_state){0};
    out_state->id = HENKA_INVALID_PHYSICS_BODY_ID;
    record = henka_physics_find_body_const(world, body);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_state = record->state;
    if (record->scene_link_registered && henka_scene_is_destroyed(record->state.linked_scene))
    {
        out_state->linked_scene = NULL;
        out_state->linked_entity = HENKA_INVALID_ENTITY;
    }
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_set_transform(henka_physics_world* world, henka_physics_body_id body, henka_transform transform, bool clear_velocity)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    henka_result scene_result;
    if (record == NULL || !henka_physics_transform_valid(transform))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    transform.rotation = henka_quat_normalize(transform.rotation);
    if (!henka_physics_geometry_valid(transform, record->state.collider))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    scene_result = henka_physics_sync_scene_transform(
        record->state.linked_scene,
        record->state.linked_entity,
        transform);
    if (scene_result != HENKA_SUCCESS)
    {
        return scene_result;
    }
    record->state.transform = transform;
    record->traversal=(henka_physics_traversal_request){0};
    if (clear_velocity)
    {
        record->state.linear_velocity = (henka_vec3){0.0f, 0.0f, 0.0f};
        record->state.angular_velocity = (henka_vec3){0.0f, 0.0f, 0.0f};
    }
    physics_warm_invalidate_body(world,body);
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_sync_from_scene(
    henka_physics_world* world,
    henka_physics_body_id body,
    bool clear_velocity)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    henka_transform transform;

    if (record == NULL || !henka_physics_scene_link_is_live(record) ||
        henka_scene_get_entity_world_transform(
            record->state.linked_scene,
            record->state.linked_entity,
            &transform) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    transform.rotation = henka_quat_normalize(transform.rotation);
    if (!henka_physics_transform_valid(transform) ||
        !henka_physics_geometry_valid(transform, record->state.collider))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record->state.transform = transform;
    record->traversal=(henka_physics_traversal_request){0};
    if (clear_velocity)
    {
        record->state.linear_velocity = (henka_vec3){0.0f, 0.0f, 0.0f};
        record->state.angular_velocity = (henka_vec3){0.0f, 0.0f, 0.0f};
    }
    physics_warm_invalidate_body(world,body);
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_set_type(henka_physics_world* world, henka_physics_body_id body, henka_physics_body_type type)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    if (record == NULL || type < HENKA_PHYSICS_BODY_STATIC || type > HENKA_PHYSICS_BODY_KINEMATIC ||
        ((record->state.collider.shape == HENKA_PHYSICS_SHAPE_PLANE ||
            record->state.collider.shape == HENKA_PHYSICS_SHAPE_HEIGHTFIELD ||
            record->state.collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH) &&
            type != HENKA_PHYSICS_BODY_STATIC))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (type!=HENKA_PHYSICS_BODY_DYNAMIC)
        for (size_t i=0;i<world->joint_count;++i)
        {
            const henka_physics_joint_desc* j=&world->joints[i].desc;
            if (j->body_a!=body && j->body_b!=body) continue;
            const henka_physics_body_record* other=henka_physics_find_body_const(world,j->body_a==body?j->body_b:j->body_a);
            if (!other || other->state.type!=HENKA_PHYSICS_BODY_DYNAMIC) return HENKA_ERROR_INVALID_STATE;
        }
    record->state.type = type;
    record->traversal=(henka_physics_traversal_request){0};
    if (type != HENKA_PHYSICS_BODY_DYNAMIC)
    {
        record->state.mass = 0.0f;
    }
    else if (record->state.mass <= 0.0f)
    {
        record->state.mass = 1.0f;
    }
    physics_warm_invalidate_body(world,body);
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_set_collider(henka_physics_world* world, henka_physics_body_id body, henka_physics_collider_desc collider)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    int32_t* heightfield_copy = NULL;
    henka_vec3* triangle_mesh_vertices = NULL;
    uint32_t* triangle_mesh_indices = NULL;
    size_t sample_count = 0U;
    size_t bytes = 0U;
    size_t triangle_mesh_vertex_count = 0U;
    size_t triangle_mesh_index_count = 0U;
    henka_result copy_result;
    if (record == NULL ||
        !henka_physics_collider_valid(collider) ||
        !henka_physics_geometry_valid(record->state.transform, collider) ||
        !henka_physics_geometry_valid(record->state.initial_transform, collider) ||
        ((collider.shape == HENKA_PHYSICS_SHAPE_PLANE ||
            collider.shape == HENKA_PHYSICS_SHAPE_HEIGHTFIELD ||
            collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH) &&
            record->state.type != HENKA_PHYSICS_BODY_STATIC))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (collider.shape == HENKA_PHYSICS_SHAPE_HEIGHTFIELD)
    {
        if (!henka_physics_heightfield_dimensions_valid(&collider, &sample_count) ||
            !henka_checked_size_multiply(sample_count, sizeof(int32_t), &bytes))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        heightfield_copy = henka_malloc(bytes);
        if (heightfield_copy == NULL)
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        memcpy(heightfield_copy, collider.data.heightfield.heights_millimeters, bytes);
    }
    else if (collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        copy_result = henka_physics_copy_triangle_mesh(
            &collider,
            &triangle_mesh_vertices,
            &triangle_mesh_indices,
            &triangle_mesh_vertex_count,
            &triangle_mesh_index_count);
        if (copy_result != HENKA_SUCCESS)
        {
            return copy_result;
        }
    }
    henka_physics_release_body_owned_data(record);
    record->state.collider = collider;
    record->traversal=(henka_physics_traversal_request){0};
    record->owned_heightfield_heights_millimeters = heightfield_copy;
    record->owned_heightfield_sample_count = sample_count;
    record->owned_triangle_mesh_vertices = triangle_mesh_vertices;
    record->owned_triangle_mesh_indices = triangle_mesh_indices;
    record->owned_triangle_mesh_vertex_count = triangle_mesh_vertex_count;
    record->owned_triangle_mesh_index_count = triangle_mesh_index_count;
    if (heightfield_copy != NULL)
    {
        record->state.collider.data.heightfield.heights_millimeters = heightfield_copy;
    }
    if (triangle_mesh_vertices != NULL)
    {
        record->state.collider.data.triangle_mesh.vertices = triangle_mesh_vertices;
        record->state.collider.data.triangle_mesh.indices = triangle_mesh_indices;
    }
    physics_warm_invalidate_body(world,body);
    return HENKA_SUCCESS;
}

static bool physics_checkpoint_vec3_equal(henka_vec3 a,henka_vec3 b)
{
    return a.x==b.x && a.y==b.y && a.z==b.z;
}

static bool physics_checkpoint_transform_equal(henka_transform a,henka_transform b)
{
    return physics_checkpoint_vec3_equal(a.position,b.position) &&
        physics_checkpoint_vec3_equal(a.scale,b.scale) &&
        a.rotation.x==b.rotation.x && a.rotation.y==b.rotation.y &&
        a.rotation.z==b.rotation.z && a.rotation.w==b.rotation.w;
}

henka_vec3 henka_physics_editor_box_extents(henka_bounds bounds)
{
    /* A planar authored surface has no thickness. Only the editor proxy
     * needs a positive radius. Use float resolution at the local scale. */
    henka_vec3 e = bounds.extents;
    const float span = fmaxf(1.0f, fmaxf(e.x, fmaxf(e.y, e.z)));
    if (e.x == 0.0f) e.x = FLT_EPSILON * fmaxf(span, fabsf(bounds.center.x));
    if (e.y == 0.0f) e.y = FLT_EPSILON * fmaxf(span, fabsf(bounds.center.y));
    if (e.z == 0.0f) e.z = FLT_EPSILON * fmaxf(span, fabsf(bounds.center.z));
    return e;
}

henka_result henka_physics_world_validate_editor_box_checkpoints(
    const henka_physics_world* world,const henka_scene* linked_scene,const henka_scene* prepared_scene,
    const henka_physics_editor_box_checkpoint* entries,size_t count)
{
    if (!world || !linked_scene || !prepared_scene || (count && !entries) || count>world->body_count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i)
    {
        const henka_physics_editor_box_checkpoint* entry=&entries[i];
        const henka_physics_body_record* record=henka_physics_find_body_const(world,entry->body);
        henka_transform transform;
        henka_bounds bounds;
        henka_entity parent=HENKA_INVALID_ENTITY;
        if (!record || !record->scene_link_registered || record->state.linked_scene!=linked_scene ||
            record->state.linked_entity!=entry->entity || record->state.type!=HENKA_PHYSICS_BODY_STATIC ||
            record->state.collider.shape!=HENKA_PHYSICS_SHAPE_BOX ||
            !henka_physics_scene_link_is_live(record) ||
            henka_scene_get_entity_transform(prepared_scene,entry->entity,&transform)!=HENKA_SUCCESS ||
            henka_scene_get_entity_local_bounds(prepared_scene,entry->entity,&bounds)!=HENKA_SUCCESS ||
            henka_scene_get_entity_parent(prepared_scene,entry->entity,&parent)!=HENKA_SUCCESS ||
            parent!=HENKA_INVALID_ENTITY) return HENKA_ERROR_INVALID_STATE;
        if (!physics_checkpoint_transform_equal(transform,entry->transform) ||
            !physics_checkpoint_vec3_equal(bounds.center,entry->bounds.center) ||
            !physics_checkpoint_vec3_equal(bounds.extents,entry->bounds.extents)) return HENKA_ERROR_INVALID_ARGUMENT;
        henka_physics_collider_desc collider=record->state.collider;
        collider.offset=bounds.center;collider.data.box.half_extents=henka_physics_editor_box_extents(bounds);
        if (!henka_physics_transform_valid(transform) || !henka_physics_collider_valid(collider))
            return HENKA_ERROR_INVALID_ARGUMENT;
        transform.rotation=henka_quat_normalize(transform.rotation);
        if (!henka_physics_geometry_valid(transform,collider)) return HENKA_ERROR_NUMERIC_RANGE;
        for (size_t j=0;j<i;++j)
            if (entries[j].body==entry->body || entries[j].entity==entry->entity) return HENKA_ERROR_INVALID_ARGUMENT;
        /* The contact-free editor slice never discards another body's
         * contact/event or constraint history. Richer body transactions
         * need explicit event and joint reconciliation. */
        for (size_t j=0;j<world->joint_count;++j)
            if (world->joints[j].desc.body_a==entry->body || world->joints[j].desc.body_b==entry->body)
                return HENKA_ERROR_INVALID_STATE;
        for (size_t j=0;j<world->contact_count;++j)
            if (henka_physics_contact_involves_body(world->contacts[j],entry->body)) return HENKA_ERROR_INVALID_STATE;
        for (size_t j=0;j<world->current_pair_count;++j)
            if (henka_physics_contact_involves_body(world->current_pairs[j].contact,entry->body)) return HENKA_ERROR_INVALID_STATE;
        for (size_t j=0;j<world->previous_pair_count;++j)
            if (henka_physics_contact_involves_body(world->previous_pairs[j].contact,entry->body)) return HENKA_ERROR_INVALID_STATE;
        for (size_t j=0;j<world->event_count;++j)
            if (henka_physics_contact_involves_body(world->events[j].contact,entry->body)) return HENKA_ERROR_INVALID_STATE;
    }
    /* A linked non-native entity whose transform/bounds change would leave
     * a second, stale physics authority. This slice cannot reset it, so
     * reject before publication rather than alter an unrelated body. */
    if (linked_scene!=prepared_scene)
        for (size_t i=0;i<world->body_capacity;++i)
        {
            const henka_physics_body_record* record=&world->bodies[i];
            if (!record->active || !record->scene_link_registered || record->state.linked_scene!=linked_scene)
                continue;
            bool in_batch=false;
            for (size_t j=0;j<count;++j) if (entries[j].body==record->state.id) {in_batch=true;break;}
            if (in_batch) continue;
            const henka_entity entity=record->state.linked_entity;
            henka_transform before,after;
            if (henka_scene_get_entity_transform(linked_scene,entity,&before)!=HENKA_SUCCESS ||
                henka_scene_get_entity_transform(prepared_scene,entity,&after)!=HENKA_SUCCESS ||
                !physics_checkpoint_transform_equal(before,after) ||
                henka_scene_get_entity_world_transform(linked_scene,entity,&before)!=HENKA_SUCCESS ||
                henka_scene_get_entity_world_transform(prepared_scene,entity,&after)!=HENKA_SUCCESS ||
                !physics_checkpoint_transform_equal(before,after)) return HENKA_ERROR_INVALID_STATE;
            henka_bounds old_bounds,new_bounds;
            const henka_result old_result=henka_scene_get_entity_local_bounds(linked_scene,entity,&old_bounds);
            const henka_result new_result=henka_scene_get_entity_local_bounds(prepared_scene,entity,&new_bounds);
            if ((old_result==HENKA_SUCCESS)!=(new_result==HENKA_SUCCESS) ||
                (old_result==HENKA_SUCCESS && (!physics_checkpoint_vec3_equal(old_bounds.center,new_bounds.center) ||
                !physics_checkpoint_vec3_equal(old_bounds.extents,new_bounds.extents)))) return HENKA_ERROR_INVALID_STATE;
        }
    return HENKA_SUCCESS;
}

henka_result henka_physics_world_apply_editor_box_checkpoints(
    henka_physics_world* world,henka_scene* linked_scene,const henka_physics_editor_box_checkpoint* entries,size_t count)
{
    henka_result result=henka_physics_world_validate_editor_box_checkpoints(world,linked_scene,linked_scene,entries,count);
    if (result!=HENKA_SUCCESS) return result;
    /* This is one synchronous editor operation. The validated static box
     * records cannot disappear during this allocation-free publication. */
    for (size_t i=0;i<count;++i)
    {
        henka_physics_body_record* record=henka_physics_find_body(world,entries[i].body);
        henka_transform transform=entries[i].transform;
        transform.rotation=henka_quat_normalize(transform.rotation);
        record->state.transform=transform;record->state.initial_transform=transform;
        record->state.collider.offset=entries[i].bounds.center;
        record->state.collider.data.box.half_extents=henka_physics_editor_box_extents(entries[i].bounds);
        record->state.linear_velocity=(henka_vec3){0};record->state.angular_velocity=(henka_vec3){0};
        record->state.grounded=false;record->state.colliding=false;
        record->force=(henka_vec3){0};record->torque=(henka_vec3){0};
        record->traversal=(henka_physics_traversal_request){0};
        physics_warm_invalidate_body(world,entries[i].body);
    }
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_set_material(henka_physics_world* world, henka_physics_body_id body, henka_physics_material material)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    if (record == NULL || !henka_physics_material_valid(material))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    record->state.material = material;
    physics_warm_invalidate_body(world,body);
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_set_linear_velocity(henka_physics_world* world, henka_physics_body_id body, henka_vec3 velocity)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    if (record == NULL || !henka_physics_is_finite_vec3(velocity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    record->state.linear_velocity = velocity;
    record->traversal=(henka_physics_traversal_request){0};
    physics_warm_invalidate_body(world,body);
    return HENKA_SUCCESS;
}

henka_result henka_physics_prepare_character_motion(henka_physics_world* world,
    henka_physics_body_id body,henka_vec3 velocity,henka_physics_traversal_request request)
{
    henka_physics_body_record* record=henka_physics_find_body(world,body);
    if (!record || !henka_physics_is_finite_vec3(velocity)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!isfinite(request.carry_x) || !isfinite(request.carry_z)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (request.active)
    {
        if (!world->continuous_collision || record->state.type!=HENKA_PHYSICS_BODY_DYNAMIC ||
            record->state.collider.shape!=HENKA_PHYSICS_SHAPE_CAPSULE || record->state.collider.is_trigger)
            return HENKA_ERROR_INVALID_STATE;
        const double height=2*((double)henka_physics_capsule_radius(&record->state)+
            henka_physics_capsule_half_height(&record->state));
        if (!isfinite(request.step_height) || !isfinite(request.snap_distance) ||
            request.step_height<0 || request.snap_distance<0 || request.step_height>height ||
            request.snap_distance>height || !isfinite(request.slope_cosine) ||
            request.slope_cosine<0 || request.slope_cosine>1 ||
            !henka_physics_is_finite_vec3(request.drive)) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    record->state.linear_velocity=velocity;
    record->traversal=request;
    physics_warm_invalidate_body(world,body);
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_set_angular_velocity(henka_physics_world* world, henka_physics_body_id body, henka_vec3 velocity)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    if (record == NULL || !henka_physics_is_finite_vec3(velocity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    record->state.angular_velocity = velocity;
    physics_warm_invalidate_body(world,body);
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_apply_force(
    henka_physics_world* world,
    henka_physics_body_id body,
    henka_vec3 force)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    henka_vec3 accumulated_force;
    henka_vec3 acceleration;
    float inverse_mass;

    if (record == NULL || !henka_physics_is_finite_vec3(force) ||
        record->state.type != HENKA_PHYSICS_BODY_DYNAMIC ||
        !henka_physics_try_add_vec3(record->force, force, &accumulated_force))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    inverse_mass = henka_physics_inverse_mass(&record->state);
    acceleration = henka_vec3_scale(accumulated_force, inverse_mass);
    if (!henka_physics_is_finite_vec3(acceleration))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record->force = accumulated_force;
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_apply_impulse(
    henka_physics_world* world,
    henka_physics_body_id body,
    henka_vec3 impulse)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    henka_vec3 delta_velocity;
    henka_vec3 next_velocity;
    float inverse_mass;

    if (record == NULL || !henka_physics_is_finite_vec3(impulse) ||
        record->state.type != HENKA_PHYSICS_BODY_DYNAMIC)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    inverse_mass = henka_physics_inverse_mass(&record->state);
    delta_velocity = henka_vec3_scale(impulse, inverse_mass);
    if (!henka_physics_is_finite_vec3(delta_velocity) ||
        !henka_physics_try_add_vec3(record->state.linear_velocity, delta_velocity, &next_velocity))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record->state.linear_velocity = next_velocity;
    physics_warm_invalidate_body(world,body);
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_apply_impulse_at_point(
    henka_physics_world* world,henka_physics_body_id body,
    henka_vec3 impulse,henka_vec3 world_point)
{
    henka_physics_body_record* record=henka_physics_find_body(world,body);
    if (!record || record->state.type!=HENKA_PHYSICS_BODY_DYNAMIC ||
        !physics_body_has_full_rotational_inertia(&record->state) ||
        !henka_physics_is_finite_vec3(impulse) ||
        !henka_physics_is_finite_vec3(world_point))
        return HENKA_ERROR_INVALID_ARGUMENT;

    const henka_vec3 center=henka_physics_collider_center(&record->state);
    if (!henka_physics_is_finite_vec3(center))
        return HENKA_ERROR_NUMERIC_RANGE;
    const double rx=(double)world_point.x-center.x;
    const double ry=(double)world_point.y-center.y;
    const double rz=(double)world_point.z-center.z;
    const double inverse_mass=henka_physics_inverse_mass(&record->state);
    henka_vec3 moment,angular_delta,next_linear,next_angular;
    if (!(inverse_mass>0.0) ||
        !henka_physics_try_vec3(ry*impulse.z-rz*impulse.y,
            rz*impulse.x-rx*impulse.z,rx*impulse.y-ry*impulse.x,&moment) ||
        !physics_joint_inverse_inertia(&record->state,moment,&angular_delta) ||
        !henka_physics_try_add_scaled_vec3(record->state.linear_velocity,
            impulse,inverse_mass,&next_linear) ||
        !henka_physics_try_add_vec3(record->state.angular_velocity,
            angular_delta,&next_angular))
        return HENKA_ERROR_NUMERIC_RANGE;

    /* Commit both velocities only after the complete candidate passed. */
    record->state.linear_velocity=next_linear;
    record->state.angular_velocity=next_angular;
    physics_warm_invalidate_body(world,body);
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_apply_torque(
    henka_physics_world* world,
    henka_physics_body_id body,
    henka_vec3 torque)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    henka_vec3 accumulated_torque;
    henka_vec3 angular_acceleration;

    if (record == NULL || !henka_physics_is_finite_vec3(torque) ||
        record->state.type != HENKA_PHYSICS_BODY_DYNAMIC ||
        !henka_physics_try_add_vec3(record->torque, torque, &accumulated_torque))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!physics_body_torque_acceleration(&record->state,accumulated_torque,&angular_acceleration))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    record->torque = accumulated_torque;
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_clear_velocity(henka_physics_world* world, henka_physics_body_id body)
{
    henka_physics_body_record* record = henka_physics_find_body(world, body);
    if (record == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    record->state.linear_velocity = (henka_vec3){0.0f, 0.0f, 0.0f};
    record->state.angular_velocity = (henka_vec3){0.0f, 0.0f, 0.0f};
    return HENKA_SUCCESS;
}

henka_result henka_physics_world_step(henka_physics_world* world, float delta_seconds)
{
    const unsigned int maximum_substeps = 16U;
    float pending_time;
    unsigned int substeps = 0U;

    if (world == NULL || !isfinite(delta_seconds) || delta_seconds < 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    pending_time = world->accumulator +
        (delta_seconds > 0.25f ? 0.25f : delta_seconds);
    while (pending_time >= world->fixed_timestep &&
        substeps < maximum_substeps)
    {
        henka_result result = henka_physics_substep(
            world,
            world->fixed_timestep,
            substeps > 0U,NULL,0);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }

        pending_time -= world->fixed_timestep;
        world->accumulator = pending_time;
        ++substeps;
    }

    if (substeps == 0U)
    {
        world->event_count = 0U;
        world->accumulator = pending_time;
    }
    else if (substeps == maximum_substeps &&
        pending_time >= world->fixed_timestep)
    {
        world->accumulator = fmodf(
            pending_time,
            world->fixed_timestep);
    }

    return HENKA_SUCCESS;
}

henka_result henka_physics_world_step_fixed(henka_physics_world* world)
{
    if (world == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_physics_substep(
        world,
        world->fixed_timestep,
        false,NULL,0);
}

henka_result henka_physics_world_step_fixed_kinematic_drives(henka_physics_world* world,
    const henka_physics_kinematic_drive* drives,size_t count)
{
    const henka_result result=physics_drive_validate(world,drives,count);
    if (result!=HENKA_SUCCESS) return result;
    return henka_physics_substep(world,world->fixed_timestep,false,drives,count);
}

henka_result henka_physics_world_set_continuous_collision(henka_physics_world* world,bool enabled)
{
    if (!world) return HENKA_ERROR_INVALID_ARGUMENT;
    if (world->continuous_collision!=enabled) physics_warm_clear(world);
    world->continuous_collision=enabled;
    if (!enabled) world->angular_collision=false;
    return HENKA_SUCCESS;
}

bool henka_physics_world_get_continuous_collision(const henka_physics_world* world)
{
    return world && world->continuous_collision;
}

henka_result henka_physics_world_set_angular_collision(henka_physics_world* world,bool enabled)
{
    if (!world) return HENKA_ERROR_INVALID_ARGUMENT;
    if (enabled && !world->continuous_collision) return HENKA_ERROR_INVALID_STATE;
    if (world->angular_collision!=enabled) physics_warm_clear(world);
    world->angular_collision=enabled;
    return HENKA_SUCCESS;
}

bool henka_physics_world_get_angular_collision(const henka_physics_world* world)
{
    return world && world->angular_collision;
}

henka_result henka_physics_world_reset(henka_physics_world* world)
{
    size_t index;
    henka_result result;
    if (world == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (index = 0U; index < world->body_capacity; ++index)
    {
        if (world->bodies[index].active &&
            (!henka_physics_transform_valid(
                world->bodies[index].state.initial_transform) ||
                !henka_physics_quaternion_normalized(
                    world->bodies[index].state.initial_transform.rotation) ||
                !henka_physics_geometry_valid(
                    world->bodies[index].state.initial_transform,
                    world->bodies[index].state.collider)))
        {
            return HENKA_ERROR_NUMERIC_RANGE;
        }
    }
    result = henka_physics_sync_scene_transforms(world, true);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    for (index = 0U; index < world->body_capacity; ++index)
    {
        if (world->bodies[index].active)
        {
            world->bodies[index].state.transform = world->bodies[index].state.initial_transform;
            world->bodies[index].state.linear_velocity = (henka_vec3){0.0f, 0.0f, 0.0f};
            world->bodies[index].state.angular_velocity = (henka_vec3){0.0f, 0.0f, 0.0f};
            world->bodies[index].state.colliding = false;
            world->bodies[index].state.grounded = false;
            world->bodies[index].force = (henka_vec3){0.0f, 0.0f, 0.0f};
            world->bodies[index].torque = (henka_vec3){0.0f, 0.0f, 0.0f};
            world->bodies[index].traversal=(henka_physics_traversal_request){0};
        }
    }
    world->accumulator = 0.0f;
    world->contact_count = 0U;
    world->event_count = 0U;
    world->current_pair_count = 0U;
    world->previous_pair_count = 0U;
    physics_warm_clear(world);
    world->solver_stats=(henka_physics_contact_solver_stats){0};
    return HENKA_SUCCESS;
}

henka_result henka_physics_world_reset_selected(henka_physics_world* world,
    const henka_physics_body_id* bodies,size_t count)
{
    if (!world || !bodies || !count || count > world->body_count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i)
    {
        const henka_physics_body_record* record=henka_physics_find_body_const(world,bodies[i]);
        if (!record || record->state.type!=HENKA_PHYSICS_BODY_DYNAMIC)
            return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0;j<i;++j)
            if (bodies[j]==bodies[i])return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0;j<world->joint_count;++j)
            if (world->joints[j].desc.body_a==bodies[i] || world->joints[j].desc.body_b==bodies[i])
                return HENKA_ERROR_INVALID_STATE;
        const henka_transform t=record->state.initial_transform;
        if (!henka_physics_transform_valid(t) || !henka_physics_quaternion_normalized(t.rotation) ||
            !henka_physics_geometry_valid(t,record->state.collider))
            return HENKA_ERROR_NUMERIC_RANGE;
        if (record->scene_link_registered)
        {
            if (!henka_physics_scene_link_is_live(record))return HENKA_ERROR_INVALID_STATE;
            for (size_t j=0;j<world->body_capacity;++j)
            {
                const henka_physics_body_record* other=&world->bodies[j];
                if (other!=record && henka_physics_scene_link_is_live(other) &&
                    other->state.linked_scene==record->state.linked_scene &&
                    other->state.linked_entity==record->state.linked_entity)
                    return HENKA_ERROR_INVALID_STATE;
            }
        }
    }
    size_t bytes=0,used=0;
    if (!henka_checked_size_multiply(count,sizeof(henka_scene_entity_transform_update),&bytes))
        return HENKA_ERROR_OUT_OF_MEMORY;
    henka_scene_entity_transform_update* updates=henka_malloc(bytes);
    if (!updates)return HENKA_ERROR_OUT_OF_MEMORY;
    for (size_t i=0;i<count;++i)
    {
        const henka_physics_body_record* r=henka_physics_find_body_const(world,bodies[i]);
        if (henka_physics_scene_link_is_live(r))
            updates[used++]=(henka_scene_entity_transform_update){
                .scene=r->state.linked_scene,.entity=r->state.linked_entity,
                .transform=r->state.initial_transform};
    }
    const henka_result result=henka_scene_apply_entity_transform_updates(updates,used);
    henka_free(updates);
    if (result!=HENKA_SUCCESS)return result;
    for (size_t i=0;i<count;++i)
    {
        henka_physics_body_record* r=henka_physics_find_body(world,bodies[i]);
        r->state.transform=r->state.initial_transform;
        r->state.linear_velocity=(henka_vec3){0};
        r->state.angular_velocity=(henka_vec3){0};
        r->state.colliding=false;r->state.grounded=false;
        r->force=(henka_vec3){0};r->torque=(henka_vec3){0};
        r->traversal=(henka_physics_traversal_request){0};
        physics_warm_invalidate_body(world,bodies[i]);
    }
    return HENKA_SUCCESS;
}

henka_physics_contact_solver_stats henka_physics_world_get_contact_solver_stats(
    const henka_physics_world* world)
{
    return world?world->solver_stats:(henka_physics_contact_solver_stats){0};
}

const henka_physics_contact* henka_physics_world_get_contacts(const henka_physics_world* world, size_t* out_count)
{
    if (out_count != NULL)
    {
        *out_count = world != NULL ? world->contact_count : 0U;
    }
    return world != NULL ? world->contacts : NULL;
}

const henka_physics_event* henka_physics_world_get_events(const henka_physics_world* world, size_t* out_count)
{
    if (out_count != NULL)
    {
        *out_count = world != NULL ? world->event_count : 0U;
    }
    return world != NULL ? world->events : NULL;
}

size_t henka_physics_test_get_current_pair_count(
    const henka_physics_world* world)
{
    return world != NULL ? world->current_pair_count : 0U;
}

size_t henka_physics_test_get_previous_pair_count(
    const henka_physics_world* world)
{
    return world != NULL ? world->previous_pair_count : 0U;
}

float henka_physics_test_get_accumulator(const henka_physics_world* world)
{
    return world != NULL ? world->accumulator : 0.0f;
}

static bool henka_physics_raycast_sphere_at(
    henka_vec3 center,
    float radius,
    henka_ray ray,
    float maximum,
    float* distance,
    henka_vec3* normal)
{
    henka_vec3 offset = henka_vec3_subtract(ray.origin, center);
    float b = henka_vec3_dot(offset, ray.direction);
    float c = henka_vec3_dot(offset, offset) - radius * radius;
    float discriminant = b * b - c;
    float result;
    if (discriminant < 0.0f)
    {
        return false;
    }
    result = -b - sqrtf(discriminant);
    if (result < 0.0f)
    {
        result = -b + sqrtf(discriminant);
    }
    if (result < 0.0f || result > maximum)
    {
        return false;
    }
    *distance = result;
    *normal = henka_vec3_normalize(henka_vec3_subtract(
        henka_vec3_add(ray.origin, henka_vec3_scale(ray.direction, result)), center));
    return true;
}

static bool henka_physics_raycast_sphere(
    const henka_physics_body_state* body,
    henka_ray ray,
    float maximum,
    float* distance,
    henka_vec3* normal)
{
    return henka_physics_raycast_sphere_at(
        henka_physics_collider_center(body),
        henka_physics_sphere_radius(body),
        ray,
        maximum,
        distance,
        normal);
}

static bool henka_physics_raycast_capsule(
    const henka_physics_body_state* body,
    henka_ray ray,
    float maximum,
    float* distance,
    henka_vec3* normal)
{
    henka_vec3 center = henka_physics_collider_center(body);
    float radius = henka_physics_capsule_radius(body);
    float half_height = henka_physics_capsule_half_height(body);
    double origin_x = (double)ray.origin.x - (double)center.x;
    double origin_z = (double)ray.origin.z - (double)center.z;
    double direction_x = (double)ray.direction.x;
    double direction_z = (double)ray.direction.z;
    double quadratic_a = direction_x * direction_x + direction_z * direction_z;
    double quadratic_b = 2.0 * (origin_x * direction_x + origin_z * direction_z);
    double quadratic_c = origin_x * origin_x + origin_z * origin_z -
        (double)radius * (double)radius;
    double discriminant = quadratic_b * quadratic_b -
        4.0 * quadratic_a * quadratic_c;
    double roots[2];
    float best = maximum;
    bool found = false;
    size_t index;

    if (henka_physics_raycast_sphere_at(
            (henka_vec3){center.x, center.y - half_height, center.z},
            radius,
            ray,
            best,
            distance,
            normal))
    {
        best = *distance;
        found = true;
    }
    if (henka_physics_raycast_sphere_at(
            (henka_vec3){center.x, center.y + half_height, center.z},
            radius,
            ray,
            best,
            distance,
            normal))
    {
        best = *distance;
        found = true;
    }

    if (quadratic_a > 0.0000000001 && discriminant >= 0.0 && isfinite(discriminant))
    {
        double root_delta = sqrt(discriminant);
        roots[0] = (-quadratic_b - root_delta) / (2.0 * quadratic_a);
        roots[1] = (-quadratic_b + root_delta) / (2.0 * quadratic_a);
        for (index = 0U; index < 2U; ++index)
        {
            double root = roots[index];
            double y;
            henka_vec3 point;
            double radial_length;

            if (!isfinite(root) || root < 0.0 || root > (double)best)
            {
                continue;
            }
            y = (double)ray.origin.y + (double)ray.direction.y * root;
            if (y < (double)center.y - (double)half_height ||
                y > (double)center.y + (double)half_height)
            {
                continue;
            }
            point = henka_vec3_add(
                ray.origin,
                henka_vec3_scale(ray.direction, (float)root));
            radial_length = hypot(
                (double)point.x - (double)center.x,
                (double)point.z - (double)center.z);
            if (!isfinite(radial_length) || radial_length <= 0.0001 ||
                !henka_physics_double_fits_float(root))
            {
                continue;
            }
            best = (float)root;
            *distance = best;
            *normal = (henka_vec3){
                (float)(((double)point.x - (double)center.x) / radial_length),
                0.0f,
                (float)(((double)point.z - (double)center.z) / radial_length)};
            found = true;
        }
    }
    return found;
}

static bool henka_physics_raycast_box(
    const henka_physics_body_state* body,
    henka_ray ray,
    float maximum,
    float* distance,
    henka_vec3* normal)
{
    henka_vec3 center = henka_physics_collider_center(body);
    henka_vec3 extents = henka_physics_box_extents(body);
    float minimum = 0.0f;
    float maximum_value = FLT_MAX;
    bool origin_inside = true;
    int axis;
    henka_vec3 entry_normal = {0.0f, 0.0f, 0.0f};
    henka_vec3 exit_normal = {0.0f, 0.0f, 0.0f};
    float origins[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
    float directions[3] = {ray.direction.x, ray.direction.y, ray.direction.z};
    float centers[3] = {center.x, center.y, center.z};
    float extent_values[3] = {extents.x, extents.y, extents.z};

    for (axis = 0; axis < 3; ++axis)
    {
        float low;
        float high;
        henka_vec3 near_normal = {0.0f, 0.0f, 0.0f};
        henka_vec3 far_normal = {0.0f, 0.0f, 0.0f};

        if (origins[axis] < centers[axis] - extent_values[axis] ||
            origins[axis] > centers[axis] + extent_values[axis])
        {
            origin_inside = false;
        }

        if (henka_physics_abs(directions[axis]) < 0.00001f)
        {
            if (origins[axis] < centers[axis] - extent_values[axis] ||
                origins[axis] > centers[axis] + extent_values[axis])
            {
                return false;
            }
            continue;
        }

        low = (centers[axis] - extent_values[axis] - origins[axis]) / directions[axis];
        high = (centers[axis] + extent_values[axis] - origins[axis]) / directions[axis];
        if (axis == 0)
        {
            near_normal.x = -1.0f;
            far_normal.x = 1.0f;
        }
        else if (axis == 1)
        {
            near_normal.y = -1.0f;
            far_normal.y = 1.0f;
        }
        else
        {
            near_normal.z = -1.0f;
            far_normal.z = 1.0f;
        }

        if (low > high)
        {
            float temporary = low;
            henka_vec3 temporary_normal = near_normal;
            low = high;
            high = temporary;
            near_normal = far_normal;
            far_normal = temporary_normal;
        }

        if (low > minimum)
        {
            minimum = low;
            entry_normal = near_normal;
        }
        if (high < maximum_value)
        {
            maximum_value = high;
            exit_normal = far_normal;
        }
        if (minimum > maximum_value)
        {
            return false;
        }
    }

    if (origin_inside)
    {
        if (maximum_value < 0.0f || maximum_value > maximum)
        {
            return false;
        }

        *distance = maximum_value;
        *normal = exit_normal;
        return true;
    }

    if (minimum < 0.0f || minimum > maximum)
    {
        return false;
    }

    *distance = minimum;
    *normal = entry_normal;
    return true;
}

static bool henka_physics_raycast_plane(const henka_physics_body_state* body, henka_ray ray, float maximum, float* distance, henka_vec3* normal)
{
    henka_vec3 plane_normal = henka_physics_plane_world_normal(body);
    float denominator = henka_vec3_dot(plane_normal, ray.direction);
    float offset = henka_physics_plane_world_offset(body, plane_normal);
    float result;
    if (henka_physics_abs(denominator) < 0.00001f)
    {
        return false;
    }
    result = (offset - henka_vec3_dot(plane_normal, ray.origin)) / denominator;
    if (result < 0.0f || result > maximum)
    {
        return false;
    }
    *distance = result;
    *normal = denominator < 0.0f ? plane_normal : henka_vec3_scale(plane_normal, -1.0f);
    return true;
}

static bool henka_physics_raycast_heightfield(
    const henka_physics_body_state* body,
    henka_ray ray,
    float maximum,
    float* distance,
    henka_vec3* normal)
{
    float step = fmaxf(body->collider.data.heightfield.cell_spacing * 0.5f, 0.01f);
    uint32_t steps;
    float previous_t = 0.0f;
    float previous_value = 0.0f;
    bool previous_valid = false;
    uint32_t index;

    if (!isfinite(step) || step <= 0.0f ||
        maximum / step > 4096.0f)
    {
        return false;
    }
    steps = (uint32_t)ceilf(maximum / step);
    if (steps == 0U) steps = 1U;
    for (index = 0U; index <= steps; ++index)
    {
        float t = index == steps ? maximum : fminf(maximum, (float)index * step);
        henka_vec3 point = henka_vec3_add(ray.origin, henka_vec3_scale(ray.direction, t));
        float surface;
        henka_vec3 surface_normal;
        float value;
        if (!henka_physics_heightfield_sample(body, point.x, point.z, &surface, &surface_normal))
        {
            previous_valid = false;
            continue;
        }
        value = point.y - surface;
        if (value <= 0.0f || (previous_valid && previous_value > 0.0f && value <= 0.0f))
        {
            float low = previous_valid ? previous_t : t;
            float high = t;
            uint32_t iteration;
            if (!previous_valid)
            {
                low = t;
                high = t;
            }
            for (iteration = 0U; iteration < 8U && high > low; ++iteration)
            {
                float middle = (low + high) * 0.5f;
                henka_vec3 middle_point = henka_vec3_add(
                    ray.origin, henka_vec3_scale(ray.direction, middle));
                float middle_surface;
                henka_vec3 middle_normal;
                if (!henka_physics_heightfield_sample(
                        body, middle_point.x, middle_point.z, &middle_surface, &middle_normal) ||
                    middle_point.y - middle_surface <= 0.0f)
                {
                    high = middle;
                }
                else
                {
                    low = middle;
                }
            }
            *distance = high;
            point = henka_vec3_add(ray.origin, henka_vec3_scale(ray.direction, high));
            if (!henka_physics_heightfield_sample(
                    body, point.x, point.z, &surface, &surface_normal))
            {
                return false;
            }
            *normal = henka_vec3_dot(surface_normal, ray.direction) > 0.0f ?
                henka_vec3_scale(surface_normal, -1.0f) : surface_normal;
            return true;
        }
        previous_t = t;
        previous_value = value;
        previous_valid = true;
    }
    return false;
}

static bool henka_physics_raycast_triangle_mesh(
    const henka_physics_body_state* body,
    henka_ray ray,
    float maximum,
    float* distance,
    henka_vec3* normal)
{
    double closest = (double)maximum;
    henka_vec3 closest_normal = {0.0f, 0.0f, 0.0f};
    bool found = false;
    uint32_t index;

    if (body == NULL || distance == NULL || normal == NULL ||
        body->collider.shape != HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        return false;
    }
    for (index = 0U; index < body->collider.data.triangle_mesh.index_count; index += 3U)
    {
        double ax;
        double ay;
        double az;
        double bx;
        double by;
        double bz;
        double cx;
        double cy;
        double cz;
        double e1x;
        double e1y;
        double e1z;
        double e2x;
        double e2y;
        double e2z;
        double hx;
        double hy;
        double hz;
        double determinant;
        double sx;
        double sy;
        double sz;
        double u;
        double qx;
        double qy;
        double qz;
        double v;
        double t;
        double nx;
        double ny;
        double nz;
        double normal_length;

        if (!henka_physics_triangle_mesh_world_vertex(
                body->transform,
                body->collider.offset,
                body->collider.data.triangle_mesh.vertices[
                    body->collider.data.triangle_mesh.indices[index]],
                &ax, &ay, &az) ||
            !henka_physics_triangle_mesh_world_vertex(
                body->transform,
                body->collider.offset,
                body->collider.data.triangle_mesh.vertices[
                    body->collider.data.triangle_mesh.indices[index + 1U]],
                &bx, &by, &bz) ||
            !henka_physics_triangle_mesh_world_vertex(
                body->transform,
                body->collider.offset,
                body->collider.data.triangle_mesh.vertices[
                    body->collider.data.triangle_mesh.indices[index + 2U]],
                &cx, &cy, &cz))
        {
            return false;
        }
        e1x = bx - ax;
        e1y = by - ay;
        e1z = bz - az;
        e2x = cx - ax;
        e2y = cy - ay;
        e2z = cz - az;
        hx = (double)ray.direction.y * e2z - (double)ray.direction.z * e2y;
        hy = (double)ray.direction.z * e2x - (double)ray.direction.x * e2z;
        hz = (double)ray.direction.x * e2y - (double)ray.direction.y * e2x;
        determinant = e1x * hx + e1y * hy + e1z * hz;
        if (!isfinite(determinant) || fabs(determinant) <= 0.00000001)
        {
            continue;
        }
        sx = (double)ray.origin.x - ax;
        sy = (double)ray.origin.y - ay;
        sz = (double)ray.origin.z - az;
        u = (sx * hx + sy * hy + sz * hz) / determinant;
        if (!isfinite(u) || u < 0.0 || u > 1.0)
        {
            continue;
        }
        qx = sy * e1z - sz * e1y;
        qy = sz * e1x - sx * e1z;
        qz = sx * e1y - sy * e1x;
        v = ((double)ray.direction.x * qx +
            (double)ray.direction.y * qy +
            (double)ray.direction.z * qz) / determinant;
        if (!isfinite(v) || v < 0.0 || u + v > 1.0)
        {
            continue;
        }
        t = (e2x * qx + e2y * qy + e2z * qz) / determinant;
        if (!isfinite(t) || t < 0.0 || t > closest)
        {
            continue;
        }
        nx = e1y * e2z - e1z * e2y;
        ny = e1z * e2x - e1x * e2z;
        nz = e1x * e2y - e1y * e2x;
        normal_length = hypot(hypot(nx, ny), nz);
        if (!isfinite(normal_length) || normal_length <= 0.00000001)
        {
            continue;
        }
        if (nx * (double)ray.direction.x +
                ny * (double)ray.direction.y +
                nz * (double)ray.direction.z > 0.0)
        {
            nx = -nx;
            ny = -ny;
            nz = -nz;
        }
        closest = t;
        closest_normal = (henka_vec3){
            (float)(nx / normal_length),
            (float)(ny / normal_length),
            (float)(nz / normal_length)};
        found = true;
    }
    if (!found || !henka_physics_try_float(closest, distance))
    {
        return false;
    }
    *normal = closest_normal;
    return true;
}

henka_result henka_physics_world_raycast(const henka_physics_world* world, henka_ray ray, float max_distance, uint32_t layer_mask, henka_physics_raycast_hit* out_hit)
{
    size_t index;
    float closest = FLT_MAX;
    henka_vec3 normalized_direction;

    if (out_hit == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_hit = (henka_physics_raycast_hit){
        false,
        HENKA_INVALID_PHYSICS_BODY_ID,
        {0.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 0.0f},
        0.0f};
    if (world == NULL ||
        !henka_physics_is_finite_vec3(ray.origin) ||
        !henka_physics_is_finite_vec3(ray.direction) ||
        !isfinite(max_distance) ||
        max_distance <= 0.0f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    normalized_direction = henka_vec3_normalize(ray.direction);
    if (henka_vec3_length(normalized_direction) <= 0.0001f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    ray.direction = normalized_direction;
    for (index = 0U; index < world->body_capacity; ++index)
    {
        const henka_physics_body_state* body;
        float distance = 0.0f;
        henka_vec3 normal = {0.0f, 0.0f, 0.0f};
        bool hit = false;
        if (!world->bodies[index].active || (world->bodies[index].state.collider.layer & layer_mask) == 0U)
        {
            continue;
        }
        body = &world->bodies[index].state;
        if (body->collider.shape == HENKA_PHYSICS_SHAPE_SPHERE)
        {
            hit = henka_physics_raycast_sphere(body, ray, max_distance, &distance, &normal);
        }
        else if (body->collider.shape == HENKA_PHYSICS_SHAPE_CAPSULE)
        {
            hit = henka_physics_raycast_capsule(body, ray, max_distance, &distance, &normal);
        }
        else if (body->collider.shape == HENKA_PHYSICS_SHAPE_BOX)
        {
            hit = henka_physics_raycast_box(body, ray, max_distance, &distance, &normal);
        }
        else if (body->collider.shape == HENKA_PHYSICS_SHAPE_ORIENTED_BOX)
        {
            physics_obb box;
            if (!physics_obb_build(body,&box)) return HENKA_ERROR_NUMERIC_RANGE;
            hit=physics_obb_raycast(&box,ray,max_distance,&distance,&normal);
        }
        else if (body->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND)
        {
            distance=max_distance;
            for (size_t part=0;part<body->collider.data.compound.count;++part)
            {
                henka_physics_body_state child;
                float t=0;henka_vec3 n;
                if (!physics_compound_child(body,part,&child)) return HENKA_ERROR_NUMERIC_RANGE;
                bool found;
                if (child.collider.shape==HENKA_PHYSICS_SHAPE_SPHERE)
                    found=henka_physics_raycast_sphere(&child,ray,distance,&t,&n);
                else
                {
                    physics_obb box;
                    if (!physics_obb_build(&child,&box)) return HENKA_ERROR_NUMERIC_RANGE;
                    found=physics_obb_raycast(&box,ray,distance,&t,&n);
                }
                if (found && (!hit || t<distance)) {hit=true;distance=t;normal=n;}
            }
        }
        else if (body->collider.shape == HENKA_PHYSICS_SHAPE_PLANE)
        {
            hit = henka_physics_raycast_plane(body, ray, max_distance, &distance, &normal);
        }
        else if (body->collider.shape == HENKA_PHYSICS_SHAPE_HEIGHTFIELD)
        {
            hit = henka_physics_raycast_heightfield(body, ray, max_distance, &distance, &normal);
        }
        else if (body->collider.shape == HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
        {
            hit = henka_physics_raycast_triangle_mesh(body, ray, max_distance, &distance, &normal);
        }
        if (hit && distance < closest)
        {
            closest = distance;
            out_hit->hit = true;
            out_hit->body = body->id;
            out_hit->distance = distance;
            out_hit->normal = normal;
            out_hit->point = henka_vec3_add(ray.origin, henka_vec3_scale(ray.direction, distance));
        }
    }
    return HENKA_SUCCESS;
}

size_t henka_physics_world_get_debug_shape_count(const henka_physics_world* world)
{
    if (!world) return 0U;
    size_t count=0U;
    for (size_t i=0U;i<world->body_capacity;++i)
    {
        const henka_physics_body_record* b=&world->bodies[i];
        if (!b->active) continue;
        const size_t parts=b->state.collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND?
            b->state.collider.data.compound.count:1U;
        if (count>SIZE_MAX-parts) return 0U;
        count+=parts;
    }
    return count;
}

henka_result henka_physics_world_get_debug_shape(const henka_physics_world* world, size_t index, henka_physics_debug_shape* out_shape)
{
    size_t body_index;
    size_t current = 0U;

    if (out_shape == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_shape = (henka_physics_debug_shape){0};
    out_shape->body = HENKA_INVALID_PHYSICS_BODY_ID;
    if (world == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (body_index = 0U; body_index < world->body_capacity; ++body_index)
    {
        if (world->bodies[body_index].active)
        {
            const henka_physics_body_state* body=&world->bodies[body_index].state;
            const size_t parts=body->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND?
                body->collider.data.compound.count:1U;
            if (index>=current && index-current<parts)
            {
                henka_physics_body_state child;
                if (!physics_compound_child(body,index-current,&child)) return HENKA_ERROR_NUMERIC_RANGE;
                out_shape->body=body->id;out_shape->transform=child.transform;
                out_shape->collider=child.collider;out_shape->colliding=body->colliding;
                out_shape->grounded=body->grounded;
                return HENKA_SUCCESS;
            }
            current+=parts;
        }
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

const char* henka_physics_body_type_get_label(henka_physics_body_type type)
{
    switch (type)
    {
        case HENKA_PHYSICS_BODY_STATIC: return "Static";
        case HENKA_PHYSICS_BODY_DYNAMIC: return "Dynamic";
        case HENKA_PHYSICS_BODY_KINEMATIC: return "Kinematic";
        default: return "Unknown";
    }
}

const char* henka_physics_shape_type_get_label(henka_physics_shape_type type)
{
    switch (type)
    {
        case HENKA_PHYSICS_SHAPE_SPHERE: return "Sphere";
        case HENKA_PHYSICS_SHAPE_CAPSULE: return "Capsule";
        case HENKA_PHYSICS_SHAPE_BOX: return "AABB";
        case HENKA_PHYSICS_SHAPE_ORIENTED_BOX: return "Oriented Box";
        case HENKA_PHYSICS_SHAPE_COMPOUND: return "Compound";
        case HENKA_PHYSICS_SHAPE_PLANE: return "Plane";
        case HENKA_PHYSICS_SHAPE_HEIGHTFIELD: return "Heightfield";
        case HENKA_PHYSICS_SHAPE_TRIANGLE_MESH: return "Triangle Mesh";
        default: return "Unknown";
    }
}

const char* henka_physics_event_type_get_label(henka_physics_event_type type)
{
    switch (type)
    {
        case HENKA_PHYSICS_EVENT_COLLISION_ENTER: return "Collision Enter";
        case HENKA_PHYSICS_EVENT_COLLISION_STAY: return "Collision Stay";
        case HENKA_PHYSICS_EVENT_COLLISION_EXIT: return "Collision Exit";
        case HENKA_PHYSICS_EVENT_TRIGGER_ENTER: return "Trigger Enter";
        case HENKA_PHYSICS_EVENT_TRIGGER_STAY: return "Trigger Stay";
        case HENKA_PHYSICS_EVENT_TRIGGER_EXIT: return "Trigger Exit";
        default: return "Unknown";
    }
}
