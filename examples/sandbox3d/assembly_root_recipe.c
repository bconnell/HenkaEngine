#include "assembly_root_recipe.h"
#include "project_path.h"
#include "native_material_compare.h"
#include "native_scene_metadata.h"
#include "../../engine/src/core/checked.h"
#include <henka/memory.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define ASSEMBLY_PREFIX "assembly."
static bool recipe_valid(const sandbox3d_assembly_root_recipe* r)
{
    if (!r || !r->root || !r->first || !r->second || r->first==r->second ||
        r->root==r->first || r->root==r->second || r->axis>2U || !isfinite(r->plane) ||
        !r->regions || !r->region_count ||
        r->region_count>SIZE_MAX/sizeof(*r->regions)) return false;
    for (size_t i=0U;i<r->region_count;++i)
        for (size_t j=0U;j<i;++j)
            if (r->regions[i].source_region==r->regions[j].source_region ||
                r->regions[i].destination_region==r->regions[j].destination_region) return false;
    return true;
}
void sandbox3d_assembly_root_recipe_destroy(sandbox3d_assembly_root_recipe* recipe)
{
    if (!recipe) return;
    henka_free(recipe->regions);
    *recipe=(sandbox3d_assembly_root_recipe){0};
}
static henka_result put_hex(henka_settings* s,const char* key,uint64_t value)
{
    char text[17];
    if (snprintf(text,sizeof(text),"%016llx",(unsigned long long)value)!=16) return HENKA_ERROR_LIMIT;
    return henka_settings_set_string(s,key,text);
}
static bool get_hex(const henka_settings* s,const char* key,uint64_t* value)
{
    const char* text=henka_settings_get_string(s,key,NULL);
    if (!text || strlen(text)!=16U) return false;
    uint64_t result=0U;
    for (size_t i=0U;i<16U;++i)
    {
        unsigned int digit;
        if (text[i]>='0' && text[i]<='9') digit=(unsigned int)(text[i]-'0');
        else if (text[i]>='a' && text[i]<='f') digit=(unsigned int)(text[i]-'a'+10);
        else return false;
        result=(result<<4U)|digit;
    }
    *value=result;
    return true;
}
static bool region_key(char key[64],size_t i)
{
    const int n=snprintf(key,64,"assembly.region.%zu",i);
    return n>0 && n<64;
}
henka_result sandbox3d_assembly_root_recipe_write(const sandbox3d_assembly_root_recipe* r,
    henka_settings* s)
{
    _Static_assert(sizeof(float)==sizeof(uint32_t) && FLT_RADIX==2 && FLT_MANT_DIG==24 && FLT_MAX_EXP==128,
        "Native plane encoding requires binary32 storage.");
    _Static_assert(sizeof(size_t)<=sizeof(uint64_t),"Native count encoding requires at most 64-bit size_t.");
    if (!s || !recipe_valid(r)) return HENKA_ERROR_INVALID_ARGUMENT;
    /* Caller prepares a fresh candidate. Reject an existing namespace
     * rather than leaving stale entries after a shorter recipe update. */
    for (size_t i=0U;i<henka_settings_get_entry_count(s);++i)
    {
        const char *key=NULL,*value=NULL;
        henka_result status=henka_settings_get_entry_at(s,i,&key,&value);
        if (status!=HENKA_SUCCESS) return status;
        if (!strncmp(key,ASSEMBLY_PREFIX,sizeof(ASSEMBLY_PREFIX)-1U)) return HENKA_ERROR_INVALID_STATE;
    }
    uint32_t plane=0U;memcpy(&plane,&r->plane,sizeof(plane));
    henka_result status=henka_settings_set_int(s,"assembly.version",1);
    if (status==HENKA_SUCCESS) status=put_hex(s,"assembly.root",r->root);
    if (status==HENKA_SUCCESS) status=put_hex(s,"assembly.first",r->first);
    if (status==HENKA_SUCCESS) status=put_hex(s,"assembly.second",r->second);
    if (status==HENKA_SUCCESS) status=put_hex(s,"assembly.axis",r->axis);
    if (status==HENKA_SUCCESS) status=put_hex(s,"assembly.plane",plane);
    if (status==HENKA_SUCCESS) status=put_hex(s,"assembly.region_count",r->region_count);
    for (size_t i=0U;i<r->region_count && status==HENKA_SUCCESS;++i)
    {
        char key[64];
        if (!region_key(key,i)) return HENKA_ERROR_LIMIT;
        status=put_hex(s,key,((uint64_t)r->regions[i].source_region<<32U)|r->regions[i].destination_region);
    }
    return status;
}
henka_result sandbox3d_assembly_root_recipe_read(const henka_settings* s,
    sandbox3d_assembly_root_recipe* out)
{
    if (!s || !out || out->regions || out->region_count) return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_assembly_root_recipe next={0};
    uint64_t axis=0,plane=0,count=0;
    const char* version=henka_settings_get_string(s,"assembly.version",NULL);
    if (!version || strcmp(version,"1") ||
        !get_hex(s,"assembly.root",&next.root) || !get_hex(s,"assembly.first",&next.first) ||
        !get_hex(s,"assembly.second",&next.second) || !get_hex(s,"assembly.axis",&axis) || axis>2U ||
        !get_hex(s,"assembly.plane",&plane) || plane>UINT32_MAX ||
        !get_hex(s,"assembly.region_count",&count) || !count ||
        count>SIZE_MAX/sizeof(*next.regions)) return HENKA_ERROR_ASSET_SOURCE;
    size_t assembly_entries=0U;
    for (size_t i=0U;i<henka_settings_get_entry_count(s);++i)
    {
        const char *key=NULL,*value=NULL;
        henka_result r=henka_settings_get_entry_at(s,i,&key,&value);
        if (r!=HENKA_SUCCESS) return r;
        if (!strncmp(key,ASSEMBLY_PREFIX,sizeof(ASSEMBLY_PREFIX)-1U)) ++assembly_entries;
    }
    if (assembly_entries<7U || count!=assembly_entries-7U) return HENKA_ERROR_ASSET_SOURCE;
    next.axis=(unsigned int)axis;
    const uint32_t bits=(uint32_t)plane;memcpy(&next.plane,&bits,sizeof(bits));
    next.region_count=(size_t)count;
    next.regions=henka_malloc(next.region_count*sizeof(*next.regions));
    if (!next.regions) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result r=HENKA_SUCCESS;
    for (size_t i=0U;i<next.region_count;++i)
    {
        char key[64];uint64_t pair=0;
        if (!region_key(key,i) || !get_hex(s,key,&pair)) {r=HENKA_ERROR_ASSET_SOURCE;break;}
        next.regions[i]=(henka_authoring_module_region_map){(uint32_t)(pair>>32U),(uint32_t)pair};
    }
    if (r==HENKA_SUCCESS && !recipe_valid(&next)) r=HENKA_ERROR_ASSET_SOURCE;
    if (r==HENKA_SUCCESS) *out=next;
    else sandbox3d_assembly_root_recipe_destroy(&next);
    return r;
}

