#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "mcp_server.h"
#include "editor_automation_frame_capture.h"
#include <henka/scene_document.h>

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#else
#include <sys/select.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#endif

#include <henka/memory.h>

struct sandbox3d_mcp_server
{
    sandbox3d_mcp_host host;
    char candidate_identity[SANDBOX3D_MCP_MAX_CANDIDATE_ID_BYTES];
    char frame[SANDBOX3D_MCP_MAX_REQUEST_BYTES+1U];
    size_t frame_length;
    bool frame_rejected;
    unsigned char pending[SANDBOX3D_MCP_MAX_REQUEST_BYTES+1U];
    size_t pending_offset,pending_length;
    bool stdin_closed;
};

typedef struct sandbox3d_mcp_writer
{
    char* buffer;
    size_t capacity;
    size_t length;
    bool valid;
} sandbox3d_mcp_writer;

static void sandbox3d_mcp_writer_init(
    sandbox3d_mcp_writer* writer,
    char* buffer,
    size_t capacity)
{
    if (writer == NULL)
    {
        return;
    }
    writer->buffer = buffer;
    writer->capacity = capacity;
    writer->length = 0U;
    writer->valid = capacity > 0U;
    if (writer->valid && writer->buffer != NULL)
    {
        writer->buffer[0] = '\0';
    }
}

static void sandbox3d_mcp_writer_char(
    sandbox3d_mcp_writer* writer,
    char value)
{
    if (writer == NULL || !writer->valid || writer->length + 1U >= writer->capacity)
    {
        if (writer != NULL)
        {
            writer->valid = false;
        }
        return;
    }
    if (writer->buffer != NULL) writer->buffer[writer->length] = value;
    ++writer->length;
    if (writer->buffer != NULL) writer->buffer[writer->length] = '\0';
}

static void sandbox3d_mcp_writer_literal(
    sandbox3d_mcp_writer* writer,
    const char* value)
{
    size_t index;
    if (writer == NULL || value == NULL)
    {
        if (writer != NULL)
        {
            writer->valid = false;
        }
        return;
    }
    for (index = 0U; value[index] != '\0'; ++index)
    {
        sandbox3d_mcp_writer_char(writer, value[index]);
    }
}

static void sandbox3d_mcp_writer_json_string(
    sandbox3d_mcp_writer* writer,
    const char* value)
{
    size_t index;
    if (writer == NULL || value == NULL)
    {
        if (writer != NULL)
        {
            writer->valid = false;
        }
        return;
    }
    sandbox3d_mcp_writer_char(writer, '"');
    for (index = 0U; value[index] != '\0' && writer->valid; ++index)
    {
        const unsigned char character = (unsigned char)value[index];
        switch (character)
        {
            case '"': sandbox3d_mcp_writer_literal(writer, "\\\""); break;
            case '\\': sandbox3d_mcp_writer_literal(writer, "\\\\"); break;
            case '\n': sandbox3d_mcp_writer_literal(writer, "\\n"); break;
            case '\r': sandbox3d_mcp_writer_literal(writer, "\\r"); break;
            case '\t': sandbox3d_mcp_writer_literal(writer, "\\t"); break;
            default:
                if (character < 0x20U)
                {
                    writer->valid = false;
                }
                else
                {
                    sandbox3d_mcp_writer_char(writer, (char)character);
                }
                break;
        }
    }
    sandbox3d_mcp_writer_char(writer, '"');
}

/* This adapter intentionally accepts only the advertised request envelope,
 * params object, and flat tool arguments. The input byte limit is the existing
 * transport bound; nested schema depth is determined by the actual contract. */
typedef struct sandbox3d_mcp_span
{
    const char* begin;
    const char* end;
} sandbox3d_mcp_span;

typedef enum sandbox3d_mcp_field_kind
{
    MCP_STRING, MCP_NUMBER, MCP_BOOL, MCP_ID, MCP_OBJECT, MCP_METADATA, MCP_PROFILE_POINTS
} sandbox3d_mcp_field_kind;

typedef struct sandbox3d_mcp_field
{
    const char* name;
    sandbox3d_mcp_field_kind kind;
    sandbox3d_mcp_span value;
    struct sandbox3d_mcp_field* members;
    size_t member_count;
} sandbox3d_mcp_field;

static const char* sandbox3d_mcp_skip_space(const char* cursor)
{
    while (*cursor==' ' || *cursor=='\t' || *cursor=='\r' || *cursor=='\n') ++cursor;
    return cursor;
}

static bool sandbox3d_mcp_digit(char c) {return c>='0' && c<='9';}

static bool sandbox3d_mcp_read_number(const char** cursor)
{
    const char* p=*cursor;
    if (*p=='-') ++p;
    if (*p=='0') ++p;
    else
    {
        if (*p<'1' || *p>'9') return false;
        do {++p;} while (sandbox3d_mcp_digit(*p));
    }
    if (*p=='.')
    {
        ++p;
        if (!sandbox3d_mcp_digit(*p)) return false;
        do {++p;} while (sandbox3d_mcp_digit(*p));
    }
    if (*p=='e' || *p=='E')
    {
        ++p;
        if (*p=='+' || *p=='-') ++p;
        if (!sandbox3d_mcp_digit(*p)) return false;
        do {++p;} while (sandbox3d_mcp_digit(*p));
    }
    *cursor=p;
    return true;
}

/* The only semantic array currently admitted is a sequence of two-number
 * radial points. Use the normal JSON number grammar. Count first, allocate
 * exactly the measured live array on dispatch, then decode a second time. */
static bool sandbox3d_mcp_read_profile_points(const char** cursor,henka_vec2* points,
    size_t capacity,size_t* out_count)
{
    const char* p=sandbox3d_mcp_skip_space(*cursor);
    size_t count=0U;
    if (*p!='[') return false;
    p=sandbox3d_mcp_skip_space(p+1);
    if (*p==']') return false;
    for (;;)
    {
        if (*p!='[') return false;
        float v[2];
        p=sandbox3d_mcp_skip_space(p+1);
        for (size_t i=0U;i<2U;++i)
        {
            const char* begin=p;
            if (!sandbox3d_mcp_read_number(&p)) return false;
            errno=0;char* end=NULL;
            v[i]=strtof(begin,&end);
            if (end!=p || errno==ERANGE || !isfinite(v[i]) || (i==0U && v[i]<=0.0f)) return false;
            p=sandbox3d_mcp_skip_space(p);
            if (i==0U) {if (*p!=',') return false;p=sandbox3d_mcp_skip_space(p+1);}
        }
        if (*p!=']') return false;
        if (points)
        {
            if (count>=capacity) return false;
            points[count]=(henka_vec2){v[0],v[1]};
        }
        ++count;
        p=sandbox3d_mcp_skip_space(p+1);
        if (*p==']') {*cursor=p+1;if(out_count)*out_count=count;return count>=2U;}
        if (*p!=',') return false;
        p=sandbox3d_mcp_skip_space(p+1);
    }
}

/* Validate raw UTF-8 rather than allowing invalid bytes into a response ID. */
static bool sandbox3d_mcp_read_utf8(const char** cursor)
{
    const unsigned char* p=(const unsigned char*)*cursor;
    size_t length;
    unsigned int scalar;
    if (*p<0x80U) {*cursor+=1;return true;}
    if (*p>=0xc2U && *p<=0xdfU) {length=2U;scalar=*p&0x1fU;}
    else if (*p>=0xe0U && *p<=0xefU) {length=3U;scalar=*p&0x0fU;}
    else if (*p>=0xf0U && *p<=0xf4U) {length=4U;scalar=*p&0x07U;}
    else return false;
    for(size_t i=1U;i<length;++i)
    {
        if (p[i]<0x80U || p[i]>0xbfU) return false;
        scalar=(scalar<<6U)|(p[i]&0x3fU);
    }
    if ((length==3U && scalar<0x800U) || (length==4U && scalar<0x10000U) ||
        (scalar>=0xd800U && scalar<=0xdfffU) || scalar>0x10ffffU) return false;
    *cursor+=length;
    return true;
}

static int sandbox3d_mcp_hex(char c)
{
    if (c>='0' && c<='9') return c-'0';
    if (c>='a' && c<='f') return c-'a'+10;
    if (c>='A' && c<='F') return c-'A'+10;
    return -1;
}

static bool sandbox3d_mcp_read_hex4(const char** cursor,unsigned int* value)
{
    *value=0U;
    for(size_t i=0U;i<4U;++i)
    {
        const int d=sandbox3d_mcp_hex(**cursor);
        if (d<0) return false;
        *value=(*value<<4U)|(unsigned int)d;
        ++*cursor;
    }
    return true;
}

