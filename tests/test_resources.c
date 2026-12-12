#include <stdio.h>
#include <stdint.h>
#include <henka/resources.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "resource regression failed at line %d: %s\n", __LINE__, #condition); \
    return 1; } } while (0)

int main(void)
{
    const uint64_t gib = UINT64_C(1073741824);
    henka_system_resources snapshot = {0};
    henka_storage_resources storage = {0};
    uint64_t bytes = 123U;
    CHECK(henka_system_resources_query(NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(!henka_system_resources_working_bytes(&snapshot, 0U, &bytes) && bytes == 123U);
    snapshot.known_fields = HENKA_RESOURCE_PHYSICAL_AVAILABLE | HENKA_RESOURCE_COMMIT_AVAILABLE |
        HENKA_RESOURCE_ADDRESS_SPACE_AVAILABLE;
    snapshot.physical_available_bytes = 2U * gib;
    snapshot.commit_available_bytes = 8U * gib;
    snapshot.address_space_available_bytes = 16U * gib;
    CHECK(henka_system_resources_working_bytes(&snapshot, gib, &bytes) && bytes == gib);
    snapshot.physical_available_bytes = 256U * gib;
    snapshot.commit_available_bytes = 512U * gib;
    snapshot.address_space_available_bytes = 1024U * gib;
    CHECK(henka_system_resources_working_bytes(&snapshot, gib, &bytes) && bytes == 255U * gib);
    snapshot.commit_available_bytes = 0U;
    CHECK(henka_system_resources_working_bytes(&snapshot, 0U, &bytes) && bytes == 0U);
    snapshot.known_fields = HENKA_RESOURCE_ADDRESS_SPACE_AVAILABLE;
    snapshot.address_space_available_bytes = UINT64_MAX;
    CHECK(henka_system_resources_working_bytes(&snapshot, 1U, &bytes) && bytes == UINT64_MAX - 1U);
    CHECK(henka_system_resources_query(&snapshot) == HENKA_SUCCESS);
#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
    CHECK((snapshot.known_fields & HENKA_RESOURCE_LOGICAL_PROCESSORS) != 0U);
    CHECK(snapshot.logical_processors > 0U);
#endif
#if defined(_WIN32)
    CHECK((snapshot.known_fields & HENKA_RESOURCE_PHYSICAL_TOTAL) != 0U);
    CHECK((snapshot.known_fields & HENKA_RESOURCE_COMMIT_AVAILABLE) != 0U);
#endif
    if ((snapshot.known_fields & (HENKA_RESOURCE_PHYSICAL_TOTAL | HENKA_RESOURCE_PHYSICAL_AVAILABLE)) ==
        (HENKA_RESOURCE_PHYSICAL_TOTAL | HENKA_RESOURCE_PHYSICAL_AVAILABLE))
        CHECK(snapshot.physical_available_bytes <= snapshot.physical_total_bytes);
    CHECK(henka_storage_resources_query(".", &storage) == HENKA_SUCCESS);
    CHECK(storage.available_to_caller_bytes <= storage.volume_total_bytes);
    storage.volume_total_bytes = 123U;
    storage.available_to_caller_bytes = 45U;
    CHECK(henka_storage_resources_query("", &storage) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(storage.volume_total_bytes == 123U && storage.available_to_caller_bytes == 45U);
    puts("resource discovery and advisory working bytes passed");
    return 0;
}
