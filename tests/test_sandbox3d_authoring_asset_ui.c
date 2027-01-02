#include "test_suite.h"

#include <string.h>
#include "../engine/src/core/memory_internal.h"
#include <henka/memory.h>

#include "../examples/sandbox3d/authoring_asset_commands.h"
#include "../examples/sandbox3d/authoring_asset_controller.h"
#include "../examples/sandbox3d/authoring_asset_ui.h"

/* Audit original authored faces, never the renderer's triangulated index
 * buffer. Fire two rays into opposite fan triangles of a single quad;
 * native face picking must return the same logical face ID. */
static henka_vec3 audit_world_point(henka_transform t,henka_vec3 p)
{
    p.x*=t.scale.x;p.y*=t.scale.y;p.z*=t.scale.z;
    return henka_vec3_add(t.position,henka_quat_rotate_vec3(t.rotation,p));
}
static bool audit_quad_hit(sandbox3d_authoring_object* object,henka_scene* scene)
{
    const henka_authoring_mesh* mesh=sandbox3d_authoring_object_get_mesh(object);
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    henka_transform transform;
    if(henka_scene_get_entity_world_transform(scene,sandbox3d_authoring_object_get_entity(object),&transform)!=HENKA_SUCCESS)return false;
    const sandbox3d_authoring_selection_mode previous=sandbox3d_authoring_object_get_selection_mode(object);
    sandbox3d_authoring_object_set_selection_mode(object,SANDBOX3D_AUTHORING_SELECTION_FACE);
    for(size_t i=0U;i<desc.max_faces;++i)
    {
        henka_authoring_face_id id;bool matched=true;
        if(henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS)continue;
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,id);
        if(!face||face->corner_count!=4U)continue;
        henka_vec3 p[4];
        for(size_t j=0U;j<4U;++j)
        {
            const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,face->vertices[j]);
            if(!v){sandbox3d_authoring_object_set_selection_mode(object,previous);return false;}
            p[j]=audit_world_point(transform,v->position);
        }
        for(size_t j=1U;j<=2U;++j)
        {
            const henka_vec3 centroid=henka_vec3_scale(henka_vec3_add(henka_vec3_add(p[0],p[j]),p[j+1U]),1.0f/3.0f);
            const henka_vec3 delta_a=henka_vec3_subtract(p[j],p[0]),delta_b=henka_vec3_subtract(p[j+1U],p[0]);
            const henka_vec3 normal=henka_vec3_normalize(henka_vec3_cross(delta_a,delta_b));
            const henka_ray ray={henka_vec3_add(centroid,henka_vec3_scale(normal,.001f)),henka_vec3_scale(normal,-1)};
            uint32_t hit=0;
            if(sandbox3d_authoring_object_find_component(object,ray,.002f,&hit)!=HENKA_SUCCESS||hit!=id){matched=false;break;}
        }
        if(matched){sandbox3d_authoring_object_set_selection_mode(object,previous);return true;}
    }
    sandbox3d_authoring_object_set_selection_mode(object,previous);
    return false;
}

static bool audit_primitive_faces(sandbox3d_authoring_object* object,henka_scene* scene,
    sandbox3d_authoring_primitive_kind kind)
{
    const henka_authoring_mesh* mesh=sandbox3d_authoring_object_get_mesh(object);
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    size_t tri=0U,quad=0U,ngon=0U;
    for(size_t i=0U;i<desc.max_faces;++i)
    {
        henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS)continue;
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,id);
        if(!face)return false;
        if(face->corner_count==3U)++tri;
        else if(face->corner_count==4U)++quad;
        else if(face->corner_count>4U)++ngon;
        else return false;
    }
    fprintf(stderr,"Native primitive %d topology: triangles=%zu quads=%zu ngons=%zu\n",(int)kind,tri,quad,ngon);
    if(!quad)return false;
    if(kind==SANDBOX3D_AUTHORING_PRIMITIVE_CYLINDER)
        return tri==0U&&ngon==2U&&audit_quad_hit(object,scene);
    if(kind==SANDBOX3D_AUTHORING_PRIMITIVE_CONE ||
       kind==SANDBOX3D_AUTHORING_PRIMITIVE_UV_SPHERE ||
       kind==SANDBOX3D_AUTHORING_PRIMITIVE_CAPSULE)
        return tri>0U&&quad>tri&&ngon==0U&&audit_quad_hit(object,scene);
    return tri==0U&&ngon==0U&&audit_quad_hit(object,scene);
}

