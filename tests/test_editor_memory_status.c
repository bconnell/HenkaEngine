#include "editor_memory_status.h"
#include <stdio.h>
#include <string.h>
#define CHECK(c) do { if(!(c)) { fprintf(stderr,"memory display failed at %d: %s\n",__LINE__,#c); return 1; } } while(0)
int main(void)
{
    sandbox3d_editor_memory_status status={0};
    sandbox3d_editor_memory_text rows={0};
    sandbox3d_editor_scene_view_header_layout header={0};
    henka_ui_rect r={0};char text[64];
    sandbox3d_editor_memory_status_text(&status,&rows);
    CHECK(strcmp(rows.resident,"Unavailable")==0&&strcmp(rows.tracked_allocations,"Unavailable")==0);
    CHECK(sandbox3d_editor_memory_status_format(text,sizeof(text),"RAM ",true,false,32U*1024U*1024U)&&strcmp(text,"RAM 32 MiB")==0);
    CHECK(sandbox3d_editor_memory_status_format(text,sizeof(text),"RAM ",true,true,32U*1024U*1024U)&&strcmp(text,"RAM ~32 MiB")==0);
    CHECK(sandbox3d_editor_memory_status_format(text,sizeof(text),"",false,false,0)&&strcmp(text,"Unavailable")==0);
    CHECK(sandbox3d_editor_memory_status_format(text,sizeof(text),"",true,false,0)&&strcmp(text,"0 MiB")==0);
    CHECK(!sandbox3d_editor_memory_status_format(text,2,"RAM ",true,false,0));
    sandbox3d_editor_memory_status_refresh(&status,0U);CHECK(status.sampled&&status.sampled_at_ns==0U);
    sandbox3d_editor_memory_status_refresh(&status,999999999U);CHECK(status.sampled_at_ns==0U);
    sandbox3d_editor_memory_status_refresh(&status,1000000000U);CHECK(status.sampled_at_ns==1000000000U);
    sandbox3d_editor_memory_status_refresh(&status,12U);CHECK(status.sampled_at_ns==12U);
    header.compact=true;header.height=68;header.shading_button_count=4;
    for(size_t i=0;i<4U;++i)header.shading_buttons[i]=(henka_ui_rect){18.0f+73.0f*(float)i,52.0f,70.0f,22.0f};
    CHECK(sandbox3d_editor_memory_status_rect((henka_ui_rect){10,10,612,620},&header,110,&r));
    CHECK(r.x>=header.shading_buttons[3].x+header.shading_buttons[3].width&&r.x+r.width<=614&&r.y==52&&r.height==22);
    CHECK(!sandbox3d_editor_memory_status_rect((henka_ui_rect){10,10,612,620},&header,400,&r));
    header.compact=false;header.narrow=true;CHECK(!sandbox3d_editor_memory_status_rect((henka_ui_rect){10,10,300,620},&header,110,&r));
    header.narrow=false;header.height=30;header.focus_button=(henka_ui_rect){406,14,82,22};header.shading_buttons[0]=(henka_ui_rect){702,14,80,22};
    CHECK(sandbox3d_editor_memory_status_rect((henka_ui_rect){10,10,1050,620},&header,110,&r));CHECK(r.x>=496&&r.x+r.width<=694);
    puts("bounded memory status presentation passed");
    return 0;
}
