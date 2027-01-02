#include "assembly_projection.h"
#include "../../engine/src/core/checked.h"
#include <henka/memory.h>
#include <string.h>

void sandbox3d_assembly_projection_destroy(sandbox3d_assembly_projection* p)
{
    if (!p) return;
    for (size_t i=0;i<p->count;++i)
    {
        sandbox3d_assembly_root_recipe_destroy(&p->entries[i].recipe);
        henka_authoring_mesh_destroy(p->entries[i].verified_mesh);
    }
    henka_free(p->entries);*p=(sandbox3d_assembly_projection){0};
}
henka_result sandbox3d_assembly_projection_prepare(const henka_scene_document* doc,
    const char* root,sandbox3d_assembly_projection* out)
{
    if (!doc || !root || !out || out->entries || out->count) return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_assembly_projection candidate={0};
    henka_result r=henka_scene_document_validate(doc);
    for (size_t i=0;r==HENKA_SUCCESS && i<henka_scene_document_get_object_count(doc);++i)
    {
        henka_scene_document_object o={0};
        r=henka_scene_document_get_object_at(doc,i,&o);
        if (r!=HENKA_SUCCESS) break;
        if (o.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH || !o.source.native_metadata_path[0]) continue;
        /* A valid active root is a top-level direct 2-child group. Skip
         * other sidecars here; the existing ordinary decoder still rejects
         * v9 on non-admitted owners. */
        if (o.parent_id) continue;
        size_t children=0;
        for (size_t j=0;j<henka_scene_document_get_object_count(doc);++j)
        {
            henka_scene_document_object child={0};
            r=henka_scene_document_get_object_at(doc,j,&child);
            if (r!=HENKA_SUCCESS) break;
            if (child.parent_id==o.id) ++children;
        }
        if (r!=HENKA_SUCCESS) break;
        if (children!=2U) continue;
        char* path=NULL;henka_settings* metadata=NULL;
        r=henka_path_resolve_confined_file(root,o.source.native_metadata_path,false,&path);
        if (r==HENKA_SUCCESS) r=henka_settings_create(&metadata);
        if (r==HENKA_SUCCESS) r=henka_settings_load_file_unique(metadata,path);
        henka_free(path);
        if (r!=HENKA_SUCCESS) {henka_settings_destroy(metadata);break;}
        const char* version=henka_settings_get_string(metadata,"native_scene.version",NULL);
        if (!version || strcmp(version,"9")) {henka_settings_destroy(metadata);continue;}
        sandbox3d_assembly_projection_entry entry={0};
        r=sandbox3d_assembly_root_metadata_read(metadata,&entry.recipe);
        henka_settings_destroy(metadata);
        if (r==HENKA_SUCCESS && (entry.recipe.root!=o.id ||
            sandbox3d_assembly_projection_member(&candidate,entry.recipe.root) ||
            sandbox3d_assembly_projection_member(&candidate,entry.recipe.first) ||
            sandbox3d_assembly_projection_member(&candidate,entry.recipe.second))) r=HENKA_ERROR_INVALID_STATE;
        if (r==HENKA_SUCCESS) r=sandbox3d_assembly_root_evaluate_saved(doc,root,&entry.recipe,true,&entry.verified_mesh);
        if (r==HENKA_SUCCESS)
        {
            size_t next,bytes;
            if (!henka_checked_size_add(candidate.count,1U,&next) ||
                !henka_checked_size_multiply(next,sizeof(*candidate.entries),&bytes)) r=HENKA_ERROR_LIMIT;
            else
            {
                sandbox3d_assembly_projection_entry* entries=henka_realloc(candidate.entries,bytes);
                if (!entries) r=HENKA_ERROR_OUT_OF_MEMORY;
                else
                {
                    candidate.entries=entries;candidate.entries[candidate.count++]=entry;
                    entry=(sandbox3d_assembly_projection_entry){0};
                }
            }
        }
        sandbox3d_assembly_root_recipe_destroy(&entry.recipe);
        henka_authoring_mesh_destroy(entry.verified_mesh);
    }
    if (r==HENKA_SUCCESS) *out=candidate;
    else sandbox3d_assembly_projection_destroy(&candidate);
    return r;
}
henka_result sandbox3d_assembly_projection_reverify(const sandbox3d_assembly_projection* p,
    const henka_scene_document* doc,const char* root)
{
    if (!p || !doc || !root) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<p->count;++i)
    {
        const sandbox3d_assembly_projection_entry* e=&p->entries[i];
        henka_authoring_mesh* fresh=NULL;
        henka_result r=sandbox3d_assembly_root_evaluate_saved(doc,root,&e->recipe,true,&fresh);
        henka_authoring_mesh_destroy(fresh);
        henka_scene_document_object o={0};char* path=NULL;bool matches=false;
        if (r==HENKA_SUCCESS) r=henka_scene_document_get_object(doc,e->recipe.root,&o);
        if (r==HENKA_SUCCESS) r=henka_path_resolve_confined_file(root,o.source.path,false,&path);
        if (r==HENKA_SUCCESS) r=henka_authoring_mesh_matches_file(e->verified_mesh,path,&matches);
        henka_free(path);
        if(r!=HENKA_SUCCESS) return r;
        if(!matches) return HENKA_ERROR_INVALID_STATE;
    }
    return HENKA_SUCCESS;
}
