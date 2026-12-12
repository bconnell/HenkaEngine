#include <henka/scene_document.h>
#include <henka/physics2d_world.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

int main(int argc,char** argv)
{
    if ((argc!=2 && argc!=3) || !argv[1][0]) return 2;
    const char* path=argv[1];
    henka_scene_document* doc=NULL;
    henka_scene_document_object o=henka_scene_document_object_default();
    henka_scene_document_id first=0U,second=0U;
    FILE* f=NULL;
#if defined(_WIN32)
    if (fopen_s(&f,path,"wbx")!=0 || !f) return 1;
#else
    f=fopen(path,"wbx");
    if (!f) return 1;
#endif
    if (fclose(f)!=0) { (void)remove(path);return 1;}
    o.sprite2d.enabled=true;
    o.sprite2d.descriptor=henka_texture_descriptor_default_color();
    o.sprite2d.region=(henka_sprite2d_region){64,32,0,0,16,16,16,{0.5f,0.5f},false,false,o.sprite2d.descriptor.vertical_flip};
    o.sprite2d.tint=(henka_vec4){1,1,1,1};
    (void)snprintf(o.sprite2d.atlas_path,sizeof(o.sprite2d.atlas_path),"%s","assets/test.png");
    (void)snprintf(o.name,sizeof(o.name),"%s","Player fixture");
    henka_result r=henka_scene_document_create(&doc);
    if (r==HENKA_SUCCESS) r=henka_scene_document_add_object(doc,&o,&first);
    if (r==HENKA_SUCCESS)
    {
        (void)snprintf(o.name,sizeof(o.name),"%s","Second fixture");
        r=henka_scene_document_add_object(doc,&o,&second);
    }
    if (r==HENKA_SUCCESS && (first!=1U || second!=2U)) r=HENKA_ERROR_INVALID_STATE;
    if (r==HENKA_SUCCESS) r=henka_scene_document_save_file(doc,".",path);
    if (r==HENKA_SUCCESS && argc==3)
    {
        /* Reserve the unique asset exclusively. Only remove a path that
         * this fixture created; never replace somebody else's asset. */
        FILE* world_file=NULL;
#if defined(_WIN32)
        if (fopen_s(&world_file,argv[2],"wbx")!=0) world_file=NULL;
#else
        world_file=fopen(argv[2],"wbx");
#endif
        if (!world_file) r=HENKA_ERROR_PLATFORM;
        else
        {
            if (fclose(world_file)!=0) r=HENKA_ERROR_PLATFORM;
            henka_world2d* world=calloc(1U,sizeof(*world));
            void* wire=malloc(HENKA_WORLD2D_CHECKPOINT_MAX_BYTES);
            const henka_world2d_config c={{0,-10},1.0f/60.0f,0.1f,0.01f,0.01f,2,16,30};
            if (!world || !wire) r=HENKA_ERROR_OUT_OF_MEMORY;
            if (r==HENKA_SUCCESS)
                r=henka_world2d_checkpoint_save_file(world,&c,".",argv[2],wire,HENKA_WORLD2D_CHECKPOINT_MAX_BYTES);
            free(wire);free(world);
            if (r!=HENKA_SUCCESS) (void)remove(argv[2]);
        }
    }
    henka_scene_document_destroy(doc);
    if (r!=HENKA_SUCCESS) (void)remove(path);
    return r==HENKA_SUCCESS?0:1;
}
