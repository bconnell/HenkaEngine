#ifndef SANDBOX3D_EDITOR_MEMORY_STATUS_H
#define SANDBOX3D_EDITOR_MEMORY_STATUS_H
#include <henka/resources.h>
#include "editor_layout.h"

typedef struct sandbox3d_editor_memory_status
{
    uint64_t sampled_at_ns;
    bool sampled;
    bool details_open;
    henka_process_memory process;
    henka_system_resources system;
    size_t tracked_allocations;
} sandbox3d_editor_memory_status;

typedef struct sandbox3d_editor_memory_text
{
    char resident[64];
    char peak[64];
    char private_commit[64];
    char host_available[64];
    char tracked_allocations[32];
} sandbox3d_editor_memory_text;

void sandbox3d_editor_memory_status_text(const sandbox3d_editor_memory_status* status,sandbox3d_editor_memory_text* out);

/* One sample per second, or immediately on initial observation/clock reset. */
void sandbox3d_editor_memory_status_refresh(sandbox3d_editor_memory_status* status,uint64_t now_ns);
/* Fit into an existing header gap; never resize the scene viewport. */
bool sandbox3d_editor_memory_status_rect(henka_ui_rect frame,const sandbox3d_editor_scene_view_header_layout* header,float width,henka_ui_rect* out);
/* The output uses MiB and distinguishes unavailable/estimated from measured. */
bool sandbox3d_editor_memory_status_format(char* buffer,size_t capacity,const char* prefix,bool known,bool estimated,uint64_t bytes);
#endif
