#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <henka/dialogue.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"

static const henka_dialogue_choice entry_choices[] = {{71U,"Ask",20U},{42U,"Leave",0U}};
static const henka_dialogue_choice answer_choices[] = {{93U,"Again",10U},{16U,"Close",0U}};
static const henka_dialogue_node nodes[] = {
    {20U,"Guide","Information",answer_choices,2U},
    {10U,"","Choose",entry_choices,2U}};
static const henka_dialogue_graph graph = {5U,10U,nodes,2U};

static void expect_invalid(henka_dialogue_graph invalid)
{
    const size_t before=henka_memory_get_allocation_count();
    henka_dialogue* instance=NULL;
    assert(henka_dialogue_create(&invalid,&instance)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(!instance && henka_memory_get_allocation_count()==before);
}

static void test_graph_validation(void)
{
    henka_dialogue_graph invalid=graph;
    henka_dialogue_node altered[2];
    henka_dialogue_choice choices[2];
    memcpy(altered,nodes,sizeof(altered));
    memcpy(choices,entry_choices,sizeof(choices));
    invalid.id=0U;expect_invalid(invalid);
    invalid=graph;invalid.entry_node=99U;expect_invalid(invalid);
    invalid=graph;invalid.nodes=NULL;expect_invalid(invalid);
    invalid=graph;invalid.node_count=0U;expect_invalid(invalid);
    henka_dialogue* oversized=NULL;
    invalid=graph;invalid.node_count=SIZE_MAX;
    assert(henka_dialogue_create(&invalid,&oversized)==HENKA_ERROR_LIMIT && !oversized);

    invalid=graph;invalid.nodes=altered;
    altered[1].id=20U;expect_invalid(invalid);
    altered[1]=nodes[1];altered[1].text="";expect_invalid(invalid);
    altered[1]=nodes[1];altered[1].text="\xc0\xaf";expect_invalid(invalid);
    altered[1]=nodes[1];altered[1].speaker=NULL;expect_invalid(invalid);
    altered[1]=nodes[1];altered[1].choice_count=0U;expect_invalid(invalid);
    altered[1]=nodes[1];altered[1].choice_count=SIZE_MAX;
    assert(henka_dialogue_create(&invalid,&oversized)==HENKA_ERROR_LIMIT && !oversized);

    altered[1]=nodes[1];altered[1].choices=choices;
    choices[0].id=0U;expect_invalid(invalid);
    choices[0]=entry_choices[0];choices[0].id=93U;expect_invalid(invalid);
    choices[0]=entry_choices[0];choices[0].label="";expect_invalid(invalid);
    choices[0]=entry_choices[0];choices[0].target_node=100U;expect_invalid(invalid);
    choices[0]=entry_choices[0];choices[0].target_node=0U;expect_invalid(invalid);
    /* All nodes reachable, but answer has no escape to a terminal. */
    choices[0]=entry_choices[0];choices[1]=entry_choices[1];
    const henka_dialogue_choice trapped[]={{94U,"Trapped",20U}};
    altered[0].choices=trapped;altered[0].choice_count=1U;expect_invalid(invalid);
}

static void test_lifecycle(void)
{
    const size_t before=henka_memory_get_allocation_count();
    henka_dialogue* instance=NULL;
    henka_dialogue_view view;
    henka_dialogue_event event;
    assert(henka_dialogue_create(&graph,&instance)==HENKA_SUCCESS);
    henka_dialogue* const original=instance;
    const size_t live_allocations=henka_memory_get_allocation_count();
    assert(henka_dialogue_create(&graph,&instance)==HENKA_ERROR_INVALID_ARGUMENT && instance==original);
    assert(henka_memory_get_allocation_count()==live_allocations);
    assert(henka_dialogue_get_view(instance,&view)==HENKA_SUCCESS && view.state==HENKA_DIALOGUE_IDLE && !view.node && view.revision==0U);
    assert(henka_dialogue_choose(instance,0U,71U,&event)==HENKA_ERROR_INVALID_STATE && event.kind==HENKA_DIALOGUE_EVENT_NONE);
    assert(henka_dialogue_start(instance,NULL)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_dialogue_get_view(instance,&view)==HENKA_SUCCESS && view.state==HENKA_DIALOGUE_IDLE);
    assert(henka_dialogue_start(instance,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_STARTED && event.graph_id==5U && event.to_node==10U && event.revision==1U);
    assert(henka_dialogue_get_view(instance,&view)==HENKA_SUCCESS && view.node->id==10U && strcmp(view.node->text,"Choose")==0 && view.node->choices[0].id==71U && view.node->choices[1].id==42U);
    assert(henka_dialogue_start(instance,&event)==HENKA_ERROR_INVALID_STATE && event.kind==HENKA_DIALOGUE_EVENT_NONE);
    assert(henka_dialogue_choose(instance,view.revision,71U,NULL)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_dialogue_cancel(instance,view.revision,NULL)==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_dialogue_choose(instance,view.revision,16U,&event)==HENKA_ERROR_INVALID_ARGUMENT && event.kind==HENKA_DIALOGUE_EVENT_NONE);
    assert(henka_dialogue_get_view(instance,&view)==HENKA_SUCCESS && view.revision==1U && view.node->id==10U);
    henka_memory_test_fail_after(0U);
    assert(henka_dialogue_choose(instance,1U,71U,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_CHOICE && event.from_node==10U && event.choice_id==71U && event.to_node==20U && event.revision==2U);
    assert(henka_dialogue_choose(instance,1U,93U,&event)==HENKA_ERROR_INVALID_STATE && event.kind==HENKA_DIALOGUE_EVENT_NONE);
    assert(henka_dialogue_get_view(instance,&view)==HENKA_SUCCESS && view.node->id==20U && strcmp(view.node->speaker,"Guide")==0);
    assert(henka_dialogue_choose(instance,2U,93U,&event)==HENKA_SUCCESS && event.to_node==10U && event.revision==3U);
    assert(henka_dialogue_choose(instance,1U,71U,&event)==HENKA_ERROR_INVALID_STATE);
    assert(henka_dialogue_cancel(instance,2U,&event)==HENKA_ERROR_INVALID_STATE);
    assert(henka_dialogue_cancel(instance,3U,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_CANCELLED && event.from_node==10U && event.choice_id==0U && event.to_node==0U && event.revision==4U);
    assert(henka_dialogue_get_view(instance,&view)==HENKA_SUCCESS && view.state==HENKA_DIALOGUE_CANCELLED && !view.node);
    assert(henka_dialogue_cancel(instance,4U,&event)==HENKA_ERROR_INVALID_STATE);
    assert(henka_dialogue_start(instance,&event)==HENKA_SUCCESS && event.revision==5U);
    assert(henka_dialogue_choose(instance,3U,42U,&event)==HENKA_ERROR_INVALID_STATE);
    assert(henka_dialogue_choose(instance,5U,42U,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_ENDED && event.from_node==10U && event.choice_id==42U && event.to_node==0U && event.revision==6U);
    assert(henka_dialogue_get_view(instance,&view)==HENKA_SUCCESS && view.state==HENKA_DIALOGUE_ENDED && !view.node);
    assert(henka_dialogue_start(instance,&event)==HENKA_SUCCESS && event.revision==7U);
    henka_memory_test_disable_failures();
    henka_dialogue_destroy(instance);
    assert(henka_memory_get_allocation_count()==before);
}

static void test_ownership_and_allocation_failures(void)
{
    const size_t before=henka_memory_get_allocation_count();
    char speaker[]="Guide";
    char line[]="Dialogue \xe2\x98\x83";
    char label[]="Close";
    henka_dialogue_choice choice={1U,label,0U};
    henka_dialogue_node node={8U,speaker,line,&choice,1U};
    henka_dialogue_graph source={9U,8U,&node,1U};
    henka_dialogue* instance=NULL;
    assert(henka_dialogue_create(&source,&instance)==HENKA_SUCCESS);
    speaker[0]='X';line[0]='X';label[0]='X';choice.id=99U;node.id=100U;
    henka_dialogue_event event;
    henka_dialogue_view view;
    assert(henka_dialogue_start(instance,&event)==HENKA_SUCCESS && event.to_node==8U);
    assert(henka_dialogue_get_view(instance,&view)==HENKA_SUCCESS &&
        strcmp(view.node->speaker,"Guide")==0 && strcmp(view.node->text,"Dialogue \xe2\x98\x83")==0 &&
        strcmp(view.node->choices[0].label,"Close")==0 && view.node->choices[0].id==1U);
    henka_dialogue_destroy(instance);
    assert(henka_memory_get_allocation_count()==before);
    bool succeeded=false;
    for(size_t i=0U;i<100U;++i)
    {
        instance=NULL;
        henka_memory_test_fail_after(i);
        const henka_result result=henka_dialogue_create(&graph,&instance);
        henka_memory_test_disable_failures();
        if (result==HENKA_SUCCESS) {assert(instance);henka_dialogue_destroy(instance);succeeded=true;break;}
        assert(result==HENKA_ERROR_OUT_OF_MEMORY && !instance);
        assert(henka_memory_get_allocation_count()==before);
    }
    assert(succeeded && henka_memory_get_allocation_count()==before);
    henka_dialogue_destroy(NULL);
}

static void test_large_graph(void)
{
    /* Reverse ordered IDs and a long connected chain exercise indexed
     * graph validation without a fixed node/choice ceiling. */
    const size_t count=4096U,before=henka_memory_get_allocation_count();
    henka_dialogue_node* node=calloc(count,sizeof(*node));
    henka_dialogue_choice* choice=calloc(count,sizeof(*choice));
    assert(node && choice);
    for (size_t i=0U;i<count;++i)
    {
        const uint64_t id=(uint64_t)(count-i);
        choice[i]=(henka_dialogue_choice){id,"Continue",id-1U};
        node[i]=(henka_dialogue_node){id,"","Text",&choice[i],1U};
    }
    const henka_dialogue_graph large={22U,(uint64_t)count,node,count};
    henka_dialogue* instance=NULL;
    assert(henka_dialogue_create(&large,&instance)==HENKA_SUCCESS);
    free(choice);free(node);
    henka_dialogue_event event;
    assert(henka_dialogue_start(instance,&event)==HENKA_SUCCESS);
    for (size_t remaining=count;remaining>0U;--remaining)
        assert(henka_dialogue_choose(instance,event.revision,(uint64_t)remaining,&event)==HENKA_SUCCESS &&
            event.from_node==(uint64_t)remaining && event.to_node==(uint64_t)(remaining-1U));
    assert(event.kind==HENKA_DIALOGUE_EVENT_ENDED && event.revision==(uint64_t)count+1U);
    henka_dialogue_destroy(instance);
    assert(henka_memory_get_allocation_count()==before);
}

typedef struct gate_fixture { bool allow,error;unsigned calls;henka_dialogue* owner; } gate_fixture;
static henka_result test_gate(void* context,henka_dialogue_id graph_id,henka_dialogue_id node,
    henka_dialogue_id choice,bool* available)
{
    gate_fixture* f=context;
    assert(graph_id==5U && node==10U && choice==71U);
    ++f->calls;
    henka_dialogue_event event;
    assert(henka_dialogue_cancel(f->owner,1U,&event)==HENKA_ERROR_INVALID_STATE);
    *available=f->allow;
    return f->error?HENKA_ERROR_INVALID_STATE:HENKA_SUCCESS;
}
static void test_authoritative_choice_gate(void)
{
    henka_dialogue* dialogue=NULL;
    assert(henka_dialogue_create(&graph,&dialogue)==HENKA_SUCCESS);
    gate_fixture fixture={false,false,0U,dialogue};
    assert(henka_dialogue_set_choice_gate(dialogue,test_gate,&fixture)==HENKA_SUCCESS);
    assert(henka_dialogue_has_choice_gate(dialogue));
    assert(henka_dialogue_set_choice_gate(dialogue,test_gate,&fixture)!=HENKA_SUCCESS);
    henka_dialogue_event event;henka_dialogue_view view;
    assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
    bool available=true;
    assert(henka_dialogue_choice_available_at(dialogue,1U,0U,&available)==HENKA_SUCCESS && !available);
    assert(henka_dialogue_choose(dialogue,1U,71U,&event)==HENKA_ERROR_INVALID_STATE && event.kind==HENKA_DIALOGUE_EVENT_NONE);
    fixture.allow=true;
    assert(henka_dialogue_choice_available_at(dialogue,1U,0U,&available)==HENKA_SUCCESS && available);
    fixture.allow=false; /* formerly visible, now denied by direct Choose */
    assert(henka_dialogue_choose(dialogue,1U,71U,&event)==HENKA_ERROR_INVALID_STATE && event.kind==HENKA_DIALOGUE_EVENT_NONE);
    fixture.error=true;fixture.allow=true;
    assert(henka_dialogue_choose(dialogue,1U,71U,&event)==HENKA_ERROR_INVALID_STATE && event.kind==HENKA_DIALOGUE_EVENT_NONE);
    assert(henka_dialogue_get_view(dialogue,&view)==HENKA_SUCCESS && view.revision==1U && view.node->id==10U);
    assert(fixture.calls==5U);
    fixture.error=false;
    henka_memory_test_fail_after(0U);
    assert(henka_dialogue_choose(dialogue,1U,71U,&event)==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_CHOICE && event.revision==2U);
    assert(henka_dialogue_cancel(dialogue,2U,&event)==HENKA_SUCCESS);
    henka_memory_test_disable_failures();
    henka_dialogue_destroy(dialogue);
}

int main(void)
{
    test_lifecycle();
    test_authoritative_choice_gate();
    test_graph_validation();
    test_ownership_and_allocation_failures();
    test_large_graph();
    puts("Dialogue validation, lifecycle, stale reentry, ownership and fault injection PASS");
    return 0;
}
