#include <henka/authoring_sculpt.h>
#include <henka/memory.h>

#include <float.h>
#include <math.h>
#include <string.h>

#define SCULPT_MAX_SLOT_VISITS 4194304U

typedef struct sculpt_vec
{
    double x, y, z;
} sculpt_vec;

typedef struct sculpt_vertex
{
    henka_authoring_vertex_id id;
    sculpt_vec position;
    sculpt_vec normal;
    sculpt_vec neighbor_sum;
    size_t neighbors;
    bool surface;
    bool protected_feature;
    bool changed;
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

static bool sculpt_triangle(const henka_authoring_mesh* mesh,
    const henka_authoring_face* face, size_t slots[3], sculpt_vec* normal)
{
    sculpt_vec p[3];
    if (!face || face->corner_count!=3U) return false;
    for (size_t i=0U;i<3U;++i)
    {
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,face->vertices[i]);
        if (!v || henka_authoring_mesh_get_vertex_slot(mesh,v->id,&slots[i])!=HENKA_SUCCESS)
            return false;
        p[i]=sculpt_from_vec3(v->position);
    }
    *normal=sculpt_cross(sculpt_subtract(p[1],p[0]),sculpt_subtract(p[2],p[0]));
    return sculpt_finite(*normal) && sculpt_length(*normal)>0.0;
}

