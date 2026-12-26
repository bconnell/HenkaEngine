/* Independent boundary oracles: do not derive expected results from the
 * implementation under test. These checks also run in Release builds. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <henka/memory.h>
#include <henka/persistence.h>

#include "../engine/src/core/checked.h"
#include "../engine/src/core/memory_internal.h"

#define REQUIRE(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
    return 1; } } while (0)

static int check_memory(void)
{
    const size_t before = henka_memory_get_allocation_count();
    unsigned char* live = henka_malloc(8U);
    REQUIRE(live != NULL);
    memset(live, 0xA5, 8U);
    REQUIRE(henka_realloc(NULL, 0U) == NULL);
    REQUIRE(henka_memory_get_allocation_count() == before + 1U);
    henka_memory_test_fail_after(0U);
    void* resized = henka_realloc(live, 16U);
    henka_memory_test_disable_failures();
    REQUIRE(resized == NULL);
    REQUIRE(henka_memory_get_allocation_count() == before + 1U);
    for (size_t i = 0U; i < 8U; ++i) REQUIRE(live[i] == 0xA5U);
    REQUIRE(henka_calloc(SIZE_MAX, 2U) == NULL);
    REQUIRE(henka_memory_get_allocation_count() == before + 1U);
    REQUIRE(henka_realloc(live, 0U) == NULL);
    REQUIRE(henka_memory_get_allocation_count() == before);
    return 0;
}

static int check_paths(void)
{
    static const struct { const char* base; const char* expected; } roots[] = {
        {"/", "/asset.bin"}, {"///", "/asset.bin"},
        {"C:/", "C:/asset.bin"}, {"C:\\", "C:\\asset.bin"},
        {"C:/folder///", "C:/folder/asset.bin"},
        {"//server/share/", "//server/share/asset.bin"},
        {"", "asset.bin"}, {NULL, "asset.bin"}
    };
    for (size_t i = 0U; i < sizeof(roots) / sizeof(roots[0]); ++i)
    {
        char* path = NULL;
        REQUIRE(henka_path_resolve_confined(roots[i].base, "asset.bin", &path) == HENKA_SUCCESS);
        REQUIRE(strcmp(path, roots[i].expected) == 0);
        henka_free(path);
    }
    static const struct { const char* path; const char* expected; } parents[] = {
        {"/asset.bin", "/"}, {"C:/asset.bin", "C:/"},
        {"C:\\asset.bin", "C:\\"}, {"//server/share/asset.bin", "//server/share"},
        {"folder/asset.bin", "folder"}
    };
    for (size_t i = 0U; i < sizeof(parents) / sizeof(parents[0]); ++i)
    {
        char* path = NULL;
        REQUIRE(henka_path_parent_directory(parents[i].path, &path) == HENKA_SUCCESS);
        REQUIRE(strcmp(path, parents[i].expected) == 0);
        henka_free(path);
    }
    char* path = NULL;
    REQUIRE(henka_path_resolve_confined("/", "../asset.bin", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    REQUIRE(path == NULL);
    henka_memory_test_fail_after(0U);
    henka_result result = henka_path_resolve("/", "asset.bin", &path);
    henka_memory_test_disable_failures();
    REQUIRE(result == HENKA_ERROR_OUT_OF_MEMORY && path == NULL);
    return 0;
}

static int check_checked_arithmetic(void)
{
    /* Small-domain exhaustive oracle with larger representable arithmetic. */
    for (size_t a = 0U; a <= 32U; ++a)
    {
        for (size_t b = 0U; b <= 32U; ++b)
        {
            size_t value = SIZE_MAX;
            REQUIRE(henka_checked_size_add(a, b, &value) && value == a + b);
            REQUIRE(henka_checked_size_multiply(a, b, &value) && value == a * b);
            for (size_t max = 1U; max <= 32U; ++max)
            {
                value = SIZE_MAX;
                const bool accepted = henka_checked_capacity(a, b, 1U, max, &value);
                REQUIRE(accepted == (a <= max && b <= max));
                if (accepted)
                {
                    REQUIRE(value >= a && value >= b && value <= max);
                    if (b <= a) REQUIRE(value == a);
                }
                else REQUIRE(value == SIZE_MAX);
            }
        }
    }
    size_t value = 17U;
    REQUIRE(!henka_checked_size_add(SIZE_MAX, 1U, &value) && value == 17U);
    REQUIRE(!henka_checked_size_multiply(SIZE_MAX, 2U, &value) && value == 17U);
    REQUIRE(henka_checked_size_multiply(SIZE_MAX, 0U, &value) && value == 0U);
    return 0;
}

int main(void)
{
    if (check_memory() != 0 || check_paths() != 0 || check_checked_arithmetic() != 0) return 1;
    puts("Henka boundary contracts passed");
    return 0;
}
