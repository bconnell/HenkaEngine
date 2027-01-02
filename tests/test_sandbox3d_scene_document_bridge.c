#include <stdio.h>
#include <stdint.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <process.h>
#include <windows.h>
#elif defined(__linux__)
#include <pthread.h>
#endif

#include <henka/core.h>
#include <henka/authoring_mesh.h>
#include <henka/memory.h>
#include <henka/scene.h>
#include <henka/scene_document.h>

#include "../examples/sandbox3d/scene_document_bridge.h"
#include "../engine/src/core/memory_internal.h"
#include "../engine/src/scene/scene_internal.h"

static bool test_transform_equal(
    const henka_transform* left,
    const henka_transform* right)
{
    return left != NULL && right != NULL &&
        left->position.x == right->position.x &&
        left->position.y == right->position.y &&
        left->position.z == right->position.z &&
        left->rotation.x == right->rotation.x &&
        left->rotation.y == right->rotation.y &&
        left->rotation.z == right->rotation.z &&
        left->rotation.w == right->rotation.w &&
        left->scale.x == right->scale.x &&
        left->scale.y == right->scale.y &&
        left->scale.z == right->scale.z;
}

static bool test_material_scalars_equal(
    const henka_material* left,
    const henka_material* right)
{
    return left != NULL && right != NULL &&
        left->base_color.x == right->base_color.x &&
        left->base_color.y == right->base_color.y &&
        left->base_color.z == right->base_color.z &&
        left->base_color.w == right->base_color.w &&
        left->metallic == right->metallic &&
        left->roughness == right->roughness &&
        left->emissive_color.x == right->emissive_color.x &&
        left->emissive_color.y == right->emissive_color.y &&
        left->emissive_color.z == right->emissive_color.z &&
        left->emissive_strength == right->emissive_strength;
}

/* Reapplying an already-canonical parent link must not invert a rotated
 * parent and round its child's authoritative local pose or consume revision. */
static bool test_same_parent_projection_is_pose_invariant(void)
{
    const size_t baseline = henka_memory_get_allocation_count();
    henka_scene_document* document = NULL;
    sandbox3d_scene_document_bridge* bridge = NULL;
    henka_scene* scene = NULL;
    henka_scene_document_object root_object = henka_scene_document_object_default();
    henka_scene_document_object child_object = henka_scene_document_object_default();
    henka_scene_document_id root_id, child_id;
    henka_entity parent, child, actual_parent;
    henka_transform root_pose = henka_transform_identity();
    henka_transform child_pose = henka_transform_identity();
    henka_transform local_before, local_after, world_before, world_after;
    bool success = false;
    child_pose.position.x = 2.0f;
    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_document_add_object(document, &root_object, &root_id) != HENKA_SUCCESS)
        goto cleanup;
    child_object.parent_id = root_id;
    child_object.transform = child_pose;
    if (henka_scene_document_add_object(document, &child_object, &child_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_create(document, scene, &bridge) != HENKA_SUCCESS)
        goto cleanup;
    parent = henka_scene_create_entity_named(scene, "Parent");
    child = henka_scene_create_entity_named(scene, "Child");
    if (parent == HENKA_INVALID_ENTITY || child == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_transform(scene, child, child_pose) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(scene, child, parent, HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, root_id, parent) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, child_id, child) != HENKA_SUCCESS ||
        henka_scene_get_entity_local_transform(scene, child, &local_before) != HENKA_SUCCESS)
        goto cleanup;
    root_pose.rotation = henka_quat_from_euler(0.0f, HENKA_PI * 0.5f, 0.0f);
    root_pose.scale = (henka_vec3){1.5f, 1.5f, 1.5f};
    if (henka_scene_set_entity_transform(scene, parent, root_pose) != HENKA_SUCCESS ||
        henka_scene_get_entity_world_transform(scene, child, &world_before) != HENKA_SUCCESS)
        goto cleanup;
    const uint64_t revision = henka_scene_get_render_revision(scene);
    for (size_t i = 0U; i < 32U; ++i)
    {
        if (sandbox3d_scene_document_bridge_apply_hierarchy(bridge) != HENKA_SUCCESS ||
            henka_scene_get_entity_parent(scene, child, &actual_parent) != HENKA_SUCCESS ||
            actual_parent != parent ||
            henka_scene_get_entity_local_transform(scene, child, &local_after) != HENKA_SUCCESS ||
            henka_scene_get_entity_world_transform(scene, child, &world_after) != HENKA_SUCCESS ||
            !test_transform_equal(&local_before, &local_after) ||
            !test_transform_equal(&world_before, &world_after) ||
            henka_scene_get_render_revision(scene) != revision)
            goto cleanup;
    }
    success = true;
cleanup:
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(document);
    return success && henka_memory_get_allocation_count() == baseline;
}

