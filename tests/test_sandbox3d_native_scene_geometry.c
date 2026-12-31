#include <henka/core.h>
#include "../examples/sandbox3d/native_scene_metadata.h"
#include <henka/authoring_modeling.h>
#include <henka/memory.h>
#include <henka/authoring_vegetation.h>
#include <henka/persistence.h>
#include <henka/scene.h>
#include <math.h>
#include "../examples/sandbox3d/project_save_transaction.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#include <windows.h>
#define CREATE_DIRECTORY(p) _mkdir(p)
#define REMOVE_DIRECTORY(p) _rmdir(p)
#define PROCESS_ID() _getpid()
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#define CREATE_DIRECTORY(p) mkdir(p,0700)
#define REMOVE_DIRECTORY(p) rmdir(p)
#define PROCESS_ID() getpid()
#endif

#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
/* GNU-compatible linker wrapping is a test-only seam. All real allocations
 * remain under Henka's existing memory owner. */
static size_t fault_index = SIZE_MAX, fault_calls;
void* __real_henka_malloc(size_t size);
void* __real_henka_calloc(size_t count,size_t size);
void* __real_henka_realloc(void* ptr,size_t size);
void* __wrap_henka_malloc(size_t size)
{
    return fault_calls++ == fault_index ? NULL : __real_henka_malloc(size);
}
void* __wrap_henka_calloc(size_t count,size_t size)
{
    return fault_calls++ == fault_index ? NULL : __real_henka_calloc(count,size);
}
void* __wrap_henka_realloc(void* ptr,size_t size)
{
    return fault_calls++ == fault_index ? NULL : __real_henka_realloc(ptr,size);
}
#endif

static size_t count_native_files(const char* root)
{
    size_t count = 0;
#ifdef _WIN32
    char pattern[256];
    WIN32_FIND_DATAA data;
    assert(snprintf(pattern,sizeof(pattern),"%s/henka_native_*.*",root)>0);
    HANDLE search=FindFirstFileA(pattern,&data);
    if (search==INVALID_HANDLE_VALUE) return 0;
    do { ++count; } while (FindNextFileA(search,&data));
    assert(FindClose(search));
#else
    DIR* directory=opendir(root);
    assert(directory);
    struct dirent* entry;
    while ((entry=readdir(directory))!=NULL)
        if (strncmp(entry->d_name,"henka_native_",13)==0 ) ++count;
    assert(closedir(directory)==0);
#endif
    return count;
}

static void verify_source(const char* root,const henka_scene_document* doc,
    henka_scene_document_id id,size_t vertices,size_t faces,char* path,size_t path_size)
{
    henka_scene_document_object object;
    henka_authoring_mesh* mesh=NULL;
    char* resolved=NULL;
    assert(henka_scene_document_get_object(doc,id,&object)==HENKA_SUCCESS);
    assert(object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH);
    assert(henka_path_resolve_confined(root,object.source.path,&resolved)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_load_file_new(resolved,&mesh)==HENKA_SUCCESS);
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    assert(counts.vertices==vertices && counts.faces==faces);
    assert(henka_authoring_mesh_validate(mesh));
    assert(strlen(resolved)<path_size);
    memcpy(path,resolved,strlen(resolved)+1U);
    henka_authoring_mesh_destroy(mesh);
    henka_free(resolved);
}

static void rewrite_scene_version_27(const char* root,const char* relative)
{
    char* path=NULL; FILE* file=NULL;
    const unsigned char version[4]={27U,0U,0U,0U};
    assert(henka_path_resolve_confined(root,relative,&path)==HENKA_SUCCESS);
#ifdef _WIN32
    assert(fopen_s(&file,path,"r+b")==0 && file);
#else
    file=fopen(path,"r+b");assert(file);
#endif
    assert(fseek(file,4L,SEEK_SET)==0 && fwrite(version,1,4,file)==4 && fclose(file)==0);
    henka_free(path);
}

/* A public outdoor ceramic stall. Local child offsets keep the merchandise
 * on its display when the entire stand moves. Dimensions are in metres. */
typedef enum market_shape { COURT_SLAB, COURT_VESSEL, COURT_CANOPY, COURT_POST, COURT_FOLIAGE,
    SHOP_CAB, SHOP_WHEEL, SHOP_TREE, SHOP_GROUND, SHOP_HOSE, SHOP_GLASS, SHOP_LETTERS } market_shape;
typedef struct market_part
{
    const char* name;
    int parent;
    market_shape shape;
    henka_vec3 position, size;
    unsigned rgb;
    const char* prompt;
} market_part;

static henka_authoring_mesh* market_source(const market_part* part)
{
    const henka_authoring_mesh_desc desc={256,512,256,24};
    henka_authoring_mesh* mesh=NULL;
    const henka_vec3 d=part->size;
    switch (part->shape)
    {
        case SHOP_HOSE:
        {
            /* A continuous return bend with two vertical legs. Each ring
             * shares its vertices with both adjacent bands. */
            enum { sides=8, turns=16, rings=turns+3 };
            henka_authoring_vertex_id loop[rings][sides];
            assert(henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS);
            for (size_t i=0;i<rings;++i)
            {
                const size_t step=i==0?0:(i>turns+1?turns:i-1);
                const float angle=HENKA_PI*(float)step/(float)turns;
                const float lift=i==0?0.74f:(i==rings-1?0.11f:0.0f);
                for (size_t j=0;j<sides;++j)
                {
                    const float phase=2.0f*HENKA_PI*(float)j/(float)sides;
                    const float radius=0.5f*d.z;
                    const henka_vec3 pt={(d.x*0.5f+radius*cosf(phase))*cosf(angle),
                        lift-(d.y+radius*cosf(phase))*sinf(angle),radius*sinf(phase)};
                    assert(henka_authoring_mesh_add_vertex(mesh,pt,
                        (henka_vec2){(float)j/sides,(float)i/(rings-1)},0,&loop[i][j])==HENKA_SUCCESS);
                }
            }
            for (size_t i=1;i<rings;++i)
                for (size_t j=0;j<sides;++j)
                {
                    const size_t next=(j+1)%sides;
                    const henka_authoring_vertex_id quad[]={loop[i-1][j],loop[i-1][next],loop[i][next],loop[i][j]};
                    henka_authoring_face_id face;
                    assert(henka_authoring_mesh_add_face(mesh,quad,4,0,true,&face)==HENKA_SUCCESS);
                    if (next==0)
                    {
                        assert(henka_authoring_mesh_set_face_corner_uv(mesh,face,1,
                            (henka_vec2){1,(float)(i-1)/(rings-1)})==HENKA_SUCCESS);
                        assert(henka_authoring_mesh_set_face_corner_uv(mesh,face,2,
                            (henka_vec2){1,(float)i/(rings-1)})==HENKA_SUCCESS);
                    }
                    henka_vec3 normal;
                    assert(henka_authoring_mesh_get_face_normal(mesh,face,&normal)==HENKA_SUCCESS);
                    /* On the two straight legs the outer wall faces away
                     * from the bend, in opposite X directions. */
                    if (j==0 && i==1) assert(normal.x>0.9f);
                    if (j==0 && i==rings-1) assert(normal.x< -0.9f);
                    for (size_t corner=0;corner<4;++corner)
                    {
                        henka_vec2 uv;
                        assert(henka_authoring_mesh_get_face_corner_uv(mesh,face,corner,&uv)==HENKA_SUCCESS);
                        const float u=(float)(j+(corner==1 || corner==2))/(float)sides;
                        const float v=(float)(i-(corner<2))/(float)(rings-1);
                        assert(fabsf(uv.x-u)<1e-6f && fabsf(uv.y-v)<1e-6f);
                    }
                }
            break;
        }
        case SHOP_LETTERS:
        {
            /* Raised gold lettering on the front face of the dark sign. */
            static const char* rows[]={
                "11111011100111001000001111",
                "00100100011000101000010000",
                "00100100011000101000001110",
                "00100100011000101000000001",
                "00100011100111001111011110"
            };
            const henka_authoring_mesh_desc lettering={520,520,130,4};
            assert(henka_authoring_mesh_create(&lettering,&mesh)==HENKA_SUCCESS);
            for (size_t y=0;y<5;++y)
                for (size_t x=0;x<strlen(rows[y]);++x)
                {
                    if (rows[y][x]!='1') continue;
                    henka_authoring_vertex_id corners[4];
                    henka_authoring_face_id face;
                    for (size_t k=0;k<4;++k)
                    {
                        const float u=(k==1 || k==2)?1.0f:0.0f;
                        const float v=k>=2?1.0f:0.0f;
                        const henka_vec3 pt={d.x*(((float)x+u)/26.0f-0.5f),
                            d.y*((4.0f-(float)y+v)/5.0f-0.5f),d.z};
                        assert(henka_authoring_mesh_add_vertex(mesh,pt,(henka_vec2){u,v},0,&corners[k])==HENKA_SUCCESS);
                    }
                    assert(henka_authoring_mesh_add_face(mesh,corners,4,0,false,&face)==HENKA_SUCCESS);
                }
            break;
        }
        case SHOP_TREE:
        {
            const henka_authoring_mesh_desc capacity={1024,4096,2048,8};
            const henka_authoring_tree_desc tree={d.y,0.19f,d.x,5,8,(uint32_t)(d.y*100)};
            assert(henka_authoring_mesh_create_tree(&capacity,&tree,&mesh)==HENKA_SUCCESS);
            break;
        }
        case SHOP_CAB:
        case SHOP_WHEEL:
        case SHOP_GROUND:
        {
            if (part->shape==SHOP_GROUND)
                assert(henka_authoring_mesh_create_grid(&desc,d.x,d.z,12,12,&mesh)==HENKA_SUCCESS);
            else if (part->shape==SHOP_WHEEL)
                assert(henka_authoring_mesh_create_cylinder(&desc,d.x/2,d.y,24,&mesh)==HENKA_SUCCESS);
            else
                assert(henka_authoring_mesh_create_box(&desc,d.x,d.y,d.z,&mesh)==HENKA_SUCCESS);
            const size_t count=henka_authoring_mesh_get_counts(mesh).vertices;
            for (size_t i=0;i<count;++i)
            {
                henka_authoring_vertex_id id;
                assert(henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)==HENKA_SUCCESS);
                henka_vec3 v=henka_authoring_mesh_get_vertex(mesh,id)->position;
                if (part->shape==SHOP_WHEEL) v=(henka_vec3){v.y,-v.x,v.z};
                else if (part->shape==SHOP_GROUND)
                    v.y=d.y*(0.55f*sinf(v.x*0.5f)+0.45f*cosf(v.z*0.7f));
                else if (v.y>0 && v.z>0) v.z-=0.28f;
                assert(henka_authoring_mesh_set_vertex_position(mesh,id,v)==HENKA_SUCCESS);
            }
            break;
        }
        case SHOP_GLASS:
        case COURT_SLAB:
            assert(henka_authoring_mesh_create_box(&desc,d.x,d.y,d.z,&mesh)==HENKA_SUCCESS);
            break;
        case COURT_POST:
            assert(henka_authoring_mesh_create_cylinder(&desc,d.x/2,d.y,12,&mesh)==HENKA_SUCCESS);
            break;
        case COURT_CANOPY:
        case COURT_FOLIAGE:
            assert(henka_authoring_mesh_create_cone(&desc,d.x/2,d.y,16,&mesh)==HENKA_SUCCESS);
            break;
        case COURT_VESSEL:
            assert(henka_authoring_mesh_create_vessel(&desc,d.x*0.315f,d.x/2,d.y,0.015f,16,&mesh)==HENKA_SUCCESS);
            break;
    }
    assert(mesh && henka_authoring_mesh_validate(mesh));
    return mesh;
}