static henka_result sculpt_apply_dab(henka_authoring_mesh* mesh,
    const henka_authoring_mesh_desc* desc, const henka_authoring_sculpt_dab* dab,
    sculpt_vertex* vertices, sculpt_vec* face_normals)
{
    const sculpt_vec center=sculpt_from_vec3(dab->center);
    sculpt_vec direction=sculpt_from_vec3(dab->direction);
    if (sculpt_uses_axis(dab->mode))
        direction=sculpt_scale(direction,1.0/sculpt_length(direction));
    for (size_t i=0U;i<desc->max_vertices;++i)
    {
        const bool changed=vertices[i].changed;
        vertices[i]=(sculpt_vertex){0};
        vertices[i].changed=changed;
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,id);
        if (!v) return HENKA_ERROR_INVALID_ARGUMENT;
        vertices[i].id=id;
        vertices[i].position=sculpt_from_vec3(v->position);
    }
    for (size_t i=0U;i<desc->max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        size_t slots[3];
        if (!sculpt_triangle(mesh,henka_authoring_mesh_get_face(mesh,id),slots,&face_normals[i]))
            return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0U;j<3U;++j)
        {
            if (slots[j]>=desc->max_vertices) return HENKA_ERROR_INVALID_ARGUMENT;
            vertices[slots[j]].surface=true;
            vertices[slots[j]].normal=sculpt_add(vertices[slots[j]].normal,face_normals[i]);
        }
    }
    for (size_t i=0U;i<desc->max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
        size_t a,b;
        if (!edge ||
            henka_authoring_mesh_get_vertex_slot(mesh,edge->vertices[0],&a)!=HENKA_SUCCESS ||
            henka_authoring_mesh_get_vertex_slot(mesh,edge->vertices[1],&b)!=HENKA_SUCCESS ||
            a>=desc->max_vertices || b>=desc->max_vertices)
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (edge->face_count==0U)
        {
            /* Preserve wire attachment endpoints in feature-protected strokes. */
            vertices[a].protected_feature=true;
            vertices[b].protected_feature=true;
            continue;
        }
        vertices[a].neighbor_sum=sculpt_add(vertices[a].neighbor_sum,vertices[b].position);
        vertices[b].neighbor_sum=sculpt_add(vertices[b].neighbor_sum,vertices[a].position);
        ++vertices[a].neighbors;
        ++vertices[b].neighbors;
        if (edge->hard || edge->seam || edge->face_count!=2U)
        {
            vertices[a].protected_feature=true;
            vertices[b].protected_feature=true;
        }
    }
    for (size_t i=0U;i<desc->max_vertices;++i)
    {
        sculpt_vertex* v=&vertices[i];
        if (!v->surface || (dab->preserve_features && v->protected_feature)) continue;
        const sculpt_vec radial=sculpt_subtract(v->position,center);
        const double distance=sculpt_length(radial);
        if (distance>=dab->radius) continue;
        const double t=1.0-distance/dab->radius;
        const double weight=t*t*(3.0-2.0*t)*dab->strength;
        if (weight==0.0) continue;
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
            if (dab->mode==HENKA_AUTHORING_SCULPT_TRIM && height<=0.0) continue;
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
        const sculpt_vec next=sculpt_add(v->position,displacement);
        if (!sculpt_float_range(next)) return HENKA_ERROR_NUMERIC_RANGE;
        const henka_vec3 position={(float)next.x,(float)next.y,(float)next.z};
        if (position.x==(float)v->position.x && position.y==(float)v->position.y &&
            position.z==(float)v->position.z) continue;
        const henka_result result=henka_authoring_mesh_set_vertex_position(mesh,v->id,position);
        if (result!=HENKA_SUCCESS) return result;
        v->changed=true;
    }
    for (size_t i=0U;i<desc->max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
        if (!edge) return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_authoring_vertex* a=henka_authoring_mesh_get_vertex(mesh,edge->vertices[0]);
        const henka_authoring_vertex* b=henka_authoring_mesh_get_vertex(mesh,edge->vertices[1]);
        if (!a || !b || sculpt_length(sculpt_subtract(
            sculpt_from_vec3(a->position),sculpt_from_vec3(b->position)))<=0.0)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t i=0U;i<desc->max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        size_t slots[3];
        sculpt_vec normal;
        if (!sculpt_triangle(mesh,henka_authoring_mesh_get_face(mesh,id),slots,&normal))
            return HENKA_ERROR_INVALID_ARGUMENT;
        const double old_length=sculpt_length(face_normals[i]);
        const double new_length=sculpt_length(normal);
        /* Reject nearly collapsed triangles and turns of 90 degrees or more
         * at the actual stored float positions. */
        if (new_length<old_length*1e-6 ||
            sculpt_dot(face_normals[i],normal)<=0.0)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_sculpt_stroke(
    henka_authoring_mesh* mesh,const henka_authoring_sculpt_dab* dabs,
    size_t dab_count,henka_authoring_sculpt_report* out_report)
{
    henka_authoring_sculpt_report report={0};
    if (out_report) *out_report=report;
    if (!mesh || !dabs || !dab_count || dab_count>HENKA_AUTHORING_SCULPT_MAX_DABS ||
        !henka_authoring_mesh_validate(mesh)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    if (!counts.faces) return HENKA_ERROR_INVALID_ARGUMENT;
    /* Descriptor limits are already validated by the source mesh. */
    const size_t slots=2U*desc.max_vertices+2U*desc.max_faces+2U*desc.max_edges;
    if (slots>SCULPT_MAX_SLOT_VISITS/dab_count) return HENKA_ERROR_LIMIT;
    for (size_t i=0U;i<dab_count;++i)
        if (!sculpt_valid_dab(&dabs[i])) return HENKA_ERROR_INVALID_ARGUMENT;
    sculpt_vertex* vertices=henka_calloc(desc.max_vertices,sizeof(*vertices));
    sculpt_vec* face_normals=henka_calloc(desc.max_faces,sizeof(*face_normals));
    henka_authoring_mesh* candidate=NULL;
    henka_result result=HENKA_ERROR_OUT_OF_MEMORY;
    if (vertices && face_normals)
    {
        result=henka_authoring_mesh_clone(mesh,&candidate);
        for (size_t i=0U;i<dab_count && result==HENKA_SUCCESS;++i)
        {
            result=sculpt_apply_dab(candidate,&desc,&dabs[i],vertices,face_normals);
            if (result==HENKA_SUCCESS) ++report.applied_dabs;
        }
        if (result==HENKA_SUCCESS && !henka_authoring_mesh_validate(candidate))
            result=HENKA_ERROR_INVALID_ARGUMENT;
        if (result==HENKA_SUCCESS)
        {
            for (size_t i=0U;i<desc.max_vertices;++i)
                if (vertices[i].changed) ++report.changed_vertices;
            if (report.changed_vertices) result=henka_authoring_mesh_copy(mesh,candidate);
        }
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(face_normals);
    henka_free(vertices);
    if (result==HENKA_SUCCESS && out_report) *out_report=report;
    return result;
}
