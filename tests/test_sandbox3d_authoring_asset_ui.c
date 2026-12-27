#include "test_suite.h"

#include <string.h>

#include "../examples/sandbox3d/authoring_asset_commands.h"
#include "../examples/sandbox3d/authoring_asset_controller.h"
#include "../examples/sandbox3d/authoring_asset_ui.h"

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
            SANDBOX3D_AUTHORING_ASSET_UI_ACTION_ADD_VESSEL};
        const sandbox3d_authoring_primitive_kind kinds[] = {
            SANDBOX3D_AUTHORING_PRIMITIVE_GRID,
            SANDBOX3D_AUTHORING_PRIMITIVE_TUBE,
            SANDBOX3D_AUTHORING_PRIMITIVE_TORUS,
            SANDBOX3D_AUTHORING_PRIMITIVE_CAPSULE,
            SANDBOX3D_AUTHORING_PRIMITIVE_TREE,
            SANDBOX3D_AUTHORING_PRIMITIVE_GRASS,
            SANDBOX3D_AUTHORING_PRIMITIVE_VESSEL};
        const char* names[] = {"grid","tube","torus","capsule","tree","grass","vessel"};
        sandbox3d_authoring_asset_controller* controller=NULL;
        enum { count=sizeof(actions)/sizeof(actions[0]) };
        _Static_assert(count==7 && sizeof(kinds)/sizeof(kinds[0])==count &&
            sizeof(names)/sizeof(names[0])==count,"All production primitives must round trip");
        henka_authoring_mesh_counts before[count];
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_create(&controller)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(sandbox3d_authoring_asset_controller_new_asset(
            controller,engine,scene,"production_primitives")==HENKA_SUCCESS);
        for (size_t i=0;i<count;++i)
        {
            size_t index=SIZE_MAX;
            const henka_result create_result =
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
        }
        sandbox3d_authoring_asset_controller_destroy(controller);
    }

    sandbox3d_authoring_asset_ui_destroy(&ui);
    henka_scene_destroy(scene);
    henka_engine_destroy(engine);
}
