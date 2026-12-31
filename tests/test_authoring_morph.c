#include <henka/authoring_sculpt.h>
#include <henka/authoring_morph.h>
#include <henka/memory.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#define PROCESS_ID() _getpid()
#else
#include <unistd.h>
#define PROCESS_ID() getpid()
#endif

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
#define SUCCESS(x) REQUIRE((x) == HENKA_SUCCESS)

static int test_reconstruction(void)
{
    henka_authoring_mesh_desc desc={8U,12U,4U,4U};
    henka_authoring_mesh *rest=NULL,*out=NULL,*reordered=NULL,*neutral=NULL;
    henka_authoring_morph_set *set=NULL;
    henka_authoring_vertex_id v[3],removed=0U;
    henka_authoring_face_id f=0U;
    SUCCESS(henka_authoring_mesh_create(&desc,&rest));
    SUCCESS(henka_authoring_mesh_add_vertex(rest,(henka_vec3){9,9,9},(henka_vec2){0,0},0U,&removed));
    SUCCESS(henka_authoring_mesh_remove_vertex(rest,removed));
    SUCCESS(henka_authoring_mesh_add_vertex(rest,(henka_vec3){0,0,0},(henka_vec2){0,0},0U,&v[0]));
    SUCCESS(henka_authoring_mesh_add_vertex(rest,(henka_vec3){2,0,0},(henka_vec2){1,0},0U,&v[1]));
    SUCCESS(henka_authoring_mesh_add_vertex(rest,(henka_vec3){0,2,0},(henka_vec2){0,1},0U,&v[2]));
    SUCCESS(henka_authoring_mesh_add_face(rest,v,3U,0U,true,&f));
    SUCCESS(henka_authoring_mesh_set_face_corner_uv(rest,f,1U,(henka_vec2){0.8f,0.2f}));
    SUCCESS(henka_authoring_morph_set_create(rest,&set));
    /* Registration owns its data; later caller edits cannot alter recipe. */
    char name[]="Nose projection";
    henka_authoring_morph_delta face[]={{v[1],{0,0,2}},{v[0],{0,0,1}}};
    const henka_authoring_morph_target nose={20U,name,-1.f,1.f,face,2U};
    SUCCESS(henka_authoring_morph_set_add_target(set,&nose));
    face[0].offset.z=900.f;name[0]='X';
    const henka_authoring_morph_delta wide[]={{v[1],{1,0,2}},{v[2],{0,1,0}}};
    const henka_authoring_morph_target cheek={10U,"Cheek width",0.f,1.f,wide,2U};
    SUCCESS(henka_authoring_morph_set_add_target(set,&cheek));
    REQUIRE(henka_authoring_morph_set_get_target_count(set)==2U);
    henka_authoring_morph_target read={0};
    SUCCESS(henka_authoring_morph_set_get_target_at(set,0U,&read));
    REQUIRE(read.id==10U);
    SUCCESS(henka_authoring_morph_set_get_target_at(set,1U,&read));
    REQUIRE(read.id==20U && strcmp(read.name,"Nose projection")==0);
    SUCCESS(henka_authoring_mesh_set_vertex_position(rest,v[0],(henka_vec3){99,0,0}));
    const henka_authoring_morph_selection selected[]={{20U,0.5f},{10U,0.25f}};
    const henka_authoring_morph_selection reverse[]={{10U,0.25f},{20U,0.5f}};
    SUCCESS(henka_authoring_morph_set_evaluate(set,selected,2U,&out));
    SUCCESS(henka_authoring_morph_set_evaluate(set,reverse,2U,&reordered));
    SUCCESS(henka_authoring_morph_set_evaluate(set,NULL,0U,&neutral));
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(out);
    REQUIRE(counts.vertices==3U && counts.edges==3U && counts.faces==1U);
    for(size_t i=0U;i<3U;i++){
        const henka_authoring_vertex* a=henka_authoring_mesh_get_vertex(out,v[i]);
        const henka_authoring_vertex* b=henka_authoring_mesh_get_vertex(reordered,v[i]);
        REQUIRE(a && b && memcmp(&a->position,&b->position,sizeof(a->position))==0);
        REQUIRE(a->material_region==0U);
    }
    const henka_authoring_vertex* p=henka_authoring_mesh_get_vertex(out,v[1]);
    REQUIRE(p->position.x==2.25f && p->position.y==0.f && p->position.z==1.5f);
    REQUIRE(henka_authoring_mesh_get_vertex(out,v[0])->position.z==0.5f);
    REQUIRE(henka_authoring_mesh_get_vertex(neutral,v[0])->position.x==0.f);
    REQUIRE(henka_authoring_mesh_get_vertex(neutral,v[1])->position.z==0.f);
    const henka_authoring_face* actual=henka_authoring_mesh_get_face(out,f);
    REQUIRE(actual && actual->corner_count==3U && actual->uvs[1].x==0.8f && actual->uvs[1].y==0.2f);
    REQUIRE(henka_authoring_mesh_get_vertex(rest,v[0])->position.x==99.f);
    henka_authoring_mesh_destroy(rest);henka_authoring_mesh_destroy(reordered);
    henka_authoring_mesh_destroy(neutral);henka_authoring_mesh_destroy(out);
    henka_authoring_morph_set_destroy(set);
    return 0;
}

