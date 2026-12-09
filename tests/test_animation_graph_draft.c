#include "graph_draft.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(void)
{
    henka_sprite2d_frame frames[]={{1,2},{2,3},{4,1}};
    henka_animation2d_state_def defs[]={{4,frames,2,HENKA_SPRITE2D_ONCE},{9,frames+2,1,HENKA_SPRITE2D_LOOP}};
    henka_animation2d_transition rule={4,9,UINT64_MAX,1,2,INT32_MIN,true};
    henka_animation2d_graph input={defs,2,&rule,1},view;
    henka_animation2d_state_def view_defs[GRAPH_DRAFT_MAX_STATES];
    graph_draft d={0},saved;
    CHECK(graph_draft_import(&input,4,&d));
    CHECK(graph_draft_valid(&d,4) && d.count==2 && d.rule_count==1);
    graph_draft_view(&d,view_defs,&view);
    CHECK(view.states[0].frames==d.states[0].clip.frames && view.transitions[0].priority==INT32_MIN);
    memcpy(&saved,&d,sizeof(d));
    CHECK(!graph_draft_remove(&d,0,4) && !graph_draft_remove(&d,1,4) && !memcmp(&saved,&d,sizeof(d)));
    frames[2].region_id=5;
    CHECK(!graph_draft_import(&input,4,&d) && !memcmp(&saved,&d,sizeof(d)));
    frames[2].region_id=4; rule.forbidden_flags=1;
    CHECK(!graph_draft_import(&input,4,&d) && !memcmp(&saved,&d,sizeof(d)));
    rule.forbidden_flags=2; defs[0].playback=HENKA_SPRITE2D_LOOP;
    CHECK(!graph_draft_import(&input,4,&d) && !memcmp(&saved,&d,sizeof(d)));
    defs[0].playback=HENKA_SPRITE2D_ONCE;
    for (unsigned int i=0;i<10000U;++i)
    {
        CHECK(graph_draft_duplicate(&d,i%2U,4));
        CHECK(d.states[2].id==10 && graph_draft_valid(&d,4));
        CHECK(graph_draft_remove(&d,2,4));
        CHECK(d.count==2 && d.rule_count==1 && d.states[0].id==4 && d.states[1].id==9);
    }
    while (d.count<GRAPH_DRAFT_MAX_STATES) CHECK(graph_draft_duplicate(&d,0,4));
    CHECK(!graph_draft_duplicate(&d,0,4));
    d.states[d.count-1U].id=UINT64_MAX;
    CHECK(graph_draft_remove(&d,d.count-2U,4));
    CHECK(!graph_draft_duplicate(&d,0,4));
    CHECK(graph_draft_valid(&d,4));
    puts("graph draft: 10000 duplicate/remove cycles; import, rule preservation, invalid and capacity checks passed");
    return 0;
}
