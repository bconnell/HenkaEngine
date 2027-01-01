#ifndef SANDBOX3D_MCP_SERVER_H
#define SANDBOX3D_MCP_SERVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <henka/result.h>
#include <henka/authoring_sculpt.h>
#include <henka/authoring_simplify.h>

#define SANDBOX3D_MCP_MAX_REQUEST_BYTES 8192U
/* Small fixed reply and test-seam buffer; NOT the live observation limit. */
#define SANDBOX3D_MCP_MAX_RESPONSE_BYTES 32768U
#define SANDBOX3D_MCP_MAX_CANDIDATE_ID_BYTES 256U

typedef struct sandbox3d_mcp_server sandbox3d_mcp_server;

/* Callbacks are owned by the product host. The protocol layer owns request
 * framing and never stores product state or IDs. Observation returns one
 * complete henka_malloc-owned JSON string, transferred to the server on success.
 * On failure it must leave *out_json NULL; partial JSON is never published. */
typedef struct sandbox3d_mcp_host
{
    void* user_data;
    henka_result (*observe)(
        void* user_data,
        char** out_json);
    henka_result (*select_object)(
        void* user_data,
        uint64_t document_id,
        char* out_json,
        size_t out_json_capacity);
    henka_result (*focus_camera)(
        void* user_data,
        uint64_t document_id,
        char* out_json,
        size_t out_json_capacity);
    henka_result (*set_authoring_selection_mode)(
        void* user_data,
        uint64_t document_id,
        const char* mode,
        char* out_json,
        size_t out_json_capacity);
    henka_result (*select_face)(
        void* user_data,
        uint64_t document_id,
        uint64_t face_id,
        char* out_json,
        size_t out_json_capacity);
    henka_result (*extrude_selected_faces)(
        void* user_data,
        uint64_t document_id,
        float distance,
        char* out_json,
        size_t out_json_capacity);
    henka_result (*undo_authoring)(
        void* user_data,
        uint64_t document_id,
        char* out_json,
        size_t out_json_capacity);
    henka_result (*redo_authoring)(
        void* user_data,
        uint64_t document_id,
        char* out_json,
        size_t out_json_capacity);
    henka_result (*capture_frame)(
        void* user_data, const char* label, char* out_json, size_t out_json_capacity);
    henka_result (*capture_status)(
        void* user_data, uint64_t ticket, char* out_json, size_t out_json_capacity);
    henka_result (*save_scene)(
        void* user_data, const char* token, char* out_json, size_t out_json_capacity);
    henka_result (*reload_scene)(
        void* user_data, const char* token, char* out_json, size_t out_json_capacity);
    henka_result (*request_exit)(
        void* user_data,
        char* out_json,
        size_t out_json_capacity);
    henka_result (*sculpt_dab)(
        void* user_data, uint64_t document_id, uint64_t geometry_revision,
        const henka_authoring_sculpt_dab* dab, uint32_t symmetry_axes,
        char* out_json, size_t out_json_capacity);
    henka_result (*simplify)(
        void* user_data,uint64_t document_id,uint64_t geometry_revision,
        const henka_authoring_simplify_options* options,bool triangulate_first,
        char* out_json,size_t out_json_capacity);
    henka_result (*create_profile)(
        void* user_data,const char* scene_token,uint64_t render_revision,const char* asset_name,
        const henka_vec2* points,size_t point_count,size_t segments,bool closed,bool smooth_sides,
        size_t validation_pair_budget,uint64_t working_byte_budget,char* out_json,size_t out_json_capacity);
} sandbox3d_mcp_host;

henka_result sandbox3d_mcp_server_create(
    const sandbox3d_mcp_host* host,
    const char* candidate_identity,
    sandbox3d_mcp_server** out_server);
void sandbox3d_mcp_server_destroy(sandbox3d_mcp_server* server);

/* Processes one complete newline-delimited JSON-RPC request without touching
 * stdin/stdout. This bounded test seam returns an explicit LIMIT error when
 * a complete response cannot fit; production poll can allocate the measured
 * observation frame instead. */
henka_result sandbox3d_mcp_server_process_line(
    sandbox3d_mcp_server* server,
    const char* line,
    char* out_response,
    size_t out_response_capacity);

/* Consume a fragment of the existing newline-delimited transport without
 * dispatching an incomplete frame. Stops at the first completed frame and
 * reports consumed bytes so the caller retains any suffix. Oversized or
 * NUL-containing frames are drained through their newline and rejected once. */
bool sandbox3d_mcp_server_consume_bytes(
    sandbox3d_mcp_server* server,
    const unsigned char* bytes,size_t byte_count,size_t* out_consumed,
    char* out_response,size_t out_response_capacity);

/* Process-local MCP stdio isolation, before engine/SDL startup. Keep an
 * exclusive non-inherited duplicate of the original stdout for protocol
 * responses; redirect ordinary stdout (including CRT and platform writes)
 * to stderr for the remaining process lifetime. Caller closes the returned
 * stream after the engine is destroyed. No global environment is changed. */
henka_result sandbox3d_mcp_stdio_isolate(FILE** out_protocol);
/* Polls local stdio without blocking the engine frame. At most one request
 * is consumed per call. Responses use the explicitly supplied isolated
 * protocol stream and are checked and flushed before returning. */
henka_result sandbox3d_mcp_server_poll(
    sandbox3d_mcp_server* server, FILE* protocol_output);

#endif