static int test_rejections(void)
{
    henka_authoring_mesh_desc desc={8U,12U,4U,4U};
    henka_authoring_mesh *rest=NULL,*out=NULL;
    henka_authoring_morph_set* set=NULL;
    henka_authoring_vertex_id v[3];henka_authoring_face_id f;
    SUCCESS(henka_authoring_mesh_create(&desc,&rest));
    SUCCESS(henka_authoring_mesh_add_vertex(rest,(henka_vec3){0,0,0},(henka_vec2){0,0},0U,&v[0]));
    SUCCESS(henka_authoring_mesh_add_vertex(rest,(henka_vec3){1,0,0},(henka_vec2){1,0},0U,&v[1]));
    SUCCESS(henka_authoring_mesh_add_vertex(rest,(henka_vec3){0,1,0},(henka_vec2){0,1},0U,&v[2]));
    SUCCESS(henka_authoring_mesh_add_face(rest,v,3U,0U,true,&f));
    SUCCESS(henka_authoring_morph_set_create(rest,&set));
    const henka_authoring_morph_delta collapse[]={{v[1],{-1,0,0}}};
    const henka_authoring_morph_target valid={1U,"Collapse",0.f,1.f,collapse,1U};
    SUCCESS(henka_authoring_morph_set_add_target(set,&valid));
    REQUIRE(henka_authoring_morph_set_add_target(set,&valid)==HENKA_ERROR_INVALID_ARGUMENT);
    const henka_authoring_morph_delta bad[]={{v[1],{0,0,1}},{v[1],{0,0,2}}};
    const henka_authoring_morph_target duplicate={2U,"Duplicate",0.f,1.f,bad,2U};
    REQUIRE(henka_authoring_morph_set_add_target(set,&duplicate)==HENKA_ERROR_INVALID_ARGUMENT);
    const henka_authoring_morph_delta missing[]={{UINT32_MAX,{0,0,1}}};
    const henka_authoring_morph_target unknown={3U,"Unknown",0.f,1.f,missing,1U};
    REQUIRE(henka_authoring_morph_set_add_target(set,&unknown)==HENKA_ERROR_INVALID_ARGUMENT);
    const henka_authoring_morph_selection full[]={{1U,1.f}},invalid[]={{1U,1.1f}},dup[]={{1U,0.1f},{1U,0.1f}},nan[]={{1U,NAN}},other[]={{77U,0.f}};
    REQUIRE(henka_authoring_morph_set_evaluate(set,full,1U,&out)!=HENKA_SUCCESS && out==NULL);
    REQUIRE(henka_authoring_morph_set_evaluate(set,invalid,1U,&out)==HENKA_ERROR_INVALID_ARGUMENT && out==NULL);
    REQUIRE(henka_authoring_morph_set_evaluate(set,dup,2U,&out)==HENKA_ERROR_INVALID_ARGUMENT && out==NULL);
    REQUIRE(henka_authoring_morph_set_evaluate(set,nan,1U,&out)==HENKA_ERROR_INVALID_ARGUMENT && out==NULL);
    REQUIRE(henka_authoring_morph_set_evaluate(set,other,1U,&out)==HENKA_ERROR_INVALID_ARGUMENT && out==NULL);
    const henka_authoring_morph_selection half[]={{1U,0.5f}};
    SUCCESS(henka_authoring_morph_set_evaluate(set,half,1U,&out));
    REQUIRE(henka_authoring_mesh_get_vertex(out,v[1])->position.x==0.5f);
    henka_authoring_mesh* keep=out;
    REQUIRE(henka_authoring_morph_set_evaluate(set,half,1U,&out)==HENKA_ERROR_INVALID_ARGUMENT && out==keep);
    REQUIRE(henka_authoring_morph_set_get_target_count(set)==1U);
    REQUIRE(henka_authoring_mesh_get_vertex(henka_authoring_morph_set_get_rest(set),v[1])->position.x==1.f);
    const henka_authoring_morph_delta huge[]={{v[1],{FLT_MAX,0,0}}};
    const henka_authoring_morph_target overflow={4U,"Overflow",0.f,2.f,huge,1U};
    SUCCESS(henka_authoring_morph_set_add_target(set,&overflow));
    const henka_authoring_morph_selection huge_selection[]={{4U,2.f}};
    henka_authoring_mesh* rejected=NULL;
    REQUIRE(henka_authoring_morph_set_evaluate(set,huge_selection,1U,&rejected)==HENKA_ERROR_NUMERIC_RANGE && rejected==NULL);
    REQUIRE(henka_authoring_mesh_get_vertex(henka_authoring_morph_set_get_rest(set),v[1])->position.x==1.f);
    henka_authoring_mesh_destroy(out);henka_authoring_mesh_destroy(rest);henka_authoring_morph_set_destroy(set);
    return 0;
}

