#include <henka/dialogue.h>
#include <henka/memory.h>

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

struct henka_dialogue
{
    henka_dialogue_id graph_id;
    henka_dialogue_node* nodes;
    size_t node_count;
    size_t entry;
    size_t current;
    henka_dialogue_state state;
    uint64_t revision;
    henka_dialogue_event latest_event;
    henka_dialogue_choice_gate choice_gate;
    void* choice_context;
    bool evaluating_gate;
};

typedef struct henka_dialogue_reverse_edge
{
    size_t source;
    size_t next;
} henka_dialogue_reverse_edge;

/* Validate Unicode scalar sequences before snapshotting bytes. Layout and
 * localization remain the UI/asset user's responsibility. */
bool henka_dialogue_text_is_valid(const char* text, bool allow_empty)
{
    if (!text || (!allow_empty && !*text)) return false;
    const unsigned char* p=(const unsigned char*)text;
    while (*p)
    {
        unsigned char lead=*p++;
        if (lead<0x80U)
        {
            if (lead<0x20U && lead!='\n' && lead!='\r' && lead!='\t') return false;
            if (lead==0x7fU) return false;
            continue;
        }
        size_t count;
        unsigned char min=0x80U,max=0xbfU;
        if (lead>=0xc2U && lead<=0xdfU) count=1U;
        else if (lead>=0xe0U && lead<=0xefU)
        {
            count=2U;
            if (lead==0xe0U) min=0xa0U;
            if (lead==0xedU) max=0x9fU;
        }
        else if (lead>=0xf0U && lead<=0xf4U)
        {
            count=3U;
            if (lead==0xf0U) min=0x90U;
            if (lead==0xf4U) max=0x8fU;
        }
        else return false;
        if (*p<min || *p>max) return false;
        ++p;
        for (size_t i=1U;i<count;++i)
        {
            if (*p<0x80U || *p>0xbfU) return false;
            ++p;
        }
    }
    return true;
}

static char* henka_dialogue_copy_text(const char* text)
{
    const size_t length=strlen(text);
    if (length==SIZE_MAX) return NULL;
    char* result=henka_malloc(length+1U);
    if (result) memcpy(result,text,length+1U);
    return result;
}

static int henka_dialogue_compare_ids(const void* left,const void* right)
{
    const henka_dialogue_id a=*(const henka_dialogue_id*)left;
    const henka_dialogue_id b=*(const henka_dialogue_id*)right;
    return (a>b)-(a<b);
}

static int henka_dialogue_compare_nodes(const void* left,const void* right)
{
    const henka_dialogue_node* a=left;
    const henka_dialogue_node* b=right;
    return (a->id>b->id)-(a->id<b->id);
}

static size_t henka_dialogue_find_node(const henka_dialogue* dialogue,henka_dialogue_id id)
{
    size_t low=0U,high=dialogue->node_count;
    while (low<high)
    {
        const size_t middle=low+(high-low)/2U;
        const henka_dialogue_id found=dialogue->nodes[middle].id;
        if (found==id) return middle;
        if (found<id) low=middle+1U;
        else high=middle;
    }
    return SIZE_MAX;
}

void henka_dialogue_destroy(henka_dialogue* dialogue)
{
    if (!dialogue) return;
    if (dialogue->nodes)
    {
        for (size_t i=0U;i<dialogue->node_count;++i)
        {
            const henka_dialogue_node* node=&dialogue->nodes[i];
            if (node->choices)
            {
                for (size_t c=0U;c<node->choice_count;++c)
                    henka_free((void*)node->choices[c].label);
                henka_free((void*)node->choices);
            }
            henka_free((void*)node->speaker);
            henka_free((void*)node->text);
        }
        henka_free(dialogue->nodes);
    }
    henka_free(dialogue);
}

/* Independent graph coverage: forward reachability and reverse reachability
 * from every terminal edge. Sorting and binary index lookup avoid quadratic
 * scans over large authored graphs. Scratch is released on every exit. */
