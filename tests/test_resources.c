#include <stdio.h>
#include <stdint.h>
#include <henka/memory.h>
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
    {
        henka_process_memory before = {0};
        henka_process_memory after = {0};
        const size_t amount = 16U * 1024U * 1024U;
        volatile unsigned char* buffer;
        const size_t live = henka_memory_get_allocation_count();
        CHECK(henka_process_memory_query(NULL) == HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(henka_process_memory_query(&before) == HENKA_SUCCESS);
#if defined(_WIN32) || defined(__linux__)
        CHECK((before.known_fields & (HENKA_PROCESS_RESIDENT | HENKA_PROCESS_PEAK_RESIDENT)) ==
            (HENKA_PROCESS_RESIDENT | HENKA_PROCESS_PEAK_RESIDENT));
        CHECK(before.resident_bytes > 0U && before.peak_resident_bytes >= before.resident_bytes);
#endif
#if defined(_WIN32)
        CHECK((before.known_fields & HENKA_PROCESS_PRIVATE_COMMIT) != 0U);
#elif defined(__linux__)
        CHECK((before.known_fields & HENKA_PROCESS_PRIVATE_COMMIT) == 0U);
        CHECK((before.known_fields & HENKA_PROCESS_RESIDENT_ESTIMATED) != 0U);
#endif
        buffer = henka_malloc(amount);
        CHECK(buffer != NULL);
        for (size_t index = 0U; index < amount; index += 4096U) buffer[index] = 1U;
        CHECK(henka_process_memory_query(&after) == HENKA_SUCCESS);
#if defined(_WIN32) || defined(__linux__)
        CHECK(after.peak_resident_bytes >= before.peak_resident_bytes);
        CHECK(after.resident_bytes >= before.resident_bytes &&
            after.resident_bytes - before.resident_bytes >= amount / 2U);
#endif
        henka_free((void*)buffer);
        CHECK(henka_memory_get_allocation_count() == live);
        CHECK(henka_process_memory_query(&after) == HENKA_SUCCESS);
        CHECK(henka_memory_get_allocation_count() == live);
    }
    puts("resource discovery and advisory working bytes passed");
    return 0;
}
