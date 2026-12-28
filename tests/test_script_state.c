#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <henka/memory.h>
#include <henka/script_state.h>
#include <henka/persistence.h>

#include "../engine/src/core/memory_internal.h"

static const henka_script_state_identity identity_a = {11U, 101U};
static const henka_script_state_identity identity_b = {12U, 102U};

static int test_script_state_make_directory(const char* path)
{
#ifdef _WIN32
    return _mkdir(path);
#else
    return mkdir(path, 0777);
#endif
}

static int test_script_state_remove_directory(const char* path)
{
#ifdef _WIN32
    return _rmdir(path);
#else
    return rmdir(path);
#endif
}

static void test_typed_values_and_capacity(void)
{
    henka_script_state_store* store = NULL;
    henka_script_state_value value;
    bool present = false;
    size_t index;

    assert(henka_script_state_store_create(&store) == HENKA_SUCCESS);
    assert(henka_script_state_store_set(
               store,
               identity_a,
               1U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_I32,
                   {.i32 = -7}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_set(
               store,
               identity_a,
               2U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_BOOL,
                   {.boolean = true}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_set(
               store,
               identity_b,
               3U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_FLOAT32,
                   {.f32 = 2.5F}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_set(
               store,
               identity_b,
               4U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_VEC3,
                   {.vec3 = {1.0F, 2.0F, 3.0F}}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_get_count(store) == 4U);
    assert(henka_script_state_store_get(store, identity_a, 1U, &value, &present) == HENKA_SUCCESS);
    assert(present && value.type == HENKA_SCRIPT_STATE_VALUE_I32 && value.as.i32 == -7);
    assert(henka_script_state_store_get(store, identity_a, 99U, &value, &present) == HENKA_SUCCESS);
    assert(!present);
    assert(henka_script_state_store_set(
               store,
               identity_a,
               1U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_I32,
                   {.i32 = 8}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_get_count(store) == 4U);
    assert(henka_script_state_store_remove(store, identity_b, 3U) == HENKA_SUCCESS);
    assert(henka_script_state_store_get_count(store) == 3U);

    henka_script_state_store_clear(store);
    for (index = 0U; index < HENKA_SCRIPT_STATE_MAX_VALUES; ++index)
    {
        assert(henka_script_state_store_set(
                   store,
                   (henka_script_state_identity){index + 1U, 1U},
                   (uint32_t)(index + 1U),
                   (henka_script_state_value){
                       HENKA_SCRIPT_STATE_VALUE_I32,
                       {.i32 = (int32_t)index}}) == HENKA_SUCCESS);
    }
    assert(henka_script_state_store_set(
               store,
               (henka_script_state_identity){UINT64_C(9000), 1U},
               9000U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_I32,
                   {.i32 = 1}}) == HENKA_ERROR_LIMIT);
    henka_script_state_store_destroy(store);
}

/* A pre-existing sibling is not owned by this writer. */
static void test_first_save_does_not_overwrite_foreign_temp(void)
{
    const char* root = "build/test_tmp/script_state";
    const char* name = "owned_save.hstate";
    char sibling[512];
    const char* shared_sibling = "build/test_tmp/script_state/owned_save.hstate.henka-tmp";
    const char sentinel[] = "independent file";
    char actual[sizeof(sentinel)] = {0};
    FILE* file = NULL;
    henka_script_state_store* store = NULL;
    assert(henka_path_ensure_parent_directory("build/test_tmp/script_state/owned_save.hstate") == HENKA_SUCCESS);
#ifdef _WIN32
    (void)snprintf(sibling, sizeof(sibling), "%s/%s.tmp.%lu.%lu.1",
        root, name, (unsigned long)GetCurrentProcessId(), (unsigned long)GetCurrentThreadId());
    assert(fopen_s(&file, sibling, "wbx") == 0);
#else
    (void)snprintf(sibling, sizeof(sibling), "%s/%s.tmp.%ld.1", root, name, (long)getpid());
    file = fopen(sibling, "wbx");
#endif
    assert(file != NULL);
    assert(fwrite(sentinel, 1U, sizeof(sentinel), file) == sizeof(sentinel));
    assert(fclose(file) == 0);
#ifdef _WIN32
    assert(fopen_s(&file, shared_sibling, "wbx") == 0);
#else
    file = fopen(shared_sibling, "wbx");
#endif
    assert(file != NULL);
    assert(fwrite(sentinel, 1U, sizeof(sentinel), file) == sizeof(sentinel));
    assert(fclose(file) == 0);
    assert(henka_script_state_store_create(&store) == HENKA_SUCCESS);
    assert(henka_script_state_store_save_file(store, root, name) == HENKA_SUCCESS);
#ifdef _WIN32
    assert(fopen_s(&file, shared_sibling, "rb") == 0);
#else
    file = fopen(shared_sibling, "rb");
#endif
    assert(file != NULL);
    assert(fread(actual, 1U, sizeof(actual), file) == sizeof(actual));
    assert(fclose(file) == 0);
    assert(memcmp(actual, sentinel, sizeof(actual)) == 0);
    assert(remove(shared_sibling) == 0);
#ifdef _WIN32
    assert(fopen_s(&file, sibling, "rb") == 0);
#else
    file = fopen(sibling, "rb");
#endif
    assert(file != NULL);
    assert(fread(actual, 1U, sizeof(actual), file) == sizeof(actual));
    assert(fclose(file) == 0);
    assert(memcmp(actual, sentinel, sizeof(actual)) == 0);
    assert(remove(sibling) == 0);
    assert(remove("build/test_tmp/script_state/owned_save.hstate") == 0);
    henka_script_state_store_destroy(store);
}

static void test_transactional_file_round_trip(void)
{
    const char* root = "build/test_tmp/script_state";
    const char* relative_path = "roundtrip.hstate";
    const char* blocked_temporary_path =
        "build/test_tmp/script_state/roundtrip.hstate.henka-tmp";
    henka_script_state_store* source = NULL;
    henka_script_state_store* loaded = NULL;
    henka_script_state_value value;
    bool present = false;

    assert(henka_script_state_store_create(&source) == HENKA_SUCCESS);
    assert(henka_script_state_store_create(&loaded) == HENKA_SUCCESS);
    assert(henka_script_state_store_set(
               source,
               identity_a,
               7U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_VEC3,
                   {.vec3 = {4.0F, 5.0F, 6.0F}}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_set(
               source,
               identity_b,
               8U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_BOOL,
                   {.boolean = true}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_save_file(source, root, relative_path) == HENKA_SUCCESS);
    (void)test_script_state_remove_directory(blocked_temporary_path);
    assert(test_script_state_make_directory(blocked_temporary_path) == 0 ||
        errno == EEXIST);
    assert(henka_script_state_store_save_file(source, root, relative_path) == HENKA_SUCCESS);
    assert(henka_script_state_store_set(
               loaded,
               (henka_script_state_identity){99U, 99U},
               99U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_I32,
                   {.i32 = 123}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_load_file(loaded, root, relative_path) == HENKA_SUCCESS);
    assert(henka_script_state_store_get_count(loaded) == 2U);
    assert(henka_script_state_store_get(loaded, identity_a, 7U, &value, &present) == HENKA_SUCCESS);
    assert(present && value.type == HENKA_SCRIPT_STATE_VALUE_VEC3);
    assert(value.as.vec3.x == 4.0F && value.as.vec3.y == 5.0F && value.as.vec3.z == 6.0F);
    assert(henka_script_state_store_get(loaded, identity_b, 8U, &value, &present) == HENKA_SUCCESS);
    assert(present && value.type == HENKA_SCRIPT_STATE_VALUE_BOOL && value.as.boolean);
    henka_script_state_store_destroy(loaded);
    henka_script_state_store_destroy(source);
    (void)remove("build/test_tmp/script_state/roundtrip.hstate");
    assert(test_script_state_remove_directory(blocked_temporary_path) == 0);
}

static void test_clone_is_independent(void)
{
    henka_script_state_store* source = NULL;
    henka_script_state_store* clone = NULL;
    henka_script_state_value value;
    bool present = false;

    assert(henka_script_state_store_create(&source) == HENKA_SUCCESS);
    assert(henka_script_state_store_set(
               source,
               identity_a,
               21U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_I32,
                   {.i32 = 17}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_clone(source, &clone) == HENKA_SUCCESS);
    assert(clone != NULL);
    assert(henka_script_state_store_set(
               clone,
               identity_a,
               21U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_I32,
                   {.i32 = 29}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_get(
               source, identity_a, 21U, &value, &present) == HENKA_SUCCESS);
    assert(present && value.as.i32 == 17);
    assert(henka_script_state_store_get(
               clone, identity_a, 21U, &value, &present) == HENKA_SUCCESS);
    assert(present && value.as.i32 == 29);
    henka_script_state_store_destroy(clone);
    henka_script_state_store_destroy(source);
}

static void test_invalid_values_and_load_retention(void)
{
    henka_script_state_store* store = NULL;
    henka_script_state_value value;
    bool present = false;
    FILE* file;

    assert(henka_script_state_store_create(&store) == HENKA_SUCCESS);
    assert(henka_script_state_store_set(
               store,
               identity_a,
               1U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_I32,
                   {.i32 = 55}}) == HENKA_SUCCESS);
    assert(henka_script_state_store_set(
               store,
               identity_a,
               2U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_FLOAT32,
                   {.f32 = NAN}}) == HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_script_state_store_set(
               store,
               (henka_script_state_identity){0U, 1U},
               3U,
               (henka_script_state_value){
                   HENKA_SCRIPT_STATE_VALUE_I32,
                   {.i32 = 1}}) == HENKA_ERROR_INVALID_ARGUMENT);

#if defined(_MSC_VER)
    assert(fopen_s(
               &file,
               "build/test_tmp/script_state/malformed.hstate",
               "wb") == 0);
#else
    file = fopen("build/test_tmp/script_state/malformed.hstate", "wb");
#endif
    assert(file != NULL);
    (void)fwrite("HKS", 1U, 3U, file);
    assert(fclose(file) == 0);
    assert(henka_script_state_store_load_file(
               store,
               "build/test_tmp/script_state",
               "malformed.hstate") != HENKA_SUCCESS);
    assert(henka_script_state_store_get(
               store, identity_a, 1U, &value, &present) == HENKA_SUCCESS);
    assert(present && value.type == HENKA_SCRIPT_STATE_VALUE_I32 && value.as.i32 == 55);
    (void)remove("build/test_tmp/script_state/malformed.hstate");
    henka_script_state_store_destroy(store);
}

static void test_script_state_propagates_path_errors(void)
{
    henka_script_state_store* store = NULL;
    henka_result result;

    assert(henka_script_state_store_create(&store) == HENKA_SUCCESS);

    henka_memory_test_fail_after(0U);
    result = henka_script_state_store_save_file(
        store, ".", "test_tmp/script_state_save_path_error.hstate");
    henka_memory_test_disable_failures();
    assert(result == HENKA_ERROR_OUT_OF_MEMORY);

    henka_memory_test_fail_after(0U);
    result = henka_script_state_store_load_file(
        store, ".", "test_tmp/script_state_load_path_error.hstate");
    henka_memory_test_disable_failures();
    assert(result == HENKA_ERROR_OUT_OF_MEMORY);

    henka_script_state_store_destroy(store);
}

static FILE* checkpoint_test_open(const char* path,const char* mode)
{
    FILE* file=NULL;
#ifdef _WIN32
    if (fopen_s(&file,path,mode)!=0) return NULL;
#else
    file=fopen(path,mode);
#endif
    return file;
}

static size_t checkpoint_test_read(const char* path,unsigned char* bytes,size_t capacity)
{
    FILE* file=checkpoint_test_open(path,"rb");
    assert(file);
    const size_t size=fread(bytes,1U,capacity,file);
    assert(fgetc(file)==EOF && !ferror(file));
    assert(fclose(file)==0);
    return size;
}

static void checkpoint_test_write(const char* path,const unsigned char* bytes,size_t size)
{
    FILE* file=checkpoint_test_open(path,"wb");
    assert(file);
    assert(fwrite(bytes,1U,size,file)==size);
    assert(fclose(file)==0);
}

static void test_restart_checkpoint(void)
{
    char root[128], path[192], saves[160], other_path[192];
#ifdef _WIN32
    const unsigned long pid = (unsigned long)GetCurrentProcessId();
#else
    const unsigned long pid = (unsigned long)getpid();
#endif
    assert(snprintf(root,sizeof(root),"restart-checkpoint-%lu",pid)>0);
    assert(test_script_state_make_directory(root)==0);
    assert(snprintf(path,sizeof(path),"%s/saves/chapter.save",root)>0);
    assert(snprintf(saves,sizeof(saves),"%s/saves",root)>0);
    assert(snprintf(other_path,sizeof(other_path),"%s/saves/home.save",root)>0);
    henka_script_state_store *source=NULL,*loaded=NULL;
    const henka_script_state_identity id={UINT64_MAX,UINT64_MAX-1U};
    const henka_script_state_value checkout={HENKA_SCRIPT_STATE_VALUE_I32,{.i32=17}};
    const henka_script_state_value sentinel={HENKA_SCRIPT_STATE_VALUE_I32,{.i32=91}};
    henka_script_state_value value={0};
    bool present=true;
    assert(henka_script_state_store_create(&source)==HENKA_SUCCESS);
    assert(henka_script_state_store_create(&loaded)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(source,id,1U,checkout)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(loaded,id,1U,sentinel)==HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_load(loaded,root,"chapter","shop-project","scenes/shop.hscene",&present)==HENKA_SUCCESS && !present);
    assert(henka_script_state_store_get(loaded,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==91);
    assert(henka_script_state_checkpoint_save(source,root,"chapter","shop-project","scenes/shop.hscene")==HENKA_SUCCESS);
    /* Distinct slots can retain equal scene-local object/behavior identities,
     * without merging the source values. */
    assert(henka_script_state_checkpoint_save(loaded,root,"home","shop-project","scenes/home.hscene")==HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_load(loaded,root,"home","shop-project","scenes/home.hscene",&present)==HENKA_SUCCESS && present);
    assert(henka_script_state_store_get(loaded,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==91);
    assert(henka_script_state_checkpoint_load(loaded,root,"chapter","fake-project","scenes/shop.hscene",&present)!=HENKA_SUCCESS && !present);
    assert(henka_script_state_checkpoint_load(loaded,root,"chapter","shop-project","scenes/home.hscene",&present)!=HENKA_SUCCESS && !present);
    assert(henka_script_state_store_get(loaded,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==91);
    assert(henka_script_state_checkpoint_save(loaded,root,"chapter","fake-project","scenes/shop.hscene")!=HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_save(loaded,root,"chapter","shop-project","scenes/home.hscene")!=HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_load(loaded,root,"chapter","shop-project","scenes/shop.hscene",&present)==HENKA_SUCCESS && present);
    assert(henka_script_state_store_get(loaded,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==17);
    assert(henka_script_state_store_set(source,id,1U,sentinel)==HENKA_SUCCESS);
    unsigned char before[HENKA_SCRIPT_STATE_MAX_FILE_BYTES], after[HENKA_SCRIPT_STATE_MAX_FILE_BYTES];
    const size_t before_size=checkpoint_test_read(path,before,sizeof(before));
    assert(before_size>64U);
    assert(henka_script_state_checkpoint_save(source,root,"chapter","Shop-project","scenes/shop.hscene")==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_script_state_checkpoint_save(source,root,"chapter","shop-project","scenes/../shop.hscene")==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_script_state_checkpoint_save(source,root,"chapter","shop-project","scenes\\shop.hscene")==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_script_state_checkpoint_save(source,root,"../chapter","shop-project","scenes/shop.hscene")==HENKA_ERROR_INVALID_ARGUMENT);
    assert(checkpoint_test_read(path,after,sizeof(after))==before_size && memcmp(before,after,before_size)==0);
    /* Every owned allocation boundary until first successful replacement must
     * leave old bytes. This traverses identity, path, parse and temp creation. */
    bool saved=false;
    for (size_t i=0U;i<64U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=henka_script_state_checkpoint_save(source,root,"chapter","shop-project","scenes/shop.hscene");
        henka_memory_test_disable_failures();
        if (result==HENKA_SUCCESS) { saved=true; break; }
        assert(result==HENKA_ERROR_OUT_OF_MEMORY);
        assert(checkpoint_test_read(path,after,sizeof(after))==before_size && memcmp(before,after,before_size)==0);
    }
    assert(saved);
    henka_script_state_store_destroy(loaded); loaded=NULL;
    assert(henka_script_state_store_create(&loaded)==HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_load(loaded,root,"chapter","shop-project","scenes/shop.hscene",&present)==HENKA_SUCCESS && present);
    assert(henka_script_state_store_get(loaded,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==91);
    const size_t size=checkpoint_test_read(path,before,sizeof(before));
    assert(size>64U && size<=sizeof(before)/2U);
    /* Failure must not replace an existing store or publish presence. */
    assert(henka_script_state_store_set(loaded,id,1U,checkout)==HENKA_SUCCESS);
    bool loaded_ok=false;
    for (size_t i=0U;i<64U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=henka_script_state_checkpoint_load(loaded,root,"chapter","shop-project","scenes/shop.hscene",&present);
        henka_memory_test_disable_failures();
        if (result==HENKA_SUCCESS) { assert(present); loaded_ok=true; break; }
        assert(result==HENKA_ERROR_OUT_OF_MEMORY && !present);
        assert(henka_script_state_store_get(loaded,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==17);
    }
    assert(loaded_ok);
    assert(henka_script_state_store_set(loaded,id,1U,checkout)==HENKA_SUCCESS);
    const size_t offsets[]={0U,4U,8U,12U,16U,20U,24U,size-16U};
    for (size_t i=0U;i<sizeof(offsets)/sizeof(offsets[0]);++i)
    {
        memcpy(after,before,size); after[offsets[i]]^=1U;
        checkpoint_test_write(path,after,size);
        assert(henka_script_state_checkpoint_load(loaded,root,"chapter","shop-project","scenes/shop.hscene",&present)!=HENKA_SUCCESS && !present);
        assert(henka_script_state_checkpoint_save(source,root,"chapter","shop-project","scenes/shop.hscene")!=HENKA_SUCCESS);
        assert(henka_script_state_store_get(loaded,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==17);
        assert(checkpoint_test_read(path,before+size,sizeof(before)-size)==size);
        assert(memcmp(before+size,after,size)==0);
    }
    checkpoint_test_write(path,before,size-1U);
    assert(henka_script_state_checkpoint_load(loaded,root,"chapter","shop-project","scenes/shop.hscene",&present)!=HENKA_SUCCESS && !present);
    memcpy(after,before,size); after[size]=0U;
    checkpoint_test_write(path,after,size+1U);
    assert(henka_script_state_checkpoint_load(loaded,root,"chapter","shop-project","scenes/shop.hscene",&present)!=HENKA_SUCCESS && !present);
    checkpoint_test_write(path,before,size);
#ifdef _WIN32
    HANDLE lock=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    assert(lock!=INVALID_HANDLE_VALUE);
    assert(henka_script_state_checkpoint_save(loaded,root,"chapter","shop-project","scenes/shop.hscene")!=HENKA_SUCCESS);
    assert(CloseHandle(lock)!=0);
#else
    /* Real OS write denial when unprivileged; root cannot simulate it with chmod. */
    if (geteuid()!=0)
    {
        assert(chmod(saves,0500)==0);
        assert(henka_script_state_checkpoint_save(loaded,root,"chapter","shop-project","scenes/shop.hscene")!=HENKA_SUCCESS);
        assert(chmod(saves,0700)==0);
    }
#endif
    assert(checkpoint_test_read(path,after,sizeof(after))==size && memcmp(before,after,size)==0);
    /* Copying an otherwise valid checkpoint into another logical scene slot
     * cannot make it the recipient's state, even when the local IDs match. */
    checkpoint_test_write(other_path,before,size);
    assert(henka_script_state_checkpoint_load(loaded,root,"home","shop-project","scenes/home.hscene",&present)!=HENKA_SUCCESS && !present);
    assert(henka_script_state_checkpoint_save(loaded,root,"home","shop-project","scenes/home.hscene")!=HENKA_SUCCESS);
#ifndef _WIN32
    assert(remove(other_path)==0);
    assert(symlink("chapter.save",other_path)==0);
    assert(henka_script_state_checkpoint_load(loaded,root,"home","shop-project","scenes/shop.hscene",&present)!=HENKA_SUCCESS && !present);
    assert(henka_script_state_checkpoint_save(loaded,root,"home","shop-project","scenes/shop.hscene")!=HENKA_SUCCESS);
#endif
    assert(remove(other_path)==0);
    assert(remove(path)==0);
    assert(test_script_state_remove_directory(saves)==0);
    assert(test_script_state_remove_directory(root)==0);
    henka_script_state_store_destroy(source);
    henka_script_state_store_destroy(loaded);
}

int main(void)
{
    const size_t allocations_before = henka_memory_get_allocation_count();
    test_typed_values_and_capacity();
    test_first_save_does_not_overwrite_foreign_temp();
    test_transactional_file_round_trip();
    test_clone_is_independent();
    test_invalid_values_and_load_retention();
    test_script_state_propagates_path_errors();
    test_restart_checkpoint();
    assert(henka_memory_get_allocation_count() == allocations_before);
    puts("henka_script_state_tests: PASS");
    return 0;
}
