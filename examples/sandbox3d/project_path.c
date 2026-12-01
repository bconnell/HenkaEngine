#include "project_path.h"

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
        int left_length;
        int right_length;
        wchar_t left_wide[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        wchar_t right_wide[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
        wchar_t* path_character;
        int comparison;

        left_length = MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, left_path, -1, NULL, 0);
        right_length = MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, right_path, -1, NULL, 0);
        if (left_length <= 0 || right_length <= 0)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (left_length > (int)(sizeof(left_wide) / sizeof(left_wide[0])) ||
            right_length > (int)(sizeof(right_wide) / sizeof(right_wide[0])))
        {
            return HENKA_ERROR_LIMIT;
        }
        if (MultiByteToWideChar(
                CP_UTF8, MB_ERR_INVALID_CHARS, left_path, -1,
                left_wide, left_length) <= 0 ||
            MultiByteToWideChar(
                CP_UTF8, MB_ERR_INVALID_CHARS, right_path, -1,
                right_wide, right_length) <= 0)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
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
        const int wide_length = MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
        wchar_t* wide_path;
        DWORD attributes;
        if (wide_length <= 0 ||
            (size_t)wide_length > SIZE_MAX / sizeof(*wide_path))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        wide_path = (wchar_t*)henka_malloc(
            (size_t)wide_length * sizeof(*wide_path));
        if (wide_path == NULL)
        {
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        if (MultiByteToWideChar(
                CP_UTF8, MB_ERR_INVALID_CHARS, path, -1,
                wide_path, wide_length) <= 0)
        {
            henka_free(wide_path);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        attributes = GetFileAttributesW(wide_path);
        henka_free(wide_path);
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

henka_result sandbox3d_project_path_validate_no_reparse_ancestors(
    const char* project_root,
    const char* relative_path)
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
        const int source_length = MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, source_path, -1, NULL, 0);
        const int destination_length = MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, destination_path, -1, NULL, 0);
        wchar_t* source_wide;
        wchar_t* destination_wide;
        BOOL moved;

        if (source_length <= 0 || destination_length <= 0 ||
            (size_t)source_length > SIZE_MAX / sizeof(*source_wide) ||
            (size_t)destination_length > SIZE_MAX / sizeof(*destination_wide))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        source_wide = (wchar_t*)henka_malloc(
            (size_t)source_length * sizeof(*source_wide));
        destination_wide = (wchar_t*)henka_malloc(
            (size_t)destination_length * sizeof(*destination_wide));
        if (source_wide == NULL || destination_wide == NULL)
        {
            henka_free(source_wide);
            henka_free(destination_wide);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        if (MultiByteToWideChar(
                CP_UTF8, MB_ERR_INVALID_CHARS, source_path, -1,
                source_wide, source_length) <= 0 ||
            MultiByteToWideChar(
                CP_UTF8, MB_ERR_INVALID_CHARS, destination_path, -1,
                destination_wide, destination_length) <= 0)
        {
            henka_free(source_wide);
            henka_free(destination_wide);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        moved = MoveFileW(source_wide, destination_wide);
        henka_free(source_wide);
        henka_free(destination_wide);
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
