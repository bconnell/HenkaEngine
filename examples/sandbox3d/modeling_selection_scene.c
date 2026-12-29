#include "modeling_selection_scene.h"

#include <math.h>
#include <float.h>
#include <stdint.h>

#include <henka/authoring_mesh.h>
#include <henka/memory.h>

static henka_vec3 sandbox3d_modeling_selection_transform_point(
    henka_transform transform,
    henka_vec3 point)
{
    point.x *= transform.scale.x;
    point.y *= transform.scale.y;
    point.z *= transform.scale.z;
    return henka_vec3_add(
        transform.position,
        henka_quat_rotate_vec3(transform.rotation, point));
}

static bool sandbox3d_modeling_selection_project(
    const henka_camera* camera,
    henka_viewport viewport,
    henka_vec3 world_position,
    henka_vec2* out_screen_position,
    float* out_depth)
{
    return camera != NULL && out_screen_position != NULL && out_depth != NULL &&
        henka_camera_world_to_screen(
            camera,
            viewport.width,
            viewport.height,
            world_position,
            out_screen_position,
            out_depth) == HENKA_SUCCESS;
}

static bool sandbox3d_modeling_selection_face_sample(
    const henka_camera* camera,
    henka_transform transform,
    const henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,
    henka_vec3* out_center,
    bool* out_front_facing)
{
    const henka_authoring_face* face;
    henka_vec3 center = {0.0f, 0.0f, 0.0f};
    henka_vec3 normal;
    size_t corner;

    if (camera == NULL || mesh == NULL || out_center == NULL ||
        out_front_facing == NULL ||
        (face = henka_authoring_mesh_get_face(mesh, face_id)) == NULL ||
        face->corner_count < 3U)
    {
        return false;
    }
    for (corner = 0U; corner < face->corner_count; ++corner)
    {
        const henka_authoring_vertex* vertex =
            henka_authoring_mesh_get_vertex(mesh, face->vertices[corner]);
        if (vertex == NULL)
        {
            return false;
        }
        center = henka_vec3_add(
            center,
            sandbox3d_modeling_selection_transform_point(
                transform, vertex->position));
    }
    center = henka_vec3_scale(center, 1.0f / (float)face->corner_count);
    /* Use the authoritative winding-oriented polygon normal, not the first
     * three corners: a valid n-gon can begin with collinear corners. Transform
     * with the scale cofactor (including reflection) then rotate, preserving
     * its winding even under nonuniform and mirrored transforms. Normalize
     * scale products in double precision before converting back to float. */
    if (henka_authoring_mesh_get_face_normal(mesh, face_id, &normal) != HENKA_SUCCESS)
    {
        return false;
    }
    if (!sandbox3d_authoring_transform_winding_normal(transform, normal, &normal))
        return false;
    *out_center = center;
    const henka_vec3 toward_view = camera->projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC
        ? henka_vec3_scale(henka_camera_get_forward(camera), -1.0f)
        : henka_vec3_subtract(camera->position, center);
    *out_front_facing = henka_vec3_dot(normal, toward_view) > 0.0f;
    return true;
}

static bool sandbox3d_modeling_selection_component_sample(
    const henka_camera* camera,
    henka_transform transform,
    const henka_authoring_mesh* mesh,
    sandbox3d_authoring_selection_mode mode,
    uint32_t component_id,
    henka_vec3* out_position,
    bool* out_front_facing)
{
    if (mode == SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        return sandbox3d_modeling_selection_face_sample(
            camera, transform, mesh, (henka_authoring_face_id)component_id,
            out_position, out_front_facing);
    }
    if (mode == SANDBOX3D_AUTHORING_SELECTION_EDGE)
    {
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(
            mesh, (henka_authoring_edge_id)component_id);
        const henka_authoring_vertex* first;
        const henka_authoring_vertex* second;
        size_t face;
        if (edge == NULL ||
            (first = henka_authoring_mesh_get_vertex(mesh, edge->vertices[0])) == NULL ||
            (second = henka_authoring_mesh_get_vertex(mesh, edge->vertices[1])) == NULL)
        {
            return false;
        }
        *out_position = henka_vec3_scale(
            henka_vec3_add(
                sandbox3d_modeling_selection_transform_point(transform, first->position),
                sandbox3d_modeling_selection_transform_point(transform, second->position)),
            0.5f);
        *out_front_facing = edge->face_count == 0U;
        for (face = 0U; face < edge->face_count && !*out_front_facing; ++face)
        {
            henka_vec3 unused_center;
            bool front_facing = false;
            if (sandbox3d_modeling_selection_face_sample(
                    camera, transform, mesh, edge->faces[face],
                    &unused_center, &front_facing) && front_facing)
            {
                *out_front_facing = true;
            }
        }
        return true;
    }
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(
            mesh, (henka_authoring_vertex_id)component_id);
        const size_t edge_count = henka_authoring_mesh_get_vertex_edge_count(
            mesh, (henka_authoring_vertex_id)component_id);
        size_t edge_index;
        if (vertex == NULL)
        {
            return false;
        }
        *out_position = sandbox3d_modeling_selection_transform_point(
            transform, vertex->position);
        bool has_surface=false;
        *out_front_facing = false;
        for (edge_index = 0U; edge_index < edge_count && !*out_front_facing; ++edge_index)
        {
            henka_authoring_edge_id edge_id;
            const henka_authoring_edge* edge;
            size_t face;
            if (henka_authoring_mesh_get_vertex_edge_at(
                    mesh, (henka_authoring_vertex_id)component_id,
                    edge_index, &edge_id) != HENKA_SUCCESS ||
                (edge = henka_authoring_mesh_get_edge(mesh, edge_id)) == NULL)
            {
                return false;
            }
            if(edge->face_count) has_surface=true;
            for (face = 0U; face < edge->face_count; ++face)
            {
                henka_vec3 unused_center;
                bool front_facing = false;
                if (sandbox3d_modeling_selection_face_sample(
                        camera, transform, mesh, edge->faces[face],
                        &unused_center, &front_facing) && front_facing)
                {
                    *out_front_facing = true;
                    break;
                }
            }
        }
        /* A vertex incident only to standalone edges has no winding to
         * cull, just like the standalone edge itself. A vertex with an
         * actual supporting surface still observes its surface winding. */
        if(!has_surface) *out_front_facing=true;
        return true;
    }
}