static henka_result henka_dialogue_validate_graph(henka_dialogue* dialogue,size_t choice_count)
{
    const size_t n=dialogue->node_count;
    if (n>SIZE_MAX/sizeof(size_t) ||
        choice_count>SIZE_MAX/sizeof(henka_dialogue_reverse_edge) ||
        choice_count>SIZE_MAX/sizeof(henka_dialogue_id))
        return HENKA_ERROR_LIMIT;
    size_t* heads=henka_malloc(n*sizeof(*heads));
    size_t* queue=henka_malloc(n*sizeof(*queue));
    bool* seen=henka_calloc(n,sizeof(*seen));
    henka_dialogue_reverse_edge* edges=henka_malloc(choice_count*sizeof(*edges));
    henka_dialogue_id* ids=henka_malloc(choice_count*sizeof(*ids));
    henka_result result=HENKA_ERROR_OUT_OF_MEMORY;
    if (!heads || !queue || !seen || !edges || !ids) goto cleanup;
    for (size_t i=0U;i<n;++i) heads[i]=SIZE_MAX;
    size_t head=0U,tail=0U,edge_count=0U,id_count=0U;
    result=HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<n;++i)
    {
        const henka_dialogue_node* node=&dialogue->nodes[i];
        for (size_t c=0U;c<node->choice_count;++c)
        {
            const henka_dialogue_choice* choice=&node->choices[c];
            ids[id_count++]=choice->id;
            if (choice->target_node==0U)
            {
                if (!seen[i]) {seen[i]=true;queue[tail++]=i;}
            }
            else
            {
                const size_t target=henka_dialogue_find_node(dialogue,choice->target_node);
                if (target==SIZE_MAX) goto cleanup;
                edges[edge_count]=(henka_dialogue_reverse_edge){i,heads[target]};
                heads[target]=edge_count++;
            }
        }
    }
    qsort(ids,choice_count,sizeof(*ids),henka_dialogue_compare_ids);
    for (size_t i=1U;i<choice_count;++i)
        if (ids[i]==ids[i-1U]) goto cleanup;
    while (head<tail)
    {
        const size_t target=queue[head++];
        for (size_t e=heads[target];e!=SIZE_MAX;e=edges[e].next)
        {
            const size_t source=edges[e].source;
            if (!seen[source]) {seen[source]=true;queue[tail++]=source;}
        }
    }
    if (tail!=n) goto cleanup;
    memset(seen,0,n*sizeof(*seen));
    head=0U;tail=0U;
    seen[dialogue->entry]=true;
    queue[tail++]=dialogue->entry;
    while (head<tail)
    {
        const henka_dialogue_node* node=&dialogue->nodes[queue[head++]];
        for (size_t c=0U;c<node->choice_count;++c)
        {
            if (node->choices[c].target_node)
            {
                const size_t target=henka_dialogue_find_node(dialogue,node->choices[c].target_node);
                /* All targets have been validated above. */
                if (!seen[target]) {seen[target]=true;queue[tail++]=target;}
            }
        }
    }
    if (tail==n) result=HENKA_SUCCESS;
cleanup:
    henka_free(ids);
    henka_free(edges);
    henka_free(seen);
    henka_free(queue);
    henka_free(heads);
    return result;
}

