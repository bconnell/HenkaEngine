#include <henka/authoring_vegetation.h>
#include <henka/memory.h>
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

    if (counts.faces == 0U || counts.faces > SIZE_MAX / 6U) return false;
    size_t corners=0U,indices=0U;
    for(size_t i=0U;i<counts.faces;++i)
    {
        henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS)return false;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        if(!f || f->corner_count<3U || f->corner_count>4U)return false;
        corners+=f->corner_count;indices+=(f->corner_count-2U)*3U;
    }
    if (corners > SIZE_MAX / sizeof(*render.vertices) ||
        indices > SIZE_MAX / sizeof(*render.indices)) return false;
    render.vertices = malloc(corners * sizeof(*render.vertices));
    render.indices = malloc(indices * sizeof(*render.indices));
    render.vertex_capacity = corners;
    render.index_capacity = indices;
    if (!render.vertices || !render.indices) goto cleanup;
    if (henka_authoring_mesh_evaluate(mesh, &render) != HENKA_SUCCESS ||
        render.vertex_count != corners || render.index_count != indices) goto cleanup;
    for (size_t i = 0U; i < corners; ++i)
    {
        const henka_vec3 n = render.vertices[i].normal;
        const double length = sqrt(
            (double)n.x * n.x +
            (double)n.y * n.y +
            (double)n.z * n.z);

        if (!isfinite(length) ||
            fabs(length - 1.0) > 0.0001)
            goto cleanup;
    }

    for(size_t i=0U;i<indices;++i)if(render.indices[i]>=corners)goto cleanup;
    passed = true;

cleanup:
    free(render.indices);
    free(render.vertices);
    return passed;
}

static bool check_mesh(const henka_authoring_mesh* mesh,size_t vertices,size_t edges,
    size_t faces,bool tree,size_t triangles)
{
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    CHECK(counts.vertices==vertices && counts.edges==edges && counts.faces==faces);
    CHECK(henka_authoring_mesh_validate(mesh));
    CHECK(check_render_mesh(mesh));
    size_t seams=0U,wood=0U,leaf=0U,tris=0U;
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
        CHECK(f && (f->corner_count==3U||f->corner_count==4U));
        if(f->corner_count==3U){++tris;CHECK(!f->smooth);}
        CHECK(f->material_region<=1U);
        if (f->material_region==0U) ++wood; else ++leaf;
        for (size_t j=0U;j<f->corner_count;++j)
            CHECK(isfinite(f->uvs[j].x) && f->uvs[j].x>=0 && f->uvs[j].x<=1 &&
                isfinite(f->uvs[j].y) && f->uvs[j].y>=0 && f->uvs[j].y<=1);
        const henka_vec3 a=henka_authoring_mesh_get_vertex(mesh,f->vertices[0])->position;
        for(size_t j=1U;j+1U<f->corner_count;++j)
        {
            const henka_vec3 b=henka_authoring_mesh_get_vertex(mesh,f->vertices[j])->position;
            const henka_vec3 c=henka_authoring_mesh_get_vertex(mesh,f->vertices[j+1U])->position;
            volume6+=(double)a.x*((double)b.y*c.z-(double)b.z*c.y)+
                (double)a.y*((double)b.z*c.x-(double)b.x*c.z)+
                (double)a.z*((double)b.x*c.y-(double)b.y*c.x);
        }
    }
    CHECK(tris==triangles);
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
    CHECK(check_mesh(a,212U,384U,192U,true,0U));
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
    CHECK(henka_authoring_mesh_create_tree(&capacity,&desc,&a)==HENKA_ERROR_LIMIT && !a);
    desc.branches=1U;desc.radial_segments=5U;
    CHECK(henka_authoring_mesh_create_tree(&capacity,&desc,&a)==HENKA_SUCCESS);
    CHECK(check_mesh(a,78U,144U,74U,true,8U));
    henka_authoring_mesh_destroy(a);
    return true;
}

