#include <henka/tilemap2d.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include <stdio.h>
#include <string.h>

static bool overlap(const void* a, size_t n, const void* b, size_t m)
{
    const uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    return n != 0U && m != 0U && (x <= y ? y - x < n : x - y < m);
}

static bool valid_scratch(const henka_tilemap2d* map, const void* bytes, size_t capacity)
{
    return map && map->chunks && map->capacity > 0U &&
        map->capacity <= HENKA_TILEMAP2D_MAX_CHUNKS && map->count <= map->capacity &&
        bytes && capacity > 0U && !overlap(bytes, capacity, map, sizeof(*map)) &&
        !overlap(bytes, capacity, map->chunks, map->capacity * sizeof(*map->chunks));
}

static FILE* tilemap_open(const char* path, const char* mode)
{
#if defined(_WIN32)
    FILE* file = NULL;
    if (fopen_s(&file, path, mode) != 0) return NULL;
    return file;
#else
    return fopen(path, mode);
#endif
}

static henka_result save_file(const henka_tilemap2d* map,
    const char* root, const char* relative, uint8_t* bytes, size_t capacity, bool replace)
{
    static const char suffix[] = ".h2tm-tmp";
    char *path = NULL, *temporary = NULL, *relative_temp = NULL;
    FILE* file = NULL;
    size_t size = 0U, length;
    bool owns = false;
    if (!root || !relative || !*relative || !valid_scratch(map, bytes, capacity))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r = henka_path_resolve_confined(root, relative, &path);
    if (r != HENKA_SUCCESS) goto cleanup;
    length = strlen(relative);
    if (length > SIZE_MAX - sizeof(suffix)) { r = HENKA_ERROR_LIMIT; goto cleanup; }
    relative_temp = henka_malloc(length + sizeof(suffix));
    if (!relative_temp) { r = HENKA_ERROR_OUT_OF_MEMORY; goto cleanup; }
    memcpy(relative_temp, relative, length);
    memcpy(relative_temp + length, suffix, sizeof(suffix));
    r = henka_path_resolve_confined(root, relative_temp, &temporary);
    if (r != HENKA_SUCCESS) goto cleanup;
    r = henka_tilemap2d_encode(map, bytes, capacity, &size);
    if (r != HENKA_SUCCESS) goto cleanup;
    r = henka_path_ensure_parent_directory(path);
    if (r != HENKA_SUCCESS) goto cleanup;
    file = tilemap_open(temporary, "wbx");
    if (!file) { r = HENKA_ERROR_PLATFORM; goto cleanup; }
    owns = true;
    if (fwrite(bytes, 1U, size, file) != size || fflush(file) != 0)
    { r = HENKA_ERROR_PLATFORM; goto cleanup; }
    if (fclose(file) != 0) { file = NULL; r = HENKA_ERROR_PLATFORM; goto cleanup; }
    file = NULL;
    r = replace ? henka_file_atomic_replace(temporary, path) : henka_file_publish_new(temporary, path);
    if (r == HENKA_SUCCESS && replace) owns = false;
cleanup:
    if (file) (void)fclose(file);
    if (owns) (void)remove(temporary);
    henka_free(relative_temp);
    henka_free(temporary);
    henka_free(path);
    return r;
}

henka_result henka_tilemap2d_save_file(const henka_tilemap2d* map,
    const char* root, const char* relative, uint8_t* bytes, size_t capacity)
{
    return save_file(map,root,relative,bytes,capacity,true);
}

henka_result henka_tilemap2d_create_file(const henka_tilemap2d* map,
    const char* root, const char* relative, uint8_t* bytes, size_t capacity)
{
    return save_file(map,root,relative,bytes,capacity,false);
}