henka_result sandbox3d_assembly_root_metadata_encode(const sandbox3d_assembly_root_recipe* recipe,
    henka_settings** output)
{
    if (!output || *output || !recipe_valid(recipe)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_modifier_recipe empty={0};
    const sandbox3d_paint paint={0};
    henka_settings* candidate=NULL;
    henka_result r=sandbox3d_scene_metadata_encode_full(&empty,&paint,NULL,NULL,NULL,&candidate);
    if (r==HENKA_SUCCESS) r=henka_settings_set_int(candidate,"native_scene.version",9);
    if (r==HENKA_SUCCESS) r=sandbox3d_assembly_root_recipe_write(recipe,candidate);
    if (r==HENKA_SUCCESS) *output=candidate;
    else henka_settings_destroy(candidate);
    return r;
}

henka_result sandbox3d_assembly_root_metadata_read(const henka_settings* metadata,
    sandbox3d_assembly_root_recipe* output)
{
    if (!metadata || !output || output->regions || output->region_count) return HENKA_ERROR_INVALID_ARGUMENT;
    const char* version=henka_settings_get_string(metadata,"native_scene.version",NULL);
    if (!version || strcmp(version,"9")) return HENKA_ERROR_ASSET_SOURCE;
    sandbox3d_assembly_root_recipe next={0};
    henka_settings* canonical=NULL;
    henka_result r=sandbox3d_assembly_root_recipe_read(metadata,&next);
    if (r==HENKA_SUCCESS) r=sandbox3d_assembly_root_metadata_encode(&next,&canonical);
    if (r==HENKA_SUCCESS && !henka_settings_equal(metadata,canonical)) r=HENKA_ERROR_ASSET_SOURCE;
    henka_settings_destroy(canonical);
    if (r==HENKA_SUCCESS) *output=next;
    else sandbox3d_assembly_root_recipe_destroy(&next);
    return r;
}

static bool recipe_equal(const sandbox3d_assembly_root_recipe* a,const sandbox3d_assembly_root_recipe* b)
{
    if (a->root!=b->root || a->first!=b->first || a->second!=b->second || a->axis!=b->axis ||
        memcmp(&a->plane,&b->plane,sizeof(a->plane)) || a->region_count!=b->region_count) return false;
    for (size_t i=0U;i<a->region_count;++i)
        if (a->regions[i].source_region!=b->regions[i].source_region ||
            a->regions[i].destination_region!=b->regions[i].destination_region) return false;
    return true;
}

static bool unit_translation(henka_transform t)
{
    return t.rotation.x==0.0f && t.rotation.y==0.0f && t.rotation.z==0.0f &&
        (t.rotation.w==1.0f || t.rotation.w==-1.0f) &&
        t.scale.x==1.0f && t.scale.y==1.0f && t.scale.z==1.0f;
}
static bool same_position(henka_vec3 a,henka_vec3 b)
{return a.x==b.x && a.y==b.y && a.z==b.z;}
static bool renderer_defaults_equal(const henka_scene_document_renderer* a,const henka_scene_document_renderer* b)
{
    if (!a->enabled || !b->enabled || a->material_override!=b->material_override ||
        strcmp(a->material_path,b->material_path) ||
        a->texture_override_mask!=b->texture_override_mask ||
        a->texture_descriptor_mask!=b->texture_descriptor_mask) return false;
    henka_material ma={0},mb={0};
    if (henka_scene_document_overlay_material_values(a,&ma)!=HENKA_SUCCESS ||
        henka_scene_document_overlay_material_values(b,&mb)!=HENKA_SUCCESS ||
        !sandbox3d_native_material_scalars_equal(&ma,&mb)) return false;
    size_t index=0;
    for (uint32_t bit=HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR;
        bit<=HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_THICKNESS;bit<<=1U,++index)
    {
        if (strcmp(henka_scene_document_renderer_texture_path(a,bit),
                   henka_scene_document_renderer_texture_path(b,bit))) return false;
        if ((a->texture_descriptor_mask&bit) &&
            !henka_texture_descriptor_equal(&a->texture_descriptors[index],&b->texture_descriptors[index])) return false;
    }
    return true;
}
static bool passive(const henka_scene_document_object* o)
{
    return !o->character_controller.enabled && !o->audio.enabled && !o->behavior_count &&
        !o->interaction.enabled && !o->interaction.proxy_parent_id && !o->hinged_door.enabled &&
        (!o->physics.enabled || (o->physics.body_type==HENKA_PHYSICS_BODY_STATIC && !o->physics.is_trigger)) &&
        !o->source.prefab_instance_root_id && !o->sprite2d.enabled && !o->tilemap2d.enabled &&
        !o->player2d.enabled && !o->controller2d.enabled && !o->parallax2d_enabled &&
        !o->particle2d_enabled && !o->animation2d_enabled && o->light2d.kind==HENKA_DOCUMENT_LIGHT2D_NONE;
}
static bool physics_policy_equal(const henka_scene_document_physics* a,
    const henka_scene_document_physics* b)
{
    return a->enabled==b->enabled && (!a->enabled ||
        (a->body_type==b->body_type && a->is_trigger==b->is_trigger &&
         a->layer==b->layer && a->mask==b->mask &&
         a->material.restitution==b->material.restitution &&
         a->material.static_friction==b->material.static_friction &&
         a->material.dynamic_friction==b->material.dynamic_friction &&
         a->material.linear_damping==b->material.linear_damping &&
         a->material.angular_damping==b->material.angular_damping));
}
static henka_result exact_difference(henka_vec3 a,henka_vec3 b,henka_vec3* out)
{
    const double x=(double)a.x-b.x,y=(double)a.y-b.y,z=(double)a.z-b.z;
    if (fabs(x)>FLT_MAX || fabs(y)>FLT_MAX || fabs(z)>FLT_MAX) return HENKA_ERROR_NUMERIC_RANGE;
    const henka_vec3 q={(float)x,(float)y,(float)z};
    if ((double)q.x!=x || (double)q.y!=y || (double)q.z!=z) return HENKA_ERROR_NUMERIC_RANGE;
    *out=q;return HENKA_SUCCESS;
}

henka_result sandbox3d_assembly_root_evaluate_saved(
    const henka_scene_document* doc,const char* project_root,
    const sandbox3d_assembly_root_recipe* recipe,bool verify_cache,henka_authoring_mesh** output)
{
    if (!doc || !project_root || !*project_root || !recipe_valid(recipe) || !output || *output)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_scene_document_validate(doc);
    henka_scene_document_object root={0},a={0},b={0};
    if (r==HENKA_SUCCESS) r=henka_scene_document_get_object(doc,recipe->root,&root);
    if (r==HENKA_SUCCESS) r=henka_scene_document_get_object(doc,recipe->first,&a);
    if (r==HENKA_SUCCESS) r=henka_scene_document_get_object(doc,recipe->second,&b);
    if (r!=HENKA_SUCCESS) return r;
    /* Exactly two direct children for the first active contract. No nested
     * assembly or indirect ownership; no visibility/physics state changes. */
    if (root.parent_id || a.parent_id!=root.id || b.parent_id!=root.id ||
        root.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        a.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        b.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        !root.source.native_metadata_path[0] ||
        a.source.native_metadata_path[0] || b.source.native_metadata_path[0] ||
        !passive(&root) || !passive(&a) || !passive(&b) ||
        (root.physics.enabled && (root.physics.shape!=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH ||
            !henka_scene_document_native_triangle_collider_eligible(&root) ||
            !same_position(root.physics.collider_offset,(henka_vec3){0}))) ||
        !physics_policy_equal(&root.physics,&a.physics) || !physics_policy_equal(&root.physics,&b.physics) ||
        !unit_translation(root.transform) || !unit_translation(a.transform) || !unit_translation(b.transform) ||
        !same_position(root.transform.position,a.transform.position) ||
        !renderer_defaults_equal(&root.renderer,&a.renderer) || !renderer_defaults_equal(&root.renderer,&b.renderer))
        return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<henka_scene_document_get_object_count(doc);++i)
    {
        henka_scene_document_object o={0};
        r=henka_scene_document_get_object_at(doc,i,&o);
        if (r!=HENKA_SUCCESS) return r;
        if ((o.parent_id==root.id && o.id!=a.id && o.id!=b.id) ||
            o.parent_id==a.id || o.parent_id==b.id) return HENKA_ERROR_INVALID_STATE;
    }
    henka_vec3 translation;
    r=exact_difference(b.transform.position,a.transform.position,&translation);
    char *ap=NULL,*bp=NULL,*rp=NULL,*mp=NULL;
    henka_authoring_mesh *am=NULL,*bm=NULL,*evaluated=NULL;
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined_file(project_root,a.source.path,false,&ap);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined_file(project_root,b.source.path,false,&bp);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined_file(project_root,root.source.path,!verify_cache,&rp);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined_file(project_root,root.source.native_metadata_path,!verify_cache,&mp);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_distinct_destinations(rp,ap);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_distinct_destinations(rp,bp);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_distinct_destinations(mp,ap);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_distinct_destinations(mp,bp);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_distinct_destinations(rp,mp);
    if (r==HENKA_SUCCESS && verify_cache)
    {
        henka_settings* metadata=NULL;
        sandbox3d_assembly_root_recipe saved={0};
        r=henka_settings_create(&metadata);
        if (r==HENKA_SUCCESS) r=henka_settings_load_file_unique(metadata,mp);
        if (r==HENKA_SUCCESS) r=sandbox3d_assembly_root_metadata_read(metadata,&saved);
        if (r==HENKA_SUCCESS && !recipe_equal(recipe,&saved)) r=HENKA_ERROR_INVALID_STATE;
        sandbox3d_assembly_root_recipe_destroy(&saved);
        henka_settings_destroy(metadata);
    }
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_load_file_new(ap,&am);
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_load_file_new(bp,&bm);
    if (r==HENKA_SUCCESS)
        r=henka_authoring_mesh_evaluate_planar_module_join(am,bm,translation,
            recipe->axis,recipe->plane,recipe->regions,recipe->region_count,true,&evaluated);
    if (r==HENKA_SUCCESS && verify_cache)
    {
        bool matches=false;
        r=henka_authoring_mesh_matches_file(evaluated,rp,&matches);
        if (r==HENKA_SUCCESS && !matches) r=HENKA_ERROR_INVALID_STATE;
    }
    if (r==HENKA_SUCCESS) {*output=evaluated;evaluated=NULL;}
    henka_authoring_mesh_destroy(evaluated);henka_authoring_mesh_destroy(am);henka_authoring_mesh_destroy(bm);
    henka_free(mp);henka_free(rp);henka_free(bp);henka_free(ap);
    return r;
}

