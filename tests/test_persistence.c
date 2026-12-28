#include "test_suite.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <henka/core.h>
#include <henka/scene_document.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include "../engine/src/core/memory_internal.h"

static FILE* henka_test_open_file(const char* path, const char* mode)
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

static bool henka_test_file_is_absent(const char* path)
{
    FILE* file = henka_test_open_file(path, "rb");

    if (file == NULL)
    {
        return true;
    }
    fclose(file);
    return false;
}

static bool henka_test_write_file(const char* path, const char* content)
{
    FILE* file = NULL;

    file = henka_test_open_file(path, "wb");
    if (file == NULL)
    {
        return false;
    }

    if (fputs(content, file) < 0)
    {
        fclose(file);
        return false;
    }

    return fclose(file) == 0;
}

static bool henka_test_write_bytes(const char* path, const void* bytes, size_t size)
{
    FILE* file;
    bool success;

    if (path == NULL || (bytes == NULL && size > 0U))
    {
        return false;
    }

    file = henka_test_open_file(path, "wb");
    if (file == NULL)
    {
        return false;
    }

    success = fwrite(bytes, 1U, size, file) == size;
    if (fclose(file) != 0)
    {
        success = false;
    }
    return success;
}

static void henka_test_unique_settings(void)
{
    const char* path = "build/test_tmp/persistence_unique.settings";
    const size_t before = henka_memory_get_allocation_count();
    henka_settings* settings = NULL;
    HENKA_TEST_ASSERT(henka_settings_create(&settings) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "stable", "unchanged") == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_test_write_file(path, "dialogue.17=first.hdlg\ndialogue.17=second.hdlg\n"));
    HENKA_TEST_ASSERT(henka_settings_load_file_unique(settings,path) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(henka_settings_get_string(settings,"stable",""),"unchanged") == 0);
    HENKA_TEST_ASSERT(henka_settings_get_entry_count(settings) == 1U);
    HENKA_TEST_ASSERT(henka_test_write_file(path, "dialogue.17=first.hdlg\n  dialogue.17  =second.hdlg\n"));
    HENKA_TEST_ASSERT(henka_settings_load_file_unique(settings,path) != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(henka_settings_get_string(settings,"stable",""),"unchanged") == 0);
    HENKA_TEST_ASSERT(henka_settings_get_entry_count(settings) == 1U);

    /* Existing consumers explicitly retain legacy last-value semantics. */
    HENKA_TEST_ASSERT(henka_settings_load_file(settings,path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(henka_settings_get_string(settings,"dialogue.17",""),"second.hdlg") == 0);
    HENKA_TEST_ASSERT(!henka_settings_has_key(settings,"stable"));
    HENKA_TEST_ASSERT(henka_test_write_file(path, "dialogue.17=first.hdlg\ndialogue.29=second.hdlg\n"));
    henka_memory_test_fail_after(0U);
    const henka_result failed = henka_settings_load_file_unique(settings,path);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failed == HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(strcmp(henka_settings_get_string(settings,"dialogue.17",""),"second.hdlg") == 0);
    HENKA_TEST_ASSERT(henka_settings_get_entry_count(settings) == 1U);
    HENKA_TEST_ASSERT(henka_settings_load_file_unique(settings,path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(henka_settings_get_string(settings,"dialogue.17",""),"first.hdlg") == 0);
    HENKA_TEST_ASSERT(strcmp(henka_settings_get_string(settings,"dialogue.29",""),"second.hdlg") == 0);
    HENKA_TEST_ASSERT(henka_settings_get_entry_count(settings) == 2U);
    henka_settings_destroy(settings);
    HENKA_TEST_ASSERT(remove(path) == 0);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == before);
}

