#include "editor_memory_status.h"
#include <henka/memory.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>

#define SANDBOX3D_MEMORY_SAMPLE_INTERVAL_NS UINT64_C(1000000000)

void sandbox3d_editor_memory_status_refresh(sandbox3d_editor_memory_status* status,uint64_t now_ns)
{
    if (!status) return;
    if (status->sampled && now_ns >= status->sampled_at_ns &&
        now_ns-status->sampled_at_ns < SANDBOX3D_MEMORY_SAMPLE_INTERVAL_NS) return;
    status->process=(henka_process_memory){0};
    status->system=(henka_system_resources){0};
    (void)henka_process_memory_query(&status->process);
    (void)henka_system_resources_query(&status->system);
    status->tracked_allocations=henka_memory_get_allocation_count();
    status->sampled_at_ns=now_ns;
    status->sampled=true;
}

bool sandbox3d_editor_memory_status_rect(henka_ui_rect frame,const sandbox3d_editor_scene_view_header_layout* header,float width,henka_ui_rect* out)
{
    if (!out || !header || header->narrow || header->shading_button_count!=4U ||
        !isfinite(frame.x)||!isfinite(frame.y)||!isfinite(frame.width)||!isfinite(frame.height)||
        !isfinite(width)||width<=0.0f||!isfinite(header->height)||header->height<=0.0f) return false;
    const henka_ui_rect first=header->shading_buttons[0];
    const henka_ui_rect last=header->shading_buttons[3];
    const float left=header->compact?last.x+last.width+8.0f:header->focus_button.x+header->focus_button.width+8.0f;
    const float right=header->compact?frame.x+frame.width-8.0f:first.x-8.0f;
    if (!isfinite(left)||!isfinite(right)||!isfinite(first.y)||!isfinite(first.height)||
        left<frame.x||right>frame.x+frame.width||right-left<width||first.height<=0.0f||
        first.y<frame.y||first.y+first.height>frame.y+header->height||first.y+first.height>frame.y+frame.height) return false;
    *out=(henka_ui_rect){right-width,first.y,width,first.height};
    return true;
}

bool sandbox3d_editor_memory_status_format(char* buffer,size_t capacity,const char* prefix,bool known,bool estimated,uint64_t bytes)
{
    if (!buffer || !capacity || !prefix) return false;
    int written=known?snprintf(buffer,capacity,"%s%s%" PRIu64 " MiB",prefix,estimated?"~":"",bytes/UINT64_C(1048576)):
        snprintf(buffer,capacity,"%sUnavailable",prefix);
    if (written<0||(size_t)written>=capacity){buffer[0]='\0';return false;}
    return true;
}

void sandbox3d_editor_memory_status_text(const sandbox3d_editor_memory_status* status,sandbox3d_editor_memory_text* out)
{
    if (!status||!out) return;
    const uint32_t fields=status->process.known_fields;
    const bool estimated=(fields&HENKA_PROCESS_RESIDENT_ESTIMATED)!=0U;
    (void)sandbox3d_editor_memory_status_format(out->resident,sizeof(out->resident),"",(fields&HENKA_PROCESS_RESIDENT)!=0U,estimated,status->process.resident_bytes);
    (void)sandbox3d_editor_memory_status_format(out->peak,sizeof(out->peak),"",(fields&HENKA_PROCESS_PEAK_RESIDENT)!=0U,estimated,status->process.peak_resident_bytes);
    (void)sandbox3d_editor_memory_status_format(out->private_commit,sizeof(out->private_commit),"",(fields&HENKA_PROCESS_PRIVATE_COMMIT)!=0U,false,status->process.private_commit_bytes);
    (void)sandbox3d_editor_memory_status_format(out->host_available,sizeof(out->host_available),"",(status->system.known_fields&HENKA_RESOURCE_PHYSICAL_AVAILABLE)!=0U,false,status->system.physical_available_bytes);
    if(status->sampled) (void)snprintf(out->tracked_allocations,sizeof(out->tracked_allocations),"%zu",status->tracked_allocations);
    else (void)snprintf(out->tracked_allocations,sizeof(out->tracked_allocations),"Unavailable");
}