henka_result henka_tilemap2d_load_file(henka_tilemap2d* map,
    const char* root, const char* relative, uint8_t* bytes, size_t capacity)
{
    char* path = NULL;
    if (!root || !relative || !*relative || !valid_scratch(map, bytes, capacity))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r = henka_path_resolve_confined(root, relative, &path);
    if (r != HENKA_SUCCESS) { henka_free(path); return r; }
    FILE* file = tilemap_open(path, "rb");
    henka_free(path);
    if (!file) return HENKA_ERROR_PLATFORM;
    const size_t maximum = 12U + map->capacity * HENKA_TILEMAP2D_CHUNK_CELLS * 16U;
    const size_t limit = capacity < maximum ? capacity : maximum;
    const size_t size = fread(bytes, 1U, limit, file);
    const int extra = fgetc(file);
    r = ferror(file) ? HENKA_ERROR_PLATFORM : extra != EOF ? HENKA_ERROR_LIMIT : HENKA_SUCCESS;
    if (fclose(file) != 0) r = HENKA_ERROR_PLATFORM;
    if (r != HENKA_SUCCESS) return r;
    return henka_tilemap2d_decode(map, bytes, size);
}

struct henka_tilemap2d_loaded
{
    henka_tilemap2d map;
    henka_tilemap2d_chunk* storage;
};

void henka_tilemap2d_close(henka_tilemap2d_loaded* loaded)
{
    if (!loaded) return;
    henka_free(loaded->storage);
    henka_free(loaded);
}

const henka_tilemap2d* henka_tilemap2d_view(const henka_tilemap2d_loaded* loaded)
{
    return loaded?&loaded->map:NULL;
}

henka_result henka_tilemap2d_open(const char* root,const char* relative,
    henka_tilemap2d_loaded** out)
{
    char* path=NULL;
    FILE* file=NULL;
    uint8_t* bytes=NULL;
    henka_tilemap2d_loaded* candidate=NULL;
    size_t cells,chunks,size;
    const size_t maximum=12U+(size_t)HENKA_TILEMAP2D_MAX_CHUNKS*HENKA_TILEMAP2D_CHUNK_CELLS*16U;
    henka_result r;
    long length;
    if (!root || !relative || !*relative || !out || *out) return HENKA_ERROR_INVALID_ARGUMENT;
    r=henka_path_resolve_confined(root,relative,&path);
    if (r!=HENKA_SUCCESS) goto cleanup;
    file=tilemap_open(path,"rb");
    if (!file || fseek(file,0,SEEK_END)!=0 || (length=ftell(file))<0 ||
        fseek(file,0,SEEK_SET)!=0)
    {r=HENKA_ERROR_PLATFORM;goto cleanup;}
    if ((unsigned long)length>maximum) {r=HENKA_ERROR_LIMIT;goto cleanup;}
    size=(size_t)length;
    if (size<12U) {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
    bytes=henka_malloc(size);
    if (!bytes) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    if (fread(bytes,1U,size,file)!=size || fgetc(file)!=EOF || ferror(file))
    {r=HENKA_ERROR_PLATFORM;goto cleanup;}
    if (fclose(file)!=0) {file=NULL;r=HENKA_ERROR_PLATFORM;goto cleanup;}
    file=NULL;
    r=henka_tilemap2d_inspect(bytes,size,&cells,&chunks);
    if (r!=HENKA_SUCCESS) goto cleanup;
    /* The caller receives an immutable map. Empty layers need one sentinel
     * chunk of capacity because the caller-owned map API requires storage. */
    const size_t capacity=chunks?chunks:1U;
    candidate=henka_calloc(1U,sizeof(*candidate));
    if (!candidate) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    candidate->storage=henka_calloc(capacity,sizeof(*candidate->storage));
    if (!candidate->storage) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    r=henka_tilemap2d_init(&candidate->map,candidate->storage,capacity);
    if (r==HENKA_SUCCESS) r=henka_tilemap2d_decode(&candidate->map,bytes,size);
    if (r==HENKA_SUCCESS) {*out=candidate;candidate=NULL;}
cleanup:
    if (file) (void)fclose(file);
    henka_free(path);
    henka_free(bytes);
    henka_tilemap2d_close(candidate);
    return r;
}
