#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "../examples/sandbox3d/mcp_server.h"

typedef struct test_host_state
{
    size_t observations;
    size_t observation_payload;
    size_t selections;
    size_t focuses;
    size_t captures;
    size_t capture_status_reads;
    size_t scene_saves;
    size_t scene_reloads;
    size_t mode_changes;
    size_t face_selections;
    size_t extrusions;
    size_t sculpt_dabs;
    size_t profiles;
    size_t simplifications;
    size_t undoes;
    size_t redoes;
    size_t exits;
    uint64_t selected_id;
    uint64_t selected_face_id;
    float extrusion_distance;
} test_host_state;

static henka_result test_observe(void* user_data, char** out_json)
{
    test_host_state* state = (test_host_state*)user_data;
    ++state->observations;
    *out_json = NULL;
    if (state->observation_payload)
    {
        const size_t payload = state->observation_payload;
        const char prefix[] = "{\"observed\":true,\"payload\":\"";
        const char suffix[] = "\"}";
        size_t length = sizeof(prefix)-1U+payload+sizeof(suffix);
        *out_json = (char*)henka_malloc(length);
        if (*out_json == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
        memcpy(*out_json,prefix,sizeof(prefix)-1U);
        memset(*out_json+sizeof(prefix)-1U,'x',payload);
        memcpy(*out_json+sizeof(prefix)-1U+payload,suffix,sizeof(suffix));
    }
    else
    {
        *out_json = (char*)henka_malloc(128U);
        if (*out_json == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
        (void)snprintf(*out_json, 128U, "{\"observed\":true,\"selected_id\":%llu}", (unsigned long long)state->selected_id);
    }
    return HENKA_SUCCESS;
}

static henka_result test_select(void* user_data, uint64_t document_id, char* out_json, size_t capacity)
{
    test_host_state* state = (test_host_state*)user_data;
    ++state->selections;
    if (document_id != 7U)
    {
        (void)snprintf(out_json, capacity, "{\"success\":false,\"error\":\"not_found\"}");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    state->selected_id = document_id;
    (void)snprintf(out_json, capacity, "{\"success\":true,\"document_id\":%llu}", (unsigned long long)document_id);
    return HENKA_SUCCESS;
}

static henka_result test_focus(void* user_data, uint64_t document_id, char* out_json, size_t capacity)
{
    test_host_state* state = (test_host_state*)user_data;
    ++state->focuses;
    if (document_id != state->selected_id || document_id != 7U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    (void)snprintf(out_json, capacity, "{\"success\":true,\"document_id\":%llu,\"camera\":{\"x\":3}}",
        (unsigned long long)document_id);
    return HENKA_SUCCESS;
}

static henka_result test_capture_frame(void* user_data,const char* label,char* out_json,size_t capacity)
{
    test_host_state* state=user_data;
    ++state->captures;
    if (strcmp(label,"visible-frame")!=0) return HENKA_ERROR_INVALID_ARGUMENT;
    (void)snprintf(out_json,capacity,"{\"success\":true,\"ticket\":23,\"state\":\"pending\"}");
    return HENKA_SUCCESS;
}

static henka_result test_capture_status(void* user_data,uint64_t ticket,char* out_json,size_t capacity)
{
    test_host_state* state=user_data;
    ++state->capture_status_reads;
    if (ticket!=23U || !state->captures) return HENKA_ERROR_INVALID_ARGUMENT;
    (void)snprintf(out_json,capacity,"{\"success\":true,\"ticket\":23,\"state\":\"published\",\"width\":320,\"height\":240}");
    return HENKA_SUCCESS;
}

static henka_result test_save_scene(void* user_data,const char* token,char* out_json,size_t capacity)
{
    test_host_state* state=user_data;
    ++state->scene_saves;
    if (strcmp(token,"6162")!=0) return HENKA_ERROR_INVALID_ARGUMENT;
    (void)snprintf(out_json,capacity,"{\"success\":true,\"state\":\"saved\"}");
    return HENKA_SUCCESS;
}
static henka_result test_reload_scene(void* user_data,const char* token,char* out_json,size_t capacity)
{
    test_host_state* state=user_data;
    ++state->scene_reloads;
    if (strcmp(token,"6162")!=0) return HENKA_ERROR_INVALID_ARGUMENT;
    (void)snprintf(out_json,capacity,"{\"success\":true,\"state\":\"confirmation_required\"}");
    return HENKA_SUCCESS;
}

static henka_result test_set_selection_mode(
    void* user_data,
    uint64_t document_id,
    const char* mode,
    char* out_json,
    size_t capacity)
{
    test_host_state* state = (test_host_state*)user_data;
    ++state->mode_changes;
    if (document_id != 7U || mode == NULL || strcmp(mode, "face") != 0)
    {
        (void)snprintf(out_json, capacity, "{\"success\":false,\"error\":\"invalid_mode\"}");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    (void)snprintf(out_json, capacity, "{\"success\":true,\"mode\":\"face\"}");
    return HENKA_SUCCESS;
}

static henka_result test_select_face(
    void* user_data,
    uint64_t document_id,
    uint64_t face_id,
    char* out_json,
    size_t capacity)
{
    test_host_state* state = (test_host_state*)user_data;
    ++state->face_selections;
    if (document_id != 7U || face_id != 3U)
    {
        (void)snprintf(out_json, capacity, "{\"success\":false,\"error\":\"invalid_face\"}");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    state->selected_face_id = face_id;
    (void)snprintf(
        out_json,
        capacity,
        "{\"success\":true,\"document_id\":%llu,\"face_id\":%llu}",
        (unsigned long long)document_id,
        (unsigned long long)face_id);
    return HENKA_SUCCESS;
}

static henka_result test_extrude_selected_faces(
    void* user_data,
    uint64_t document_id,
    float distance,
    char* out_json,
    size_t capacity)
{
    test_host_state* state = (test_host_state*)user_data;
    ++state->extrusions;
    if (document_id != 7U || distance <= 0.0f)
    {
        (void)snprintf(out_json, capacity, "{\"success\":false,\"error\":\"invalid_extrude\"}");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    state->extrusion_distance = distance;
    (void)snprintf(
        out_json,
        capacity,
        "{\"success\":true,\"document_id\":%llu,\"distance\":%.3f}",
        (unsigned long long)document_id,
        distance);
    return HENKA_SUCCESS;
}

static henka_result test_sculpt_dab(void* user_data,uint64_t document_id,uint64_t geometry_revision,
    const henka_authoring_sculpt_dab* dab,uint32_t symmetry_axes,char* out_json,size_t capacity)
{
    test_host_state* state=user_data;
    ++state->sculpt_dabs;
    if (document_id!=7U || geometry_revision!=23U || !dab || dab->mode!=HENKA_AUTHORING_SCULPT_GRAB ||
        dab->center.x!=1.0f || dab->center.y!=2.0f || dab->center.z!=3.0f ||
        dab->radius!=2.0f || dab->strength!=0.5f || dab->direction.x!=0.25f ||
        dab->direction.y!=0.0f || dab->direction.z!=0.0f || dab->preserve_features ||
        symmetry_axes!=HENKA_AUTHORING_SCULPT_SYMMETRY_X)
        return HENKA_ERROR_INVALID_ARGUMENT;
    (void)snprintf(out_json,capacity,"{\"success\":true,\"changed_vertices\":2}");
    return HENKA_SUCCESS;
}

static henka_result test_simplify(void* user_data,uint64_t document_id,uint64_t geometry_revision,
    const henka_authoring_simplify_options* options,bool triangulate_first,char* out_json,size_t capacity)
{
    test_host_state* state=user_data;++state->simplifications;
    if(document_id!=7U||geometry_revision!=23U||!options||options->target_triangles!=80U||
        options->max_position_displacement!=0.5||options->max_uv_displacement!=0.25||
        options->minimum_normal_dot!=0.75||!triangulate_first)return HENKA_ERROR_INVALID_ARGUMENT;
    (void)snprintf(out_json,capacity,"{\"success\":true,\"result_triangles\":80}");return HENKA_SUCCESS;
}

static henka_result test_profile(void* user_data,const char* token,uint64_t revision,
    const char* asset_name,const henka_vec2* points,size_t count,size_t segments,
    bool closed,bool smooth,size_t budget,uint64_t bytes,char* out_json,size_t capacity)
{
    test_host_state* state=user_data;++state->profiles;
    if(strcmp(token,"abcd")||revision!=23U||strcmp(asset_name,"test")||!points||
        count!=3U||segments!=8U||closed||!smooth||budget!=10U||bytes!=67108864U||
        points[0].x!=1.0f||points[0].y!=-2.0f||points[1].x!=1.5f||
        points[1].y!=0.0f||points[2].x!=1.0f||points[2].y!=2.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    (void)snprintf(out_json,capacity,"{\"success\":true,\"document_id\":88}");return HENKA_SUCCESS;
}

static henka_result test_exit(void* user_data, char* out_json, size_t capacity)
{
    test_host_state* state = (test_host_state*)user_data;
    ++state->exits;
    (void)snprintf(out_json, capacity, "{\"success\":true,\"shutdown_requested\":true}");
    return HENKA_SUCCESS;
}

static henka_result test_undo(
    void* user_data,
    uint64_t document_id,
    char* out_json,
    size_t capacity)
{
    test_host_state* state = (test_host_state*)user_data;
    ++state->undoes;
    if (document_id != 7U)
    {
        (void)snprintf(out_json, capacity, "{\"success\":false,\"error\":\"invalid_history_target\"}");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    (void)snprintf(
        out_json,
        capacity,
        "{\"success\":true,\"document_id\":%llu,\"operation\":\"undo\"}",
        (unsigned long long)document_id);
    return HENKA_SUCCESS;
}

static henka_result test_redo(
    void* user_data,
    uint64_t document_id,
    char* out_json,
    size_t capacity)
{
    test_host_state* state = (test_host_state*)user_data;
    ++state->redoes;
    if (document_id != 7U)
    {
        (void)snprintf(out_json, capacity, "{\"success\":false,\"error\":\"invalid_history_target\"}");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    (void)snprintf(
        out_json,
        capacity,
        "{\"success\":true,\"document_id\":%llu,\"operation\":\"redo\"}",
        (unsigned long long)document_id);
    return HENKA_SUCCESS;
}

static int expect_contains(const char* value, const char* needle, const char* label)
{
    if (value == NULL || needle == NULL || strstr(value, needle) == NULL)
    {
        fprintf(stderr, "MCP test failed: %s\n", label);
        return 0;
    }
    return 1;
}

static int expect_balanced_json(const char* value, const char* label)
{
    size_t index;
    int braces = 0;
    int brackets = 0;
    bool in_string = false;
    bool escaped = false;

    if (value == NULL || value[0] == '\0')
    {
        fprintf(stderr, "MCP test failed: %s\n", label);
        return 0;
    }
    for (index = 0U; value[index] != '\0'; ++index)
    {
        const char character = value[index];
        if (in_string)
        {
            if (escaped)
            {
                escaped = false;
            }
            else if (character == '\\')
            {
                escaped = true;
            }
            else if (character == '"')
            {
                in_string = false;
            }
            continue;
        }
        if (character == '"')
        {
            in_string = true;
        }
        else if (character == '{')
        {
            ++braces;
        }
        else if (character == '}')
        {
            --braces;
        }
        else if (character == '[')
        {
            ++brackets;
        }
        else if (character == ']')
        {
            --brackets;
        }
        if (braces < 0 || brackets < 0)
        {
            fprintf(stderr, "MCP test failed: %s\n", label);
            return 0;
        }
    }
    if (in_string || escaped || braces != 0 || brackets != 0)
    {
        fprintf(stderr, "MCP test failed: %s\n", label);
        return 0;
    }
    return 1;
}

/* Independent production transport regression. Four pipelined complete frames
 * arrive in one read; an intentionally large result is measured and emitted
 * whole before the following request. Allocation failures must remain JSON and not
 * invoke mutation or leave the next frame stranded. */
static int test_large_transport(sandbox3d_mcp_server* server, test_host_state* state)
{
    static const char requests[] =
        "{\"jsonrpc\":\"2.0\",\"id\":91,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\",\"arguments\":{}}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":92,\"method\":\"tools/list\"}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":93,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\",\"arguments\":{}}}\n"
        "{\"jsonrpc\":\"2.0\",\"id\":94,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\",\"arguments\":{}}}\n";
    enum { PAYLOAD = 100000 };
    const size_t memory_before = henka_memory_get_allocation_count();
    const size_t observations_before=state->observations;
    FILE* output=NULL;
    char* line=NULL;
    int ok=0;
#if defined(_WIN32)
    HANDLE read_pipe=NULL, write_pipe=NULL;
    HANDLE original_input=GetStdHandle(STD_INPUT_HANDLE);
    DWORD written=0U;
    if (!CreatePipe(&read_pipe,&write_pipe,NULL,0U)) goto cleanup;
    if (!WriteFile(write_pipe,requests,(DWORD)(sizeof(requests)-1U),&written,NULL) ||
        written!=(DWORD)(sizeof(requests)-1U) ||
        !SetStdHandle(STD_INPUT_HANDLE,read_pipe)) goto cleanup;
#else
    int descriptors[2]={-1,-1};
    int original_input=dup(STDIN_FILENO);
    if (pipe(descriptors)!=0) goto cleanup;
    if (write(descriptors[1],requests,sizeof(requests)-1U)!=(ssize_t)(sizeof(requests)-1U) ||
        dup2(descriptors[0],STDIN_FILENO)<0) goto cleanup;
#endif
#if defined(_WIN32)
    if (tmpfile_s(&output)!=0) goto cleanup;
#else
    output=tmpfile();
#endif
    line=(char*)henka_malloc(PAYLOAD+4096U);
    if (!output || !line) goto cleanup;
    state->observation_payload=PAYLOAD;
    if (sandbox3d_mcp_server_poll(server,output)!=HENKA_SUCCESS ||
        sandbox3d_mcp_server_poll(server,output)!=HENKA_SUCCESS) goto cleanup;
    /* The first allocation builds the mock state; the second, exact envelope,
     * must fail with a valid response. Next request fails its host allocation. */
    henka_memory_test_fail_after(1U);
    if (sandbox3d_mcp_server_poll(server,output)!=HENKA_SUCCESS ||
        sandbox3d_mcp_server_poll(server,output)!=HENKA_SUCCESS) goto cleanup;
    henka_memory_test_disable_failures();
    rewind(output);
    if (!fgets(line,PAYLOAD+4096U,output) ||
        !expect_balanced_json(line,"large complete transport observation") ||
        !expect_contains(line,"\"id\":91","large observation identity") ||
        strlen(line)<PAYLOAD || line[strlen(line)-1U]!='\n') goto cleanup;
    {
        const char* payload=strstr(line,"\"payload\":\"");
        size_t count=0U;
        if (!payload) goto cleanup;
        payload+=strlen("\"payload\":\"");
        while (*payload=='x') {++payload;++count;}
        if (count!=PAYLOAD || *payload!='\"') goto cleanup;
    }
    if (!fgets(line,PAYLOAD+4096U,output) || !expect_balanced_json(line,"next frame JSON") ||
        !expect_contains(line,"\"id\":92","next pipelined identity") ||
        !fgets(line,PAYLOAD+4096U,output) || !expect_balanced_json(line,"failure frame JSON") ||
        !expect_contains(line,"\"id\":93","OOM frame identity") ||
        !expect_contains(line,"\"error\":","explicit envelope allocation error") ||
        !fgets(line,PAYLOAD+4096U,output) || !expect_balanced_json(line,"host allocation failure frame JSON") ||
        !expect_contains(line,"\"id\":94","host allocation OOM identity") ||
        !expect_contains(line,"\"isError\":true","explicit host allocation error") ||
        !expect_contains(line,"\"state\":null","no partial JSON on failure") ||
        fgets(line,PAYLOAD+4096U,output)!=NULL || state->observations!=observations_before+3U)
        goto cleanup;
    ok=1;
cleanup:
    state->observation_payload=0U;
    henka_memory_test_disable_failures();
    henka_free(line);
    if (output) fclose(output);
#if defined(_WIN32)
    (void)SetStdHandle(STD_INPUT_HANDLE,original_input);
    if (read_pipe) CloseHandle(read_pipe);
    if (write_pipe) CloseHandle(write_pipe);
#else
    if (original_input>=0) {(void)dup2(original_input,STDIN_FILENO);close(original_input);}
    if (descriptors[0]>=0) close(descriptors[0]);
    if (descriptors[1]>=0) close(descriptors[1]);
#endif
    if (henka_memory_get_allocation_count()!=memory_before) return 0;
    return ok;
}

int main(void)
{
    sandbox3d_mcp_host host;
    sandbox3d_mcp_server* server = NULL;
    test_host_state state = {0};
    char response[SANDBOX3D_MCP_MAX_RESPONSE_BYTES];
    char oversized[SANDBOX3D_MCP_MAX_REQUEST_BYTES + 2U];
    int result = 1;

    host.user_data = &state;
    host.observe = test_observe;
    host.select_object = test_select;
    host.focus_camera = test_focus;
    host.set_authoring_selection_mode = test_set_selection_mode;
    host.select_face = test_select_face;
    host.extrude_selected_faces = test_extrude_selected_faces;
    host.undo_authoring = test_undo;
    host.redo_authoring = test_redo;
    host.capture_frame = test_capture_frame;
    host.capture_status = test_capture_status;
    host.save_scene = test_save_scene;
    host.reload_scene = test_reload_scene;
    host.request_exit = test_exit;
    host.sculpt_dab = test_sculpt_dab;
    host.simplify=test_simplify;
    host.create_profile=test_profile;
    memset(oversized, 'x', sizeof(oversized));
    oversized[sizeof(oversized) - 1U] = '\0';

    if (sandbox3d_mcp_server_create(&host, "candidate-test", &server) != HENKA_SUCCESS)
    {
        return 1;
    }
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"server/discover\"}",
        response,
        sizeof(response)) != HENKA_SUCCESS ||
        !expect_balanced_json(response, "valid discovery JSON") ||
        !expect_contains(response, "henka.focus_camera", "focus discovery advertisement") ||
        !expect_contains(response, "henka.capture_frame", "tracked frame capture discovery") ||
        !expect_contains(response, "henka.capture_status", "tracked capture status discovery") ||
        !expect_contains(response, "henka.save_scene", "canonical scene save discovery") ||
        !expect_contains(response, "henka.reload_scene", "canonical scene reload discovery") ||
        !expect_contains(response, "2026-07-28", "current MCP spec discovery")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}",
        response,
        sizeof(response)) != HENKA_SUCCESS ||
        !expect_balanced_json(response, "valid tools JSON") ||
        !expect_contains(response, "henka.select_object", "select tool discovery") ||
        !expect_contains(response, "henka.focus_camera", "focus camera tool discovery") ||
        !expect_contains(response, "henka.capture_frame", "tracked capture tool") ||
        !expect_contains(response, "henka.capture_status", "tracked receipt tool") ||
        !expect_contains(response, "henka.save_scene", "canonical save tool") ||
        !expect_contains(response, "henka.reload_scene", "canonical reload tool") ||
        !expect_contains(response, "henka.authoring_select_face", "face selection tool discovery") ||
        !expect_contains(response, "henka.authoring_extrude_faces", "face extrusion tool discovery") ||
        !expect_contains(response, "henka.authoring_sculpt_dab", "symmetric sculpt tool discovery") ||
        !expect_contains(response,"henka.authoring_simplify","simplify tool discovery") ||
        !expect_contains(response,"henka.authoring_create_profile","profile tool discovery") ||
        !expect_contains(response, "henka.authoring_undo", "authoring undo tool discovery") ||
        !expect_contains(response, "henka.authoring_redo", "authoring redo tool discovery") ||
        !expect_contains(response, "additionalProperties\":false", "bounded tool schema")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":201,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.capture_frame\",\"arguments\":{\"label\":\"visible-frame\"}}}",
        response,sizeof(response))!=HENKA_SUCCESS || state.captures!=1U ||
        !expect_contains(response,"\"state\":\"pending\"","capture admission is not completion")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":202,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.capture_status\",\"arguments\":{\"ticket\":23}}}",
        response,sizeof(response))!=HENKA_SUCCESS || state.capture_status_reads!=1U ||
        !expect_contains(response,"\"state\":\"published\"","terminal receipt")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":203,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.capture_frame\",\"arguments\":{\"label\":\"../other\"}}}",
        response,sizeof(response))==HENKA_SUCCESS || state.captures!=1U ||
        !expect_contains(response,"-32602","path traversal label rejected before host")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":204,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.capture_frame\",\"arguments\":{\"label\":\"visible-frame\",\"path\":\"other\"}}}",
        response,sizeof(response))==HENKA_SUCCESS || state.captures!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":205,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.capture_status\",\"arguments\":{\"ticket\":0}}}",
        response,sizeof(response))==HENKA_SUCCESS || state.capture_status_reads!=1U ||
        !expect_contains(response,"-32602","zero ticket rejected before host")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":206,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.capture_status\",\"arguments\":{\"ticket\":22}}}",
        response,sizeof(response))==HENKA_SUCCESS || state.capture_status_reads!=2U ||
        !expect_contains(response,"\"isError\":true","stale receipt rejected")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":211,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.save_scene\",\"arguments\":{\"scene_token\":\"6162\"}}}",
        response,sizeof(response))!=HENKA_SUCCESS || state.scene_saves!=1U ||
        !expect_contains(response,"\"state\":\"saved\"","canonical save receipt")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":212,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.reload_scene\",\"arguments\":{\"scene_token\":\"6162\"}}}",
        response,sizeof(response))!=HENKA_SUCCESS || state.scene_reloads!=1U ||
        !expect_contains(response,"\"state\":\"confirmation_required\"","reload confirmation is not completion")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":213,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.save_scene\",\"arguments\":{\"scene_token\":\"../scene.hscene\"}}}",
        response,sizeof(response))==HENKA_SUCCESS || state.scene_saves!=1U ||
        !expect_contains(response,"-32602","path identity rejected before host")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":214,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.reload_scene\",\"arguments\":{\"scene_token\":\"61\",\"discard\":true}}}",
        response,sizeof(response))==HENKA_SUCCESS || state.scene_reloads!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":215,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.save_scene\",\"arguments\":{\"scene_token\":\"61\"}}}",
        response,sizeof(response))==HENKA_SUCCESS || state.scene_saves!=2U ||
        !expect_contains(response,"\"isError\":true","stale persistence identity rejected")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\",\"arguments\":{}}}",
        response,
        sizeof(response)) != HENKA_SUCCESS ||
        !expect_balanced_json(response, "valid observe JSON") ||
        state.observations != 1U ||
        !expect_contains(response, "candidate-test", "candidate identity") ||
        !expect_contains(response, "observed", "authoritative observation")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":7}}}",
        response,
        sizeof(response)) != HENKA_SUCCESS ||
        !expect_balanced_json(response, "valid selection JSON") ||
        state.selections != 1U ||
        !expect_contains(response, "document_id\":7", "persistent selection identity")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":101,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.focus_camera\",\"arguments\":{\"document_id\":7}}}",
        response, sizeof(response)) != HENKA_SUCCESS || state.focuses != 1U || state.selected_id != 7U ||
        !expect_balanced_json(response, "valid focus JSON") ||
        !expect_contains(response, "\"camera\":{\"x\":3}", "focus result")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":102,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.focus_camera\",\"arguments\":{\"document_id\":8}}}",
        response, sizeof(response)) != HENKA_ERROR_INVALID_ARGUMENT || state.focuses != 2U || state.selected_id != 7U ||
        !expect_contains(response, "\"isError\":true", "stale focus rejected")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":103,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.focus_camera\",\"arguments\":{\"document_id\":7,\"path\":\"elsewhere\"}}}",
        response, sizeof(response)) != HENKA_ERROR_INVALID_ARGUMENT || state.focuses != 2U ||
        !expect_contains(response, "-32600", "unknown focus argument rejected before host")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":104,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.focus_camera\",\"arguments\":{\"document_id\":0}}}",
        response, sizeof(response)) != HENKA_ERROR_INVALID_ARGUMENT || state.focuses != 2U ||
        !expect_contains(response, "-32602", "zero focus identity rejected before host")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":105,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.focus_camera\",\"arguments\":{\"document_id\":7,\"face_id\":3}}}",
        response, sizeof(response)) != HENKA_ERROR_INVALID_ARGUMENT || state.focuses != 2U ||
        !expect_contains(response, "-32602", "wrong focus schema rejected before host")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_set_selection_mode\",\"arguments\":{\"document_id\":7,\"mode\":\"face\"}}}",
        response,
        sizeof(response)) != HENKA_SUCCESS ||
        state.mode_changes != 1U ||
        !expect_balanced_json(response, "valid authoring mode JSON") ||
        !expect_contains(response, "mode\":\"face\"", "face mode result")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_select_face\",\"arguments\":{\"document_id\":7,\"face_id\":3}}}",
        response,
        sizeof(response)) != HENKA_SUCCESS ||
        state.face_selections != 1U ||
        state.selected_face_id != 3U ||
        !expect_balanced_json(response, "valid face selection JSON") ||
        !expect_contains(response, "face_id\":3", "face selection result")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_extrude_faces\",\"arguments\":{\"document_id\":7,\"distance\":0.25}}}",
        response,
        sizeof(response)) != HENKA_SUCCESS ||
        state.extrusions != 1U ||
        state.extrusion_distance < 0.249f || state.extrusion_distance > 0.251f ||
        !expect_balanced_json(response, "valid face extrusion JSON") ||
        !expect_contains(response, "distance\":0.250", "face extrusion result")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":74,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_simplify\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"target_triangles\":80,\"max_position_displacement\":0.5,\"max_uv_displacement\":0.25,\"minimum_normal_dot\":0.75,\"triangulate_first\":true}}}",response,sizeof(response))!=HENKA_SUCCESS ||
        state.simplifications!=1U || !expect_balanced_json(response,"valid simplification") || !expect_contains(response,"result_triangles","simplification result")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":75,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_simplify\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"target_triangles\":0,\"max_position_displacement\":0.5,\"max_uv_displacement\":0.25,\"minimum_normal_dot\":0.75,\"triangulate_first\":true}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.simplifications!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":76,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_simplify\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"target_triangles\":4294967296,\"max_position_displacement\":0.5,\"max_uv_displacement\":0.25,\"minimum_normal_dot\":0.75,\"triangulate_first\":true}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.simplifications!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":77,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_simplify\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"target_triangles\":80,\"max_position_displacement\":0.5,\"max_uv_displacement\":0.25,\"minimum_normal_dot\":0.75,\"triangulate_first\":true,\"min_extra\":1}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.simplifications!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":78,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_simplify\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"target_triangles\":80,\"max_position_displacement\":0.5,\"max_uv_displacement\":0.25,\"minimum_normal_dot\":0,\"triangulate_first\":true}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.simplifications!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":79,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_simplify\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"target_triangles\":80,\"max_position_displacement\":0.5,\"max_uv_displacement\":-0.2,\"minimum_normal_dot\":0.75,\"triangulate_first\":true}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.simplifications!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":80,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_simplify\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"target_triangles\":80,\"max_position_displacement\":0.5,\"max_uv_displacement\":0.25,\"minimum_normal_dot\":0.75,\"triangulate_first\":\"true\"}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.simplifications!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":81,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_create_profile\",\"arguments\":{\"scene_token\":\"abcd\",\"render_revision\":23,\"asset_name\":\"test\",\"points\":[[1,-2],[1.5,0],[1,2]],\"segments\":8,\"closed\":false,\"smooth_sides\":true,\"validation_pair_budget\":10,\"working_byte_budget\":67108864}}}",response,sizeof(response))!=HENKA_SUCCESS || state.profiles!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":82,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_create_profile\",\"arguments\":{\"scene_token\":\"abcd\",\"render_revision\":23,\"asset_name\":\"test\",\"points\":[[1,-2,7],[1,2]],\"segments\":8,\"closed\":false,\"smooth_sides\":true,\"validation_pair_budget\":10,\"working_byte_budget\":67108864}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.profiles!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":83,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_create_profile\",\"arguments\":{\"scene_token\":\"abcd\",\"render_revision\":23,\"asset_name\":\"test\",\"points\":[[1,-2],[\"1\",2]],\"segments\":8,\"closed\":false,\"smooth_sides\":true,\"validation_pair_budget\":10,\"working_byte_budget\":67108864}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.profiles!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":84,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_create_profile\",\"arguments\":{\"scene_token\":\"abcd\",\"render_revision\":23,\"asset_name\":\"test\",\"points\":[[0,-2],[1,2]],\"segments\":8,\"closed\":false,\"smooth_sides\":true,\"validation_pair_budget\":10,\"working_byte_budget\":67108864}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.profiles!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":85,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_create_profile\",\"arguments\":{\"scene_token\":\"abcd\",\"render_revision\":23,\"asset_name\":\"test\",\"points\":[[1,-2],[1,2]],\"segments\":8,\"closed\":true,\"smooth_sides\":true,\"validation_pair_budget\":10,\"working_byte_budget\":67108864}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.profiles!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":86,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_create_profile\",\"arguments\":{\"scene_token\":\"abcd\",\"render_revision\":23,\"asset_name\":\"test\",\"points\":[[1,-2],[1,2]],\"segments\":2,\"closed\":false,\"smooth_sides\":true,\"validation_pair_budget\":10,\"working_byte_budget\":67108864}}}",response,sizeof(response))!=HENKA_ERROR_INVALID_ARGUMENT || state.profiles!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":70,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_sculpt_dab\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"mode\":\"grab\",\"center_x\":1,\"center_y\":2,\"center_z\":3,\"radius\":2,\"strength\":0.5,\"direction_x\":0.25,\"direction_y\":0,\"direction_z\":0,\"symmetry_axes\":1,\"preserve_features\":false}}}",response,sizeof(response)) != HENKA_SUCCESS ||
        state.sculpt_dabs!=1U || !expect_balanced_json(response,"valid sculpt JSON") ||
        !expect_contains(response,"changed_vertices\":2","sculpt receipt")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":71,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_sculpt_dab\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"mode\":\"grab\",\"center_x\":1,\"center_y\":2,\"center_z\":3,\"radius\":2,\"strength\":0.5,\"direction_x\":0.25,\"direction_y\":0,\"direction_z\":0,\"symmetry_axes\":8,\"preserve_features\":false}}}",response,sizeof(response)) != HENKA_ERROR_INVALID_ARGUMENT ||
        state.sculpt_dabs!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":72,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_sculpt_dab\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"mode\":\"grab\",\"center_x\":1,\"center_y\":2,\"center_z\":3,\"radius\":2,\"strength\":0.5,\"direction_x\":0.25,\"direction_y\":0,\"direction_z\":0,\"symmetry_axes\":1,\"preserve_features\":\"false\"}}}",response,sizeof(response)) != HENKA_ERROR_INVALID_ARGUMENT ||
        state.sculpt_dabs!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,"{\"jsonrpc\":\"2.0\",\"id\":73,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_sculpt_dab\",\"arguments\":{\"document_id\":7,\"geometry_revision\":23,\"mode\":\"unknown\",\"center_x\":1,\"center_y\":2,\"center_z\":3,\"radius\":2,\"strength\":0.5,\"direction_x\":0.25,\"direction_y\":0,\"direction_z\":0,\"symmetry_axes\":1,\"preserve_features\":false}}}",response,sizeof(response)) != HENKA_ERROR_INVALID_ARGUMENT ||
        state.sculpt_dabs!=1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_undo\",\"arguments\":{\"document_id\":7}}}",
        response,
        sizeof(response)) != HENKA_SUCCESS ||
        state.undoes != 1U ||
        !expect_balanced_json(response, "valid authoring undo JSON") ||
        !expect_contains(response, "operation\":\"undo\"", "authoring undo result")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_redo\",\"arguments\":{\"document_id\":7}}}",
        response,
        sizeof(response)) != HENKA_SUCCESS ||
        state.redoes != 1U ||
        !expect_balanced_json(response, "valid authoring redo JSON") ||
        !expect_contains(response, "operation\":\"redo\"", "authoring redo result")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":8}}}",
        response,
        sizeof(response)) != HENKA_ERROR_INVALID_ARGUMENT ||
        !expect_balanced_json(response, "valid semantic error JSON") ||
        !expect_contains(response, "isError\":true", "structured semantic failure")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.unknown\",\"arguments\":{}}}",
            response,
            sizeof(response)) != HENKA_ERROR_UNKNOWN ||
        !expect_contains(response, "not advertised", "unknown tool rejection")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{}}}",
            response,
            sizeof(response)) != HENKA_ERROR_INVALID_ARGUMENT ||
        !expect_contains(response, "-32602", "invalid argument rejection")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server, oversized, response, sizeof(response)) != HENKA_ERROR_LIMIT ||
        !expect_contains(response, "exceeds", "bounded oversized request rejection")) goto cleanup;
    if (sandbox3d_mcp_server_process_line(
            server,
            "{\"jsonrpc\":\"2.0\",\"id\":13,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.exit\",\"arguments\":{}}}",
            response,
            sizeof(response)) != HENKA_SUCCESS ||
        state.exits != 1U ||
        !expect_contains(response, "shutdown_requested", "bounded shutdown")) goto cleanup;
    /* Reject ambiguous, malformed and schema-invalid requests before any
     * product callback. A valid string ID must remain a JSON string. */
    const char* rejected[]={
        "{\"jsonrpc\":\"2.0\",\"id\":20,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":7.5}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":21,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":7,\"document_id\":8}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":22,\"method\":\"tools/call\",\"document_id\":7,\"params\":{\"name\":\"henka.select_object\",\"arguments\":{}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":23,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"nested\":{\"document_id\":7}}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":24,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":7}}} trailing",
        "{\"jsonrpc\":\"2.0\",\"id\":25,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":07}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":26,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":7,\"extra\":true}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":27,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":7e0}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":28,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_set_selection_mode\",\"arguments\":{\"document_id\":7,\"mode\":\"invalid\"}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":29,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_extrude_faces\",\"arguments\":{\"document_id\":7,\"distance\":1000001}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":30,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.exit\",\"arguments\":{\"extra\":1}}}",
        "{\"jsonrpc\":\"1.0\",\"id\":31,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\",\"arguments\":{}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":32,\"id\":33,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\",\"arguments\":{}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":true,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\",\"arguments\":{}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":34,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\",\"arguments\":[]} }",
        "{\"jsonrpc\":\"2.0\",\"id\":35,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":7,\"face_id\":3}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":36,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":18446744073709551616}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":37,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":7,}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":38,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":7,\"document_\\u0069d\":8}}}",
        "{\"jsonrpc\":\"2.0\",\"id\":\"bad\\uD800\",\"method\":\"tools/list\"}",
        "{\"jsonrpc\":\"2.0\",\"id\":39,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.authoring_extrude_faces\",\"arguments\":{\"document_id\":7,\"distance\":0x1p0}}}"
    };
    const test_host_state previous=state;
    unsigned char previous_bytes[sizeof(state)];
    memcpy(previous_bytes,&state,sizeof(state));
    for(size_t i=0U;i<sizeof(rejected)/sizeof(rejected[0]);++i)
    {
        if(sandbox3d_mcp_server_process_line(server,rejected[i],response,sizeof(response))==HENKA_SUCCESS ||
           memcmp(&state,previous_bytes,sizeof(state))!=0 || !expect_balanced_json(response,"valid protocol rejection"))
        {
            fprintf(stderr,"MCP accepted or dispatched invalid request %zu\n",i);
            goto cleanup;
        }
    }
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":\"client-7\",\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\"}}",
        response,sizeof(response))!=HENKA_SUCCESS ||
        !expect_contains(response,"\"id\":\"client-7\"","string ID preserved") ||
        state.observations!=previous.observations+1U) goto cleanup;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":\"a\\\"b\\uD83D\\uDE00\",\"method\":\"tools/list\"}",
        response,sizeof(response))!=HENKA_SUCCESS ||
        !expect_contains(response,"\"id\":\"a\\\"b\\uD83D\\uDE00\"","escaped string ID preserved")) goto cleanup;
    /* Transport: fragment and coalesce requests without dispatching partial
     * bytes or suffixes of rejected frames, including embedded NUL. */
    const char* first="{\"jsonrpc\":\"2.0\",\"id\":40,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\"}}";
    const char* second="\n{\"jsonrpc\":\"2.0\",\"id\":41,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\"}}\n";
    size_t consumed=0U;
    const size_t observation_count=state.observations;
    for(size_t i=0U;i<strlen(first);++i)
        if(sandbox3d_mcp_server_consume_bytes(server,(const unsigned char*)first+i,1U,&consumed,response,sizeof(response)) ||
            consumed!=1U || response[0] || state.observations!=observation_count) goto cleanup;
    if(!sandbox3d_mcp_server_consume_bytes(server,(const unsigned char*)second,strlen(second),&consumed,response,sizeof(response)) ||
        consumed!=1U || state.observations!=observation_count+1U || !expect_contains(response,"\"id\":40","first frame")) goto cleanup;
    if(!sandbox3d_mcp_server_consume_bytes(server,(const unsigned char*)second+1,strlen(second)-1U,&consumed,response,sizeof(response)) ||
        consumed!=strlen(second)-1U || state.observations!=observation_count+2U || !expect_contains(response,"\"id\":41","second frame")) goto cleanup;
    const unsigned char nul_prefix[]={0,'x'};
    if(sandbox3d_mcp_server_consume_bytes(server,nul_prefix,sizeof(nul_prefix),&consumed,response,sizeof(response)) ||
        consumed!=sizeof(nul_prefix) || response[0]) goto cleanup;
    const char* valid_suffix="{\"jsonrpc\":\"2.0\",\"id\":42,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.exit\"}}\n";
    if(!sandbox3d_mcp_server_consume_bytes(server,(const unsigned char*)valid_suffix,strlen(valid_suffix),&consumed,response,sizeof(response)) ||
        state.exits!=previous.exits || !expect_contains(response,"-32600","NUL frame rejected")) goto cleanup;
    if(sandbox3d_mcp_server_consume_bytes(server,(const unsigned char*)oversized,sizeof(oversized)-1U,&consumed,response,sizeof(response)) ||
        consumed!=sizeof(oversized)-1U || response[0]) goto cleanup;
    if(!sandbox3d_mcp_server_consume_bytes(server,(const unsigned char*)valid_suffix,strlen(valid_suffix),&consumed,response,sizeof(response)) ||
        state.exits!=previous.exits || !expect_contains(response,"-32600","overlong frame drained")) goto cleanup;
    if(!sandbox3d_mcp_server_consume_bytes(server,(const unsigned char*)valid_suffix,strlen(valid_suffix),&consumed,response,sizeof(response)) ||
        state.exits!=previous.exits+1U || !expect_contains(response,"\"id\":42","clean next frame")) goto cleanup;
    /* Existing packaged MCP smoke sends protocol metadata. It must remain
     * compatible, and metadata cannot substitute for a tool argument. */
    if(sandbox3d_mcp_server_process_line(server,
       "{\"jsonrpc\":\"2.0\",\"id\":43,\"method\":\"server/discover\",\"params\":{\"_meta\":{\"io.modelcontextprotocol/clientInfo\":{\"name\":\"henka-mcp-smoke\",\"version\":\"1.0\"},\"protocolVersion\":\"2026-07-28\",\"nested\":[null,true,false,{\"id\":99}]}}}",
       response,sizeof(response))!=HENKA_SUCCESS || !expect_contains(response,"\"id\":43","trusted envelope identity")) goto cleanup;
    const size_t selections_before_meta=state.selections;
    if(sandbox3d_mcp_server_process_line(server,
       "{\"jsonrpc\":\"2.0\",\"id\":44,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"_meta\":{\"arguments\":{\"document_id\":7}}}}",
       response,sizeof(response))==HENKA_SUCCESS || state.selections!=selections_before_meta) goto cleanup;
    if(sandbox3d_mcp_server_process_line(server,
       "{\"jsonrpc\":\"2.0\",\"id\":45,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.select_object\",\"arguments\":{\"document_id\":7},\"_meta\":{\"name\":\"henka.exit\",\"document_id\":8}}}",
       response,sizeof(response))!=HENKA_SUCCESS || state.selections!=selections_before_meta+1U ||
       state.selected_id!=7U || state.exits!=previous.exits+1U) goto cleanup;
    /* Fixed caller receives explicit error instead of truncated response. */
    state.observation_payload=100000U;
    if (sandbox3d_mcp_server_process_line(server,
        "{\"jsonrpc\":\"2.0\",\"id\":90,\"method\":\"tools/call\",\"params\":{\"name\":\"henka.observe\",\"arguments\":{}}}",
        response,sizeof(response))!=HENKA_ERROR_LIMIT ||
        !expect_balanced_json(response,"bounded buffer error") ||
        !expect_contains(response,"\"id\":90","bounded buffer identity") ||
        !expect_contains(response,"\"error\":","bounded buffer explicit error")) goto cleanup;
    state.observation_payload=0U;
    if (!test_large_transport(server,&state)) goto cleanup;
    result = 0;

cleanup:
    sandbox3d_mcp_server_destroy(server);
    return result;
}
