#include <henka/authoring_vegetation.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Vegetation regression line %d: %s\n", \
    __LINE__,#x); return false; } } while (0)

static bool check_render_mesh(const henka_authoring_mesh* mesh)
{
    const henka_authoring_mesh_counts counts =
        henka_authoring_mesh_get_counts(mesh);
    henka_authoring_render_data render = {0};
    bool passed = false;

    if (counts.faces == 0U ||
        counts.faces > SIZE_MAX / 3U)
        return false;

    const size_t count = counts.faces * 3U;

    if (count > SIZE_MAX / sizeof(*render.vertices) ||
        count > SIZE_MAX / sizeof(*render.indices))
        return false;

    render.vertices = malloc(count * sizeof(*render.vertices));
    render.indices = malloc(count * sizeof(*render.indices));
    render.vertex_capacity = count;
    render.index_capacity = count;

    if (!render.vertices || !render.indices)
        goto cleanup;

    if (henka_authoring_mesh_evaluate(mesh, &render) != HENKA_SUCCESS ||
        render.vertex_count != count ||
        render.index_count != count)
        goto cleanup;

    for (size_t i = 0U; i < count; ++i)
    {
        const henka_vec3 n = render.vertices[i].normal;
        const double length = sqrt(
            (double)n.x * n.x +
            (double)n.y * n.y +
            (double)n.z * n.z);

        if (!isfinite(length) ||
            fabs(length - 1.0) > 0.0001 ||
            render.indices[i] >= count)
            goto cleanup;
    }

    passed = true;

cleanup:
    free(render.indices);
    free(render.vertices);
    return passed;
}

