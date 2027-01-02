#ifndef SANDBOX3D_ASSEMBLY_PROJECTION_H
#define SANDBOX3D_ASSEMBLY_PROJECTION_H
#include "assembly_root_recipe.h"

typedef struct sandbox3d_assembly_projection_entry
{
    sandbox3d_assembly_root_recipe recipe;
    henka_authoring_mesh* verified_mesh;
} sandbox3d_assembly_projection_entry;
typedef struct sandbox3d_assembly_projection
{
    sandbox3d_assembly_projection_entry* entries;
    size_t count;
} sandbox3d_assembly_projection;

/* Derived only: canonical document and original source children are
 * untouched. Retain exact verified root topology so native rendering and
 * triangle collider setup use the same geometry. */
henka_result sandbox3d_assembly_projection_prepare(const henka_scene_document* document,
    const char* project_root,sandbox3d_assembly_projection* output);
void sandbox3d_assembly_projection_destroy(sandbox3d_assembly_projection* projection);
henka_result sandbox3d_assembly_projection_reverify(const sandbox3d_assembly_projection* projection,
    const henka_scene_document* document,const char* project_root);
static inline const sandbox3d_assembly_projection_entry* sandbox3d_assembly_projection_root(
    const sandbox3d_assembly_projection* p,henka_scene_document_id id)
{
    if (p) for (size_t i=0;i<p->count;++i) if (p->entries[i].recipe.root==id) return &p->entries[i];
    return NULL;
}
static inline bool sandbox3d_assembly_projection_child(const sandbox3d_assembly_projection* p,henka_scene_document_id id)
{
    if (p) for (size_t i=0;i<p->count;++i)
        if (p->entries[i].recipe.first==id || p->entries[i].recipe.second==id) return true;
    return false;
}
static inline bool sandbox3d_assembly_projection_member(const sandbox3d_assembly_projection* p,henka_scene_document_id id)
{return sandbox3d_assembly_projection_root(p,id)!=NULL || sandbox3d_assembly_projection_child(p,id);}
#endif
