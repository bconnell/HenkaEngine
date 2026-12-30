#include <henka/authoring_mesh.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"triangle geometry:%d: %s\n",__LINE__,#x);exit(1);}}while(0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static henka_authoring_vertex_id vertex(henka_authoring_mesh*m,float x,float z)
{
    henka_authoring_vertex_id id;
    OK(henka_authoring_mesh_add_vertex(m,(henka_vec3){x,0,z},(henka_vec2){x,z},0,&id));
    return id;
}
int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_authoring_mesh_desc desc={32,64,16,8};
    henka_authoring_mesh*m=NULL;
    OK(henka_authoring_mesh_create(&desc,&m));
    const henka_authoring_vertex_id removed=vertex(m,99,99);
    const henka_authoring_vertex_id a=vertex(m,0,0),b=vertex(m,2,0),c=vertex(m,2,2),
        d=vertex(m,1,1),e=vertex(m,0,2),f=vertex(m,0,-1);
    const henka_authoring_vertex_id duplicate=vertex(m,0,0),g=vertex(m,-1,0),h=vertex(m,-1,1);
    (void)vertex(m,9,9); /* deliberate unreferenced source vertex */
    OK(henka_authoring_mesh_remove_vertex(m,removed));
    henka_authoring_face_id id;
    henka_authoring_vertex_id polygon[]={a,b,c,d,e},neighbor[]={b,a,f},disconnected[]={duplicate,g,h};
    OK(henka_authoring_mesh_add_face(m,polygon,5,0,false,&id));
    OK(henka_authoring_mesh_add_face(m,neighbor,3,0,false,&id));
    OK(henka_authoring_mesh_add_face(m,disconnected,3,0,false,&id));
    henka_authoring_render_vertex rv[32];uint32_t ix[48];
    henka_authoring_render_data render={.vertices=rv,.vertex_capacity=32,.indices=ix,.index_capacity=48};
    OK(henka_authoring_mesh_evaluate(m,&render));
    henka_authoring_triangle_geometry geo={0};
    OK(henka_authoring_mesh_export_triangle_geometry(m,&geo));
    CHECK(geo.vertex_count==9&&geo.index_count==15&&geo.index_count==render.index_count);
    for(size_t i=0;i<geo.index_count;++i)
    {
        CHECK(geo.indices[i]<geo.vertex_count);
        CHECK(!memcmp(&geo.positions[geo.indices[i]],&rv[ix[i]].position,sizeof(henka_vec3)));
    }
    unsigned same_position=0,shared_first=0,shared_second=0;
    for(uint32_t i=0;i<geo.vertex_count;++i)
        if(geo.positions[i].x==0&&geo.positions[i].z==0)++same_position;
    for(unsigned i=0;i<9;++i)for(unsigned j=9;j<12;++j)
        if(geo.indices[i]==geo.indices[j])
        {
            if(geo.positions[geo.indices[i]].x==0)++shared_first;
            if(geo.positions[geo.indices[i]].x==2)++shared_second;
        }
    CHECK(same_position==2&&shared_first>0&&shared_second>0);
    for(unsigned i=12;i<15;++i)for(unsigned j=0;j<12;++j)CHECK(geo.indices[i]!=geo.indices[j]);
    henka_authoring_triangle_geometry owned=geo;
    CHECK(henka_authoring_mesh_export_triangle_geometry(m,&geo)!=HENKA_SUCCESS);
    CHECK(geo.positions==owned.positions&&geo.indices==owned.indices&&geo.vertex_count==owned.vertex_count);
    henka_authoring_triangle_geometry_destroy(&geo);
    CHECK(!geo.positions&&!geo.indices&&!geo.vertex_count&&!geo.index_count);
    const size_t live=henka_memory_get_allocation_count();
    bool completed=false;
    for(size_t i=0;i<20;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result r=henka_authoring_mesh_export_triangle_geometry(m,&geo);
        henka_memory_test_disable_failures();
        if(r==HENKA_SUCCESS){henka_authoring_triangle_geometry_destroy(&geo);completed=true;CHECK(henka_memory_get_allocation_count()==live);break;}
        CHECK(!geo.positions&&!geo.indices&&!geo.vertex_count&&!geo.index_count);
        CHECK(henka_memory_get_allocation_count()==live);
    }
    CHECK(completed&&henka_authoring_mesh_validate(m));
    henka_authoring_mesh_destroy(m);
    CHECK(henka_memory_get_allocation_count()==baseline);
    puts("Native face-order triangulation preserves shared and disconnected vertex IDs; sparse slots and OOM transaction PASS.");
    return 0;
}