static bool sandbox3d_mcp_read_string(const char** cursor,bool allow_escapes)
{
    const char* p=*cursor;
    if (*p!='"') return false;
    ++p;
    while (*p!='"')
    {
        if ((unsigned char)*p<0x20U) return false;
        if (*p=='\\')
        {
            if (!allow_escapes) return false;
            ++p;
            if (*p=='u')
            {
                unsigned int scalar,low;
                ++p;
                if (!sandbox3d_mcp_read_hex4(&p,&scalar)) return false;
                if (scalar>=0xd800U && scalar<=0xdbffU)
                {
                    if (*p!='\\') return false;
                    ++p;
                    if (*p!='u') return false;
                    ++p;
                    if (!sandbox3d_mcp_read_hex4(&p,&low) || low<0xdc00U || low>0xdfffU) return false;
                }
                else if (scalar>=0xdc00U && scalar<=0xdfffU) return false;
            }
            else
            {
                if (!*p || !strchr("\"\\/bfnrt",*p)) return false;
                ++p;
            }
        }
        else if (!sandbox3d_mcp_read_utf8(&p)) return false;
    }
    *cursor=p+1;
    return true;
}

/* Protocol metadata is inert and may contain arbitrary JSON. Validate its
 * complete object/array grammar iteratively, then ignore it. Nesting storage
 * derives from the existing request byte limit, not a new depth ceiling. */
static bool sandbox3d_mcp_read_metadata(const char** cursor)
{
    enum { META_OBJECT_FIRST,META_OBJECT_KEY,META_OBJECT_COLON,META_OBJECT_NEXT,
           META_ARRAY_FIRST,META_ARRAY_VALUE,META_ARRAY_NEXT };
    unsigned char stack[SANDBOX3D_MCP_MAX_REQUEST_BYTES/2U+1U];
    size_t depth=1U;
    const char* p=*cursor;
    if (*p!='{') return false;
    stack[0]=META_OBJECT_FIRST;++p;
    while(depth)
    {
        p=sandbox3d_mcp_skip_space(p);
        unsigned char* state=&stack[depth-1U];
        switch(*state)
        {
            case META_OBJECT_FIRST:
                if (*p=='}') {++p;--depth;continue;}
                *state=META_OBJECT_KEY;
                /* fall through */
            case META_OBJECT_KEY:
                if (!sandbox3d_mcp_read_string(&p,true)) return false;
                *state=META_OBJECT_COLON;continue;
            case META_OBJECT_COLON:
                if (*p!=':') return false;
                ++p;*state=META_OBJECT_NEXT;break;
            case META_OBJECT_NEXT:
                if (*p=='}') {++p;--depth;continue;}
                if (*p!=',') return false;
                ++p;*state=META_OBJECT_KEY;continue;
            case META_ARRAY_FIRST:
                if (*p==']') {++p;--depth;continue;}
                /* fall through */
            case META_ARRAY_VALUE:
                *state=META_ARRAY_NEXT;break;
            case META_ARRAY_NEXT:
                if (*p==']') {++p;--depth;continue;}
                if (*p!=',') return false;
                ++p;*state=META_ARRAY_VALUE;continue;
            default: return false;
        }
        p=sandbox3d_mcp_skip_space(p);
        if (*p=='{' || *p=='[')
        {
            if (depth>=sizeof(stack)) return false;
            stack[depth++]=*p=='{'?META_OBJECT_FIRST:META_ARRAY_FIRST;
            ++p;
        }
        else if (*p=='"') {if (!sandbox3d_mcp_read_string(&p,true)) return false;}
        else if (strncmp(p,"true",4U)==0) p+=4;
        else if (strncmp(p,"false",5U)==0) p+=5;
        else if (strncmp(p,"null",4U)==0) p+=4;
        else if (!sandbox3d_mcp_read_number(&p)) return false;
    }
    *cursor=p;return true;
}

static bool sandbox3d_mcp_read_members(const char** cursor,sandbox3d_mcp_field* fields,size_t count)
{
    const char* p=sandbox3d_mcp_skip_space(*cursor);
    if (*p!='{') return false;
    p=sandbox3d_mcp_skip_space(p+1);
    if (*p=='}') {*cursor=p+1;return true;}
    for (;;)
    {
        const char* key=p;
        if (!sandbox3d_mcp_read_string(&p,false)) return false;
        const size_t key_length=(size_t)(p-key)-2U;
        sandbox3d_mcp_field* field=NULL;
        for(size_t i=0U;i<count;++i)
            if (strlen(fields[i].name)==key_length && memcmp(key+1,fields[i].name,key_length)==0)
            {field=&fields[i];break;}
        if (!field || field->value.begin) return false; /* unknown or duplicate */
        p=sandbox3d_mcp_skip_space(p);
        if (*p!=':') return false;
        p=sandbox3d_mcp_skip_space(p+1);
        field->value.begin=p;
        switch(field->kind)
        {
            case MCP_STRING: if (!sandbox3d_mcp_read_string(&p,false)) return false; break;
            case MCP_NUMBER: if (!sandbox3d_mcp_read_number(&p)) return false; break;
            case MCP_BOOL:
                if (strncmp(p,"true",4U)==0) p+=4U;
                else if (strncmp(p,"false",5U)==0) p+=5U;
                else return false;
                break;
            case MCP_ID:
                if (*p=='"') {if (!sandbox3d_mcp_read_string(&p,true)) return false;}
                else if (!sandbox3d_mcp_read_number(&p)) return false;
                break;
            case MCP_OBJECT:
                if (!sandbox3d_mcp_read_members(&p,field->members,field->member_count)) return false;
                break;
            case MCP_METADATA: if (!sandbox3d_mcp_read_metadata(&p)) return false; break;
            case MCP_PROFILE_POINTS: if (!sandbox3d_mcp_read_profile_points(&p,NULL,0U,NULL)) return false; break;
            default: return false;
        }
        field->value.end=p;
        p=sandbox3d_mcp_skip_space(p);
        if (*p=='}') {*cursor=p+1;return true;}
        if (*p!=',') return false;
        p=sandbox3d_mcp_skip_space(p+1);
    }
}

static bool sandbox3d_mcp_copy_span(sandbox3d_mcp_span value,char* out,size_t capacity,bool string_content)
{
    if (!value.begin || !value.end || !out || capacity==0U) return false;
    if (string_content) {++value.begin;--value.end;}
    const size_t length=(size_t)(value.end-value.begin);
    if (length>=capacity) return false;
    memcpy(out,value.begin,length);out[length]='\0';
    return true;
}

static bool sandbox3d_mcp_parse_uint64(sandbox3d_mcp_span span,uint64_t* out_value)
{
    if (!span.begin || span.begin==span.end) return false;
    uint64_t value=0U;
    for(const char* p=span.begin;p<span.end;++p)
    {
        if (!sandbox3d_mcp_digit(*p)) return false;
        const uint64_t digit=(uint64_t)(*p-'0');
        if (value>(UINT64_MAX-digit)/10U) return false;
        value=value*10U+digit;
    }
    *out_value=value;return true;
}

static bool sandbox3d_mcp_parse_float(sandbox3d_mcp_span span,float* out_value)
{
    if (!span.begin) return false;
    char* end=NULL;
    errno=0;
    const float value=strtof(span.begin,&end);
    if (end!=span.end || errno==ERANGE || !isfinite(value)) return false;
    *out_value=value;return true;
}

static void sandbox3d_mcp_write_error(
    const char* request_id, int code, const char* message,
    char* out_response, size_t out_response_capacity);

static void sandbox3d_mcp_format_semantic_result(
    sandbox3d_mcp_writer* writer,
    const sandbox3d_mcp_server* server,
    const char* request_id,
    bool is_error,
    const char* text,
    const char* state_json)
{
    sandbox3d_mcp_writer_literal(writer, "{\"jsonrpc\":\"2.0\",\"id\":");
    sandbox3d_mcp_writer_literal(writer, request_id);
    sandbox3d_mcp_writer_literal(writer, ",\"result\":{\"isError\":");
    sandbox3d_mcp_writer_literal(writer, is_error ? "true" : "false");
    sandbox3d_mcp_writer_literal(writer, ",\"content\":[{\"type\":\"text\",\"text\":");
    sandbox3d_mcp_writer_json_string(writer, text == NULL ? "" : text);
    sandbox3d_mcp_writer_literal(writer, "}],\"structuredContent\":{\"candidate_identity\":");
    if (server != NULL && server->candidate_identity[0] != '\0')
    {
        sandbox3d_mcp_writer_json_string(writer, server->candidate_identity);
    }
    else
    {
        sandbox3d_mcp_writer_literal(writer, "null");
    }
    sandbox3d_mcp_writer_literal(writer, ",\"state\":");
    sandbox3d_mcp_writer_literal(writer, state_json == NULL ? "null" : state_json);
    sandbox3d_mcp_writer_literal(writer, "}}}");
}

