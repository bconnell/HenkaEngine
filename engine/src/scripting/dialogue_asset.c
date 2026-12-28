#include <henka/dialogue_asset.h>
#include <henka/memory.h>
#include <henka/persistence.h>

#include <stdio.h>
#include <string.h>

#include "../core/persistence_stream.h"

struct henka_dialogue_asset
{
    henka_dialogue_graph graph;
};

static bool dialogue_write_u64(FILE* file,uint64_t value)
{
    unsigned char bytes[8];
    for (size_t i=0U;i<sizeof(bytes);++i) bytes[i]=(unsigned char)(value>>(8U*i));
    return fwrite(bytes,1U,sizeof(bytes),file)==sizeof(bytes);
}

static bool dialogue_read_u64(FILE* file,uint64_t* value)
{
    unsigned char bytes[8];
    if (fread(bytes,1U,sizeof(bytes),file)!=sizeof(bytes)) return false;
    uint64_t decoded=0U;
    for (size_t i=0U;i<sizeof(bytes);++i) decoded|=(uint64_t)bytes[i]<<(8U*i);
    *value=decoded;
    return true;
}

static bool dialogue_write_string(FILE* file,const char* string)
{
    const size_t length=strlen(string);
    const uint64_t encoded=(uint64_t)length;
    return (size_t)encoded==length && dialogue_write_u64(file,encoded) &&
        fwrite(string,1U,length,file)==length;
}

static henka_result dialogue_asset_write(FILE* file,const void* context)
{
    const henka_dialogue_graph* graph=context;
    if ((size_t)(uint64_t)graph->node_count!=graph->node_count)
        return HENKA_ERROR_LIMIT;
    if (fwrite("HDLG",1U,4U,file)!=4U ||
        !dialogue_write_u64(file,HENKA_DIALOGUE_ASSET_FORMAT_VERSION) ||
        !dialogue_write_u64(file,graph->id) || !dialogue_write_u64(file,graph->entry_node) ||
        !dialogue_write_u64(file,(uint64_t)graph->node_count)) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<graph->node_count;++i)
    {
        const henka_dialogue_node* node=&graph->nodes[i];
        if ((size_t)(uint64_t)node->choice_count!=node->choice_count) return HENKA_ERROR_LIMIT;
        if (!dialogue_write_u64(file,node->id) ||
            !dialogue_write_string(file,node->speaker) || !dialogue_write_string(file,node->text) ||
            !dialogue_write_u64(file,(uint64_t)node->choice_count)) return HENKA_ERROR_ASSET_SOURCE;
        for (size_t j=0U;j<node->choice_count;++j)
        {
            const henka_dialogue_choice* choice=&node->choices[j];
            if (!dialogue_write_u64(file,choice->id) || !dialogue_write_u64(file,choice->target_node) ||
                !dialogue_write_string(file,choice->label)) return HENKA_ERROR_ASSET_SOURCE;
        }
    }
    return HENKA_SUCCESS;
}

/* Only grow in response to complete bytes/records already received.
 * Untrusted declared lengths/counts are upper bounds, never initial
 * allocation requests. Geometric growth is bounded by the declaration and
 * checked arithmetic, and the old allocation survives failure. */
static henka_result dialogue_asset_reserve(void* storage,size_t element,size_t needed,
    size_t limit,size_t* capacity,void** out)
{
    if (needed>limit || limit>SIZE_MAX/element) return HENKA_ERROR_LIMIT;
    *out=storage;
    if (needed<=*capacity) return HENKA_SUCCESS;
    size_t candidate=*capacity?*capacity:1U;
    while (candidate<needed)
        candidate=candidate>limit/2U?limit:candidate*2U;
    void* grown=henka_realloc(storage,candidate*element);
    if (!grown) return HENKA_ERROR_OUT_OF_MEMORY;
    *capacity=candidate;
    *out=grown;
    return HENKA_SUCCESS;
}

