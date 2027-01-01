#include <henka/authoring_sculpt.h>
#include <henka/memory.h>

#include <float.h>
#include <math.h>
#include <string.h>

#include "../core/checked.h"

#define SCULPT_MAX_SLOT_VISITS 4194304U

typedef struct sculpt_vec
{
    double x, y, z;
} sculpt_vec;

typedef struct sculpt_vertex
{
    henka_authoring_vertex_id id;
    size_t slot;
    sculpt_vec position;
    sculpt_vec normal;
    sculpt_vec neighbor_sum;
    size_t neighbors;
    bool surface;
    bool protected_feature;
    bool changed;
    bool moved_this_dab;
} sculpt_vertex;

static sculpt_vec sculpt_from_vec3(henka_vec3 v)
{
    return (sculpt_vec){v.x, v.y, v.z};
}

static sculpt_vec sculpt_add(sculpt_vec a, sculpt_vec b)
{
    return (sculpt_vec){a.x+b.x,a.y+b.y,a.z+b.z};
}

static sculpt_vec sculpt_subtract(sculpt_vec a, sculpt_vec b)
{
    return (sculpt_vec){a.x-b.x,a.y-b.y,a.z-b.z};
}

static sculpt_vec sculpt_scale(sculpt_vec v, double s)
{
    return (sculpt_vec){v.x*s,v.y*s,v.z*s};
}

static double sculpt_dot(sculpt_vec a, sculpt_vec b)
{
    return a.x*b.x+a.y*b.y+a.z*b.z;
}

static double sculpt_length(sculpt_vec v)
{
    return sqrt(sculpt_dot(v,v));
}

