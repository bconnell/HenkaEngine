#include <henka/celestial_asset.h>
#include <henka/persistence.h>
#include <henka/memory.h>

#include <float.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

_Static_assert(CHAR_BIT == 8 && FLT_RADIX == 2 && sizeof(float) == 4 &&
    FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128 && sizeof(double) == 8 &&
    DBL_MANT_DIG == 53 && DBL_MAX_EXP == 1024, "HCLK requires IEEE binary32 and binary64");

static void write_bits(unsigned char* p, uint64_t value, unsigned int count)
{
    for (unsigned int i = 0; i < count; ++i)
        p[i] = (unsigned char)(value >> (8U * i));
}

static uint64_t read_bits(const unsigned char* p, unsigned int count)
{
    uint64_t value = 0;
    for (unsigned int i = 0; i < count; ++i)
        value |= (uint64_t)p[i] << (8U * i);
    return value;
}

static void write_double(unsigned char* p, double value)
{
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    write_bits(p, bits, 8U);
}

static double read_double(const unsigned char* p)
{
    const uint64_t bits = read_bits(p, 8U);
    double value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static void write_float(unsigned char* p, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    write_bits(p, bits, 4U);
}

static float read_float(const unsigned char* p)
{
    const uint32_t bits = (uint32_t)read_bits(p, 4U);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static uint32_t crc32(const unsigned char* p, size_t size)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size; ++i)
    {
        crc ^= p[i];
        for (unsigned int j = 0; j < 8U; ++j)
            crc = (crc >> 1U) ^ ((crc & 1U) ? UINT32_C(0xedb88320) : 0U);
    }
    return ~crc;
}