henka_result henka_dialogue_create(const henka_dialogue_graph* graph,henka_dialogue** out_dialogue)
{
    /* Require an empty output slot so a rejected second creation cannot
     * overwrite and leak an existing runtime graph. */
    if (!out_dialogue || *out_dialogue) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!graph || !graph->id || !graph->entry_node || !graph->nodes || !graph->node_count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (graph->node_count>SIZE_MAX/sizeof(henka_dialogue_node)) return HENKA_ERROR_LIMIT;
    size_t choice_count=0U;
    for (size_t i=0U;i<graph->node_count;++i)
    {
        const henka_dialogue_node* node=&graph->nodes[i];
        if (!node->id || !node->choices || !node->choice_count ||
            !henka_dialogue_text_is_valid(node->speaker,true) ||
            !henka_dialogue_text_is_valid(node->text,false)) return HENKA_ERROR_INVALID_ARGUMENT;
        if (node->choice_count>SIZE_MAX/sizeof(henka_dialogue_choice) ||
            node->choice_count>SIZE_MAX-choice_count) return HENKA_ERROR_LIMIT;
        choice_count+=node->choice_count;
        for (size_t c=0U;c<node->choice_count;++c)
            if (!node->choices[c].id || !henka_dialogue_text_is_valid(node->choices[c].label,false))
                return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_dialogue* dialogue=henka_calloc(1U,sizeof(*dialogue));
    if (!dialogue) return HENKA_ERROR_OUT_OF_MEMORY;
    dialogue->graph_id=graph->id;
    dialogue->node_count=graph->node_count;
    dialogue->current=SIZE_MAX;
    dialogue->nodes=henka_calloc(dialogue->node_count,sizeof(*dialogue->nodes));
    henka_result result=HENKA_ERROR_OUT_OF_MEMORY;
    if (!dialogue->nodes) goto cleanup;
    for (size_t i=0U;i<dialogue->node_count;++i)
    {
        const henka_dialogue_node* source=&graph->nodes[i];
        henka_dialogue_node* node=&dialogue->nodes[i];
        node->id=source->id;
        node->speaker=henka_dialogue_copy_text(source->speaker);
        node->text=henka_dialogue_copy_text(source->text);
        if (!node->speaker || !node->text) goto cleanup;
        henka_dialogue_choice* choices=henka_calloc(source->choice_count,sizeof(*choices));
        if (!choices) goto cleanup;
        node->choices=choices;
        node->choice_count=source->choice_count;
        for (size_t c=0U;c<node->choice_count;++c)
        {
            choices[c].id=source->choices[c].id;
            choices[c].target_node=source->choices[c].target_node;
            choices[c].label=henka_dialogue_copy_text(source->choices[c].label);
            if (!choices[c].label) goto cleanup;
        }
    }
    qsort(dialogue->nodes,dialogue->node_count,sizeof(*dialogue->nodes),henka_dialogue_compare_nodes);
    result=HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=1U;i<dialogue->node_count;++i)
        if (dialogue->nodes[i].id==dialogue->nodes[i-1U].id) goto cleanup;
    dialogue->entry=henka_dialogue_find_node(dialogue,graph->entry_node);
    if (dialogue->entry==SIZE_MAX) goto cleanup;
    result=henka_dialogue_validate_graph(dialogue,choice_count);
    if (result==HENKA_SUCCESS) {*out_dialogue=dialogue;dialogue=NULL;}
cleanup:
    henka_dialogue_destroy(dialogue);
    return result;
}

henka_result henka_dialogue_get_view(const henka_dialogue* dialogue,henka_dialogue_view* out_view)
{
    if (!out_view) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_view=(henka_dialogue_view){0};
    if (!dialogue) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_view=(henka_dialogue_view){dialogue->state,dialogue->graph_id,dialogue->revision,
        dialogue->state==HENKA_DIALOGUE_ACTIVE?&dialogue->nodes[dialogue->current]:NULL};
    return HENKA_SUCCESS;
}

henka_result henka_dialogue_set_choice_gate(henka_dialogue* dialogue,
    henka_dialogue_choice_gate gate,void* context)
{
    if(!dialogue || !gate || dialogue->revision || dialogue->choice_gate || dialogue->evaluating_gate)
        return HENKA_ERROR_INVALID_ARGUMENT;
    dialogue->choice_gate=gate;dialogue->choice_context=context;
    return HENKA_SUCCESS;
}

bool henka_dialogue_has_choice_gate(const henka_dialogue* dialogue)
{
    return dialogue && dialogue->choice_gate;
}

henka_result henka_dialogue_choice_available_at(henka_dialogue* dialogue,
    uint64_t expected_revision,size_t choice_index,bool* available)
{
    if(!available) return HENKA_ERROR_INVALID_ARGUMENT;
    *available=false;
    if(!dialogue || dialogue->state!=HENKA_DIALOGUE_ACTIVE || dialogue->revision!=expected_revision ||
        dialogue->evaluating_gate) return HENKA_ERROR_INVALID_STATE;
    const henka_dialogue_node* node=&dialogue->nodes[dialogue->current];
    if(choice_index>=node->choice_count) return HENKA_ERROR_INVALID_ARGUMENT;
    if(!dialogue->choice_gate){*available=true;return HENKA_SUCCESS;}
    dialogue->evaluating_gate=true;
    const henka_result result=dialogue->choice_gate(dialogue->choice_context,dialogue->graph_id,
        node->id,node->choices[choice_index].id,available);
    dialogue->evaluating_gate=false;
    if(result!=HENKA_SUCCESS) *available=false;
    return result;
}

henka_result henka_dialogue_start(henka_dialogue* dialogue,henka_dialogue_event* out_event)
{
    if (!out_event) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_event=(henka_dialogue_event){0};
    if (!dialogue) return HENKA_ERROR_INVALID_ARGUMENT;
    if (dialogue->state==HENKA_DIALOGUE_ACTIVE || dialogue->evaluating_gate) return HENKA_ERROR_INVALID_STATE;
    if (dialogue->revision==UINT64_MAX) return HENKA_ERROR_LIMIT;
    dialogue->current=dialogue->entry;
    dialogue->state=HENKA_DIALOGUE_ACTIVE;
    ++dialogue->revision;
    *out_event=(henka_dialogue_event){HENKA_DIALOGUE_EVENT_STARTED,dialogue->graph_id,
        dialogue->revision,0U,0U,dialogue->nodes[dialogue->current].id};
    dialogue->latest_event=*out_event;
    return HENKA_SUCCESS;
}

