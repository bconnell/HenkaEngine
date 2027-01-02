#include <henka/authoring_module_join.h>
#include <henka/authoring_curbside.h>
#include <henka/authoring_architecture.h>
#include <henka/authoring_topology.h>
#include <henka/memory.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../engine/src/core/memory_internal.h"
#include "../engine/src/mesh/authoring_mesh_stream.h"

#define JOIN_REQUIRE(x) do { if (!(x)) { fprintf(stderr,"module join line %d: %s\n",__LINE__,#x); abort(); } } while(0)
static FILE* join_owned_stream(void)
{
#ifdef _WIN32
    FILE* file=NULL;
    if (tmpfile_s(&file)!=0) return NULL;
    return file;
#else
    return tmpfile();
#endif
}
static bool compare_mesh(const henka_authoring_mesh* a,const henka_authoring_mesh* b,bool history_watermarks)
{
    FILE* fa=join_owned_stream();FILE* fb=join_owned_stream();
    JOIN_REQUIRE(fa && fb);
    bool equal=henka_authoring_mesh_write_stream(a,fa)==HENKA_SUCCESS &&
        henka_authoring_mesh_write_stream(b,fb)==HENKA_SUCCESS &&
        fflush(fa)==0 && fflush(fb)==0 && fseek(fa,0,SEEK_SET)==0 && fseek(fb,0,SEEK_SET)==0;
    if (equal)
    {
        int ca,cb;size_t offset=0;uint32_t aw[3]={0},bw[3]={0};
        do {
            ca=fgetc(fa);cb=fgetc(fb);
            if (ca!=EOF && cb!=EOF && history_watermarks && offset>=36U && offset<48U)
            {
                const size_t word=(offset-36U)/4U,shift=((offset-36U)%4U)*8U;
                aw[word]|=(uint32_t)ca<<shift;bw[word]|=(uint32_t)cb<<shift;
            }
            else if(ca!=cb){equal=false;break;}
            ++offset;
        } while(ca!=EOF);
        if (history_watermarks) for (size_t i=0;i<3U;++i) if (aw[i]<bw[i]) equal=false;
        if (ferror(fa)||ferror(fb)) equal=false;
    }
    JOIN_REQUIRE(fclose(fa)==0 && fclose(fb)==0);
    return equal;
}
static bool equal_mesh(const henka_authoring_mesh* a,const henka_authoring_mesh* b)
{return compare_mesh(a,b,false);}
static size_t plane_faces(const henka_authoring_mesh* m,unsigned axis,float plane)
{
    size_t n=0;
    for(size_t i=0;i<henka_authoring_mesh_get_desc(m).max_faces;++i){
        henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(m,i,&id)!=HENKA_SUCCESS)continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(m,id);
        bool at=true;
        for(size_t j=0;j<f->corner_count;++j){
            const henka_vec3 p=henka_authoring_mesh_get_vertex(m,f->vertices[j])->position;
            if((axis==0?p.x:axis==1?p.y:p.z)!=plane){at=false;break;}
        }
        if(at)++n;
    }
    return n;
}
static void report(const henka_authoring_mesh* m,const char* name,unsigned axis,float plane)
{
    const henka_authoring_topology_options opt=henka_authoring_topology_options_default();
    henka_authoring_topology_report t;
    JOIN_REQUIRE(henka_authoring_topology_analyze(m,&opt,&t)==HENKA_SUCCESS);
    printf("%s: v=%zu e=%zu f=%zu quad=%zu components=%zu boundaries=%zu duplicates=%zu coincident=%zu winding=%zu interface_faces=%zu\n",
        name,t.vertex_count,t.edge_count,t.face_count,t.quad_count,t.connected_component_count,t.boundary_edge_count,
        t.duplicate_face_count,t.coincident_vertex_pair_count,t.inconsistent_winding_edge_count,plane_faces(m,axis,plane));
    JOIN_REQUIRE(t.connected_component_count==1 && !t.boundary_edge_count && !t.duplicate_face_count &&
        !t.coincident_vertex_pair_count && !t.inconsistent_winding_edge_count && !plane_faces(m,axis,plane));
}
static bool on_plane(const henka_authoring_mesh* m,const henka_authoring_face* f,unsigned axis,float plane)
{
    for (size_t k=0;k<f->corner_count;++k)
    {
        const henka_vec3 p=henka_authoring_mesh_get_vertex(m,f->vertices[k])->position;
        if ((axis==0?p.x:axis==1?p.y:p.z)!=plane) return false;
    }
    return true;
}
static bool face_equal_translated(const henka_authoring_mesh* src,const henka_authoring_face* f,
    const henka_authoring_mesh* out,const henka_authoring_face* dst,henka_vec3 shift,uint32_t region)
{
    if (!dst || dst->corner_count!=f->corner_count || dst->smooth!=f->smooth || dst->material_region!=region) return false;
    for (size_t k=0;k<f->corner_count;++k)
    {
        const henka_vec3 a=henka_authoring_mesh_get_vertex(src,f->vertices[k])->position;
        const henka_vec3 b=henka_authoring_mesh_get_vertex(out,dst->vertices[k])->position;
        if (a.x+shift.x!=b.x || a.y+shift.y!=b.y || a.z+shift.z!=b.z ||
            f->uvs[k].x!=dst->uvs[k].x || f->uvs[k].y!=dst->uvs[k].y) return false;
    }
    return true;
}
static void verify_surviving_faces(const henka_authoring_mesh* source,const henka_authoring_mesh* out,
    unsigned axis,float cap,henka_vec3 shift,bool first)
{
    size_t retained=0;
    for (size_t i=0;i<henka_authoring_mesh_get_desc(source).max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(source,id);
        if (on_plane(source,f,axis,cap))
        {
            if (first) JOIN_REQUIRE(!henka_authoring_mesh_get_face(out,id));
            continue;
        }
        if (first)
            JOIN_REQUIRE(face_equal_translated(source,f,out,henka_authoring_mesh_get_face(out,id),shift,f->material_region));
        else
        {
            size_t matches=0;
            for (size_t j=0;j<henka_authoring_mesh_get_desc(out).max_faces;++j)
            {
                henka_authoring_face_id oid;
                if (henka_authoring_mesh_get_face_id_at(out,j,&oid)!=HENKA_SUCCESS) continue;
                if (face_equal_translated(source,f,out,henka_authoring_mesh_get_face(out,oid),shift,f->material_region+10)) ++matches;
            }
            JOIN_REQUIRE(matches==1U);
        }
        ++retained;
    }
    printf("%s retained source face checks=%zu\n",first?"first":"second",retained);
}
static void exercise(bool curb)
{
    henka_authoring_mesh *a=NULL,*b=NULL,*aa=NULL,*bb=NULL,*out=NULL;
    const henka_authoring_mesh_desc capacity={128,256,128,4};
    const unsigned axis=curb?2:0;
    const float plane=curb?2.0f:4.0f;
    const henka_vec3 shift=curb?(henka_vec3){0,0,5}:(henka_vec3){4,0,0};
    if(curb){
        const henka_authoring_curbside_desc d1={4,4,.25f,2,.15f,.4f,.025f};
        henka_authoring_curbside_desc d2=d1;d2.length=6;
        JOIN_REQUIRE(henka_authoring_mesh_create_curbside(&capacity,&d1,&a)==HENKA_SUCCESS);
        JOIN_REQUIRE(henka_authoring_mesh_create_curbside(&capacity,&d2,&b)==HENKA_SUCCESS);
    }else{
        const henka_authoring_wall_desc d1={4,3,.25f,HENKA_AUTHORING_WALL_SOLID,0,0,0,0};
        henka_authoring_wall_desc d2=d1;d2.length=3;
        JOIN_REQUIRE(henka_authoring_mesh_create_wall(&capacity,&d1,&a)==HENKA_SUCCESS);
        JOIN_REQUIRE(henka_authoring_mesh_create_wall(&capacity,&d2,&b)==HENKA_SUCCESS);
    }
    henka_authoring_material_slot_id am,bm;
    JOIN_REQUIRE(henka_authoring_mesh_add_material_slot(a,"materials/front.material",&am)==HENKA_SUCCESS);
    JOIN_REQUIRE(henka_authoring_mesh_add_material_slot(b,"materials/second.material",&bm)==HENKA_SUCCESS);
    JOIN_REQUIRE(henka_authoring_mesh_set_region_material_slot(a,0,am)==HENKA_SUCCESS);
    JOIN_REQUIRE(henka_authoring_mesh_set_region_material_slot(b,0,bm)==HENKA_SUCCESS);
    const size_t before_a=plane_faces(a,axis,plane),before_b=plane_faces(b,axis,curb?-3.0f:0.0f);
    printf("%s source interface cap faces %zu + %zu\n",curb?"curb":"wall",before_a,before_b);
    JOIN_REQUIRE(before_a && before_b);
    const henka_authoring_module_region_map map[]={{0,10},{1,11},{2,12},{3,13}};
    const henka_authoring_module_region_map conflict[]={{0,0},{1,11},{2,12},{3,13}};
    JOIN_REQUIRE(henka_authoring_mesh_clone(a,&aa)==HENKA_SUCCESS && henka_authoring_mesh_clone(b,&bb)==HENKA_SUCCESS);
    JOIN_REQUIRE(henka_authoring_mesh_evaluate_planar_module_join(a,b,shift,axis,plane,conflict,4,true,&out)!=HENKA_SUCCESS && !out);
    JOIN_REQUIRE(equal_mesh(a,aa)&&equal_mesh(b,bb));
    JOIN_REQUIRE(henka_authoring_mesh_evaluate_planar_module_join(a,b,shift,axis,plane,map,4,false,&out)!=HENKA_SUCCESS && !out);
    JOIN_REQUIRE(equal_mesh(a,aa)&&equal_mesh(b,bb));
    henka_vec3 gap=shift;if(curb)gap.z+=1;else gap.x+=1;
    JOIN_REQUIRE(henka_authoring_mesh_evaluate_planar_module_join(a,b,gap,axis,plane,map,4,true,&out)!=HENKA_SUCCESS && !out);
    JOIN_REQUIRE(equal_mesh(a,aa)&&equal_mesh(b,bb));
    const size_t stable=henka_memory_get_allocation_count();
    size_t failures=0U;
    henka_result r=HENKA_SUCCESS;
    for (;;++failures)
    {
        henka_memory_test_fail_after(failures);
        r=henka_authoring_mesh_evaluate_planar_module_join(a,b,shift,axis,plane,map,4,true,&out);
        henka_memory_test_disable_failures();
        if (r==HENKA_SUCCESS) break;
        if (r!=HENKA_ERROR_OUT_OF_MEMORY) {printf("fault %zu result=%d\n",failures,r);fflush(stdout);}
        JOIN_REQUIRE(r==HENKA_ERROR_OUT_OF_MEMORY && !out && henka_memory_get_allocation_count()==stable);
        JOIN_REQUIRE(equal_mesh(a,aa)&&equal_mesh(b,bb));
        JOIN_REQUIRE(failures<2000); /* bounded fixture sweep, not a feature limit */
    }
    printf("allocation rollback boundaries %zu\n",failures);
    printf("join %s result=%d\n",curb?"curb":"wall",r);fflush(stdout);
    JOIN_REQUIRE(r==HENKA_SUCCESS && out && equal_mesh(a,aa)&&equal_mesh(b,bb));
    report(out,curb?"joined curb":"joined wall",axis,plane);
    verify_surviving_faces(a,out,axis,plane,(henka_vec3){0},true);
    verify_surviving_faces(b,out,axis,curb?-3.0f:0.0f,shift,false);
    henka_authoring_material_slot_id slot;const char* path=NULL;
    JOIN_REQUIRE(henka_authoring_mesh_get_region_material_slot(out,0,&slot)==HENKA_SUCCESS &&
        henka_authoring_mesh_get_material_slot_path(out,slot,&path)==HENKA_SUCCESS && !strcmp(path,"materials/front.material"));
    JOIN_REQUIRE(henka_authoring_mesh_get_region_material_slot(out,10,&slot)==HENKA_SUCCESS &&
        henka_authoring_mesh_get_material_slot_path(out,slot,&path)==HENKA_SUCCESS && !strcmp(path,"materials/second.material"));
    if (!curb)
    {
        henka_authoring_mesh* repeated=NULL;
        JOIN_REQUIRE(henka_authoring_mesh_evaluate_planar_module_join(a,a,(henka_vec3){4,0,0},0,4,map,4,true,&repeated)==HENKA_SUCCESS);
        JOIN_REQUIRE(equal_mesh(a,aa));henka_authoring_mesh_destroy(repeated);
    }
    FILE* persisted=join_owned_stream();henka_authoring_mesh* loaded=NULL;
    JOIN_REQUIRE(persisted && henka_authoring_mesh_write_stream(out,persisted)==HENKA_SUCCESS &&
        fflush(persisted)==0 && fseek(persisted,0,SEEK_SET)==0 &&
        henka_authoring_mesh_read_stream_new(persisted,true,&loaded)==HENKA_SUCCESS);
    JOIN_REQUIRE(fclose(persisted)==0 && equal_mesh(out,loaded));
    henka_authoring_mesh_destroy(loaded);
    /* Copy is the existing native permanent source publication when reserve
     * matches; scene-object retirement/history remains another transaction. */
    henka_authoring_mesh_history* history=NULL;
    JOIN_REQUIRE(henka_authoring_mesh_history_create(a,4,&history)==HENKA_SUCCESS);
    JOIN_REQUIRE(henka_authoring_mesh_copy(a,out)==HENKA_SUCCESS && equal_mesh(a,out) && equal_mesh(b,bb));
    JOIN_REQUIRE(henka_authoring_mesh_history_checkpoint(history,a)==HENKA_SUCCESS);
    JOIN_REQUIRE(henka_authoring_mesh_history_undo(history,a)==HENKA_SUCCESS && compare_mesh(a,aa,true) && equal_mesh(b,bb));
    JOIN_REQUIRE(henka_authoring_mesh_history_redo(history,a)==HENKA_SUCCESS && equal_mesh(a,out) && equal_mesh(b,bb));
    henka_authoring_mesh_history_destroy(history);
    printf("%s evaluated/permanent mesh identical, second untouched, undo active bytes restored (monotonic ID watermarks), redo exact, material remap distinct\n",curb?"curb":"wall");
    henka_authoring_mesh_destroy(a);henka_authoring_mesh_destroy(b);henka_authoring_mesh_destroy(aa);
    henka_authoring_mesh_destroy(bb);henka_authoring_mesh_destroy(out);
}
static void tight_capacity(void)
{
    const henka_authoring_curbside_desc d={4,4,.25f,2,.15f,.4f,.025f};
    const henka_authoring_mesh_desc cap=henka_authoring_curbside_requirements();
    henka_authoring_mesh *a=NULL,*before=NULL,*out=NULL;
    JOIN_REQUIRE(henka_authoring_mesh_create_curbside(&cap,&d,&a)==HENKA_SUCCESS);
    JOIN_REQUIRE(henka_authoring_mesh_clone(a,&before)==HENKA_SUCCESS);
    const henka_authoring_module_region_map map[]={{0,0},{1,1},{2,2},{3,3}};
    JOIN_REQUIRE(henka_authoring_mesh_evaluate_planar_module_join(a,a,(henka_vec3){0,0,4},2,2,map,4,true,&out)==HENKA_SUCCESS);
    JOIN_REQUIRE(equal_mesh(a,before) && henka_authoring_mesh_get_desc(out).max_vertices>cap.max_vertices);
    report(out,"tight repeated curb",2,2);
    henka_authoring_mesh_destroy(out);henka_authoring_mesh_destroy(before);henka_authoring_mesh_destroy(a);
}
int main(void){size_t before=henka_memory_get_allocation_count();exercise(true);exercise(false);tight_capacity();JOIN_REQUIRE(before==henka_memory_get_allocation_count());return 0;}