static FILE* open_test_file(const char* path,const char* mode)
{
    FILE* file=NULL;
#ifdef _WIN32
    if(fopen_s(&file,path,mode)!=0)return NULL;
#else
    file=fopen(path,mode);
#endif
    return file;
}

static int test_preset_roundtrip(void)
{
    char path[128],bad_path[128],reverse_path[128];
    const unsigned long pid=(unsigned long)PROCESS_ID();
    REQUIRE(snprintf(path,sizeof(path),"henka-morph-preset-%lu.hmrp",pid)>0);
    REQUIRE(snprintf(bad_path,sizeof(bad_path),"henka-morph-preset-trailing-%lu.hmrp",pid)>0);
    REQUIRE(snprintf(reverse_path,sizeof(reverse_path),"henka-morph-preset-reverse-%lu.hmrp",pid)>0);
    henka_authoring_mesh_desc desc={8U,12U,4U,4U};
    henka_authoring_mesh *rest=NULL,*a=NULL,*b=NULL;
    henka_authoring_morph_set *set=NULL,*loaded=NULL,*malformed=NULL;
    henka_authoring_morph_selection *values=NULL,*bad_values=NULL;
    size_t count=0U,bad_count=0U;
    henka_authoring_vertex_id v[3];henka_authoring_face_id f;
    SUCCESS(henka_authoring_mesh_create(&desc,&rest));
    SUCCESS(henka_authoring_mesh_add_vertex(rest,(henka_vec3){0,0,0},(henka_vec2){0,0},0U,&v[0]));
    SUCCESS(henka_authoring_mesh_add_vertex(rest,(henka_vec3){1,0,0},(henka_vec2){1,0},0U,&v[1]));
    SUCCESS(henka_authoring_mesh_add_vertex(rest,(henka_vec3){0,1,0},(henka_vec2){0,1},0U,&v[2]));
    SUCCESS(henka_authoring_mesh_add_face(rest,v,3U,0U,true,&f));
    SUCCESS(henka_authoring_mesh_set_face_corner_uv(rest,f,2U,(henka_vec2){0.1f,0.9f}));
    SUCCESS(henka_authoring_morph_set_create(rest,&set));
    const henka_authoring_morph_delta y[]={{v[2],{0,0.25f,0.125f}}};
    const henka_authoring_morph_delta x[]={{v[1],{0.375f,0,0.25f}}};
    const henka_authoring_morph_target height={UINT64_C(0x100000002),"Jaw height",-1.f,1.f,y,1U};
    const henka_authoring_morph_target width={2U,"Face width",0.f,1.f,x,1U};
    SUCCESS(henka_authoring_morph_set_add_target(set,&height));
    SUCCESS(henka_authoring_morph_set_add_target(set,&width));
    const henka_authoring_morph_selection selected[]={{height.id,-0.375f},{width.id,0.8125f}};
    SUCCESS(henka_authoring_morph_preset_save_new(set,selected,2U,path));
    /* A second generation may not clobber the first. */
    REQUIRE(henka_authoring_morph_preset_save_new(set,NULL,0U,path)!=HENKA_SUCCESS);
    const henka_authoring_morph_selection reverse[]={{width.id,0.8125f},{height.id,-0.375f}};
    SUCCESS(henka_authoring_morph_preset_save_new(set,reverse,2U,reverse_path));
    FILE* first=open_test_file(path,"rb");
    FILE* second=open_test_file(reverse_path,"rb");
    REQUIRE(first && second);
    int c0,c1;
    do {c0=fgetc(first);c1=fgetc(second);REQUIRE(c0==c1);}while(c0!=EOF);
    REQUIRE(!ferror(first) && !ferror(second) && fclose(first)==0 && fclose(second)==0);
    SUCCESS(henka_authoring_morph_preset_load(path,&loaded,&values,&count));
    REQUIRE(count==2U && values[0].id==width.id && values[1].id==height.id);
    REQUIRE(values[0].value==0.8125f && values[1].value==-0.375f);
    SUCCESS(henka_authoring_morph_set_evaluate(set,selected,2U,&a));
    SUCCESS(henka_authoring_morph_set_evaluate(loaded,values,count,&b));
    for(size_t i=0U;i<3U;i++){
        const henka_authoring_vertex* x0=henka_authoring_mesh_get_vertex(a,v[i]);
        const henka_authoring_vertex* x1=henka_authoring_mesh_get_vertex(b,v[i]);
        REQUIRE(x0 && x1 && memcmp(&x0->position,&x1->position,sizeof(x0->position))==0);
    }
    const henka_authoring_face* face=henka_authoring_mesh_get_face(b,f);
    REQUIRE(face && face->uvs[2].x==0.1f && face->uvs[2].y==0.9f);

    /* Appended bytes are not accepted as an alternate format. */
    FILE* input=open_test_file(path,"rb");
    FILE* output=open_test_file(bad_path,"wbx");
    REQUIRE(input && output);
    int c;
    while((c=fgetc(input))!=EOF) REQUIRE(fputc(c,output)!=EOF);
    REQUIRE(!ferror(input) && fputc(0,output)!=EOF);
    REQUIRE(fclose(input)==0 && fclose(output)==0);
    REQUIRE(henka_authoring_morph_preset_load(bad_path,&malformed,&bad_values,&bad_count)!=HENKA_SUCCESS);
    REQUIRE(malformed==NULL && bad_values==NULL && bad_count==0U);
    REQUIRE(remove(path)==0 && remove(bad_path)==0 && remove(reverse_path)==0);
    henka_free(values);henka_authoring_morph_set_destroy(loaded);henka_authoring_morph_set_destroy(set);
    henka_authoring_mesh_destroy(a);henka_authoring_mesh_destroy(b);henka_authoring_mesh_destroy(rest);
    return 0;
}