typedef struct sandbox3d_modeling_selection_facing
{
    const henka_camera* camera;
    henka_transform transform;
    const henka_authoring_mesh* mesh;
    sandbox3d_authoring_selection_mode mode;
} sandbox3d_modeling_selection_facing;

static bool sandbox3d_modeling_selection_accept_front(void* context,uint32_t id)
{
    const sandbox3d_modeling_selection_facing* facing=context;
    henka_vec3 position;
    bool front=false;
    return sandbox3d_modeling_selection_component_sample(facing->camera,facing->transform,
        facing->mesh,facing->mode,id,&position,&front)&&front;
}

henka_result sandbox3d_modeling_selection_apply_scene_excluding(
    const sandbox3d_modeling_selection_session* session,
    bool xray_enabled,
    const henka_camera* camera,
    henka_scene* scene,
    henka_viewport viewport,
    sandbox3d_authoring_object* object,
    henka_entity excluded,
    size_t* out_selected_count)
{
    const henka_authoring_mesh* mesh;
    henka_authoring_mesh_desc desc;
    sandbox3d_authoring_selection_mode mode;
    sandbox3d_modeling_selection_candidate* candidates = NULL;
    uint32_t* prior_ids = NULL;
    uint32_t* result_ids = NULL;
    henka_scene_occlusion_sample* samples = NULL;
    size_t* sample_indices = NULL;
    size_t sample_count = 0U;
    sandbox3d_authoring_occlusion* prepared = NULL;
    bool attempted_prepare = false;
    henka_vec3 camera_forward;
    sandbox3d_modeling_selection_rect rect;
    henka_transform transform;
    size_t slot_capacity;
    size_t candidate_capacity;
    size_t candidate_count = 0U;
    size_t prior_count;
    size_t result_capacity;
    size_t result_count = 0U;
    uint32_t active_id = HENKA_AUTHORING_INVALID_ID;
    size_t slot;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    if (out_selected_count != NULL)
    {
        *out_selected_count = 0U;
    }
    if (session == NULL || camera == NULL || scene == NULL || object == NULL ||
        out_selected_count == NULL || !session->active || !session->dragging ||
        !henka_viewport_is_valid(viewport) ||
        (float)viewport.width != session->viewport_width ||
        (float)viewport.height != session->viewport_height ||
        (mesh = sandbox3d_authoring_object_get_mesh(object)) == NULL ||
        sandbox3d_modeling_selection_get_rect(session,&rect) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    camera_forward = henka_camera_get_forward(camera);
    mode = sandbox3d_authoring_object_get_selection_mode(object);
    desc = henka_authoring_mesh_get_desc(mesh);
    slot_capacity = mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX
        ? desc.max_vertices
        : mode == SANDBOX3D_AUTHORING_SELECTION_EDGE
            ? desc.max_edges
            : desc.max_faces;
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    candidate_capacity=mode==SANDBOX3D_AUTHORING_SELECTION_VERTEX?counts.vertices:
        mode==SANDBOX3D_AUTHORING_SELECTION_EDGE?counts.edges:counts.faces;
    prior_count = sandbox3d_authoring_object_get_selected_component_count(object);
    if (slot_capacity == 0U || candidate_capacity>slot_capacity || candidate_capacity > SIZE_MAX - prior_count ||
        henka_scene_get_entity_transform(
            scene, sandbox3d_authoring_object_get_entity(object),
            &transform) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result_capacity = candidate_capacity + prior_count;
    candidates = henka_calloc(candidate_capacity?candidate_capacity:1U, sizeof(*candidates));
    result_ids = henka_calloc(result_capacity?result_capacity:1U, sizeof(*result_ids));
    if (prior_count > 0U)
    {
        prior_ids = henka_calloc(prior_count, sizeof(*prior_ids));
    }
    if (!xray_enabled)
    {
        samples = henka_calloc(candidate_capacity?candidate_capacity:1U,sizeof(*samples));
        sample_indices = henka_calloc(candidate_capacity?candidate_capacity:1U,sizeof(*sample_indices));
    }
    if (candidates == NULL || result_ids == NULL ||
        (!xray_enabled && (!samples || !sample_indices)) ||
        (prior_count > 0U && prior_ids == NULL))
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    for (slot = 0U; slot < prior_count; ++slot)
    {
        if (sandbox3d_authoring_object_get_selected_component_at(
                object, slot, &prior_ids[slot]) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    for (slot = 0U; slot < slot_capacity; ++slot)
    {
        uint32_t id = HENKA_AUTHORING_INVALID_ID;
        henka_vec3 world_position;
        henka_ray ray;
        henka_vec2 screen;
        float depth=0.0f, distance=0.0f;
        float pick_length=0.0f;
        uint32_t visible_id = HENKA_AUTHORING_INVALID_ID;
        bool front_facing;
        const henka_result id_result = mode == SANDBOX3D_AUTHORING_SELECTION_VERTEX
            ? henka_authoring_mesh_get_vertex_id_at(mesh, slot, &id)
            : mode == SANDBOX3D_AUTHORING_SELECTION_EDGE
                ? henka_authoring_mesh_get_edge_id_at(mesh, slot, &id)
                : henka_authoring_mesh_get_face_id_at(mesh, slot, &id);
        if (id_result != HENKA_SUCCESS ||
            !sandbox3d_modeling_selection_component_sample(
                camera, transform, mesh, mode, id,
                &world_position, &front_facing)) continue;
        if (mode == SANDBOX3D_AUTHORING_SELECTION_FACE && front_facing)
        {
            henka_authoring_triangle_corners* triangles = NULL;
            const henka_result tess = henka_authoring_mesh_face_tessellation(mesh, id, &triangles);
            if (tess != HENKA_SUCCESS)
            {
                result = tess;
                goto cleanup;
            }
            if (triangles)
            {
                /* The average corner can lie in a cutout. A triangle centroid
                 * is strictly inside the clipped source polygon. */
                const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, id);
                henka_vec3 interior = {0};
                for (size_t k = 0; k < 3U; ++k)
                {
                    const henka_authoring_vertex* v = henka_authoring_mesh_get_vertex(
                        mesh, face->vertices[triangles[0].corner[k]]);
                    interior = henka_vec3_add(interior, henka_vec3_scale(v->position, 1.0f/3.0f));
                }
                henka_free(triangles);
                world_position = sandbox3d_modeling_selection_transform_point(transform, interior);
            }
        }
        const float view_depth = henka_vec3_dot(
            henka_vec3_subtract(world_position, camera->position), camera_forward);
        if (view_depth < camera->near_plane || view_depth > camera->far_plane)
            continue;
        if (!sandbox3d_modeling_selection_project(
                camera, viewport, world_position,
                &screen,&depth) || !front_facing ||
            screen.x<rect.minimum_x || screen.x>rect.maximum_x ||
            screen.y<rect.minimum_y || screen.y>rect.maximum_y)
        {
            continue;
        }
        if (candidate_count>=candidate_capacity)
        {
            result=HENKA_ERROR_INVALID_STATE;
            goto cleanup;
        }
        candidates[candidate_count].component_id=id;
        candidates[candidate_count].screen_position=screen;
        candidates[candidate_count].depth=depth;
        candidates[candidate_count].front_facing=true;
        if (!xray_enabled)
        {
            candidates[candidate_count].visible=false;
            if (henka_camera_screen_pick_segment(camera, viewport.width, viewport.height,
                    screen, &ray, &pick_length)==HENKA_SUCCESS)
            {
                if (mode==SANDBOX3D_AUTHORING_SELECTION_FACE)
                {
                    if(!attempted_prepare)
                    {
                        result=sandbox3d_authoring_occlusion_prepare(object,&prepared);
                        if(result!=HENKA_SUCCESS) goto cleanup;
                        attempted_prepare=true;
                    }
                    result=sandbox3d_authoring_object_find_prepared_face_distance(object,prepared,ray,
                        pick_length, &visible_id, &distance);
                    if(result!=HENKA_SUCCESS && result!=HENKA_ERROR_UNKNOWN) goto cleanup;
                    candidates[candidate_count].visible=result==HENKA_SUCCESS && visible_id==id;
                }
                else
                {
                    /* A box sample belongs to this exact projected vertex
                     * or edge midpoint. Re-running pointer-proximity ranking
                     * can return a different nearby ID at a distant view.
                     * Inspect its own depth and true occlusion instead. */
                    distance=henka_vec3_dot(henka_vec3_subtract(world_position,ray.origin),ray.direction);
                    candidates[candidate_count].visible=isfinite(distance) && distance>=0.0f && distance<=pick_length;
                }
            }
            if (candidates[candidate_count].visible && distance>0.0f)
            {
                bool self_occluded=false;
                if (mode!=SANDBOX3D_AUTHORING_SELECTION_FACE)
                {
                    if(!attempted_prepare)
                    {
                        result=sandbox3d_authoring_occlusion_prepare(object,&prepared);
                        if(result!=HENKA_SUCCESS) goto cleanup;
                        attempted_prepare=true;
                    }
                    result=sandbox3d_authoring_object_test_prepared_self_occlusion(
                        object,prepared,ray,id,distance,&self_occluded);
                    if (result!=HENKA_SUCCESS) goto cleanup;
                }
                if (self_occluded) candidates[candidate_count].visible=false;
                else
                {
                    samples[sample_count]=(henka_scene_occlusion_sample){ray,distance,false};
                    sample_indices[sample_count++]=candidate_count;
                }
            }
        }
        ++candidate_count;
    }
    if (sample_count)
    {
        result=henka_scene_test_opaque_occlusion(scene,camera,
            sandbox3d_authoring_object_get_entity(object),excluded,samples,sample_count);
        if (result!=HENKA_SUCCESS) goto cleanup;
        for (slot=0;slot<sample_count;++slot)
            if (samples[slot].occluded) candidates[sample_indices[slot]].visible=false;
    }
    result = sandbox3d_modeling_selection_build_result(
        session, candidates, candidate_count, xray_enabled, true,
        prior_ids, prior_count, result_ids, result_capacity,
        &result_count, &active_id);
    if (result == HENKA_SUCCESS)
    {
        result = sandbox3d_authoring_object_replace_component_selection(
            object, result_ids, result_count, active_id);
    }
    if (result == HENKA_SUCCESS)
    {
        *out_selected_count = result_count;
    }

cleanup:
    sandbox3d_authoring_occlusion_destroy(prepared);
    henka_free(samples);
    henka_free(sample_indices);
    henka_free(prior_ids);
    henka_free(result_ids);
    henka_free(candidates);
    return result;
}

henka_result sandbox3d_modeling_selection_apply_scene(
    const sandbox3d_modeling_selection_session* session, bool xray_enabled,
    const henka_camera* camera, henka_scene* scene, henka_viewport viewport,
    sandbox3d_authoring_object* object, size_t* out_selected_count)
{
    return sandbox3d_modeling_selection_apply_scene_excluding(session,xray_enabled,
        camera,scene,viewport,object,HENKA_INVALID_ENTITY,out_selected_count);
}

henka_result sandbox3d_modeling_selection_find_visible_component(
    henka_scene* scene,const henka_camera* camera,sandbox3d_authoring_object* object,
    henka_entity excluded,henka_ray ray,float maximum_distance,bool xray_enabled,uint32_t* out_id)
{
    if (!out_id) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_id=HENKA_AUTHORING_INVALID_ID;
    sandbox3d_modeling_selection_facing facing={0};
    if(!scene||!object||!henka_camera_is_valid(camera)||
        !(facing.mesh=sandbox3d_authoring_object_get_mesh(object))||
        henka_scene_get_entity_transform(scene,sandbox3d_authoring_object_get_entity(object),
            &facing.transform)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    facing.camera=camera;facing.mode=sandbox3d_authoring_object_get_selection_mode(object);
    uint32_t id;
    float distance=0.0f;
    /* Normal face selection must still resolve the frontmost actual source
     * surface, even if its winding makes it ineligible. X-Ray removes the
     * occlusion barrier, never winding eligibility. Proximity-ranked edge
     * and vertex candidates filter winding before ranking; unrelated source
     * occlusion is then checked independently for the actual candidate. */
    const bool require_frontmost_face=!xray_enabled&&facing.mode==SANDBOX3D_AUTHORING_SELECTION_FACE;
    const henka_result hit=sandbox3d_authoring_object_find_component_distance_filtered(
        object,ray,maximum_distance,&id,&distance,
        require_frontmost_face?NULL:sandbox3d_modeling_selection_accept_front,&facing);
    if (hit!=HENKA_SUCCESS) return hit;
    if(require_frontmost_face&&!sandbox3d_modeling_selection_accept_front(&facing,id))
        return HENKA_ERROR_UNKNOWN;
    if (!xray_enabled && distance>0.0f)
    {
        ray.direction=henka_vec3_normalize(ray.direction);
        if (sandbox3d_authoring_object_get_selection_mode(object)!=SANDBOX3D_AUTHORING_SELECTION_FACE)
        {
            bool self_occluded=false;
            const henka_result result=sandbox3d_authoring_object_test_self_occlusion(
                object,ray,id,distance,&self_occluded);
            if (result!=HENKA_SUCCESS) return result;
            if (self_occluded) return HENKA_ERROR_UNKNOWN;
        }
        henka_scene_occlusion_sample sample={ray,distance,false};
        const henka_result result=henka_scene_test_opaque_occlusion(scene,camera,
            sandbox3d_authoring_object_get_entity(object),excluded,&sample,1U);
        if (result!=HENKA_SUCCESS) return result;
        if (sample.occluded) return HENKA_ERROR_UNKNOWN;
    }
    *out_id=id;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_modeling_selection_pick_visible_component(
    henka_scene* scene,const henka_camera* camera,sandbox3d_authoring_object* object,
    henka_entity excluded,henka_ray ray,float maximum_distance,bool xray_enabled,bool additive)
{
    uint32_t id;
    const henka_result result=sandbox3d_modeling_selection_find_visible_component(
        scene,camera,object,excluded,ray,maximum_distance,xray_enabled,&id);
    return result==HENKA_SUCCESS?sandbox3d_authoring_object_select_component(object,id,additive):result;
}

typedef struct sandbox3d_screen_edge
{
    henka_vec2 first,second;
    double first_depth,second_depth,screen_min,screen_max;
} sandbox3d_screen_edge;

typedef struct sandbox3d_screen_candidate
{
    uint32_t id;
    henka_vec2 sample;
    double distance_squared,view_depth;
} sandbox3d_screen_candidate;

/* Logical workspace sizes follow the topology cues already drawn by the
 * native viewport: loose vertex marker 6 + half its 5-unit outer stroke;
 * edge endpoint marker 4 + half its 3.5-unit active stroke, rounded up.
 * This is deliberate pointer slop in the UI, not a geometry/depth cap. */
static double sandbox3d_screen_component_radius(sandbox3d_authoring_selection_mode mode,float scale)
{
    return (mode==SANDBOX3D_AUTHORING_SELECTION_VERTEX?8.5:6.0)*fmax(1.0,(double)scale);
}

static double sandbox3d_screen_view_depth(const henka_camera* camera,henka_vec3 forward,henka_vec3 p)
{
    return ((double)p.x-camera->position.x)*forward.x+
        ((double)p.y-camera->position.y)*forward.y+
        ((double)p.z-camera->position.z)*forward.z;
}

static henka_vec3 sandbox3d_screen_lerp(henka_vec3 first,henka_vec3 second,double t)
{
    return (henka_vec3){
        (float)((double)first.x+((double)second.x-first.x)*t),
        (float)((double)first.y+((double)second.y-first.y)*t),
        (float)((double)first.z+((double)second.z-first.z)*t)};
}

static bool sandbox3d_screen_project_unclipped(const henka_camera_prepared_projection* projection,
    henka_vec3 world,henka_vec2* out)
{
    return henka_camera_world_to_screen_prepared(projection,world,out,NULL)==HENKA_SUCCESS;
}

static bool sandbox3d_screen_contains(henka_viewport viewport,henka_vec2 p)
{
    return isfinite(p.x)&&isfinite(p.y)&&p.x>=0&&p.y>=0&&p.x<=(float)viewport.width&&p.y<=(float)viewport.height;
}

bool sandbox3d_modeling_selection_project_point(const henka_camera* camera,henka_viewport viewport,
    henka_vec3 world,henka_vec2* out_screen)
{
    if(!out_screen||!henka_camera_is_valid(camera)||!henka_viewport_is_valid(viewport)) return false;
    henka_camera_prepared_projection projection;
    if(henka_camera_prepare_projection(camera,viewport.width,viewport.height,&projection)!=HENKA_SUCCESS)return false;
    const double depth=sandbox3d_screen_view_depth(camera,henka_camera_get_forward(camera),world);
    return isfinite(depth)&&depth>=camera->near_plane&&depth<=camera->far_plane&&
        sandbox3d_screen_project_unclipped(&projection,world,out_screen)&&
        sandbox3d_screen_contains(viewport,*out_screen);
}

/* Closed interval clipping, evaluated in double so tiny but nonzero
 * view-space directions remain valid. */
static bool sandbox3d_screen_clip_axis(double start,double delta,double min,double max,double* enter,double* exit)
{
    if(!isfinite(start)||!isfinite(delta)) return false;
    if(delta==0.) return start>=min&&start<=max;
    const double a=(min-start)/delta,b=(max-start)/delta;
    *enter=fmax(*enter,fmin(a,b));*exit=fmin(*exit,fmax(a,b));
    return *enter<=*exit;
}

static bool sandbox3d_screen_prepare_edge(const henka_camera* camera,henka_viewport viewport,
    const henka_camera_prepared_projection* projection,henka_vec3 forward,henka_vec3 world_first,henka_vec3 world_second,sandbox3d_screen_edge* out)
{
    const double z0=sandbox3d_screen_view_depth(camera,forward,world_first);
    const double z1=sandbox3d_screen_view_depth(camera,forward,world_second);
    double a=0.,b=1.;
    if(!sandbox3d_screen_clip_axis(z0,z1-z0,camera->near_plane,camera->far_plane,&a,&b))return false;
    const henka_vec3 first=sandbox3d_screen_lerp(world_first,world_second,a);
    const henka_vec3 second=sandbox3d_screen_lerp(world_first,world_second,b);
    out->first_depth=fmax(camera->near_plane,fmin(camera->far_plane,z0+(z1-z0)*a));
    out->second_depth=fmax(camera->near_plane,fmin(camera->far_plane,z0+(z1-z0)*b));
    if(!sandbox3d_screen_project_unclipped(projection,first,&out->first)||
        !sandbox3d_screen_project_unclipped(projection,second,&out->second))return false;
    out->screen_min=0.;out->screen_max=1.;
    return sandbox3d_screen_clip_axis(out->first.x,(double)out->second.x-out->first.x,0,viewport.width,&out->screen_min,&out->screen_max)&&
        sandbox3d_screen_clip_axis(out->first.y,(double)out->second.y-out->first.y,0,viewport.height,&out->screen_min,&out->screen_max);
}

bool sandbox3d_modeling_selection_project_edge(const henka_camera* camera,henka_viewport viewport,
    henka_vec3 first,henka_vec3 second,henka_vec2* out_first,henka_vec2* out_second)
{
    if(!out_first||!out_second||!henka_camera_is_valid(camera)||!henka_viewport_is_valid(viewport))return false;
    sandbox3d_screen_edge e;
    henka_camera_prepared_projection projection;
    if(henka_camera_prepare_projection(camera,viewport.width,viewport.height,&projection)!=HENKA_SUCCESS||
       !sandbox3d_screen_prepare_edge(camera,viewport,&projection,henka_camera_get_forward(camera),first,second,&e))return false;
    const double dx=(double)e.second.x-e.first.x,dy=(double)e.second.y-e.first.y;
    *out_first=(henka_vec2){(float)(e.first.x+dx*e.screen_min),(float)(e.first.y+dy*e.screen_min)};
    *out_second=(henka_vec2){(float)(e.first.x+dx*e.screen_max),(float)(e.first.y+dy*e.screen_max)};
    return true;
}

static bool sandbox3d_screen_same_world(henka_vec3 a,henka_vec3 b)
{
    return a.x==b.x&&a.y==b.y&&a.z==b.z;
}
static bool sandbox3d_screen_same_point(henka_vec2 a,henka_vec2 b)
{
    return a.x==b.x&&a.y==b.y;
}
static bool sandbox3d_screen_append_world(henka_vec3* points,size_t* count,henka_vec3 p)
{
    if(*count&&sandbox3d_screen_same_world(points[*count-1U],p))return true;
    if(*count>=SANDBOX3D_SCREEN_CLIPPED_TRIANGLE_VERTICES)
        return sandbox3d_screen_same_world(points[0],p);
    points[(*count)++]=p;return true;
}
static bool sandbox3d_screen_append_point(henka_vec2* points,size_t* count,henka_vec2 p)
{
    if(*count&&sandbox3d_screen_same_point(points[*count-1U],p))return true;
    if(*count>=SANDBOX3D_SCREEN_CLIPPED_TRIANGLE_VERTICES)
        return sandbox3d_screen_same_point(points[0],p);
    points[(*count)++]=p;return true;
}

size_t sandbox3d_modeling_selection_project_triangle(const henka_camera* camera,henka_viewport viewport,
    henka_vec3 first,henka_vec3 second,henka_vec3 third,
    henka_vec2 out_points[SANDBOX3D_SCREEN_CLIPPED_TRIANGLE_VERTICES])
{
    if(!out_points||!henka_camera_is_valid(camera)||!henka_viewport_is_valid(viewport))return 0U;
    henka_camera_prepared_projection projection;
    if(henka_camera_prepare_projection(camera,viewport.width,viewport.height,&projection)!=HENKA_SUCCESS)return 0U;
    henka_vec3 world[SANDBOX3D_SCREEN_CLIPPED_TRIANGLE_VERTICES]={first,second,third},staged_world[SANDBOX3D_SCREEN_CLIPPED_TRIANGLE_VERTICES];
    size_t count=3U;
    const henka_vec3 forward=henka_camera_get_forward(camera);
    for(size_t plane=0;plane<2U;++plane)
    {
        if(!count)return 0U;
        const double boundary=plane?camera->far_plane:camera->near_plane;
        size_t staged=0U;
        henka_vec3 a=world[count-1U];
        double za=sandbox3d_screen_view_depth(camera,forward,a);
        if(!isfinite(za))return 0U;
        bool inside_a=plane?za<=boundary:za>=boundary;
        for(size_t i=0;i<count;++i)
        {
            const henka_vec3 b=world[i];const double zb=sandbox3d_screen_view_depth(camera,forward,b);
            if(!isfinite(zb))return 0U;
            const bool inside_b=plane?zb<=boundary:zb>=boundary;
            if(inside_a!=inside_b)
            {
                if(!sandbox3d_screen_append_world(staged_world,&staged,
                    sandbox3d_screen_lerp(a,b,(boundary-za)/(zb-za))))return 0U;
            }
            if(inside_b)
            {
                if(!sandbox3d_screen_append_world(staged_world,&staged,b))return 0U;
            }
            a=b;za=zb;inside_a=inside_b;
        }
        if(staged>1U&&sandbox3d_screen_same_world(staged_world[0],staged_world[staged-1U]))--staged;
        count=staged;
        for(size_t i=0;i<count;++i)world[i]=staged_world[i];
    }
    for(size_t i=0;i<count;++i)
        if(!sandbox3d_screen_project_unclipped(&projection,world[i],&out_points[i]))return 0U;
    henka_vec2 staged_points[SANDBOX3D_SCREEN_CLIPPED_TRIANGLE_VERTICES];
    for(size_t plane=0;plane<4;++plane)
    {
        if(!count)return 0U;
        const bool vertical=plane>=2U,upper=(plane%2U)!=0;
        const double boundary=upper?(vertical?viewport.height:viewport.width):0.;
        size_t staged=0U;
        henka_vec2 a=out_points[count-1U];double v0=vertical?a.y:a.x;
        bool inside_a=upper?v0<=boundary:v0>=boundary;
        for(size_t i=0;i<count;++i)
        {
            const henka_vec2 b=out_points[i];const double v1=vertical?b.y:b.x;
            const bool inside_b=upper?v1<=boundary:v1>=boundary;
            if(inside_a!=inside_b)
            {
                const double t=(boundary-v0)/(v1-v0);
                const henka_vec2 clipped=vertical?(henka_vec2){(float)((double)a.x+((double)b.x-a.x)*t),(float)boundary}:
                    (henka_vec2){(float)boundary,(float)((double)a.y+((double)b.y-a.y)*t)};
                if(!sandbox3d_screen_append_point(staged_points,&staged,clipped))return 0U;
            }
            if(inside_b)
            {
                if(!sandbox3d_screen_append_point(staged_points,&staged,b))return 0U;
            }
            a=b;v0=v1;inside_a=inside_b;
        }
        if(staged>1U&&sandbox3d_screen_same_point(staged_points[0],staged_points[staged-1U]))--staged;
        count=staged;
        for(size_t i=0;i<count;++i)out_points[i]=staged_points[i];
    }
    return count>=3U?count:0U;
}

static void sandbox3d_screen_consider(sandbox3d_screen_candidate* best,uint32_t id,henka_vec2 sample,
    double distance_squared,double view_depth,double radius_squared)
{
    if(!isfinite(distance_squared)||!isfinite(view_depth)||distance_squared>radius_squared) return;
    if(best->id!=HENKA_AUTHORING_INVALID_ID&&
       (distance_squared>best->distance_squared||(distance_squared==best->distance_squared&&
        (view_depth>best->view_depth||(view_depth==best->view_depth&&id>=best->id)))))return;
    *best=(sandbox3d_screen_candidate){id,sample,distance_squared,view_depth};
}

static void sandbox3d_screen_consider_edge(const henka_camera* camera,henka_viewport viewport,
    const henka_camera_prepared_projection* projection,henka_vec3 forward,henka_vec2 pointer,henka_vec3 world_first,henka_vec3 world_second,uint32_t id,
    double radius_squared,sandbox3d_screen_candidate* best)
{
    sandbox3d_screen_edge e;
    if(!sandbox3d_screen_prepare_edge(camera,viewport,projection,forward,world_first,world_second,&e))return;
    const double dx=(double)e.second.x-e.first.x,dy=(double)e.second.y-e.first.y;
    const double ux=(double)pointer.x-e.first.x,uy=(double)pointer.y-e.first.y,length=dx*dx+dy*dy;
    const double nearest=length>0.?(ux*dx+uy*dy)/length:
        (e.first_depth<=e.second_depth?e.screen_min:e.screen_max);
    const double s=fmax(e.screen_min,fmin(e.screen_max,nearest));
    const double px=(double)e.first.x+dx*s,py=(double)e.first.y+dy*s;
    const double qx=pointer.x-px,qy=pointer.y-py;
    /* A projected perspective line is straight, but its depth is rational.
     * Derive the actual surface sample rather than interpolating world
     * distance linearly in screen space. Orthographic remains affine. */
    const double t=camera->projection_mode==HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC?s:
        s*e.first_depth/((1.-s)*e.second_depth+s*e.first_depth);
    const double z=(1.-t)*e.first_depth+t*e.second_depth;
    sandbox3d_screen_consider(best,id,(henka_vec2){(float)px,(float)py},qx*qx+qy*qy,z,radius_squared);
}

static henka_result sandbox3d_screen_candidate_visibility(henka_scene* scene,const henka_camera* camera,
    henka_viewport viewport,sandbox3d_authoring_object* object,henka_entity excluded,
    sandbox3d_authoring_selection_mode mode,const sandbox3d_screen_candidate* candidate,bool xray,
    uint32_t* out_id)
{
    if(candidate->id==HENKA_AUTHORING_INVALID_ID)return HENKA_ERROR_UNKNOWN;
    if(!xray)
    {
        henka_ray ray={0};float maximum=0.0f;
        const henka_result r=henka_camera_screen_pick_segment(camera,viewport.width,viewport.height,
            candidate->sample,&ray,&maximum);
        if(r!=HENKA_SUCCESS)return r;
        const double cosine=henka_vec3_dot(henka_camera_get_forward(camera),ray.direction);
        if(!(cosine>0.))return HENKA_ERROR_NUMERIC_RANGE;
        const double depth=fmax(camera->near_plane,fmin(camera->far_plane,candidate->view_depth));
        const float distance=(float)fmax(0.,fmin(maximum,(depth-camera->near_plane)/cosine));
        if(distance>0.)
        {
            /* The cursor may be several logical pixels from the geometry.
             * Visibility is evaluated at the actual nearest projected
             * component, not at an unrelated point beside an occluder. */
            if(mode==SANDBOX3D_AUTHORING_SELECTION_FACE)
            {
                uint32_t blocker=HENKA_AUTHORING_INVALID_ID;float blocker_distance=0.0f;
                const henka_result hit=sandbox3d_authoring_object_find_face_surface_distance(
                    object,ray,distance,&blocker,&blocker_distance,NULL,NULL);
                if(hit!=HENKA_SUCCESS&&hit!=HENKA_ERROR_UNKNOWN)return hit;
                const float tolerance=8.0f*FLT_EPSILON*distance;
                if(hit==HENKA_SUCCESS&&blocker_distance+tolerance<distance)return HENKA_ERROR_UNKNOWN;
            }
            else
            {
                bool blocked=false;
                const henka_result hit=sandbox3d_authoring_object_test_self_occlusion(object,ray,candidate->id,distance,&blocked);
                if(hit!=HENKA_SUCCESS)return hit;
                if(blocked)return HENKA_ERROR_UNKNOWN;
            }
            henka_scene_occlusion_sample sample={ray,distance,false};
            const henka_result hit=henka_scene_test_opaque_occlusion(scene,camera,
                sandbox3d_authoring_object_get_entity(object),excluded,&sample,1U);
            if(hit!=HENKA_SUCCESS)return hit;
            if(sample.occluded)return HENKA_ERROR_UNKNOWN;
        }
    }
    *out_id=candidate->id;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_modeling_selection_find_visible_component_at_screen(
    henka_scene* scene,const henka_camera* camera,henka_viewport viewport,henka_vec2 pointer,
    sandbox3d_authoring_object* object,henka_entity excluded,float interaction_scale,
    bool xray,uint32_t* out_id)
{
    if(!out_id)return HENKA_ERROR_INVALID_ARGUMENT;
    *out_id=HENKA_AUTHORING_INVALID_ID;
    sandbox3d_modeling_selection_facing facing={0};
    if(!scene||!object||!henka_camera_is_valid(camera)||!henka_viewport_is_valid(viewport)||
       !sandbox3d_screen_contains(viewport,pointer)||!isfinite(interaction_scale)||interaction_scale<=0||
       !(facing.mesh=sandbox3d_authoring_object_get_mesh(object))||
       henka_scene_get_entity_transform(scene,sandbox3d_authoring_object_get_entity(object),&facing.transform)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    facing.camera=camera;facing.mode=sandbox3d_authoring_object_get_selection_mode(object);
    if(facing.mode==SANDBOX3D_AUTHORING_SELECTION_FACE)
    {
        henka_ray ray={0};float maximum=0.0f,distance=0.0f;
        uint32_t id;
        const henka_result valid=henka_camera_screen_pick_segment(camera,viewport.width,viewport.height,pointer,&ray,&maximum);
        if(valid!=HENKA_SUCCESS)return valid;
        const henka_result hit=sandbox3d_authoring_object_find_face_surface_distance(object,ray,maximum,&id,&distance,
            xray?sandbox3d_modeling_selection_accept_front:NULL,&facing);
        if(hit==HENKA_SUCCESS)
        {
            if(!xray&&!sandbox3d_modeling_selection_accept_front(&facing,id))return HENKA_ERROR_UNKNOWN;
            if(!xray&&distance>0.)
            {
                henka_scene_occlusion_sample sample={ray,distance,false};
                const henka_result r=henka_scene_test_opaque_occlusion(scene,camera,
                    sandbox3d_authoring_object_get_entity(object),excluded,&sample,1U);
                if(r!=HENKA_SUCCESS)return r;
                if(sample.occluded)return HENKA_ERROR_UNKNOWN;
            }
            *out_id=id;
            return HENKA_SUCCESS;
        }
        if(hit!=HENKA_ERROR_UNKNOWN)return hit;
        /* No true surface hit: authored face boundary proximity below. */
    }
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(facing.mesh);
    const size_t slots=facing.mode==SANDBOX3D_AUTHORING_SELECTION_VERTEX?desc.max_vertices:
        facing.mode==SANDBOX3D_AUTHORING_SELECTION_EDGE?desc.max_edges:desc.max_faces;
    const double radius=sandbox3d_screen_component_radius(facing.mode,interaction_scale);
    const double radius_squared=radius*radius;
    const henka_vec3 forward=henka_camera_get_forward(camera);
    henka_camera_prepared_projection projection;
    const henka_result prepared=henka_camera_prepare_projection(camera,viewport.width,viewport.height,&projection);
    if(prepared!=HENKA_SUCCESS)return prepared;
    sandbox3d_screen_candidate best={HENKA_AUTHORING_INVALID_ID,{0,0},0.,0.};
    for(size_t slot=0;slot<slots;++slot)
    {
        uint32_t id=HENKA_AUTHORING_INVALID_ID;
        if(facing.mode==SANDBOX3D_AUTHORING_SELECTION_VERTEX)
        {
            if(henka_authoring_mesh_get_vertex_id_at(facing.mesh,slot,&id)!=HENKA_SUCCESS)continue;
            const henka_authoring_vertex* vertex=henka_authoring_mesh_get_vertex(facing.mesh,id);
            if(!vertex)continue;
            const henka_vec3 point=sandbox3d_modeling_selection_transform_point(facing.transform,vertex->position);
            const double z=sandbox3d_screen_view_depth(camera,forward,point);
            henka_vec2 screen={0};
            if(!isfinite(z)||z<camera->near_plane||z>camera->far_plane||
               !sandbox3d_screen_project_unclipped(&projection,point,&screen)||!sandbox3d_screen_contains(viewport,screen))continue;
            const double dx=(double)pointer.x-screen.x,dy=(double)pointer.y-screen.y,d=dx*dx+dy*dy;
            if(d>radius_squared||!sandbox3d_modeling_selection_accept_front(&facing,id))continue;
            sandbox3d_screen_consider(&best,id,screen,d,z,radius_squared);
        }
        else if(facing.mode==SANDBOX3D_AUTHORING_SELECTION_EDGE)
        {
            if(henka_authoring_mesh_get_edge_id_at(facing.mesh,slot,&id)!=HENKA_SUCCESS)continue;
            const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(facing.mesh,id);
            if(!edge)continue;
            const henka_authoring_vertex* a=henka_authoring_mesh_get_vertex(facing.mesh,edge->vertices[0]);
            const henka_authoring_vertex* b=henka_authoring_mesh_get_vertex(facing.mesh,edge->vertices[1]);
            if(!a||!b)continue;
            sandbox3d_screen_candidate possible={HENKA_AUTHORING_INVALID_ID,{0,0},0.,0.};
            sandbox3d_screen_consider_edge(camera,viewport,&projection,forward,pointer,
                sandbox3d_modeling_selection_transform_point(facing.transform,a->position),
                sandbox3d_modeling_selection_transform_point(facing.transform,b->position),id,radius_squared,&possible);
            if(possible.id!=HENKA_AUTHORING_INVALID_ID&&sandbox3d_modeling_selection_accept_front(&facing,id))
                sandbox3d_screen_consider(&best,id,possible.sample,possible.distance_squared,possible.view_depth,radius_squared);
        }
        else
        {
            if(henka_authoring_mesh_get_face_id_at(facing.mesh,slot,&id)!=HENKA_SUCCESS)continue;
            const henka_authoring_face* face=henka_authoring_mesh_get_face(facing.mesh,id);
            if(!face||!sandbox3d_modeling_selection_accept_front(&facing,id))continue;
            for(size_t j=0;j<face->corner_count;++j)
            {
                const henka_authoring_vertex* a=henka_authoring_mesh_get_vertex(facing.mesh,face->vertices[j]);
                const henka_authoring_vertex* b=henka_authoring_mesh_get_vertex(facing.mesh,face->vertices[(j+1U)%face->corner_count]);
                if(!a||!b)continue;
                sandbox3d_screen_consider_edge(camera,viewport,&projection,forward,pointer,
                    sandbox3d_modeling_selection_transform_point(facing.transform,a->position),
                    sandbox3d_modeling_selection_transform_point(facing.transform,b->position),id,radius_squared,&best);
            }
        }
    }
    return sandbox3d_screen_candidate_visibility(scene,camera,viewport,object,excluded,facing.mode,&best,xray,out_id);
}

henka_result sandbox3d_modeling_selection_pick_visible_component_at_screen(
    henka_scene* scene,const henka_camera* camera,henka_viewport viewport,henka_vec2 pointer,
    sandbox3d_authoring_object* object,henka_entity excluded,float interaction_scale,
    bool xray,bool additive)
{
    uint32_t id;
    const henka_result r=sandbox3d_modeling_selection_find_visible_component_at_screen(scene,camera,viewport,pointer,
        object,excluded,interaction_scale,xray,&id);
    return r==HENKA_SUCCESS?sandbox3d_authoring_object_select_component(object,id,additive):r;
}
