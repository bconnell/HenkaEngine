#include <henka/henka.h>
#include <henka/scene_behavior_runtime.h>
#include <henka/script_state.h>
#include <stdio.h>
#include <string.h>

static FILE* external_fixture_open_read(const char* path)
{
#if defined(_MSC_VER)
    FILE* file = NULL;
    return fopen_s(&file, path, "rb") == 0 ? file : NULL;
#else
    return fopen(path, "rb");
#endif
}

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"standalone interaction line %d: %s\n",__LINE__,#x); goto cleanup; } } while(0)

int external_native_interaction_workflow(bool resume)
{
    henka_scene_document *doc=NULL;
    henka_scene *scene=NULL;
    henka_scene_behavior_runtime *runtime=NULL;
    henka_script_host *host=NULL;
    henka_script_state_store *store=NULL;
    henka_scene_document_object actor=henka_scene_document_object_default(),target=henka_scene_document_object_default();
    henka_scene_document_id actor_id=0,target_id=0;
    henka_entity actor_entity=0,target_entity=0,hit=0;
    const henka_bounds bounds={{0,0,0},{.25f,.25f,.25f}};
    const henka_ray ray={{0,0,0},{0,0,1}};
    henka_script_behavior_batch_report report={0};
    henka_script_state_value value={0};
    bool present=false,success=false;
    size_t baseline=henka_memory_get_allocation_count();
    /* Only the explicit test mode in a fresh owned fixture may write. */
    {
        FILE* receipt=external_fixture_open_read("henka-interaction-fixture.owner");
        char marker[32]={0};
        bool owned=false;
        if(receipt!=NULL) {
            size_t count=fread(marker,1,sizeof(marker)-1,receipt);
            owned=count==strlen("HENKA-INTERACTION-FIXTURE-1")&&strcmp(marker,"HENKA-INTERACTION-FIXTURE-1")==0;
            fclose(receipt);
        }
        CHECK(owned);
    }
    CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    if(!resume)
    {
        FILE* prior=external_fixture_open_read("chapter.hscene");
        if(prior!=NULL) { fclose(prior); fprintf(stderr,"Refusing existing chapter fixture.\n"); goto cleanup; }
        prior=external_fixture_open_read("save.state");
        if(prior!=NULL) { fclose(prior); fprintf(stderr,"Refusing existing state fixture.\n"); goto cleanup; }
        snprintf(actor.name,sizeof(actor.name),"Player");
        snprintf(target.name,sizeof(target.name),"Counter");
        actor.source.kind=target.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
        actor.source.primitive=target.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
        actor.source.primitive_dimensions=target.source.primitive_dimensions=(henka_vec3){.5f,.5f,.5f};
        target.transform.position.z=2;
        target.interaction.enabled=true;
        target.interaction.max_distance=3;
        snprintf(target.interaction.prompt,sizeof(target.interaction.prompt),"Inspect counter");
        target.behavior_count=1;
        target.behaviors[0]=henka_scene_document_behavior_default();
        target.behaviors[0].id=10;
        target.behaviors[0].language=HENKA_SCRIPT_LANGUAGE_LUA;
        snprintf(target.behaviors[0].asset_path,sizeof(target.behaviors[0].asset_path),"assets/scripts/native-interact.lua");
        CHECK(henka_scene_document_add_object(doc,&actor,&actor_id)==HENKA_SUCCESS);
        CHECK(henka_scene_document_add_object(doc,&target,&target_id)==HENKA_SUCCESS);
        CHECK(henka_scene_document_save_file(doc,".","chapter.hscene")==HENKA_SUCCESS);
    }
    else CHECK(henka_scene_document_load_file(doc,".","chapter.hscene")==HENKA_SUCCESS);
    CHECK(henka_scene_document_get_object_count(doc)==2);
    CHECK(henka_scene_document_get_object_at(doc,0,&actor)==HENKA_SUCCESS);
    CHECK(henka_scene_document_get_object_at(doc,1,&target)==HENKA_SUCCESS);
    actor_id=actor.id;target_id=target.id;
    CHECK(actor_id!=target_id&&actor_id!=0&&target_id!=0);
    CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    CHECK((actor_entity=henka_scene_create_entity_named(scene,actor.name))!=0);
    CHECK((target_entity=henka_scene_create_entity_named(scene,target.name))!=0);
    CHECK(henka_scene_set_entity_transform(scene,actor_entity,actor.transform)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_transform(scene,target_entity,target.transform)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_local_bounds(scene,actor_entity,bounds)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_local_bounds(scene,target_entity,bounds)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_interaction(scene,target_entity,&(henka_interaction_desc){target.interaction.enabled,target.interaction.max_distance,target.interaction.prompt})==HENKA_SUCCESS);
    CHECK(henka_script_state_store_create(&store)==HENKA_SUCCESS);
    if(resume) CHECK(henka_script_state_store_load_file(store,".","save.state")==HENKA_SUCCESS);
    CHECK(henka_script_host_create(&host)==HENKA_SUCCESS);
    CHECK(henka_script_host_bind_api(host,HENKA_SCRIPT_API_STATE_GET_I32,&(size_t){0})==HENKA_SUCCESS);
    CHECK(henka_script_host_bind_api(host,HENKA_SCRIPT_API_STATE_SET_I32,&(size_t){0})==HENKA_SUCCESS);
    CHECK(henka_script_host_set_state_store(host,store)==HENKA_SUCCESS);
    CHECK(henka_scene_behavior_runtime_create_with_host(doc,".",128,host,&runtime)==HENKA_SUCCESS);
    CHECK(henka_scene_behavior_runtime_dispatch(runtime,HENKA_SCRIPT_LIFECYCLE_CREATE,0,1,&report)==HENKA_SUCCESS);
    CHECK(henka_scene_behavior_runtime_dispatch(runtime,HENKA_SCRIPT_LIFECYCLE_START,0,1,&report)==HENKA_SUCCESS);
    CHECK(henka_scene_query_interaction(scene,ray,actor_entity,(henka_vec3){0,0,-5},&hit)==HENKA_INTERACTION_RESULT_OUT_OF_RANGE&&hit==0);
    CHECK(henka_script_state_store_get(store,(henka_script_state_identity){target_id,10},201,&value,&present)==HENKA_SUCCESS);
    CHECK(resume?(present&&value.as.i32==1):!present);
    CHECK(henka_scene_query_interaction(scene,ray,actor_entity,actor.transform.position,&hit)==HENKA_INTERACTION_RESULT_AVAILABLE&&hit==target_entity);
    CHECK(henka_scene_behavior_runtime_dispatch_signal_for_entity(runtime,target_id,HENKA_SCRIPT_LIFECYCLE_INTERACT,0,2,0,actor_id,actor_id,HENKA_INTERACTION_RESULT_AVAILABLE,&report)==HENKA_SUCCESS);
    CHECK(henka_script_state_store_get(store,(henka_script_state_identity){target_id,10},201,&value,&present)==HENKA_SUCCESS&&present&&value.as.i32==(resume?2:1));
    CHECK(henka_script_state_store_get(store,(henka_script_state_identity){target_id,10},203,&value,&present)==HENKA_SUCCESS&&present&&value.as.i32==(int32_t)actor_id);
    CHECK(henka_script_state_store_save_file(store,".","save.state")==HENKA_SUCCESS);
    success=true;
cleanup:
    henka_scene_behavior_runtime_destroy(runtime);
    henka_script_host_destroy(host);
    henka_script_state_store_destroy(store);
    henka_scene_destroy(scene);
    henka_scene_document_destroy(doc);
    if(henka_memory_get_allocation_count()!=baseline) return 2;
    if(success) printf("PUBLIC STANDALONE STATE %s PASS, count %d\n",resume?"RESUME":"CREATE",resume?2:1);
    return success?0:1;
}
