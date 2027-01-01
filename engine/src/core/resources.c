#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <henka/resources.h>
#include <henka/memory.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <unistd.h>
#include <sys/statvfs.h>
#endif

#if defined(__APPLE__)
#include <sys/types.h>
#include <sys/sysctl.h>
#endif

#if !defined(_WIN32)
static bool resource_multiply(uint64_t left, uint64_t right, uint64_t* out)
{
    if (left != 0U && right > UINT64_MAX / left) return false;
    *out = left * right;
    return true;
}
#endif

#if defined(__linux__)
static void resources_read_linux_memory(henka_system_resources* out)
{
    FILE* file = fopen("/proc/meminfo", "r");
    char line[256];
    if (file == NULL) return;
    while (fgets(line, (int)sizeof(line), file) != NULL)
    {
        unsigned long long kb;
        uint64_t bytes;
        if (sscanf(line, "MemTotal: %llu kB", &kb) == 1 &&
            resource_multiply((uint64_t)kb, UINT64_C(1024), &bytes))
        {
            out->physical_total_bytes = bytes;
            out->known_fields |= HENKA_RESOURCE_PHYSICAL_TOTAL;
        }
        else if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1 &&
            resource_multiply((uint64_t)kb, UINT64_C(1024), &bytes))
        {
            out->physical_available_bytes = bytes;
            out->known_fields |= HENKA_RESOURCE_PHYSICAL_AVAILABLE;
        }
        if ((out->known_fields & (HENKA_RESOURCE_PHYSICAL_TOTAL | HENKA_RESOURCE_PHYSICAL_AVAILABLE)) ==
            (HENKA_RESOURCE_PHYSICAL_TOTAL | HENKA_RESOURCE_PHYSICAL_AVAILABLE)) break;
    }
    (void)fclose(file);
    /* Linux host availability does not measure cgroup/process commit limits.
     * Do not manufacture a process-specific figure from host statistics. */
}
#endif

