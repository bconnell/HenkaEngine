#include <henka/scene_document.h>
#include <stdio.h>
#include <string.h>

int main(int argc,char** argv)
{
    if (argc!=2 || !argv[1][0]) return 2;
    const char* path=argv[1];
    henka_scene_document* doc=NULL;
    henka_scene_document_object o=henka_scene_document_object_default();
    henka_scene_document_id first,second;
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
    henka_scene_document_destroy(doc);
    if (r!=HENKA_SUCCESS) (void)remove(path);
    return r==HENKA_SUCCESS?0:1;
}