static void audit_architecture_modules(henka_engine* engine, henka_shader* shader)
{
    henka_scene* scene = NULL;
    sandbox3d_authoring_asset_controller* controller = NULL;
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_create(&controller) == HENKA_SUCCESS);
    const char* name = "architecture_modules";
    henka_authoring_stairs_desc stairs = henka_authoring_stairs_desc_default();
    const henka_authoring_wall_desc walls[] = {
        {3.0f,2.7f,.18f,HENKA_AUTHORING_WALL_SOLID,0,0,0,0},
        {3.0f,2.7f,.18f,HENKA_AUTHORING_WALL_DOORWAY,1.05f,.9f,0,2.1f},
        {3.0f,2.7f,.18f,HENKA_AUTHORING_WALL_WINDOW,.9f,1.2f,.9f,1.2f}};
    const henka_vec2 profile[] = {{-.3f,-.2f},{.3f,-.2f},{.3f,.2f},{-.3f,.2f}};
    const henka_vec3 path[] = {{0,0,0},{0,0,3},{3,0,3}};
    const sandbox3d_authoring_sweep_desc sweep = {profile,4U,path,3U,{0,1,0},
        6U,UINT64_C(67108864),true,false};
    const henka_authoring_curbside_desc curb = {8,3.5f,.20f,1.5f,.15f,.25f,.03f};
    const sandbox3d_authoring_primitive_kind kinds[] = {
        SANDBOX3D_AUTHORING_PRIMITIVE_STAIRS, SANDBOX3D_AUTHORING_PRIMITIVE_WALL,
        SANDBOX3D_AUTHORING_PRIMITIVE_WALL, SANDBOX3D_AUTHORING_PRIMITIVE_WALL,
        SANDBOX3D_AUTHORING_PRIMITIVE_SWEEP, SANDBOX3D_AUTHORING_PRIMITIVE_CURBSIDE};
    enum { count = sizeof(kinds)/sizeof(kinds[0]) };
    henka_authoring_mesh_counts counts[count];
    henka_authoring_vertex_id vertex_ids[count];
    henka_authoring_face_id face_ids[count];
    henka_vec3 positions[count];
    henka_vec2 face_uvs[count];
    uint32_t regions[count];
    const size_t scene_before = henka_scene_get_entity_count(scene);
    size_t index = SIZE_MAX;
    stairs.step_count = 0U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_stairs(
        controller,engine,scene,name,&stairs,&index) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(index==SIZE_MAX && sandbox3d_authoring_asset_controller_get_document(controller)==NULL &&
        henka_scene_get_entity_count(scene)==scene_before);
    stairs = henka_authoring_stairs_desc_default();
    stairs.material_region=5U;
    bool published=false;
    size_t failure_count=0U;
    for (size_t budget=0U;budget<2048U;++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result result = sandbox3d_authoring_asset_controller_add_stairs(
            controller,engine,scene,name,&stairs,&index);
        henka_memory_test_disable_failures();
        if (result==HENKA_SUCCESS) { published=true; break; }
        ++failure_count;
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_get_document(controller)==NULL &&
            henka_scene_get_entity_count(scene)==scene_before);
    }
    HENKA_TEST_ASSERT(published && failure_count>0U && index==0U);
    fprintf(stderr,"Architecture controller first publication failures=%zu\n",failure_count);
    sandbox3d_authoring_asset_document* document =
        sandbox3d_authoring_asset_controller_get_document(controller);
    sandbox3d_authoring_asset_ui* ui = sandbox3d_authoring_asset_controller_get_ui(controller);
    HENKA_TEST_ASSERT(document && sandbox3d_authoring_asset_document_get_part_count(document)==1U);
    const sandbox3d_authoring_object* initial_part=sandbox3d_authoring_asset_ui_get_active_part(ui);
    henka_authoring_wall_desc invalid_wall=walls[1];invalid_wall.opening_width=4.0f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_wall(
        controller,engine,scene,name,&invalid_wall,&index)!=HENKA_SUCCESS);
    sandbox3d_authoring_sweep_desc invalid_sweep=sweep;invalid_sweep.validation_pair_budget=1U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_sweep(
        controller,engine,scene,name,&invalid_sweep,&index)==HENKA_ERROR_LIMIT);
    henka_authoring_curbside_desc invalid_curb=curb;invalid_curb.sidewalk_width=0.0f;
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_curbside(
        controller,engine,scene,name,&invalid_curb,&index)!=HENKA_SUCCESS);
    HENKA_TEST_ASSERT(index==SIZE_MAX && sandbox3d_authoring_asset_controller_get_document(controller)==document &&
        sandbox3d_authoring_asset_document_get_part_count(document)==1U &&
        sandbox3d_authoring_asset_ui_get_active_part(ui)==initial_part &&
        henka_scene_get_entity_count(scene)==scene_before+1U);

    for(size_t i=0U;i<3U;++i)
    {
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_wall(
            controller,engine,scene,name,&walls[i],&index)==HENKA_SUCCESS && index==i+1U);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_sweep(
        controller,engine,scene,name,&sweep,&index)==HENKA_SUCCESS && index==4U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_curbside(
        controller,engine,scene,name,&curb,&index)==HENKA_SUCCESS && index==5U);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_count(document)==count &&
        henka_scene_get_entity_count(scene)==scene_before+count);

    for (size_t i=0U;i<count;++i)
    {
        sandbox3d_authoring_object* part=sandbox3d_authoring_asset_document_get_part(document,i);
        HENKA_TEST_ASSERT(part!=NULL);
        sandbox3d_authoring_primitive_kind kind;
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_kind(document,part,&kind)==HENKA_SUCCESS &&
            kind==kinds[i]);
        const henka_authoring_mesh* mesh=sandbox3d_authoring_object_get_mesh(part);
        counts[i]=henka_authoring_mesh_get_counts(mesh);
        HENKA_TEST_ASSERT(henka_authoring_mesh_validate(mesh) && counts[i].faces>0U && audit_quad_hit(part,scene));
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(mesh,0U,&vertex_ids[i])==HENKA_SUCCESS &&
            henka_authoring_mesh_get_face_id_at(mesh,0U,&face_ids[i])==HENKA_SUCCESS);
        positions[i]=henka_authoring_mesh_get_vertex(mesh,vertex_ids[i])->position;
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,face_ids[i]);
        face_uvs[i]=face->uvs[0U]; regions[i]=face->material_region;
        henka_mesh* visible=NULL;
        HENKA_TEST_ASSERT(henka_scene_get_entity_mesh(scene,sandbox3d_authoring_object_get_entity(part),&visible)==HENKA_SUCCESS &&
            visible!=NULL);
        henka_authoring_mesh* candidate=NULL;
        HENKA_TEST_ASSERT(henka_authoring_mesh_clone(mesh,&candidate)==HENKA_SUCCESS);
        for(size_t slot=0U;slot<counts[i].vertices;++slot)
        {
            henka_authoring_vertex_id id;
            HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex_id_at(candidate,slot,&id)==HENKA_SUCCESS);
            henka_vec3 p=henka_authoring_mesh_get_vertex(candidate,id)->position;p.x+=.05f;
            HENKA_TEST_ASSERT(henka_authoring_mesh_set_vertex_position(candidate,id,p)==HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_preview_candidate(part,candidate)==HENKA_SUCCESS &&
            sandbox3d_authoring_object_get_mesh(part)==mesh);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_commit_preview(part)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(part)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(part),vertex_ids[i])->position.x==positions[i].x);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_redo(part)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_authoring_mesh_get_vertex(sandbox3d_authoring_object_get_mesh(part),vertex_ids[i])->position.x==positions[i].x+.05f);
        HENKA_TEST_ASSERT(sandbox3d_authoring_object_undo(part)==HENKA_SUCCESS);
        henka_material material=henka_material_default();
        material.name="Architecture Module";material.type=HENKA_MATERIAL_TYPE_LIT;
        material.shader=shader;material.use_lighting=true;
        HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,sandbox3d_authoring_object_get_entity(part),material)==HENKA_SUCCESS);
        fprintf(stderr,"Architecture module %d v=%zu e=%zu f=%zu\n",(int)kind,counts[i].vertices,counts[i].edges,counts[i].faces);
    }
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_save(controller,engine)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_load(controller,engine,scene,name,NULL)==HENKA_SUCCESS);
    document=sandbox3d_authoring_asset_controller_get_document(controller);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_count(document)==count);
    for (size_t i=0U;i<count;++i)
    {
        sandbox3d_authoring_object* part=sandbox3d_authoring_asset_document_get_part(document,i);
        sandbox3d_authoring_primitive_kind kind;
        HENKA_TEST_ASSERT(part && sandbox3d_authoring_asset_document_get_part_kind(document,part,&kind)==HENKA_SUCCESS &&
            kind==kinds[i] && audit_quad_hit(part,scene));
        const henka_authoring_mesh* mesh=sandbox3d_authoring_object_get_mesh(part);
        const henka_authoring_mesh_counts after=henka_authoring_mesh_get_counts(mesh);
        HENKA_TEST_ASSERT(after.vertices==counts[i].vertices && after.edges==counts[i].edges && after.faces==counts[i].faces);
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,vertex_ids[i]);
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,face_ids[i]);
        HENKA_TEST_ASSERT(v && f && v->position.x==positions[i].x && v->position.y==positions[i].y &&
            v->position.z==positions[i].z && f->uvs[0U].x==face_uvs[i].x &&
            f->uvs[0U].y==face_uvs[i].y && f->material_region==regions[i]);
    }
    sandbox3d_authoring_asset_controller_destroy(controller);
    HENKA_TEST_ASSERT(henka_scene_get_entity_count(scene)==scene_before);
    henka_scene_destroy(scene);
}