static bool test_grass(void)
{
    const henka_authoring_mesh_desc capacity={1024U,4096U,2048U,8U};
    henka_authoring_grass_desc desc={0.7f,0.07f,0.3f,8U,42U};
    henka_authoring_mesh* a=NULL,*b=NULL,*c=NULL;
    CHECK(henka_authoring_mesh_create_grass(&capacity,&desc,&a)==HENKA_SUCCESS);
    CHECK(check_mesh(a,96U,160U,80U,false,0U));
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
    const bool rendered=check_mesh(a,192U,320U,160U,false,0U);
    henka_authoring_mesh_destroy(a);
    CHECK(rendered);
    return true;
}

static bool test_capacity_derived_vegetation(void)
{
    /* Exact independently derived V/E/F counts for 32 branches, 16 radial
     * segments: 2 four-ring base tubes; 32 pairs of 2- and 4-ring tubes. */
    const size_t baseline=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc tree_capacity={3332U,6400U,3200U,4U};
    const henka_authoring_tree_desc tree={8.f,.30f,2.5f,32U,16U,7U};
    const henka_authoring_mesh_desc grass_capacity={1536U,2560U,1280U,4U};
    const henka_authoring_grass_desc grass={.32f,.015f,.50f,128U,11U};
    henka_authoring_mesh *a=NULL,*b=NULL;
    CHECK(henka_authoring_mesh_create_tree(&tree_capacity,&tree,&a)==HENKA_SUCCESS);
    CHECK(check_mesh(a,3332U,6400U,3200U,true,0U));
    CHECK(henka_authoring_mesh_create_tree(&tree_capacity,&tree,&b)==HENKA_SUCCESS);
    CHECK(check_seed(a,b,true));henka_authoring_mesh_destroy(a);henka_authoring_mesh_destroy(b);a=b=NULL;
    CHECK(henka_authoring_mesh_create_grass(&grass_capacity,&grass,&a)==HENKA_SUCCESS);
    CHECK(check_mesh(a,1536U,2560U,1280U,false,0U));
    CHECK(henka_authoring_mesh_create_grass(&grass_capacity,&grass,&b)==HENKA_SUCCESS);
    CHECK(check_seed(a,b,true));henka_authoring_mesh_destroy(a);henka_authoring_mesh_destroy(b);a=b=NULL;
    henka_authoring_mesh_desc insufficient=tree_capacity;--insufficient.max_edges;
    CHECK(henka_authoring_mesh_create_tree(&insufficient,&tree,&a)==HENKA_ERROR_LIMIT&&!a);
    insufficient=grass_capacity;--insufficient.max_faces;
    CHECK(henka_authoring_mesh_create_grass(&insufficient,&grass,&a)==HENKA_ERROR_LIMIT&&!a);
    henka_authoring_tree_desc overflow=tree;overflow.branches=SIZE_MAX;
    CHECK(henka_authoring_mesh_create_tree(&tree_capacity,&overflow,&a)==HENKA_ERROR_NUMERIC_RANGE&&!a);
    overflow=tree;overflow.radial_segments=SIZE_MAX;
    CHECK(henka_authoring_mesh_create_tree(&tree_capacity,&overflow,&a)==HENKA_ERROR_NUMERIC_RANGE&&!a);
    henka_authoring_grass_desc overflow_grass=grass;overflow_grass.blades=SIZE_MAX;
    CHECK(henka_authoring_mesh_create_grass(&grass_capacity,&overflow_grass,&a)==HENKA_ERROR_NUMERIC_RANGE&&!a);
    CHECK(henka_memory_get_allocation_count()==baseline);
    puts("Capacity-derived native vegetation, exact larger topology and overflow rejection PASS");
    return true;
}

int main(void)
{
    return test_capacity_derived_vegetation()&&test_tree()&&test_grass()?EXIT_SUCCESS:EXIT_FAILURE;
}