henka_result henka_celestial_asset_encode(const henka_celestial_clock* clock,
    void* bytes, size_t capacity)
{
    henka_celestial_sample sample;
    unsigned char candidate[HENKA_CELESTIAL_ASSET_BYTES];
    if (clock == NULL || bytes == NULL ||
        henka_celestial_clock_sample(clock, clock->offset_seconds, &sample) != HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (capacity < sizeof(candidate)) return HENKA_ERROR_LIMIT;
    memcpy(candidate, "HCLK", 4U);
    write_bits(candidate + 4U, HENKA_CELESTIAL_ASSET_VERSION, 4U);
    write_double(candidate + 8U, clock->epoch_julian_date);
    write_double(candidate + 16U, clock->latitude_degrees);
    write_double(candidate + 24U, clock->longitude_degrees);
    write_float(candidate + 32U, clock->peak_sun_intensity);
    write_float(candidate + 36U, clock->full_moon_intensity);
    write_bits(candidate + 40U, (uint64_t)clock->offset_seconds, 8U);
    write_bits(candidate + 48U, crc32(candidate, 48U), 4U);
    memcpy(bytes, candidate, sizeof(candidate));
    return HENKA_SUCCESS;
}

henka_result henka_celestial_asset_decode(const void* bytes, size_t size,
    henka_celestial_clock* clock)
{
    const unsigned char* p = bytes;
    henka_celestial_clock candidate = {0};
    henka_celestial_sample sample;
    if (bytes == NULL || clock == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    if (size != HENKA_CELESTIAL_ASSET_BYTES || memcmp(p, "HCLK", 4U) != 0 ||
        read_bits(p + 4U, 4U) != HENKA_CELESTIAL_ASSET_VERSION ||
        read_bits(p + 48U, 4U) != crc32(p, 48U))
        return HENKA_ERROR_ASSET_SOURCE;
    candidate.epoch_julian_date = read_double(p + 8U);
    candidate.latitude_degrees = read_double(p + 16U);
    candidate.longitude_degrees = read_double(p + 24U);
    candidate.peak_sun_intensity = read_float(p + 32U);
    candidate.full_moon_intensity = read_float(p + 36U);
    const uint64_t offset = read_bits(p + 40U, 8U);
    candidate.offset_seconds = offset <= (uint64_t)INT64_MAX ? (int64_t)offset :
        -1 - (int64_t)(UINT64_MAX - offset);
    if (henka_celestial_clock_sample(&candidate, candidate.offset_seconds, &sample) != HENKA_SUCCESS)
        return HENKA_ERROR_ASSET_SOURCE;
    *clock = candidate;
    return HENKA_SUCCESS;
}

static FILE* open_file(const char* path, const char* mode)
{
#if defined(_WIN32)
    FILE* file = NULL;
    if (fopen_s(&file, path, mode) != 0) return NULL;
    return file;
#else
    return fopen(path, mode);
#endif
}

henka_result henka_celestial_asset_save(const henka_celestial_clock* clock,
    const char* root, const char* relative)
{
    static const char suffix[] = ".hclk-tmp";
    unsigned char bytes[HENKA_CELESTIAL_ASSET_BYTES];
    char *path = NULL, *temporary = NULL, *relative_temp = NULL;
    FILE* file = NULL;
    bool owns = false;
    if (root == NULL || relative == NULL || *relative == '\0') return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r = henka_celestial_asset_encode(clock, bytes, sizeof(bytes));
    if (r != HENKA_SUCCESS) return r;
    r = henka_path_resolve_confined(root, relative, &path);
    if (r != HENKA_SUCCESS) goto cleanup;
    const size_t length = strlen(relative);
    if (length > SIZE_MAX - sizeof(suffix)) { r = HENKA_ERROR_LIMIT; goto cleanup; }
    relative_temp = henka_malloc(length + sizeof(suffix));
    if (relative_temp == NULL) { r = HENKA_ERROR_OUT_OF_MEMORY; goto cleanup; }
    memcpy(relative_temp, relative, length);
    memcpy(relative_temp + length, suffix, sizeof(suffix));
    r = henka_path_resolve_confined(root, relative_temp, &temporary);
    if (r != HENKA_SUCCESS) goto cleanup;
    r = henka_path_ensure_parent_directory(path);
    if (r != HENKA_SUCCESS) goto cleanup;
    file = open_file(temporary, "wbx");
    if (file == NULL) { r = HENKA_ERROR_PLATFORM; goto cleanup; }
    owns = true;
    if (fwrite(bytes, 1U, sizeof(bytes), file) != sizeof(bytes) || fflush(file) != 0)
    { r = HENKA_ERROR_PLATFORM; goto cleanup; }
    if (fclose(file) != 0) { file = NULL; r = HENKA_ERROR_PLATFORM; goto cleanup; }
    file = NULL;
    r = henka_file_atomic_replace(temporary, path);
    if (r == HENKA_SUCCESS) owns = false;
cleanup:
    if (file != NULL) (void)fclose(file);
    if (owns) (void)remove(temporary);
    henka_free(relative_temp);
    henka_free(temporary);
    henka_free(path);
    return r;
}

henka_result henka_celestial_asset_load(const char* root, const char* relative,
    henka_celestial_clock* clock)
{
    unsigned char bytes[HENKA_CELESTIAL_ASSET_BYTES];
    char* path = NULL;
    if (root == NULL || relative == NULL || *relative == '\0' || clock == NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r = henka_path_resolve_confined(root, relative, &path);
    if (r != HENKA_SUCCESS) { henka_free(path); return r; }
    FILE* file = open_file(path, "rb");
    henka_free(path);
    if (file == NULL) return HENKA_ERROR_PLATFORM;
    const size_t size = fread(bytes, 1U, sizeof(bytes), file);
    const int extra = fgetc(file);
    r = ferror(file) ? HENKA_ERROR_PLATFORM : extra != EOF ? HENKA_ERROR_ASSET_SOURCE : HENKA_SUCCESS;
    if (fclose(file) != 0) r = HENKA_ERROR_PLATFORM;
    if (r != HENKA_SUCCESS) return r;
    return henka_celestial_asset_decode(bytes, size, clock);
}