static bool test_hierarchy_capacity_failure_is_transactional(void)
{
    henka_scene_document* document = NULL;
    sandbox3d_scene_document_bridge* bridge = NULL;
    henka_scene* scene = NULL;
    henka_scene_document_object root_object =
        henka_scene_document_object_default();
    henka_scene_document_object child_object =
        henka_scene_document_object_default();
    henka_scene_document_id root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity alternate_parent = HENKA_INVALID_ENTITY;
    henka_entity root_entity = HENKA_INVALID_ENTITY;
    henka_entity child_entity = HENKA_INVALID_ENTITY;
    henka_entity root_parent_before = HENKA_INVALID_ENTITY;
    henka_entity child_parent_before = HENKA_INVALID_ENTITY;
    henka_entity root_parent_after = HENKA_INVALID_ENTITY;
    henka_entity child_parent_after = HENKA_INVALID_ENTITY;
    const uint64_t exhausted_revision = UINT64_MAX - UINT64_C(1);
    henka_result result;
    bool success = false;

    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_document_add_object(
            document, &root_object, &root_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    child_object.parent_id = root_id;
    if (henka_scene_document_add_object(
            document, &child_object, &child_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_create(document, scene, &bridge) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    alternate_parent = henka_scene_create_entity_named(scene, "Existing Parent");
    root_entity = henka_scene_create_entity_named(scene, "Hierarchy Root");
    child_entity = henka_scene_create_entity_named(scene, "Hierarchy Child");
    if (alternate_parent == HENKA_INVALID_ENTITY ||
        root_entity == HENKA_INVALID_ENTITY ||
        child_entity == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_parent(
            scene,
            root_entity,
            alternate_parent,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        henka_scene_set_entity_parent(
            scene,
            child_entity,
            alternate_parent,
            HENKA_SCENE_PARENT_KEEP_LOCAL) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(
            bridge, root_id, root_entity) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(
            bridge, child_id, child_entity) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(
            scene, root_entity, &root_parent_before) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(
            scene, child_entity, &child_parent_before) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    scene->render_revision = exhausted_revision;
    scene->content_revision = exhausted_revision;
    if (!henka_scene_has_render_revision_capacity(scene, 1U) ||
        henka_scene_has_render_revision_capacity(scene, 2U))
    {
        goto cleanup;
    }

    result = sandbox3d_scene_document_bridge_apply_hierarchy(bridge);
    if (henka_scene_get_entity_parent(
            scene, root_entity, &root_parent_after) != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(
            scene, child_entity, &child_parent_after) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    success = result == HENKA_ERROR_LIMIT &&
        root_parent_after == root_parent_before &&
        child_parent_after == child_parent_before &&
        scene->render_revision == exhausted_revision &&
        scene->content_revision == exhausted_revision;

cleanup:
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(document);
    return success;
}

#if defined(_WIN32) || defined(__linux__)
typedef struct test_bounded_hierarchy_worker_context
{
    const sandbox3d_scene_document_bridge* bridge;
    henka_result result;
} test_bounded_hierarchy_worker_context;

#if defined(_WIN32)
static unsigned int __stdcall test_bounded_hierarchy_worker(void* context)
#else
static void* test_bounded_hierarchy_worker(void* context)
#endif
{
    test_bounded_hierarchy_worker_context* worker =
        (test_bounded_hierarchy_worker_context*)context;
    worker->result = sandbox3d_scene_document_bridge_apply_hierarchy(
        worker->bridge);
    #if defined(_WIN32)
    return worker->result == HENKA_SUCCESS ? 0U : 1U;
    #else
    return NULL;
    #endif
}

static bool test_hierarchy_apply_with_bounded_stack(void)
{
    henka_scene_document* document = NULL;
    sandbox3d_scene_document_bridge* bridge = NULL;
    henka_scene* scene = NULL;
    henka_scene_document_object root_object =
        henka_scene_document_object_default();
    henka_scene_document_object child_object =
        henka_scene_document_object_default();
    henka_scene_document_id root_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_entity root_entity = HENKA_INVALID_ENTITY;
    henka_entity child_entity = HENKA_INVALID_ENTITY;
    henka_entity child_parent = HENKA_INVALID_ENTITY;
    test_bounded_hierarchy_worker_context worker;
#if defined(_WIN32)
    uintptr_t thread_handle = 0U;
    unsigned int thread_id = 0U;
    unsigned long thread_exit_code = 1UL;
#else
    pthread_t worker_thread;
    pthread_attr_t attributes;
#endif
    bool success = false;

    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_document_add_object(
            document, &root_object, &root_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    child_object.parent_id = root_id;
    if (henka_scene_document_add_object(
            document, &child_object, &child_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_create(document, scene, &bridge) !=
            HENKA_SUCCESS)
    {
        goto cleanup;
    }
    root_entity = henka_scene_create_entity_named(scene, "Bounded Stack Root");
    child_entity = henka_scene_create_entity_named(scene, "Bounded Stack Child");
    if (root_entity == HENKA_INVALID_ENTITY ||
        child_entity == HENKA_INVALID_ENTITY ||
        sandbox3d_scene_document_bridge_bind(
            bridge, root_id, root_entity) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(
            bridge, child_id, child_entity) != HENKA_SUCCESS)
    {
        goto cleanup;
    }

    henka_scene_document_link_info info={0},indexed={0};
    if (henka_scene_document_get_link_info(document,child_id,&info)!=HENKA_SUCCESS ||
        henka_scene_document_get_link_info_at(document,1U,&indexed)!=HENKA_SUCCESS ||
        info.id!=child_id || info.parent_id!=root_id ||
        indexed.id!=info.id || indexed.parent_id!=info.parent_id ||
        info.interaction_enabled || info.has_2d_presentation ||
        info.interaction_proxy_parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID ||
        henka_scene_document_get_link_info_at(document,SIZE_MAX,&info)!=HENKA_ERROR_INVALID_ARGUMENT ||
        info.id!=child_id || info.parent_id!=root_id ||
        henka_scene_document_get_link_info(document,HENKA_INVALID_SCENE_DOCUMENT_ID,&info)!=HENKA_ERROR_INVALID_ARGUMENT ||
        info.id!=child_id || info.parent_id!=root_id)
        goto cleanup;
    worker.bridge = bridge;
    worker.result = HENKA_ERROR_UNKNOWN;
#if defined(_WIN32)
    thread_handle = _beginthreadex(
        NULL,
        64U * 1024U,
        test_bounded_hierarchy_worker,
        &worker,
        STACK_SIZE_PARAM_IS_A_RESERVATION,
        &thread_id);
    if (thread_handle == 0U)
    {
        goto cleanup;
    }
    if (WaitForSingleObject((HANDLE)thread_handle, INFINITE) != WAIT_OBJECT_0 ||
        GetExitCodeThread((HANDLE)thread_handle, &thread_exit_code) == 0U ||
        thread_exit_code != 0UL)
    {
        goto cleanup;
    }
#else
    if (pthread_attr_init(&attributes)!=0) goto cleanup;
    /* Independent Linux red/green worker: former full-object copies
     * overflowed this 32 KiB stack in an ordinary Debug build. */
    int worker_error=pthread_attr_setstacksize(&attributes,32U*1024U);
    if (worker_error==0)
        worker_error=pthread_create(&worker_thread,&attributes,
            test_bounded_hierarchy_worker,&worker);
    (void)pthread_attr_destroy(&attributes);
    if (worker_error!=0 || pthread_join(worker_thread,NULL)!=0) goto cleanup;
#endif
    if (worker.result != HENKA_SUCCESS ||
        henka_scene_get_entity_parent(
            scene, child_entity, &child_parent) != HENKA_SUCCESS ||
        child_parent != root_entity)
    {
        goto cleanup;
    }
    success = true;

cleanup:
#if defined(_WIN32)
    if (thread_handle != 0U)
    {
        CloseHandle((HANDLE)thread_handle);
    }
#endif
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(document);
    return success;
}
#endif

static bool test_renderer_enabled_round_trip(void)
{
    henka_scene_document* document = NULL;
    sandbox3d_scene_document_bridge* bridge = NULL;
    henka_scene* scene = NULL;
    henka_scene_document_object object =
        henka_scene_document_object_default();
    henka_scene_document_object synced_object;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_object_info info;
    henka_entity entity = HENKA_INVALID_ENTITY;
    uint64_t revision_before;
    bool success = false;

    (void)snprintf(object.name, sizeof(object.name), "%s", "Renderer Toggle");
    object.renderer.enabled = false;
    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS ||
        henka_scene_document_add_object(document, &object, &object_id) !=
            HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_create(document, scene, &bridge) !=
            HENKA_SUCCESS ||
        (entity = henka_scene_create_entity_named(scene, "Runtime Toggle")) ==
            HENKA_INVALID_ENTITY ||
        sandbox3d_scene_document_bridge_bind(bridge, object_id, entity) !=
            HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_object(bridge, object_id) !=
            HENKA_SUCCESS ||
        henka_scene_get_entity_info(scene, entity, &info) != HENKA_SUCCESS ||
        info.visible != true ||
        info.renderer_enabled != false ||
        henka_scene_is_entity_visible(scene, entity) != true ||
        henka_scene_is_entity_renderer_enabled(scene, entity) != false)
    {
        goto cleanup;
    }

    revision_before = henka_scene_get_render_revision(scene);
    if (sandbox3d_scene_document_bridge_apply_object(bridge, object_id) !=
            HENKA_SUCCESS ||
        henka_scene_get_render_revision(scene) != revision_before ||
        sandbox3d_scene_document_bridge_sync_object(bridge, object_id) !=
            HENKA_SUCCESS ||
        henka_scene_document_get_object(document, object_id, &synced_object) !=
            HENKA_SUCCESS ||
        synced_object.renderer.enabled != false)
    {
        goto cleanup;
    }

    object.id = object_id;
    object.renderer.enabled = true;
    if (henka_scene_document_set_object(document, &object) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_object(bridge, object_id) !=
            HENKA_SUCCESS ||
        henka_scene_get_entity_info(scene, entity, &info) != HENKA_SUCCESS ||
        info.visible != true ||
        info.renderer_enabled != true ||
        henka_scene_is_entity_renderer_enabled(scene, entity) != true)
    {
        goto cleanup;
    }

    revision_before = henka_scene_get_render_revision(scene);
    if (henka_scene_set_entity_renderer_enabled(scene, entity, false) !=
            HENKA_SUCCESS ||
        henka_scene_get_render_revision(scene) != revision_before + 1U ||
        henka_scene_is_entity_renderer_enabled(scene, entity) != false ||
        henka_scene_is_entity_visible(scene, entity) != true ||
        sandbox3d_scene_document_bridge_sync_object(bridge, object_id) !=
            HENKA_SUCCESS ||
        henka_scene_document_get_object(document, object_id, &synced_object) !=
            HENKA_SUCCESS ||
        synced_object.renderer.enabled != false)
    {
        goto cleanup;
    }

    scene->render_revision = UINT64_MAX;
    scene->content_revision = UINT64_MAX;
    if (henka_scene_set_entity_renderer_enabled(scene, entity, true) !=
            HENKA_ERROR_LIMIT ||
        henka_scene_is_entity_renderer_enabled(scene, entity) != false ||
        henka_scene_is_entity_visible(scene, entity) != true ||
        henka_scene_get_render_revision(scene) != UINT64_MAX)
    {
        goto cleanup;
    }

    success = true;

cleanup:
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(document);
    return success;
}

static bool test_physics2d_document_identity(void)
{
    static henka_world2d world,scratch;
    henka_world2d_config config={{0,0},0.05f,0.5f,0.01f,0.01f,1,8,0};
    henka_scene_document* document=NULL;
    henka_scene* scene=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;
    henka_world2d_scene_link* link=NULL;
    henka_scene_document_object object=henka_scene_document_object_default();
    henka_scene_document_id first,second;
    henka_entity a,b;
    henka_transform transform;
    bool success=false;
#define BRIDGE2D_CHECK(x) do { if (!(x)) { fprintf(stderr,"2D document bridge line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
    memset(&world,0,sizeof(world));
    BRIDGE2D_CHECK(henka_scene_document_create(&document)==HENKA_SUCCESS);
    BRIDGE2D_CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    BRIDGE2D_CHECK(henka_scene_document_add_object(document,&object,&first)==HENKA_SUCCESS);
    object.transform.position.x=4.0f;
    BRIDGE2D_CHECK(henka_scene_document_add_object(document,&object,&second)==HENKA_SUCCESS);
    /* Runtime allocation/binding order intentionally differs from IDs. */
    b=henka_scene_create_entity(scene); a=henka_scene_create_entity(scene);
    BRIDGE2D_CHECK(a!=HENKA_INVALID_ENTITY && b!=HENKA_INVALID_ENTITY);
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_create(document,scene,&bridge)==HENKA_SUCCESS);
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_bind(bridge,second,b)==HENKA_SUCCESS);
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_bind(bridge,first,a)==HENKA_SUCCESS);
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_apply_objects(bridge)==HENKA_SUCCESS);
    world.body_count=2;
    for (size_t i=0U;i<2U;++i)
    {
        henka_world2d_body* body=&world.bodies[i];
        body->id=i ? second : first; body->shape.radius=0.5f;
        body->inverse_mass=body->inverse_inertia=1; body->layer=body->mask=1;
        body->velocity.x=i ? -1.0f : 1.0f;
    }
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_begin_play(bridge)==HENKA_SUCCESS);
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_create_physics2d_link(bridge,&world,&config,&link)==HENKA_ERROR_INVALID_STATE && link==NULL);
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_end_play(bridge)==HENKA_SUCCESS);
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_create_physics2d_link(bridge,&world,&config,&link)==HENKA_SUCCESS);
    BRIDGE2D_CHECK(henka_world2d_scene_is_linked(scene));
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_begin_play(bridge)==HENKA_ERROR_INVALID_STATE);
    BRIDGE2D_CHECK(!sandbox3d_scene_document_bridge_is_play_locked(bridge));
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_unbind(bridge,first)==HENKA_ERROR_INVALID_STATE);
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_get_binding_count(bridge)==2U);
    BRIDGE2D_CHECK(henka_world2d_scene_link_step(link,&world,&scratch,&config)==HENKA_SUCCESS);
    BRIDGE2D_CHECK(henka_scene_get_entity_transform(scene,a,&transform)==HENKA_SUCCESS &&
        transform.position.x>0.04f && transform.position.x<0.06f);
    BRIDGE2D_CHECK(henka_scene_get_entity_transform(scene,b,&transform)==HENKA_SUCCESS &&
        transform.position.x>3.94f && transform.position.x<3.96f);
    BRIDGE2D_CHECK(henka_scene_document_get_object(document,second,&object)==HENKA_SUCCESS && object.transform.position.x==4.0f);
    henka_world2d_scene_link_destroy(link); link=NULL;
    BRIDGE2D_CHECK(!henka_world2d_scene_is_linked(scene));
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_begin_play(bridge)==HENKA_SUCCESS);
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_end_play(bridge)==HENKA_SUCCESS);
    world.bodies[1].id=second+1U;
    BRIDGE2D_CHECK(sandbox3d_scene_document_bridge_create_physics2d_link(bridge,&world,&config,&link)!=HENKA_SUCCESS && link==NULL);
    success=true;
