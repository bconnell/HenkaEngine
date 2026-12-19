#include <henka/memory.h>
#include <henka/persistence.h>
#include <henka/script_asset.h>
#include <henka/script_source.h>
#include "../engine/src/core/memory_internal.h"
#include <stdio.h>
#include <string.h>

#define REQUIRE(v) do { if (!(v)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #v); return 1; } } while (0)

static FILE* open_file(const char* path, const char* mode)
{
#ifdef _MSC_VER
    FILE* file = NULL;
    return fopen_s(&file, path, mode) == 0 ? file : NULL;
#else
    return fopen(path, mode);
#endif
}

static int matches(const char* path, const char* expected)
{
    char content[64];
    FILE* file = open_file(path, "rb");
    if (!file) return 0;
    size_t size = fread(content, 1U, sizeof(content), file);
    int closed = fclose(file);
    return closed == 0 && size == strlen(expected) &&
        memcmp(content, expected, size) == 0;
}

int main(void)
{
    const char* target = "test_tmp/save_contract.lua";
    const char* foreign = "test_tmp/save_contract.lua.tmp.1";
    const char* shared_foreign = "test_tmp/save_contract.lua.henka-tmp";
    const char* before = "return 11\n";
    const char* after = "return 29\n";
    const char* sentinel = "unrelated source\n";
    henka_script_source_document* document = NULL;
    const size_t baseline = henka_memory_get_allocation_count();
    REQUIRE(henka_path_ensure_parent_directory(target) == HENKA_SUCCESS);
    FILE* file = open_file(target, "wbx");
    REQUIRE(file != NULL);
    REQUIRE(fputs(before, file) >= 0 && fclose(file) == 0);
    file = open_file(foreign, "wbx");
    REQUIRE(file != NULL);
    REQUIRE(fputs(sentinel, file) >= 0 && fclose(file) == 0);
    file = open_file(shared_foreign, "wbx");
    REQUIRE(file != NULL);
    REQUIRE(fputs(sentinel, file) >= 0 && fclose(file) == 0);
    REQUIRE(henka_script_source_create(HENKA_SCRIPT_LANGUAGE_LUA, &document) == HENKA_SUCCESS);
    REQUIRE(henka_script_source_set_text(document, after, strlen(after)) == HENKA_SUCCESS);
    /* First save must not open a predictable sibling owned by another writer. */
    REQUIRE(henka_script_asset_save_source_document(".", target, document) == HENKA_SUCCESS);
    REQUIRE(matches(foreign, sentinel) && matches(shared_foreign, sentinel) && matches(target, after));
    REQUIRE(!henka_script_source_is_dirty(document));
    REQUIRE(henka_script_source_set_text(document, before, strlen(before)) == HENKA_SUCCESS);
    for (size_t allowance = 0U;; ++allowance)
    {
        henka_memory_test_fail_after(allowance);
        henka_result result = henka_script_asset_save_source_document(".", target, document);
        henka_memory_test_disable_failures();
        REQUIRE(matches(foreign, sentinel) && matches(shared_foreign, sentinel));
        if (result == HENKA_SUCCESS)
        {
            REQUIRE(!henka_script_source_is_dirty(document) && matches(target, before));
            break;
        }
        REQUIRE(result == HENKA_ERROR_OUT_OF_MEMORY);
        REQUIRE(henka_script_source_is_dirty(document) && matches(target, after));
        REQUIRE(allowance < 32U); /* test iteration guard, not application capacity */
    }
    henka_script_source_destroy(document);
    REQUIRE(remove(foreign) == 0 && remove(shared_foreign) == 0 && remove(target) == 0);
    REQUIRE(henka_memory_get_allocation_count() == baseline);
    puts("Script source save contract: PASS");
    return 0;
}
