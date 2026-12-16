#include <henka/tilemap2d.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); goto cleanup; } } while (0)
static FILE* test_open(const char* path, const char* mode)
{
#if defined(_WIN32)
    FILE* f = NULL;
    if (fopen_s(&f, path, mode) != 0) return NULL;
    return f;
#else
    return fopen(path, mode);
#endif
}

/* Exercise a real sparse file beyond the former 256-chunk projection cap,
 * with measured allocation, exact contents, and all allocation failure paths. */
static bool test_owned_layer(void)
{
    const char* path="tilemap2d-owned-layer.regression.h2tm";
    const size_t initial_allocations=henka_memory_get_allocation_count();
    const size_t capacity=300U,cell_count=600U,wire_size=12U+cell_count*16U;
    henka_tilemap2d_chunk* chunks=henka_calloc(capacity,sizeof(*chunks));
    uint8_t* wire=henka_malloc(wire_size);
    henka_tilemap2d_loaded* loaded=NULL;
    henka_tilemap2d map;
    size_t cells=0U,required_chunks=0U,encoded=0U;
    bool owned=false,ok=false;
    if (!chunks || !wire || henka_tilemap2d_init(&map,chunks,capacity)!=HENKA_SUCCESS) goto done;
    for (size_t i=0;i<capacity;++i)
    {
        const int32_t x=(int32_t)i*32;
        if (henka_tilemap2d_set(&map,x,-1,1U)!=HENKA_SUCCESS ||
            henka_tilemap2d_set(&map,x+1,-1,2U)!=HENKA_SUCCESS) goto done;
    }
    if (henka_tilemap2d_encode(&map,wire,wire_size,&encoded)!=HENKA_SUCCESS || encoded!=wire_size ||
        henka_tilemap2d_inspect(wire,encoded,&cells,&required_chunks)!=HENKA_SUCCESS ||
        cells!=cell_count || required_chunks!=capacity ||
        henka_tilemap2d_create_file(&map,".",path,wire,wire_size)!=HENKA_SUCCESS) goto done;
    owned=true;
    if (henka_tilemap2d_open(".",path,&loaded)!=HENKA_SUCCESS) goto done;
    const henka_tilemap2d* view=henka_tilemap2d_view(loaded);
    if (!view || view->capacity!=capacity || henka_tilemap2d_chunk_count(view)!=capacity) goto done;
    for (size_t i=0;i<capacity;++i)
    {
        henka_tile2d_id tile;
        if (henka_tilemap2d_get(view,(int32_t)i*32+1,-1,&tile)!=HENKA_SUCCESS || tile!=2U) goto done;
    }
    henka_tilemap2d_close(loaded);loaded=NULL;
    const size_t baseline=henka_memory_get_allocation_count();
    /* Walk the actual sequence of allocation sites until an open succeeds. */
    bool allocation_sweep_complete=false;
    /* A test-only safety bound avoids hanging on a persistent allocation failure. */
    for (size_t n=0U;n<64U;++n)
    {
        henka_memory_test_fail_after(n);
        const henka_result r=henka_tilemap2d_open(".",path,&loaded);
        henka_memory_test_disable_failures();
        if (r==HENKA_SUCCESS)
        {
            if (!loaded) goto done;
            henka_tilemap2d_close(loaded);loaded=NULL;
            if (henka_memory_get_allocation_count()!=baseline) goto done;
            allocation_sweep_complete=true;
            break;
        }
        if (r!=HENKA_ERROR_OUT_OF_MEMORY || loaded || henka_memory_get_allocation_count()!=baseline) goto done;
    }
    if (!allocation_sweep_complete) goto done;
    cells=77U;required_chunks=88U;
    if (henka_tilemap2d_inspect(wire,wire_size-1U,&cells,&required_chunks)==HENKA_SUCCESS ||
        cells!=77U || required_chunks!=88U) goto done;
    /* A valid empty layer still has a usable immutable map. */
    if (henka_tilemap2d_init(&map,chunks,capacity)!=HENKA_SUCCESS ||
        henka_tilemap2d_save_file(&map,".",path,wire,wire_size)!=HENKA_SUCCESS ||
        henka_tilemap2d_open(".",path,&loaded)!=HENKA_SUCCESS ||
        henka_tilemap2d_chunk_count(henka_tilemap2d_view(loaded))!=0U) goto done;
    henka_tilemap2d_close(loaded);loaded=NULL;
    ok=true;
done:
    henka_memory_test_disable_failures();
    henka_tilemap2d_close(loaded);
    henka_free(wire);henka_free(chunks);
    if (owned && remove(path)!=0) ok=false;
    return ok && henka_memory_get_allocation_count()==initial_allocations;
}

