#include "graph_history.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
static int test_rule_edits(void)
{
    henka_sprite2d_frame frames[]={{1,2},{2,3},{4,1}};
    henka_animation2d_state_def defs[]={{4,frames,2,HENKA_SPRITE2D_ONCE},{9,frames+2,1,HENKA_SPRITE2D_LOOP}};
    henka_animation2d_graph input={defs,2,NULL,0};
    graph_draft d={0},saved;
    CHECK(graph_draft_import(&input,4,&d));
    CHECK(graph_draft_duplicate(&d,0,4));
    const henka_animation2d_transition first={4,9,0,1,2,7,false};
    const henka_animation2d_transition second={4,10,0,1,2,7,true};
    for (size_t i=0U;i<10000U;++i)
    {
        CHECK(graph_draft_insert_rule(&d,0,first,4));
        CHECK(graph_draft_insert_rule(&d,i%2U,second,4));
        CHECK(d.rule_count==2U && graph_draft_valid(&d,4));
        CHECK(d.rules[i%2U].to_id==10U);
        CHECK(graph_draft_move_rule(&d,i%2U,1U-i%2U,4));
        CHECK(d.rules[1U-i%2U].to_id==10U);
        CHECK(graph_draft_replace_rule(&d,0,second,4));
        CHECK(d.rules[0].require_finished && d.rules[0].to_id==10U);
        CHECK(graph_draft_erase_rule(&d,0,4) && graph_draft_erase_rule(&d,0,4));
        CHECK(d.rule_count==0U && d.count==3U && d.states[0].clip.count==2U);
    }
    for (size_t i=0U;i<GRAPH_DRAFT_MAX_RULES;++i)
    {
        henka_animation2d_transition r=first;
        r.minimum_ticks=i;
        CHECK(graph_draft_insert_rule(&d,i,r,4));
    }
    CHECK(graph_draft_move_rule(&d,0,GRAPH_DRAFT_MAX_RULES-1U,4));
    CHECK(d.rules[GRAPH_DRAFT_MAX_RULES-1U].minimum_ticks==0U && d.rules[0].minimum_ticks==1U);
    CHECK(graph_draft_move_rule(&d,GRAPH_DRAFT_MAX_RULES-1U,0,4));
    for (size_t i=0U;i<GRAPH_DRAFT_MAX_RULES;++i) CHECK(d.rules[i].minimum_ticks==i);
    memcpy(&saved,&d,sizeof(d));
    CHECK(!graph_draft_insert_rule(&d,0,first,4));
    CHECK(!graph_draft_erase_rule(&d,GRAPH_DRAFT_MAX_RULES,4));
    CHECK(!graph_draft_move_rule(&d,0,GRAPH_DRAFT_MAX_RULES,4));
    henka_animation2d_transition invalid=first;
    invalid.to_id=99;
    CHECK(!graph_draft_replace_rule(&d,0,invalid,4));
    invalid=first; invalid.to_id=invalid.from_id;
    CHECK(!graph_draft_replace_rule(&d,0,invalid,4));
    invalid=first; invalid.forbidden_flags=invalid.required_flags;
    CHECK(!graph_draft_replace_rule(&d,0,invalid,4));
    invalid=second; invalid.from_id=9;
    CHECK(!graph_draft_replace_rule(&d,0,invalid,4));
    CHECK(!memcmp(&d,&saved,sizeof(d)));
    CHECK(graph_draft_replace_rule(&d,GRAPH_DRAFT_MAX_RULES-1U,second,4));
    CHECK(d.rules[GRAPH_DRAFT_MAX_RULES-1U].to_id==10U && graph_draft_valid(&d,4));
    CHECK(!graph_draft_remove(&d,2,4));
    CHECK(graph_draft_erase_rule(&d,GRAPH_DRAFT_MAX_RULES-1U,4));
    CHECK(graph_draft_remove(&d,2,4));
    return 0;
}
static graph_history history_fixture;
static int test_history(void)
{
    henka_sprite2d_frame frames[]={{1,2},{2,3}};
    henka_animation2d_state_def defs[]={{4,frames,1,HENKA_SPRITE2D_ONCE},{9,frames+1,1,HENKA_SPRITE2D_LOOP}};
    henka_animation2d_transition rule={4,9,0,1,2,7,false};
    const henka_animation2d_graph input={defs,2,&rule,1};
    graph_history_entry current={0};
    CHECK(graph_draft_import(&input,4,&current.draft));
    graph_history* h=&history_fixture;
    for (uint64_t cycle=0U;cycle<10000U;++cycle)
    {
        h->undo.start=h->undo.count=h->redo.start=h->redo.count=0U;
        const uint64_t base=cycle*32U;
        CHECK(!graph_history_move(h,false,&current));
        for (uint64_t i=0U;i<12U;++i)
        {
            current.draft.rules[0].minimum_ticks=base+i;
            current.tick=i;
            graph_history_record(h,&current);
        }
        CHECK(h->undo.count==GRAPH_HISTORY_DEPTH && h->redo.count==0U);
        current.draft.rules[0].minimum_ticks=base+12U;
        current.tick=12U;
        for (uint64_t i=12U;i>4U;--i)
        {
            const graph_history_entry* e=graph_history_peek(&h->undo);
            CHECK(e && e->draft.rules[0].minimum_ticks==base+i-1U && e->tick==i-1U);
            CHECK(graph_history_move(h,false,&current));
            current=*e;
        }
        CHECK(!graph_history_move(h,false,&current));
        for (uint64_t i=4U;i<12U;++i)
        {
            const graph_history_entry* e=graph_history_peek(&h->redo);
            CHECK(e && e->draft.rules[0].minimum_ticks==base+i+1U && e->tick==i+1U);
            CHECK(graph_history_move(h,true,&current));
            current=*e;
        }
        CHECK(!graph_history_move(h,true,&current));
        const graph_history_entry* e=graph_history_peek(&h->undo);
        CHECK(e && graph_history_move(h,false,&current));
        current=*e;
        graph_history_record(h,&current);
        CHECK(h->redo.count==0U && h->undo.count==GRAPH_HISTORY_DEPTH);
    }
    return 0;
}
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
    CHECK(test_rule_edits()==0);
    CHECK(test_history()==0);
    puts("graph draft: 10000 state cycles and 10000 transition cycles; 10000 history cycles; order, replacement, capacity and rollback passed");
    return 0;
}