henka_result henka_process_memory_query(henka_process_memory* out)
{
    henka_process_memory result = {0};
    if (out == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
#if defined(_WIN32)
    {
        PROCESS_MEMORY_COUNTERS_EX counters = {0};
        counters.cb = (DWORD)sizeof(counters);
        if (K32GetProcessMemoryInfo(GetCurrentProcess(),
            (PROCESS_MEMORY_COUNTERS*)&counters, (DWORD)sizeof(counters)))
        {
            result.resident_bytes = (uint64_t)counters.WorkingSetSize;
            result.peak_resident_bytes = (uint64_t)counters.PeakWorkingSetSize;
            result.private_commit_bytes = (uint64_t)counters.PrivateUsage;
            result.known_fields = HENKA_PROCESS_RESIDENT | HENKA_PROCESS_PEAK_RESIDENT |
                HENKA_PROCESS_PRIVATE_COMMIT;
        }
    }
#elif defined(__linux__)
    {
        FILE* file = fopen("/proc/self/status", "r");
        char line[256];
        if (file != NULL)
        {
            while (fgets(line, (int)sizeof(line), file) != NULL)
            {
                unsigned long long kb;
                uint64_t bytes;
                if (sscanf(line, "VmRSS: %llu kB", &kb) == 1 &&
                    resource_multiply((uint64_t)kb, UINT64_C(1024), &bytes))
                {
                    result.resident_bytes = bytes;
                    result.known_fields |= HENKA_PROCESS_RESIDENT | HENKA_PROCESS_RESIDENT_ESTIMATED;
                }
                else if (sscanf(line, "VmHWM: %llu kB", &kb) == 1 &&
                    resource_multiply((uint64_t)kb, UINT64_C(1024), &bytes))
                {
                    result.peak_resident_bytes = bytes;
                    result.known_fields |= HENKA_PROCESS_PEAK_RESIDENT | HENKA_PROCESS_RESIDENT_ESTIMATED;
                }
                if ((result.known_fields & (HENKA_PROCESS_RESIDENT | HENKA_PROCESS_PEAK_RESIDENT)) ==
                    (HENKA_PROCESS_RESIDENT | HENKA_PROCESS_PEAK_RESIDENT)) break;
            }
            (void)fclose(file);
        }
        /* Linux RSS counters are approximate. VmSize/VmData are not a
         * Windows-equivalent measurement of private committed memory. */
    }
#endif
    if ((result.known_fields & (HENKA_PROCESS_RESIDENT | HENKA_PROCESS_PEAK_RESIDENT)) ==
        (HENKA_PROCESS_RESIDENT | HENKA_PROCESS_PEAK_RESIDENT) &&
        result.peak_resident_bytes < result.resident_bytes)
    {
        result.known_fields &= ~(uint32_t)HENKA_PROCESS_PEAK_RESIDENT;
        result.peak_resident_bytes = 0U;
    }
    *out = result;
    return HENKA_SUCCESS;
}

henka_result henka_system_resources_query(henka_system_resources* out)
{
    henka_system_resources result = {0};
    if (out == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
#if defined(_WIN32)
    {
        MEMORYSTATUSEX memory = {0};
        const DWORD logical_processors = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        if (logical_processors != 0U)
        {
            result.logical_processors = (uint32_t)logical_processors;
            result.known_fields |= HENKA_RESOURCE_LOGICAL_PROCESSORS;
        }
        memory.dwLength = (DWORD)sizeof(memory);
        if (GlobalMemoryStatusEx(&memory))
        {
            result.physical_total_bytes = (uint64_t)memory.ullTotalPhys;
            result.physical_available_bytes = (uint64_t)memory.ullAvailPhys;
            result.commit_available_bytes = (uint64_t)memory.ullAvailPageFile;
            result.address_space_available_bytes = (uint64_t)memory.ullAvailVirtual;
            result.known_fields |= HENKA_RESOURCE_PHYSICAL_TOTAL |
                HENKA_RESOURCE_PHYSICAL_AVAILABLE | HENKA_RESOURCE_COMMIT_AVAILABLE |
                HENKA_RESOURCE_ADDRESS_SPACE_AVAILABLE;
        }
    }
#else
    {
        const long online = sysconf(_SC_NPROCESSORS_ONLN);
        if (online > 0 && (uint64_t)online <= UINT32_MAX)
        {
            result.logical_processors = (uint32_t)online;
            result.known_fields |= HENKA_RESOURCE_LOGICAL_PROCESSORS;
        }
    }
#if defined(__linux__)
    resources_read_linux_memory(&result);
#elif defined(__APPLE__)
    {
        uint64_t total = 0U;
        size_t length = sizeof(total);
        if (sysctlbyname("hw.memsize", &total, &length, NULL, 0U) == 0 &&
            length == sizeof(total) && total != 0U)
        {
            result.physical_total_bytes = total;
            result.known_fields |= HENKA_RESOURCE_PHYSICAL_TOTAL;
        }
    }
#endif
#endif
    if ((result.known_fields & (HENKA_RESOURCE_PHYSICAL_TOTAL | HENKA_RESOURCE_PHYSICAL_AVAILABLE)) ==
        (HENKA_RESOURCE_PHYSICAL_TOTAL | HENKA_RESOURCE_PHYSICAL_AVAILABLE) &&
        result.physical_available_bytes > result.physical_total_bytes)
    {
        result.known_fields &= ~(uint32_t)HENKA_RESOURCE_PHYSICAL_AVAILABLE;
        result.physical_available_bytes = 0U;
    }
    *out = result;
    return HENKA_SUCCESS;
}

henka_result henka_storage_resources_query(const char* directory, henka_storage_resources* out)
{
    henka_storage_resources result = {0};
    if (directory == NULL || directory[0] == '\0' || out == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
#if defined(_WIN32)
    {
        const int required = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, directory, -1, NULL, 0);
        wchar_t* wide;
        ULARGE_INTEGER available;
        ULARGE_INTEGER total;
        ULARGE_INTEGER volume_free;
        BOOL success;
        if (required <= 0 || (size_t)required > SIZE_MAX / sizeof(*wide)) return HENKA_ERROR_INVALID_ARGUMENT;
        wide = henka_malloc((size_t)required * sizeof(*wide));
        if (wide == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, directory, -1, wide, required) != required)
        {
            henka_free(wide);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        success = GetDiskFreeSpaceExW(wide, &available, &total, &volume_free);
        henka_free(wide);
        if (!success) return HENKA_ERROR_PLATFORM;
        /* Windows total is the caller-accessible total, possibly quota-limited. */
        result.volume_total_bytes = (uint64_t)total.QuadPart;
        result.available_to_caller_bytes = (uint64_t)available.QuadPart;
    }
#else
    {
        struct statvfs storage;
        uint64_t unit;
        if (statvfs(directory, &storage) != 0) return HENKA_ERROR_PLATFORM;
        unit = (uint64_t)storage.f_frsize;
        if (unit == 0U ||
            !resource_multiply((uint64_t)storage.f_blocks, unit, &result.volume_total_bytes) ||
            !resource_multiply((uint64_t)storage.f_bavail, unit, &result.available_to_caller_bytes))
            return HENKA_ERROR_NUMERIC_RANGE;
    }
#endif
    if (result.available_to_caller_bytes > result.volume_total_bytes) return HENKA_ERROR_PLATFORM;
    *out = result;
    return HENKA_SUCCESS;
}

bool henka_system_resources_working_bytes(const henka_system_resources* resources,
    uint64_t reserve_bytes, uint64_t* out_bytes)
{
    uint64_t available = UINT64_MAX;
    bool known = false;
    if (resources == NULL || out_bytes == NULL) return false;
    if (resources->known_fields & HENKA_RESOURCE_PHYSICAL_AVAILABLE)
    {
        available = resources->physical_available_bytes;
        known = true;
    }
    if (resources->known_fields & HENKA_RESOURCE_COMMIT_AVAILABLE)
    {
        if (resources->commit_available_bytes < available) available = resources->commit_available_bytes;
        known = true;
    }
    if (resources->known_fields & HENKA_RESOURCE_ADDRESS_SPACE_AVAILABLE)
    {
        if (resources->address_space_available_bytes < available) available = resources->address_space_available_bytes;
        known = true;
    }
    if (!known) return false;
    *out_bytes = available > reserve_bytes ? available - reserve_bytes : 0U;
    return true;
}