static void sandbox3d_mcp_write_semantic_result(
    const sandbox3d_mcp_server* server,
    const char* request_id,
    bool is_error,
    const char* text,
    const char* state_json,
    char* out_response,
    size_t out_response_capacity)
{
    sandbox3d_mcp_writer writer;
    sandbox3d_mcp_writer_init(&writer, out_response, out_response_capacity);
    sandbox3d_mcp_format_semantic_result(&writer, server, request_id, is_error, text, state_json);
    if (!writer.valid)
        sandbox3d_mcp_write_error(request_id, -32603, "Unable to serialize complete MCP response.",
            out_response, out_response_capacity);
}

static void sandbox3d_mcp_write_error(
    const char* request_id,
    int code,
    const char* message,
    char* out_response,
    size_t out_response_capacity)
{
    sandbox3d_mcp_writer writer;
    sandbox3d_mcp_writer_init(&writer, out_response, out_response_capacity);
    sandbox3d_mcp_writer_literal(&writer, "{\"jsonrpc\":\"2.0\",\"id\":");
    sandbox3d_mcp_writer_literal(&writer, request_id == NULL ? "null" : request_id);
    sandbox3d_mcp_writer_literal(&writer, ",\"error\":{\"code\":");
    {
        char number[32];
        (void)snprintf(number, sizeof(number), "%d", code);
        sandbox3d_mcp_writer_literal(&writer, number);
    }
    sandbox3d_mcp_writer_literal(&writer, ",\"message\":");
    sandbox3d_mcp_writer_json_string(&writer, message == NULL ? "MCP request rejected" : message);
    sandbox3d_mcp_writer_literal(&writer, "}}");
    if (!writer.valid && out_response != NULL && out_response_capacity > 0U)
    {
        out_response[0] = '\0';
    }
}

henka_result sandbox3d_mcp_server_create(
    const sandbox3d_mcp_host* host,
    const char* candidate_identity,
    sandbox3d_mcp_server** out_server)
{
    sandbox3d_mcp_server* server;
    int written;
    if (out_server == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *out_server = NULL;
    if (host == NULL || host->observe == NULL || host->select_object == NULL ||
        host->focus_camera == NULL ||
        host->set_authoring_selection_mode == NULL || host->select_face == NULL ||
        host->extrude_selected_faces == NULL || host->undo_authoring == NULL ||
        host->redo_authoring == NULL || host->capture_frame == NULL ||
        host->capture_status == NULL || host->save_scene == NULL ||
        host->reload_scene == NULL || host->request_exit == NULL || host->sculpt_dab == NULL || host->simplify == NULL || host->create_profile == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    server = (sandbox3d_mcp_server*)henka_calloc(1U, sizeof(*server));
    if (server == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    server->host = *host;
    if (candidate_identity != NULL && candidate_identity[0] != '\0')
    {
        written = snprintf(
            server->candidate_identity,
            sizeof(server->candidate_identity),
            "%s",
            candidate_identity);
        if (written < 0 || (size_t)written >= sizeof(server->candidate_identity))
        {
            henka_free(server);
            return HENKA_ERROR_LIMIT;
        }
    }
    *out_server = server;
    return HENKA_SUCCESS;
}

void sandbox3d_mcp_server_destroy(sandbox3d_mcp_server* server)
{
    henka_free(server);
}

static void sandbox3d_mcp_write_discovery(
    const sandbox3d_mcp_server* server,
    const char* request_id,
    char* out_response,
    size_t out_response_capacity)
{
    const char* state =
        "{\"protocol\":\"mcp\",\"spec_version\":\"2026-07-28\","
        "\"transport\":\"stdio\",\"stateless\":true,"
        "\"tools\":[\"henka.observe\",\"henka.select_object\","
        "\"henka.focus_camera\","
        "\"henka.authoring_set_selection_mode\",\"henka.authoring_select_face\","
        "\"henka.authoring_extrude_faces\",\"henka.authoring_sculpt_dab\",\"henka.authoring_simplify\",\"henka.authoring_create_profile\",\"henka.authoring_undo\","
        "\"henka.authoring_redo\",\"henka.capture_frame\",\"henka.capture_status\",\"henka.save_scene\",\"henka.reload_scene\",\"henka.exit\"]}";
    sandbox3d_mcp_write_semantic_result(
        server,
        request_id,
        false,
        "Henka MCP capability discovery",
        state,
        out_response,
        out_response_capacity);
}

static void sandbox3d_mcp_write_tools(
    const sandbox3d_mcp_server* server,
    const char* request_id,
    char* out_response,
    size_t out_response_capacity)
{
    static const char first[] =
        "{\"tools\":["
        "{\"name\":\"henka.observe\",\"description\":\"Read authoritative live scene, persistent identity, revision, viewport, and selection state.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false}},"
        "{\"name\":\"henka.select_object\",\"description\":\"Select one live editable scene object by persistent Scene Document ID through the canonical Action API.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"document_id\":{\"type\":\"integer\",\"minimum\":1}},\"required\":[\"document_id\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.focus_camera\",\"description\":\"Focus the existing editor camera on the currently selected persistent Scene Document object through the canonical editor action.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"document_id\":{\"type\":\"integer\",\"minimum\":1}},\"required\":[\"document_id\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.authoring_set_selection_mode\",\"description\":\"Set the canonical authoring component-selection mode for one selected editable object.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"document_id\":{\"type\":\"integer\",\"minimum\":1},\"mode\":{\"type\":\"string\",\"enum\":[\"vertex\",\"edge\",\"face\"]}},\"required\":[\"document_id\",\"mode\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.authoring_select_face\",\"description\":\"Select one real source-authoritative face by persistent object identity and face identity.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"document_id\":{\"type\":\"integer\",\"minimum\":1},\"face_id\":{\"type\":\"integer\",\"minimum\":1}},\"required\":[\"document_id\",\"face_id\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.authoring_extrude_faces\",\"description\":\"Extrude the currently selected real faces through the canonical transactional authoring operation.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"document_id\":{\"type\":\"integer\",\"minimum\":1},\"distance\":{\"type\":\"number\",\"minimum\":-1000000,\"maximum\":1000000}},\"required\":[\"document_id\",\"distance\"],\"additionalProperties\":false}},";
    static const char simplify_schema[] = "{\"name\":\"henka.authoring_simplify\",\"description\":\"Apply an explicit strict-budget triangle simplification to the selected editable object at the expected geometry revision. Explicit triangulation is optional; the normal history transaction rejects unreachable targets.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"document_id\":{\"type\":\"integer\",\"minimum\":1},\"geometry_revision\":{\"type\":\"integer\",\"minimum\":0},\"target_triangles\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":4294967295},\"max_position_displacement\":{\"type\":\"number\",\"minimum\":0},\"max_uv_displacement\":{\"type\":\"number\",\"minimum\":0},\"minimum_normal_dot\":{\"type\":\"number\",\"exclusiveMinimum\":0,\"maximum\":1},\"triangulate_first\":{\"type\":\"boolean\"}},\"required\":[\"document_id\",\"geometry_revision\",\"target_triangles\",\"max_position_displacement\",\"max_uv_displacement\",\"minimum_normal_dot\",\"triangulate_first\"],\"additionalProperties\":false}},";
    static const char profile_schema[] = "{\"name\":\"henka.authoring_create_profile\",\"description\":\"Create one editable revolved profile through the native asset/scene authority at an expected saved scene and render revision. Points are [positive radius, height] pairs in metres. Explicit pair budget; no path or save side effects.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"scene_token\":{\"type\":\"string\",\"minLength\":2,\"maxLength\":1022,\"pattern\":\"^[0-9a-f]+$\"},\"render_revision\":{\"type\":\"integer\",\"minimum\":0},\"asset_name\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":63},\"points\":{\"type\":\"array\",\"minItems\":2,\"items\":{\"type\":\"array\",\"minItems\":2,\"maxItems\":2,\"items\":{\"type\":\"number\"}}},\"segments\":{\"type\":\"integer\",\"minimum\":3},\"closed\":{\"type\":\"boolean\"},\"smooth_sides\":{\"type\":\"boolean\"},\"validation_pair_budget\":{\"type\":\"integer\",\"minimum\":1},\"working_byte_budget\":{\"type\":\"integer\",\"minimum\":1}},\"required\":[\"scene_token\",\"render_revision\",\"asset_name\",\"points\",\"segments\",\"closed\",\"smooth_sides\",\"validation_pair_budget\",\"working_byte_budget\"],\"additionalProperties\":false}},";
    static const char second[] =
        "{\"name\":\"henka.authoring_sculpt_dab\",\"description\":\"Apply one atomic native local-space sculpt dab to the selected editable object at the expected geometry revision. Symmetry bits 1=X, 2=Y, 4=Z; zero disables symmetry. Uses the normal committed authoring history.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"document_id\":{\"type\":\"integer\",\"minimum\":1},\"geometry_revision\":{\"type\":\"integer\",\"minimum\":0},\"mode\":{\"type\":\"string\",\"enum\":[\"inflate\",\"smooth\",\"flatten\",\"grab\",\"pinch\",\"spread\",\"twist\",\"trim\",\"relax\",\"polish\",\"crease\",\"ridge\"]},\"center_x\":{\"type\":\"number\"},\"center_y\":{\"type\":\"number\"},\"center_z\":{\"type\":\"number\"},\"radius\":{\"type\":\"number\",\"exclusiveMinimum\":0},\"strength\":{\"type\":\"number\"},\"direction_x\":{\"type\":\"number\"},\"direction_y\":{\"type\":\"number\"},\"direction_z\":{\"type\":\"number\"},\"symmetry_axes\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":7},\"preserve_features\":{\"type\":\"boolean\"}},\"required\":[\"document_id\",\"geometry_revision\",\"mode\",\"center_x\",\"center_y\",\"center_z\",\"radius\",\"strength\",\"direction_x\",\"direction_y\",\"direction_z\",\"symmetry_axes\",\"preserve_features\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.authoring_undo\",\"description\":\"Move the selected real editable object through its canonical authoring history undo path.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"document_id\":{\"type\":\"integer\",\"minimum\":1}},\"required\":[\"document_id\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.authoring_redo\",\"description\":\"Move the selected real editable object through its canonical authoring history redo path.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"document_id\":{\"type\":\"integer\",\"minimum\":1}},\"required\":[\"document_id\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.capture_frame\",\"description\":\"Queue a new-only application framebuffer capture in the launcher-configured output root; return a pending ticket, not a completed frame.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"label\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":48,\"pattern\":\"^[A-Za-z0-9_-]+$\"}},\"required\":[\"label\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.capture_status\",\"description\":\"Read the latest tracked framebuffer publication receipt by its ticket.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"ticket\":{\"type\":\"integer\",\"minimum\":1}},\"required\":[\"ticket\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.save_scene\",\"description\":\"Save the currently persisted scene through the canonical editor save authority, with an expected scene identity token from observation. Does not accept a destination or save-as path.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"scene_token\":{\"type\":\"string\",\"minLength\":2,\"maxLength\":1022,\"pattern\":\"^[0-9a-f]+$\"}},\"required\":[\"scene_token\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.reload_scene\",\"description\":\"Request reload of the expected current saved scene through its canonical editor transition; unsaved changes require the normal confirmation.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"scene_token\":{\"type\":\"string\",\"minLength\":2,\"maxLength\":1022,\"pattern\":\"^[0-9a-f]+$\"}},\"required\":[\"scene_token\"],\"additionalProperties\":false}},"
        "{\"name\":\"henka.exit\",\"description\":\"Request clean shutdown of this local validation candidate.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false}}"
        "]}";
    char state[sizeof(first)+sizeof(simplify_schema)+sizeof(profile_schema)+sizeof(second)-3U];
    memcpy(state,first,sizeof(first)-1U);
    memcpy(state+sizeof(first)-1U,simplify_schema,sizeof(simplify_schema)-1U);
    memcpy(state+sizeof(first)+sizeof(simplify_schema)-2U,profile_schema,sizeof(profile_schema)-1U);
    memcpy(state+sizeof(first)+sizeof(simplify_schema)+sizeof(profile_schema)-3U,second,sizeof(second));
    sandbox3d_mcp_write_semantic_result(
        server,
        request_id,
        false,
        "Henka MCP tools",
        state,
        out_response,
        out_response_capacity);
}

