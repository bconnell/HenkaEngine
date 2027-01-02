#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <henka/persistence.h>
#include "persistence_stream.h"
#include "checked.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <limits.h>
#include <math.h>
#include <stdint.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <fcntl.h>
#include <io.h>
#include <direct.h>
#include <share.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <henka/log.h>
#include <henka/memory.h>
#include <henka/core.h>

typedef struct henka_settings_entry
{
    char* key;
    char* value;
} henka_settings_entry;

struct henka_settings
{
    henka_settings_entry* entries;
    size_t count;
    size_t capacity;
    size_t* index;
    size_t index_capacity;
};

struct henka_save_data
{
    int version;
    char* scene_id;
    henka_vec3 camera_position;
    float camera_yaw_radians;
    float camera_pitch_radians;
    henka_settings* flags;
};

static FILE* henka_persistence_open_file(const char* path, const char* mode)
{
    FILE* file = NULL;
#ifdef _WIN32
    if (fopen_s(&file, path, mode) != 0)
    {
        return NULL;
    }
#else
    file = fopen(path, mode);
#endif
    return file;
}

static bool henka_persistence_ensure_directory_component(const char* path)
{
#ifdef _WIN32
    if (_mkdir(path) == 0) return true;
    if (errno != EEXIST) return false;
    const DWORD attributes = GetFileAttributesA(path);
    return attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat status;
    if (mkdir(path, 0777) == 0) return true;
    return errno == EEXIST && stat(path, &status) == 0 && S_ISDIR(status.st_mode);
#endif
}

