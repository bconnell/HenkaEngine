#include <henka/tilemap2d.h>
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