/* Serialize from actual state bytes, not an arbitrary object count. The
 * protocol output is allocated only when it exceeds the small fixed seam.
 * Fixed test callers get an explicit error; production sends the full frame. */
static henka_result sandbox3d_mcp_write_observation(
    sandbox3d_mcp_server* server, const char* request_id,
    char* out_response, size_t capacity, char** out_dynamic)
{
    char* state = NULL;
    henka_result result = server->host.observe(server->host.user_data, &state);
    sandbox3d_mcp_writer measured;
    if (result != HENKA_SUCCESS || state == NULL)
    {
        if (result == HENKA_SUCCESS) result = HENKA_ERROR_INVALID_STATE;
        henka_free(state);
        sandbox3d_mcp_write_semantic_result(server, request_id, true,
            henka_result_to_string(result), "null", out_response, capacity);
        return result;
    }
    sandbox3d_mcp_writer_init(&measured, NULL, SIZE_MAX);
    sandbox3d_mcp_format_semantic_result(&measured, server, request_id, false,
        "Henka observation", state);
    if (!measured.valid)
        result = HENKA_ERROR_LIMIT;
    else if (measured.length >= capacity)
    {
        if (out_dynamic == NULL)
            result = HENKA_ERROR_LIMIT;
        else
        {
            *out_dynamic = (char*)henka_malloc(measured.length + 1U);
            if (*out_dynamic == NULL) result = HENKA_ERROR_OUT_OF_MEMORY;
            else
            {
                out_response = *out_dynamic;
                capacity = measured.length + 1U;
            }
        }
    }
    if (result == HENKA_SUCCESS)
        sandbox3d_mcp_write_semantic_result(server, request_id, false, "Henka observation",
            state, out_response, capacity);
    else
        sandbox3d_mcp_write_error(request_id, -32603, henka_result_to_string(result),
            out_response, capacity);
    henka_free(state);
    return result;
}