static henka_result assembly_mesh_extrema(const henka_authoring_mesh* mesh,henka_vec3 translation,
    float minima[3],float maxima[3])
{
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    bool found=false;
    for(size_t i=0U;i<desc.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if(henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,id);
        if(!v) return HENKA_ERROR_INVALID_STATE;
        const double x=(double)v->position.x+translation.x;
        const double y=(double)v->position.y+translation.y;
        const double z=(double)v->position.z+translation.z;
        if(fabs(x)>FLT_MAX || fabs(y)>FLT_MAX || fabs(z)>FLT_MAX ||
           (double)(float)x!=x || (double)(float)y!=y || (double)(float)z!=z) return HENKA_ERROR_NUMERIC_RANGE;
        const float values[]={ (float)x,(float)y,(float)z };
        for(size_t k=0U;k<3U;++k)
        {
            if(!found || values[k]<minima[k]) minima[k]=values[k];
            if(!found || values[k]>maxima[k]) maxima[k]=values[k];
        }
        found=true;
    }
    return found?HENKA_SUCCESS:HENKA_ERROR_INVALID_STATE;
}
static bool assembly_used_region(const henka_authoring_mesh* mesh,uint32_t region)
{
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    for(size_t i=0U;i<desc.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if(henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)==HENKA_SUCCESS &&
           henka_authoring_mesh_get_vertex(mesh,id)->material_region==region) return true;
    }
    for(size_t i=0U;i<desc.max_faces;++i)
    {
        henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS &&
           henka_authoring_mesh_get_face(mesh,id)->material_region==region) return true;
    }
    return false;
}
static bool assembly_map_has(const henka_authoring_module_region_map* map,size_t count,uint32_t id,bool source)
{
    for(size_t i=0;i<count;++i) if((source?map[i].source_region:map[i].destination_region)==id) return true;
    return false;
}
static henka_result assembly_append_auto_region(const henka_authoring_mesh* first,const henka_authoring_mesh* second,
    uint32_t region,henka_authoring_module_region_map* map,size_t* count)
{
    if(assembly_map_has(map,*count,region,true)) return HENKA_SUCCESS;
    henka_authoring_material_slot_id a=0U,b=0U;
    const char *ap=NULL,*bp=NULL;
    henka_result r=henka_authoring_mesh_get_region_material_slot(first,region,&a);
    if(r==HENKA_SUCCESS) r=henka_authoring_mesh_get_region_material_slot(second,region,&b);
    if(r==HENKA_SUCCESS) r=henka_authoring_mesh_get_material_slot_path(first,a,&ap);
    if(r==HENKA_SUCCESS) r=henka_authoring_mesh_get_material_slot_path(second,b,&bp);
    if(r!=HENKA_SUCCESS) return r;
    uint32_t dest=region;
    if(assembly_map_has(map,*count,dest,false) ||
        (strcmp(ap,bp) && (a || assembly_used_region(first,dest))))
    {
        dest=0U;
        for(;;)
        {
            henka_authoring_material_slot_id existing=0U;
            r=henka_authoring_mesh_get_region_material_slot(first,dest,&existing);
            if(r!=HENKA_SUCCESS) return r;
            if(!existing && !assembly_map_has(map,*count,dest,false) && !assembly_used_region(first,dest)) break;
            if(dest==UINT32_MAX) return HENKA_ERROR_LIMIT;
            ++dest;
        }
    }
    map[(*count)++]=(henka_authoring_module_region_map){region,dest};
    return HENKA_SUCCESS;
}
henka_result sandbox3d_assembly_infer_planar_join(
    const henka_scene_document* doc,const char* root,
    henka_scene_document_id first,henka_scene_document_id second,
    unsigned int* out_axis,float* out_plane,henka_authoring_module_region_map** out_regions,size_t* out_count)
{
    if(!doc || !root || !first || !second || first==second || !out_axis || !out_plane ||
        !out_regions || *out_regions || !out_count || *out_count) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_document_object a={0},b={0};
    henka_result r=henka_scene_document_get_object(doc,first,&a);
    if(r==HENKA_SUCCESS) r=henka_scene_document_get_object(doc,second,&b);
    if(r!=HENKA_SUCCESS) return r;
    if(a.parent_id || b.parent_id || a.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
       b.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH || !unit_translation(a.transform) ||
       !unit_translation(b.transform) || a.source.native_metadata_path[0] || b.source.native_metadata_path[0])
        return HENKA_ERROR_INVALID_STATE;
    char *ap=NULL,*bp=NULL;henka_authoring_mesh *am=NULL,*bm=NULL;
    henka_vec3 translation={0};float amin[3]={0},amax[3]={0},bmin[3]={0},bmax[3]={0};
    r=exact_difference(b.transform.position,a.transform.position,&translation);
    if(r==HENKA_SUCCESS) r=henka_path_resolve_confined_file(root,a.source.path,false,&ap);
    if(r==HENKA_SUCCESS) r=henka_path_resolve_confined_file(root,b.source.path,false,&bp);
    if(r==HENKA_SUCCESS) r=henka_authoring_mesh_load_file_new(ap,&am);
    if(r==HENKA_SUCCESS) r=henka_authoring_mesh_load_file_new(bp,&bm);
    if(r==HENKA_SUCCESS) r=assembly_mesh_extrema(am,(henka_vec3){0},amin,amax);
    if(r==HENKA_SUCCESS) r=assembly_mesh_extrema(bm,translation,bmin,bmax);
    unsigned int axis=3U;float plane=0.0f;
    for(unsigned int k=0U;k<3U && r==HENKA_SUCCESS;++k)
    {
        if(amax[k]!=bmin[k] && amin[k]!=bmax[k]) continue;
        bool overlaps=true;
        for(unsigned int j=0U;j<3U;++j)
            if(j!=k && (amax[j]<=bmin[j] || bmax[j]<=amin[j])) overlaps=false;
        if(!overlaps) continue;
        if(axis!=3U) {r=HENKA_ERROR_INVALID_STATE;break;}
        axis=k;plane=amax[k]==bmin[k]?amax[k]:amin[k];
    }
    if(r==HENKA_SUCCESS && axis==3U) r=HENKA_ERROR_INVALID_STATE;
    henka_authoring_module_region_map* map=NULL;size_t count=0U;
    if(r==HENKA_SUCCESS)
    {
        const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(bm);
        size_t capacity,bytes;
        if(!henka_checked_size_add(counts.vertices,counts.faces,&capacity) ||
           !capacity || !henka_checked_size_multiply(capacity,sizeof(*map),&bytes)) r=HENKA_ERROR_LIMIT;
        else {map=henka_malloc(bytes);if(!map) r=HENKA_ERROR_OUT_OF_MEMORY;}
        const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(bm);
        for(size_t i=0U;i<desc.max_vertices && r==HENKA_SUCCESS;++i)
        {
            henka_authoring_vertex_id id;
            if(henka_authoring_mesh_get_vertex_id_at(bm,i,&id)==HENKA_SUCCESS)
                r=assembly_append_auto_region(am,bm,henka_authoring_mesh_get_vertex(bm,id)->material_region,map,&count);
        }
        for(size_t i=0U;i<desc.max_faces && r==HENKA_SUCCESS;++i)
        {
            henka_authoring_face_id id;
            if(henka_authoring_mesh_get_face_id_at(bm,i,&id)==HENKA_SUCCESS)
                r=assembly_append_auto_region(am,bm,henka_authoring_mesh_get_face(bm,id)->material_region,map,&count);
        }
    }
    if(r==HENKA_SUCCESS) {*out_axis=axis;*out_plane=plane;*out_regions=map;*out_count=count;map=NULL;}
    henka_free(map);henka_authoring_mesh_destroy(am);henka_authoring_mesh_destroy(bm);henka_free(ap);henka_free(bp);
    return r;
}