int main(void)
{
    const char* path = "tilemap2d-file-regression.h2tm";
    const char* temp = "tilemap2d-file-regression.h2tm.h2tm-tmp";
    henka_tilemap2d_chunk chunks[4], loaded_chunks[4], small_chunks[1];
    henka_tilemap2d map, loaded, small;
    henka_tile2d_id tile;
    uint8_t bytes[128], expected[128];
    size_t size = 0U, actual = 0U;
    FILE* file = NULL;
    bool own_path = false, own_temp = false;
    int result = 1;
    CHECK(test_owned_layer());
    CHECK(henka_tilemap2d_init(&map, chunks, 4U) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_init(&loaded, loaded_chunks, 4U) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_init(&small, small_chunks, 1U) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_set(&map, -1, -1, UINT64_MAX) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_set(&map, 16, 0, 42U) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_set(&small, 0, 0, 9U) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_encode(&map, expected, sizeof(expected), &size) == HENKA_SUCCESS && size == 44U);
    CHECK(henka_tilemap2d_create_file(&map, ".", path, bytes, sizeof(bytes)) == HENKA_SUCCESS);
    own_path = true;
    CHECK(henka_tilemap2d_set(&map, 16, 0, 43U) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_create_file(&map, ".", path, bytes, sizeof(bytes)) == HENKA_ERROR_PLATFORM);
    CHECK(henka_tilemap2d_load_file(&loaded, ".", path, bytes, sizeof(bytes)) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_get(&loaded, 16, 0, &tile) == HENKA_SUCCESS && tile == 42U);
    CHECK(henka_tilemap2d_set(&map, 16, 0, 42U) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_save_file(&map, ".", path, bytes, sizeof(bytes)) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_load_file(&loaded, ".", path, bytes, sizeof(bytes)) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_encode(&loaded, bytes, sizeof(bytes), &actual) == HENKA_SUCCESS && actual == size && memcmp(bytes, expected, size) == 0);
    CHECK(henka_tilemap2d_load_file(&small, ".", path, bytes, sizeof(bytes)) == HENKA_ERROR_LIMIT);
    CHECK(henka_tilemap2d_get(&small, 0, 0, &tile) == HENKA_SUCCESS && tile == 9U);
    CHECK(henka_tilemap2d_load_file(&loaded, ".", path, bytes, size - 1U) == HENKA_ERROR_LIMIT);
    CHECK(henka_tilemap2d_load_file(&loaded, ".", path, (uint8_t*)loaded_chunks, sizeof(loaded_chunks)) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_tilemap2d_save_file(&loaded, ".", path, (uint8_t*)&loaded, sizeof(loaded)) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_tilemap2d_load_file(&loaded, ".", "../outside.h2tm", bytes, sizeof(bytes)) != HENKA_SUCCESS);
    file = test_open(temp, "wbx"); CHECK(file); own_temp = true;
    CHECK(fputc(73, file) == 73);
    { const int status = fclose(file); file = NULL; CHECK(status == 0); }
    CHECK(henka_tilemap2d_set(&map, 16, 0, 43U) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_save_file(&map, ".", path, bytes, sizeof(bytes)) == HENKA_ERROR_PLATFORM);
    file = test_open(temp, "rb"); CHECK(file); CHECK(fgetc(file) == 73 && fgetc(file) == EOF);
    { const int status = fclose(file); file = NULL; CHECK(status == 0); }
    CHECK(henka_tilemap2d_load_file(&loaded, ".", path, bytes, sizeof(bytes)) == HENKA_SUCCESS);
    CHECK(henka_tilemap2d_get(&loaded, 16, 0, &tile) == HENKA_SUCCESS && tile == 42U);
    file = test_open(path, "ab"); CHECK(file); CHECK(fputc(1, file) == 1);
    { const int status = fclose(file); file = NULL; CHECK(status == 0); }
    CHECK(henka_tilemap2d_load_file(&loaded, ".", path, bytes, sizeof(bytes)) == HENKA_ERROR_INVALID_ARGUMENT);
    { henka_tilemap2d_loaded* rejected=NULL;
      CHECK(henka_tilemap2d_open(".",path,&rejected)==HENKA_ERROR_INVALID_ARGUMENT && rejected==NULL); }
    CHECK(henka_tilemap2d_encode(&loaded, bytes, sizeof(bytes), &actual) == HENKA_SUCCESS && actual == size && memcmp(bytes, expected, size) == 0);
    CHECK(henka_tilemap2d_save_file(&map, ".", "../outside.h2tm", bytes, sizeof(bytes)) != HENKA_SUCCESS);
    puts("H2TM file regression passed: exclusive publication, round trip, bounds, overlap, traversal, temporary ownership and malformed-load preservation");
    result = 0;
cleanup:
    if (file) (void)fclose(file);
    if (own_temp) (void)remove(temp);
    if (own_path) (void)remove(path);
    return result;
}