static henka_result dialogue_read_string(FILE* file,const char** out_string)
{
    uint64_t declared;
    *out_string=NULL;
    if (!dialogue_read_u64(file,&declared)) return HENKA_ERROR_ASSET_SOURCE;
    if (declared>SIZE_MAX-1U) return HENKA_ERROR_LIMIT;
    const size_t length=(size_t)declared;
    size_t received=0U,capacity=0U;
    char* text=NULL;
    henka_result result=HENKA_SUCCESS;
    while(received<length)
    {
        unsigned char block[4096];
        const size_t remaining=length-received;
        const size_t chunk=remaining<sizeof(block)?remaining:sizeof(block);
        if (fread(block,1U,chunk,file)!=chunk || memchr(block,0,chunk))
        {
            result=HENKA_ERROR_ASSET_SOURCE;
            break;
        }
        void* grown=NULL;
        result=dialogue_asset_reserve(text,sizeof(*text),received+chunk+1U,length+1U,&capacity,&grown);
        if (result!=HENKA_SUCCESS) break;
        text=grown;
        memcpy(text+received,block,chunk);
        received+=chunk;
    }
    if (result==HENKA_SUCCESS && !text)
    {
        text=henka_malloc(1U);
        if (!text) result=HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (result==HENKA_SUCCESS) {text[received]='\0';*out_string=text;}
    else henka_free(text);
    return result;
}

static void dialogue_asset_free_node(henka_dialogue_node* node)
{
    for (size_t i=0U;i<node->choice_count;++i) henka_free((void*)node->choices[i].label);
    henka_free((void*)node->choices);
    henka_free((void*)node->speaker);
    henka_free((void*)node->text);
    *node=(henka_dialogue_node){0};
}

void henka_dialogue_asset_destroy(henka_dialogue_asset* asset)
{
    if (!asset) return;
    henka_dialogue_node* nodes=(henka_dialogue_node*)asset->graph.nodes;
    for (size_t i=0U;i<asset->graph.node_count;++i) dialogue_asset_free_node(&nodes[i]);
    henka_free(nodes);
    henka_free(asset);
}

const henka_dialogue_graph* henka_dialogue_asset_get_graph(const henka_dialogue_asset* asset)
{
    return asset?&asset->graph:NULL;
}

static henka_result dialogue_asset_read_node(FILE* file,henka_dialogue_node* node)
{
    uint64_t count=0U;
    if (!dialogue_read_u64(file,&node->id)) return HENKA_ERROR_ASSET_SOURCE;
    henka_result result=dialogue_read_string(file,&node->speaker);
    if (result==HENKA_SUCCESS) result=dialogue_read_string(file,&node->text);
    if (result==HENKA_SUCCESS && !dialogue_read_u64(file,&count)) result=HENKA_ERROR_ASSET_SOURCE;
    if (result==HENKA_SUCCESS && count>SIZE_MAX/sizeof(henka_dialogue_choice)) result=HENKA_ERROR_LIMIT;
    if (result==HENKA_SUCCESS && !count) result=HENKA_ERROR_ASSET_SOURCE;
    size_t capacity=0U;
    for (size_t j=0U;j<(size_t)count && result==HENKA_SUCCESS;++j)
    {
        henka_dialogue_choice choice={0};
        if (!dialogue_read_u64(file,&choice.id) || !dialogue_read_u64(file,&choice.target_node))
        {
            result=HENKA_ERROR_ASSET_SOURCE;
            break;
        }
        result=dialogue_read_string(file,&choice.label);
        if (result==HENKA_SUCCESS)
        {
            void* grown=NULL;
            result=dialogue_asset_reserve((void*)node->choices,sizeof(choice),j+1U,(size_t)count,&capacity,&grown);
            if (result==HENKA_SUCCESS)
            {
                henka_dialogue_choice* choices=grown;
                choices[j]=choice;
                node->choices=choices;
                ++node->choice_count;
                choice.label=NULL;
            }
        }
        henka_free((void*)choice.label);
    }
    return result;
}

/* Native dialogue creation is the only graph/UTF-8 validation authority.
 * The temporary cursor is never started and never persisted. */
static henka_result dialogue_asset_validate(const henka_dialogue_graph* graph)
{
    henka_dialogue* validation=NULL;
    const henka_result result=henka_dialogue_create(graph,&validation);
    henka_dialogue_destroy(validation);
    return result;
}

static henka_result dialogue_asset_read(FILE* file,henka_dialogue_asset** out)
{
    char magic[4];
    uint64_t version,id,entry,count;
    if (fread(magic,1U,sizeof(magic),file)!=sizeof(magic) || memcmp(magic,"HDLG",4U)!=0 ||
        !dialogue_read_u64(file,&version) || version!=HENKA_DIALOGUE_ASSET_FORMAT_VERSION ||
        !dialogue_read_u64(file,&id) || !dialogue_read_u64(file,&entry) ||
        !dialogue_read_u64(file,&count) || !id || !entry || !count)
        return HENKA_ERROR_ASSET_SOURCE;
    if (count>SIZE_MAX/sizeof(henka_dialogue_node)) return HENKA_ERROR_LIMIT;
    henka_dialogue_asset* asset=henka_calloc(1U,sizeof(*asset));
    if (!asset) return HENKA_ERROR_OUT_OF_MEMORY;
    asset->graph.id=id;
    asset->graph.entry_node=entry;
    size_t capacity=0U;
    henka_result result=HENKA_SUCCESS;
    for (size_t i=0U;i<(size_t)count && result==HENKA_SUCCESS;++i)
    {
        henka_dialogue_node node={0};
        result=dialogue_asset_read_node(file,&node);
        if (result==HENKA_SUCCESS)
        {
            void* grown=NULL;
            result=dialogue_asset_reserve((void*)asset->graph.nodes,sizeof(node),i+1U,(size_t)count,&capacity,&grown);
            if (result==HENKA_SUCCESS)
            {
                henka_dialogue_node* nodes=grown;
                nodes[i]=node;
                asset->graph.nodes=nodes;
                ++asset->graph.node_count;
                node=(henka_dialogue_node){0};
            }
        }
        dialogue_asset_free_node(&node);
    }
    if (result==HENKA_SUCCESS && (fgetc(file)!=EOF || ferror(file))) result=HENKA_ERROR_ASSET_SOURCE;
    if (result==HENKA_SUCCESS) result=dialogue_asset_validate(&asset->graph);
    if (result==HENKA_SUCCESS) *out=asset;
    else henka_dialogue_asset_destroy(asset);
    return result;
}

henka_result henka_dialogue_asset_load_file(const char* project_root,const char* relative_path,
    henka_dialogue_asset** out_asset)
{
    if (!out_asset || *out_asset) return HENKA_ERROR_INVALID_ARGUMENT;
    char* path=NULL;
    henka_result result=henka_path_resolve_confined_file(project_root,relative_path,false,&path);
    if (result!=HENKA_SUCCESS) return result;
    FILE* file=NULL;
#ifdef _MSC_VER
    if (fopen_s(&file,path,"rb")!=0) file=NULL;
#else
    file=fopen(path,"rb");
#endif
    henka_free(path);
    if (!file) return HENKA_ERROR_ASSET_SOURCE;
    henka_dialogue_asset* candidate=NULL;
    result=dialogue_asset_read(file,&candidate);
    if (fclose(file)!=0 && result==HENKA_SUCCESS) result=HENKA_ERROR_ASSET_SOURCE;
    if (result==HENKA_SUCCESS) *out_asset=candidate;
    else henka_dialogue_asset_destroy(candidate);
    return result;
}

henka_result henka_dialogue_asset_save_file(const henka_dialogue_graph* graph,
    const char* project_root,const char* relative_path)
{
    if (!graph) return HENKA_ERROR_INVALID_ARGUMENT;
    char* path=NULL;
    henka_result result=henka_path_resolve_confined_file(project_root,relative_path,true,&path);
    if (result==HENKA_SUCCESS) result=dialogue_asset_validate(graph);
    if (result==HENKA_SUCCESS) result=henka_persistence_write_atomic_stream(path,dialogue_asset_write,graph);
    henka_free(path);
    return result;
}