henka_result sandbox3d_assembly_root_prepare_join(
    const henka_scene_document* doc,const char* root,
    henka_scene_document_id first,henka_scene_document_id second,
    const char* name,const char* mesh_path,const char* metadata_path,
    unsigned int axis,float plane,const henka_authoring_module_region_map* regions,size_t region_count,
    henka_scene_document** out_doc,henka_authoring_mesh** out_mesh,henka_settings** out_metadata)
{
    if (!doc || !root || !*root || !first || !second || first==second ||
        !name || !*name || !mesh_path || !*mesh_path || !metadata_path || !*metadata_path ||
        !regions || !region_count || axis>2U || !isfinite(plane) ||
        !out_doc || *out_doc || !out_mesh || *out_mesh || !out_metadata || *out_metadata)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene_document_object a={0},b={0},owner=henka_scene_document_object_default();
    henka_result r=henka_scene_document_validate(doc);
    if (r==HENKA_SUCCESS) r=henka_scene_document_get_object(doc,first,&a);
    if (r==HENKA_SUCCESS) r=henka_scene_document_get_object(doc,second,&b);
    if (r!=HENKA_SUCCESS) return r;
    if (a.parent_id || b.parent_id || a.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        b.source.kind!=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH ||
        a.source.native_metadata_path[0] || b.source.native_metadata_path[0] ||
        !passive(&a) || !passive(&b) || !renderer_defaults_equal(&a.renderer,&b.renderer) ||
        !physics_policy_equal(&a.physics,&b.physics) || !unit_translation(a.transform) || !unit_translation(b.transform))
        return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<henka_scene_document_get_object_count(doc);++i)
    {
        henka_scene_document_object o;
        r=henka_scene_document_get_object_at(doc,i,&o);
        if(r!=HENKA_SUCCESS) return r;
        if (o.parent_id==first || o.parent_id==second) return HENKA_ERROR_INVALID_STATE;
    }
    if (strlen(name)>=sizeof(owner.name) || strlen(mesh_path)>=sizeof(owner.source.path) ||
        strlen(metadata_path)>=sizeof(owner.source.native_metadata_path)) return HENKA_ERROR_LIMIT;
    memcpy(owner.name,name,strlen(name)+1U);
    owner.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    memcpy(owner.source.path,mesh_path,strlen(mesh_path)+1U);
    memcpy(owner.source.native_metadata_path,metadata_path,strlen(metadata_path)+1U);
    owner.transform=a.transform;owner.renderer=a.renderer;owner.physics=a.physics;
    owner.physics.shape=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
    owner.physics.collider_offset=(henka_vec3){0};
    owner.visible=true;
    henka_scene_document* candidate=NULL;
    henka_authoring_mesh* mesh=NULL;henka_settings* metadata=NULL;
    r=henka_scene_document_create(&candidate);
    if(r==HENKA_SUCCESS) r=henka_scene_document_copy(candidate,doc);
    henka_scene_document_id owner_id=0;
    if(r==HENKA_SUCCESS) r=henka_scene_document_add_object(candidate,&owner,&owner_id);
    if(r==HENKA_SUCCESS)
    {
        a.parent_id=owner_id;b.parent_id=owner_id;
        r=henka_scene_document_set_object(candidate,&a);
    }
    if(r==HENKA_SUCCESS) r=henka_scene_document_set_object(candidate,&b);
    sandbox3d_assembly_root_recipe recipe={owner_id,first,second,axis,plane,NULL,region_count};
    size_t map_bytes=0;
    if (r==HENKA_SUCCESS && !henka_checked_size_multiply(region_count,sizeof(*regions),&map_bytes)) r=HENKA_ERROR_LIMIT;
    if (r==HENKA_SUCCESS)
    {
        recipe.regions=henka_malloc(map_bytes);
        if (!recipe.regions) r=HENKA_ERROR_OUT_OF_MEMORY;
        else memcpy(recipe.regions,regions,map_bytes);
    }
    if(r==HENKA_SUCCESS) r=sandbox3d_assembly_root_evaluate_saved(candidate,root,&recipe,false,&mesh);
    if(r==HENKA_SUCCESS) r=sandbox3d_assembly_root_metadata_encode(&recipe,&metadata);
    sandbox3d_assembly_root_recipe_destroy(&recipe);
    if(r==HENKA_SUCCESS)
    {
        *out_doc=candidate;*out_mesh=mesh;*out_metadata=metadata;
        candidate=NULL;mesh=NULL;metadata=NULL;
    }
    henka_scene_document_destroy(candidate);henka_authoring_mesh_destroy(mesh);henka_settings_destroy(metadata);
    return r;
}