static henka_result sandbox3d_mcp_server_process_line_internal(
    sandbox3d_mcp_server* server,
    const char* line,
    char* out_response,
    size_t out_response_capacity, char** out_dynamic)
{
    char request_id[96];
    char method[64];
    char tool_name[96];
    char mode[32];
    uint64_t document_id = 0U;
    uint64_t face_id = 0U;
    float distance = 0.0f;
    henka_result result;
    char state_json[SANDBOX3D_MCP_MAX_RESPONSE_BYTES];
    if (out_response == NULL || out_response_capacity == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    out_response[0] = '\0';
    if (server == NULL || line == NULL || strlen(line) > SANDBOX3D_MCP_MAX_REQUEST_BYTES)
    {
        sandbox3d_mcp_write_error("null", -32600, "Request is missing or exceeds the bounded MCP input size.", out_response, out_response_capacity);
        return HENKA_ERROR_LIMIT;
    }
    enum { ARG_DOCUMENT,ARG_FACE,ARG_MODE,ARG_DISTANCE,ARG_LABEL,ARG_TICKET,ARG_SCENE_TOKEN,
        ARG_GEOMETRY_REVISION,ARG_CENTER_X,ARG_CENTER_Y,ARG_CENTER_Z,ARG_RADIUS,ARG_STRENGTH,
        ARG_DIRECTION_X,ARG_DIRECTION_Y,ARG_DIRECTION_Z,ARG_SYMMETRY,ARG_PRESERVE_FEATURES,
        ARG_SIMPLIFY_TARGET,ARG_SIMPLIFY_POSITION,ARG_SIMPLIFY_UV,ARG_SIMPLIFY_NORMAL,ARG_SIMPLIFY_TRIANGULATE,ARG_RENDER_REVISION,ARG_ASSET_NAME,ARG_PROFILE_POINTS,
        ARG_PROFILE_SEGMENTS,ARG_PROFILE_CLOSED,ARG_PROFILE_SMOOTH,ARG_PROFILE_BUDGET,ARG_PROFILE_BYTES,ARG_COUNT };
    _Static_assert(ARG_COUNT<=sizeof(unsigned int)*CHAR_BIT,"MCP argument mask capacity");
    sandbox3d_mcp_field args[ARG_COUNT]={
        {"document_id",MCP_NUMBER,{0},NULL,0U},
        {"face_id",MCP_NUMBER,{0},NULL,0U},
        {"mode",MCP_STRING,{0},NULL,0U},
        {"distance",MCP_NUMBER,{0},NULL,0U},
        {"label",MCP_STRING,{0},NULL,0U},
        {"ticket",MCP_NUMBER,{0},NULL,0U},
        {"scene_token",MCP_STRING,{0},NULL,0U},
        {"geometry_revision",MCP_NUMBER,{0},NULL,0U},
        {"center_x",MCP_NUMBER,{0},NULL,0U},{"center_y",MCP_NUMBER,{0},NULL,0U},
        {"center_z",MCP_NUMBER,{0},NULL,0U},{"radius",MCP_NUMBER,{0},NULL,0U},
        {"strength",MCP_NUMBER,{0},NULL,0U},{"direction_x",MCP_NUMBER,{0},NULL,0U},
        {"direction_y",MCP_NUMBER,{0},NULL,0U},{"direction_z",MCP_NUMBER,{0},NULL,0U},
        {"symmetry_axes",MCP_NUMBER,{0},NULL,0U},{"preserve_features",MCP_BOOL,{0},NULL,0U},
        {"target_triangles",MCP_NUMBER,{0},NULL,0U},{"max_position_displacement",MCP_NUMBER,{0},NULL,0U},
        {"max_uv_displacement",MCP_NUMBER,{0},NULL,0U},{"minimum_normal_dot",MCP_NUMBER,{0},NULL,0U},
        {"triangulate_first",MCP_BOOL,{0},NULL,0U},
        {"render_revision",MCP_NUMBER,{0},NULL,0U},{"asset_name",MCP_STRING,{0},NULL,0U},
        {"points",MCP_PROFILE_POINTS,{0},NULL,0U},{"segments",MCP_NUMBER,{0},NULL,0U},
        {"closed",MCP_BOOL,{0},NULL,0U},{"smooth_sides",MCP_BOOL,{0},NULL,0U},
        {"validation_pair_budget",MCP_NUMBER,{0},NULL,0U},{"working_byte_budget",MCP_NUMBER,{0},NULL,0U}};
    sandbox3d_mcp_field params[]={
        {"name",MCP_STRING,{0},NULL,0U},
        {"arguments",MCP_OBJECT,{0},args,ARG_COUNT},
        {"_meta",MCP_METADATA,{0},NULL,0U}};
    sandbox3d_mcp_field root[]={
        {"jsonrpc",MCP_STRING,{0},NULL,0U},
        {"id",MCP_ID,{0},NULL,0U},
        {"method",MCP_STRING,{0},NULL,0U},
        {"params",MCP_OBJECT,{0},params,sizeof(params)/sizeof(params[0])}};
    const char* cursor=line;
    char version[8];
    if (!sandbox3d_mcp_read_members(&cursor,root,sizeof(root)/sizeof(root[0])) ||
        *sandbox3d_mcp_skip_space(cursor)!='\0' ||
        !sandbox3d_mcp_copy_span(root[0].value,version,sizeof(version),true) || strcmp(version,"2.0")!=0 ||
        !sandbox3d_mcp_copy_span(root[1].value,request_id,sizeof(request_id),false) ||
        !sandbox3d_mcp_copy_span(root[2].value,method,sizeof(method),true))
    {
        sandbox3d_mcp_write_error("null",-32600,"A canonical JSON-RPC 2.0 request with unique scoped fields and id is required.",out_response,out_response_capacity);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (request_id[0]!='"' && (strchr(request_id,'.') || strchr(request_id,'e') || strchr(request_id,'E')))
    {
        sandbox3d_mcp_write_error("null",-32600,"Numeric request ids must be integers.",out_response,out_response_capacity);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (strcmp(method,"server/discover")==0 || strcmp(method,"tools/list")==0)
    {
        if (params[0].value.begin || params[1].value.begin)
        {
            sandbox3d_mcp_write_error(request_id,-32602,"Discovery takes no tool arguments.",out_response,out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (strcmp(method,"server/discover")==0)
            sandbox3d_mcp_write_discovery(server,request_id,out_response,out_response_capacity);
        else sandbox3d_mcp_write_tools(server,request_id,out_response,out_response_capacity);
        return HENKA_SUCCESS;
    }
    if (strcmp(method,"tools/call")!=0)
    {
        sandbox3d_mcp_write_error(request_id,-32601,"MCP method is not supported.",out_response,out_response_capacity);
        return HENKA_ERROR_UNKNOWN;
    }
    if (!sandbox3d_mcp_copy_span(params[0].value,tool_name,sizeof(tool_name),true))
    {
        sandbox3d_mcp_write_error(request_id,-32602,"tools/call requires a bounded tool name.",out_response,out_response_capacity);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    unsigned int present=0U,expected=0U;
    for(size_t i=0U;i<ARG_COUNT;++i) if (args[i].value.begin) present|=1U<<(unsigned int)i;
    if (strcmp(tool_name,"henka.select_object")==0 || strcmp(tool_name,"henka.focus_camera")==0 ||
        strcmp(tool_name,"henka.authoring_undo")==0 ||
        strcmp(tool_name,"henka.authoring_redo")==0) expected=1U<<ARG_DOCUMENT;
    else if (strcmp(tool_name,"henka.authoring_set_selection_mode")==0) expected=(1U<<ARG_DOCUMENT)|(1U<<ARG_MODE);
    else if (strcmp(tool_name,"henka.authoring_select_face")==0) expected=(1U<<ARG_DOCUMENT)|(1U<<ARG_FACE);
    else if (strcmp(tool_name,"henka.authoring_extrude_faces")==0) expected=(1U<<ARG_DOCUMENT)|(1U<<ARG_DISTANCE);
    else if (strcmp(tool_name,"henka.authoring_sculpt_dab")==0)
        expected=(1U<<ARG_DOCUMENT)|(1U<<ARG_MODE)|(1U<<ARG_GEOMETRY_REVISION)|
            (1U<<ARG_CENTER_X)|(1U<<ARG_CENTER_Y)|(1U<<ARG_CENTER_Z)|(1U<<ARG_RADIUS)|
            (1U<<ARG_STRENGTH)|(1U<<ARG_DIRECTION_X)|(1U<<ARG_DIRECTION_Y)|(1U<<ARG_DIRECTION_Z)|
            (1U<<ARG_SYMMETRY)|(1U<<ARG_PRESERVE_FEATURES);
    else if (strcmp(tool_name,"henka.authoring_simplify")==0)
        expected=(1U<<ARG_DOCUMENT)|(1U<<ARG_GEOMETRY_REVISION)|(1U<<ARG_SIMPLIFY_TARGET)|
            (1U<<ARG_SIMPLIFY_POSITION)|(1U<<ARG_SIMPLIFY_UV)|(1U<<ARG_SIMPLIFY_NORMAL)|(1U<<ARG_SIMPLIFY_TRIANGULATE);
    else if (strcmp(tool_name,"henka.authoring_create_profile")==0)
        expected=(1U<<ARG_SCENE_TOKEN)|(1U<<ARG_RENDER_REVISION)|(1U<<ARG_ASSET_NAME)|(1U<<ARG_PROFILE_POINTS)|
            (1U<<ARG_PROFILE_SEGMENTS)|(1U<<ARG_PROFILE_CLOSED)|(1U<<ARG_PROFILE_SMOOTH)|(1U<<ARG_PROFILE_BUDGET)|(1U<<ARG_PROFILE_BYTES);
    else if (strcmp(tool_name,"henka.capture_frame")==0) expected=1U<<ARG_LABEL;
    else if (strcmp(tool_name,"henka.capture_status")==0) expected=1U<<ARG_TICKET;
    else if (strcmp(tool_name,"henka.save_scene")==0 || strcmp(tool_name,"henka.reload_scene")==0)
        expected=1U<<ARG_SCENE_TOKEN;
    else if (strcmp(tool_name,"henka.observe")!=0 && strcmp(tool_name,"henka.exit")!=0)
    {
        sandbox3d_mcp_write_error(request_id,-32601,"Henka MCP tool is not advertised by this candidate.",out_response,out_response_capacity);
        return HENKA_ERROR_UNKNOWN;
    }
    if (present!=expected)
    {
        sandbox3d_mcp_write_error(request_id,-32602,"Tool arguments do not match the advertised schema.",out_response,out_response_capacity);
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    state_json[0] = '\0';
    if (strcmp(tool_name, "henka.observe") == 0)
        return sandbox3d_mcp_write_observation(server, request_id, out_response,
            out_response_capacity, out_dynamic);
    if (strcmp(tool_name, "henka.select_object") == 0)
    {
        const sandbox3d_mcp_span document_field=args[ARG_DOCUMENT].value;
        if (!sandbox3d_mcp_parse_uint64(document_field, &document_id) || document_id == 0U)
        {
            sandbox3d_mcp_write_error(request_id, -32602, "henka.select_object requires a positive document_id.", out_response, out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result = server->host.select_object(
            server->host.user_data,
            document_id,
            state_json,
            sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(
            server,
            request_id,
            result != HENKA_SUCCESS,
            result == HENKA_SUCCESS ? "Henka selection" : henka_result_to_string(result),
            state_json[0] == '\0' || result == HENKA_ERROR_LIMIT || result == HENKA_ERROR_OUT_OF_MEMORY ? "null" : state_json,
            out_response,
            out_response_capacity);
        return result;
    }
    if (strcmp(tool_name, "henka.focus_camera") == 0)
    {
        const sandbox3d_mcp_span document_field=args[ARG_DOCUMENT].value;
        if (!sandbox3d_mcp_parse_uint64(document_field, &document_id) || document_id == 0U)
        {
            sandbox3d_mcp_write_error(request_id, -32602, "henka.focus_camera requires a positive document_id.", out_response, out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result = server->host.focus_camera(server->host.user_data, document_id,
            state_json, sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(server, request_id, result != HENKA_SUCCESS,
            result == HENKA_SUCCESS ? "Henka camera focus" : henka_result_to_string(result),
            state_json[0] == '\0' || result == HENKA_ERROR_LIMIT || result == HENKA_ERROR_OUT_OF_MEMORY ? "null" : state_json,
            out_response, out_response_capacity);
        return result;
    }
    if (strcmp(tool_name, "henka.capture_frame") == 0)
    {
        char label[SANDBOX3D_AUTOMATION_CAPTURE_LABEL_BYTES + 1U];
        if (!sandbox3d_mcp_copy_span(args[ARG_LABEL].value,label,sizeof(label),true) ||
            !sandbox3d_automation_frame_capture_label_is_valid(label))
        {
            sandbox3d_mcp_write_error(request_id,-32602,"henka.capture_frame requires a bounded label, not a path.",out_response,out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result=server->host.capture_frame(server->host.user_data,label,state_json,sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(server,request_id,result!=HENKA_SUCCESS,
            result==HENKA_SUCCESS?"Henka capture admitted":henka_result_to_string(result),
            result==HENKA_SUCCESS?state_json:"null",out_response,out_response_capacity);
        return result;
    }
    if (strcmp(tool_name, "henka.capture_status") == 0)
    {
        uint64_t ticket=0U;
        if (!sandbox3d_mcp_parse_uint64(args[ARG_TICKET].value,&ticket) || !ticket)
        {
            sandbox3d_mcp_write_error(request_id,-32602,"henka.capture_status requires a positive ticket.",out_response,out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result=server->host.capture_status(server->host.user_data,ticket,state_json,sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(server,request_id,result!=HENKA_SUCCESS,
            result==HENKA_SUCCESS?"Henka capture receipt":henka_result_to_string(result),
            result==HENKA_SUCCESS?state_json:"null",out_response,out_response_capacity);
        return result;
    }
    if (strcmp(tool_name,"henka.save_scene")==0 || strcmp(tool_name,"henka.reload_scene")==0)
    {
        char token[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES*2U+1U];
        bool valid=sandbox3d_mcp_copy_span(args[ARG_SCENE_TOKEN].value,token,sizeof(token),true);
        if (valid)
        {
            size_t length=strlen(token);
            valid=length>0U && length%2U==0U && length<HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES*2U;
            for (size_t j=0U;valid&&j<length;++j)
                valid=(token[j]>='0'&&token[j]<='9')||(token[j]>='a'&&token[j]<='f');
        }
        if (!valid)
        {
            sandbox3d_mcp_write_error(request_id,-32602,"Scene persistence requires the exact observed scene identity token, not a path.",out_response,out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        const bool save=strcmp(tool_name,"henka.save_scene")==0;
        result=save?server->host.save_scene(server->host.user_data,token,state_json,sizeof(state_json)):
            server->host.reload_scene(server->host.user_data,token,state_json,sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(server,request_id,result!=HENKA_SUCCESS,
            result==HENKA_SUCCESS?"Henka current scene persistence":henka_result_to_string(result),
            state_json[0]=='\0'||result==HENKA_ERROR_LIMIT||result==HENKA_ERROR_OUT_OF_MEMORY?"null":state_json,
            out_response,out_response_capacity);
        return result;
    }
    if (strcmp(tool_name, "henka.authoring_set_selection_mode") == 0)
    {
        const sandbox3d_mcp_span document_field=args[ARG_DOCUMENT].value;
        if (!sandbox3d_mcp_parse_uint64(document_field, &document_id) || document_id == 0U ||
            !sandbox3d_mcp_copy_span(args[ARG_MODE].value,mode,sizeof(mode),true) ||
            (strcmp(mode,"vertex")!=0 && strcmp(mode,"edge")!=0 && strcmp(mode,"face")!=0))
        {
            sandbox3d_mcp_write_error(request_id, -32602, "henka.authoring_set_selection_mode requires document_id and mode.", out_response, out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result = server->host.set_authoring_selection_mode(
            server->host.user_data,
            document_id,
            mode,
            state_json,
            sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(
            server,
            request_id,
            result != HENKA_SUCCESS,
            result == HENKA_SUCCESS ? "Henka authoring selection mode" : henka_result_to_string(result),
            state_json[0] == '\0' || result == HENKA_ERROR_LIMIT || result == HENKA_ERROR_OUT_OF_MEMORY ? "null" : state_json,
            out_response,
            out_response_capacity);
        return result;
    }
    if (strcmp(tool_name, "henka.authoring_select_face") == 0)
    {
        const sandbox3d_mcp_span document_field=args[ARG_DOCUMENT].value;
        const sandbox3d_mcp_span face_field=args[ARG_FACE].value;
        if (!sandbox3d_mcp_parse_uint64(document_field, &document_id) || document_id == 0U ||
            !sandbox3d_mcp_parse_uint64(face_field, &face_id) || face_id == 0U ||
            face_id > UINT32_MAX)
        {
            sandbox3d_mcp_write_error(request_id, -32602, "henka.authoring_select_face requires positive bounded document_id and face_id.", out_response, out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result = server->host.select_face(
            server->host.user_data,
            document_id,
            face_id,
            state_json,
            sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(
            server,
            request_id,
            result != HENKA_SUCCESS,
            result == HENKA_SUCCESS ? "Henka authoring face selection" : henka_result_to_string(result),
            state_json[0] == '\0' || result == HENKA_ERROR_LIMIT || result == HENKA_ERROR_OUT_OF_MEMORY ? "null" : state_json,
            out_response,
            out_response_capacity);
        return result;
    }
    if (strcmp(tool_name, "henka.authoring_extrude_faces") == 0)
    {
        const sandbox3d_mcp_span document_field=args[ARG_DOCUMENT].value;
        if (!sandbox3d_mcp_parse_uint64(document_field, &document_id) || document_id == 0U ||
            !sandbox3d_mcp_parse_float(args[ARG_DISTANCE].value,&distance) ||
            distance < -1000000.0f || distance > 1000000.0f)
        {
            sandbox3d_mcp_write_error(request_id, -32602, "henka.authoring_extrude_faces requires document_id and finite distance.", out_response, out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result = server->host.extrude_selected_faces(
            server->host.user_data,
            document_id,
            distance,
            state_json,
            sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(
            server,
            request_id,
            result != HENKA_SUCCESS,
            result == HENKA_SUCCESS ? "Henka authoring face extrusion" : henka_result_to_string(result),
            state_json[0] == '\0' || result == HENKA_ERROR_LIMIT || result == HENKA_ERROR_OUT_OF_MEMORY ? "null" : state_json,
            out_response,
            out_response_capacity);
        return result;
    }
    if (strcmp(tool_name,"henka.authoring_create_profile")==0)
    {
        char token[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES*2U+1U],asset_name[64];
        uint64_t revision,segments,budget,bytes;
        size_t count=0U;
        const sandbox3d_mcp_span points_span=args[ARG_PROFILE_POINTS].value;
        const char* p=points_span.begin;
        const bool closed=args[ARG_PROFILE_CLOSED].value.end-args[ARG_PROFILE_CLOSED].value.begin==4;
        const bool smooth=args[ARG_PROFILE_SMOOTH].value.end-args[ARG_PROFILE_SMOOTH].value.begin==4;
        if(!sandbox3d_mcp_copy_span(args[ARG_SCENE_TOKEN].value,token,sizeof(token),true)||
            !sandbox3d_mcp_copy_span(args[ARG_ASSET_NAME].value,asset_name,sizeof(asset_name),true)||
            !sandbox3d_mcp_parse_uint64(args[ARG_RENDER_REVISION].value,&revision)||
            !sandbox3d_mcp_parse_uint64(args[ARG_PROFILE_SEGMENTS].value,&segments)||segments<3U||(uint64_t)(size_t)segments!=segments||
            !sandbox3d_mcp_parse_uint64(args[ARG_PROFILE_BUDGET].value,&budget)||!budget||(uint64_t)(size_t)budget!=budget||
            !sandbox3d_mcp_parse_uint64(args[ARG_PROFILE_BYTES].value,&bytes)||!bytes||
            !sandbox3d_mcp_read_profile_points(&p,NULL,0U,&count)||p!=points_span.end||
            (closed&&count<3U)||count>SIZE_MAX/sizeof(henka_vec2))
        {
            sandbox3d_mcp_write_error(request_id,-32602,"Profile requires exact scene, asset, revision, positive radial points and explicit budget.",out_response,out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        henka_vec2* points=henka_malloc(count*sizeof(*points));
        if (!points)
        {
            sandbox3d_mcp_write_error(request_id,-32603,"Cannot allocate profile points.",out_response,out_response_capacity);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        p=points_span.begin;size_t decoded=0;
        if(!sandbox3d_mcp_read_profile_points(&p,points,count,&decoded)||decoded!=count||p!=points_span.end)
        {
            henka_free(points);
            sandbox3d_mcp_write_error(request_id,-32602,"Invalid profile points.",out_response,out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result=server->host.create_profile(server->host.user_data,token,revision,asset_name,
            points,count,(size_t)segments,closed,smooth,(size_t)budget,bytes,state_json,sizeof(state_json));
        henka_free(points);
        sandbox3d_mcp_write_semantic_result(server,request_id,result!=HENKA_SUCCESS,
            result==HENKA_SUCCESS?"Native authored profile created.":henka_result_to_string(result),
            state_json[0]=='\0'?"{}":state_json,out_response,out_response_capacity);
        return result;
    }
    if (strcmp(tool_name,"henka.authoring_simplify")==0)
    {
        uint64_t revision,target;
        float position,uv,normal;
        if (!sandbox3d_mcp_parse_uint64(args[ARG_DOCUMENT].value,&document_id)||document_id==0U||
            !sandbox3d_mcp_parse_uint64(args[ARG_GEOMETRY_REVISION].value,&revision)||
            !sandbox3d_mcp_parse_uint64(args[ARG_SIMPLIFY_TARGET].value,&target)||target==0U||target>UINT32_MAX||
            !sandbox3d_mcp_parse_float(args[ARG_SIMPLIFY_POSITION].value,&position)||position<0||
            !sandbox3d_mcp_parse_float(args[ARG_SIMPLIFY_UV].value,&uv)||uv<0||
            !sandbox3d_mcp_parse_float(args[ARG_SIMPLIFY_NORMAL].value,&normal)||normal<=0||normal>1)
        {
            sandbox3d_mcp_write_error(request_id,-32602,"Simplify requires a selected document, revision, positive bounded target and explicit finite error budgets.",out_response,out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        const henka_authoring_simplify_options options={(size_t)target,position,uv,normal};
        const bool triangulate=args[ARG_SIMPLIFY_TRIANGULATE].value.end-args[ARG_SIMPLIFY_TRIANGULATE].value.begin==4;
        result=server->host.simplify(server->host.user_data,document_id,revision,&options,triangulate,state_json,sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(server,request_id,result!=HENKA_SUCCESS,
            result==HENKA_SUCCESS?"Native strict simplification evaluated.":henka_result_to_string(result),
            state_json[0]=='\0'?"{}":state_json,out_response,out_response_capacity);
        return result;
    }
    if (strcmp(tool_name,"henka.authoring_sculpt_dab")==0)
    {
        static const char* const names[]={"inflate","smooth","flatten","grab","pinch","spread",
            "twist","trim","relax","polish","crease","ridge"};
        _Static_assert(sizeof(names)/sizeof(names[0])==HENKA_AUTHORING_SCULPT_RIDGE+1U,
            "Sculpt mode schema must track the native brush enum");
        char sculpt_mode[16];
        uint64_t revision,axes;
        henka_authoring_sculpt_dab dab={0};
        if (!sandbox3d_mcp_parse_uint64(args[ARG_DOCUMENT].value,&document_id) || document_id==0U ||
            !sandbox3d_mcp_parse_uint64(args[ARG_GEOMETRY_REVISION].value,&revision) ||
            !sandbox3d_mcp_parse_uint64(args[ARG_SYMMETRY].value,&axes) || axes>7U ||
            !sandbox3d_mcp_copy_span(args[ARG_MODE].value,sculpt_mode,sizeof(sculpt_mode),true) ||
            !sandbox3d_mcp_parse_float(args[ARG_CENTER_X].value,&dab.center.x) ||
            !sandbox3d_mcp_parse_float(args[ARG_CENTER_Y].value,&dab.center.y) ||
            !sandbox3d_mcp_parse_float(args[ARG_CENTER_Z].value,&dab.center.z) ||
            !sandbox3d_mcp_parse_float(args[ARG_RADIUS].value,&dab.radius) || dab.radius<=0.0f ||
            !sandbox3d_mcp_parse_float(args[ARG_STRENGTH].value,&dab.strength) ||
            !sandbox3d_mcp_parse_float(args[ARG_DIRECTION_X].value,&dab.direction.x) ||
            !sandbox3d_mcp_parse_float(args[ARG_DIRECTION_Y].value,&dab.direction.y) ||
            !sandbox3d_mcp_parse_float(args[ARG_DIRECTION_Z].value,&dab.direction.z))
        {
            sandbox3d_mcp_write_error(request_id,-32602,"Sculpt dab requires a valid document, revision, symmetry mask and finite brush fields.",out_response,out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        size_t mode_index=0U;
        while (mode_index<sizeof(names)/sizeof(names[0]) && strcmp(sculpt_mode,names[mode_index])!=0)
            ++mode_index;
        if (mode_index==sizeof(names)/sizeof(names[0]))
        {
            sandbox3d_mcp_write_error(request_id,-32602,"Unknown sculpt brush mode.",out_response,out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        dab.mode=(henka_authoring_sculpt_mode)mode_index;
        dab.preserve_features=args[ARG_PRESERVE_FEATURES].value.end-args[ARG_PRESERVE_FEATURES].value.begin==4;
        result=server->host.sculpt_dab(server->host.user_data,document_id,revision,&dab,(uint32_t)axes,
            state_json,sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(server,request_id,result!=HENKA_SUCCESS,
            result==HENKA_SUCCESS?"Native sculpt dab evaluated.":henka_result_to_string(result),
            state_json[0]=='\0' || result==HENKA_ERROR_LIMIT || result==HENKA_ERROR_OUT_OF_MEMORY ? "{}" : state_json,
            out_response,out_response_capacity);
        return result;
    }
    if (strcmp(tool_name, "henka.authoring_undo") == 0 ||
        strcmp(tool_name, "henka.authoring_redo") == 0)
    {
        const sandbox3d_mcp_span document_field=args[ARG_DOCUMENT].value;
        if (!sandbox3d_mcp_parse_uint64(document_field, &document_id) || document_id == 0U)
        {
            sandbox3d_mcp_write_error(
                request_id,
                -32602,
                strcmp(tool_name, "henka.authoring_undo") == 0
                    ? "henka.authoring_undo requires a positive document_id."
                    : "henka.authoring_redo requires a positive document_id.",
                out_response,
                out_response_capacity);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        result = strcmp(tool_name, "henka.authoring_undo") == 0
            ? server->host.undo_authoring(
                server->host.user_data,
                document_id,
                state_json,
                sizeof(state_json))
            : server->host.redo_authoring(
                server->host.user_data,
                document_id,
                state_json,
                sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(
            server,
            request_id,
            result != HENKA_SUCCESS,
            result == HENKA_SUCCESS
                ? (strcmp(tool_name, "henka.authoring_undo") == 0
                    ? "Henka authoring undo"
                    : "Henka authoring redo")
                : henka_result_to_string(result),
            state_json[0] == '\0' || result == HENKA_ERROR_LIMIT || result == HENKA_ERROR_OUT_OF_MEMORY ? "null" : state_json,
            out_response,
            out_response_capacity);
        return result;
    }
    if (strcmp(tool_name, "henka.exit") == 0)
    {
        result = server->host.request_exit(
            server->host.user_data,
            state_json,
            sizeof(state_json));
        sandbox3d_mcp_write_semantic_result(
            server,
            request_id,
            result != HENKA_SUCCESS,
            result == HENKA_SUCCESS ? "Henka candidate shutdown requested" : henka_result_to_string(result),
            state_json[0] == '\0' || result == HENKA_ERROR_LIMIT || result == HENKA_ERROR_OUT_OF_MEMORY ? "null" : state_json,
            out_response,
            out_response_capacity);
        return result;
    }
    sandbox3d_mcp_write_error(request_id, -32601, "Henka MCP tool is not advertised by this candidate.", out_response, out_response_capacity);
    return HENKA_ERROR_UNKNOWN;
}

henka_result sandbox3d_mcp_server_process_line(
    sandbox3d_mcp_server* server, const char* line,
    char* out_response, size_t out_response_capacity)
{
    henka_result result = sandbox3d_mcp_server_process_line_internal(server,
        line, out_response, out_response_capacity, NULL);
    if (out_response != NULL && out_response_capacity > 0U && out_response[0] == '\0')
        return HENKA_ERROR_LIMIT;
    return result;
}

static bool sandbox3d_mcp_server_consume_bytes_internal(
    sandbox3d_mcp_server* server,const unsigned char* bytes,size_t byte_count,
    size_t* out_consumed,char* out_response,size_t out_response_capacity, char** out_dynamic)
{
    if (out_consumed) *out_consumed=0U;
    if (out_response && out_response_capacity) out_response[0]='\0';
    if (!server || (!bytes && byte_count) || !out_consumed || !out_response || !out_response_capacity)
        return false;
    for(size_t i=0U;i<byte_count;++i)
    {
        const unsigned char c=bytes[i];
        *out_consumed=i+1U;
        if (c=='\n')
        {
            if (server->frame_rejected)
                sandbox3d_mcp_write_error("null",-32600,"MCP frame exceeds the input limit or contains a NUL byte.",out_response,out_response_capacity);
            else
            {
                server->frame[server->frame_length]='\0';
                (void)sandbox3d_mcp_server_process_line_internal(server,server->frame,out_response,out_response_capacity,out_dynamic);
            }
            server->frame_length=0U;server->frame_rejected=false;
            return true;
        }
        if (server->frame_rejected) continue;
        if (!c || server->frame_length>=SANDBOX3D_MCP_MAX_REQUEST_BYTES)
        {
            server->frame_rejected=true;
            continue;
        }
        server->frame[server->frame_length++]=(char)c;
    }
    return false;
}

bool sandbox3d_mcp_server_consume_bytes(
    sandbox3d_mcp_server* server,const unsigned char* bytes,size_t byte_count,
    size_t* out_consumed,char* out_response,size_t out_response_capacity)
{
    return sandbox3d_mcp_server_consume_bytes_internal(server,bytes,byte_count,
        out_consumed,out_response,out_response_capacity,NULL);
}

/* Do not use fgets after select/PeekNamedPipe: a partial line can block the
 * render thread, and libc can buffer later requests invisible to the OS
 * readiness check. Read only available pipe bytes into owned pending storage. */
static size_t sandbox3d_mcp_read_available(sandbox3d_mcp_server* server)
{
#if defined(_WIN32)
    HANDLE input=GetStdHandle(STD_INPUT_HANDLE);
    DWORD available=0U,received=0U;
    if (input==NULL || input==INVALID_HANDLE_VALUE || GetFileType(input)!=FILE_TYPE_PIPE)
    {server->stdin_closed=true;return 0U;}
    if (!PeekNamedPipe(input,NULL,0U,NULL,&available,NULL))
    {server->stdin_closed=true;return 0U;}
    if (!available) return 0U;
    const DWORD capacity=(DWORD)sizeof(server->pending);
    if (!ReadFile(input,server->pending,available<capacity?available:capacity,&received,NULL))
    {server->stdin_closed=true;return 0U;}
    if (!received) server->stdin_closed=true;
    return (size_t)received;
#else
    fd_set read_set;
    struct timeval timeout={0,0};
    FD_ZERO(&read_set);FD_SET(STDIN_FILENO,&read_set);
    const int ready=select(STDIN_FILENO+1,&read_set,NULL,NULL,&timeout);
    if (ready<0 && errno!=EINTR) server->stdin_closed=true;
    if (ready<=0) return 0U;
    const ssize_t received=read(STDIN_FILENO,server->pending,sizeof(server->pending));
    if (received<0)
    {
        if (errno!=EINTR && errno!=EAGAIN && errno!=EWOULDBLOCK) server->stdin_closed=true;
        return 0U;
    }
    if (!received) server->stdin_closed=true;
    return (size_t)received;
#endif
}

henka_result sandbox3d_mcp_stdio_isolate(FILE** out_protocol)
{
    if (!out_protocol || *out_protocol) return HENKA_ERROR_INVALID_ARGUMENT;
    /* No runtime code may still have buffered protocol bytes here. */
    if (fflush(stdout) != 0 || fflush(stderr) != 0) return HENKA_ERROR_PLATFORM;
#if defined(_WIN32)
    const int output=_fileno(stdout), diagnostics=_fileno(stderr);
    if (output < 0 || diagnostics < 0 || output == diagnostics)
        return HENKA_ERROR_PLATFORM;
    const int protocol_fd=_dup(output);
    if (protocol_fd < 0) return HENKA_ERROR_PLATFORM;
    const intptr_t protocol_handle=_get_osfhandle(protocol_fd);
    if (protocol_handle == -1 ||
        !SetHandleInformation((HANDLE)protocol_handle,HANDLE_FLAG_INHERIT,0U) ||
        _setmode(protocol_fd,_O_BINARY) == -1)
    {
        (void)_close(protocol_fd);
        return HENKA_ERROR_PLATFORM;
    }
    FILE* protocol=_fdopen(protocol_fd,"wb");
    if (!protocol) { (void)_close(protocol_fd); return HENKA_ERROR_PLATFORM; }
    if (_dup2(diagnostics,output) != 0)
    {
        (void)fclose(protocol);
        return HENKA_ERROR_PLATFORM;
    }
    /* SDL and Win32 code may bypass the CRT. Never leave the process's
     * Win32 stdout pointing at the protocol pipe or a closed handle. */
    const intptr_t redirected_handle=_get_osfhandle(output);
    if (redirected_handle == -1 ||
        !SetStdHandle(STD_OUTPUT_HANDLE,(HANDLE)redirected_handle))
    {
        (void)fclose(protocol);
        return HENKA_ERROR_PLATFORM;
    }
#else
    const int output=fileno(stdout), diagnostics=fileno(stderr);
    if (output < 0 || diagnostics < 0 || output == diagnostics)
        return HENKA_ERROR_PLATFORM;
    const int protocol_fd=dup(output);
    if (protocol_fd < 0) return HENKA_ERROR_PLATFORM;
    if (fcntl(protocol_fd,F_SETFD,FD_CLOEXEC) == -1)
    {
        (void)close(protocol_fd);
        return HENKA_ERROR_PLATFORM;
    }
    FILE* protocol=fdopen(protocol_fd,"wb");
    if (!protocol) { (void)close(protocol_fd); return HENKA_ERROR_PLATFORM; }
    if (dup2(diagnostics,output) == -1)
    {
        (void)fclose(protocol);
        return HENKA_ERROR_PLATFORM;
    }
    /* Broken client pipes must become checked output errors, not skip the
     * engine and scene shutdown by delivering a fatal process signal. */
    if (signal(SIGPIPE,SIG_IGN) == SIG_ERR)
    {
        (void)fclose(protocol);
        return HENKA_ERROR_PLATFORM;
    }
#endif
    *out_protocol=protocol;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_mcp_server_poll(
    sandbox3d_mcp_server* server, FILE* protocol_output)
{
    if (!server || !protocol_output) return HENKA_ERROR_INVALID_ARGUMENT;
    if (server->pending_offset==server->pending_length)
    {
        if (server->stdin_closed) return HENKA_SUCCESS;
        server->pending_offset=0U;
        server->pending_length=sandbox3d_mcp_read_available(server);
        if (!server->pending_length) return HENKA_SUCCESS;
    }
    char response[SANDBOX3D_MCP_MAX_RESPONSE_BYTES];
    size_t consumed=0U;
    char* dynamic_response = NULL;
    const bool completed=sandbox3d_mcp_server_consume_bytes_internal(server,
        server->pending+server->pending_offset,server->pending_length-server->pending_offset,
        &consumed,response,sizeof(response),&dynamic_response);
    server->pending_offset+=consumed;
    henka_result result = HENKA_SUCCESS;
    if (completed)
    {
        const char* message = dynamic_response != NULL ? dynamic_response : response;
        if (message[0] == '\0')
            result = HENKA_ERROR_LIMIT; /* must not silently drop a completed frame */
        else if (fputs(message,protocol_output) == EOF ||
            fputc('\n',protocol_output) == EOF || fflush(protocol_output) != 0)
            result = HENKA_ERROR_PLATFORM;
    }
    henka_free(dynamic_response);
    return result;
}