static sculpt_vec sculpt_cross(sculpt_vec a, sculpt_vec b)
{
    return (sculpt_vec){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}

static bool sculpt_finite(sculpt_vec v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static bool sculpt_float_range(sculpt_vec v)
{
    return sculpt_finite(v) && fabs(v.x)<=FLT_MAX && fabs(v.y)<=FLT_MAX && fabs(v.z)<=FLT_MAX;
}

static bool sculpt_uses_axis(henka_authoring_sculpt_mode mode)
{
    return mode==HENKA_AUTHORING_SCULPT_FLATTEN || mode==HENKA_AUTHORING_SCULPT_TWIST ||
        mode==HENKA_AUTHORING_SCULPT_TRIM;
}

static bool sculpt_valid_dab(const henka_authoring_sculpt_dab* dab)
{
    if (dab->mode < HENKA_AUTHORING_SCULPT_INFLATE ||
        dab->mode > HENKA_AUTHORING_SCULPT_RIDGE ||
        !sculpt_finite(sculpt_from_vec3(dab->center)) ||
        !sculpt_finite(sculpt_from_vec3(dab->direction)) ||
        !isfinite(dab->radius) || dab->radius<=0.0f ||
        !isfinite(dab->strength)) return false;
    if (dab->mode == HENKA_AUTHORING_SCULPT_INFLATE)
        return fabsf(dab->strength)<=dab->radius;
    if (dab->strength<0.0f || dab->strength>1.0f) return false;
    if (sculpt_uses_axis(dab->mode))
        return sculpt_length(sculpt_from_vec3(dab->direction))>0.0;
    if (dab->mode == HENKA_AUTHORING_SCULPT_GRAB)
        return sculpt_length(sculpt_from_vec3(dab->direction))<=dab->radius;
    return true;
}

typedef struct sculpt_edge { size_t a, b; bool surface; } sculpt_edge;
typedef struct sculpt_triangle_data { size_t v[3]; sculpt_vec normal; } sculpt_triangle_data;
typedef struct sculpt_face
{
    henka_authoring_face_id id;
    size_t corner_offset, corner_count, triangle_offset;
    sculpt_vec normal;
} sculpt_face;

static bool sculpt_dense_index(const henka_authoring_mesh* mesh,
    const sculpt_vertex* vertices, size_t count, henka_authoring_vertex_id id, size_t* index)
{
    size_t slot;
    if (henka_authoring_mesh_get_vertex_slot(mesh,id,&slot)!=HENKA_SUCCESS) return false;
    size_t lo=0U, hi=count;
    while (lo<hi)
    {
        const size_t mid=lo+(hi-lo)/2U;
        if (vertices[mid].slot<slot) lo=mid+1U; else hi=mid;
    }
    if (lo==count || vertices[lo].slot!=slot || vertices[lo].id!=id) return false;
    *index=lo;
    return true;
}

static bool sculpt_triangle(const sculpt_vertex* vertices,const sculpt_triangle_data* face,sculpt_vec* normal)
{
    const sculpt_vec a=vertices[face->v[0]].position;
    const sculpt_vec b=vertices[face->v[1]].position;
    const sculpt_vec c=vertices[face->v[2]].position;
    *normal=sculpt_cross(sculpt_subtract(b,a),sculpt_subtract(c,a));
    return sculpt_finite(*normal) && sculpt_length(*normal)>0.0;
}

/* Logical polygon normals weight each incident face once per vertex.
 * Use the renderer's tessellation for local inversion/collapse checks. No
 * diagonal becomes a source edge, and smoothing still follows logical edges. */
static henka_result sculpt_refresh_face(const henka_authoring_mesh* mesh,
    const sculpt_vertex* vertices, const size_t* corners, sculpt_face* face,
    sculpt_triangle_data* triangles, bool first)
{
    sculpt_triangle_data* local = triangles + face->triangle_offset;
    const size_t* loop = corners + face->corner_offset;
    const size_t count = face->corner_count - 2U;

    /* Triangular source meshes keep their original arithmetic and costs. */
    if (face->corner_count == 3U)
    {
        if (first)
            for (size_t k = 0; k < 3; ++k) local[0].v[k] = loop[k];
        sculpt_vec normal;
        if (!sculpt_triangle(vertices, &local[0], &normal) ||
            (!first && (sculpt_length(normal) < sculpt_length(face->normal) * 1e-6 ||
                sculpt_dot(face->normal, normal) <= 0.0)))
            return HENKA_ERROR_INVALID_ARGUMENT;
        local[0].normal = face->normal = normal;
        return HENKA_SUCCESS;
    }

    /* Check the old connectivity before accepting a new tessellation. */
    if (!first)
    {
        for (size_t i = 0; i < count; ++i)
        {
            sculpt_vec normal;
            const bool nonzero = sculpt_triangle(vertices, &local[i], &normal);
            const double old_length = sculpt_length(local[i].normal);
            if (!sculpt_finite(normal) ||
                (old_length > 0.0 && (!nonzero ||
                    sculpt_length(normal) < old_length * 1e-6 ||
                    sculpt_dot(local[i].normal, normal) <= 0.0)))
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    henka_authoring_triangle_corners* tessellation = NULL;
    henka_result result = henka_authoring_mesh_face_tessellation(mesh, face->id, &tessellation);
    if (result != HENKA_SUCCESS) return result;

    sculpt_vec sum = {0};
    for (size_t i = 0; i < count; ++i)
    {
        const henka_authoring_triangle_corners span = henka_authoring_triangle_at(tessellation, i);
        for (size_t k = 0; k < 3; ++k)
            local[i].v[k] = loop[span.corner[k]];
        const bool valid = sculpt_triangle(vertices, &local[i], &local[i].normal);
        if (!sculpt_finite(local[i].normal) || (!valid && face->corner_count == 3U))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            break;
        }
        sum = sculpt_add(sum, local[i].normal);
    }
    henka_free(tessellation);
    if (result != HENKA_SUCCESS) return result;
    const double length = sculpt_length(sum);
    if (!sculpt_finite(sum) || !(length > 0.0) ||
        (!first && (length < sculpt_length(face->normal) * 1e-6 ||
            sculpt_dot(face->normal, sum) <= 0.0)))
        return HENKA_ERROR_INVALID_ARGUMENT;

    for (size_t i = 0; i < count; ++i)
        if (sculpt_length(local[i].normal) > 0.0 &&
            sculpt_dot(local[i].normal, sum) <= 0.0)
            return HENKA_ERROR_INVALID_ARGUMENT;
    face->normal = sum;
    return HENKA_SUCCESS;
}

/* Enumerate physical slots once per stroke, retaining their traversal order.
 * Topology does not change during a stroke; subsequent dabs visit live data. */
static bool sculpt_prepare(const henka_authoring_mesh* mesh,
    const henka_authoring_mesh_desc* desc,const henka_authoring_mesh_counts* counts,
    sculpt_vertex* vertices,sculpt_edge* edges,sculpt_face* faces, size_t* corners)
{
    size_t n=0U;
    for (size_t i=0U;i<desc->max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        if (n>=counts->vertices) return false;
        vertices[n].id=id;
        vertices[n++].slot=i;
    }
    if (n!=counts->vertices) return false;
    n=0U;
    size_t corner_offset=0U, triangle_offset=0U;
    for (size_t i=0U;i<desc->max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,id);
        if (n>=counts->faces || !face || face->corner_count<3U) return false;
        faces[n].id = id;
        faces[n].corner_offset = corner_offset;
        faces[n].triangle_offset = triangle_offset;
        faces[n].corner_count = face->corner_count;
        for (size_t j=0U;j<face->corner_count;++j)
        {
            size_t vertex;
            if (!sculpt_dense_index(mesh,vertices,counts->vertices,face->vertices[j],&vertex))
                return false;
            corners[corner_offset++] = vertex;
            vertices[vertex].surface=true;
        }
        triangle_offset += face->corner_count-2U;
        ++n;
    }
    if (n!=counts->faces) return false;
    n=0U;
    for (size_t i=0U;i<desc->max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
        size_t a,b;
        if (n>=counts->edges || !edge ||
            !sculpt_dense_index(mesh,vertices,counts->vertices,edge->vertices[0],&a) ||
            !sculpt_dense_index(mesh,vertices,counts->vertices,edge->vertices[1],&b)) return false;
        edges[n++]=(sculpt_edge){a,b,edge->face_count!=0U};
        if (edge->face_count!=0U)
        {
            ++vertices[a].neighbors;
            ++vertices[b].neighbors;
        }
        if (edge->hard || edge->seam || edge->face_count!=2U)
        {
            vertices[a].protected_feature=true;
            vertices[b].protected_feature=true;
        }
    }
    return n==counts->edges;
}

static sculpt_vec sculpt_reflect(sculpt_vec v, uint32_t reflection)
{
    if (reflection & HENKA_AUTHORING_SCULPT_SYMMETRY_X) v.x=-v.x;
    if (reflection & HENKA_AUTHORING_SCULPT_SYMMETRY_Y) v.y=-v.y;
    if (reflection & HENKA_AUTHORING_SCULPT_SYMMETRY_Z) v.z=-v.z;
    return v;
}

typedef struct sculpt_brush_image
{
    sculpt_vec center;
    sculpt_vec direction;
} sculpt_brush_image;

/* Three independent binary reflection axes have exactly eight images.
 * The twist axis is an axial vector; odd reflections reverse handedness. */
static size_t sculpt_brush_images(const henka_authoring_sculpt_dab* dab,
    uint32_t symmetry_axes, sculpt_brush_image images[8])
{
    const sculpt_vec center=sculpt_from_vec3(dab->center);
    sculpt_vec direction=sculpt_from_vec3(dab->direction);
    if (sculpt_uses_axis(dab->mode))
        direction=sculpt_scale(direction,1.0/sculpt_length(direction));
    size_t count=0U;
    for (uint32_t reflection=0U;reflection<8U;++reflection)
    {
        if (reflection & ~symmetry_axes) continue;
        sculpt_vec axis=sculpt_reflect(direction,reflection);
        const unsigned parity=((reflection & HENKA_AUTHORING_SCULPT_SYMMETRY_X)!=0U) ^
            ((reflection & HENKA_AUTHORING_SCULPT_SYMMETRY_Y)!=0U) ^
            ((reflection & HENKA_AUTHORING_SCULPT_SYMMETRY_Z)!=0U);
        if (parity && dab->mode==HENKA_AUTHORING_SCULPT_TWIST)
            axis=sculpt_scale(axis,-1.0);
        images[count++]=(sculpt_brush_image){sculpt_reflect(center,reflection),axis};
    }
    return count;
}

static henka_result sculpt_vertex_displacement(const henka_authoring_sculpt_dab* dab,
    const sculpt_vertex* v, sculpt_vec radial, sculpt_vec direction, double weight,
    sculpt_vec* out_displacement)
{
    sculpt_vec displacement={0};
    switch (dab->mode)
    {
    case HENKA_AUTHORING_SCULPT_INFLATE:
    {
        const double length=sculpt_length(v->normal);
        if (!isfinite(length) || length<=0.0) return HENKA_ERROR_INVALID_ARGUMENT;
        displacement=sculpt_scale(v->normal,weight/length);
        break;
    }
    case HENKA_AUTHORING_SCULPT_SMOOTH:
        if (!v->neighbors) return HENKA_ERROR_INVALID_ARGUMENT;
        displacement=sculpt_scale(sculpt_subtract(
            sculpt_scale(v->neighbor_sum,1.0/(double)v->neighbors),v->position),weight);
        break;
    case HENKA_AUTHORING_SCULPT_FLATTEN:
    case HENKA_AUTHORING_SCULPT_TRIM:
    {
        const double height=sculpt_dot(radial,direction);
        if (dab->mode==HENKA_AUTHORING_SCULPT_TRIM && height<=0.0) break;
        displacement=sculpt_scale(direction,-weight*height);
        break;
    }
    case HENKA_AUTHORING_SCULPT_TWIST:
    {
        /* Rodrigues rotation leaves the component along the axis intact. */
        const double angle=weight*1.5707963267948966;
        const double half_sine=sin(angle*0.5);
        const sculpt_vec perpendicular=sculpt_subtract(radial,
            sculpt_scale(direction,sculpt_dot(direction,radial)));
        displacement=sculpt_add(sculpt_scale(perpendicular,-2.0*half_sine*half_sine),
            sculpt_scale(sculpt_cross(direction,radial),sin(angle)));
        break;
    }
    case HENKA_AUTHORING_SCULPT_PINCH:
    case HENKA_AUTHORING_SCULPT_SPREAD:
    case HENKA_AUTHORING_SCULPT_RELAX:
    case HENKA_AUTHORING_SCULPT_POLISH:
    case HENKA_AUTHORING_SCULPT_CREASE:
    case HENKA_AUTHORING_SCULPT_RIDGE:
    {
        const double length=sculpt_length(v->normal);
        if (!isfinite(length) || length<=0.0) return HENKA_ERROR_INVALID_ARGUMENT;
        const sculpt_vec normal=sculpt_scale(v->normal,1.0/length);
        if (dab->mode==HENKA_AUTHORING_SCULPT_RELAX || dab->mode==HENKA_AUTHORING_SCULPT_POLISH)
        {
            if (!v->neighbors) return HENKA_ERROR_INVALID_ARGUMENT;
            const sculpt_vec delta=sculpt_subtract(
                sculpt_scale(v->neighbor_sum,1.0/(double)v->neighbors),v->position);
            const sculpt_vec height=sculpt_scale(normal,sculpt_dot(delta,normal));
            displacement=sculpt_scale(dab->mode==HENKA_AUTHORING_SCULPT_POLISH ?
                height : sculpt_subtract(delta,height),weight);
        }
        else
        {
            const sculpt_vec tangent=sculpt_subtract(radial,
                sculpt_scale(normal,sculpt_dot(radial,normal)));
            displacement=sculpt_scale(tangent,dab->mode==HENKA_AUTHORING_SCULPT_SPREAD ?
                weight : -weight);
            if (dab->mode==HENKA_AUTHORING_SCULPT_CREASE || dab->mode==HENKA_AUTHORING_SCULPT_RIDGE)
            {
                const double sign=dab->mode==HENKA_AUTHORING_SCULPT_RIDGE ? 1.0 : -1.0;
                displacement=sculpt_add(displacement,sculpt_scale(normal,sign*weight*dab->radius*0.25));
            }
        }
        break;
    }
    case HENKA_AUTHORING_SCULPT_GRAB:
        displacement=sculpt_scale(direction,weight);
        break;
    default: return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_displacement=displacement;
    return HENKA_SUCCESS;
}

static henka_result sculpt_apply_dab(henka_authoring_mesh* mesh,
    const henka_authoring_mesh_counts* counts, const henka_authoring_sculpt_dab* dab,
    uint32_t symmetry_axes, sculpt_vertex* vertices, const sculpt_edge* edges, sculpt_face* faces,
    const size_t* corners, sculpt_triangle_data* triangles, bool first)
{
    sculpt_brush_image images[8];
    const size_t image_count=sculpt_brush_images(dab,symmetry_axes,images);
    const bool needs_normal=dab->mode==HENKA_AUTHORING_SCULPT_INFLATE ||
        dab->mode==HENKA_AUTHORING_SCULPT_PINCH || dab->mode==HENKA_AUTHORING_SCULPT_SPREAD ||
        dab->mode==HENKA_AUTHORING_SCULPT_RELAX || dab->mode==HENKA_AUTHORING_SCULPT_POLISH ||
        dab->mode==HENKA_AUTHORING_SCULPT_CREASE || dab->mode==HENKA_AUTHORING_SCULPT_RIDGE;
    const bool needs_neighbors=dab->mode==HENKA_AUTHORING_SCULPT_SMOOTH ||
        dab->mode==HENKA_AUTHORING_SCULPT_RELAX || dab->mode==HENKA_AUTHORING_SCULPT_POLISH;
    /* Initial positions are from the private candidate. Only this stroke
     * mutates it, and accepted writes update the mirror from the exact
     * stored float position. The previous dab's validation produces the
     * next dab's baseline face normals with the same arithmetic. */
    if (first || needs_normal || needs_neighbors)
        for (size_t i=0U;i<counts->vertices;++i)
        {
            if (first)
            {
                const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,vertices[i].id);
                if (!v) return HENKA_ERROR_INVALID_ARGUMENT;
                vertices[i].position=sculpt_from_vec3(v->position);
            }
            if (needs_normal) vertices[i].normal=(sculpt_vec){0};
            if (needs_neighbors) vertices[i].neighbor_sum=(sculpt_vec){0};
        }
    if (first || needs_normal)
        for (size_t i=0U;i<counts->faces;++i)
        {
            if (first)
            {
                const henka_result prepared = sculpt_refresh_face(mesh, vertices, corners, &faces[i], triangles, true);
                if (prepared != HENKA_SUCCESS) return prepared;
            }
            if (needs_normal)
                for (size_t j=0U;j<faces[i].corner_count;++j)
                {
                    sculpt_vertex* v=&vertices[corners[faces[i].corner_offset+j]];
                    v->normal=sculpt_add(v->normal,faces[i].normal);
                }
        }
    if (needs_neighbors)
        for (size_t i=0U;i<counts->edges;++i)
        {
            if (!edges[i].surface) continue;
            const size_t a=edges[i].a,b=edges[i].b;
            vertices[a].neighbor_sum=sculpt_add(vertices[a].neighbor_sum,vertices[b].position);
            vertices[b].neighbor_sum=sculpt_add(vertices[b].neighbor_sum,vertices[a].position);
        }
    for (size_t i=0U;i<counts->vertices;++i)
    {
        sculpt_vertex* v=&vertices[i];
        v->moved_this_dab=false;
        if (!v->surface || (dab->preserve_features && v->protected_feature)) continue;
        /* All mirrored evaluations use the same per-dab vertex and
         * prepared normals/neighbors, before a single position publication.
         * An overlap is not a sequence of duplicated dabs. */
        size_t closest[8], closest_count=0U;
        sculpt_vec radials[8];
        double distance=INFINITY;
        for (size_t image=0U;image<image_count;++image)
        {
            radials[image]=sculpt_subtract(v->position,images[image].center);
            const double candidate_distance=sculpt_length(radials[image]);
            if (candidate_distance<distance)
            {
                distance=candidate_distance;
                closest_count=0U;
            }
            if (candidate_distance==distance)
                closest[closest_count++]=image;
        }
        if (!closest_count || distance>=dab->radius) continue;
        const double t=1.0-distance/dab->radius;
        const double weight=t*t*(3.0-2.0*t)*dab->strength;
        if (weight==0.0) continue;
        sculpt_vec displacement={0};
        for (size_t j=0U;j<closest_count;++j)
        {
            const sculpt_brush_image* image=&images[closest[j]];
            sculpt_vec part;
            const henka_result evaluated=sculpt_vertex_displacement(dab,v,
                radials[closest[j]],image->direction,weight,&part);
            if (evaluated!=HENKA_SUCCESS) return evaluated;
            displacement=j==0U?part:sculpt_add(displacement,part);
        }
        if (closest_count>1U)
            displacement=sculpt_scale(displacement,1.0/(double)closest_count);
        /* Lock exact plane vertices even on an asymmetric source surface.
         * No tolerance-based snapping or topology changes are introduced. */
        if ((symmetry_axes&HENKA_AUTHORING_SCULPT_SYMMETRY_X) && v->position.x==0.0) displacement.x=0.0;
        if ((symmetry_axes&HENKA_AUTHORING_SCULPT_SYMMETRY_Y) && v->position.y==0.0) displacement.y=0.0;
        if ((symmetry_axes&HENKA_AUTHORING_SCULPT_SYMMETRY_Z) && v->position.z==0.0) displacement.z=0.0;
        const sculpt_vec next=sculpt_add(v->position,displacement);
        if (!sculpt_float_range(next)) return HENKA_ERROR_NUMERIC_RANGE;
        const henka_vec3 position={(float)next.x,(float)next.y,(float)next.z};
        if (position.x==(float)v->position.x && position.y==(float)v->position.y &&
            position.z==(float)v->position.z) continue;
        const henka_result result=henka_authoring_mesh_set_vertex_position(mesh,v->id,position);
        if (result!=HENKA_SUCCESS) return result;
        v->changed=true;
        v->moved_this_dab=true;
        v->position=sculpt_from_vec3(position);
    }
    for (size_t i=0U;i<counts->edges;++i)
    {
        if (sculpt_length(sculpt_subtract(vertices[edges[i].a].position,
            vertices[edges[i].b].position))<=0.0) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t i=0U;i<counts->faces;++i)
    {
        /* The baseline already validated every face. A polygon whose
         * corners did not move retains its exact tessellation and normal. */
        if (faces[i].corner_count > 3U)
        {
            const size_t* loop = corners + faces[i].corner_offset;
            size_t j = 0U;
            while (j < faces[i].corner_count && !vertices[loop[j]].moved_this_dab) ++j;
            if (j == faces[i].corner_count) continue;
        }
        const henka_result validated = sculpt_refresh_face(
            mesh, vertices, corners, &faces[i], triangles, false);
        if (validated != HENKA_SUCCESS) return validated;
    }
    return HENKA_SUCCESS;
}

size_t henka_authoring_mesh_sculpt_capacity(const henka_authoring_mesh* mesh)
{
    return henka_authoring_mesh_sculpt_capacity_with_symmetry(mesh,0U);
}

henka_result henka_authoring_mesh_sculpt_stroke_with_symmetry(
    henka_authoring_mesh* mesh,const henka_authoring_sculpt_dab* dabs,
    size_t dab_count,uint32_t symmetry_axes,henka_authoring_sculpt_report* out_report)
{
    const uint32_t known_axes=HENKA_AUTHORING_SCULPT_SYMMETRY_X |
        HENKA_AUTHORING_SCULPT_SYMMETRY_Y | HENKA_AUTHORING_SCULPT_SYMMETRY_Z;
    henka_authoring_sculpt_report report={0};
    if (out_report) *out_report=report;
    if (!mesh || !dabs || !dab_count || (symmetry_axes & ~known_axes) ||
        !henka_authoring_mesh_validate(mesh)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    if (!counts.faces) return HENKA_ERROR_INVALID_ARGUMENT;
    /* The caller owns the complete path. Scratch storage scales with live
     * topology alone, so a frame scheduling hint cannot limit this transaction. */
    if (dab_count > SIZE_MAX / sizeof(*dabs)) return HENKA_ERROR_LIMIT;
    for (size_t i=0U;i<dab_count;++i)
        if (!sculpt_valid_dab(&dabs[i])) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t corner_count = 0U, triangle_count = 0U;
    for (size_t slot = 0; slot < desc.max_faces; ++slot)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh, slot, &id) != HENKA_SUCCESS) continue;
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, id);
        if (!face || face->corner_count < 3U) return HENKA_ERROR_INVALID_ARGUMENT;
        if (!henka_checked_size_add(corner_count, face->corner_count, &corner_count) ||
            !henka_checked_size_add(triangle_count, face->corner_count - 2U, &triangle_count))
            return HENKA_ERROR_LIMIT;
    }
    size_t* corners = henka_calloc(corner_count, sizeof(*corners));
    sculpt_triangle_data* triangles = henka_calloc(triangle_count, sizeof(*triangles));
    sculpt_vertex* vertices=henka_calloc(counts.vertices,sizeof(*vertices));
    sculpt_face* faces=henka_calloc(counts.faces,sizeof(*faces));
    sculpt_edge* edges=henka_calloc(counts.edges,sizeof(*edges));
    henka_authoring_mesh* candidate=NULL;
    henka_result result=HENKA_ERROR_OUT_OF_MEMORY;
    if (vertices && faces && edges && corners && triangles)
    {
        result=sculpt_prepare(mesh,&desc,&counts,vertices,edges,faces,corners)
            ? henka_authoring_mesh_clone(mesh,&candidate) : HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t i=0U;i<dab_count && result==HENKA_SUCCESS;++i)
        {
            result=sculpt_apply_dab(candidate,&counts,&dabs[i],symmetry_axes,vertices,edges,faces,corners,triangles,i==0U);
            if (result==HENKA_SUCCESS) ++report.applied_dabs;
        }
        if (result==HENKA_SUCCESS && !henka_authoring_mesh_validate(candidate))
            result=HENKA_ERROR_INVALID_ARGUMENT;
        if (result==HENKA_SUCCESS)
        {
            for (size_t i=0U;i<counts.vertices;++i)
                if (vertices[i].changed) ++report.changed_vertices;
            if (report.changed_vertices) result=henka_authoring_mesh_copy(mesh,candidate);
        }
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(edges);
    henka_free(faces);
    henka_free(corners);
    henka_free(triangles);
    henka_free(vertices);
    if (result==HENKA_SUCCESS && out_report) *out_report=report;
    return result;
}

