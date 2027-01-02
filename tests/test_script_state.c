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

static uint32_t checkpoint_test_u32(const unsigned char* bytes)
{
    return (uint32_t)bytes[0]|((uint32_t)bytes[1]<<8U)|((uint32_t)bytes[2]<<16U)|((uint32_t)bytes[3]<<24U);
}

static void checkpoint_test_set_u32(unsigned char* bytes,uint32_t value)
{
    for (unsigned i=0U;i<4U;++i) bytes[i]=(unsigned char)(value>>(8U*i));
}

static void checkpoint_test_crc_v2(unsigned char* bytes,size_t size)
{
    uint32_t crc=UINT32_MAX;
    for (size_t i=32U;i<size;++i)
    {
        crc^=bytes[i];
        for (unsigned j=0U;j<8U;++j) crc=(crc>>1U)^((crc&1U)?UINT32_C(0xedb88320):0U);
    }
    checkpoint_test_set_u32(bytes+28U,~crc);
}

static void test_multi_scene_progress(void)
{
    char root[128], path[192], second[192], saves[160], legacy[192];
#ifdef _WIN32
    const unsigned long pid=(unsigned long)GetCurrentProcessId();
#else
    const unsigned long pid=(unsigned long)getpid();
#endif
    assert(snprintf(root,sizeof(root),"multi-scene-checkpoint-%lu",pid)>0);
    assert(test_script_state_make_directory(root)==0);
    assert(snprintf(path,sizeof(path),"%s/saves/chapter.save",root)>0);
    assert(snprintf(second,sizeof(second),"%s/saves/second.save",root)>0);
    assert(snprintf(legacy,sizeof(legacy),"%s/saves/legacy.save",root)>0);
    assert(snprintf(saves,sizeof(saves),"%s/saves",root)>0);
    henka_script_progress *progress=NULL,*loaded=NULL,*reverse=NULL,*single_scene_limit_progress=NULL;
    henka_script_state_store *shop=NULL,*home=NULL,*copy=NULL,*reverse_shop=NULL;
    const henka_script_state_identity id={UINT64_MAX,UINT64_MAX-1U};
    const henka_script_state_value checkout={HENKA_SCRIPT_STATE_VALUE_I32,{.i32=17}};
    const henka_script_state_value arrival={HENKA_SCRIPT_STATE_VALUE_I32,{.i32=91}};
    henka_script_state_value value={0};
    bool present=true;
    assert(henka_script_progress_create(2U,&progress)==HENKA_SUCCESS);
    assert(henka_script_progress_create(2U,&loaded)==HENKA_SUCCESS);
    assert(henka_script_progress_create(2U,&reverse)==HENKA_SUCCESS);
    assert(henka_script_progress_create(1U,&single_scene_limit_progress)==HENKA_SUCCESS);
    henka_script_progress* invalid=NULL;
    assert(henka_script_progress_create(0U,&invalid)==HENKA_ERROR_INVALID_ARGUMENT && !invalid);
    assert(henka_script_state_store_create(&shop)==HENKA_SUCCESS);
    assert(henka_script_state_store_create(&home)==HENKA_SUCCESS);
    assert(henka_script_state_store_create(&reverse_shop)==HENKA_SUCCESS);
    const henka_script_state_value checked={HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=true}};
    assert(henka_script_state_store_set(shop,id,1U,checkout)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(shop,id,2U,checked)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(reverse_shop,id,2U,checked)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(reverse_shop,id,1U,checkout)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(home,id,1U,arrival)==HENKA_SUCCESS);
    assert(henka_script_progress_get_scene_count(progress)==0U && !henka_script_progress_get_active_scene(progress));
    assert(henka_script_progress_set_active_scene(progress,"scenes/shop.hscene")!=HENKA_SUCCESS);
    assert(henka_script_progress_put_scene(progress,"scenes/shop.hscene",shop)==HENKA_SUCCESS);
    assert(henka_script_progress_set_active_scene(progress,"scenes/shop.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_put_scene(progress,"scenes/home.hscene",home)==HENKA_SUCCESS);
    assert(!strcmp(henka_script_progress_get_scene_at(progress,0U),"scenes/home.hscene"));
    assert(!strcmp(henka_script_progress_get_scene_at(progress,1U),"scenes/shop.hscene"));
    assert(!henka_script_progress_get_scene_at(progress,2U));
    assert(henka_script_progress_put_scene(progress,"scenes/../shop.hscene",shop)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_script_progress_put_scene(progress,"scenes\\shop.hscene",shop)==HENKA_ERROR_INVALID_ARGUMENT);
#ifdef _WIN32
    assert(henka_script_progress_put_scene(progress,"scenes/SHOP.hscene",shop)==HENKA_ERROR_INVALID_ARGUMENT);
#endif
    assert(!strcmp(henka_script_progress_get_active_scene(progress),"scenes/shop.hscene"));
    assert(henka_script_progress_put_scene(progress,"scenes/other.hscene",shop)==HENKA_ERROR_LIMIT);
    assert(henka_script_progress_set_active_scene(progress,"scenes/home.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_clone_scene(progress,"scenes/shop.hscene",&copy,&present)==HENKA_SUCCESS && present && copy);
    assert(henka_script_state_store_get(copy,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==17);
    assert(henka_script_state_store_set(copy,id,1U,arrival)==HENKA_SUCCESS);
    henka_script_state_store_destroy(copy); copy=NULL;
    assert(henka_script_progress_clone_scene(progress,"scenes/shop.hscene",&copy,&present)==HENKA_SUCCESS && present);
    assert(henka_script_state_store_get(copy,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==17);
    henka_script_state_store_destroy(copy); copy=NULL;
    assert(henka_script_progress_clone_scene(progress,"scenes/missing.hscene",&copy,&present)==HENKA_SUCCESS && !present && !copy);
    /* Preallocated snapshot replacement is the no-allocation commit seam
     * for a future host after successful destructive source retirement. */
    henka_memory_test_fail_after(0U);
    assert(henka_script_progress_replace_existing_scene(progress,"scenes/shop.hscene",home)==HENKA_SUCCESS);
    assert(henka_script_progress_replace_existing_scene(progress,"scenes/missing.hscene",home)!=HENKA_SUCCESS);
    henka_memory_test_disable_failures();
    assert(henka_script_progress_clone_scene(progress,"scenes/shop.hscene",&copy,&present)==HENKA_SUCCESS && present);
    assert(henka_script_state_store_get(copy,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==91);
    henka_script_state_store_destroy(copy);copy=NULL;
    henka_memory_test_fail_after(0U);
    assert(henka_script_progress_replace_existing_scene(progress,"scenes/shop.hscene",shop)==HENKA_SUCCESS);
    henka_memory_test_disable_failures();
    assert(henka_script_progress_get_scene_count(progress)==2U && !strcmp(henka_script_progress_get_active_scene(progress),"scenes/home.hscene"));
    assert(henka_script_progress_load(loaded,root,"chapter","shop-project",NULL,&present)==HENKA_SUCCESS && !present);
    assert(henka_script_progress_save(progress,root,"chapter","shop-project",NULL)==HENKA_SUCCESS);
    assert(henka_script_progress_load(loaded,root,"chapter","shop-project",NULL,&present)==HENKA_SUCCESS && present);
    assert(henka_script_progress_get_scene_count(loaded)==2U && !strcmp(henka_script_progress_get_active_scene(loaded),"scenes/home.hscene"));
    assert(henka_script_progress_clone_scene(loaded,"scenes/home.hscene",&copy,&present)==HENKA_SUCCESS && present);
    assert(henka_script_state_store_get(copy,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==91);
    henka_script_state_store_destroy(copy); copy=NULL;
    assert(henka_script_progress_clone_scene(loaded,"scenes/shop.hscene",&copy,&present)==HENKA_SUCCESS && present);
    assert(henka_script_state_store_get(copy,id,1U,&value,&present)==HENKA_SUCCESS && present && value.as.i32==17);
    henka_script_state_store_destroy(copy); copy=NULL;
    assert(henka_script_progress_put_scene(reverse,"scenes/home.hscene",home)==HENKA_SUCCESS);
    assert(henka_script_progress_put_scene(reverse,"scenes/shop.hscene",reverse_shop)==HENKA_SUCCESS);
    assert(henka_script_progress_set_active_scene(reverse,"scenes/home.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_save(reverse,root,"second","shop-project",NULL)==HENKA_SUCCESS);
    unsigned char first_bytes[2048],other_bytes[2048];
    size_t size=checkpoint_test_read(path,first_bytes,sizeof(first_bytes));
    assert(checkpoint_test_read(second,other_bytes,sizeof(other_bytes))==size && !memcmp(first_bytes,other_bytes,size));
    assert(henka_script_progress_load(loaded,root,"chapter","fake-project",NULL,&present)!=HENKA_SUCCESS && !present);
    assert(henka_script_progress_save(reverse,root,"chapter","fake-project",NULL)!=HENKA_SUCCESS);
    assert(checkpoint_test_read(path,other_bytes,sizeof(other_bytes))==size && !memcmp(first_bytes,other_bytes,size));
    /* Saving an incomplete collection over an existing slot cannot silently
     * discard the previously saved home snapshot. */
    assert(henka_script_progress_put_scene(single_scene_limit_progress,"scenes/shop.hscene",shop)==HENKA_SUCCESS);
    assert(henka_script_progress_set_active_scene(single_scene_limit_progress,"scenes/shop.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_save(single_scene_limit_progress,root,"chapter","shop-project",NULL)!=HENKA_SUCCESS);
    henka_script_progress* subset=NULL;
    assert(henka_script_progress_create(2U,&subset)==HENKA_SUCCESS);
    assert(henka_script_progress_put_scene(subset,"scenes/shop.hscene",shop)==HENKA_SUCCESS);
    assert(henka_script_progress_set_active_scene(subset,"scenes/shop.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_save(subset,root,"chapter","shop-project",NULL)==HENKA_ERROR_INVALID_STATE);
    henka_script_progress_destroy(subset);
    assert(henka_script_progress_load(single_scene_limit_progress,root,"chapter","shop-project",NULL,&present)==HENKA_ERROR_LIMIT && !present);
    assert(henka_script_progress_get_scene_count(single_scene_limit_progress)==1U && !strcmp(henka_script_progress_get_active_scene(single_scene_limit_progress),"scenes/shop.hscene"));
    assert(checkpoint_test_read(path,other_bytes,sizeof(other_bytes))==size && !memcmp(first_bytes,other_bytes,size));
    /* A validated active scene change must not commit under OOM. */
    assert(henka_script_progress_set_active_scene(loaded,"scenes/shop.hscene")==HENKA_SUCCESS);
    bool restored=false;
    for (size_t i=0U;i<128U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=henka_script_progress_load(loaded,root,"chapter","shop-project",NULL,&present);
        henka_memory_test_disable_failures();
        if (result==HENKA_SUCCESS) { assert(present); restored=true; break; }
        assert(result==HENKA_ERROR_OUT_OF_MEMORY && !present);
        assert(!strcmp(henka_script_progress_get_active_scene(loaded),"scenes/shop.hscene"));
    }
    assert(restored && !strcmp(henka_script_progress_get_active_scene(loaded),"scenes/home.hscene"));
    assert(henka_script_progress_set_active_scene(progress,"scenes/shop.hscene")==HENKA_SUCCESS);
    bool saved=false;
    for (size_t i=0U;i<128U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=henka_script_progress_save(progress,root,"chapter","shop-project",NULL);
        henka_memory_test_disable_failures();
        if (result==HENKA_SUCCESS) { saved=true; break; }
        assert(result==HENKA_ERROR_OUT_OF_MEMORY);
        assert(checkpoint_test_read(path,other_bytes,sizeof(other_bytes))==size && !memcmp(first_bytes,other_bytes,size));
    }
    assert(saved);
    assert(henka_script_progress_set_active_scene(progress,"scenes/home.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_save(progress,root,"chapter","shop-project",NULL)==HENKA_SUCCESS);
    assert(checkpoint_test_read(path,other_bytes,sizeof(other_bytes))==size && !memcmp(first_bytes,other_bytes,size));
    /* Independently repair CRC after structural changes, so validation must
     * reject the graph of scene identities, not merely the checksum. */
    const uint32_t project_length=checkpoint_test_u32(first_bytes+8U);
    const uint32_t active_length=checkpoint_test_u32(first_bytes+12U);
    const size_t first_entry=32U+project_length+active_length;
    const uint32_t first_path_length=checkpoint_test_u32(first_bytes+first_entry);
    const uint32_t first_payload_length=checkpoint_test_u32(first_bytes+first_entry+4U);
    const size_t second_entry=first_entry+8U+first_path_length+first_payload_length;
    const uint32_t second_path_length=checkpoint_test_u32(first_bytes+second_entry);
    assert(first_path_length==second_path_length && first_path_length==active_length && second_entry<size);
    for (unsigned defect=0U;defect<8U;++defect)
    {
        memcpy(other_bytes,first_bytes,size);
        if (defect==0U) memcpy(other_bytes+second_entry+8U,other_bytes+first_entry+8U,first_path_length); /* duplicate */
        if (defect==1U) memcpy(other_bytes+32U+project_length,"scenes/none.hscene",active_length); /* absent active */
        if (defect==2U) other_bytes[second_entry+8U+6U]='\\'; /* alias separator */
        if (defect==3U) other_bytes[second_entry+8U]=0U; /* embedded NUL */
        if (defect==4U)
        {
            memcpy(other_bytes+first_entry+8U,first_bytes+second_entry+8U,second_path_length);
            memcpy(other_bytes+second_entry+8U,first_bytes+first_entry+8U,first_path_length); /* noncanonical order */
        }
        if (defect==5U)
        {
            const size_t records=second_entry+8U+second_path_length+16U;
            unsigned char swap[40];
            memcpy(swap,other_bytes+records,40U);
            memcpy(other_bytes+records,other_bytes+records+40U,40U);
            memcpy(other_bytes+records+40U,swap,40U); /* HKS1 order */
        }
        if (defect==6U) other_bytes[second_entry+8U+second_path_length+16U]^=1U; /* accidental body corruption */
        if (defect==7U)
        {
            const size_t records=second_entry+8U+second_path_length+16U;
            memcpy(other_bytes+records+40U,other_bytes+records,40U); /* duplicate HKS1 state identity */
        }
        if (defect!=6U) checkpoint_test_crc_v2(other_bytes,size);
        checkpoint_test_write(path,other_bytes,size);
        assert(henka_script_progress_load(loaded,root,"chapter","shop-project",NULL,&present)!=HENKA_SUCCESS && !present);
        assert(henka_script_progress_save(progress,root,"chapter","shop-project",NULL)!=HENKA_SUCCESS);
        assert(!strcmp(henka_script_progress_get_active_scene(loaded),"scenes/home.hscene"));
        unsigned char retained[2048];
        assert(checkpoint_test_read(path,retained,sizeof(retained))==size && !memcmp(retained,other_bytes,size));
    }
    checkpoint_test_write(path,first_bytes,size-1U);
    assert(henka_script_progress_load(loaded,root,"chapter","shop-project",NULL,&present)!=HENKA_SUCCESS && !present);
    assert(henka_script_progress_save(progress,root,"chapter","shop-project",NULL)!=HENKA_SUCCESS);
    memcpy(other_bytes,first_bytes,size); other_bytes[size]=0U;
    checkpoint_test_write(path,other_bytes,size+1U);
    assert(henka_script_progress_load(loaded,root,"chapter","shop-project",NULL,&present)!=HENKA_SUCCESS && !present);
    checkpoint_test_write(path,first_bytes,size);
#ifdef _WIN32
    HANDLE multi_lock=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    assert(multi_lock!=INVALID_HANDLE_VALUE);
    assert(henka_script_progress_save(progress,root,"chapter","shop-project",NULL)!=HENKA_SUCCESS);
    assert(CloseHandle(multi_lock)!=0);
#else
    if (geteuid()!=0)
    {
        assert(chmod(saves,0500)==0);
        assert(henka_script_progress_save(progress,root,"chapter","shop-project",NULL)!=HENKA_SUCCESS);
        assert(chmod(saves,0700)==0);
    }
#endif
    assert(checkpoint_test_read(path,other_bytes,sizeof(other_bytes))==size && !memcmp(first_bytes,other_bytes,size));
    assert(henka_script_state_checkpoint_load(shop,root,"chapter","shop-project","scenes/shop.hscene",&present)!=HENKA_SUCCESS && !present);
    assert(henka_script_state_checkpoint_save(shop,root,"chapter","shop-project","scenes/shop.hscene")!=HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_save(shop,root,"legacy","shop-project","scenes/shop.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_load(loaded,root,"legacy","shop-project",NULL,&present)!=HENKA_SUCCESS && !present);
    assert(henka_script_progress_load(loaded,root,"legacy","shop-project","scenes/home.hscene",&present)!=HENKA_SUCCESS && !present);
    assert(henka_script_progress_save(progress,root,"legacy","shop-project",NULL)!=HENKA_SUCCESS);
    assert(henka_script_progress_save(progress,root,"legacy","shop-project","scenes/home.hscene")!=HENKA_SUCCESS);
    assert(henka_script_progress_load(loaded,root,"legacy","shop-project","scenes/shop.hscene",&present)==HENKA_SUCCESS && present);
    assert(henka_script_progress_get_scene_count(loaded)==1U && !strcmp(henka_script_progress_get_active_scene(loaded),"scenes/shop.hscene"));
    assert(henka_script_state_checkpoint_load(shop,root,"legacy","shop-project","scenes/shop.hscene",&present)==HENKA_SUCCESS && present);
    assert(henka_script_progress_put_scene(loaded,"scenes/home.hscene",home)==HENKA_SUCCESS);
    assert(henka_script_progress_set_active_scene(loaded,"scenes/home.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_save(loaded,root,"legacy","shop-project","scenes/shop.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_load(loaded,root,"legacy","shop-project",NULL,&present)==HENKA_SUCCESS && present);
    assert(!strcmp(henka_script_progress_get_active_scene(loaded),"scenes/home.hscene"));
    assert(henka_script_state_checkpoint_load(shop,root,"legacy","shop-project","scenes/shop.hscene",&present)!=HENKA_SUCCESS && !present);
    assert(remove(path)==0 && remove(second)==0 && remove(legacy)==0);
    assert(test_script_state_remove_directory(saves)==0 && test_script_state_remove_directory(root)==0);
    henka_script_progress_destroy(progress);henka_script_progress_destroy(loaded);henka_script_progress_destroy(reverse);
    henka_script_progress_destroy(single_scene_limit_progress);
    henka_script_state_store_destroy(shop);henka_script_state_store_destroy(home);henka_script_state_store_destroy(reverse_shop);
}

static void test_multi_scene_streaming_limit(void)
{
    char root[128],path[192],impossible[192],saves[160];
#ifdef _WIN32
    const unsigned long pid=(unsigned long)GetCurrentProcessId();
#else
    const unsigned long pid=(unsigned long)getpid();
#endif
    assert(snprintf(root,sizeof(root),"multi-stream-%lu",pid)>0);
    assert(test_script_state_make_directory(root)==0);
    assert(snprintf(path,sizeof(path),"%s/saves/large.save",root)>0);
    assert(snprintf(impossible,sizeof(impossible),"%s/saves/impossible.save",root)>0);
    assert(snprintf(saves,sizeof(saves),"%s/saves",root)>0);
    henka_script_progress *source=NULL,*loaded=NULL,*wide=NULL;
    henka_script_state_store *store=NULL,*witness=NULL;
    assert(henka_script_progress_create(4U,&source)==HENKA_SUCCESS);
    assert(henka_script_progress_create(4U,&loaded)==HENKA_SUCCESS);
    assert(henka_script_state_store_create(&store)==HENKA_SUCCESS);
    for (uint32_t i=1U;i<=HENKA_SCRIPT_STATE_MAX_VALUES;++i)
        assert(henka_script_state_store_set(store,identity_a,i,
            (henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=(int32_t)i}})==HENKA_SUCCESS);
    for (unsigned i=0U;i<4U;++i)
    {
        char scene[64];
        assert(snprintf(scene,sizeof(scene),"scenes/chapter-%u.hscene",i)>0);
        assert(henka_script_progress_put_scene(source,scene,store)==HENKA_SUCCESS);
    }
    assert(henka_script_progress_set_active_scene(source,"scenes/chapter-3.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_save(source,root,"large","shop-project",NULL)==HENKA_SUCCESS);
    FILE* file=checkpoint_test_open(path,"rb");
    assert(file && fseek(file,0L,SEEK_END)==0 && ftell(file)>(long)HENKA_SCRIPT_STATE_MAX_FILE_BYTES);
    assert(fseek(file,0L,SEEK_SET)==0);
    unsigned char header[32];
    assert(fread(header,1U,sizeof(header),file)==sizeof(header) && fclose(file)==0);
    /* File is larger than the old HCP1 limit, yet no individual allocation
     * may be larger than the existing per-scene codec budget. */
    bool present=false;
    henka_memory_test_fail_larger_than(HENKA_SCRIPT_STATE_MAX_FILE_BYTES);
    assert(henka_script_progress_load(loaded,root,"large","shop-project",NULL,&present)==HENKA_SUCCESS && present);
    assert(henka_script_progress_save(loaded,root,"large","shop-project",NULL)==HENKA_SUCCESS);
    henka_memory_test_disable_failures();
    assert(henka_script_progress_get_scene_count(loaded)==4U &&
        !strcmp(henka_script_progress_get_active_scene(loaded),"scenes/chapter-3.hscene"));
    assert(henka_script_progress_clone_scene(loaded,"scenes/chapter-0.hscene",&witness,&present)==HENKA_SUCCESS && present);
    assert(henka_script_state_store_get_count(witness)==HENKA_SCRIPT_STATE_MAX_VALUES);
    henka_script_state_store_destroy(witness);
    /* A malicious declared million scenes must not preallocate by its count.
     * Header claims plausible body length, but no body bytes actually exist. */
    checkpoint_test_set_u32(header+16U,1000000U);
    checkpoint_test_set_u32(header+20U,25000100U);
    checkpoint_test_set_u32(header+24U,0U);
    checkpoint_test_write(impossible,header,sizeof(header));
    henka_memory_test_fail_larger_than(HENKA_SCRIPT_STATE_MAX_FILE_BYTES);
    assert(henka_script_progress_create(1000000U,&wide)==HENKA_SUCCESS);
    assert(henka_script_progress_load(wide,root,"impossible","shop-project",NULL,&present)==HENKA_ERROR_INVALID_ARGUMENT && !present);
    henka_memory_test_disable_failures();
    assert(!henka_script_progress_get_scene_count(wide) && !henka_script_progress_get_active_scene(wide));
    assert(remove(path)==0 && remove(impossible)==0);
    assert(test_script_state_remove_directory(saves)==0 && test_script_state_remove_directory(root)==0);
    henka_script_progress_destroy(wide);henka_script_progress_destroy(source);henka_script_progress_destroy(loaded);
    henka_script_state_store_destroy(store);
}

/* The same stable identity and numeric key may occur in the global domain
 * and each scene. Their values must never alias or implicitly migrate. */
static void test_project_scoped_progress(void)
{
    const char* root="henka-project-progress-test";
    const char* saves="henka-project-progress-test/saves";
    const char* path="henka-project-progress-test/saves/campaign.save";
    const char* plain="henka-project-progress-test/saves/plain.save";
    const char* identical="henka-project-progress-test/saves/identical.save";
    assert(test_script_state_make_directory(root)==0);
    henka_script_state_store *scene=NULL,*global=NULL,*copy=NULL;
    henka_script_progress *legacy=NULL,*world=NULL,*loaded=NULL,*ordinary=NULL;
    assert(henka_script_state_store_create(&scene)==HENKA_SUCCESS);
    assert(henka_script_state_store_create(&global)==HENKA_SUCCESS);
    henka_script_state_value local={.type=HENKA_SCRIPT_STATE_VALUE_I32,.as.i32=17};
    henka_script_state_value item={.type=HENKA_SCRIPT_STATE_VALUE_I32,.as.i32=3};
    henka_script_state_value out={0};
    const henka_script_state_identity id={11U,101U};
    bool present=false;
    assert(henka_script_state_store_set(scene,id,5U,local)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(global,id,5U,item)==HENKA_SUCCESS);
    assert(henka_script_progress_create(2U,&legacy)==HENKA_SUCCESS);
    assert(henka_script_progress_create(2U,&world)==HENKA_SUCCESS);
    assert(henka_script_progress_create(2U,&loaded)==HENKA_SUCCESS);
    assert(henka_script_progress_create(2U,&ordinary)==HENKA_SUCCESS);
    assert(henka_script_progress_put_scene(legacy,"shop.hscene",scene)==HENKA_SUCCESS);
    assert(henka_script_progress_set_active_scene(legacy,"shop.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_put_project_state(legacy,global)==HENKA_ERROR_INVALID_STATE);
    assert(henka_script_progress_save(legacy,root,"plain","shop-project",NULL)==HENKA_SUCCESS);
    unsigned char a[2048],b[2048];
    size_t n=checkpoint_test_read(plain,a,sizeof(a)); assert(!memcmp(a,"HCP2",4));
    assert(henka_script_progress_enable_project_state(world)==HENKA_SUCCESS);
    assert(henka_script_progress_enable_project_state(loaded)==HENKA_SUCCESS);
    assert(henka_script_progress_load(world,root,"plain","shop-project",NULL,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_progress_clone_project_state(world,&copy,&present)==HENKA_SUCCESS&&!present&&!copy);
    /* Opt-in alone preserves old file bytes; no implicit global data. */
    assert(henka_script_progress_save(world,root,"identical","shop-project",NULL)==HENKA_SUCCESS);
    assert(checkpoint_test_read(identical,b,sizeof(b))==n&&!memcmp(a,b,n));
    henka_memory_test_fail_after(0U);
    assert(henka_script_progress_put_project_state(world,global)==HENKA_ERROR_OUT_OF_MEMORY);
    henka_memory_test_disable_failures();
    assert(henka_script_progress_put_project_state(world,global)==HENKA_SUCCESS);
    assert(henka_script_progress_clone_project_state(world,&copy,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_state_store_get(copy,id,5U,&out,&present)==HENKA_SUCCESS&&present&&out.as.i32==3);
    assert(henka_script_state_store_set(copy,id,5U,local)==HENKA_SUCCESS);
    henka_script_state_store_destroy(copy);copy=NULL;
    assert(henka_script_progress_clone_scene(world,"shop.hscene",&copy,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_state_store_get(copy,id,5U,&out,&present)==HENKA_SUCCESS&&present&&out.as.i32==17);
    henka_script_state_store_destroy(copy);copy=NULL;
    assert(henka_script_progress_save(world,root,"campaign","shop-project",NULL)==HENKA_SUCCESS);
    n=checkpoint_test_read(path,a,sizeof(a));assert(!memcmp(a,"HCP3",4));
    assert(henka_script_progress_load(ordinary,root,"campaign","shop-project",NULL,&present)!=HENKA_SUCCESS&&!present);
    assert(henka_script_progress_load(loaded,root,"campaign","shop-project",NULL,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_progress_clone_project_state(loaded,&copy,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_state_store_get(copy,id,5U,&out,&present)==HENKA_SUCCESS&&present&&out.as.i32==3);
    henka_script_state_store_destroy(copy);copy=NULL;
    assert(henka_script_progress_save(legacy,root,"campaign","shop-project",NULL)!=HENKA_SUCCESS);
    assert(checkpoint_test_read(path,b,sizeof(b))==n&&!memcmp(a,b,n));
    assert(henka_script_progress_enable_project_state(legacy)==HENKA_SUCCESS);
    assert(henka_script_progress_save(legacy,root,"campaign","shop-project",NULL)==HENKA_ERROR_INVALID_STATE);
    assert(checkpoint_test_read(path,b,sizeof(b))==n&&!memcmp(a,b,n));
    /* Canonical exact bytes survive independent round-trip and allocation-free
     * existing scope update. Invalid/truncated HCP3 must retain the receiver. */
    assert(henka_script_progress_save(loaded,root,"campaign","shop-project",NULL)==HENKA_SUCCESS);
    assert(checkpoint_test_read(path,b,sizeof(b))==n&&!memcmp(a,b,n));
    item.as.i32=8;assert(henka_script_state_store_set(global,id,5U,item)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0U);
    assert(henka_script_progress_replace_existing_project_state(loaded,global)==HENKA_SUCCESS);
    henka_memory_test_disable_failures();
    const size_t global_length_offset=32U+checkpoint_test_u32(a+8U)+checkpoint_test_u32(a+12U);
    const uint32_t global_bytes=checkpoint_test_u32(a+global_length_offset);
    assert(global_bytes>=16U && global_length_offset+4U+global_bytes<n);
    for(size_t defect=0U;defect<4U;++defect)
    {
        memcpy(b,a,n);
        if(defect==0U)checkpoint_test_set_u32(b+global_length_offset,0U);
        else if(defect==1U)checkpoint_test_set_u32(b+global_length_offset,HENKA_SCRIPT_STATE_MAX_FILE_BYTES+1U);
        else if(defect==2U)b[global_length_offset+4U]^=1U;
        else checkpoint_test_set_u32(b+4U,2U); /* HCP3 magic and wrong version */
        checkpoint_test_crc_v2(b,n);
        checkpoint_test_write(path,b,n);
        assert(henka_script_progress_load(loaded,root,"campaign","shop-project",NULL,&present)!=HENKA_SUCCESS&&!present);
        assert(henka_script_progress_save(loaded,root,"campaign","shop-project",NULL)!=HENKA_SUCCESS);
    }
    checkpoint_test_write(path,a,n-1U);
    assert(henka_script_progress_load(loaded,root,"campaign","shop-project",NULL,&present)!=HENKA_SUCCESS&&!present);
    assert(henka_script_progress_clone_project_state(loaded,&copy,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_state_store_get(copy,id,5U,&out,&present)==HENKA_SUCCESS&&present&&out.as.i32==8);
    henka_script_state_store_destroy(copy);copy=NULL;
    checkpoint_test_write(path,a,n);
    assert(henka_script_progress_save(loaded,root,"campaign","shop-project",NULL)==HENKA_SUCCESS);
    assert(henka_script_progress_load(world,root,"campaign","shop-project",NULL,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_progress_clone_project_state(world,&copy,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_state_store_get(copy,id,5U,&out,&present)==HENKA_SUCCESS&&present&&out.as.i32==8);
    henka_script_state_store_destroy(copy);copy=NULL;
    n=checkpoint_test_read(path,a,sizeof(a));
    henka_memory_test_fail_after(0U);
    assert(henka_script_progress_load(world,root,"campaign","shop-project",NULL,&present)!=HENKA_SUCCESS&&!present);
    assert(henka_script_progress_save(world,root,"campaign","shop-project",NULL)!=HENKA_SUCCESS);
    henka_memory_test_disable_failures();
    assert(checkpoint_test_read(path,b,sizeof(b))==n&&!memcmp(a,b,n));
    /* Explicit empty global scope is still present, versioned and protected
     * against a legacy caller silently dropping that authority. */
    henka_script_state_store_clear(global);
    assert(henka_script_progress_put_project_state(world,global)==HENKA_SUCCESS);
    assert(henka_script_progress_save(world,root,"campaign","shop-project",NULL)==HENKA_SUCCESS);
    n=checkpoint_test_read(path,a,sizeof(a));assert(!memcmp(a,"HCP3",4));
    assert(henka_script_progress_load(loaded,root,"campaign","shop-project",NULL,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_progress_clone_project_state(loaded,&copy,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_state_store_get_count(copy)==0U);henka_script_state_store_destroy(copy);
    assert(henka_script_progress_save(legacy,root,"campaign","shop-project",NULL)==HENKA_ERROR_INVALID_STATE);
    assert(checkpoint_test_read(path,b,sizeof(b))==n&&!memcmp(a,b,n));
    /* The host-only exact time record is encoded in HKS1 v2 only inside
     * HCP3's project payload; local/legacy state rejects it. */
    const uint64_t residence=UINT64_C(0x123456789abcdef0);
    assert(henka_script_state_store_set_host_time_ns(global,id,7U,residence)==HENKA_SUCCESS);
    assert(henka_script_state_store_set_host_time_ns(global,id,7U,residence-1U)==HENKA_ERROR_INVALID_STATE);
    assert(henka_script_state_store_set(global,id,7U,item)==HENKA_ERROR_INVALID_STATE);
    assert(henka_script_state_store_save_file(global,root,"forbidden.hstate")!=HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_save(global,root,"forbidden","shop-project","shop.hscene")!=HENKA_SUCCESS);
    assert(henka_script_progress_put_scene(world,"shop.hscene",global)!=HENKA_SUCCESS);
    assert(henka_script_progress_replace_existing_scene(world,"shop.hscene",global)!=HENKA_SUCCESS);
    assert(henka_script_progress_put_project_state(world,global)==HENKA_SUCCESS);
    assert(henka_script_progress_save(world,root,"campaign","shop-project",NULL)==HENKA_SUCCESS);
    n=checkpoint_test_read(path,a,sizeof(a));assert(!memcmp(a,"HCP3",4));
    const size_t timed_payload=32U+checkpoint_test_u32(a+8U)+checkpoint_test_u32(a+12U)+4U;
    assert(checkpoint_test_u32(a+timed_payload+4U)==2U && checkpoint_test_u32(a+timed_payload+8U)==1U);
    assert(checkpoint_test_u32(a+timed_payload+16U+20U)==(uint32_t)HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS);
    assert(checkpoint_test_u32(a+timed_payload+16U+24U)==UINT32_C(0x9abcdef0) &&
        checkpoint_test_u32(a+timed_payload+16U+28U)==UINT32_C(0x12345678));
    assert(henka_script_progress_load(loaded,root,"campaign","shop-project",NULL,&present)==HENKA_SUCCESS && present);
    copy=NULL;assert(henka_script_progress_clone_project_state(loaded,&copy,&present)==HENKA_SUCCESS&&present);
    uint64_t actual=0U;
    assert(henka_script_state_store_get_host_time_ns(copy,id,7U,&actual,&present)==HENKA_SUCCESS &&
        present && actual==residence && henka_script_state_store_get_host_time_count(copy)==1U);
    henka_script_state_store_destroy(copy);copy=NULL;
    assert(henka_script_progress_save(loaded,root,"campaign","shop-project",NULL)==HENKA_SUCCESS);
    assert(checkpoint_test_read(path,b,sizeof(b))==n&&!memcmp(a,b,n));
    for(unsigned defect=0U;defect<3U;++defect)
    {
        memcpy(b,a,n);
        if(defect==0U)checkpoint_test_set_u32(b+timed_payload+4U,1U); /* v1 cannot carry clock */
        if(defect==1U)checkpoint_test_set_u32(b+timed_payload+16U+20U,HENKA_SCRIPT_STATE_VALUE_I32); /* unused v2 */
        if(defect==2U)checkpoint_test_set_u32(b+timed_payload+16U+32U,1U); /* reserved bytes */
        checkpoint_test_crc_v2(b,n);checkpoint_test_write(path,b,n);
        assert(henka_script_progress_load(loaded,root,"campaign","shop-project",NULL,&present)!=HENKA_SUCCESS&&!present);
        assert(henka_script_progress_clone_project_state(loaded,&copy,&present)==HENKA_SUCCESS&&present);
        assert(henka_script_state_store_get_host_time_ns(copy,id,7U,&actual,&present)==HENKA_SUCCESS&&present&&actual==residence);
        henka_script_state_store_destroy(copy);copy=NULL;
    }
    checkpoint_test_write(path,a,n);
    /* The physical host state must preserve an exact binary64 value rather
     * than quantizing temperatures or borrowing the monotonic time type. */
    const double wall_c=67.56821932129785;
    assert(henka_script_state_store_set_host_float64(global,id,8U,wall_c)==HENKA_SUCCESS);
    assert(henka_script_state_store_get_host_float64_count(global)==1U);
    double restored_wall=0.0;
    assert(henka_script_state_store_get_host_float64(global,id,8U,&restored_wall,&present)==HENKA_SUCCESS &&
        present && memcmp(&wall_c,&restored_wall,sizeof wall_c)==0);
    assert(henka_script_state_store_set_host_float64(global,id,8U,NAN)!=HENKA_SUCCESS);
    assert(henka_script_state_store_set_host_float64(global,id,8U,INFINITY)!=HENKA_SUCCESS);
    assert(henka_script_state_store_set(global,id,8U,item)==HENKA_ERROR_INVALID_STATE);
    assert(henka_script_state_store_set_host_time_ns(global,id,8U,0U)==HENKA_ERROR_INVALID_STATE);
    assert(henka_script_state_store_set_host_float64(global,id,7U,wall_c)==HENKA_ERROR_INVALID_STATE);
    assert(henka_script_state_store_set_host_float64(global,id,9U,-0.0)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0U);
    assert(henka_script_state_store_set_host_float64(global,id,8U,-17.25)==HENKA_SUCCESS);
    assert(henka_script_state_store_set_host_float64(global,id,8U,wall_c)==HENKA_SUCCESS);
    henka_memory_test_disable_failures();
    assert(henka_script_state_store_save_file(global,root,"forbidden.hstate")!=HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_save(global,root,"forbidden","shop-project","shop.hscene")!=HENKA_SUCCESS);
    assert(henka_script_progress_put_scene(world,"shop.hscene",global)!=HENKA_SUCCESS);
    assert(henka_script_progress_replace_existing_scene(world,"shop.hscene",global)!=HENKA_SUCCESS);
    assert(henka_script_progress_put_project_state(world,global)==HENKA_SUCCESS);
    assert(henka_script_progress_save(world,root,"campaign","shop-project",NULL)==HENKA_SUCCESS);
    n=checkpoint_test_read(path,a,sizeof(a));assert(!memcmp(a,"HCP3",4));
    assert(checkpoint_test_u32(a+timed_payload+4U)==3U && checkpoint_test_u32(a+timed_payload+8U)==3U);
    const size_t thermal_record=timed_payload+16U+40U;
    assert(checkpoint_test_u32(a+thermal_record+20U)==(uint32_t)HENKA_SCRIPT_STATE_VALUE_HOST_FLOAT64);
    assert(henka_script_progress_load(loaded,root,"campaign","shop-project",NULL,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_progress_clone_project_state(loaded,&copy,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_state_store_get_host_float64(copy,id,8U,&restored_wall,&present)==HENKA_SUCCESS&&present&&
        memcmp(&wall_c,&restored_wall,sizeof wall_c)==0);
    assert(henka_script_state_store_get_host_float64(copy,id,9U,&restored_wall,&present)==HENKA_SUCCESS&&present&&
        restored_wall==0.0&&signbit(restored_wall));
    assert(henka_script_state_store_get_host_time_ns(copy,id,7U,&actual,&present)==HENKA_SUCCESS&&present&&actual==residence);
    henka_script_state_store_destroy(copy);copy=NULL;
    assert(henka_script_progress_save(loaded,root,"campaign","shop-project",NULL)==HENKA_SUCCESS);
    assert(checkpoint_test_read(path,b,sizeof(b))==n&&!memcmp(a,b,n));
    for(unsigned defect=0U;defect<4U;++defect)
    {
        memcpy(b,a,n);
        if(defect==0U)checkpoint_test_set_u32(b+timed_payload+4U,2U);
        if(defect==1U){checkpoint_test_set_u32(b+thermal_record+28U,UINT32_C(0x7ff00000));checkpoint_test_set_u32(b+thermal_record+24U,0U);}
        if(defect==2U)checkpoint_test_set_u32(b+thermal_record+32U,1U);
        if(defect==3U){
            checkpoint_test_set_u32(b+thermal_record+20U,HENKA_SCRIPT_STATE_VALUE_I32);
            checkpoint_test_set_u32(b+thermal_record+40U+20U,HENKA_SCRIPT_STATE_VALUE_I32);
        }
        checkpoint_test_crc_v2(b,n);checkpoint_test_write(path,b,n);
        assert(henka_script_progress_load(loaded,root,"campaign","shop-project",NULL,&present)!=HENKA_SUCCESS&&!present);
        assert(henka_script_progress_clone_project_state(loaded,&copy,&present)==HENKA_SUCCESS&&present);
        assert(henka_script_state_store_get_host_float64(copy,id,8U,&restored_wall,&present)==HENKA_SUCCESS&&present&&
            memcmp(&wall_c,&restored_wall,sizeof wall_c)==0);
        henka_script_state_store_destroy(copy);copy=NULL;
    }
    checkpoint_test_write(path,a,n);
    /* A float64-only project payload must remain unavailable to scene
     * snapshots even when there are no residence records to trip admission. */
    assert(henka_script_state_store_remove(global,id,7U)==HENKA_SUCCESS);
    assert(henka_script_state_store_get_host_time_count(global)==0U);
    assert(henka_script_state_store_save_file(global,root,"forbidden.hstate")!=HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_save(global,root,"forbidden","shop-project","shop.hscene")!=HENKA_SUCCESS);
    assert(henka_script_progress_put_scene(world,"shop.hscene",global)!=HENKA_SUCCESS);
    assert(henka_script_progress_replace_existing_scene(world,"shop.hscene",global)!=HENKA_SUCCESS);
    assert(henka_script_progress_put_project_state(world,global)==HENKA_SUCCESS);
    assert(henka_script_progress_save(world,root,"campaign","shop-project",NULL)==HENKA_SUCCESS);
    n=checkpoint_test_read(path,a,sizeof(a));assert(checkpoint_test_u32(a+timed_payload+4U)==3U);
    assert(henka_script_progress_load(loaded,root,"campaign","shop-project",NULL,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_progress_clone_project_state(loaded,&copy,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_state_store_get_host_float64(copy,id,8U,&restored_wall,&present)==HENKA_SUCCESS&&present&&
        memcmp(&wall_c,&restored_wall,sizeof wall_c)==0);
    assert(henka_script_state_store_get_host_time_count(copy)==0U &&
        henka_script_state_store_get_host_float64_count(copy)==2U);
    henka_script_state_store_destroy(copy);copy=NULL;
    henka_script_progress_destroy(legacy);henka_script_progress_destroy(world);
    henka_script_progress_destroy(loaded);henka_script_progress_destroy(ordinary);
    henka_script_state_store_destroy(scene);henka_script_state_store_destroy(global);
    assert(remove(path)==0&&remove(plain)==0&&remove(identical)==0);
    assert(test_script_state_remove_directory(saves)==0&&test_script_state_remove_directory(root)==0);
}

static void test_weather_checkpoint_scope(void)
{
    const char* root="weather-checkpoint-codec";
    const char* path="weather-checkpoint-codec/saves/campaign.save";
    const char* old="weather-checkpoint-codec/saves/legacy.save";
    assert(test_script_state_make_directory(root)==0);
    henka_script_state_store *scene=NULL,*other=NULL,*clone=NULL;
    henka_script_progress *progress=NULL,*loaded=NULL;
    bool present=false;
    henka_script_weather_checkpoint weather={0},check={0};
    memcpy(weather.relative_path,"weather/track.hwtk",sizeof("weather/track.hwtk"));
    memset(weather.sha256,'A',64U);
    weather.initial_tick=UINT64_MAX-100U;weather.tick=UINT64_MAX-99U;
    weather.ticks_per_second=1000000U;weather.sub_tick_numerator=40U;weather.sub_tick_denominator=60U;
    assert(henka_script_state_store_create(&scene)==HENKA_SUCCESS);
    assert(henka_script_state_store_create(&other)==HENKA_SUCCESS);
    assert(henka_script_state_store_set(scene,identity_a,1U,(henka_script_state_value){
        HENKA_SCRIPT_STATE_VALUE_I32,{.i32=73}})==HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_save(scene,root,"legacy","weather-project","a.hscene")==HENKA_SUCCESS);
    assert(henka_script_state_store_set_weather_checkpoint(scene,&weather)==HENKA_SUCCESS);
    assert(henka_script_state_store_get_count(scene)==1U);
    assert(henka_script_state_store_save_file(scene,root,"forbidden.hstate")!=HENKA_SUCCESS);
    assert(henka_script_state_store_set_host_time_ns(scene,identity_a,2U,1U)!=HENKA_SUCCESS);
    assert(henka_script_state_checkpoint_save(scene,root,"legacy","weather-project","a.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_create(2U,&progress)==HENKA_SUCCESS);
    assert(henka_script_progress_create(2U,&loaded)==HENKA_SUCCESS);
    assert(henka_script_progress_load(progress,root,"legacy","weather-project","a.hscene",&present)==HENKA_SUCCESS&&present);
    assert(henka_script_progress_put_scene(progress,"b.hscene",other)==HENKA_SUCCESS);
    assert(henka_script_progress_set_active_scene(progress,"b.hscene")==HENKA_SUCCESS);
    assert(henka_script_progress_save(progress,root,"campaign","weather-project",NULL)==HENKA_SUCCESS);
    unsigned char bytes[4096],roundtrip[4096];
    size_t size=checkpoint_test_read(path,bytes,sizeof(bytes));assert(!memcmp(bytes,"HCP2",4U));
    assert(henka_script_progress_load(loaded,root,"campaign","weather-project",NULL,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_progress_clone_scene(loaded,"a.hscene",&clone,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_state_store_get_weather_checkpoint(clone,&check)==HENKA_SUCCESS);
    assert(!strcmp(weather.relative_path,check.relative_path)&&!strcmp(weather.sha256,check.sha256)&&
        weather.initial_tick==check.initial_tick&&weather.tick==check.tick&&weather.ticks_per_second==check.ticks_per_second&&
        weather.sub_tick_numerator==check.sub_tick_numerator&&weather.sub_tick_denominator==check.sub_tick_denominator);
    henka_script_state_value value;
    assert(henka_script_state_store_get(clone,identity_a,1U,&value,&present)==HENKA_SUCCESS&&present&&value.as.i32==73);
    assert(henka_script_progress_save(loaded,root,"campaign","weather-project",NULL)==HENKA_SUCCESS);
    assert(checkpoint_test_read(path,roundtrip,sizeof(roundtrip))==size&&!memcmp(bytes,roundtrip,size));
    assert(henka_script_progress_replace_existing_scene(loaded,"a.hscene",other)==HENKA_SUCCESS);
    assert(henka_script_progress_save(loaded,root,"campaign","weather-project",NULL)!=HENKA_SUCCESS);
    assert(checkpoint_test_read(path,roundtrip,sizeof(roundtrip))==size&&!memcmp(bytes,roundtrip,size));
    assert(henka_script_progress_replace_existing_scene(loaded,"a.hscene",clone)==HENKA_SUCCESS);
    assert(henka_script_progress_enable_project_state(loaded)==HENKA_SUCCESS);
    assert(henka_script_progress_put_project_state(loaded,clone)!=HENKA_SUCCESS);
    assert(henka_script_progress_put_project_state(loaded,other)==HENKA_SUCCESS);
    assert(henka_script_progress_save(loaded,root,"campaign","weather-project",NULL)==HENKA_SUCCESS);
    size=checkpoint_test_read(path,bytes,sizeof(bytes));assert(!memcmp(bytes,"HCP3",4U));
    assert(henka_script_progress_enable_project_state(progress)==HENKA_SUCCESS);
    assert(henka_script_progress_load(progress,root,"campaign","weather-project",NULL,&present)==HENKA_SUCCESS&&present);
    assert(henka_script_progress_save(progress,root,"campaign","weather-project",NULL)==HENKA_SUCCESS);
    assert(checkpoint_test_read(path,roundtrip,sizeof(roundtrip))==size&&!memcmp(bytes,roundtrip,size));
    /* Find the weather scene's nested HKS payload, change its remainder to
     * denominator and repair the outer CRC: semantic validation still fails. */
    size_t offset=0U;
    for(size_t i=32U;i+16U<size;++i)
        if(!memcmp(bytes+i,"HKS1",4U)&&checkpoint_test_u32(bytes+i+4U)==4U){offset=i;break;}
    assert(offset!=0U&&checkpoint_test_u32(bytes+offset+8U)==1U);
    memcpy(roundtrip,bytes,size);
    checkpoint_test_set_u32(roundtrip+offset+16U+40U+88U,60U);
    checkpoint_test_crc_v2(roundtrip,size);checkpoint_test_write(path,roundtrip,size);
    assert(henka_script_progress_load(progress,root,"campaign","weather-project",NULL,&present)!=HENKA_SUCCESS&&!present);
    assert(!strcmp(henka_script_progress_get_active_scene(progress),"b.hscene"));
    checkpoint_test_write(path,bytes,size);
    assert(henka_script_state_checkpoint_save(other,root,"legacy","weather-project","a.hscene")!=HENKA_SUCCESS);
    henka_script_state_store_destroy(scene);henka_script_state_store_destroy(other);henka_script_state_store_destroy(clone);
    henka_script_progress_destroy(progress);henka_script_progress_destroy(loaded);
    assert(remove(path)==0&&remove(old)==0&&test_script_state_remove_directory("weather-checkpoint-codec/saves")==0&&
        test_script_state_remove_directory(root)==0);
    puts("HCP1 migration to HCP2/3 scene metadata, ordinary State isolation, byte-exact reserialization and CRC-repaired invalid cursor rejection PASS");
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
    test_multi_scene_progress();
    test_multi_scene_streaming_limit();
    test_project_scoped_progress();
    test_weather_checkpoint_scope();
    assert(henka_memory_get_allocation_count() == allocations_before);
    puts("henka_script_state_tests: PASS");
    return 0;
}