cleanup:
    henka_world2d_scene_link_destroy(link);
    sandbox3d_scene_document_bridge_destroy(bridge);
    if (scene) henka_scene_destroy(scene);
    if (document) henka_scene_document_destroy(document);
#undef BRIDGE2D_CHECK
    return success;
}
static bool test_native_static_mesh_bridge(void)
{
    const char* path="test-bridge-native-triangle-surface.hams";
    henka_authoring_mesh* mesh=NULL;
    henka_scene_document* doc=NULL;
    henka_scene* scene=NULL;
    sandbox3d_scene_document_bridge* bridge=NULL;
    henka_physics_world* world=NULL;
    henka_physics_body_id body=HENKA_INVALID_PHYSICS_BODY_ID,failed=HENKA_INVALID_PHYSICS_BODY_ID;
    const henka_authoring_mesh_desc limits={8,8,2,4};
    const size_t baseline=henka_memory_get_allocation_count();
    henka_scene_document_object object=henka_scene_document_object_default();
    henka_scene_document_id id=0;
    bool owned=false,success=false;
#define STATIC_MESH_CHECK(c) do {if(!(c)){fprintf(stderr,"native mesh bridge line %d: %s\n",__LINE__,#c);goto done_native_mesh;}}while(0)
    STATIC_MESH_CHECK(henka_authoring_mesh_create(&limits,&mesh)==HENKA_SUCCESS);
    for(unsigned i=0;i<2;++i)
    {
        const float lo=i==0?-2.0f:.5f,hi=i==0?-.5f:2.0f;
        const henka_vec3 points[]={{lo,0,-1},{lo,0,1},{hi,0,1},{hi,0,-1}};
        henka_authoring_vertex_id ids[4];henka_authoring_face_id face;
        for(unsigned j=0;j<4;++j)
            STATIC_MESH_CHECK(henka_authoring_mesh_add_vertex(mesh,points[j],(henka_vec2){0,0},0,&ids[j])==HENKA_SUCCESS);
        STATIC_MESH_CHECK(henka_authoring_mesh_add_face(mesh,ids,4,0,false,&face)==HENKA_SUCCESS);
    }
    STATIC_MESH_CHECK(henka_authoring_mesh_save_file_new(mesh,path)==HENKA_SUCCESS);owned=true;
    henka_authoring_mesh_destroy(mesh);mesh=NULL;
    STATIC_MESH_CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS&&henka_scene_create(&scene)==HENKA_SUCCESS);
    object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    (void)snprintf(object.source.path,sizeof object.source.path,"%s",path);
    object.physics.enabled=true;object.physics.shape=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
    object.physics.layer=4;object.physics.mask=8;object.transform.position.y=2;
    STATIC_MESH_CHECK(henka_scene_document_add_object(doc,&object,&id)==HENKA_SUCCESS);
    STATIC_MESH_CHECK(sandbox3d_scene_document_bridge_create(doc,scene,&bridge)==HENKA_SUCCESS);
    STATIC_MESH_CHECK(sandbox3d_scene_document_bridge_set_project_assets(bridge,NULL,".")==HENKA_SUCCESS);
    henka_entity entity=henka_scene_create_entity(scene);
    STATIC_MESH_CHECK(entity!=HENKA_INVALID_ENTITY&&sandbox3d_scene_document_bridge_bind(bridge,id,entity)==HENKA_SUCCESS);
    STATIC_MESH_CHECK(sandbox3d_scene_document_bridge_apply_object(bridge,id)==HENKA_SUCCESS);
    STATIC_MESH_CHECK(henka_physics_world_create(&world)==HENKA_SUCCESS);
    STATIC_MESH_CHECK(sandbox3d_scene_document_bridge_create_native_mesh_body(bridge,id,world,&body)==HENKA_SUCCESS);
    STATIC_MESH_CHECK(henka_physics_world_get_body_count(world)==1);
    henka_physics_body_state state;STATIC_MESH_CHECK(henka_physics_body_get_state(world,body,&state)==HENKA_SUCCESS);
    STATIC_MESH_CHECK(state.collider.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH&&state.collider.layer==4&&state.collider.mask==8&&state.collider.data.triangle_mesh.vertex_count==8&&state.collider.data.triangle_mesh.index_count==12);
    const henka_scene_document_object original=object;
    STATIC_MESH_CHECK(henka_scene_document_get_object(doc,id,&object)==HENKA_SUCCESS);
    memcpy(object.source.native_metadata_path,"test-missing-material.native-settings",sizeof("test-missing-material.native-settings"));
    STATIC_MESH_CHECK(henka_scene_document_set_object(doc,&object)==HENKA_SUCCESS);
    STATIC_MESH_CHECK(sandbox3d_scene_document_bridge_apply_object(bridge,id)!=HENKA_SUCCESS);
    STATIC_MESH_CHECK(sandbox3d_scene_document_bridge_create_native_mesh_body(bridge,id,world,&failed)!=HENKA_SUCCESS&&failed==HENKA_INVALID_PHYSICS_BODY_ID);
    STATIC_MESH_CHECK(henka_physics_world_get_body_count(world)==1);
    object=original;object.id=id;
    STATIC_MESH_CHECK(henka_scene_document_set_object(doc,&object)==HENKA_SUCCESS);
    STATIC_MESH_CHECK(remove(path)==0);owned=false; /* body owns its copied topology */
    STATIC_MESH_CHECK(sandbox3d_scene_document_bridge_create_native_mesh_body(bridge,id,world,&failed)!=HENKA_SUCCESS&&failed==HENKA_INVALID_PHYSICS_BODY_ID);
    STATIC_MESH_CHECK(henka_physics_world_get_body_count(world)==1);
    for(int i=-1;i<=1;++i)
    {
        henka_physics_raycast_hit hit={0};
        STATIC_MESH_CHECK(henka_physics_world_raycast(world,(henka_ray){{(float)i,4,0},{0,-1,0}},4,4,&hit)==HENKA_SUCCESS);
        STATIC_MESH_CHECK(i==0?!hit.hit:hit.hit&&hit.body==body&&hit.point.y==2.0f);
    }
    success=true;