henka_result henka_authoring_mesh_sculpt_stroke(
    henka_authoring_mesh* mesh,const henka_authoring_sculpt_dab* dabs,
    size_t dab_count,henka_authoring_sculpt_report* out_report)
{
    return henka_authoring_mesh_sculpt_stroke_with_symmetry(mesh,dabs,dab_count,0U,out_report);
}

size_t henka_authoring_mesh_sculpt_capacity_with_symmetry(
    const henka_authoring_mesh* mesh,uint32_t symmetry_axes)
{
    const uint32_t known_axes=HENKA_AUTHORING_SCULPT_SYMMETRY_X |
        HENKA_AUTHORING_SCULPT_SYMMETRY_Y | HENKA_AUTHORING_SCULPT_SYMMETRY_Z;
    if (!mesh || (symmetry_axes & ~known_axes)) return 0U;
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    const size_t budget=SCULPT_MAX_SLOT_VISITS/2U;
    size_t images=1U,work;
    for (uint32_t axis=1U;axis<=HENKA_AUTHORING_SCULPT_SYMMETRY_Z;axis<<=1U)
        if (symmetry_axes & axis) images*=2U;
    /* Existing frame scheduling budget, charging each reflected spatial
     * comparison and a single shared topology preparation/validation. */
    if (!counts.faces || !henka_checked_size_multiply(counts.vertices,images,&work) ||
        !henka_checked_size_add(work,counts.faces,&work) ||
        !henka_checked_size_add(work,counts.edges,&work) || work>budget) return 0U;
    return budget/work;
}