static int test_sculpt_capture(void)
{
    henka_authoring_mesh_desc desc={8U,12U,4U,4U};
    henka_authoring_mesh *mesh=NULL,*result=NULL;
    henka_authoring_morph_set* set=NULL;
    henka_authoring_vertex_id ids[4];
    henka_authoring_face_id face;
    SUCCESS(henka_authoring_mesh_create(&desc,&mesh));
    const henka_vec3 corners[]={{0,0,0},{1,0,0},{1,1,0},{0,1,0}};
    for (size_t i=0U;i<4U;++i)
        SUCCESS(henka_authoring_mesh_add_vertex(mesh,corners[i],(henka_vec2){0,0},0U,&ids[i]));
    SUCCESS(henka_authoring_mesh_add_face(mesh,ids,4U,0U,true,&face));
    SUCCESS(henka_authoring_morph_set_create(mesh,&set));
    REQUIRE(henka_authoring_morph_set_capture(set,1U,"Lift",mesh)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_authoring_sculpt_report report;
    henka_authoring_sculpt_dab dab={HENKA_AUTHORING_SCULPT_GRAB,{0,0,0},0.5f,
        1.0f,{0,0,0.25f},false};
    SUCCESS(henka_authoring_mesh_sculpt_stroke(mesh,&dab,1U,&report));
    SUCCESS(henka_authoring_morph_set_capture(set,1U,"Lift",mesh));
    henka_authoring_morph_target target;
    SUCCESS(henka_authoring_morph_set_get_target_at(set,0U,&target));
    REQUIRE(target.delta_count==1U && target.deltas[0].vertex_id==ids[0]);
    const henka_authoring_morph_selection weight={1U,1.0f};
    SUCCESS(henka_authoring_morph_set_evaluate(set,&weight,1U,&result));
    REQUIRE(henka_authoring_mesh_get_vertex(result,ids[0])->position.z==0.25f);
    REQUIRE(henka_authoring_mesh_get_face(result,face)->corner_count==4U);
    henka_authoring_mesh *base=NULL,*preview=NULL;
    SUCCESS(henka_authoring_mesh_clone(henka_authoring_morph_set_get_rest(set),&base));
    henka_authoring_material_slot_id slot=0U,actual=0U;
    SUCCESS(henka_authoring_mesh_add_material_slot(base,"materials/test.hmat",&slot));
    SUCCESS(henka_authoring_mesh_set_region_material_slot(base,0U,slot));
    SUCCESS(henka_authoring_mesh_set_face_corner_uv(base,face,1U,(henka_vec2){0.25f,0.5f}));
    REQUIRE(henka_authoring_morph_set_evaluate_on(set,mesh,&weight,1U,&preview)==HENKA_ERROR_INVALID_ARGUMENT);
    REQUIRE(preview==NULL);
    SUCCESS(henka_authoring_morph_set_evaluate_on(set,base,&weight,1U,&preview));
    SUCCESS(henka_authoring_mesh_get_region_material_slot(preview,0U,&actual));
    REQUIRE(actual==slot && slot!=0U);
    REQUIRE(henka_authoring_mesh_get_face(preview,face)->uvs[1].x==0.25f);
    REQUIRE(henka_authoring_mesh_get_vertex(preview,ids[0])->position.z==0.25f);
    REQUIRE(henka_authoring_mesh_get_vertex(base,ids[0])->position.z==0.0f);
    henka_authoring_mesh_destroy(preview);
    henka_authoring_mesh_destroy(base);
    SUCCESS(henka_authoring_mesh_set_vertex_position(mesh,ids[1],(henka_vec3){1e-9f,0,0}));
    REQUIRE(henka_authoring_morph_set_capture(set,2U,"Lossy",mesh)==HENKA_ERROR_NUMERIC_RANGE);
    SUCCESS(henka_authoring_mesh_remove_face(mesh,face));
    SUCCESS(henka_authoring_mesh_set_vertex_position(mesh,ids[1],corners[1]));
    SUCCESS(henka_authoring_mesh_add_face(mesh,ids,4U,0U,true,&face));
    REQUIRE(henka_authoring_morph_set_capture(set,2U,"Replaced",mesh)==HENKA_ERROR_INVALID_ARGUMENT);
    REQUIRE(henka_authoring_morph_set_get_target_count(set)==1U);
    henka_authoring_morph_set_destroy(set);
    henka_authoring_mesh_destroy(mesh);
    henka_authoring_mesh_destroy(result);
    return 0;
}
int main(void)
{
    const size_t before=henka_memory_get_allocation_count();
    REQUIRE(test_sculpt_capture()==0);
    REQUIRE(test_reconstruction()==0);
    REQUIRE(test_rejections()==0);
    REQUIRE(test_preset_roundtrip()==0);
    REQUIRE(henka_memory_get_allocation_count()==before);
    puts("Native sparse morph reconstruction and rejection PASS");
    return 0;
}