done_native_mesh:
    henka_physics_world_destroy(world);
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_scene_destroy(scene);henka_scene_document_destroy(doc);
    henka_authoring_mesh_destroy(mesh);if(owned)(void)remove(path);
    return success&&henka_memory_get_allocation_count()==baseline;
#undef STATIC_MESH_CHECK
}
int main(void)
{
    if (!test_same_parent_projection_is_pose_invariant())
    {
        fprintf(stderr, "unchanged parent link rounded the authoritative local pose or revision\n");
        return 1;
    }
    if (!test_physics2d_document_identity()) return 1;
    if (!test_native_static_mesh_bridge()) return 1;
    henka_scene_document* document = NULL;
    sandbox3d_scene_document_bridge* bridge = NULL;
    henka_scene* scene = NULL;
    henka_scene_document_object object = henka_scene_document_object_default();
    henka_scene_document_object child_object = henka_scene_document_object_default();
    henka_scene_document_object unbound_object = henka_scene_document_object_default();
    henka_scene_document_object applied_object;
    henka_physics_body_desc body_desc;
    henka_scene_object_info previous_info;
    henka_scene_object_info object_info;
    henka_interaction_desc interaction;
    henka_interaction_desc previous_interaction;
    henka_material material;
    henka_material previous_material;
    henka_material valid_runtime_material;
    char previous_name[HENKA_SCENE_DOCUMENT_MAX_NAME_BYTES];
    char previous_prompt[HENKA_SCENE_DOCUMENT_MAX_PROMPT_BYTES];
    henka_entity entity = HENKA_INVALID_ENTITY;
    henka_entity child_entity = HENKA_INVALID_ENTITY;
    henka_entity helper = HENKA_INVALID_ENTITY;
    henka_entity parent_entity = HENKA_INVALID_ENTITY;
    henka_scene_document_id object_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id child_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_scene_document_id unbound_id = HENKA_INVALID_SCENE_DOCUMENT_ID;
    henka_camera authored_camera;
    henka_camera loaded_camera;
    henka_camera unchanged_camera;
    uint64_t revision_before;
    int exit_code = 1;

    if (!test_hierarchy_capacity_failure_is_transactional())
    {
        fprintf(stderr, "hierarchy capacity transaction test failed\n");
        return 1;
    }
#if defined(_WIN32) || defined(__linux__)
    if (!test_hierarchy_apply_with_bounded_stack())
    {
        fprintf(stderr, "hierarchy apply exceeded the bounded worker stack\n");
        return 1;
    }
#endif
    if (!test_renderer_enabled_round_trip())
    {
        fprintf(stderr, "renderer enabled round-trip test failed\n");
        return 1;
    }

    if (henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_create(&scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    (void)snprintf(object.name, sizeof(object.name), "%s", "Bridge Object");
    object.transform.position = (henka_vec3){2.0f, 3.0f, 4.0f};
    object.interaction.enabled = true;
    object.interaction.max_distance = 5.0f;
    (void)snprintf(object.interaction.prompt, sizeof(object.interaction.prompt), "%s", "Use bridge");
    object.physics.enabled = true;
    object.physics.body_type = HENKA_PHYSICS_BODY_DYNAMIC;
    object.physics.shape = HENKA_PHYSICS_SHAPE_BOX;
    object.physics.box_half_extents = (henka_vec3){1.0f, 2.0f, 3.0f};
    object.physics.mass = 4.0f;
    object.physics.is_trigger = true;
    (void)snprintf(child_object.name, sizeof(child_object.name), "%s", "Bridge Child");
    child_object.transform.position = (henka_vec3){8.0f, 3.0f, 4.0f};
    if (henka_scene_document_add_object(document, &object, &object_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    child_object.parent_id = object_id;
    authored_camera = henka_camera_create_perspective(
        55.0f * HENKA_DEG_TO_RAD,
        4.0f / 3.0f,
        0.2f,
        500.0f);
    authored_camera.position = (henka_vec3){4.0f, 5.0f, 6.0f};
    authored_camera.yaw_radians = -0.4f;
    authored_camera.pitch_radians = 0.15f;
    if (henka_scene_document_add_object(document, &child_object, &child_id) != HENKA_SUCCESS ||
        henka_scene_document_set_camera(document, &authored_camera) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_create(document, scene, &bridge) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    entity = henka_scene_create_entity_named(scene, "Runtime Object");
    child_entity = henka_scene_create_entity_named(scene, "Runtime Child");
    helper = henka_scene_create_entity(scene);
    if (entity == HENKA_INVALID_ENTITY || child_entity == HENKA_INVALID_ENTITY ||
        helper == HENKA_INVALID_ENTITY ||
        henka_scene_set_entity_flags(scene, helper, HENKA_SCENE_ENTITY_FLAG_HELPER) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, object_id, helper) == HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, object_id, entity) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, child_id, child_entity) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_get_binding_count(bridge) != 2U ||
        henka_scene_document_add_object(
            document, &unbound_object, &unbound_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_validate(bridge) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_scene_document_remove_object(document, unbound_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_validate(bridge) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, object_id, entity) == HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_object(bridge, object_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_object(bridge, child_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_hierarchy(bridge) != HENKA_SUCCESS ||
        strcmp(henka_scene_get_entity_name(scene, entity), "Bridge Object") != 0 ||
        henka_scene_get_entity_transform(scene, entity, &object.transform) != HENKA_SUCCESS ||
        object.transform.position.x != 2.0f ||
        henka_scene_get_entity_parent(scene, child_entity, &parent_entity) != HENKA_SUCCESS ||
        parent_entity != entity ||
        henka_scene_get_entity_local_transform(scene, child_entity, &object.transform) != HENKA_SUCCESS ||
        object.transform.position.x != 6.0f ||
        sandbox3d_scene_document_bridge_make_physics_body_desc(
            bridge, object_id, &body_desc) != HENKA_SUCCESS ||
        body_desc.linked_entity != entity ||
        body_desc.collider.shape != HENKA_PHYSICS_SHAPE_BOX ||
        body_desc.collider.is_trigger != true ||
        body_desc.collider.data.box.half_extents.y != 2.0f)
    {
        goto cleanup;
    }
    revision_before = henka_scene_get_render_revision(scene);
    if (sandbox3d_scene_document_bridge_apply_object(bridge, object_id) != HENKA_SUCCESS ||
        henka_scene_get_render_revision(scene) != revision_before)
    {
        goto cleanup;
    }
    if (sandbox3d_scene_document_bridge_apply_camera(bridge) != HENKA_SUCCESS ||
        henka_scene_get_camera(scene, &loaded_camera) != HENKA_SUCCESS ||
        loaded_camera.position.x != authored_camera.position.x ||
        loaded_camera.position.y != authored_camera.position.y ||
        loaded_camera.yaw_radians != authored_camera.yaw_radians ||
        loaded_camera.pitch_radians != authored_camera.pitch_radians ||
        loaded_camera.projection_mode != authored_camera.projection_mode)
    {
        goto cleanup;
    }
    authored_camera.position = (henka_vec3){-7.0f, 8.0f, 9.0f};
    authored_camera.roll_radians = 0.2f;
    if (henka_scene_set_camera(scene, &authored_camera) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_sync_camera(bridge) != HENKA_SUCCESS ||
        henka_scene_document_get_camera(document, &loaded_camera) != HENKA_SUCCESS ||
        loaded_camera.position.z != authored_camera.position.z ||
        loaded_camera.roll_radians != authored_camera.roll_radians)
    {
        goto cleanup;
    }
    if (henka_scene_document_clear_camera(document) != HENKA_SUCCESS ||
        henka_scene_get_camera(scene, &unchanged_camera) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_camera(bridge) != HENKA_SUCCESS ||
        henka_scene_get_camera(scene, &loaded_camera) != HENKA_SUCCESS ||
        loaded_camera.position.x != unchanged_camera.position.x ||
        loaded_camera.position.y != unchanged_camera.position.y ||
        loaded_camera.position.z != unchanged_camera.position.z)
    {
        goto cleanup;
    }
    if (henka_scene_set_entity_parent(
            scene,
            child_entity,
            HENKA_INVALID_ENTITY,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_sync_object(bridge, child_id) != HENKA_SUCCESS ||
        henka_scene_document_get_object(document, child_id, &applied_object) != HENKA_SUCCESS ||
        applied_object.parent_id != HENKA_INVALID_SCENE_DOCUMENT_ID ||
        henka_scene_set_entity_parent(
            scene,
            child_entity,
            entity,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_sync_object(bridge, child_id) != HENKA_SUCCESS ||
        henka_scene_document_get_object(document, child_id, &applied_object) != HENKA_SUCCESS ||
        applied_object.parent_id != object_id ||
        henka_scene_set_entity_parent(
            scene,
            child_entity,
            helper,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_sync_object(bridge, child_id) != HENKA_ERROR_INVALID_ARGUMENT ||
        henka_scene_document_get_object(document, child_id, &applied_object) != HENKA_SUCCESS ||
        applied_object.parent_id != object_id ||
        henka_scene_set_entity_parent(
            scene,
            child_entity,
            entity,
            HENKA_SCENE_PARENT_KEEP_WORLD) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_sync_object(bridge, child_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (sandbox3d_scene_document_bridge_begin_play(bridge) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_camera(bridge) != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_scene_document_bridge_sync_camera(bridge) != HENKA_ERROR_INVALID_ARGUMENT ||
        sandbox3d_scene_document_bridge_end_play(bridge) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    if (henka_scene_set_entity_transform(
            scene,
            entity,
            (henka_transform){{9.0f, 8.0f, 7.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f}}) != HENKA_SUCCESS ||
        henka_scene_set_entity_visible(scene, entity, false) != HENKA_SUCCESS ||
        henka_scene_set_entity_interaction(
            scene,
            entity,
            &(henka_interaction_desc){false, 1.0f, "Changed"}) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_sync_object(bridge, object_id) != HENKA_SUCCESS ||
        henka_scene_document_get_object(document, object_id, &object) != HENKA_SUCCESS ||
        object.transform.position.x != 9.0f || object.visible ||
        object.interaction.enabled || object.interaction.max_distance != 1.0f ||
        strcmp(object.interaction.prompt, "Changed") != 0)
    {
        goto cleanup;
    }
    if (sandbox3d_scene_document_bridge_unbind(bridge, object_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_hierarchy(bridge) == HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_bind(bridge, object_id, entity) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_hierarchy(bridge) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_unbind(bridge, child_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    valid_runtime_material = henka_material_default();
    valid_runtime_material.shader = (henka_shader*)(uintptr_t)1U;
    if (henka_scene_set_entity_material(
            scene,
            entity,
            valid_runtime_material) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    applied_object = object;
    if (henka_scene_get_entity_info(scene, entity, &previous_info) != HENKA_SUCCESS ||
        henka_scene_get_entity_interaction(scene, entity, &previous_interaction) != HENKA_SUCCESS ||
        henka_scene_get_entity_material(scene, entity, &previous_material) != HENKA_SUCCESS ||
        snprintf(
            previous_name,
            sizeof(previous_name),
            "%s",
            previous_info.name == NULL ? "" : previous_info.name) < 0 ||
        snprintf(
            previous_prompt,
            sizeof(previous_prompt),
            "%s",
            previous_interaction.prompt == NULL ? "" : previous_interaction.prompt) < 0)
    {
        goto cleanup;
    }
    object = applied_object;
    (void)snprintf(object.name, sizeof(object.name), "%s", "Rejected renderer state");
    object.visible = !previous_info.visible;
    object.transform.position.x += 3.0f;
    object.renderer.material_override = true;
    object.renderer.base_color = (henka_vec4){0.22f, 0.33f, 0.44f, 1.0f};
    object.renderer.metallic = 0.65f;
    object.renderer.roughness = 0.25f;
    object.renderer.emissive = (henka_vec3){0.04f, 0.08f, 0.12f};
    object.renderer.emissive_strength = 1.5f;
    if (henka_scene_document_set_object(document, &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const uint64_t render_revision_before = scene->render_revision;
        const uint64_t content_revision_before = scene->content_revision;
        henka_result apply_result;
        henka_result info_result;
        henka_result interaction_result;
        henka_result material_result;
        bool name_same;
        bool visible_same;
        bool transform_same;
        bool interaction_same;
        bool material_same;

        scene->render_revision = UINT64_MAX - 2U;
        scene->content_revision = UINT64_MAX - 2U;
        apply_result = sandbox3d_scene_document_bridge_apply_object(bridge, object_id);
        /* Read the destination after the rejected call.  Name updates do not
         * consume render revision capacity, so pre-call snapshots alone do
         * not prove that a failed transaction left the complete state intact. */
        info_result = henka_scene_get_entity_info(scene, entity, &object_info);
        interaction_result = henka_scene_get_entity_interaction(scene, entity, &interaction);
        material_result = henka_scene_get_entity_material(scene, entity, &material);
        name_same = info_result == HENKA_SUCCESS &&
            strcmp(object_info.name == NULL ? "" : object_info.name, previous_name) == 0;
        visible_same = info_result == HENKA_SUCCESS &&
            object_info.visible == previous_info.visible;
        transform_same = info_result == HENKA_SUCCESS &&
            test_transform_equal(&object_info.transform, &previous_info.transform);
        interaction_same = interaction_result == HENKA_SUCCESS &&
            interaction.enabled == previous_interaction.enabled &&
            interaction.max_distance == previous_interaction.max_distance &&
            strcmp(interaction.prompt == NULL ? "" : interaction.prompt, previous_prompt) == 0;
        material_same = material_result == HENKA_SUCCESS &&
            test_material_scalars_equal(&material, &previous_material);
        if (apply_result != HENKA_ERROR_LIMIT ||
            scene->render_revision != UINT64_MAX - 2U ||
            scene->content_revision != UINT64_MAX - 2U ||
            !name_same || !visible_same ||
            !transform_same || !interaction_same || !material_same ||
            henka_scene_document_set_object(document, &applied_object) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        scene->render_revision = render_revision_before;
        scene->content_revision = content_revision_before;
    }
    object = applied_object;
    (void)snprintf(object.name, sizeof(object.name), "%s", "Allocation Failure");
    object.transform.position.x += 1.0f;
    object.interaction.enabled = !object.interaction.enabled;
    object.interaction.max_distance = 7.0f;
    (void)snprintf(
        object.interaction.prompt,
        sizeof(object.interaction.prompt),
        "%s",
        "Allocation Failure Prompt");
    object.renderer.material_override = true;
    object.renderer.base_color = (henka_vec4){0.31f, 0.42f, 0.53f, 1.0f};
    object.renderer.metallic = 0.35f;
    object.renderer.roughness = 0.45f;
    object.renderer.emissive = (henka_vec3){0.02f, 0.03f, 0.04f};
    object.renderer.emissive_strength = 0.25f;
    if (henka_scene_document_set_object(document, &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const uint64_t render_revision_before = scene->render_revision;
        const uint64_t content_revision_before = scene->content_revision;
        const size_t allocations_before = henka_memory_get_allocation_count();
        henka_result apply_result;

        /* The first text allocation may succeed, but the later prompt
         * allocation must fail without exposing the earlier name change. */
        henka_memory_test_fail_after(1U);
        apply_result = sandbox3d_scene_document_bridge_apply_object(bridge, object_id);
        henka_memory_test_disable_failures();
        if (apply_result != HENKA_ERROR_OUT_OF_MEMORY ||
            scene->render_revision != render_revision_before ||
            scene->content_revision != content_revision_before ||
            henka_memory_get_allocation_count() != allocations_before ||
            henka_scene_get_entity_info(scene, entity, &object_info) != HENKA_SUCCESS ||
            strcmp(object_info.name == NULL ? "" : object_info.name, previous_name) != 0 ||
            test_transform_equal(&object_info.transform, &previous_info.transform) == false ||
            henka_scene_get_entity_interaction(scene, entity, &interaction) != HENKA_SUCCESS ||
            interaction.enabled != previous_interaction.enabled ||
            interaction.max_distance != previous_interaction.max_distance ||
            strcmp(interaction.prompt == NULL ? "" : interaction.prompt, previous_prompt) != 0 ||
            henka_scene_get_entity_material(scene, entity, &material) != HENKA_SUCCESS ||
            !test_material_scalars_equal(&material, &previous_material) ||
            henka_scene_document_set_object(document, &applied_object) != HENKA_SUCCESS)
        {
            goto cleanup;
        }
    }
    object = applied_object;
    object.transform.rotation = (henka_quat){0.0f, 1.0f, 0.0f, 1.0f};
    if (henka_scene_document_set_object(document, &object) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    {
        const uint64_t first_revision = scene->render_revision;
        henka_scene_object_info normalized_info;
        if (sandbox3d_scene_document_bridge_apply_object(bridge, object_id) != HENKA_SUCCESS ||
            henka_scene_get_render_revision(scene) == first_revision ||
            henka_scene_get_entity_info(scene, entity, &normalized_info) != HENKA_SUCCESS ||
            normalized_info.transform.rotation.y < 0.7070f ||
            normalized_info.transform.rotation.y > 0.7072f ||
            normalized_info.transform.rotation.w < 0.7070f ||
            normalized_info.transform.rotation.w > 0.7072f)
        {
            goto cleanup;
        }
        {
            const uint64_t second_revision = henka_scene_get_render_revision(scene);
            if (sandbox3d_scene_document_bridge_apply_object(bridge, object_id) != HENKA_SUCCESS ||
                henka_scene_get_render_revision(scene) != second_revision)
            {
                goto cleanup;
            }
        }
    }
    if (henka_scene_document_set_object(document, &applied_object) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_apply_object(bridge, object_id) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    henka_scene_destroy_entity(scene, child_entity);
    child_entity = HENKA_INVALID_ENTITY;
    henka_scene_destroy_entity(scene, entity);
    entity = HENKA_INVALID_ENTITY;
    if (sandbox3d_scene_document_bridge_get_entity(bridge, object_id, &entity) == HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_unbind(bridge, object_id) != HENKA_SUCCESS ||
        sandbox3d_scene_document_bridge_get_binding_count(bridge) != 0U)
    {
        goto cleanup;
    }
    exit_code = 0;

cleanup:
    sandbox3d_scene_document_bridge_destroy(bridge);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(document);
    return exit_code;
}