henka_result henka_dialogue_choose(henka_dialogue* dialogue,uint64_t expected_revision,
    henka_dialogue_id choice_id,henka_dialogue_event* out_event)
{
    if (!out_event) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_event=(henka_dialogue_event){0};
    if (!dialogue || !choice_id) return HENKA_ERROR_INVALID_ARGUMENT;
    if (dialogue->state!=HENKA_DIALOGUE_ACTIVE || dialogue->revision!=expected_revision || dialogue->evaluating_gate)
        return HENKA_ERROR_INVALID_STATE;
    if (dialogue->revision==UINT64_MAX) return HENKA_ERROR_LIMIT;
    const henka_dialogue_node* node=&dialogue->nodes[dialogue->current];
    const henka_dialogue_choice* choice=NULL;
    for (size_t i=0U;i<node->choice_count;++i)
        if (node->choices[i].id==choice_id) {choice=&node->choices[i];break;}
    if (!choice) return HENKA_ERROR_INVALID_ARGUMENT;
    if(dialogue->choice_gate)
    {
        bool available=false;
        const henka_result result=henka_dialogue_choice_available_at(dialogue,expected_revision,
            (size_t)(choice-node->choices),&available);
        if(result!=HENKA_SUCCESS) return result;
        if(!available) return HENKA_ERROR_INVALID_STATE;
    }
    const size_t next=choice->target_node?henka_dialogue_find_node(dialogue,choice->target_node):SIZE_MAX;
    if (choice->target_node && next==SIZE_MAX) return HENKA_ERROR_INVALID_STATE;
    ++dialogue->revision;
    dialogue->current=next;
    dialogue->state=choice->target_node?HENKA_DIALOGUE_ACTIVE:HENKA_DIALOGUE_ENDED;
    *out_event=(henka_dialogue_event){choice->target_node?HENKA_DIALOGUE_EVENT_CHOICE:HENKA_DIALOGUE_EVENT_ENDED,
        dialogue->graph_id,dialogue->revision,node->id,choice_id,choice->target_node};
    dialogue->latest_event=*out_event;
    return HENKA_SUCCESS;
}

henka_result henka_dialogue_cancel(henka_dialogue* dialogue,uint64_t expected_revision,henka_dialogue_event* out_event)
{
    if (!out_event) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_event=(henka_dialogue_event){0};
    if (!dialogue) return HENKA_ERROR_INVALID_ARGUMENT;
    if (dialogue->state!=HENKA_DIALOGUE_ACTIVE || dialogue->revision!=expected_revision || dialogue->evaluating_gate)
        return HENKA_ERROR_INVALID_STATE;
    if (dialogue->revision==UINT64_MAX) return HENKA_ERROR_LIMIT;
    const henka_dialogue_id from=dialogue->nodes[dialogue->current].id;
    ++dialogue->revision;
    dialogue->current=SIZE_MAX;
    dialogue->state=HENKA_DIALOGUE_CANCELLED;
    *out_event=(henka_dialogue_event){HENKA_DIALOGUE_EVENT_CANCELLED,dialogue->graph_id,
        dialogue->revision,from,0U,0U};
    dialogue->latest_event=*out_event;
    return HENKA_SUCCESS;
}

henka_result henka_dialogue_claim_event(const henka_dialogue* dialogue,
    const henka_dialogue_event* event,uint64_t* delivered_revision)
{
    if (!dialogue || !event || !delivered_revision) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_dialogue_event* latest=&dialogue->latest_event;
    if (*delivered_revision==UINT64_MAX || event->revision!=*delivered_revision+1U ||
        event->kind==HENKA_DIALOGUE_EVENT_NONE || event->kind!=latest->kind ||
        event->graph_id!=latest->graph_id || event->revision!=latest->revision ||
        event->from_node!=latest->from_node || event->choice_id!=latest->choice_id ||
        event->to_node!=latest->to_node) return HENKA_ERROR_INVALID_STATE;
    *delivered_revision=event->revision;
    return HENKA_SUCCESS;
}