henka_result sandbox3d_assembly_root_prepare_detach(
    const henka_scene_document* doc,const char* root,
    const sandbox3d_assembly_root_recipe* recipe,henka_scene_document** output)
{
    if(!doc || !root || !output || *output) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_mesh* verified=NULL;
    henka_result r=sandbox3d_assembly_root_evaluate_saved(doc,root,recipe,true,&verified);
    henka_authoring_mesh_destroy(verified);
    if(r!=HENKA_SUCCESS) return r;
    henka_scene_document* candidate=NULL;henka_scene_document_object a={0},b={0};
    r=henka_scene_document_create(&candidate);
    if(r==HENKA_SUCCESS) r=henka_scene_document_copy(candidate,doc);
    if(r==HENKA_SUCCESS) r=henka_scene_document_get_object(candidate,recipe->first,&a);
    if(r==HENKA_SUCCESS) r=henka_scene_document_get_object(candidate,recipe->second,&b);
    if(r==HENKA_SUCCESS)
    {
        a.parent_id=0;b.parent_id=0;
        r=henka_scene_document_set_object(candidate,&a);
    }
    if(r==HENKA_SUCCESS) r=henka_scene_document_set_object(candidate,&b);
    if(r==HENKA_SUCCESS) r=henka_scene_document_remove_object(candidate,recipe->root);
    if(r==HENKA_SUCCESS) r=henka_scene_document_validate(candidate);
    if(r==HENKA_SUCCESS) {*output=candidate;candidate=NULL;}
    henka_scene_document_destroy(candidate);
    return r;
}
