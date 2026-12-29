#include <henka/authoring_modeling.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Combine line %d: %s\n",__LINE__,#x); exit(1); } } while (0)

static uint32_t mapped(const henka_authoring_combination* c, size_t part,
    henka_authoring_combine_domain domain, uint32_t original)
{
    for (size_t i=0;i<c->count;++i)
    {
        const henka_authoring_combine_mapping* m=&c->mappings[i];
        if (m->part==part && m->domain==domain && m->original==original) return m->combined;
    }
    return HENKA_AUTHORING_INVALID_ID;
}

static henka_result reject_publication(void* context, henka_authoring_mesh* candidate)
{
    size_t* faces=context;
    *faces=henka_authoring_mesh_get_counts(candidate).faces;
    henka_memory_test_fail_after(0);
    return HENKA_ERROR_RENDERER;
}

int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc desc={6,5,1,4};
    henka_authoring_mesh* mesh=NULL;
    CHECK(henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS);
    const henka_vec3 positions[]={{0,0,0},{1,0,0},{1,1,0},{0,1,0},{3,0,0},{4,0,0}};
    uint32_t ids[6],face,wire,slot;
    for (size_t i=0;i<6;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,positions[i],(henka_vec2){0,0},7,&ids[i])==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_add_face(mesh,ids,4,7,true,&face)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_face_corner_uv(mesh,face,1,(henka_vec2){0.7f,0.2f})==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_add_edge(mesh,ids[4],ids[5],true,&wire)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_edge_seam(mesh,wire,true)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_add_material_slot(mesh,"materials/brass.hmat",&slot)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_region_material_slot(mesh,7,slot)==HENKA_SUCCESS);
    henka_authoring_combine_part parts[2]={{0}};
    parts[0].mesh=mesh;
    parts[0].world=henka_transform_identity();
    parts[0].world.position.x=2;
    parts[0].world.scale.x=2;
    parts[1].mesh=mesh;
    parts[1].world=henka_transform_identity();
    parts[1].world.position.x=10;
    parts[1].world.scale.x=-2;
    henka_authoring_combination result={0};
    CHECK(henka_authoring_mesh_combine_candidate(parts,2,&result)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_validate(result.mesh));
    const henka_authoring_mesh_counts n=henka_authoring_mesh_get_counts(result.mesh);
    CHECK(n.faces==2 && n.edges==10 && n.vertices==12);
    CHECK(mapped(&result,0,HENKA_COMBINE_FACE,face)==face);
    const uint32_t new_face=mapped(&result,1,HENKA_COMBINE_FACE,face);
    CHECK(new_face!=face);
    const henka_authoring_face* f=henka_authoring_mesh_get_face(result.mesh,new_face);
    CHECK(f && f->smooth && f->corner_count==4 && f->material_region!=7);
    CHECK(f->vertices[3]==mapped(&result,1,HENKA_COMBINE_VERTEX,ids[1]));
    CHECK(f->uvs[3].x==0.7f && f->uvs[3].y==0.2f);
    CHECK(henka_authoring_mesh_get_vertex(result.mesh,f->vertices[3])->position.x==3);
    uint32_t material;
    CHECK(henka_authoring_mesh_get_region_material_slot(result.mesh,f->material_region,&material)==HENKA_SUCCESS);
    CHECK(material==slot);
    const henka_authoring_edge* loose=henka_authoring_mesh_get_edge(result.mesh,mapped(&result,1,HENKA_COMBINE_EDGE,wire));
    CHECK(loose && loose->hard && loose->seam && !loose->face_count);
    henka_authoring_render_vertex vertices[8];
    uint32_t indices[12];
    henka_authoring_render_data data={.vertices=vertices,.vertex_capacity=8,.indices=indices,.index_capacity=12};
    CHECK(henka_authoring_mesh_evaluate(result.mesh,&data)==HENKA_SUCCESS && data.index_count==12);
    CHECK(vertices[0].normal.z>0.99f && vertices[4].normal.z>0.99f);
    henka_authoring_combination_destroy(&result);
    /* Equal rotated frames must preserve exact local positions, including
     * the equivalent opposite quaternion sign and loose edges. */
    {
        henka_authoring_combine_part aligned[2] = {parts[0], parts[1]};
        aligned[0].world.rotation = (henka_quat){.2f,.3f,.4f,.5f};
        aligned[0].world.scale = (henka_vec3){-3.5f,.125f,7.0f};
        aligned[1].world = aligned[0].world;
        for (size_t pass = 0U; pass < 2U; ++pass)
        {
            if (pass) aligned[1].world.rotation = (henka_quat){-.2f,-.3f,-.4f,-.5f};
            CHECK(henka_authoring_mesh_combine_candidate(aligned,2,&result)==HENKA_SUCCESS);
            for (size_t i = 0U; i < 6U; ++i)
            {
                const uint32_t id = mapped(&result,1,HENKA_COMBINE_VERTEX,ids[i]);
                const henka_authoring_vertex* v = henka_authoring_mesh_get_vertex(result.mesh,id);
                CHECK(v && v->position.x==positions[i].x && v->position.y==positions[i].y &&
                    v->position.z==positions[i].z);
            }
            henka_authoring_combination_destroy(&result);
        }
    }
    parts[1].world.scale.y=0;
    CHECK(henka_authoring_mesh_combine_candidate(parts,2,&result)==HENKA_ERROR_INVALID_ARGUMENT);
    parts[1].world.scale.y=1;
    parts[1].world.position.x=1e30f;
    CHECK(henka_authoring_mesh_combine_candidate(parts,2,&result)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(!result.mesh && !result.mappings);
    parts[1].world.position.x=10;
    for (size_t budget=0;;++budget)
    {
        const size_t before=henka_memory_get_allocation_count();
        henka_memory_test_fail_after(budget);
        henka_result r=henka_authoring_mesh_combine_candidate(parts,2,&result);
        henka_memory_test_disable_failures();
        if (r==HENKA_SUCCESS)
        {
            printf("Combine rollback boundaries %zu\n",budget);
            henka_authoring_combination_destroy(&result);
            break;
        }
        CHECK(r==HENKA_ERROR_OUT_OF_MEMORY);
        CHECK(!result.mesh && !result.mappings && !result.count);
        CHECK(henka_memory_get_allocation_count()==before);
        CHECK(henka_authoring_mesh_get_counts(mesh).faces==1 && henka_authoring_mesh_validate(mesh));
        /* A real, persistent allocation failure must fail the test immediately. */
        CHECK(henka_authoring_mesh_combine_candidate(parts,2,&result)==HENKA_SUCCESS);
        henka_authoring_combination_destroy(&result);
        CHECK(henka_memory_get_allocation_count()==before);
    }
    henka_authoring_mesh* alternate=NULL;
    CHECK(henka_authoring_mesh_clone(mesh,&alternate)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_region_material_slot(alternate,7,0)==HENKA_SUCCESS);
    parts[1].mesh=alternate;
    parts[1].default_material="materials/paint.hmat";
    parts[1].world.rotation=henka_quat_from_axis_angle((henka_vec3){0,0,1},1.57079632679f);
    CHECK(henka_authoring_mesh_combine_candidate(parts,2,&result)==HENKA_SUCCESS);
    f=henka_authoring_mesh_get_face(result.mesh,mapped(&result,1,HENKA_COMBINE_FACE,face));
    CHECK(f && f->material_region==mapped(&result,1,HENKA_COMBINE_REGION,7));
    const henka_vec3 rotated=henka_authoring_mesh_get_vertex(result.mesh,f->vertices[3])->position;
    CHECK(fabsf(rotated.x-4)<0.00001f && fabsf(rotated.y+2)<0.00001f);
    CHECK(henka_authoring_mesh_get_region_material_slot(result.mesh,f->material_region,&material)==HENKA_SUCCESS);
    const char* path=NULL;
    CHECK(material!=slot && henka_authoring_mesh_get_material_slot_path(result.mesh,material,&path)==HENKA_SUCCESS);
    CHECK(!strcmp(path,parts[1].default_material));
    henka_authoring_render_section sections[2];
    data.sections=sections;
    data.section_capacity=2;
    CHECK(henka_authoring_mesh_evaluate(result.mesh,&data)==HENKA_SUCCESS && data.section_count==2);
    CHECK(sections[0].material_slot_id==slot && sections[1].material_slot_id==material);
    const char* file="henka_combine_roundtrip.hams";
    CHECK(henka_authoring_mesh_save_file_new(result.mesh,file)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_save_file_new(alternate,file)!=HENKA_SUCCESS);
    bool equal=false;
    CHECK(henka_authoring_mesh_matches_file(result.mesh,file,&equal)==HENKA_SUCCESS && equal);
    henka_authoring_mesh* reopened=NULL;
    CHECK(henka_authoring_mesh_load_file_new(file,&reopened)==HENKA_SUCCESS);
    CHECK(remove(file)==0);
    CHECK(henka_authoring_mesh_evaluate(reopened,&data)==HENKA_SUCCESS && data.section_count==2);
    CHECK(sections[0].material_slot_id==slot && sections[1].material_slot_id==material);
    CHECK(henka_authoring_mesh_get_face(reopened,f->id)->uvs[3].x==0.7f);
    henka_authoring_mesh_history* history=NULL;
    const uint32_t second_face=f->id;
    CHECK(henka_authoring_mesh_history_create(mesh,4,&history)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_history_checkpoint(history,reopened)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_authoring_mesh_history_checkpoint(history,result.mesh)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_history_undo(history,mesh)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_memory_test_fail_after(0);
    CHECK(henka_authoring_mesh_history_undo(history,result.mesh)==HENKA_ERROR_OUT_OF_MEMORY);
    henka_memory_test_disable_failures();
    size_t observed=0;
    CHECK(henka_authoring_mesh_history_publish(history,result.mesh,true,
        reject_publication,&observed)==HENKA_ERROR_RENDERER);
    henka_memory_test_disable_failures();
    CHECK(observed==1 && henka_authoring_mesh_history_can_undo(history));
    CHECK(!henka_authoring_mesh_history_can_redo(history));
    CHECK(henka_authoring_mesh_get_counts(result.mesh).faces==2);
    CHECK(henka_authoring_mesh_history_undo(history,result.mesh)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_counts(result.mesh).faces==1);
    CHECK(!henka_authoring_mesh_get_face(result.mesh,second_face));
    CHECK(henka_authoring_mesh_history_can_redo(history));
    CHECK(henka_authoring_mesh_history_publish(history,result.mesh,false,
        reject_publication,&observed)==HENKA_ERROR_RENDERER);
    henka_memory_test_disable_failures();
    CHECK(observed==2 && henka_authoring_mesh_history_can_redo(history));
    CHECK(henka_authoring_mesh_get_counts(result.mesh).faces==1);
    CHECK(henka_authoring_mesh_history_redo(history,result.mesh)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_face(result.mesh,second_face)->uvs[3].x==0.7f);
    CHECK(henka_authoring_mesh_evaluate(result.mesh,&data)==HENKA_SUCCESS && data.section_count==2);
    CHECK(henka_authoring_mesh_history_undo(history,result.mesh)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_history_checkpoint(history,result.mesh)==HENKA_SUCCESS);
    CHECK(!henka_authoring_mesh_history_can_redo(history));
    henka_authoring_mesh_history_destroy(history);
    henka_authoring_mesh_destroy(reopened);
    henka_authoring_combination_destroy(&result);
    parts[1].default_material="../outside.hmat";
    CHECK(henka_authoring_mesh_combine_candidate(parts,2,&result)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_authoring_mesh_destroy(alternate);
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_memory_get_allocation_count()==baseline);
    return 0;
}