/* A Scene Document stores world transforms. Reconstruct the authored
 * transforms in the real native runtime using the bridge's KEEP_WORLD
 * semantics, then check child offsets and a translation of the west display. */
static henka_scene* market_materialize(const henka_scene_document* document,
    const market_part* parts,const sandbox3d_project_native_geometry* sources,
    size_t count,henka_entity* entities)
{
    henka_scene* scene=NULL;
    assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    for (size_t i=0;i<count;++i)
    {
        henka_scene_document_object object;
        assert(henka_scene_document_get_object(document,sources[i].id,&object)==HENKA_SUCCESS);
        entities[i]=henka_scene_create_entity_named(scene,object.name);
        assert(entities[i]!=HENKA_INVALID_ENTITY);
        assert(henka_scene_set_entity_transform(scene,entities[i],object.transform)==HENKA_SUCCESS);
        if (parts[i].parent>=0)
            assert(henka_scene_set_entity_parent(scene,entities[i],entities[parts[i].parent],
                HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    }
    return scene;
}

static void market_check_offsets(henka_scene* scene,const market_part* parts,
    const henka_entity* entities,size_t count,float west_translation)
{
    for (size_t i=0;i<count;++i)
    {
        henka_transform local,world;
        henka_entity parent=HENKA_INVALID_ENTITY;
        assert(henka_scene_get_entity_local_transform(scene,entities[i],&local)==HENKA_SUCCESS);
        assert(henka_scene_get_entity_world_transform(scene,entities[i],&world)==HENKA_SUCCESS);
        assert(henka_scene_get_entity_parent(scene,entities[i],&parent)==HENKA_SUCCESS);
        henka_vec3 expected=parts[i].position;
        if (i==1U) expected.x+=west_translation;
        assert(fabsf(local.position.x-expected.x)<1e-5f &&
            fabsf(local.position.y-expected.y)<1e-5f &&
            fabsf(local.position.z-expected.z)<1e-5f);
        assert(parent==(parts[i].parent<0?HENKA_INVALID_ENTITY:entities[parts[i].parent]));
        for (int p=parts[i].parent;p>=0;p=parts[p].parent)
        {
            expected.x+=parts[p].position.x+(p==1?west_translation:0);
            expected.y+=parts[p].position.y;
            expected.z+=parts[p].position.z;
        }
        assert(fabsf(world.position.x-expected.x)<1e-5f &&
            fabsf(world.position.y-expected.y)<1e-5f &&
            fabsf(world.position.z-expected.z)<1e-5f);
    }
}

typedef enum market_view { COURTYARD, EXTERIOR, AISLE, CHECKOUT, FORECOURT } market_view;

static void verify_market(const char* root,bool retain,market_view view)
{
    const bool shop=view!=COURTYARD;
    static const market_part pottery[]={
        {"Courtyard",-1,COURT_SLAB,{0,-0.1f,0},{12,0.2f,10},0xb4a490,NULL},
        {"West display",-1,COURT_SLAB,{-1.6f,0.42f,0},{1.2f,0.84f,3},0x634336,NULL},
        {"East display",-1,COURT_SLAB,{1.6f,0.42f,0},{1.2f,0.84f,3},0x634336,NULL},
        {"Cobalt pot",1,COURT_VESSEL,{0,0.6f,0.9f},{0.36f,0.36f,0.36f},0x164ca4,"Inspect cobalt glaze"},
        {"Celadon bowl",1,COURT_VESSEL,{0,0.5f,0},{0.42f,0.16f,0.42f},0x72b9a0,"Inspect celadon bowl"},
        {"Ochre pot",1,COURT_VESSEL,{0,0.56f,-0.9f},{0.28f,0.28f,0.28f},0xd58134,"Inspect ochre pot"},
        {"Clay planter",2,COURT_VESSEL,{0,0.62f,0.8f},{0.5f,0.4f,0.5f},0xa84d35,"Inspect planter"},
        {"Salt bowl",2,COURT_VESSEL,{0,0.49f,-0.8f},{0.38f,0.14f,0.38f},0xe8d8bb,"Inspect salt bowl"},
        {"Sunshade mast",2,COURT_POST,{0,1.42f,0},{0.09f,2,0.09f},0x624731,NULL},
        {"Sunshade",8,COURT_CANOPY,{0,1.25f,0},{3,0.5f,3},0xd56342,NULL},
        {"Cash desk",-1,COURT_SLAB,{0,0.5f,-3},{2,1,0.8f},0x38546e,"Pay for ceramics"},
        {"Card reader",10,COURT_SLAB,{0.55f,0.55f,0.18f},{0.18f,0.1f,0.25f},0x21262d,NULL},
        {"Courtyard pine",-1,COURT_POST,{-4,1.1f,2},{0.32f,2.2f,0.32f},0x694a31,NULL},
        {"Pine crown",12,COURT_FOLIAGE,{0,1.65f,0},{2.5f,3.4f,2.5f},0x225d43,NULL},
        {"Entry marker",-1,COURT_SLAB,{2.8f,1,3},{1.1f,2,0.12f},0x176062,"Read market hours"}
    };
    /* Bay Supply. The entrance faces positive Z. The shelving is assembled
     * in local metres so moving a bay also moves its stock and price rails. */
    static const market_part hardware[]={
        {"Polished floor",-1,COURT_SLAB,{0,-0.1f,-4},{10,0.2f,8},0xb2aaa0,NULL},
        {"Paint bay",-1,COURT_SLAB,{-2,0.12f,-4},{1.1f,0.24f,3},0x324755,NULL},
        {"Paint rack spine",1,COURT_SLAB,{0,0.95f,0},{0.09f,1.66f,3},0x476573,NULL},
        {"Lower shelf",1,COURT_SLAB,{0,0.54f,0},{1.1f,0.06f,3},0xd89032,NULL},
        {"Upper shelf",1,COURT_SLAB,{0,1.18f,0},{1.1f,0.06f,3},0xd89032,NULL},
        {"Primer",3,COURT_POST,{0.29f,0.23f,0.9f},{0.4f,0.4f,0.4f},0xf6edcf,"Inspect primer"},
        {"Primer lid",5,COURT_POST,{0,0.21f,0},{0.42f,0.02f,0.42f},0x547d90,NULL},
        {"Blue enamel",3,COURT_POST,{0.29f,0.23f,0.35f},{0.4f,0.4f,0.4f},0x285199,"Inspect enamel"},
        {"Rust paint",3,COURT_POST,{0.29f,0.23f,-0.2f},{0.4f,0.4f,0.4f},0xb64122,NULL},
        {"Brass planter",4,COURT_VESSEL,{0.28f,0.2f,0.7f},{0.4f,0.34f,0.4f},0xc79543,"Inspect planter"},
        {"Clay planter",4,COURT_VESSEL,{0.28f,0.2f,0},{0.4f,0.34f,0.4f},0xac5030,"Inspect clay planter"},
        {"Fastener bay",-1,COURT_SLAB,{2,0.12f,-4.8f},{1.1f,0.24f,3},0x324755,NULL},
        {"Bin backing",11,COURT_SLAB,{0,0.95f,0},{0.09f,1.66f,3},0x476573,NULL},
        {"Bin shelf",11,COURT_SLAB,{0,0.72f,0},{1.1f,0.06f,3},0xd89032,NULL},
        {"Nails",13,COURT_SLAB,{-0.3f,0.18f,1},{0.4f,0.3f,0.6f},0xb74623,"Inspect nails"},
        {"Screws",13,COURT_SLAB,{-0.3f,0.18f,0.28f},{0.4f,0.3f,0.6f},0xf3ba33,NULL},
        {"Bolts",13,COURT_SLAB,{-0.3f,0.18f,-0.44f},{0.4f,0.3f,0.6f},0x426290,NULL},
        {"Sales counter",-1,COURT_SLAB,{2.65f,0.5f,-1.6f},{2.3f,1,0.85f},0x74503a,"Check out"},
        {"Countertop",17,COURT_SLAB,{0,0.54f,0},{2.42f,0.08f,0.97f},0xd1b27b,NULL},
        {"Register",18,COURT_SLAB,{-0.6f,0.14f,0},{0.48f,0.2f,0.4f},0x24282a,NULL},
        {"Till display",19,COURT_SLAB,{0,0.22f,0.14f},{0.42f,0.24f,0.05f},0x4c94a8,NULL},
        {"West wall",-1,COURT_SLAB,{-5,1.8f,-4},{0.2f,3.6f,8},0xc2b99e,NULL},
        {"East wall",-1,COURT_SLAB,{5,1.8f,-4},{0.2f,3.6f,8},0xc2b99e,NULL},
        {"Rear wall",-1,COURT_SLAB,{0,1.8f,-8},{10,3.6f,0.2f},0x9a826a,NULL},
        {"West facade",-1,COURT_SLAB,{-3,0.375f,0},{4,0.75f,0.2f},0x884732,NULL},
        {"East facade",-1,COURT_SLAB,{3,0.375f,0},{4,0.75f,0.2f},0x884732,NULL},
        {"Lintel",-1,COURT_SLAB,{0,3,0},{2,1.2f,0.2f},0x884732,NULL},
        {"Roof",-1,COURT_SLAB,{0,3.7f,-4},{10.8f,0.2f,9},0x34424b,NULL},
        {"Canopy",26,COURT_SLAB,{0,-0.55f,0.83f},{8,0.14f,1.6f},0x1c5859,NULL},
        {"Fascia",26,COURT_SLAB,{0,0.06f,0.17f},{4,0.9f,0.12f},0x182f36,"Read tool department sign"},
        {"Tool sign",29,SHOP_LETTERS,{0,0,0.065f},{3,0.6f,0.02f},0xfdd065,NULL},
        {"Parking",-1,COURT_SLAB,{0,-0.1f,5.15f},{15,0.2f,10.3f},0x4c5053,NULL},
        {"Bay line one",31,COURT_SLAB,{-4.8f,0.104f,0},{0.1f,0.008f,5.5f},0xe6dfaa,NULL},
        {"Bay line two",31,COURT_SLAB,{-1.8f,0.104f,0},{0.1f,0.008f,5.5f},0xe6dfaa,NULL},
        {"Service van",-1,COURT_SLAB,{-3.3f,0.76f,5.1f},{1.88f,0.62f,4.55f},0x9c422c,"Inspect service van"},
        {"Cargo shell",34,COURT_SLAB,{0,0.87f,-0.88f},{1.85f,1.12f,2.76f},0xbc5834,NULL},
        {"Cab",34,SHOP_CAB,{0,0.77f,1.01f},{1.76f,0.92f,1.02f},0x243541,NULL},
        {"Cab roof",34,COURT_SLAB,{0,1.27f,0.87f},{1.86f,0.08f,0.74f},0xb55231,NULL},
        {"Front bumper",34,COURT_SLAB,{0,-0.17f,2.32f},{1.92f,0.18f,0.12f},0x252a2c,NULL},
        {"Left lamp",34,COURT_SLAB,{-0.67f,0.14f,2.29f},{0.37f,0.16f,0.05f},0xffeab3,NULL},
        {"Right lamp",34,COURT_SLAB,{0.67f,0.14f,2.29f},{0.37f,0.16f,0.05f},0xffeab3,NULL},
        {"Front left tyre",34,SHOP_WHEEL,{-0.9f,-0.4f,1.43f},{0.72f,0.24f,0.72f},0x202124,NULL},
        {"Front right tyre",34,SHOP_WHEEL,{0.9f,-0.4f,1.43f},{0.72f,0.24f,0.72f},0x202124,NULL},
        {"Rear left tyre",34,SHOP_WHEEL,{-0.9f,-0.4f,-1.5f},{0.72f,0.24f,0.72f},0x202124,NULL},
        {"Rear right tyre",34,SHOP_WHEEL,{0.9f,-0.4f,-1.5f},{0.72f,0.24f,0.72f},0x202124,NULL},
        {"Meadow",-1,SHOP_GROUND,{0,-0.22f,0},{36,0.14f,32},0x637349,NULL},
        {"West elm",-1,SHOP_TREE,{-8,-0.22f,1},{1.9f,5.6f,0},0x355735,NULL},
        {"East elm",-1,SHOP_TREE,{8,-0.22f,4},{2.2f,6.7f,0},0x456d39,NULL},
        {"Hedgerow",-1,SHOP_TREE,{7,-0.22f,-5},{1.6f,4.4f,0},0x36594b,NULL},
        {"South island",-1,COURT_SLAB,{5.55f,0.09f,3.5f},{2.4f,0.18f,2.1f},0xaaa59a,NULL},
        {"South dispenser",49,COURT_SLAB,{0,0.64f,0},{0.86f,1.1f,0.68f},0xb83225,"Inspect dispenser"},
        {"South meter",50,COURT_SLAB,{0,0.87f,0},{1.05f,0.64f,0.75f},0xfaf4df,NULL},
        {"South readout",51,COURT_SLAB,{-0.53f,0.04f,0},{0.02f,0.32f,0.52f},0x183441,NULL},
        {"South crown",51,COURT_SLAB,{0,0.38f,0},{1.17f,0.12f,0.87f},0xc73d25,NULL},
        {"South nozzle",50,COURT_SLAB,{-0.32f,0.22f,0.38f},{0.11f,0.42f,0.1f},0x202326,NULL},
        {"South hose",50,SHOP_HOSE,{0,-0.1f,0.37f},{0.64f,0.32f,0.05f},0x18181a,NULL},
        {"South keypad",50,COURT_SLAB,{-0.45f,0.29f,0},{0.04f,0.24f,0.22f},0x242733,NULL},
        {"South left guard",49,COURT_POST,{-0.96f,0.53f,-0.78f},{0.13f,0.88f,0.13f},0xffb632,NULL},
        {"South right guard",49,COURT_POST,{-0.96f,0.53f,0.78f},{0.13f,0.88f,0.13f},0xffb632,NULL},
        {"North island",-1,COURT_SLAB,{5.55f,0.09f,7},{2.4f,0.18f,2.1f},0xaaa59a,NULL},
        {"North dispenser",59,COURT_SLAB,{0,0.64f,0},{0.86f,1.1f,0.68f},0xb83225,"Inspect dispenser"},
        {"North meter",60,COURT_SLAB,{0,0.87f,0},{1.05f,0.64f,0.75f},0xfaf4df,NULL},
        {"North readout",61,COURT_SLAB,{-0.53f,0.04f,0},{0.02f,0.32f,0.52f},0x183441,NULL},
        {"North crown",61,COURT_SLAB,{0,0.38f,0},{1.17f,0.12f,0.87f},0xc73d25,NULL},
        {"North nozzle",60,COURT_SLAB,{-0.32f,0.22f,0.38f},{0.11f,0.42f,0.1f},0x202326,NULL},
        {"North hose",60,SHOP_HOSE,{0,-0.1f,0.37f},{0.64f,0.32f,0.05f},0x18181a,NULL},
        {"North keypad",60,COURT_SLAB,{-0.45f,0.29f,0},{0.04f,0.24f,0.22f},0x242733,NULL},
        {"North left guard",59,COURT_POST,{-0.96f,0.53f,-0.78f},{0.13f,0.88f,0.13f},0xffb632,NULL},
        {"North right guard",59,COURT_POST,{-0.96f,0.53f,0.78f},{0.13f,0.88f,0.13f},0xffb632,NULL},
        {"Blue lid",7,COURT_POST,{0,0.21f,0},{0.42f,0.02f,0.42f},0xd1d6da,NULL},
        {"Rust lid",8,COURT_POST,{0,0.21f,0},{0.42f,0.02f,0.42f},0xd1d6da,NULL},
        {"Pine stain",3,COURT_POST,{0.29f,0.21f,-0.76f},{0.34f,0.36f,0.34f},0x947253,"Inspect stain"},
        {"Pine stain lid",71,COURT_POST,{0,0.19f,0},{0.36f,0.02f,0.36f},0xded8cd,NULL},
        {"Oak stain",3,COURT_POST,{0.29f,0.21f,-1.2f},{0.34f,0.36f,0.34f},0x684838,"Inspect stain"},
        {"Oak stain lid",73,COURT_POST,{0,0.19f,0},{0.36f,0.02f,0.36f},0xded8cd,NULL},
        {"West header",-1,COURT_SLAB,{-3,3,0},{4,1.2f,0.2f},0x884732,NULL},
        {"West left pier",-1,COURT_SLAB,{-4.85f,1.575f,0},{0.3f,1.65f,0.2f},0x80442d,NULL},
        {"West right pier",-1,COURT_SLAB,{-1.15f,1.575f,0},{0.3f,1.65f,0.2f},0x80442d,NULL},
        {"West glazing",-1,SHOP_GLASS,{-3,1.575f,0},{3.4f,1.65f,0.025f},0x73bfc9,NULL},
        {"West sill",78,COURT_SLAB,{0,-0.79f,0.03f},{3.45f,0.07f,0.24f},0xc1b39c,NULL},
        {"West transom",78,COURT_SLAB,{0,0.48f,0},{3.4f,0.05f,0.1f},0x17343a,NULL},
        {"West left mullion",78,COURT_SLAB,{-0.57f,0,0},{0.05f,1.65f,0.09f},0x17343a,NULL},
        {"West right mullion",78,COURT_SLAB,{0.57f,0,0},{0.05f,1.65f,0.09f},0x17343a,NULL},
        {"East header",-1,COURT_SLAB,{3,3,0},{4,1.2f,0.2f},0x884732,NULL},
        {"East left pier",-1,COURT_SLAB,{1.15f,1.575f,0},{0.3f,1.65f,0.2f},0x80442d,NULL},
        {"East right pier",-1,COURT_SLAB,{4.85f,1.575f,0},{0.3f,1.65f,0.2f},0x80442d,NULL},
        {"East glazing",-1,SHOP_GLASS,{3,1.575f,0},{3.4f,1.65f,0.025f},0x73bfc9,NULL},
        {"East sill",86,COURT_SLAB,{0,-0.79f,0.03f},{3.45f,0.07f,0.24f},0xc1b39c,NULL},
        {"East transom",86,COURT_SLAB,{0,0.48f,0},{3.4f,0.05f,0.1f},0x17343a,NULL},
        {"East left mullion",86,COURT_SLAB,{-0.57f,0,0},{0.05f,1.65f,0.09f},0x17343a,NULL},
        {"East right mullion",86,COURT_SLAB,{0.57f,0,0},{0.05f,1.65f,0.09f},0x17343a,NULL}
    };
    const market_part* parts=shop?hardware:pottery;
    const size_t part_count=shop?sizeof(hardware)/sizeof(*hardware):sizeof(pottery)/sizeof(*pottery);
    enum { capacity=(sizeof(hardware)>sizeof(pottery)?sizeof(hardware):sizeof(pottery))/sizeof(market_part) };
    const size_t baseline=henka_memory_get_allocation_count();
    henka_scene_document *doc=NULL,*published=NULL,*reopened=NULL,*changed=NULL;
    henka_settings* manifest=NULL;
    henka_authoring_mesh* meshes[capacity]={0};
    sandbox3d_project_native_geometry sources[capacity]={0};
    assert(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    assert(henka_scene_document_create(&reopened)==HENKA_SUCCESS);
    assert(henka_scene_document_set_name(doc,shop?"Bay Supply":"Kiln Court")==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_perspective(1.04719755f,16.0f/9.0f,0.05f,100.0f);
    camera.position=shop?(henka_vec3){5,3.2f,12}:(henka_vec3){9,7,10};
    henka_vec3 target={0,0.8f,0};
    if (view==FORECOURT)
    {
        camera.position=(henka_vec3){2.25f,1.65f,8.75f};
        target=(henka_vec3){5.55f,1.0f,5.85f};
    }
    if (view==AISLE)
    {
        camera.position=(henka_vec3){0,1.55f,-0.55f};
        target=(henka_vec3){-2.22f,1.5f,-4.0f};
    }
    if (view==CHECKOUT)
    {
        camera.position=(henka_vec3){0.15f,1.6f,-2.85f};
        /* Aim at the checkout counter fascia. The register is a separate
         * opaque object above it; normal interaction must not tunnel through
         * its blocked surface merely to reach the counter. */
        target=(henka_vec3){2.65f,0.35f,-1.6f};
    }
    assert(henka_camera_look_at(&camera,target));
    assert(henka_scene_document_set_camera(doc,&camera)==HENKA_SUCCESS);
    assert(henka_settings_create(&manifest)==HENKA_SUCCESS);
    assert(henka_settings_set_int(manifest,"schema_version",1)==HENKA_SUCCESS);
    assert(henka_settings_set_string(manifest,"startup_scene","court.hscene")==HENKA_SUCCESS);
    for (size_t i=0;i<part_count;++i)
    {
        const market_part* part=&parts[i];
        henka_scene_document_object o=henka_scene_document_object_default();
        assert(strlen(part->name)<sizeof(o.name));
        memcpy(o.name,part->name,strlen(part->name)+1);
        if (part->parent>=0)
        {
            assert((size_t)part->parent<i);
            o.parent_id=sources[part->parent].id;
        }
        /* The manifest is world-space; the fixture's dimensions are local
         * translations with identity rotation and scale. */
        o.transform.position=part->position;
        if (part->parent>=0)
        {
            henka_scene_document_object parent;
            assert(henka_scene_document_get_object(doc,o.parent_id,&parent)==HENKA_SUCCESS);
            o.transform.position.x+=parent.transform.position.x;
            o.transform.position.y+=parent.transform.position.y;
            o.transform.position.z+=parent.transform.position.z;
        }
        o.visible=true;
        o.renderer.enabled=true;
        o.renderer.material_override=true;
        o.renderer.base_color=(henka_vec4){(float)(part->rgb>>16)/255.0f,
            (float)((part->rgb>>8)&255U)/255.0f,(float)(part->rgb&255U)/255.0f,1};
        o.renderer.roughness=part->shape==COURT_VESSEL ? 0.19f : 0.78f;
        if (part->shape==SHOP_GLASS)
        {
            o.renderer.alpha_mode=HENKA_MATERIAL_ALPHA_BLENDED;
            o.renderer.base_color.w=0.28f;
            o.renderer.roughness=0.12f;
        }
        if ((part->shape==COURT_SLAB || part->shape==SHOP_GLASS) && part->parent<0)
        {
            o.physics.enabled=true;
            o.physics.body_type=HENKA_PHYSICS_BODY_STATIC;
            o.physics.shape=HENKA_PHYSICS_SHAPE_BOX;
            o.physics.box_half_extents=(henka_vec3){part->size.x/2,part->size.y/2,part->size.z/2};
        }
        if (part->prompt)
        {
            o.interaction.enabled=true;
            o.interaction.max_distance=2.0f;
            assert(strlen(part->prompt)<sizeof(o.interaction.prompt));
            memcpy(o.interaction.prompt,part->prompt,strlen(part->prompt)+1);
        }
        assert(henka_scene_document_add_object(doc,&o,&sources[i].id)==HENKA_SUCCESS);
        meshes[i]=market_source(part);
        sources[i].mesh=meshes[i];
    }
    assert(sandbox3d_project_save_native_geometry_transaction(doc,manifest,root,
        "court.hscene","henka.project",false,sources,part_count,&published)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(reopened,root,"court.hscene")==HENKA_SUCCESS);
    bool same=false;
    assert(henka_scene_document_content_equal(reopened,published,&same)==HENKA_SUCCESS && same);
    assert(henka_scene_document_get_object_count(reopened)==part_count);
    assert(count_native_files(root)==part_count);
    henka_entity entities[capacity]={0};
    henka_scene* runtime=market_materialize(reopened,parts,sources,part_count,entities);
    market_check_offsets(runtime,parts,entities,part_count,0);
    char* paths[capacity]={0};
    for (size_t i=0;i<part_count;++i)
    {
        henka_scene_document_object o;
        assert(henka_scene_document_get_object(reopened,sources[i].id,&o)==HENKA_SUCCESS);
        assert(!strcmp(o.name,parts[i].name));
        if (parts[i].parent>=0) assert(o.parent_id==sources[parts[i].parent].id);
        if (parts[i].prompt) assert(o.interaction.enabled && !strcmp(o.interaction.prompt,parts[i].prompt));
        assert(henka_path_resolve_confined(root,o.source.path,&paths[i])==HENKA_SUCCESS);
        for (size_t k=0;k<i;++k) assert(strcmp(paths[k],paths[i]));
        assert(henka_authoring_mesh_matches_file(meshes[i],paths[i],&same)==HENKA_SUCCESS && same);
    }
    /* Move an entire display. Reject ambiguous ownership before writing,
     * verify the previous scene, then publish just the transform change. */
    /* Move the runtime root; capture the actual world transforms of its
     * descendants, rather than updating the parent record alone. This is
     * the same transform authority used by the scene document bridge. */
    henka_transform stand;
    assert(henka_scene_get_entity_local_transform(runtime,entities[1],&stand)==HENKA_SUCCESS);
    stand.position.x-=0.5f;
    assert(henka_scene_set_entity_local_transform(runtime,entities[1],stand)==HENKA_SUCCESS);
    market_check_offsets(runtime,parts,entities,part_count,-0.5f);
    for (size_t i=0;i<part_count;++i)
    {
        henka_scene_document_object object;
        assert(henka_scene_document_get_object(reopened,sources[i].id,&object)==HENKA_SUCCESS);
        /* Persist every descendant of West display, not just direct children. */
        bool moved=i==1U;
        for (int p=parts[i].parent;p>=0;p=parts[p].parent)
            if (p==1) moved=true;
        if (moved)
        {
            assert(henka_scene_get_entity_world_transform(runtime,entities[i],&object.transform)==HENKA_SUCCESS);
            assert(henka_scene_document_set_object(reopened,&object)==HENKA_SUCCESS);
        }
    }
    henka_scene_destroy(runtime);
    const sandbox3d_project_native_geometry bad[]={sources[3],sources[3]};
    assert(sandbox3d_project_save_native_geometry_transaction(reopened,manifest,root,
        "court.hscene","henka.project",true,bad,2,&changed)!=HENKA_SUCCESS);
    assert(!changed && count_native_files(root)==part_count);
    assert(henka_scene_document_load_file(doc,root,"court.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(doc,published,&same)==HENKA_SUCCESS && same);
    runtime=market_materialize(doc,parts,sources,part_count,entities);
    market_check_offsets(runtime,parts,entities,part_count,0);
    henka_scene_destroy(runtime);
    assert(sandbox3d_project_save_native_geometry_transaction(reopened,manifest,root,
        "court.hscene","henka.project",true,NULL,0,&changed)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(doc,root,"court.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(doc,reopened,&same)==HENKA_SUCCESS && same);
    assert(henka_scene_document_content_equal(doc,published,&same)==HENKA_SUCCESS && !same);
    runtime=market_materialize(doc,parts,sources,part_count,entities);
    market_check_offsets(runtime,parts,entities,part_count,-0.5f);
    if (view==AISLE)
    {
        /* The editor opens the moved bay. Keep its editable subject in the
         * central third with the side panels both shown and hidden. */
        henka_camera restored;
        assert(henka_scene_document_get_camera(doc,&restored)==HENKA_SUCCESS);
        size_t subject=0;
        while (subject<part_count && strcmp(parts[subject].name,"Clay planter")) ++subject;
        assert(subject<part_count);
        henka_transform world;
        assert(henka_scene_get_entity_world_transform(runtime,entities[subject],&world)==HENKA_SUCCESS);
        const henka_vec3 direction=henka_vec3_normalize(henka_vec3_subtract(world.position,restored.position));
        assert(henka_vec3_dot(direction,henka_camera_get_forward(&restored))>0.99999f);
        const int widths[]={512,1280};
        for (size_t i=0;i<2;++i)
        {
            henka_vec2 screen;
            float depth;
            henka_camera_set_aspect_ratio(&restored,(float)widths[i]/720.0f);
            assert(henka_camera_world_to_screen(&restored,widths[i],720,world.position,&screen,&depth)==HENKA_SUCCESS);
            const float x=screen.x/(float)widths[i],y=screen.y/720.0f;
            fprintf(stderr,"Aisle subject %dx720: %.3f %.3f\n",widths[i],x,y);
            assert(x>1.0f/3 && x<2.0f/3 && y>1.0f/3 && y<2.0f/3);
        }
    }
    henka_scene_destroy(runtime);
    assert(count_native_files(root)==part_count);
    for (size_t i=0;i<part_count;++i)
    {
        assert(henka_authoring_mesh_matches_file(meshes[i],paths[i],&same)==HENKA_SUCCESS && same);
        if (!retain) assert(remove(paths[i])==0);
        henka_free(paths[i]);
        henka_authoring_mesh_destroy(meshes[i]);
    }
    char path[256];
    if (!retain) assert(snprintf(path,sizeof(path),"%s/court.hscene",root)>0 && remove(path)==0);
    if (!retain) assert(snprintf(path,sizeof(path),"%s/henka.project",root)>0 && remove(path)==0);
    henka_scene_document_destroy(changed);
    henka_scene_document_destroy(reopened);
    henka_scene_document_destroy(published);
    henka_scene_document_destroy(doc);
    henka_settings_destroy(manifest);
    assert(henka_memory_get_allocation_count()==baseline);
    printf("%s native scene round trip PASS (%zu objects)\n",shop?"Bay Supply":"Kiln Court",part_count);
}

/* A real public source fixture with more authored owners than the former
 * unrelated 64-part cap. Use the existing hardware-store assets and the
 * actual document API; alias a shared immutable mesh source intentionally.
 * Every placement still owns an independent editable runtime object. */
static void verify_capacity_shop(const char* root,bool retain)
{
    const size_t baseline=henka_memory_get_allocation_count();
    verify_market(root,true,EXTERIOR);
    henka_scene_document *doc=NULL,*disk=NULL;
    assert(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    assert(henka_scene_document_create(&disk)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(doc,root,"court.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_get_object_count(doc)==91U);
    henka_scene_document_object source={0};
    char* paths[91]={0};
    bool found=false;
    for(size_t i=0;i<91U;++i)
    {
        henka_scene_document_object object;
        assert(henka_scene_document_get_object_at(doc,i,&object)==HENKA_SUCCESS);
        assert(object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH);
        assert(henka_path_resolve_confined(root,object.source.path,&paths[i])==HENKA_SUCCESS);
        if(!strcmp(object.name,"Primer lid")) {source=object;found=true;}
    }
    assert(found);
    for(size_t i=0;i<24U;++i)
    {
        henka_scene_document_object added=source;
        henka_scene_document_id id=HENKA_INVALID_SCENE_DOCUMENT_ID;
        added.id=HENKA_INVALID_SCENE_DOCUMENT_ID;
        added.parent_id=HENKA_INVALID_SCENE_DOCUMENT_ID;
        assert(snprintf(added.name,sizeof(added.name),"Capacity item %02zu",i)>0);
        added.transform.position=(henka_vec3){-4.5f+(float)(i%6U)*.45f,.01f,-7.5f+(float)(i/6U)*.45f};
        assert(henka_scene_document_add_object(doc,&added,&id)==HENKA_SUCCESS&&id!=HENKA_INVALID_SCENE_DOCUMENT_ID);
    }
    assert(henka_scene_document_save_file(doc,root,"court.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(disk,root,"court.hscene")==HENKA_SUCCESS);
    bool same=false;
    assert(henka_scene_document_content_equal(doc,disk,&same)==HENKA_SUCCESS&&same);
    assert(henka_scene_document_get_object_count(disk)==115U);
    assert(count_native_files(root)==91U);
    for(size_t i=0;i<24U;++i)
    {
        henka_scene_document_object object;
        assert(henka_scene_document_get_object_at(disk,91U+i,&object)==HENKA_SUCCESS);
        assert(object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH);
        assert(!strcmp(source.source.path,object.source.path));
    }
    for(size_t i=0;i<91U;++i)
    {if(!retain) assert(remove(paths[i])==0);henka_free(paths[i]);}
    if(!retain)
    {
        char path[256];
        assert(snprintf(path,sizeof(path),"%s/court.hscene",root)>0&&remove(path)==0);
        assert(snprintf(path,sizeof(path),"%s/henka.project",root)>0&&remove(path)==0);
    }
    henka_scene_document_destroy(disk);henka_scene_document_destroy(doc);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("Bay Supply capacity scene round trip PASS (115 distinct owners, 91 immutable mesh sources)");
}

int main(int argc,char** argv)
{
    /* Test-only explicit export into a new caller-owned directory. Never
     * replace an existing project when generating the public fixture. */
    if (argc==3)
    {
        market_view view;
        if (!strcmp(argv[1],"--retain-market")) view=COURTYARD;
        else if (!strcmp(argv[1],"--retain-shop")) view=EXTERIOR;
        else if (!strcmp(argv[1],"--retain-aisle")) view=AISLE;
        else if (!strcmp(argv[1],"--retain-checkout")) view=CHECKOUT;
        else if (!strcmp(argv[1],"--retain-forecourt")) view=FORECOURT;
        else if (!strcmp(argv[1],"--retain-capacity-shop"))
        {
            if(CREATE_DIRECTORY(argv[2])!=0) return 1;
            verify_capacity_shop(argv[2],true);
            return 0;
        }
        else return 1;
        if (CREATE_DIRECTORY(argv[2])!=0) return 1;
        verify_market(argv[2],true,view);
        return 0;
    }
    if (argc!=1) return 1;
    const size_t baseline=henka_memory_get_allocation_count();
    char root[96];
    unsigned int attempt=0;
    for (;attempt<128U;++attempt)
    {
        assert(snprintf(root,sizeof(root),"native-scene-geometry-%lu-%u",(unsigned long)PROCESS_ID(),attempt)>0);
        if (CREATE_DIRECTORY(root)==0) break;
    }
    assert(attempt<128U);
    verify_market(root,false,COURTYARD);
    verify_capacity_shop(root,false);
    henka_scene_document *input=NULL,*saved=NULL,*disk=NULL,*next=NULL;
    henka_settings* manifest=NULL;
    henka_authoring_mesh *box=NULL,*plane=NULL;
    const henka_authoring_mesh_desc desc={16,32,16,4};
    assert(henka_scene_document_create(&input)==HENKA_SUCCESS);
    assert(henka_scene_document_create(&disk)==HENKA_SUCCESS);
    assert(henka_settings_create(&manifest)==HENKA_SUCCESS);
    assert(henka_settings_set_int(manifest,"schema_version",1)==HENKA_SUCCESS);
    assert(henka_settings_set_string(manifest,"startup_scene","scene.hscene")==HENKA_SUCCESS);
    assert(henka_authoring_mesh_create_box(&desc,2,3,4,&box)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_create_plane(&desc,5,6,&plane)==HENKA_SUCCESS);
    henka_scene_document_object object=henka_scene_document_object_default();
    henka_scene_document_id first=0,second=0;
    memcpy(object.name,"Wall",5);
    assert(henka_scene_document_add_object(input,&object,&first)==HENKA_SUCCESS);
    memcpy(object.name,"Floor",6);
    object.transform.position.x=4;
    assert(henka_scene_document_add_object(input,&object,&second)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry source[]={{first,box,NULL,NULL},{second,plane,NULL,NULL}};
    /* Existing asset ownership must not silently become a native source. */
    henka_scene_document_object prior;
    assert(henka_scene_document_get_object(input,first,&prior)==HENKA_SUCCESS);
    object=prior;
    object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
    object.source.asset_kind=HENKA_SCENE_DOCUMENT_ASSET_MESH;
    memcpy(object.source.path,"existing.obj",13);
    assert(henka_scene_document_set_object(input,&object)==HENKA_SUCCESS);
    assert(sandbox3d_project_save_native_geometry_transaction(input,manifest,root,
        "scene.hscene","henka.project",false,source,2,&saved)!=HENKA_SUCCESS);
    assert(!saved && count_native_files(root)==0);
    assert(henka_scene_document_set_object(input,&prior)==HENKA_SUCCESS);
    assert(sandbox3d_project_save_native_geometry_transaction(input,manifest,root,
        "scene.hscene","henka.project",false,source,2,&saved)==HENKA_SUCCESS);
    assert(count_native_files(root)==2);
    assert(henka_scene_document_get_object(input,first,&object)==HENKA_SUCCESS);
    assert(object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_NONE);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    bool equal=false;
    assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    char old_wall[1024],old_floor[1024],new_wall[1024];
    verify_source(root,disk,first,8,6,old_wall,sizeof(old_wall));
    verify_source(root,disk,second,4,1,old_floor,sizeof(old_floor));
    assert(strcmp(old_wall,old_floor)!=0);
    bool mesh_matches=false;
    assert(henka_authoring_mesh_matches_file(box,old_wall,&mesh_matches)==HENKA_SUCCESS && mesh_matches);
    assert(henka_authoring_mesh_matches_file(plane,old_wall,&mesh_matches)==HENKA_SUCCESS && !mesh_matches);
    henka_authoring_mesh* same_mesh=NULL;
    assert(henka_authoring_mesh_load_file_new(old_wall,&same_mesh)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_matches_file(same_mesh,old_wall,&mesh_matches)==HENKA_SUCCESS && mesh_matches);
    henka_authoring_mesh_destroy(same_mesh);
    char compare_path[256];
    assert(snprintf(compare_path,sizeof(compare_path),"%s/compare.hams",root)>0);
    assert(henka_authoring_mesh_save_file_new(box,compare_path)==HENKA_SUCCESS);
    FILE* trailing=NULL;
#ifdef _WIN32
    assert(fopen_s(&trailing,compare_path,"ab")==0 && trailing);
#else
    trailing=fopen(compare_path,"ab");assert(trailing);
#endif
    assert(fputc(7,trailing)!=EOF && fclose(trailing)==0);
    assert(henka_authoring_mesh_matches_file(box,compare_path,&mesh_matches)==HENKA_SUCCESS && !mesh_matches);
    assert(remove(compare_path)==0);

    assert(henka_scene_document_save_file(saved,root,"legacy.hscene")==HENKA_SUCCESS);
    rewrite_scene_version_27(root,"legacy.hscene");
    assert(henka_scene_document_load_file(disk,root,"legacy.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_get_object(disk,first,&object)==HENKA_SUCCESS && !object.source.native_metadata_path[0]);
    assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    char legacy_path[256];assert(snprintf(legacy_path,sizeof(legacy_path),"%s/legacy.hscene",root)>0);
    assert(remove(legacy_path)==0);

    assert(henka_scene_document_get_object(disk,second,&object)==HENKA_SUCCESS);
    assert(object.transform.position.x==4);
    /* A manifest alias must not overwrite the authoritative scene. */
    char scene_file[256], alias_file[256];
    assert(snprintf(scene_file,sizeof(scene_file),"%s/scene.hscene",root)>0);
    assert(snprintf(alias_file,sizeof(alias_file),"%s/alias.project",root)>0);
#ifdef _WIN32
    assert(CreateHardLinkA(alias_file,scene_file,NULL));
#else
    assert(link(scene_file,alias_file)==0);
#endif
    assert(sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
        "scene.hscene","alias.project",true,source,2,&next)!=HENKA_SUCCESS);
    assert(!next && count_native_files(root)==2 && remove(alias_file)==0);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    /* A rejected overwrite must retire only its newly staged files. */
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
#endif
    assert(sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
        "scene.hscene","henka.project",false,source,2,&next)!=HENKA_SUCCESS);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    const size_t boundaries=fault_calls;
    for (size_t i=0; i<boundaries; ++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0; fault_index=i;
        const henka_result result=sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
            "scene.hscene","henka.project",false,source,2,&next);
        fault_index=SIZE_MAX;
        assert(result!=HENKA_SUCCESS && !next);
        assert(henka_memory_get_allocation_count()==before);
        assert(count_native_files(root)==2);
        assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
        assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    }
    printf("Fault injection boundaries: %zu\n",boundaries);
#endif
    assert(!next && count_native_files(root)==2);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    const sandbox3d_project_native_geometry duplicate[]={{first,box,NULL,NULL},{first,plane,NULL,NULL}};
    assert(sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
        "scene.hscene","henka.project",true,duplicate,2,&next)!=HENKA_SUCCESS);
    assert(!next && count_native_files(root)==2);
    /* A pre-existing manifest stage is not owned by this attempt. Refuse
     * to overwrite it, keep the old scene, and retire new geometry. */
    char blocked_stage[256];
    assert(snprintf(blocked_stage,sizeof(blocked_stage),"%s/.henka-save",root)>0);
    FILE* sentinel=NULL;
#ifdef _WIN32
    assert(fopen_s(&sentinel,blocked_stage,"wb")==0 && sentinel);
#else
    sentinel=fopen(blocked_stage,"wb"); assert(sentinel);
#endif
    assert(fputs("preserve me",sentinel)>=0 && fclose(sentinel)==0);
    assert(sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
        "scene.hscene","henka.project",true,source,2,&next)!=HENKA_SUCCESS);
    assert(!next && count_native_files(root)==2);
#ifdef _WIN32
    assert(fopen_s(&sentinel,blocked_stage,"rb")==0 && sentinel);
#else
    sentinel=fopen(blocked_stage,"rb"); assert(sentinel);
#endif
    char sentinel_bytes[16]={0};
    assert(fread(sentinel_bytes,1,11,sentinel)==11 && fclose(sentinel)==0);
    assert(strcmp(sentinel_bytes,"preserve me")==0 && remove(blocked_stage)==0);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    /* Change one object; preserve the other source and both previous files. */
    const sandbox3d_project_native_geometry changed={first,plane,NULL,NULL};
    assert(sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
        "scene.hscene","henka.project",true,&changed,1,&next)==HENKA_SUCCESS);
    assert(count_native_files(root)==3);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    verify_source(root,disk,first,4,1,new_wall,sizeof(new_wall));
    assert(strcmp(new_wall,old_wall)!=0);
    char retained[1024];
    verify_source(root,saved,first,8,6,retained,sizeof(retained));
    assert(strcmp(retained,old_wall)==0);
    verify_source(root,disk,second,4,1,retained,sizeof(retained));
    assert(strcmp(retained,old_floor)==0);
    /* Save As under a missing, confined parent retains old project-relative
     * sources and stages changed geometry beside the new scene. */
    henka_scene_document* nested=NULL;
    assert(sandbox3d_project_save_native_geometry_transaction(next,manifest,root,
        "nested/scene.hscene","henka.project",false,&changed,1,&nested)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(disk,root,"nested/scene.hscene")==HENKA_SUCCESS);
    char nested_mesh[1024]; verify_source(root,disk,first,4,1,nested_mesh,sizeof(nested_mesh));
    verify_source(root,disk,second,4,1,retained,sizeof(retained));
    assert(strcmp(retained,old_floor)==0 && remove(nested_mesh)==0);
    char nested_path[256];
    assert(snprintf(nested_path,sizeof(nested_path),"%s/nested/scene.hscene",root)>0);
    assert(remove(nested_path)==0);
    assert(snprintf(nested_path,sizeof(nested_path),"%s/nested",root)>0);
    assert(REMOVE_DIRECTORY(nested_path)==0);
    henka_scene_document_destroy(nested);nested=NULL;
    /* Optional metadata is a distinct immutable generation bound to the same
     * HAMS source by HSCN v28. A geometry-only replacement must not drop it. */
    henka_settings* metadata=NULL;
    henka_settings* loaded_metadata=NULL;
    henka_scene_document* rich=NULL;
    henka_authoring_modifier_recipe recipe={0};
    sandbox3d_paint working={0};
    working.image.pixel[0][0]=7U;
    assert(sandbox3d_scene_metadata_encode(&recipe,&working,NULL,&metadata)==HENKA_SUCCESS);
    assert(henka_settings_create(&loaded_metadata)==HENKA_SUCCESS);
    /* The applied image is independent of the current working pixels. */
    sandbox3d_tile applied={0};
    applied.pixel[0][0]=9U;
    henka_settings* rendered_metadata=NULL;
    sandbox3d_native_scene_metadata decoded={0};
    /* A damaged mode flag must never silently flatten a hidden layer. */
    working.base_hidden=true;
    assert(sandbox3d_scene_metadata_encode(&recipe,&working,NULL,&rendered_metadata)==HENKA_SUCCESS);
    assert(henka_settings_set_string(rendered_metadata,"native_scene.layered","invalid")==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_settings_set_bool(rendered_metadata,"native_scene.layered",false)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_settings_remove(rendered_metadata,"native_scene.layered")==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    henka_settings_destroy(rendered_metadata);
    rendered_metadata=NULL;
    working.base_hidden=false;
    assert(sandbox3d_scene_metadata_encode(&recipe,&working,&applied,&rendered_metadata)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_SUCCESS);
    assert(decoded.paint.image.pixel[0][0]==7U && decoded.applied_tile.pixel[0][0]==9U && decoded.applied);
    henka_scene_document_renderer renderer=henka_scene_document_object_default().renderer;
    assert(sandbox3d_scene_metadata_validate_renderer(&decoded,&renderer)!=HENKA_SUCCESS);
    renderer.material_override=true;
    renderer.texture_override_mask=HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR;
    memcpy(renderer.material_path,"fixture.material",sizeof("fixture.material"));
    sandbox3d_paint_identity(&applied,renderer.base_color_texture_path,sizeof(renderer.base_color_texture_path));
    assert(sandbox3d_scene_metadata_validate_renderer(&decoded,&renderer)==HENKA_SUCCESS);
    renderer.base_color_texture_path[strlen(renderer.base_color_texture_path)-1U]='z';
    assert(sandbox3d_scene_metadata_validate_renderer(&decoded,&renderer)!=HENKA_SUCCESS);
    sandbox3d_scene_metadata_destroy(&decoded);
    henka_settings_destroy(rendered_metadata);
    /* HMeta v3 preserves the native material codec's entries as a separate
     * definition map; this headless test is structural, not GPU acceptance. */
    henka_settings* definition=NULL;
    assert(henka_settings_create(&definition)==HENKA_SUCCESS);
    assert(henka_settings_set_int(definition,"material.file_version",2)==HENKA_SUCCESS);
    assert(henka_settings_set_string(definition,"part.0.material.roughness","0.25")==HENKA_SUCCESS);
    const char *definition_key=NULL,*definition_value=NULL;
    assert(henka_settings_get_entry_at(definition,1U,&definition_key,&definition_value)==HENKA_SUCCESS);
    assert(!strcmp(definition_key,"part.0.material.roughness") && !strcmp(definition_value,"0.25"));
    assert(henka_settings_get_entry_at(definition,2U,&definition_key,&definition_value)!=HENKA_SUCCESS);
    rendered_metadata=NULL;
    const char definition_identity[]="runtime/native-authoring/fixture/material";
    assert(sandbox3d_scene_metadata_encode_full(&recipe,&working,&applied,definition,definition_identity,&rendered_metadata)==HENKA_SUCCESS);
    assert(henka_settings_set_string(rendered_metadata,"native_scene.applied","invalid")==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_settings_set_bool(rendered_metadata,"native_scene.applied",false)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_settings_set_bool(rendered_metadata,"native_scene.applied",true)==HENKA_SUCCESS);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
#endif
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_SUCCESS);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    const size_t definition_boundaries=fault_calls;
#endif
    assert(henka_settings_equal(definition,decoded.definition) && decoded.applied && decoded.applied_tile.pixel[0][0]==9U);
    memcpy(renderer.material_path,definition_identity,sizeof(definition_identity));
    sandbox3d_paint_identity(&applied,renderer.base_color_texture_path,sizeof(renderer.base_color_texture_path));
    assert(sandbox3d_scene_metadata_validate_renderer(&decoded,&renderer)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_validate_material_file(root,&decoded,&renderer)==HENKA_SUCCESS);
    renderer.material_path[sizeof(definition_identity)-3U]='x';
    assert(sandbox3d_scene_metadata_validate_renderer(&decoded,&renderer)!=HENKA_SUCCESS);
    sandbox3d_scene_metadata_destroy(&decoded);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    for (size_t i=0;i<definition_boundaries;++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0;fault_index=i;
        const henka_result result=sandbox3d_scene_metadata_decode(rendered_metadata,&decoded);
        fault_index=SIZE_MAX;
        assert(result!=HENKA_SUCCESS && !decoded.definition && !decoded.paint.layers);
        assert(henka_memory_get_allocation_count()==before);
    }
    printf("Runtime definition metadata decode allocation boundaries: %zu\n",definition_boundaries);
#endif
    henka_settings_destroy(rendered_metadata);
    rendered_metadata=NULL;
    assert(henka_settings_set_int(definition,"material.file_version",3)==HENKA_SUCCESS);
    assert(henka_settings_set_string(definition,"part.0.material.terrain_layer.3.texture_scale_meters","0.375")==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_encode_full(&recipe,&working,NULL,definition,definition_identity,&rendered_metadata)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_SUCCESS);
    assert(henka_settings_equal(definition,decoded.definition) && !decoded.applied);
    sandbox3d_scene_metadata_destroy(&decoded);
    henka_settings_destroy(rendered_metadata);
    rendered_metadata=NULL;
    assert(henka_settings_remove(definition,"part.0.material.terrain_layer.3.texture_scale_meters")==HENKA_SUCCESS);
    assert(henka_settings_set_int(definition,"material.file_version",2)==HENKA_SUCCESS);
    henka_skeleton rig={0};
    henka_skeleton_bone joint={0};
    joint.parent=HENKA_SKELETON_NO_PARENT;
    joint.rest=henka_transform_identity();
    joint.length=1.0f;
    memcpy(joint.name,"root",sizeof("root"));
    uint32_t joint_id;
    assert(henka_skeleton_append(&rig,&joint,&joint_id)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_encode_rig(&recipe,&working,&applied,definition,
        definition_identity,&rig,&rendered_metadata)==HENKA_SUCCESS);
    henka_skeleton_destroy(&rig);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
#endif
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_SUCCESS);
    assert(decoded.rig.count==1 && !strcmp(decoded.rig.bones[0].name,"root"));
    assert(henka_settings_equal(definition,decoded.definition) && decoded.applied && decoded.applied_tile.pixel[0][0]==9U);
    sandbox3d_scene_metadata_destroy(&decoded);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    const size_t rig_boundaries=fault_calls;
    for (size_t i=0;i<rig_boundaries;++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0;fault_index=i;
        const henka_result result=sandbox3d_scene_metadata_decode(rendered_metadata,&decoded);
        fault_index=SIZE_MAX;
        assert(result!=HENKA_SUCCESS && !decoded.rig.bones && !decoded.definition && !decoded.paint.layers);
        assert(henka_memory_get_allocation_count()==before);
    }
    printf("Rig metadata decode allocation boundaries: %zu\n",rig_boundaries);
#endif
    henka_settings_destroy(rendered_metadata);
    henka_settings_destroy(definition);
    const sandbox3d_project_native_geometry rich_source={first,box,metadata,NULL};
    assert(sandbox3d_project_save_native_geometry_transaction(next,manifest,root,
        "scene.hscene","henka.project",true,&rich_source,1,&rich)==HENKA_SUCCESS);
    assert(count_native_files(root)==5);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
#endif
    assert(sandbox3d_project_save_native_geometry_transaction(rich,manifest,root,
        "scene.hscene","henka.project",false,&rich_source,1,&nested)!=HENKA_SUCCESS && !nested);
    assert(count_native_files(root)==5);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    const size_t rich_boundaries=fault_calls;
    for (size_t i=0;i<rich_boundaries;++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0;fault_index=i;
        const henka_result result=sandbox3d_project_save_native_geometry_transaction(rich,manifest,root,
            "scene.hscene","henka.project",false,&rich_source,1,&nested);
        fault_index=SIZE_MAX;
        assert(result!=HENKA_SUCCESS && !nested && count_native_files(root)==5);
        assert(henka_memory_get_allocation_count()==before);
        assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
        assert(henka_scene_document_content_equal(rich,disk,&equal)==HENKA_SUCCESS && equal);
    }
    printf("Rich metadata fault injection boundaries: %zu\n",rich_boundaries);
#endif
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_get_object(disk,first,&object)==HENKA_SUCCESS);
    char* metadata_path=NULL;
    assert(object.source.native_metadata_path[0] && strcmp(object.source.native_metadata_path,object.source.path)!=0);
    assert(henka_path_resolve_confined(root,object.source.native_metadata_path,&metadata_path)==HENKA_SUCCESS);
    assert(henka_settings_load_file(loaded_metadata,metadata_path)==HENKA_SUCCESS);
    assert(henka_settings_equal(loaded_metadata,metadata));
    assert(henka_settings_set_string(metadata,"example.state","do not clobber")==HENKA_SUCCESS);
    assert(henka_settings_save_file_new(metadata,metadata_path)!=HENKA_SUCCESS);
    assert(henka_settings_load_file(loaded_metadata,metadata_path)==HENKA_SUCCESS);
    assert(!henka_settings_has_key(loaded_metadata,"example.state"));
    assert(sandbox3d_project_save_native_geometry_transaction(rich,manifest,root,
        "scene.hscene","henka.project",true,&changed,1,&nested)!=HENKA_SUCCESS && !nested);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(rich,disk,&equal)==HENKA_SUCCESS && equal);
    assert(henka_scene_document_save_file(rich,root,"legacy.hscene")==HENKA_SUCCESS);
    rewrite_scene_version_27(root,"legacy.hscene");
    assert(henka_scene_document_load_file(disk,root,"legacy.hscene")!=HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(rich,disk,&equal)==HENKA_SUCCESS && equal);
    assert(remove(legacy_path)==0);
    char rich_mesh[1024];verify_source(root,disk,first,8,6,rich_mesh,sizeof(rich_mesh));
    /* Publish the bound rest source through the real generation transaction,
     * then reopen using only the on-disk HSCN and its referenced files. */
    assert(henka_skeleton_append(&rig,&joint,&joint_id)==HENKA_SUCCESS);
    henka_skin_binding* binding=NULL;
    assert(henka_skin_binding_create(box,&rig,1U,&binding)==HENKA_SUCCESS);
    henka_settings* bound_settings=NULL;
    assert(sandbox3d_scene_metadata_encode_rig(&recipe,&working,NULL,NULL,NULL,&rig,&bound_settings)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_binding(bound_settings,binding)==HENKA_SUCCESS);
    henka_skeletal_clip* slots[2]={NULL,NULL};
    assert(henka_skeletal_clip_create(&rig,20U,&slots[1])==HENKA_SUCCESS);
    henka_skeletal_key sample={0};
    sample.local=henka_transform_identity();
    sample.local.position.y=2.0f;
    sample.tick=10U;
    assert(henka_skeletal_clip_set_key(slots[1],&sample)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_clips(bound_settings,slots,2U,1U)==HENKA_SUCCESS);
    /* v7 opt-in is deliberately independent from selected editor slot.
     * Build a separate candidate so legacy v6 coverage below is untouched. */
    henka_settings* startup=NULL;
    assert(sandbox3d_scene_metadata_encode_rig(&recipe,&working,NULL,NULL,NULL,&rig,&startup)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_binding(startup,binding)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_clips(startup,slots,2U,0U)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_startup_clip(startup,slots,2U,0U,HENKA_SKELETAL_LOOP)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_settings_get_int(startup,"native_scene.version",0)==6);
    assert(sandbox3d_scene_metadata_attach_startup_clip(startup,slots,2U,1U,HENKA_SKELETAL_LOOP)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode_mesh(startup,box,&decoded)==HENKA_SUCCESS);
    assert(decoded.startup_clip_enabled && decoded.startup_clip_slot==1U &&
        decoded.startup_clip_mode==HENKA_SKELETAL_LOOP && decoded.active_slot==0U);
    sandbox3d_scene_metadata_destroy(&decoded);
    assert(henka_settings_set_string(startup,"gameplay.startup_slot","0")==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode_mesh(startup,box,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(!decoded.binding && !decoded.clips);
    assert(henka_settings_set_string(startup,"gameplay.startup_slot","1")==HENKA_SUCCESS);
    assert(henka_settings_set_int(startup,"gameplay.startup_mode",3)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode_mesh(startup,box,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_settings_set_int(startup,"gameplay.startup_mode",HENKA_SKELETAL_LOOP)==HENKA_SUCCESS);
    assert(henka_settings_set_int(startup,"native_scene.version",6)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode_mesh(startup,box,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_settings_set_int(startup,"native_scene.version",7)==HENKA_SUCCESS);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
    assert(sandbox3d_scene_metadata_decode_mesh(startup,box,&decoded)==HENKA_SUCCESS);
    const size_t startup_boundaries=fault_calls;
    sandbox3d_scene_metadata_destroy(&decoded);
    size_t startup_fallback=0;
    for(size_t i=0U;i<startup_boundaries;++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0;fault_index=i;
        const henka_result result=sandbox3d_scene_metadata_decode_mesh(startup,box,&decoded);
        fault_index=SIZE_MAX;
        if(result==HENKA_SUCCESS)
        {
            assert(decoded.startup_clip_enabled && decoded.startup_clip_slot==1U &&
                decoded.startup_clip_mode==HENKA_SKELETAL_LOOP && decoded.active_slot==0U);
            sandbox3d_scene_metadata_destroy(&decoded);++startup_fallback;
        }
        else assert(!decoded.binding && !decoded.clips && !decoded.rig.bones);
        assert(henka_memory_get_allocation_count()==before);
    }
    printf("Gameplay startup metadata boundaries: %zu, exact optional fallback results: %zu\n",
        startup_boundaries,startup_fallback);
#endif
    henka_settings_destroy(startup);
    henka_skeletal_clip_destroy(slots[1]);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
    assert(sandbox3d_scene_metadata_decode_mesh(bound_settings,box,&decoded)==HENKA_SUCCESS);
    const size_t animated_boundaries=fault_calls;
    sandbox3d_scene_metadata_destroy(&decoded);
    size_t fallback_count=0;
    for (size_t i=0;i<animated_boundaries;++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0;fault_index=i;
        const henka_result result=sandbox3d_scene_metadata_decode_mesh(bound_settings,box,&decoded);
        fault_index=SIZE_MAX;
        if (result==HENKA_SUCCESS)
        {
            /* Optional spatial index allocation can fall back to exact scanning. */
            assert(decoded.binding && decoded.rig.count==1U && decoded.slots==2U && decoded.clips[1]);
            assert(henka_skeletal_clip_get_key_count(decoded.clips[1])==1U);
            henka_settings* verification=NULL;
            assert(sandbox3d_scene_metadata_encode_rig(&decoded.recipe,&decoded.paint,NULL,NULL,NULL,
                &decoded.rig,&verification)==HENKA_SUCCESS);
            assert(sandbox3d_scene_metadata_attach_binding(verification,decoded.binding)==HENKA_SUCCESS);
            assert(sandbox3d_scene_metadata_attach_clips(verification,decoded.clips,decoded.slots,decoded.active_slot)==HENKA_SUCCESS);
            assert(henka_settings_equal(bound_settings,verification));
            henka_settings_destroy(verification);
            ++fallback_count;
            sandbox3d_scene_metadata_destroy(&decoded);
        }
        else assert(!decoded.binding && !decoded.rig.bones && !decoded.clips && !decoded.paint.layers);
        assert(henka_memory_get_allocation_count()==before);
    }
    printf("Animated metadata boundaries: %zu, complete fallback results: %zu\n",animated_boundaries,fallback_count);
#endif
    henka_skin_binding_destroy(binding);
    henka_skeleton_destroy(&rig);
    const sandbox3d_project_native_geometry bound_source={first,box,bound_settings,NULL};
    assert(sandbox3d_project_save_native_geometry_transaction(rich,manifest,root,
        "scene.hscene","henka.project",true,&bound_source,1,&nested)==HENKA_SUCCESS);
    henka_settings_destroy(bound_settings);bound_settings=NULL;
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_get_object(disk,first,&object)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_load(root,&object,&bound_settings,&decoded)==HENKA_SUCCESS);
    assert(decoded.binding && decoded.rig.count==1 && decoded.paint.image.pixel[0][0]==7U);
    assert(decoded.slots==2U && !decoded.clips[0] && decoded.active_slot==1U);
    assert(henka_skeletal_clip_get_key(decoded.clips[1],0U,&sample)==HENKA_SUCCESS);
    assert(sample.tick==10U && sample.local.position.y==2.0f);
    assert(henka_authoring_mesh_get_counts(henka_skin_binding_get_rest_mesh(decoded.binding)).vertices==8U);
    sandbox3d_scene_metadata_destroy(&decoded);
    henka_settings_destroy(bound_settings);
    char* bound_path=NULL;
    assert(henka_path_resolve_confined(root,object.source.native_metadata_path,&bound_path)==HENKA_SUCCESS);
    char bound_mesh[1024];verify_source(root,disk,first,8,6,bound_mesh,sizeof(bound_mesh));
    assert(remove(bound_mesh)==0 && remove(bound_path)==0);
    henka_free(bound_path);
    henka_scene_document_destroy(nested);nested=NULL;
    assert(remove(rich_mesh)==0 && remove(metadata_path)==0);
    henka_free(metadata_path);
    henka_settings_destroy(loaded_metadata);henka_settings_destroy(metadata);
    henka_scene_document_destroy(rich);
    assert(remove(old_wall)==0 && remove(old_floor)==0 && remove(new_wall)==0);
    char path[256];
    assert(snprintf(path,sizeof(path),"%s/scene.hscene",root)>0); assert(remove(path)==0);
    assert(snprintf(path,sizeof(path),"%s/henka.project",root)>0); assert(remove(path)==0);
    assert(REMOVE_DIRECTORY(root)==0);
    henka_scene_document_destroy(next); henka_scene_document_destroy(disk);
    henka_scene_document_destroy(saved); henka_scene_document_destroy(input);
    henka_authoring_mesh_destroy(box); henka_authoring_mesh_destroy(plane);
    henka_settings_destroy(manifest);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("Native scene geometry transaction PASS");
    return 0;
}
