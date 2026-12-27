/* POSIX filesystem contracts used below require their declarations when
 * compiling in strict ISO C mode, independently of caller flags. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "project_path.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <henka/memory.h>
#include <henka/persistence.h>
#include <henka/scene_document.h>

#if defined(_WIN32)
static henka_result sandbox3d_project_path_to_wide(
    const char* path,
    wchar_t* out_wide_path,
    size_t out_capacity)
{
    int required;

    if (path == NULL || path[0] == '\0' || out_wide_path == NULL ||
        out_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (strlen(path) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
    {
        return HENKA_ERROR_LIMIT;
    }
    if (out_capacity > (size_t)INT_MAX)
    {
        return HENKA_ERROR_LIMIT;
    }

    required = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    if (required <= 0)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if ((size_t)required > out_capacity)
    {
        return HENKA_ERROR_LIMIT;
    }
    return MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, path, -1,
        out_wide_path, required) == required
        ? HENKA_SUCCESS
        : HENKA_ERROR_INVALID_ARGUMENT;
}
#endif

henka_result sandbox3d_project_path_equal(
    const char* left_path,
    const char* right_path,
    bool* out_equal)
{
    if (left_path == NULL || right_path == NULL || out_equal == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_equal = false;
    if (strlen(left_path) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES ||
        strlen(right_path) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
    {
        return HENKA_ERROR_LIMIT;
    }

#if defined(_WIN32)
    {
        wchar_t left_wide[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        wchar_t right_wide[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        wchar_t* path_character;
        int comparison;

        henka_result conversion_result = sandbox3d_project_path_to_wide(
            left_path, left_wide,
            sizeof(left_wide) / sizeof(left_wide[0]));
        if (conversion_result == HENKA_SUCCESS)
        {
            conversion_result = sandbox3d_project_path_to_wide(
                right_path, right_wide,
                sizeof(right_wide) / sizeof(right_wide[0]));
        }
        if (conversion_result != HENKA_SUCCESS)
        {
            return conversion_result;
        }

        for (path_character = left_wide; *path_character != L'\0';
             ++path_character)
        {
            if (*path_character == L'\\')
            {
                *path_character = L'/';
            }
        }
        for (path_character = right_wide; *path_character != L'\0';
             ++path_character)
        {
            if (*path_character == L'\\')
            {
                *path_character = L'/';
            }
        }

        comparison = CompareStringOrdinal(
            left_wide, -1, right_wide, -1, TRUE);
        if (comparison == 0)
        {
            return HENKA_ERROR_PLATFORM;
        }
        *out_equal = comparison == CSTR_EQUAL;
    }
#else
    *out_equal = strcmp(left_path, right_path) == 0;
#endif
    return HENKA_SUCCESS;
}

henka_result sandbox3d_project_path_is_reparse_point(
    const char* path,
    bool* out_is_reparse_point)
{
    if (path == NULL || path[0] == '\0' || out_is_reparse_point == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

#if defined(_WIN32)
    {
        wchar_t wide_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        DWORD attributes;
        henka_result result = sandbox3d_project_path_to_wide(
            path, wide_path, sizeof(wide_path) / sizeof(wide_path[0]));
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        attributes = GetFileAttributesW(wide_path);
        if (attributes == INVALID_FILE_ATTRIBUTES)
        {
            return HENKA_ERROR_PLATFORM;
        }
        *out_is_reparse_point =
            (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0U;
    }
#else
    {
        struct stat path_status;
        if (lstat(path, &path_status) != 0)
        {
            return HENKA_ERROR_PLATFORM;
        }
        *out_is_reparse_point = S_ISLNK(path_status.st_mode) != 0;
    }
#endif
    return HENKA_SUCCESS;
}

henka_result sandbox3d_project_path_get_file_state(
    const char* path,
    bool* out_exists,
    bool* out_regular_file)
{
    if (path == NULL || path[0] == '\0' || out_exists == NULL ||
        out_regular_file == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_exists = false;
    *out_regular_file = false;
    if (strlen(path) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
    {
        return HENKA_ERROR_LIMIT;
    }

#if defined(_WIN32)
    {
        wchar_t wide_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        DWORD attributes;
        henka_result result = sandbox3d_project_path_to_wide(
            path, wide_path, sizeof(wide_path) / sizeof(wide_path[0]));
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        attributes = GetFileAttributesW(wide_path);
        if (attributes == INVALID_FILE_ATTRIBUTES)
        {
            const DWORD error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            {
                return HENKA_SUCCESS;
            }
            return HENKA_ERROR_PLATFORM;
        }
        *out_exists = true;
        *out_regular_file =
            (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0U;
    }
#else
    {
        struct stat information;
        if (lstat(path, &information) != 0)
        {
            return errno == ENOENT ? HENKA_SUCCESS : HENKA_ERROR_PLATFORM;
        }
        *out_exists = true;
        *out_regular_file = S_ISREG(information.st_mode) != 0;
    }
#endif
    return HENKA_SUCCESS;
}

henka_result sandbox3d_project_path_get_file_identity(
    const char* path,
    sandbox3d_project_file_identity* out_identity)
{
    if (path == NULL || path[0] == '\0' || out_identity == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (strlen(path) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
    {
        return HENKA_ERROR_LIMIT;
    }

#if defined(_WIN32)
    {
        wchar_t wide_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        BY_HANDLE_FILE_INFORMATION information;
        HANDLE file;
        henka_result result = sandbox3d_project_path_to_wide(
            path, wide_path, sizeof(wide_path) / sizeof(wide_path[0]));
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        file = CreateFileW(
            wide_path,
            FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            NULL,
            OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT,
            NULL);
        if (file == INVALID_HANDLE_VALUE)
        {
            return HENKA_ERROR_PLATFORM;
        }
        if (GetFileInformationByHandle(file, &information) == 0)
        {
            result = HENKA_ERROR_PLATFORM;
        }
        else if ((information.dwFileAttributes &
                (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        else
        {
            out_identity->volume_id = (uint64_t)information.dwVolumeSerialNumber;
            out_identity->file_id =
                ((uint64_t)information.nFileIndexHigh << 32U) |
                (uint64_t)information.nFileIndexLow;
            result = HENKA_SUCCESS;
        }
        if (CloseHandle(file) == 0 && result == HENKA_SUCCESS)
        {
            result = HENKA_ERROR_PLATFORM;
        }
        return result;
    }
#else
    {
        struct stat information;
        if (lstat(path, &information) != 0)
        {
            return HENKA_ERROR_PLATFORM;
        }
        if (S_ISREG(information.st_mode) == 0)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        out_identity->volume_id = (uint64_t)information.st_dev;
        out_identity->file_id = (uint64_t)information.st_ino;
        return HENKA_SUCCESS;
    }
#endif
}

static const char* sandbox3d_project_path_leaf(const char* path)
{
    const char* leaf = path;
    for (const char* p = path; *p != '\0'; ++p)
    {
#if defined(_WIN32)
        if (*p == '/' || *p == '\\') leaf = p + 1;
#else
        if (*p == '/') leaf = p + 1;
#endif
    }
    return leaf;
}

static henka_result sandbox3d_project_directory_identity(
    const char* path, sandbox3d_project_file_identity* out)
{
    char* parent = NULL;
    const char* leaf = sandbox3d_project_path_leaf(path);
    henka_result result = HENKA_SUCCESS;
    if (leaf != path)
        result = henka_path_parent_directory(path, &parent);
    if (result != HENKA_SUCCESS) return result;
    const char* directory = parent == NULL ? "." : parent;
#if defined(_WIN32)
    wchar_t wide[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    result = sandbox3d_project_path_to_wide(directory, wide, HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES);
    if (result == HENKA_SUCCESS)
    {
        HANDLE file = CreateFileW(wide, FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (file == INVALID_HANDLE_VALUE) result = HENKA_ERROR_PLATFORM;
        else
        {
            BY_HANDLE_FILE_INFORMATION info;
            if (!GetFileInformationByHandle(file, &info) ||
                (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0U)
                result = HENKA_ERROR_PLATFORM;
            else
            {
                out->volume_id = (uint64_t)info.dwVolumeSerialNumber;
                out->file_id = ((uint64_t)info.nFileIndexHigh << 32U) | (uint64_t)info.nFileIndexLow;
            }
            if (!CloseHandle(file) && result == HENKA_SUCCESS) result = HENKA_ERROR_PLATFORM;
        }
    }
#else
    struct stat info;
    if (stat(directory, &info) != 0 || !S_ISDIR(info.st_mode)) result = HENKA_ERROR_PLATFORM;
    else
    {
        out->volume_id = (uint64_t)info.st_dev;
        out->file_id = (uint64_t)info.st_ino;
    }
#endif
    henka_free(parent);
    return result;
}

henka_result sandbox3d_project_path_validate_distinct_destinations(
    const char* left, const char* right)
{
    bool equal = false, left_exists = false, right_exists = false;
    bool left_regular = false, right_regular = false;
    sandbox3d_project_file_identity a = {0};
    sandbox3d_project_file_identity b = {0};
    if (!left || !*left || !right || !*right) return HENKA_ERROR_INVALID_ARGUMENT;
#if defined(_WIN32)
    /* Win32 normalizes trailing periods/spaces and interprets colons in a
     * filename as alternate streams. Never accept those ambiguous targets. */
    const char* leaves[2] = {sandbox3d_project_path_leaf(left), sandbox3d_project_path_leaf(right)};
    for (size_t i = 0U; i < 2U; ++i)
    {
        const size_t length = strlen(leaves[i]);
        if (length == 0U || leaves[i][length-1U] == '.' ||
            leaves[i][length-1U] == ' ' || strchr(leaves[i], ':') != NULL)
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
#endif
    henka_result r = sandbox3d_project_path_equal(left, right, &equal);
    if (r != HENKA_SUCCESS) return r;
    if (equal) return HENKA_ERROR_INVALID_ARGUMENT;
    r = sandbox3d_project_path_get_file_state(left, &left_exists, &left_regular);
    if (r == HENKA_SUCCESS)
        r = sandbox3d_project_path_get_file_state(right, &right_exists, &right_regular);
    if (r != HENKA_SUCCESS) return r;
    if ((left_exists && !left_regular) || (right_exists && !right_regular))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (left_exists && right_exists)
    {
        r = sandbox3d_project_path_get_file_identity(left, &a);
        if (r == HENKA_SUCCESS) r = sandbox3d_project_path_get_file_identity(right, &b);
        if (r != HENKA_SUCCESS) return r;
        if (a.volume_id == b.volume_id && a.file_id == b.file_id) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    r = sandbox3d_project_path_equal(sandbox3d_project_path_leaf(left),
        sandbox3d_project_path_leaf(right), &equal);
    if (r != HENKA_SUCCESS || !equal) return r;
    /* Absent files with the same leaf can still alias through . or a
     * symlink/junction parent. Resolve the directory identity, not spelling.
     * If either parent cannot be inspected, do not guess. */
    r = sandbox3d_project_directory_identity(left, &a);
    if (r == HENKA_SUCCESS) r = sandbox3d_project_directory_identity(right, &b);
    if (r != HENKA_SUCCESS) return r;
    return a.volume_id == b.volume_id && a.file_id == b.file_id
        ? HENKA_ERROR_INVALID_ARGUMENT : HENKA_SUCCESS;
}

henka_result sandbox3d_project_path_remove_file_if_identity_matches(
    const char* path,
    const sandbox3d_project_file_identity* expected_identity)
{
    if (path == NULL || path[0] == '\0' || expected_identity == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (strlen(path) >= HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
    {
        return HENKA_ERROR_LIMIT;
    }

#if defined(_WIN32)
    {
        wchar_t wide_path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        BY_HANDLE_FILE_INFORMATION information;
        FILE_DISPOSITION_INFO disposition;
        HANDLE file;
        sandbox3d_project_file_identity observed_identity;
        henka_result result = sandbox3d_project_path_to_wide(
            path, wide_path, sizeof(wide_path) / sizeof(wide_path[0]));
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        file = CreateFileW(
            wide_path,
            DELETE | FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            NULL,
            OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT,
            NULL);
        if (file == INVALID_HANDLE_VALUE)
        {
            return HENKA_ERROR_PLATFORM;
        }
        if (GetFileInformationByHandle(file, &information) == 0)
        {
            result = HENKA_ERROR_PLATFORM;
        }
        else if ((information.dwFileAttributes &
                (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0U)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        else
        {
            observed_identity.volume_id =
                (uint64_t)information.dwVolumeSerialNumber;
            observed_identity.file_id =
                ((uint64_t)information.nFileIndexHigh << 32U) |
                (uint64_t)information.nFileIndexLow;
            result = observed_identity.volume_id == expected_identity->volume_id &&
                    observed_identity.file_id == expected_identity->file_id
                ? HENKA_SUCCESS
                : HENKA_ERROR_INVALID_STATE;
        }
        if (result == HENKA_SUCCESS)
        {
            disposition.DeleteFile = TRUE;
            if (SetFileInformationByHandle(
                    file,
                    FileDispositionInfo,
                    &disposition,
                    sizeof(disposition)) == 0)
            {
                result = HENKA_ERROR_PLATFORM;
            }
        }
        if (CloseHandle(file) == 0 && result == HENKA_SUCCESS)
        {
            result = HENKA_ERROR_PLATFORM;
        }
        return result;
    }
#else
    {
        struct stat observed;
        struct stat current;
        if (lstat(path, &observed) != 0 || S_ISREG(observed.st_mode) == 0)
        {
            return HENKA_ERROR_PLATFORM;
        }
        if ((uint64_t)observed.st_dev != expected_identity->volume_id ||
            (uint64_t)observed.st_ino != expected_identity->file_id)
        {
            return HENKA_ERROR_INVALID_STATE;
        }
        if (lstat(path, &current) != 0 || S_ISREG(current.st_mode) == 0)
        {
            return HENKA_ERROR_PLATFORM;
        }
        if ((uint64_t)current.st_dev != expected_identity->volume_id ||
            (uint64_t)current.st_ino != expected_identity->file_id)
        {
            return HENKA_ERROR_INVALID_STATE;
        }
        return unlink(path) == 0 ? HENKA_SUCCESS : HENKA_ERROR_PLATFORM;
    }
#endif
}

static henka_result sandbox3d_project_path_validate_ancestors(
    const char* project_root,
    const char* relative_path, bool allow_missing)
{
    char prefix[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    size_t index;
    size_t length;

    if (project_root == NULL || project_root[0] == '\0' ||
        relative_path == NULL || relative_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    length = strlen(relative_path);
    if (length >= sizeof(prefix))
    {
        return HENKA_ERROR_LIMIT;
    }

    for (index = 0U; index < length; ++index)
    {
        char* absolute_path = NULL;
        bool is_reparse_point = false;
        henka_result result;
        if ((relative_path[index] != '/' && relative_path[index] != '\\') ||
            index == 0U || index + 1U >= length)
        {
            continue;
        }
        memcpy(prefix, relative_path, index);
        prefix[index] = '\0';
        result = henka_path_resolve_confined(
            project_root, prefix, &absolute_path);
        if (result == HENKA_SUCCESS && allow_missing)
        {
            bool exists=false,regular=false;
            result=sandbox3d_project_path_get_file_state(absolute_path,&exists,&regular);
            if (result==HENKA_SUCCESS && !exists)
            {henka_free(absolute_path);continue;}
        }
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_path_is_reparse_point(
                absolute_path, &is_reparse_point);
        }
        henka_free(absolute_path);
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        if (is_reparse_point)
        {
            return HENKA_ERROR_PLATFORM;
        }
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_project_path_validate_no_reparse_ancestors(
    const char* project_root,const char* relative_path)
{
    return sandbox3d_project_path_validate_ancestors(project_root,relative_path,false);
}

henka_result sandbox3d_project_path_prepare_parent_directory(
    const char* project_root,const char* relative_path)
{
    char* absolute=NULL;
    henka_result r=sandbox3d_project_path_validate_ancestors(project_root,relative_path,true);
    if (r==HENKA_SUCCESS) r=henka_path_resolve_confined(project_root,relative_path,&absolute);
    if (r==HENKA_SUCCESS) r=henka_path_ensure_parent_directory(absolute);
    if (r==HENKA_SUCCESS) r=sandbox3d_project_path_validate_ancestors(project_root,relative_path,false);
    henka_free(absolute);
    return r;
}

henka_result sandbox3d_project_path_move_no_replace(
    const char* source_path,
    const char* destination_path)
{
    if (source_path == NULL || source_path[0] == '\0' ||
        destination_path == NULL || destination_path[0] == '\0')
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

#if defined(_WIN32)
    {
        wchar_t source_wide[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        wchar_t destination_wide[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        BOOL moved;
        henka_result result = sandbox3d_project_path_to_wide(
            source_path, source_wide,
            sizeof(source_wide) / sizeof(source_wide[0]));
        if (result == HENKA_SUCCESS)
        {
            result = sandbox3d_project_path_to_wide(
                destination_path, destination_wide,
                sizeof(destination_wide) / sizeof(destination_wide[0]));
        }
        if (result != HENKA_SUCCESS)
        {
            return result;
        }
        moved = MoveFileW(source_wide, destination_wide);
        return moved ? HENKA_SUCCESS : HENKA_ERROR_PLATFORM;
    }
#else
    if (link(source_path, destination_path) != 0)
    {
        return HENKA_ERROR_PLATFORM;
    }
    if (unlink(source_path) != 0)
    {
        if (unlink(destination_path) != 0)
        {
            (void)fprintf(stderr,
                "Scene move left both source and destination links after a failed rollback.\n");
        }
        return HENKA_ERROR_PLATFORM;
    }
    return HENKA_SUCCESS;
#endif
}