henka_result henka_persistence_create_directory_tree(const char* path)
{
    char* mutable_path;
    size_t length;
    size_t index;

    if (path == NULL || path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    length = strlen(path);
    mutable_path = henka_malloc(length + 1U);
    if (mutable_path == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    memcpy(mutable_path, path, length + 1U);

    for (index = 1U; index <= length; ++index)
    {
        if (mutable_path[index] != '\0' && mutable_path[index] != '/' && mutable_path[index] != '\\')
        {
            continue;
        }
        mutable_path[index] = '\0';
        if (mutable_path[0] != '\0' &&
#ifdef _WIN32
            !(length >= 2U && index == 2U && mutable_path[1] == ':') &&
#endif
            !henka_persistence_ensure_directory_component(mutable_path))
        {
            henka_free(mutable_path);
            return HENKA_ERROR_PLATFORM;
        }
        mutable_path[index] = path[index];
    }

    if (!henka_persistence_ensure_directory_component(mutable_path))
    {
        henka_free(mutable_path);
        return HENKA_ERROR_PLATFORM;
    }

    henka_free(mutable_path);
    return HENKA_SUCCESS;
}

static bool henka_path_is_separator(char character)
{
    return character == '/' || character == '\\';
}

/* Keep an absolute root when trimming redundant trailing separators.
 * A bare drive designator (C:) is not a rooted drive path. */
static size_t henka_path_root_prefix_length(const char* path, size_t length)
{
    if (length >= 3U &&
        ((path[0] >= 'A' && path[0] <= 'Z') ||
            (path[0] >= 'a' && path[0] <= 'z')) &&
        path[1] == ':' && henka_path_is_separator(path[2]))
    {
        return 3U;
    }
    return length != 0U && henka_path_is_separator(path[0]) ? 1U : 0U;
}

static bool henka_path_is_absolute(const char* path)
{
    if (path == NULL || path[0] == '\0')
    {
        return false;
    }

    if (((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':')
    {
        return true;
    }

    if (henka_path_is_separator(path[0]) && henka_path_is_separator(path[1]))
    {
        return true;
    }

    return henka_path_is_separator(path[0]);
}

#define HENKA_SETTINGS_MAX_KEY_LENGTH 127U
#define HENKA_SETTINGS_MAX_VALUE_LENGTH 767U
#define HENKA_SAVE_SLOT_MAX_LENGTH 64U
#define HENKA_SAVE_FLAG_PREFIX "flag."
#define HENKA_SAVE_FLAG_PREFIX_LENGTH 5U
#define HENKA_SAVE_FLAG_MAX_KEY_LENGTH (HENKA_SETTINGS_MAX_KEY_LENGTH - HENKA_SAVE_FLAG_PREFIX_LENGTH)
#define HENKA_PERSISTENCE_TEMP_SUFFIX ".henka-tmp"

static bool henka_ascii_equals_ignore_case(const char* left, size_t left_length, const char* right)
{
    size_t index;
    size_t right_length;

    if (left == NULL || right == NULL)
    {
        return false;
    }

    right_length = strlen(right);
    if (left_length != right_length)
    {
        return false;
    }

    for (index = 0U; index < left_length; ++index)
    {
        if (tolower((unsigned char)left[index]) != tolower((unsigned char)right[index]))
        {
            return false;
        }
    }

    return true;
}

static bool henka_windows_name_is_reserved(const char* name, size_t length)
{
    size_t base_length;
    size_t index;

    if (name == NULL || length == 0U)
    {
        return false;
    }

    base_length = length;
    for (index = 0U; index < length; ++index)
    {
        if (name[index] == '.')
        {
            base_length = index;
            break;
        }
    }

    if (henka_ascii_equals_ignore_case(name, base_length, "CON") ||
        henka_ascii_equals_ignore_case(name, base_length, "PRN") ||
        henka_ascii_equals_ignore_case(name, base_length, "AUX") ||
        henka_ascii_equals_ignore_case(name, base_length, "NUL"))
    {
        return true;
    }

    if (base_length == 4U &&
        tolower((unsigned char)name[0]) == 'c' &&
        tolower((unsigned char)name[1]) == 'o' &&
        tolower((unsigned char)name[2]) == 'm' &&
        name[3] >= '1' && name[3] <= '9')
    {
        return true;
    }

    if (base_length == 4U &&
        tolower((unsigned char)name[0]) == 'l' &&
        tolower((unsigned char)name[1]) == 'p' &&
        tolower((unsigned char)name[2]) == 't' &&
        name[3] >= '1' && name[3] <= '9')
    {
        return true;
    }

    return false;
}

static bool henka_settings_key_is_valid(const char* key)
{
    size_t index;
    size_t length;

    if (key == NULL)
    {
        return false;
    }

    length = strlen(key);
    if (length == 0U || length > HENKA_SETTINGS_MAX_KEY_LENGTH)
    {
        return false;
    }

    for (index = 0U; index < length; ++index)
    {
        unsigned char character = (unsigned char)key[index];
        if (!isalnum(character) && character != '.' && character != '_' && character != '-')
        {
            return false;
        }
    }

    return true;
}

static bool henka_save_flag_key_is_valid(const char* key)
{
    return henka_settings_key_is_valid(key) &&
        strlen(key) <= HENKA_SAVE_FLAG_MAX_KEY_LENGTH;
}

static bool henka_settings_value_is_valid(const char* value)
{
    size_t index;
    size_t length;

    if (value == NULL)
    {
        return false;
    }

    length = strlen(value);
    if (length > HENKA_SETTINGS_MAX_VALUE_LENGTH)
    {
        return false;
    }

    for (index = 0U; index < length; ++index)
    {
        unsigned char character = (unsigned char)value[index];
        if (character < 0x20U || character == 0x7fU)
        {
            return false;
        }
    }

    return true;
}

static bool henka_save_slot_name_is_valid(const char* slot_name)
{
    size_t index;
    size_t length;

    if (slot_name == NULL)
    {
        return false;
    }

    length = strlen(slot_name);
    if (length == 0U || length > HENKA_SAVE_SLOT_MAX_LENGTH)
    {
        return false;
    }

    for (index = 0U; index < length; ++index)
    {
        unsigned char character = (unsigned char)slot_name[index];
        if (!isalnum(character) && character != '_' && character != '-')
        {
            return false;
        }
    }

    return !henka_windows_name_is_reserved(slot_name, length);
}

static bool henka_relative_path_is_confined(const char* relative_path)
{
    const char* cursor;
    const char* segment_start;

    if (relative_path == NULL || relative_path[0] == '\0' || henka_path_is_absolute(relative_path))
    {
        return false;
    }

    cursor = relative_path;
    segment_start = relative_path;

    for (;;)
    {
        unsigned char character = (unsigned char)*cursor;
        bool at_end = character == '\0';
        bool at_separator = !at_end && henka_path_is_separator((char)character);

        if (!at_end && !at_separator)
        {
            if (character < 0x20U || character == 0x7fU ||
                character == ':' || character == '<' || character == '>' ||
                character == '"' || character == '|' || character == '?' || character == '*')
            {
                return false;
            }

            ++cursor;
            continue;
        }

        {
            size_t segment_length = (size_t)(cursor - segment_start);
            char last_character;

            if (segment_length == 0U)
            {
                return false;
            }

            last_character = segment_start[segment_length - 1U];
            if ((segment_length == 1U && segment_start[0] == '.') ||
                (segment_length == 2U && segment_start[0] == '.' && segment_start[1] == '.') ||
                last_character == '.' || last_character == ' ' ||
                henka_windows_name_is_reserved(segment_start, segment_length))
            {
                return false;
            }
        }

        if (at_end)
        {
            break;
        }

        segment_start = cursor + 1;
        ++cursor;
    }

    return true;
}

bool henka_persistence_is_canonical_relative_path(const char* relative)
{
    return henka_relative_path_is_confined(relative)&&strchr(relative,'\\')==NULL;
}

static bool henka_parse_int_value(const char* value, int* out_value)
{
    char* end;
    long parsed;

    if (value == NULL || out_value == NULL)
    {
        return false;
    }

    errno = 0;
    parsed = strtol(value, &end, 10);
    if (errno != 0 || end == value || *end != '\0' || parsed < INT_MIN || parsed > INT_MAX)
    {
        return false;
    }

    *out_value = (int)parsed;
    return true;
}

static bool henka_parse_float_value(const char* value, float* out_value)
{
    char* end;
    float parsed;

    if (value == NULL || out_value == NULL)
    {
        return false;
    }

    errno = 0;
    parsed = strtof(value, &end);
    if (errno != 0 || end == value || *end != '\0' || !isfinite(parsed))
    {
        return false;
    }

    *out_value = parsed;
    return true;
}

static bool henka_parse_bool_value(const char* value, bool* out_value)
{
    if (value == NULL || out_value == NULL)
    {
        return false;
    }

    if (henka_ascii_equals_ignore_case(value, strlen(value), "true") ||
        strcmp(value, "1") == 0 ||
        henka_ascii_equals_ignore_case(value, strlen(value), "yes") ||
        henka_ascii_equals_ignore_case(value, strlen(value), "on"))
    {
        *out_value = true;
        return true;
    }

    if (henka_ascii_equals_ignore_case(value, strlen(value), "false") ||
        strcmp(value, "0") == 0 ||
        henka_ascii_equals_ignore_case(value, strlen(value), "no") ||
        henka_ascii_equals_ignore_case(value, strlen(value), "off"))
    {
        *out_value = false;
        return true;
    }

    return false;
}

static void henka_settings_clear(henka_settings* settings)
{
    size_t index;

    if (settings == NULL)
    {
        return;
    }

    for (index = 0U; index < settings->count; ++index)
    {
        henka_free(settings->entries[index].key);
        henka_free(settings->entries[index].value);
    }

    henka_free(settings->entries);
    henka_free(settings->index);
    *settings = (henka_settings){0};
}

static void henka_settings_move_assign(henka_settings* destination, henka_settings* source)
{
    henka_settings_clear(destination);
    *destination = *source;
    *source = (henka_settings){0};
}

static void henka_save_data_swap(henka_save_data* left, henka_save_data* right)
{
    henka_save_data temporary = *left;
    *left = *right;
    *right = temporary;
}

static henka_result henka_persistence_open_reserved_temp_file(
    const char* path,
    char** out_temp_path,
    FILE** out_file)
{
    char* temp_path;
    size_t path_length;
    size_t capacity;
    unsigned long process_id;
    unsigned int attempt;

    if (path == NULL || path[0] == '\0' ||
        out_temp_path == NULL || out_file == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    path_length = strlen(path);
    if (path_length > SIZE_MAX - 64U)
    {
        return HENKA_ERROR_LIMIT;
    }
    capacity = path_length + 64U;
    temp_path = henka_malloc(capacity);
    if (temp_path == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    *out_temp_path = NULL;
    *out_file = NULL;
#ifdef _WIN32
    process_id = (unsigned long)GetCurrentProcessId();
#else
    process_id = (unsigned long)getpid();
#endif

    /* Prefer the historic sibling name when available. If it is already
     * owned by a project file or another writer, reserve a distinct sibling
     * without opening, truncating, or removing that existing path. */
    for (attempt = 0U; attempt < 128U; ++attempt)
    {
        int written;
        int descriptor;
        FILE* file;

        if (attempt == 0U)
        {
            written = snprintf(
                temp_path,
                capacity,
                "%s%s",
                path,
                HENKA_PERSISTENCE_TEMP_SUFFIX);
        }
        else
        {
            written = snprintf(
                temp_path,
                capacity,
                "%s%s.%lu.%u",
                path,
                HENKA_PERSISTENCE_TEMP_SUFFIX,
                process_id,
                attempt);
        }
        if (written < 0 || (size_t)written >= capacity)
        {
            henka_free(temp_path);
            return HENKA_ERROR_LIMIT;
        }

#ifdef _WIN32
        {
            int open_error = _sopen_s(
                &descriptor,
                temp_path,
                _O_BINARY | _O_CREAT | _O_EXCL | _O_WRONLY,
                _SH_DENYNO,
                _S_IREAD | _S_IWRITE);
            if (open_error != 0)
            {
                errno = open_error;
                descriptor = -1;
            }
        }
#else
        descriptor = open(
            temp_path,
            O_CREAT | O_EXCL | O_WRONLY,
            0600);
#endif
        if (descriptor < 0)
        {
            if (errno == EEXIST)
            {
                continue;
            }
#ifdef _WIN32
            /* The CRT can report EACCES for CREATE_NEW against an existing
             * directory. Only classify it as a collision when the name is
             * independently observed to exist. Never open or remove it. */
            if (errno == EACCES &&
                GetFileAttributesA(temp_path) != INVALID_FILE_ATTRIBUTES)
            {
                continue;
            }
#endif
            henka_free(temp_path);
            return HENKA_ERROR_PLATFORM;
        }

#ifdef _WIN32
        file = _fdopen(descriptor, "wb");
#else
        file = fdopen(descriptor, "wb");
#endif
        if (file == NULL)
        {
#ifdef _WIN32
            (void)_close(descriptor);
#else
            (void)close(descriptor);
#endif
            (void)remove(temp_path);
            henka_free(temp_path);
            return HENKA_ERROR_UNKNOWN;
        }

        *out_temp_path = temp_path;
        *out_file = file;
        return HENKA_SUCCESS;
    }

    henka_free(temp_path);
    return HENKA_ERROR_LIMIT;
}

static henka_result henka_persistence_flush_file(FILE* file)
{
    if (file == NULL || fflush(file) != 0)
    {
        return HENKA_ERROR_UNKNOWN;
    }

#ifdef _WIN32
    if (_commit(_fileno(file)) != 0)
    {
        return HENKA_ERROR_UNKNOWN;
    }
#else
    if (fsync(fileno(file)) != 0)
    {
        return HENKA_ERROR_UNKNOWN;
    }
#endif

    return HENKA_SUCCESS;
}

henka_result henka_file_atomic_replace(
    const char* prepared_path,
    const char* destination_path)
{
    if (prepared_path == NULL || prepared_path[0] == '\0' ||
        destination_path == NULL || destination_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
#ifdef _WIN32
    if (!MoveFileExA(
            prepared_path,
            destination_path,
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        return HENKA_ERROR_PLATFORM;
    }
#else
    if (rename(prepared_path, destination_path) != 0)
    {
        return HENKA_ERROR_PLATFORM;
    }
#endif

    return HENKA_SUCCESS;
}

static henka_result henka_persistence_write_atomic_stream_mode(const char* path,
    henka_persistence_stream_writer writer,const void* context,bool replace)
{
    if (!path || !path[0] || !writer) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r = henka_path_ensure_parent_directory(path);
    if (r != HENKA_SUCCESS) return r;
    FILE* file = NULL;
    char* temporary = NULL;
    r = henka_persistence_open_reserved_temp_file(path, &temporary, &file);
    if (r != HENKA_SUCCESS) return r;
    r = writer(file, context);
    if (r == HENKA_SUCCESS) r = henka_persistence_flush_file(file);
    if (fclose(file) != 0 && r == HENKA_SUCCESS) r = HENKA_ERROR_ASSET_SOURCE;
    if (r == HENKA_SUCCESS)
        r=replace ? henka_file_atomic_replace(temporary,path) : henka_file_publish_new(temporary,path);
    if (r != HENKA_SUCCESS || !replace) (void)remove(temporary);
    henka_free(temporary);
    return r;
}

henka_result henka_persistence_write_atomic_stream(const char* path,
    henka_persistence_stream_writer writer,const void* context)
{
    return henka_persistence_write_atomic_stream_mode(path,writer,context,true);
}

henka_result henka_persistence_write_atomic_stream_new(const char* path,
    henka_persistence_stream_writer writer,const void* context)
{
    return henka_persistence_write_atomic_stream_mode(path,writer,context,false);
}

bool henka_persistence_ranges_overlap(const void* a, size_t n, const void* b, size_t m)
{
    const uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    return n && m && (x <= y ? y - x < n : x - y < m);
}

/* Inspect paths using the same native path encoding as runtime file I/O.
 * The supplied root is trusted; only relative descendants are inspected.
 * Keep the normalized string intact after each component check. */
static henka_result henka_confined_file_check(char* path, size_t relative_length, bool allow_missing, bool* exists)
{
    const size_t length = strlen(path);
    if (relative_length == 0U || relative_length > length)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i = length - relative_length; i <= length; ++i)
    {
        if (path[i] != '/' && path[i] != '\0') continue;
        const bool final = i == length;
        const char saved = path[i];
        bool missing = false, valid = false;
        path[i] = '\0';
#ifdef _WIN32
        const DWORD attributes = GetFileAttributesA(path);
        if (attributes == INVALID_FILE_ATTRIBUTES)
        {
            const DWORD error = GetLastError();
            missing = error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
        }
        else
        {
            valid = (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) == 0U &&
                ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0U) != final;
        }
#else
        struct stat information;
        if (lstat(path, &information) != 0)
            missing = errno == ENOENT;
        else
            valid = final ? S_ISREG(information.st_mode) : S_ISDIR(information.st_mode);
#endif
        path[i] = saved;
        if (!valid && !(allow_missing && missing))
            return HENKA_ERROR_PLATFORM;
        if (final && exists != NULL) *exists = valid;
    }
    return HENKA_SUCCESS;
}

static henka_result henka_path_resolve_confined_file_impl(const char* root, const char* relative,
    bool allow_missing, char** out_path, bool* exists)
{
    if (exists) *exists = false;
    if (!out_path) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_path = NULL;
    if (!root || !*root || !relative || !*relative)
        return HENKA_ERROR_INVALID_ARGUMENT;
    char* path = NULL;
    henka_result r = henka_path_resolve_confined(root, relative, &path);
    if (r == HENKA_SUCCESS)
        r = henka_confined_file_check(path, strlen(relative), allow_missing, exists);
    if (r == HENKA_SUCCESS) *out_path = path;
    else henka_free(path);
    return r;
}

henka_result henka_path_resolve_confined_file(const char* root, const char* relative,
    bool allow_missing, char** out_path)
{
    return henka_path_resolve_confined_file_impl(root, relative, allow_missing, out_path, NULL);
}

henka_result henka_path_probe_confined_file(const char* root, const char* relative,
    char** out_path, bool* exists)
{
    if (!exists)
    {
        if (out_path) *out_path = NULL;
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_path_resolve_confined_file_impl(root, relative, true, out_path, exists);
}

henka_result henka_persistence_read_confined_bytes(const char* root, const char* relative,
    void* bytes, size_t limit, size_t* out_size)
{
    if (!root || !relative || !*relative || !bytes || !limit || !out_size ||
        henka_persistence_ranges_overlap(bytes, limit, out_size, sizeof(*out_size)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    char* path = NULL;
    henka_result r = henka_path_resolve_confined_file(root, relative, false, &path);
    if (r != HENKA_SUCCESS) { henka_free(path); return r; }
    FILE* file = henka_persistence_open_file(path, "rb");
    henka_free(path);
    if (!file) return HENKA_ERROR_PLATFORM;
    const size_t size = fread(bytes, 1U, limit, file);
    const int extra = fgetc(file);
    r = ferror(file) ? HENKA_ERROR_PLATFORM : extra != EOF ? HENKA_ERROR_LIMIT : HENKA_SUCCESS;
    if (fclose(file) != 0) r = HENKA_ERROR_PLATFORM;
    if (r == HENKA_SUCCESS) *out_size = size;
    return r;
}

henka_result henka_persistence_write_confined_asset(const char* root, const char* relative,
    const char* suffix, const void* source, void* bytes, size_t capacity,
    henka_persistence_asset_encoder encode, bool replace)
{
    char *path = NULL, *temporary = NULL, *relative_temp = NULL;
    FILE* file = NULL;
    size_t size = 0U, length, suffix_length, total;
    bool owns = false;
    if (!root || !relative || !*relative || !suffix || !*suffix || !bytes || !capacity || !encode)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r = henka_path_resolve_confined_file(root, relative, true, &path);
    if (r != HENKA_SUCCESS) goto cleanup;
    length = strlen(relative);
    suffix_length = strlen(suffix);
    if (!henka_checked_size_add(length, suffix_length, &total) ||
        !henka_checked_size_add(total, 1U, &total))
    { r = HENKA_ERROR_LIMIT; goto cleanup; }
    relative_temp = henka_malloc(total);
    if (!relative_temp) { r = HENKA_ERROR_OUT_OF_MEMORY; goto cleanup; }
    memcpy(relative_temp, relative, length);
    memcpy(relative_temp + length, suffix, suffix_length + 1U);
    r = henka_path_resolve_confined_file(root, relative_temp, true, &temporary);
    if (r != HENKA_SUCCESS) goto cleanup;
    r = encode(source, bytes, capacity, &size);
    if (r != HENKA_SUCCESS) goto cleanup;
    if (size > capacity) { r = HENKA_ERROR_INVALID_STATE; goto cleanup; }
    r = henka_path_ensure_parent_directory(path);
    if (r == HENKA_SUCCESS) r = henka_confined_file_check(path, length, true, NULL);
    if (r == HENKA_SUCCESS) r = henka_confined_file_check(temporary, total - 1U, true, NULL);
    if (r != HENKA_SUCCESS) goto cleanup;
    file = henka_persistence_open_file(temporary, "wbx");
    if (!file) { r = HENKA_ERROR_PLATFORM; goto cleanup; }
    owns = true;
    if (fwrite(bytes, 1U, size, file) != size ||
        henka_persistence_flush_file(file) != HENKA_SUCCESS)
    { r = HENKA_ERROR_PLATFORM; goto cleanup; }
    if (fclose(file) != 0) { file = NULL; r = HENKA_ERROR_PLATFORM; goto cleanup; }
    file = NULL;
    r = replace ? henka_file_atomic_replace(temporary, path) : henka_file_publish_new(temporary, path);
    if (r == HENKA_SUCCESS && replace) owns = false;
cleanup:
    if (file) (void)fclose(file);
    if (owns) (void)remove(temporary);
    henka_free(relative_temp); henka_free(temporary); henka_free(path);
    return r;
}

static char* henka_duplicate_string(const char* value)
{
    char* copy;
    size_t length;

    if (value == NULL)
    {
        return NULL;
    }

    length = strlen(value);
    copy = henka_malloc(length + 1U);
    if (copy == NULL)
    {
        return NULL;
    }

    memcpy(copy, value, length + 1U);
    return copy;
}

static char* henka_duplicate_range(const char* start, size_t length)
{
    char* copy;

    copy = henka_malloc(length + 1U);
    if (copy == NULL)
    {
        return NULL;
    }

    if (length > 0U)
    {
        memcpy(copy, start, length);
    }

    copy[length] = '\0';
    return copy;
}

static char* henka_trimmed_copy(const char* value)
{
    const char* end;
    const char* start;

    if (value == NULL)
    {
        return NULL;
    }

    start = value;
    while (*start != '\0' && isspace((unsigned char)*start))
    {
        ++start;
    }

    end = start + strlen(start);
    while (end > start && isspace((unsigned char)*(end - 1)))
    {
        --end;
    }

    return henka_duplicate_range(start, (size_t)(end - start));
}

/* Entries retain insertion order for deterministic serialization. The
 * auxiliary open-addressed index stores entry offsets plus one, so an
 * entries realloc never invalidates the index. Load factor stays <= 1/2. */
static size_t henka_settings_hash(const char* key)
{
    uint64_t hash=UINT64_C(14695981039346656037);
    for (const unsigned char* p=(const unsigned char*)key;*p;++p)
    {
        hash^=*p;
        hash*=UINT64_C(1099511628211);
    }
    return (size_t)(hash^(hash>>32U));
}

static size_t henka_settings_index_slot(const henka_settings* settings,const char* key)
{
    size_t slot=henka_settings_hash(key)%settings->index_capacity;
    while (settings->index[slot] &&
        strcmp(settings->entries[settings->index[slot]-1U].key,key)!=0)
        slot=slot+1U==settings->index_capacity?0U:slot+1U;
    return slot;
}

static void henka_settings_reindex(henka_settings* settings)
{
    memset(settings->index,0,settings->index_capacity*sizeof(*settings->index));
    for (size_t i=0U;i<settings->count;++i)
        settings->index[henka_settings_index_slot(settings,settings->entries[i].key)]=i+1U;
}

static henka_settings_entry* henka_settings_find_entry(const henka_settings* settings,const char* key)
{
    if (!settings || !key || !settings->index_capacity) return NULL;
    const size_t value=settings->index[henka_settings_index_slot(settings,key)];
    return value?&settings->entries[value-1U]:NULL;
}

static henka_result henka_settings_ensure_capacity(henka_settings* settings)
{
    size_t required;
    if (!henka_checked_size_add(settings->count,1U,&required))
        return HENKA_ERROR_LIMIT;
    if (required>settings->capacity)
    {
        size_t capacity,bytes;
        if (!henka_checked_capacity(settings->capacity,required,8U,
                SIZE_MAX/sizeof(*settings->entries),&capacity) ||
            !henka_checked_size_multiply(capacity,sizeof(*settings->entries),&bytes))
            return HENKA_ERROR_LIMIT;
        henka_settings_entry* entries=henka_realloc(settings->entries,bytes);
        if (!entries) return HENKA_ERROR_OUT_OF_MEMORY;
        settings->entries=entries;
        settings->capacity=capacity;
    }
    if (required>settings->index_capacity/2U)
    {
        size_t slots,capacity;
        if (!henka_checked_size_multiply(required,2U,&slots) ||
            !henka_checked_capacity(settings->index_capacity,slots,16U,
                SIZE_MAX/sizeof(*settings->index),&capacity))
            return HENKA_ERROR_LIMIT;
        size_t* index=henka_calloc(capacity,sizeof(*index));
        if (!index) return HENKA_ERROR_OUT_OF_MEMORY;
        henka_free(settings->index);
        settings->index=index;
        settings->index_capacity=capacity;
        henka_settings_reindex(settings);
    }
    return HENKA_SUCCESS;
}

henka_result henka_path_resolve(const char* base_path, const char* relative_path, char** out_path)
{
    size_t allocation_size;
    size_t base_length;
    bool needs_separator;
    size_t relative_length;
    char* resolved_path;

    if (relative_path == NULL || out_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_path = NULL;

    if (base_path == NULL || base_path[0] == '\0' || henka_path_is_absolute(relative_path))
    {
        resolved_path = henka_duplicate_string(relative_path);
        if (resolved_path == NULL)
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }

        *out_path = resolved_path;
        return HENKA_SUCCESS;
    }

    base_length = strlen(base_path);
    relative_length = strlen(relative_path);

    const size_t root_length = henka_path_root_prefix_length(base_path, base_length);
    while (base_length > root_length && henka_path_is_separator(base_path[base_length - 1U]))
    {
        --base_length;
    }

    needs_separator = base_length > 0U && relative_length > 0U &&
        !henka_path_is_separator(base_path[base_length - 1U]) &&
        !henka_path_is_separator(relative_path[0]);
    if (!henka_checked_size_add(base_length, relative_length, &allocation_size) ||
        !henka_checked_size_add(allocation_size, needs_separator ? 2U : 1U, &allocation_size))
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    resolved_path = henka_malloc(allocation_size);
    if (resolved_path == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    memcpy(resolved_path, base_path, base_length);
    if (needs_separator)
    {
        resolved_path[base_length] = '/';
        memcpy(resolved_path + base_length + 1U, relative_path, relative_length + 1U);
    }
    else
    {
        memcpy(resolved_path + base_length, relative_path, relative_length + 1U);
    }

    *out_path = resolved_path;
    return HENKA_SUCCESS;
}

henka_result henka_path_resolve_confined(const char* base_path, const char* relative_path, char** out_path)
{
    size_t index;
    size_t length;
    char* normalized_path;
    henka_result result;

    if (relative_path == NULL || out_path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_path = NULL;
    if (!henka_relative_path_is_confined(relative_path))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    length = strlen(relative_path);
    normalized_path = henka_duplicate_string(relative_path);
    if (normalized_path == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    for (index = 0U; index < length; ++index)
    {
        if (normalized_path[index] == '\\')
        {
            normalized_path[index] = '/';
        }
    }

    result = henka_path_resolve(base_path, normalized_path, out_path);
    henka_free(normalized_path);
    return result;
}

henka_result henka_path_parent_directory(const char* path, char** out_parent_directory)
{
    const char* cursor;
    size_t length;

    if (path == NULL || out_parent_directory == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_parent_directory = NULL;
    length = strlen(path);
    if (length == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    cursor = path + length;
    while (cursor > path && !henka_path_is_separator(*(cursor - 1)))
    {
        --cursor;
    }

    if (cursor == path)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    const char* root_end = path + henka_path_root_prefix_length(path, length);
    while (cursor > root_end && henka_path_is_separator(*(cursor - 1)))
    {
        --cursor;
    }

    *out_parent_directory = henka_duplicate_range(path, (size_t)(cursor - path));
    if (*out_parent_directory == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    return HENKA_SUCCESS;
}

henka_result henka_path_ensure_parent_directory(const char* path)
{
    char* directory_path = NULL;
    henka_result result;

    if (path == NULL || path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    result = henka_path_parent_directory(path, &directory_path);
    if (result == HENKA_ERROR_INVALID_ARGUMENT)
    {
        return HENKA_SUCCESS;
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_persistence_create_directory_tree(directory_path);
        henka_free(directory_path);
    }
    return result;
}

henka_result henka_settings_create(henka_settings** out_settings)
{
    henka_settings* settings;

    if (out_settings == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_settings = NULL;
    settings = henka_calloc(1U, sizeof(*settings));
    if (settings == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    *out_settings = settings;
    return HENKA_SUCCESS;
}

void henka_settings_destroy(henka_settings* settings)
{
    if (!settings) return;
    henka_settings_clear(settings);
    henka_free(settings);
}

#define HENKA_SETTINGS_FILE_READ_BUFFER_SIZE 4096U

typedef struct henka_settings_file_reader
{
    FILE* file;
    unsigned char buffer[HENKA_SETTINGS_FILE_READ_BUFFER_SIZE];
    size_t buffer_offset;
    size_t buffer_length;
    bool reached_eof;
} henka_settings_file_reader;

typedef enum henka_settings_line_result
{
    HENKA_SETTINGS_LINE_READ_ERROR = -1,
    HENKA_SETTINGS_LINE_EOF = 0,
    HENKA_SETTINGS_LINE_READY = 1
} henka_settings_line_result;

static henka_settings_line_result henka_settings_file_reader_read_line(
    henka_settings_file_reader* reader,
    char* line,
    size_t line_capacity,
    size_t* out_line_length,
    bool* out_contains_nul,
    bool* out_overlong)
{
    bool line_started;

    if (reader == NULL || reader->file == NULL || line == NULL || line_capacity < 2U ||
        out_line_length == NULL || out_contains_nul == NULL || out_overlong == NULL)
    {
        return HENKA_SETTINGS_LINE_READ_ERROR;
    }

    *out_line_length = 0U;
    *out_contains_nul = false;
    *out_overlong = false;
    line_started = false;

    for (;;)
    {
        unsigned char* segment;
        unsigned char* newline;
        size_t available;
        size_t segment_length;
        size_t copy_capacity;
        size_t copy_length;

        if (reader->buffer_offset >= reader->buffer_length)
        {
            if (reader->reached_eof)
            {
                return line_started ? HENKA_SETTINGS_LINE_READY : HENKA_SETTINGS_LINE_EOF;
            }

            reader->buffer_length = fread(
                reader->buffer, 1U, sizeof(reader->buffer), reader->file);
            reader->buffer_offset = 0U;
            if (reader->buffer_length == 0U)
            {
                reader->reached_eof = true;
                if (ferror(reader->file))
                {
                    return HENKA_SETTINGS_LINE_READ_ERROR;
                }
                return line_started ? HENKA_SETTINGS_LINE_READY : HENKA_SETTINGS_LINE_EOF;
            }
        }

        segment = reader->buffer + reader->buffer_offset;
        available = reader->buffer_length - reader->buffer_offset;
        newline = (unsigned char*)memchr(segment, '\n', available);
        segment_length = newline != NULL ? (size_t)(newline - segment) + 1U : available;
        if (memchr(segment, '\0', segment_length) != NULL)
        {
            *out_contains_nul = true;
        }

        line_started = line_started || segment_length > 0U;
        copy_capacity = line_capacity - 1U - *out_line_length;
        copy_length = segment_length < copy_capacity ? segment_length : copy_capacity;
        if (copy_length < segment_length)
        {
            *out_overlong = true;
        }
        if (copy_length > 0U)
        {
            memcpy(line + *out_line_length, segment, copy_length);
            *out_line_length += copy_length;
        }
        reader->buffer_offset += segment_length;

        if (newline != NULL)
        {
            return HENKA_SETTINGS_LINE_READY;
        }
    }
}

static henka_result henka_settings_load_file_internal(henka_settings* settings, const char* path,bool reject_duplicate)
{
    FILE* file;
    henka_settings_file_reader reader;
    bool had_parse_error;
    char line[1024];
    unsigned int line_number;
    henka_settings* loaded;
    henka_result result;

    if (settings == NULL || path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_settings_create(&loaded);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    file = henka_persistence_open_file(path, "rb");
    if (file == NULL)
    {
        HENKA_LOG_WARN("Settings file could not be opened: %s", path);
        henka_settings_destroy(loaded);
        return HENKA_ERROR_UNKNOWN;
    }

    reader.file = file;
    reader.buffer_offset = 0U;
    reader.buffer_length = 0U;
    reader.reached_eof = false;
    had_parse_error = false;
    line_number = 0U;

    for (;;)
    {
        henka_settings_line_result line_result;
        bool line_contains_nul;
        bool line_overlong;
        size_t line_length;
        char* equals;
        char* key;
        char* trimmed_line;
        char* value;

        line_result = henka_settings_file_reader_read_line(
            &reader,
            line,
            sizeof(line),
            &line_length,
            &line_contains_nul,
            &line_overlong);
        if (line_result == HENKA_SETTINGS_LINE_EOF)
        {
            break;
        }
        if (line_result == HENKA_SETTINGS_LINE_READ_ERROR)
        {
            HENKA_LOG_WARN("Unable to read settings file: %s", path);
            had_parse_error = true;
            break;
        }

        ++line_number;
        if (line_length == sizeof(line) - 1U && line[line_length - 1U] != '\n')
        {
            line_overlong = true;
        }
        line[line_length] = '\0';

        if (line_contains_nul)
        {
            HENKA_LOG_WARN("Rejecting embedded NUL in settings line %u in %s", line_number, path);
            had_parse_error = true;
            continue;
        }
        if (line_overlong)
        {
            HENKA_LOG_WARN("Rejecting overlong settings line %u in %s", line_number, path);
            had_parse_error = true;
            continue;
        }

        trimmed_line = henka_trimmed_copy(line);
        if (trimmed_line == NULL)
        {
            fclose(file);
            henka_settings_destroy(loaded);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }

        if (trimmed_line[0] == '\0' || trimmed_line[0] == '#' || trimmed_line[0] == ';')
        {
            henka_free(trimmed_line);
            continue;
        }

        equals = strchr(trimmed_line, '=');
        if (equals == NULL)
        {
            HENKA_LOG_WARN("Rejecting malformed settings line %u in %s", line_number, path);
            henka_free(trimmed_line);
            had_parse_error = true;
            continue;
        }

        *equals = '\0';
        key = henka_trimmed_copy(trimmed_line);
        value = henka_trimmed_copy(equals + 1);
        henka_free(trimmed_line);

        if (key == NULL || value == NULL)
        {
            henka_free(key);
            henka_free(value);
            fclose(file);
            henka_settings_destroy(loaded);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }

        if (reject_duplicate && henka_settings_has_key(loaded,key))
        {
            HENKA_LOG_WARN("Rejecting duplicate settings key at line %u in %s",line_number,path);
            result=HENKA_ERROR_INVALID_ARGUMENT;
        }
        else result = henka_settings_set_string(loaded, key, value);
        henka_free(key);
        henka_free(value);

        if (result == HENKA_ERROR_OUT_OF_MEMORY)
        {
            fclose(file);
            henka_settings_destroy(loaded);
            return result;
        }
        if (result != HENKA_SUCCESS)
        {
            HENKA_LOG_WARN("Rejecting unsafe settings line %u in %s", line_number, path);
            had_parse_error = true;
        }
    }

    result = ferror(file) ? HENKA_ERROR_UNKNOWN : HENKA_SUCCESS;
    if (fclose(file) != 0)
    {
        result = HENKA_ERROR_UNKNOWN;
    }
    if (result != HENKA_SUCCESS)
    {
        henka_settings_destroy(loaded);
        return result;
    }

    if (had_parse_error)
    {
        henka_settings_destroy(loaded);
        return HENKA_ERROR_UNKNOWN;
    }

    henka_settings_move_assign(settings, loaded);
    henka_settings_destroy(loaded);
    return HENKA_SUCCESS;
}

henka_result henka_settings_load_file(henka_settings* settings,const char* path)
{
    return henka_settings_load_file_internal(settings,path,false);
}

henka_result henka_settings_load_file_unique(henka_settings* settings,const char* path)
{
    return henka_settings_load_file_internal(settings,path,true);
}

static henka_result henka_settings_save_file_internal(const henka_settings* settings,const char* path,bool replace)
{
    char* directory_path;
    FILE* file;
    size_t index;
    henka_result result;
    char* temp_path;

    if (settings == NULL || path == NULL || path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (index = 0U; index < settings->count; ++index)
    {
        if (!henka_settings_key_is_valid(settings->entries[index].key) ||
            !henka_settings_value_is_valid(settings->entries[index].value))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    directory_path = NULL;
    result = henka_path_parent_directory(path, &directory_path);
    if (result == HENKA_SUCCESS)
    {
        result = henka_persistence_create_directory_tree(directory_path);
        henka_free(directory_path);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
    }
    else if (result != HENKA_ERROR_INVALID_ARGUMENT)
    {
        return result;
    }

    temp_path = NULL;
    file = NULL;
    result = henka_persistence_open_reserved_temp_file(
        path, &temp_path, &file);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = HENKA_SUCCESS;
    for (index = 0U; index < settings->count; ++index)
    {
        if (fprintf(file, "%s=%s\n", settings->entries[index].key, settings->entries[index].value) < 0)
        {
            result = HENKA_ERROR_UNKNOWN;
            break;
        }
    }

    if (result == HENKA_SUCCESS)
    {
        result = henka_persistence_flush_file(file);
    }

    if (fclose(file) != 0 && result == HENKA_SUCCESS)
    {
        result = HENKA_ERROR_UNKNOWN;
    }

    if (result == HENKA_SUCCESS)
    {
        result = replace ? henka_file_atomic_replace(temp_path,path) : henka_file_publish_new(temp_path,path);
    }

    if (result != HENKA_SUCCESS || !replace)
    {
        remove(temp_path);
    }

    henka_free(temp_path);
    return result;
}

henka_result henka_settings_save_file(const henka_settings* settings,const char* path)
{
    return henka_settings_save_file_internal(settings,path,true);
}

henka_result henka_settings_save_file_new(const henka_settings* settings,const char* path)
{
    return henka_settings_save_file_internal(settings,path,false);
}

henka_result henka_settings_update_ints_and_save_file(
    henka_settings* settings,
    const char* path,
    const henka_settings_int_update* updates,
    size_t update_count)
{
    henka_settings* candidate = NULL;
    henka_settings* seen = NULL;
    henka_result result;
    size_t index;

    if (settings == NULL || path == NULL || path[0] == '\0' || updates == NULL ||
        update_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_settings_create(&candidate);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    for (index = 0U; index < settings->count && result == HENKA_SUCCESS; ++index)
    {
        result = henka_settings_set_string(
            candidate,
            settings->entries[index].key,
            settings->entries[index].value);
    }

    if (result==HENKA_SUCCESS) result=henka_settings_create(&seen);
    for (index = 0U; index < update_count && result == HENKA_SUCCESS; ++index)
    {
        const char* key=updates[index].key;
        if (!key || henka_settings_has_key(seen,key))
        {
            result=HENKA_ERROR_INVALID_ARGUMENT;
            break;
        }
        result=henka_settings_set_bool(seen,key,true);
        if (result==HENKA_SUCCESS)
            result=henka_settings_set_int(candidate,key,updates[index].value);
    }
    henka_settings_destroy(seen);

    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_save_file(candidate, path);
    }
    if (result == HENKA_SUCCESS)
    {
        henka_settings_move_assign(settings, candidate);
    }

    henka_settings_destroy(candidate);
    return result;
}

size_t henka_settings_get_entry_count(const henka_settings* settings)
{
    return settings == NULL ? 0U : settings->count;
}

henka_result henka_settings_get_entry_at(const henka_settings* settings,size_t index,
    const char** out_key,const char** out_value)
{
    if (!settings || !out_key || !out_value || out_key==out_value || index>=settings->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_key=settings->entries[index].key;
    *out_value=settings->entries[index].value;
    return HENKA_SUCCESS;
}

bool henka_settings_equal(const henka_settings* left, const henka_settings* right)
{
    if (left == right) return true;
    if (!left || !right || left->count != right->count) return false;
    for (size_t i = 0; i < left->count; ++i)
    {
        const henka_settings_entry* other = henka_settings_find_entry(right,left->entries[i].key);
        if (!other || strcmp(left->entries[i].value,other->value)) return false;
    }
    return true;
}

bool henka_settings_has_key(const henka_settings* settings, const char* key)
{
    return henka_settings_find_entry(settings, key) != NULL;
}

const char* henka_settings_get_string(const henka_settings* settings, const char* key, const char* default_value)
{
    henka_settings_entry* entry;

    entry = henka_settings_find_entry(settings, key);
    if (entry == NULL)
    {
        return default_value;
    }

    return entry->value;
}

int henka_settings_get_int(const henka_settings* settings, const char* key, int default_value)
{
    int parsed;
    const char* value;

    value = henka_settings_get_string(settings, key, NULL);
    if (!henka_parse_int_value(value, &parsed))
    {
        return default_value;
    }

    return parsed;
}

float henka_settings_get_float(const henka_settings* settings, const char* key, float default_value)
{
    float parsed;
    const char* value;

    value = henka_settings_get_string(settings, key, NULL);
    if (!henka_parse_float_value(value, &parsed))
    {
        return default_value;
    }

    return parsed;
}

bool henka_settings_try_get_bool(const henka_settings* settings, const char* key, bool* out_value)
{
    return henka_parse_bool_value(henka_settings_get_string(settings, key, NULL), out_value);
}

bool henka_settings_get_bool(const henka_settings* settings, const char* key, bool default_value)
{
    bool parsed;
    return henka_settings_try_get_bool(settings, key, &parsed) ? parsed : default_value;
}

henka_result henka_settings_set_string(henka_settings* settings, const char* key, const char* value)
{
    henka_settings_entry* entry;
    char* key_copy;
    henka_result result;
    char* value_copy;

    if (settings == NULL || !henka_settings_key_is_valid(key) || !henka_settings_value_is_valid(value))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    entry = henka_settings_find_entry(settings, key);
    value_copy = henka_duplicate_string(value);
    if (value_copy == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    if (entry != NULL)
    {
        henka_free(entry->value);
        entry->value = value_copy;
        return HENKA_SUCCESS;
    }

    result = henka_settings_ensure_capacity(settings);
    if (result != HENKA_SUCCESS)
    {
        henka_free(value_copy);
        return result;
    }

    key_copy = henka_duplicate_string(key);
    if (key_copy == NULL)
    {
        henka_free(value_copy);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    settings->entries[settings->count].key = key_copy;
    settings->entries[settings->count].value = value_copy;
    settings->index[henka_settings_index_slot(settings,key_copy)]=settings->count+1U;
    ++settings->count;
    return HENKA_SUCCESS;
}



henka_result henka_settings_set_int(henka_settings* settings, const char* key, int value)
{
    char buffer[32];

    const int written = snprintf(buffer, sizeof(buffer), "%d", value);
    if (written < 0 || (size_t)written >= sizeof(buffer))
    {
        return HENKA_ERROR_UNKNOWN;
    }

    return henka_settings_set_string(settings, key, buffer);
}

henka_result henka_settings_set_float(henka_settings* settings, const char* key, float value)
{
    char buffer[64];

    if (!isfinite(value))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    const int written = snprintf(buffer, sizeof(buffer), "%.6f", value);
    if (written < 0 || (size_t)written >= sizeof(buffer))
    {
        return HENKA_ERROR_UNKNOWN;
    }

    return henka_settings_set_string(settings, key, buffer);
}

henka_result henka_settings_set_bool(henka_settings* settings, const char* key, bool value)
{
    return henka_settings_set_string(settings, key, value ? "true" : "false");
}

henka_result henka_settings_remove(henka_settings* settings,const char* key)
{
    if (!settings || !key) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_settings_entry* entry=henka_settings_find_entry(settings,key);
    if (!entry) return HENKA_SUCCESS;
    const size_t at=(size_t)(entry-settings->entries);
    henka_free(entry->key);
    henka_free(entry->value);
    memmove(entry,entry+1U,(settings->count-at-1U)*sizeof(*entry));
    --settings->count;
    henka_settings_reindex(settings);
    return HENKA_SUCCESS;
}

henka_result henka_persistence_slot_relative_path(const char* slot_name,
    char out_path[HENKA_PERSISTENCE_SLOT_PATH_CAPACITY])
{
    if (!out_path || !henka_save_slot_name_is_valid(slot_name))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const int written=snprintf(out_path,HENKA_PERSISTENCE_SLOT_PATH_CAPACITY,
        "saves/%s.save",slot_name);
    return written<0 || (size_t)written>=HENKA_PERSISTENCE_SLOT_PATH_CAPACITY
        ? HENKA_ERROR_UNKNOWN : HENKA_SUCCESS;
}

henka_result henka_save_data_build_slot_path(const char* user_data_base_path, const char* slot_name, char** out_path)
{
    char relative_path[HENKA_PERSISTENCE_SLOT_PATH_CAPACITY];
    if (!out_path) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_path=NULL;
    if (!user_data_base_path || !*user_data_base_path)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_persistence_slot_relative_path(slot_name,relative_path);
    return result==HENKA_SUCCESS
        ? henka_path_resolve_confined(user_data_base_path,relative_path,out_path)
        : result;
}

henka_result henka_save_data_create(henka_save_data** out_save_data)
{
    henka_save_data* save_data;
    henka_result result;

    if (out_save_data == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_save_data = NULL;
    save_data = henka_calloc(1U, sizeof(*save_data));
    if (save_data == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    save_data->version = 1;
    save_data->scene_id = henka_duplicate_string("sandbox3d");
    if (save_data->scene_id == NULL)
    {
        henka_free(save_data);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    result = henka_settings_create(&save_data->flags);
    if (result != HENKA_SUCCESS)
    {
        henka_free(save_data->scene_id);
        henka_free(save_data);
        return result;
    }

    *out_save_data = save_data;
    return HENKA_SUCCESS;
}

void henka_save_data_destroy(henka_save_data* save_data)
{
    if (save_data == NULL)
    {
        return;
    }

    henka_settings_destroy(save_data->flags);
    henka_free(save_data->scene_id);
    henka_free(save_data);
}

int henka_save_data_get_version(const henka_save_data* save_data)
{
    return save_data != NULL ? save_data->version : 0;
}

const char* henka_save_data_get_scene_id(const henka_save_data* save_data)
{
    return (save_data != NULL && save_data->scene_id != NULL) ? save_data->scene_id : "";
}

henka_result henka_save_data_set_scene_id(henka_save_data* save_data, const char* scene_id)
{
    char* copy;

    if (save_data == NULL || scene_id == NULL || scene_id[0] == '\0' ||
        !henka_settings_value_is_valid(scene_id))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    copy = henka_duplicate_string(scene_id);
    if (copy == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    henka_free(save_data->scene_id);
    save_data->scene_id = copy;
    return HENKA_SUCCESS;
}

henka_result henka_save_data_set_camera_pose(
    henka_save_data* save_data,
    henka_vec3 position,
    float yaw_radians,
    float pitch_radians)
{
    if (save_data == NULL ||
        !isfinite(position.x) || !isfinite(position.y) || !isfinite(position.z) ||
        !isfinite(yaw_radians) || !isfinite(pitch_radians) ||
        pitch_radians < -HENKA_PI * 0.5f ||
        pitch_radians > HENKA_PI * 0.5f)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    save_data->camera_position = position;
    save_data->camera_yaw_radians = yaw_radians;
    save_data->camera_pitch_radians = pitch_radians;
    return HENKA_SUCCESS;
}

henka_result henka_save_data_get_camera_pose(
    const henka_save_data* save_data,
    henka_vec3* out_position,
    float* out_yaw_radians,
    float* out_pitch_radians)
{
    if (out_position == NULL || out_yaw_radians == NULL || out_pitch_radians == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_position = (henka_vec3){0.0f, 0.0f, 0.0f};
    *out_yaw_radians = 0.0f;
    *out_pitch_radians = 0.0f;
    if (save_data == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_position = save_data->camera_position;
    *out_yaw_radians = save_data->camera_yaw_radians;
    *out_pitch_radians = save_data->camera_pitch_radians;
    return HENKA_SUCCESS;
}

henka_result henka_save_data_set_flag_bool(henka_save_data* save_data, const char* key, bool value)
{
    if (save_data == NULL || save_data->flags == NULL ||
        !henka_save_flag_key_is_valid(key))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return henka_settings_set_bool(save_data->flags, key, value);
}

bool henka_save_data_get_flag_bool(const henka_save_data* save_data, const char* key, bool default_value)
{
    if (save_data == NULL || save_data->flags == NULL)
    {
        return default_value;
    }

    return henka_settings_get_bool(save_data->flags, key, default_value);
}

henka_result henka_save_data_load_file(henka_save_data* save_data, const char* path)
{
    bool flag_value;
    float camera_pitch;
    henka_vec3 camera_position;
    float camera_yaw;
    henka_save_data* candidate;
    size_t index;
    henka_settings* loaded;
    henka_result result;
    const char* scene_id;
    const char* value;
    int version;

    if (save_data == NULL || path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_settings_create(&loaded);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_settings_load_file(loaded, path);
    if (result != HENKA_SUCCESS)
    {
        henka_settings_destroy(loaded);
        return result;
    }

    value = henka_settings_get_string(loaded, "save.version", NULL);
    if (!henka_parse_int_value(value, &version) || version != 1)
    {
        henka_settings_destroy(loaded);
        return HENKA_ERROR_UNKNOWN;
    }

    scene_id = henka_settings_get_string(loaded, "save.scene_id", NULL);
    if (scene_id == NULL || scene_id[0] == '\0')
    {
        henka_settings_destroy(loaded);
        return HENKA_ERROR_UNKNOWN;
    }

    value = henka_settings_get_string(loaded, "camera.position.x", NULL);
    if (!henka_parse_float_value(value, &camera_position.x))
    {
        henka_settings_destroy(loaded);
        return HENKA_ERROR_UNKNOWN;
    }
    value = henka_settings_get_string(loaded, "camera.position.y", NULL);
    if (!henka_parse_float_value(value, &camera_position.y))
    {
        henka_settings_destroy(loaded);
        return HENKA_ERROR_UNKNOWN;
    }
    value = henka_settings_get_string(loaded, "camera.position.z", NULL);
    if (!henka_parse_float_value(value, &camera_position.z))
    {
        henka_settings_destroy(loaded);
        return HENKA_ERROR_UNKNOWN;
    }
    value = henka_settings_get_string(loaded, "camera.yaw_radians", NULL);
    if (!henka_parse_float_value(value, &camera_yaw))
    {
        henka_settings_destroy(loaded);
        return HENKA_ERROR_UNKNOWN;
    }
    value = henka_settings_get_string(loaded, "camera.pitch_radians", NULL);
    if (!henka_parse_float_value(value, &camera_pitch))
    {
        henka_settings_destroy(loaded);
        return HENKA_ERROR_UNKNOWN;
    }

    result = henka_save_data_create(&candidate);
    if (result != HENKA_SUCCESS)
    {
        henka_settings_destroy(loaded);
        return result;
    }

    result = henka_save_data_set_scene_id(candidate, scene_id);
    if (result == HENKA_SUCCESS)
    {
        result = henka_save_data_set_camera_pose(candidate, camera_position, camera_yaw, camera_pitch);
    }

    for (index = 0U; result == HENKA_SUCCESS && index < loaded->count; ++index)
    {
        if (strncmp(
                loaded->entries[index].key,
                HENKA_SAVE_FLAG_PREFIX,
                HENKA_SAVE_FLAG_PREFIX_LENGTH) == 0)
        {
            const char* flag_key = loaded->entries[index].key + HENKA_SAVE_FLAG_PREFIX_LENGTH;
            if (!henka_save_flag_key_is_valid(flag_key) ||
                !henka_parse_bool_value(loaded->entries[index].value, &flag_value))
            {
                result = HENKA_ERROR_UNKNOWN;
                break;
            }

            result = henka_settings_set_bool(candidate->flags, flag_key, flag_value);
        }
    }

    if (result == HENKA_SUCCESS)
    {
        henka_save_data_swap(save_data, candidate);
    }

    henka_save_data_destroy(candidate);
    henka_settings_destroy(loaded);
    return result;
}

henka_result henka_save_data_save_file(const henka_save_data* save_data, const char* path)
{
    henka_settings* settings;
    henka_result result;

    if (save_data == NULL || path == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_settings_create(&settings);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_settings_set_int(settings, "save.version", save_data->version);
    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_set_string(settings, "save.scene_id", henka_save_data_get_scene_id(save_data));
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_set_float(settings, "camera.position.x", save_data->camera_position.x);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_set_float(settings, "camera.position.y", save_data->camera_position.y);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_set_float(settings, "camera.position.z", save_data->camera_position.z);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_set_float(settings, "camera.yaw_radians", save_data->camera_yaw_radians);
    }
    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_set_float(settings, "camera.pitch_radians", save_data->camera_pitch_radians);
    }

    if (result == HENKA_SUCCESS && save_data->flags != NULL)
    {
        size_t index;
        for (index = 0U; index < save_data->flags->count; ++index)
        {
            char prefixed_key[HENKA_SETTINGS_MAX_KEY_LENGTH + 1U];
            if (!henka_save_flag_key_is_valid(save_data->flags->entries[index].key))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }
            const int written = snprintf(
                prefixed_key,
                sizeof(prefixed_key),
                HENKA_SAVE_FLAG_PREFIX "%s",
                save_data->flags->entries[index].key);
            if (written < 0 || (size_t)written >= sizeof(prefixed_key))
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                break;
            }

            result = henka_settings_set_string(settings, prefixed_key, save_data->flags->entries[index].value);
            if (result != HENKA_SUCCESS)
            {
                break;
            }
        }
    }

    if (result == HENKA_SUCCESS)
    {
        result = henka_settings_save_file(settings, path);
    }

    henka_settings_destroy(settings);
    return result;
}