void henka_test_sandbox3d_authoring_asset_ui(void)
{
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_scene* scene = NULL;
    sandbox3d_authoring_asset_ui ui;
    sandbox3d_authoring_asset_ui_request request = {0};
    const sandbox3d_authoring_asset_document* document;
    henka_shader* basic_shader = NULL;
    size_t part_index = SIZE_MAX;
    char manifest_path[64];

    config.application_name = "Henka Native Authoring Asset UI Test";
    config.window_width = 320;
    config.window_height = 240;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    HENKA_TEST_ASSERT(henka_engine_create(&config, &engine) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_assets_load_shader(
        henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert",
        "assets/shaders/basic_lit.frag",
        &basic_shader) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_create(&scene) == HENKA_SUCCESS);

    sandbox3d_authoring_asset_ui_init(&ui);
    request.action = SANDBOX3D_AUTHORING_ASSET_UI_ACTION_NEW_ASSET;
    request.name = "ui_asset";
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_ui_execute(
        &ui, engine, scene, &request) == HENKA_SUCCESS);
    document = sandbox3d_authoring_asset_ui_get_document(&ui);
    HENKA_TEST_ASSERT(document != NULL);

    request.name = "invalid name";
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_ui_execute(
        &ui, engine, scene, &request) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_ui_get_document(&ui) == document);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_ui_get_active_part(&ui) == NULL);

    request.action = (sandbox3d_authoring_asset_ui_action)99;
    request.name = "invalid_action";
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_ui_execute(
        &ui, engine, scene, &request) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_count(document) == 0U);

    request.action = SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_CYLINDER;
    request.name = "ui_cylinder";
    request.primitive.radius = 0.5f;
    request.primitive.height = 2.0f;
    request.primitive.segments = 8U;
    request.history_steps = 8U;
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_ui_execute(
        &ui, engine, scene, &request) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_ui_get_active_part(&ui) != NULL);
    HENKA_TEST_ASSERT(audit_primitive_faces(sandbox3d_authoring_asset_ui_get_active_part(&ui),scene,
        SANDBOX3D_AUTHORING_PRIMITIVE_CYLINDER));
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_count(
        sandbox3d_authoring_asset_ui_get_document(&ui)) == 1U);

    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_commands_get_manifest_path(
        "commands_asset", manifest_path, sizeof(manifest_path)) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(manifest_path, "saves/commands_asset.asset") == 0);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_commands_get_manifest_path(
        "../outside", manifest_path, sizeof(manifest_path)) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_commands_get_manifest_path(
        "nested/name", manifest_path, sizeof(manifest_path)) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_name_is_valid("safe_name-01"));
    HENKA_TEST_ASSERT(!sandbox3d_authoring_asset_document_name_is_valid("unsafe/name"));
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_commands_new_asset(
        &ui, engine, scene, "commands_asset") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_commands_add_primitive(
        &ui,
        engine,
        scene,
        "commands_asset",
        SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_BOX,
        "box",
        &part_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(part_index == 0U);
    HENKA_TEST_ASSERT(audit_primitive_faces(sandbox3d_authoring_asset_ui_get_active_part(&ui),scene,
        SANDBOX3D_AUTHORING_PRIMITIVE_BOX));
    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_count(
        sandbox3d_authoring_asset_ui_get_document(&ui)) == 1U);

    HENKA_TEST_ASSERT(sandbox3d_authoring_asset_commands_add_primitive(
        &ui,
        engine,
        scene,
        "commands_asset",
        SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_QUAD_SPHERE,
        "quad_sphere",
        &part_index) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(part_index == 1U);
    {
        sandbox3d_authoring_object* quad_sphere =
            sandbox3d_authoring_asset_document_get_part(
                (sandbox3d_authoring_asset_document*)
                    sandbox3d_authoring_asset_ui_get_document(&ui),
                part_index);
        sandbox3d_authoring_primitive_kind kind =
            SANDBOX3D_AUTHORING_PRIMITIVE_BOX;
        henka_authoring_mesh_counts counts;
        HENKA_TEST_ASSERT(quad_sphere != NULL);
        counts = henka_authoring_mesh_get_counts(
            sandbox3d_authoring_object_get_mesh(quad_sphere));
        HENKA_TEST_ASSERT(counts.vertices == 386U);
        HENKA_TEST_ASSERT(counts.edges == 768U);
        HENKA_TEST_ASSERT(counts.faces == 384U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_kind(
            sandbox3d_authoring_asset_ui_get_document(&ui),
            quad_sphere,
            &kind) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(kind == SANDBOX3D_AUTHORING_PRIMITIVE_QUAD_SPHERE);
        HENKA_TEST_ASSERT(audit_primitive_faces(quad_sphere,scene,kind));
    }

    {
        const sandbox3d_authoring_asset_ui_action additional_primitives[] = {
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_PLANE,
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_CONE,
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_UV_SPHERE};
        const sandbox3d_authoring_primitive_kind expected_kinds[] = {
            SANDBOX3D_AUTHORING_PRIMITIVE_PLANE,
            SANDBOX3D_AUTHORING_PRIMITIVE_CONE,
            SANDBOX3D_AUTHORING_PRIMITIVE_UV_SPHERE};
        size_t index;

        for (index = 0U;
             index < sizeof(additional_primitives) / sizeof(additional_primitives[0]);
             ++index)
        {
            sandbox3d_authoring_object* part;
            sandbox3d_authoring_primitive_kind kind =
                SANDBOX3D_AUTHORING_PRIMITIVE_BOX;
            henka_authoring_mesh_counts counts;

            HENKA_TEST_ASSERT(sandbox3d_authoring_asset_commands_add_primitive(
                &ui,
                engine,
                scene,
                "commands_asset",
                additional_primitives[index],
                index == 0U ? "plane" : (index == 1U ? "cone" : "uv_sphere"),
                &part_index) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(part_index == index + 2U);
            part = sandbox3d_authoring_asset_document_get_part(
                (sandbox3d_authoring_asset_document*)
                    sandbox3d_authoring_asset_ui_get_document(&ui),
                part_index);
            HENKA_TEST_ASSERT(part != NULL);
            counts = henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(part));
            HENKA_TEST_ASSERT(counts.vertices > 0U && counts.faces > 0U);
            HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_kind(
                sandbox3d_authoring_asset_ui_get_document(&ui),
                part,
                &kind) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(kind == expected_kinds[index]);
            HENKA_TEST_ASSERT(audit_primitive_faces(part,scene,kind));
        }
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_count(
            sandbox3d_authoring_asset_ui_get_document(&ui)) == 5U);
    }

    {
        sandbox3d_authoring_asset_controller* controller = NULL;
        const sandbox3d_authoring_asset_document* before_failed_load;
        size_t controller_part_index = SIZE_MAX;
        size_t controller_quad_sphere_index = SIZE_MAX;

        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_create(
            &controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_new_asset(
            controller, engine, scene, "controller_asset") == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_primitive(
            controller,
            engine,
            scene,
            "controller_asset",
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_BOX,
            "body",
            &controller_part_index) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(controller_part_index == 0U);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_primitive(
            controller,
            engine,
            scene,
            "controller_asset",
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_QUAD_SPHERE,
            "quad_sphere",
            &controller_quad_sphere_index) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(controller_quad_sphere_index == 1U);
        {
            henka_material controller_material = henka_material_default();
            controller_material.name = "Controller Material";
            controller_material.type = HENKA_MATERIAL_TYPE_LIT;
            controller_material.shader = basic_shader;
            controller_material.use_lighting = true;
            HENKA_TEST_ASSERT(henka_scene_set_entity_material(
                scene,
                sandbox3d_authoring_object_get_entity(
                    sandbox3d_authoring_asset_document_get_part(
                        sandbox3d_authoring_asset_controller_get_document(controller),
                        controller_part_index)),
                controller_material) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_scene_set_entity_material(
                scene,
                sandbox3d_authoring_object_get_entity(
                    sandbox3d_authoring_asset_document_get_part(
                        sandbox3d_authoring_asset_controller_get_document(controller),
                        controller_quad_sphere_index)),
                controller_material) == HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_save(
            controller, engine) == HENKA_SUCCESS);
        before_failed_load = sandbox3d_authoring_asset_controller_get_document(
            controller);
        HENKA_TEST_ASSERT(before_failed_load != NULL);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_load(
            controller, engine, scene, "../outside", NULL) ==
            HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_get_document(
            controller) == before_failed_load);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_load(
            controller, engine, scene, "controller_asset", NULL) ==
            HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_get_document(
            controller) != before_failed_load);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_count(
            sandbox3d_authoring_asset_controller_get_document(controller)) == 2U);
        {
            sandbox3d_authoring_primitive_kind reloaded_kind =
                SANDBOX3D_AUTHORING_PRIMITIVE_BOX;
            sandbox3d_authoring_object* reloaded_quad_sphere =
                sandbox3d_authoring_asset_document_get_part(
                    (sandbox3d_authoring_asset_document*)
                        sandbox3d_authoring_asset_controller_get_document(controller),
                    controller_quad_sphere_index);
            HENKA_TEST_ASSERT(reloaded_quad_sphere != NULL);
            HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_kind(
                sandbox3d_authoring_asset_controller_get_document(controller),
                reloaded_quad_sphere,
                &reloaded_kind) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(
                reloaded_kind == SANDBOX3D_AUTHORING_PRIMITIVE_QUAD_SPHERE);
        }
        sandbox3d_authoring_asset_controller_destroy(controller);
    }

    {
        sandbox3d_authoring_asset_controller* controller = NULL;
        sandbox3d_authoring_asset_document* detached_document = NULL;
        sandbox3d_authoring_asset_document* candidate = NULL;

        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_create(
            &controller) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_create(
            engine, scene, "attached_asset", &candidate) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_attach_document(
            controller, engine, scene, candidate) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_get_document(
            controller) == candidate);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_get_ui(
            controller)->active_part_index == SIZE_MAX);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_detach_document(
            controller) == candidate);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_get_document(
            controller) == NULL);
        detached_document = candidate;
        sandbox3d_authoring_asset_controller_destroy(controller);
        sandbox3d_authoring_asset_document_destroy(detached_document);
    }

    {
        /* Exercise actual asset controller, scene materialization, HAMS
         * persistence and manifest kind reload for every new primitive. */
        const sandbox3d_authoring_asset_ui_action actions[] = {
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_GRID,
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_TUBE,
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_TORUS,
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_CAPSULE,
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_TREE,
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_GRASS,
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_VESSEL,
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_PROFILE};
        const sandbox3d_authoring_primitive_kind kinds[] = {
            SANDBOX3D_AUTHORING_PRIMITIVE_GRID,
            SANDBOX3D_AUTHORING_PRIMITIVE_TUBE,
            SANDBOX3D_AUTHORING_PRIMITIVE_TORUS,
            SANDBOX3D_AUTHORING_PRIMITIVE_CAPSULE,
            SANDBOX3D_AUTHORING_PRIMITIVE_TREE,
            SANDBOX3D_AUTHORING_PRIMITIVE_GRASS,
            SANDBOX3D_AUTHORING_PRIMITIVE_VESSEL,
            SANDBOX3D_AUTHORING_PRIMITIVE_REVOLVED_PROFILE};
        const char* names[] = {"grid","tube","torus","capsule","tree","grass","vessel","profile"};
        const henka_vec2 points[]={{1,-2},{1.5f,-1},{2,1},{1.8f,2},{1.4f,2},{1.1f,0},{.8f,-1.5f}};
        const sandbox3d_authoring_profile_desc profile={points,7U,8U,36U,UINT64_C(67108864),false,true};
        sandbox3d_authoring_asset_controller* controller=NULL;
        enum { count=sizeof(actions)/sizeof(actions[0]) };
        _Static_assert(count==8 && sizeof(kinds)/sizeof(kinds[0])==count &&
            sizeof(names)/sizeof(names[0])==count,"All production primitives must round trip");
        henka_authoring_mesh_counts before[count];
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_create(&controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_new_asset(
            controller,engine,scene,"production_primitives")==HENKA_SUCCESS);
        for (size_t i=0;i<count;++i)
        {
            size_t index=SIZE_MAX;
            if(actions[i]==SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_PROFILE)
            {
                sandbox3d_authoring_profile_desc denied=profile;
                denied.validation_pair_budget--;
                HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_profile(
                    controller,engine,scene,"production_primitives",&denied,&index)==HENKA_ERROR_LIMIT);
                HENKA_TEST_ASSERT(index==SIZE_MAX && sandbox3d_authoring_asset_document_get_part_count(
                    sandbox3d_authoring_asset_controller_get_document(controller))==i);
                denied=profile;denied.working_byte_budget=1U;
                HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_profile(
                    controller,engine,scene,"production_primitives",&denied,&index)==HENKA_ERROR_LIMIT);
                HENKA_TEST_ASSERT(index==SIZE_MAX && sandbox3d_authoring_asset_document_get_part_count(
                    sandbox3d_authoring_asset_controller_get_document(controller))==i);
                const henka_vec2 crossed[]={{1,-1},{2,1},{1,1},{2,-1}};
                denied=(sandbox3d_authoring_profile_desc){crossed,4U,8U,6U,UINT64_C(67108864),true,true};
                HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_add_profile(
                    controller,engine,scene,"production_primitives",&denied,&index)==HENKA_ERROR_INVALID_ARGUMENT);
                HENKA_TEST_ASSERT(index==SIZE_MAX && sandbox3d_authoring_asset_document_get_part_count(
                    sandbox3d_authoring_asset_controller_get_document(controller))==i);
            }
            const henka_result create_result =
                actions[i]==SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_PROFILE?
                sandbox3d_authoring_asset_controller_add_profile(
                    controller,engine,scene,"production_primitives",&profile,&index):
                sandbox3d_authoring_asset_controller_add_primitive(
                    controller,engine,scene,"production_primitives",
                    actions[i],names[i],&index);
            if (create_result != HENKA_SUCCESS)
            {
                fprintf(stderr,
                    "Production primitive failed: name=%s index=%zu result=%s (%d)\n",
                    names[i],i,henka_result_to_string(create_result),
                    (int)create_result);
                sandbox3d_authoring_asset_controller_destroy(controller);
                sandbox3d_authoring_asset_ui_destroy(&ui);
                henka_scene_destroy(scene);
                henka_engine_destroy(engine);
                HENKA_TEST_ASSERT(create_result == HENKA_SUCCESS);
            }
            fprintf(stderr,"Production primitive created: %s\n",names[i]);
            HENKA_TEST_ASSERT(index==i);
            sandbox3d_authoring_object* part=sandbox3d_authoring_asset_document_get_part(
                sandbox3d_authoring_asset_controller_get_document(controller),index);
            HENKA_TEST_ASSERT(part!=NULL);
            before[i]=henka_authoring_mesh_get_counts(sandbox3d_authoring_object_get_mesh(part));
            if(kinds[i]==SANDBOX3D_AUTHORING_PRIMITIVE_REVOLVED_PROFILE)
                HENKA_TEST_ASSERT(before[i].vertices==58U && before[i].edges==112U && before[i].faces==56U);
            HENKA_TEST_ASSERT(audit_primitive_faces(part,scene,kinds[i]));
            henka_authoring_modifier_recipe recipe={0};
            recipe.count=2;
            recipe.items[0].type=HENKA_AUTHORING_MODIFIER_ARRAY;
            recipe.items[0].enabled=true;recipe.items[0].copies=2U;
            recipe.items[0].offset.x=3.0f+(float)i;
            recipe.items[1].type=HENKA_AUTHORING_MODIFIER_SHEAR;
            recipe.items[1].axis=HENKA_AUTHORING_MODIFIER_Y;
            recipe.items[1].amount=0.25f;
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_set_modifier_recipe(part,&recipe)==HENKA_SUCCESS);
            henka_material material=henka_material_default();
            material.name="Production Primitive";
            material.type=HENKA_MATERIAL_TYPE_LIT;
            material.shader=basic_shader;
            material.use_lighting=true;
            HENKA_TEST_ASSERT(henka_scene_set_entity_material(scene,
                sandbox3d_authoring_object_get_entity(part),material)==HENKA_SUCCESS);
        }
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_save(controller,engine)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_load(controller,engine,scene,
            "production_primitives",NULL)==HENKA_SUCCESS);
        const sandbox3d_authoring_asset_document* loaded=sandbox3d_authoring_asset_controller_get_document(controller);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_count(loaded)==count);
        for (size_t i=0;i<count;++i)
        {
            sandbox3d_authoring_object* part=sandbox3d_authoring_asset_document_get_part(
                (sandbox3d_authoring_asset_document*)loaded,i);
            HENKA_TEST_ASSERT(part!=NULL);
            sandbox3d_authoring_primitive_kind kind=SANDBOX3D_AUTHORING_PRIMITIVE_BOX;
            HENKA_TEST_ASSERT(sandbox3d_authoring_asset_document_get_part_kind(loaded,part,&kind)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(kind==kinds[i]);
            henka_authoring_modifier_recipe recipe;
            HENKA_TEST_ASSERT(sandbox3d_authoring_object_get_modifier_recipe(part,&recipe)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(recipe.count==2U && recipe.items[0].enabled &&
                recipe.items[0].copies==2U && recipe.items[0].offset.x==3.0f+(float)i &&
                !recipe.items[1].enabled && recipe.items[1].amount==0.25f);
            const henka_authoring_mesh_counts after=henka_authoring_mesh_get_counts(
                sandbox3d_authoring_object_get_mesh(part));
            HENKA_TEST_ASSERT(after.vertices==before[i].vertices && after.edges==before[i].edges &&
                after.faces==before[i].faces);
            HENKA_TEST_ASSERT(audit_primitive_faces(part,scene,kinds[i]));
        }
        sandbox3d_authoring_asset_controller_destroy(controller);
    }

    audit_architecture_modules(engine,basic_shader);
    sandbox3d_authoring_asset_ui_destroy(&ui);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}