static bool check_mesh(const henka_authoring_mesh* mesh,size_t vertices,size_t edges,
    size_t faces,bool tree)
{
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    CHECK(counts.vertices==vertices && counts.edges==edges && counts.faces==faces);
    CHECK(henka_authoring_mesh_validate(mesh));
    CHECK(check_render_mesh(mesh));
    size_t seams=0U,wood=0U,leaf=0U;
    double volume6=0.0;
    for (size_t i=0U;i<edges;++i)
    {
        henka_authoring_edge_id id;
        CHECK(henka_authoring_mesh_get_edge_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
        CHECK(edge && edge->face_count==2U);
        if (edge->seam) ++seams;
    }
    for (size_t i=0U;i<faces;++i)
    {
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        CHECK(f && f->corner_count==3U);
        CHECK(f->material_region<=1U);
        if (f->material_region==0U) ++wood; else ++leaf;
        for (size_t j=0U;j<3U;++j)
            CHECK(isfinite(f->uvs[j].x) && f->uvs[j].x>=0 && f->uvs[j].x<=1 &&
                isfinite(f->uvs[j].y) && f->uvs[j].y>=0 && f->uvs[j].y<=1);
        const henka_vec3 a=henka_authoring_mesh_get_vertex(mesh,f->vertices[0])->position;
        const henka_vec3 b=henka_authoring_mesh_get_vertex(mesh,f->vertices[1])->position;
        const henka_vec3 c=henka_authoring_mesh_get_vertex(mesh,f->vertices[2])->position;
        volume6+=(double)a.x*((double)b.y*c.z-(double)b.z*c.y)+
            (double)a.y*((double)b.z*c.x-(double)b.x*c.z)+
            (double)a.z*((double)b.x*c.y-(double)b.y*c.x);
    }
    CHECK(seams>0U && wood>0U && (tree?leaf>0U:leaf==0U));
    CHECK(isfinite(volume6) && volume6>0.0);
    return true;
}

static bool check_seed(const henka_authoring_mesh* a,const henka_authoring_mesh* b,bool same)
{
    const size_t count=henka_authoring_mesh_get_counts(a).vertices;
    CHECK(count==henka_authoring_mesh_get_counts(b).vertices);
    bool different=false;
    for (size_t i=0U;i<count;++i)
    {
        henka_authoring_vertex_id x,y;
        CHECK(henka_authoring_mesh_get_vertex_id_at(a,i,&x)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_get_vertex_id_at(b,i,&y)==HENKA_SUCCESS);
        CHECK(x==y);
        const henka_vec3 p=henka_authoring_mesh_get_vertex(a,x)->position;
        const henka_vec3 q=henka_authoring_mesh_get_vertex(b,y)->position;
        if (p.x!=q.x || p.y!=q.y || p.z!=q.z) different=true;
    }
    CHECK(different!=same);
    return true;
}

static bool test_tree(void)
{
    const henka_authoring_mesh_desc capacity={1024U,4096U,2048U,8U};
    henka_authoring_tree_desc desc={4.0f,0.2f,1.5f,4U,6U,12U};
    henka_authoring_mesh* a=NULL,*b=NULL,*c=NULL;
    CHECK(henka_authoring_mesh_create_tree(&capacity,&desc,&a)==HENKA_SUCCESS);
    CHECK(check_mesh(a,212U,576U,384U,true));
    CHECK(henka_authoring_mesh_create_tree(&capacity,&desc,&b)==HENKA_SUCCESS);
    CHECK(check_seed(a,b,true));
    desc.seed=13U;
    CHECK(henka_authoring_mesh_create_tree(&capacity,&desc,&c)==HENKA_SUCCESS);
    CHECK(check_seed(a,c,false));
    henka_authoring_mesh_destroy(a);
    henka_authoring_mesh_destroy(b);
    henka_authoring_mesh_destroy(c);
    a=NULL;
    const henka_authoring_mesh_desc tiny={32U,64U,32U,8U};
    CHECK(henka_authoring_mesh_create_tree(&tiny,&desc,&a)==HENKA_ERROR_LIMIT && !a);
    desc.branches=25U;
    CHECK(henka_authoring_mesh_create_tree(&capacity,&desc,&a)==HENKA_ERROR_INVALID_ARGUMENT && !a);
    return true;
}

static bool test_grass(void)
{
    const henka_authoring_mesh_desc capacity={1024U,4096U,2048U,8U};
    henka_authoring_grass_desc desc={0.7f,0.07f,0.3f,8U,42U};
    henka_authoring_mesh* a=NULL,*b=NULL,*c=NULL;
    CHECK(henka_authoring_mesh_create_grass(&capacity,&desc,&a)==HENKA_SUCCESS);
    CHECK(check_mesh(a,112U,288U,192U,false));
    CHECK(henka_authoring_mesh_create_grass(&capacity,&desc,&b)==HENKA_SUCCESS);
    CHECK(check_seed(a,b,true));
    desc.seed=43U;
    CHECK(henka_authoring_mesh_create_grass(&capacity,&desc,&c)==HENKA_SUCCESS);
    CHECK(check_seed(a,c,false));
    henka_authoring_mesh_destroy(a);
    henka_authoring_mesh_destroy(b);
    henka_authoring_mesh_destroy(c);
    a=NULL;
    const henka_authoring_mesh_desc tiny={32U,64U,32U,8U};
    CHECK(henka_authoring_mesh_create_grass(&tiny,&desc,&a)==HENKA_ERROR_LIMIT && !a);
    desc.height=0.0f;
    CHECK(henka_authoring_mesh_create_grass(&capacity,&desc,&a)==HENKA_ERROR_INVALID_ARGUMENT && !a);

    desc=(henka_authoring_grass_desc){0.65f,0.07f,0.32f,16U,42U};
    CHECK(henka_authoring_mesh_create_grass(&capacity,&desc,&a)==HENKA_SUCCESS);
    const bool rendered=check_mesh(a,224U,576U,384U,false);
    henka_authoring_mesh_destroy(a);
    CHECK(rendered);
    return true;
}

int main(void)
{
    return test_tree() && test_grass()?EXIT_SUCCESS:EXIT_FAILURE;
}