static void henka_test_large_settings(void)
{
    const char* path="build/test_tmp/persistence_large.settings";
    const size_t before=henka_memory_get_allocation_count();
    henka_settings* settings=NULL;
    henka_settings* loaded=NULL;
    HENKA_TEST_ASSERT(henka_settings_create(&settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_create(&loaded)==HENKA_SUCCESS);
    char key[64];
    const size_t entries=8193U;
    for (size_t i=0U;i<entries;++i)
    {
        (void)snprintf(key,sizeof(key),"large.%zu",i);
        HENKA_TEST_ASSERT(henka_settings_set_int(settings,key,(int)i)==HENKA_SUCCESS);
    }
    HENKA_TEST_ASSERT(henka_settings_remove(settings,"large.4096")==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_settings_has_key(settings,"large.4096"));
    HENKA_TEST_ASSERT(henka_settings_get_int(settings,"large.8192",-1)==8192);
    HENKA_TEST_ASSERT(henka_settings_set_int(settings,"large.4096",73)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_save_file(settings,path)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_load_file(loaded,path)==HENKA_SUCCESS);
    for (size_t i=0U;i<entries;++i)
    {
        (void)snprintf(key,sizeof(key),"large.%zu",i);
        HENKA_TEST_ASSERT(henka_settings_get_int(loaded,key,-1)==(i==4096U?73:(int)i));
    }

    /* Test fixture sizes do not define an engine limit. */
    henka_settings_int_update updates[65];
    char keys[65][32];
    for (size_t i=0U;i<65U;++i)
    {
        (void)snprintf(keys[i],sizeof(keys[i]),"large.%zu",i);
        updates[i]=(henka_settings_int_update){keys[i],(int)i+10000};
    }
    HENKA_TEST_ASSERT(henka_settings_update_ints_and_save_file(loaded,path,updates,65U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_get_int(loaded,"large.64",-1)==10064);
    updates[64].key=updates[0].key;
    updates[0].value=-10;
    HENKA_TEST_ASSERT(henka_settings_update_ints_and_save_file(loaded,path,updates,65U)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_settings_get_int(loaded,"large.0",-1)==10000);
    HENKA_TEST_ASSERT(henka_settings_load_file(settings,path)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_get_int(settings,"large.0",-1)==10000);

    henka_memory_test_fail_after(0U);
    henka_result result=henka_settings_set_int(loaded,"new.key",100);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(result==HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(!henka_settings_has_key(loaded,"new.key"));
    HENKA_TEST_ASSERT(henka_settings_get_int(loaded,"large.8192",-1)==8192);
    henka_settings_destroy(loaded);
    henka_settings_destroy(settings);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==before);
    (void)remove(path);
}

void henka_test_persistence(void)
{
    static const henka_settings_int_update scale_updates[] = {
        {"ui.editor.scale_percent", 150},
        {"ui.editor.scale_migration_version", 1}};

    static const char* embedded_nul_path = "build/test_tmp/persistence_embedded_nul.settings";
    static const unsigned char embedded_nul_settings[] =
    {
        'g', 'o', 'o', 'd', '=', 't', 'r', 'u', 'e', '\n',
        0U,
        'h', 'i', 'd', 'd', 'e', 'n', '=', 'f', 'a', 'l', 's', 'e', '\n'
    };

    char long_flag_name[124];
    char long_slot_name[66];
    char max_flag_name[123];
    char* parent_directory;
    char* path;
    FILE* file;
    float loaded_pitch;
    henka_vec3 loaded_position;
    float loaded_yaw;
    henka_save_data* loaded_save;
    henka_camera authored_camera;
    henka_camera loaded_camera;
    henka_scene_document* scene_document;
    henka_scene_document* loaded_scene_document;
    henka_settings* reloaded;
    henka_result result;
    henka_save_data* save_data;
    henka_settings* settings;
    bool embedded_nul_rejected;

    HENKA_TEST_ASSERT(henka_settings_create(NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_settings_create(&settings) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_has_key(settings, "grid_visible") == false);
    HENKA_TEST_ASSERT(strcmp(henka_settings_get_string(settings, "missing", "default"), "default") == 0);
    HENKA_TEST_ASSERT(henka_settings_get_int(settings, "missing_int", 7) == 7);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_settings_get_float(settings, "missing_float", 1.5f), 1.5f, 0.0001f);
    HENKA_TEST_ASSERT(henka_settings_get_bool(settings, "missing_bool", true) == true);
    {
        static const char* const accepted[] = {"TrUe", "YES", "oN", "1", "FaLsE", "NO", "oFf", "0"};
        size_t index;
        for (index = 0U; index < sizeof(accepted) / sizeof(accepted[0]); ++index)
        {
            const bool expected = index < 4U;
            HENKA_TEST_ASSERT(henka_settings_set_string(settings, "bool_alias", accepted[index]) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_settings_get_bool(settings, "bool_alias", !expected) == expected);
            bool parsed = !expected;
            HENKA_TEST_ASSERT(henka_settings_try_get_bool(settings,"bool_alias",&parsed) && parsed == expected);
        }
        HENKA_TEST_ASSERT(henka_settings_set_string(settings, "bool_alias", "invalid") == HENKA_SUCCESS);
        bool preserved = true;
        HENKA_TEST_ASSERT(!henka_settings_try_get_bool(settings,"bool_alias",&preserved) && preserved);
        HENKA_TEST_ASSERT(!henka_settings_try_get_bool(settings,"missing_bool",&preserved) && preserved);
        HENKA_TEST_ASSERT(henka_settings_get_bool(settings, "bool_alias", true));
        HENKA_TEST_ASSERT(!henka_settings_get_bool(settings, "bool_alias", false));
        HENKA_TEST_ASSERT(henka_settings_remove(settings, "bool_alias") == HENKA_SUCCESS);
    }


    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "grid_visible", "true") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_int(settings, "window_width", 1280) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_float(settings, "camera_yaw_radians", -1.25f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_bool(settings, "wireframe_enabled", false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(henka_settings_get_string(settings, "grid_visible", ""), "true") == 0);
    HENKA_TEST_ASSERT(henka_settings_get_int(settings, "window_width", 0) == 1280);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_settings_get_float(settings, "camera_yaw_radians", 0.0f), -1.25f, 0.0001f);
    HENKA_TEST_ASSERT(henka_settings_get_bool(settings, "wireframe_enabled", true) == false);

    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "grid_visible", "false") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(henka_settings_get_string(settings, "grid_visible", ""), "false") == 0);
    HENKA_TEST_ASSERT(henka_settings_remove(settings, "grid_visible") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_has_key(settings, "grid_visible") == false);

    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "", "bad") == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "bad=key", "bad") == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "bad key", "bad") == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "safe_key", "line1\nline2") == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "safe_key", "value\twith_tab") == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_settings_set_string(NULL, "bad", "bad") == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_settings_set_float(settings, "not_finite", NAN) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_settings_set_float(settings, "not_finite", INFINITY) == HENKA_ERROR_INVALID_ARGUMENT);

    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "overflow_int", "2147483648") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_get_int(settings, "overflow_int", 91) == 91);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "nan_float", "nan") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_settings_get_float(settings, "nan_float", 3.25f), 3.25f, 0.0001f);

    HENKA_TEST_ASSERT(henka_path_resolve(NULL, NULL, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_path_resolve("C:/HenkaSandbox3D", "user/sandbox3d.settings", &path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(path, "C:/HenkaSandbox3D/user/sandbox3d.settings") == 0);
    henka_free(path);

    HENKA_TEST_ASSERT(henka_path_resolve("C:/HenkaSandbox3D", "\\\\server\\share\\sandbox3d.settings", &path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(path, "\\\\server\\share\\sandbox3d.settings") == 0);
    henka_free(path);

    path = NULL;
    HENKA_TEST_ASSERT(henka_path_resolve_confined(NULL, "user/sandbox3d.settings", &path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(path, "user/sandbox3d.settings") == 0);
    henka_free(path);
    path = NULL;
    HENKA_TEST_ASSERT(henka_path_resolve_confined("", "user/sandbox3d.settings", &path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(path, "user/sandbox3d.settings") == 0);
    henka_free(path);

    HENKA_TEST_ASSERT(henka_path_resolve_confined("C:/HenkaSandbox3D", "user/sandbox3d.settings", &path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(path, "C:/HenkaSandbox3D/user/sandbox3d.settings") == 0);
    henka_free(path);

    path = NULL;
    HENKA_TEST_ASSERT(henka_path_resolve_confined("C:/HenkaSandbox3D", "../escape.settings", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);
    HENKA_TEST_ASSERT(henka_path_resolve_confined("C:/HenkaSandbox3D", "user/../escape.settings", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);
    HENKA_TEST_ASSERT(henka_path_resolve_confined("C:/HenkaSandbox3D", "D:/escape.settings", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);
    HENKA_TEST_ASSERT(henka_path_resolve_confined("C:/HenkaSandbox3D", "user/CON/settings", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);

    HENKA_TEST_ASSERT(henka_path_parent_directory("C:/HenkaSandbox3D/user/sandbox3d.settings", &parent_directory) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(parent_directory, "C:/HenkaSandbox3D/user") == 0);
    henka_free(parent_directory);

    HENKA_TEST_ASSERT(henka_settings_set_bool(settings, "grid_visible", true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_float(settings, "camera_position_x", 2.125f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_int(settings, "ui.editor.scale_percent", 125) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_int(settings, "ui.editor.scale_migration_version", 0) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_float(
        settings, "ui.workspace.custom_layout.ui_scale", 1.5f) == HENKA_SUCCESS);
    result = henka_settings_save_file(settings, "build/test_tmp/persistence_roundtrip.settings");
    HENKA_TEST_ASSERT(result == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_test_file_is_absent("build/test_tmp.henka-tmp"));
    result = henka_settings_update_ints_and_save_file(
        settings,
        "build/test_tmp",
        scale_updates,
        sizeof(scale_updates) / sizeof(scale_updates[0]));
    HENKA_TEST_ASSERT(result != HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_test_file_is_absent("build/test_tmp.henka-tmp"));
    HENKA_TEST_ASSERT(henka_settings_get_int(settings, "ui.editor.scale_percent", -1) == 125);
    HENKA_TEST_ASSERT(henka_settings_get_int(settings, "ui.editor.scale_migration_version", -1) == 0);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_settings_get_float(settings, "ui.workspace.custom_layout.ui_scale", 0.0f),
        1.5f,
        0.0001f);

    file = NULL;
    HENKA_TEST_ASSERT(henka_test_file_is_absent("build/test_tmp/persistence_roundtrip.settings.henka-tmp"));
    HENKA_TEST_ASSERT(file == NULL);

    HENKA_TEST_ASSERT(henka_settings_create(&reloaded) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_set_string(reloaded, "old_value", "preserve") == HENKA_SUCCESS);
    result = henka_settings_load_file(reloaded, "build/test_tmp/persistence_roundtrip.settings");
    HENKA_TEST_ASSERT(result == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_has_key(reloaded, "old_value") == false);
    HENKA_TEST_ASSERT(henka_settings_get_bool(reloaded, "grid_visible", false) == true);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(henka_settings_get_float(reloaded, "camera_position_x", 0.0f), 2.125f, 0.0001f);
    HENKA_TEST_ASSERT(henka_settings_get_int(reloaded, "ui.editor.scale_percent", -1) == 125);
    HENKA_TEST_ASSERT(henka_settings_get_int(reloaded, "ui.editor.scale_migration_version", -1) == 0);

    result = henka_settings_update_ints_and_save_file(
        settings,
        "build/test_tmp/persistence_roundtrip.settings",
        scale_updates,
        sizeof(scale_updates) / sizeof(scale_updates[0]));
    HENKA_TEST_ASSERT(result == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_get_int(settings, "ui.editor.scale_percent", -1) == 150);
    HENKA_TEST_ASSERT(henka_settings_get_int(settings, "ui.editor.scale_migration_version", -1) == 1);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        henka_settings_get_float(settings, "ui.workspace.custom_layout.ui_scale", 0.0f),
        1.5f,
        0.0001f);
    HENKA_TEST_ASSERT(henka_settings_load_file(
        reloaded, "build/test_tmp/persistence_roundtrip.settings") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_settings_get_int(reloaded, "ui.editor.scale_percent", -1) == 150);
    HENKA_TEST_ASSERT(henka_settings_get_int(reloaded, "ui.editor.scale_migration_version", -1) == 1);

    HENKA_TEST_ASSERT(henka_test_write_file(
        "build/test_tmp/persistence_malformed.settings",
        "# comment\n"
        "good=true\n"
        "bad_line_without_equals\n"));

    HENKA_TEST_ASSERT(henka_settings_set_string(reloaded, "stable", "unchanged") == HENKA_SUCCESS);
    result = henka_settings_load_file(reloaded, "build/test_tmp/persistence_malformed.settings");
    HENKA_TEST_ASSERT(result == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(strcmp(henka_settings_get_string(reloaded, "stable", ""), "unchanged") == 0);
    HENKA_TEST_ASSERT(henka_settings_has_key(reloaded, "good") == false);

    embedded_nul_rejected = false;
    if (henka_test_write_bytes(
            embedded_nul_path, embedded_nul_settings, sizeof(embedded_nul_settings)))
    {
        result = henka_settings_load_file(reloaded, embedded_nul_path);
        embedded_nul_rejected = result == HENKA_ERROR_UNKNOWN &&
            strcmp(henka_settings_get_string(reloaded, "stable", ""), "unchanged") == 0 &&
            henka_settings_has_key(reloaded, "good") == false &&
            henka_settings_has_key(reloaded, "hidden") == false;
    }
    (void)remove(embedded_nul_path);
    henka_settings_destroy(reloaded);
    HENKA_TEST_ASSERT(embedded_nul_rejected);

    result = henka_settings_load_file(settings, "build/test_tmp/does_not_exist.settings");
    HENKA_TEST_ASSERT(result == HENKA_ERROR_UNKNOWN);

    HENKA_TEST_ASSERT(henka_save_data_create(&save_data) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_save_data_set_scene_id(save_data, "sample_scene") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_save_data_set_scene_id(save_data, "bad\nscene") == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_save_data_set_camera_pose(save_data, (henka_vec3){1.0f, 2.0f, 3.0f}, -1.2f, 0.35f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_save_data_set_camera_pose(save_data, (henka_vec3){NAN, 2.0f, 3.0f}, -1.2f, 0.35f) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_save_data_set_camera_pose(
        save_data,
        (henka_vec3){1.0f, 2.0f, 3.0f},
        -1.2f,
        HENKA_PI) == HENKA_ERROR_INVALID_ARGUMENT);

    loaded_position = (henka_vec3){9.0f, 8.0f, 7.0f};
    loaded_yaw = 6.0f;
    loaded_pitch = 5.0f;
    HENKA_TEST_ASSERT(henka_save_data_get_camera_pose(
        NULL,
        &loaded_position,
        &loaded_yaw,
        &loaded_pitch) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_position.x, 0.0f, 0.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_position.y, 0.0f, 0.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_position.z, 0.0f, 0.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_yaw, 0.0f, 0.0f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_pitch, 0.0f, 0.0f);

    HENKA_TEST_ASSERT(henka_save_data_set_flag_bool(save_data, "grid_visible", true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_save_data_set_flag_bool(save_data, "bad=flag", true) == HENKA_ERROR_INVALID_ARGUMENT);
    memset(max_flag_name, 'm', sizeof(max_flag_name) - 1U);
    max_flag_name[sizeof(max_flag_name) - 1U] = '\0';
    HENKA_TEST_ASSERT(henka_save_data_set_flag_bool(save_data, max_flag_name, true) == HENKA_SUCCESS);
    memset(long_flag_name, 'x', sizeof(long_flag_name) - 1U);
    long_flag_name[sizeof(long_flag_name) - 1U] = '\0';
    HENKA_TEST_ASSERT(henka_save_data_set_flag_bool(save_data, long_flag_name, true) == HENKA_ERROR_INVALID_ARGUMENT);

    path = NULL;
    HENKA_TEST_ASSERT(henka_save_data_build_slot_path(NULL, "slot_a", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);
    HENKA_TEST_ASSERT(henka_save_data_build_slot_path("", "slot_a", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);

    HENKA_TEST_ASSERT(henka_save_data_build_slot_path("build/test_tmp", "slot_a", &path) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strstr(path, "saves/slot_a.save") != NULL);
    henka_free(path);

    path = NULL;
    HENKA_TEST_ASSERT(henka_save_data_build_slot_path("build/test_tmp", "../escape", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);
    HENKA_TEST_ASSERT(henka_save_data_build_slot_path("build/test_tmp", "folder/slot", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);
    HENKA_TEST_ASSERT(henka_save_data_build_slot_path("build/test_tmp", "CON", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);
    HENKA_TEST_ASSERT(henka_save_data_build_slot_path("build/test_tmp", "LPT1", &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);

    memset(long_slot_name, 'a', sizeof(long_slot_name) - 1U);
    long_slot_name[sizeof(long_slot_name) - 1U] = '\0';
    HENKA_TEST_ASSERT(henka_save_data_build_slot_path("build/test_tmp", long_slot_name, &path) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(path == NULL);

    HENKA_TEST_ASSERT(henka_save_data_save_file(save_data, "build/test_tmp/save_roundtrip.save") == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_save_data_create(&loaded_save) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_save_data_set_scene_id(loaded_save, "before_load") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_save_data_set_camera_pose(loaded_save, (henka_vec3){9.0f, 8.0f, 7.0f}, 0.5f, -0.5f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_save_data_load_file(loaded_save, "build/test_tmp/save_roundtrip.save") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(henka_save_data_get_scene_id(loaded_save), "sample_scene") == 0);
    HENKA_TEST_ASSERT(henka_save_data_get_camera_pose(loaded_save, &loaded_position, &loaded_yaw, &loaded_pitch) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_position.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_yaw, -1.2f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_pitch, 0.35f, 0.0001f);
    HENKA_TEST_ASSERT(henka_save_data_get_flag_bool(loaded_save, "grid_visible", false) == true);

    HENKA_TEST_ASSERT(henka_test_write_file(
        "build/test_tmp/save_bad_version.save",
        "save.version=99\n"
        "save.scene_id=bad\n"));

    HENKA_TEST_ASSERT(henka_save_data_set_scene_id(loaded_save, "preserved_scene") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_save_data_set_camera_pose(loaded_save, (henka_vec3){4.0f, 5.0f, 6.0f}, 0.25f, -0.25f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_save_data_load_file(loaded_save, "build/test_tmp/save_bad_version.save") == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(strcmp(henka_save_data_get_scene_id(loaded_save), "preserved_scene") == 0);
    HENKA_TEST_ASSERT(henka_save_data_get_camera_pose(loaded_save, &loaded_position, &loaded_yaw, &loaded_pitch) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_position.x, 4.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_yaw, 0.25f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(loaded_pitch, -0.25f, 0.0001f);

    HENKA_TEST_ASSERT(henka_test_write_file(
        "build/test_tmp/save_bad_float.save",
        "save.version=1\n"
        "save.scene_id=bad_float\n"
        "camera.position.x=nan\n"));

    HENKA_TEST_ASSERT(henka_save_data_load_file(loaded_save, "build/test_tmp/save_bad_float.save") == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(strcmp(henka_save_data_get_scene_id(loaded_save), "preserved_scene") == 0);

    HENKA_TEST_ASSERT(henka_test_write_file(
        "build/test_tmp/save_missing_field.save",
        "save.version=1\n"
        "save.scene_id=missing_field\n"
        "camera.position.x=1.0\n"
        "camera.position.y=2.0\n"
        "camera.position.z=3.0\n"
        "camera.yaw_radians=0.5\n"));

    HENKA_TEST_ASSERT(henka_save_data_load_file(loaded_save, "build/test_tmp/save_missing_field.save") == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(strcmp(henka_save_data_get_scene_id(loaded_save), "preserved_scene") == 0);

    HENKA_TEST_ASSERT(henka_test_write_file(
        "build/test_tmp/save_bad_flag.save",
        "save.version=1\n"
        "save.scene_id=bad_flag\n"
        "camera.position.x=1.0\n"
        "camera.position.y=2.0\n"
        "camera.position.z=3.0\n"
        "camera.yaw_radians=0.5\n"
        "camera.pitch_radians=-0.5\n"
        "flag.grid_visible=maybe\n"));

    HENKA_TEST_ASSERT(henka_save_data_load_file(loaded_save, "build/test_tmp/save_bad_flag.save") == HENKA_ERROR_UNKNOWN);
    HENKA_TEST_ASSERT(strcmp(henka_save_data_get_scene_id(loaded_save), "preserved_scene") == 0);

    authored_camera = henka_camera_create_perspective(
        58.0f * HENKA_DEG_TO_RAD,
        16.0f / 10.0f,
        0.25f,
        500.0f);
    authored_camera.position = (henka_vec3){4.0f, 3.0f, 8.0f};
    authored_camera.yaw_radians = -0.8f;
    authored_camera.pitch_radians = 0.35f;
    authored_camera.roll_radians = 0.1f;
    HENKA_TEST_ASSERT(henka_camera_is_valid(&authored_camera));
    scene_document = NULL;
    loaded_scene_document = NULL;
    HENKA_TEST_ASSERT(henka_scene_document_create(&scene_document) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_document_set_camera(
        scene_document, &authored_camera) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_document_create(&loaded_scene_document) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_document_save_file(
        scene_document,
        ".",
        "build/test_tmp/scene_camera_roundtrip.hscene") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_document_load_file(
        loaded_scene_document,
        ".",
        "build/test_tmp/scene_camera_roundtrip.hscene") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_scene_document_get_camera(
        loaded_scene_document, &loaded_camera) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(loaded_camera.position.x == authored_camera.position.x);
    HENKA_TEST_ASSERT(loaded_camera.position.y == authored_camera.position.y);
    HENKA_TEST_ASSERT(loaded_camera.position.z == authored_camera.position.z);
    HENKA_TEST_ASSERT(loaded_camera.yaw_radians == authored_camera.yaw_radians);
    HENKA_TEST_ASSERT(loaded_camera.pitch_radians == authored_camera.pitch_radians);
    HENKA_TEST_ASSERT(loaded_camera.roll_radians == authored_camera.roll_radians);
    HENKA_TEST_ASSERT(loaded_camera.projection_mode == authored_camera.projection_mode);
    HENKA_TEST_ASSERT(loaded_camera.field_of_view_radians == authored_camera.field_of_view_radians);
    HENKA_TEST_ASSERT(loaded_camera.orthographic_height == authored_camera.orthographic_height);
    HENKA_TEST_ASSERT(loaded_camera.near_plane == authored_camera.near_plane);
    HENKA_TEST_ASSERT(loaded_camera.far_plane == authored_camera.far_plane);
    HENKA_TEST_ASSERT(loaded_camera.aspect_ratio == authored_camera.aspect_ratio);
    HENKA_TEST_ASSERT(loaded_camera.movement_speed == authored_camera.movement_speed);
    HENKA_TEST_ASSERT(loaded_camera.fast_movement_multiplier == authored_camera.fast_movement_multiplier);
    henka_scene_document_destroy(loaded_scene_document);
    henka_scene_document_destroy(scene_document);

    henka_save_data_destroy(loaded_save);
    henka_save_data_destroy(save_data);
    henka_settings_destroy(settings);

    remove("build/test_tmp/persistence_roundtrip.settings");
    remove("build/test_tmp/persistence_malformed.settings");
    remove(embedded_nul_path);
    remove("build/test_tmp/save_roundtrip.save");
    remove("build/test_tmp/save_bad_version.save");
    remove("build/test_tmp/save_bad_float.save");
    remove("build/test_tmp/save_missing_field.save");
    remove("build/test_tmp/save_bad_flag.save");
    remove("build/test_tmp/scene_camera_roundtrip.hscene");
    henka_test_unique_settings();
    henka_test_large_settings();
}
