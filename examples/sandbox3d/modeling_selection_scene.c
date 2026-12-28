#include "modeling_selection_scene.h"

#include <math.h>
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
        float depth, distance;
        float pick_length;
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
    float distance;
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
