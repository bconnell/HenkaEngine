#include "project_routes.h"
#include "project_path.h"
#include "project_scene_catalog.h"
#include "game_authoring.h"
#include <henka/memory.h>
#include <henka/dialogue_asset.h>
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

static bool token_valid(const char* token)
{
    if (!token) return false;
    const size_t n=strlen(token);
    if (!n || n>=SANDBOX3D_ROUTE_TOKEN_BYTES) return false;
    for (size_t i=0U;i<n;++i)
        if (!((token[i]>='a' && token[i]<='z') || (token[i]>='0' && token[i]<='9') ||
            token[i]=='_' || token[i]=='-')) return false;
    return true;
}

static henka_result numeric_id(const char* text,uint64_t max,uint64_t* out)
{
    if (!text || *text<'1' || *text>'9') return HENKA_ERROR_INVALID_ARGUMENT;
    uint64_t value=0U;
    for (const char* at=text;*at;++at)
    {
        if (*at<'0' || *at>'9' || (uint64_t)(*at-'0')>max ||
            value>(max-(uint64_t)(*at-'0'))/10U)
            return HENKA_ERROR_INVALID_ARGUMENT;
        value=value*10U+(uint64_t)(*at-'0');
    }
    *out=value;
    return HENKA_SUCCESS;
}

static henka_result parse_i32(const char* text,int32_t* out)
{
    if (!text || !*text) return HENKA_ERROR_INVALID_ARGUMENT;
    const bool negative=*text=='-';
    const char* at=text+(negative?1U:0U);
    if (!*at || (*at=='0' && (at[1] || negative))) return HENKA_ERROR_INVALID_ARGUMENT;
    if (*at=='0') { *out=0; return HENKA_SUCCESS; }
    uint64_t value=0U;
    const henka_result result=numeric_id(at,negative?UINT64_C(2147483648):UINT64_C(2147483647),&value);
    if (result==HENKA_SUCCESS)
        *out=negative ? value==UINT64_C(2147483648) ? INT32_MIN : -(int32_t)value : (int32_t)value;
    return result;
}

/* Distinguish a malformed case/namespace alias from an unrelated key. */
static henka_result namespace_key(const char* key,const char* prefix,const char** remainder)
{
    *remainder=NULL;
    const size_t n=strlen(prefix);
    for (size_t i=0U;i<n;++i)
        if (!key[i] || tolower((unsigned char)key[i])!=(int)prefix[i]) return HENKA_SUCCESS;
    if (key[n] && key[n]!='.') return HENKA_SUCCESS;
    if (strncmp(key,prefix,n)!=0 || key[n]!='.') return HENKA_ERROR_INVALID_ARGUMENT;
    *remainder=key+n+1U;
    return HENKA_SUCCESS;
}

static henka_result split_record(const char* text,char token[SANDBOX3D_ROUTE_TOKEN_BYTES],const char** field)
{
    const char* dot=strchr(text,'.');
    if (!dot || dot==text || !dot[1] || (size_t)(dot-text)>=SANDBOX3D_ROUTE_TOKEN_BYTES)
        return HENKA_ERROR_INVALID_ARGUMENT;
    memcpy(token,text,(size_t)(dot-text));token[dot-text]='\0';
    if (!token_valid(token)) return HENKA_ERROR_INVALID_ARGUMENT;
    *field=dot+1U;
    return HENKA_SUCCESS;
}

static henka_result copy_path(char out[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES],const char* value)
{
    if (!value || !*value || strlen(value)>=HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
        return HENKA_ERROR_INVALID_ARGUMENT;
    memcpy(out,value,strlen(value)+1U);
    return HENKA_SUCCESS;
}

static size_t find_token(const sandbox3d_project_routes* routes,const char* token)
{
    for (size_t i=0U;i<routes->scene_count;++i)
        if (!strcmp(routes->scenes[i].token,token)) return i;
    return SIZE_MAX;
}

static henka_result scene_record(sandbox3d_project_routes* routes,const char* token,
    sandbox3d_runtime_scene** out)
{
    size_t index=find_token(routes,token);
    if (index==SIZE_MAX)
    {
        if (routes->scene_count>=SANDBOX3D_PROJECT_SCENE_CATALOG_MAX_SCENES) return HENKA_ERROR_LIMIT;
        index=routes->scene_count;
        sandbox3d_runtime_scene* next=henka_realloc(routes->scenes,(index+1U)*sizeof(*next));
        if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
        routes->scenes=next; routes->scenes[index]=(sandbox3d_runtime_scene){0};
        ++routes->scene_count;
        memcpy(next[index].token,token,strlen(token)+1U);
        const henka_result result=henka_settings_create(&next[index].scope);
        if (result!=HENKA_SUCCESS) return result;
    }
    *out=&routes->scenes[index];
    return HENKA_SUCCESS;
}

static henka_result route_record(sandbox3d_project_routes* routes,const char* token,
    sandbox3d_runtime_route** out)
{
    for (size_t i=0U;i<routes->route_count;++i)
        if (!strcmp(routes->routes[i].token,token)) { *out=&routes->routes[i];return HENKA_SUCCESS; }
    if (routes->route_count>=SIZE_MAX/sizeof(*routes->routes)) return HENKA_ERROR_LIMIT;
    sandbox3d_runtime_route* next=henka_realloc(routes->routes,(routes->route_count+1U)*sizeof(*next));
    if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
    routes->routes=next; *out=&next[routes->route_count++];
    **out=(sandbox3d_runtime_route){0};
    (*out)->source=(*out)->destination=SIZE_MAX;
    memcpy((*out)->token,token,strlen(token)+1U);
    return HENKA_SUCCESS;
}

static henka_result scope_field(henka_settings* scope,const char* field,const char* value)
{
    if (!strcmp(field,"player_mode") || !strcmp(field,"player_controller_id") ||
        !strcmp(field,"player_eye_height")) return henka_settings_set_string(scope,field,value);
    const char* suffix=NULL;
    henka_result result=namespace_key(field,"dialogue",&suffix);
    uint64_t id=0U;
    if (result==HENKA_SUCCESS) result=suffix ? numeric_id(suffix,UINT64_MAX,&id) : HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS && (!value || !*value)) result=HENKA_ERROR_INVALID_ARGUMENT;
    return result==HENKA_SUCCESS ? henka_settings_set_string(scope,field,value) : result;
}

static henka_result parse_grant_id(const char** cursor,char separator,uint64_t maximum,uint64_t* out)
{
    const char* start=*cursor;
    const char* end=separator?strchr(start,separator):start+strlen(start);
    if (!end || end==start || (size_t)(end-start)>20U) return HENKA_ERROR_INVALID_ARGUMENT;
    char number[21];
    memcpy(number,start,(size_t)(end-start));number[end-start]='\0';
    const henka_result result=numeric_id(number,maximum,out);
    if (result==HENKA_SUCCESS) *cursor=end+(separator?1U:0U);
    return result;
}

static henka_result scene_project_grant(sandbox3d_runtime_scene* scene,const char* key,const char* value)
{
    const char *k=key,*v=value;
    uint64_t requester_key=0U,project_key=0U;
    henka_script_project_state_grant grant={0};
    henka_result result=parse_grant_id(&k,'.',UINT64_MAX,&grant.requester.entity_id);
    if (result==HENKA_SUCCESS) result=parse_grant_id(&k,'.',UINT64_MAX,&grant.requester.behavior_id);
    if (result==HENKA_SUCCESS) result=parse_grant_id(&k,0,UINT32_MAX,&requester_key);
    if (result==HENKA_SUCCESS) result=parse_grant_id(&v,':',UINT64_MAX,&grant.project.entity_id);
    if (result==HENKA_SUCCESS) result=parse_grant_id(&v,':',UINT64_MAX,&grant.project.behavior_id);
    if (result==HENKA_SUCCESS) result=parse_grant_id(&v,':',UINT32_MAX,&project_key);
    if (result!=HENKA_SUCCESS) return result;
    grant.requester_key=(uint32_t)requester_key;grant.project_key=(uint32_t)project_key;
    if (!strncmp(v,"i32:",4U)) { grant.type=HENKA_SCRIPT_STATE_VALUE_I32;v+=4U; }
    else if (!strncmp(v,"bool:",5U)) { grant.type=HENKA_SCRIPT_STATE_VALUE_BOOL;v+=5U; }
    else return HENKA_ERROR_INVALID_ARGUMENT;
    if (!strcmp(v,"rw")) grant.write=true;
    else if (strcmp(v,"r")) return HENKA_ERROR_INVALID_ARGUMENT;
    if (scene->project_grant_count>=SIZE_MAX/sizeof(grant)) return HENKA_ERROR_LIMIT;
    henka_script_project_state_grant* next=henka_realloc(scene->project_grants,
        (scene->project_grant_count+1U)*sizeof(grant));
    if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
    scene->project_grants=next;next[scene->project_grant_count++]=grant;
    return HENKA_SUCCESS;
}

static henka_result scene_door_state(sandbox3d_runtime_scene* scene,const char* key,const char* value)
{
    const char* v=value;
    uint64_t project_key=0;
    sandbox3d_door_state_binding binding={0};
    henka_result r=numeric_id(key,UINT64_MAX,&binding.door_id);
    if(r==HENKA_SUCCESS)r=parse_grant_id(&v,':',UINT64_MAX,&binding.project.entity_id);
    if(r==HENKA_SUCCESS)r=parse_grant_id(&v,':',UINT64_MAX,&binding.project.behavior_id);
    if(r==HENKA_SUCCESS)r=parse_grant_id(&v,0,UINT32_MAX,&project_key);
    if(r!=HENKA_SUCCESS)return r;
    binding.key=(uint32_t)project_key;
    for(size_t i=0;i<scene->door_state_count;++i)
        if(scene->door_states[i].door_id==binding.door_id)return HENKA_ERROR_INVALID_ARGUMENT;
    if(scene->door_state_count>=SIZE_MAX/sizeof(binding))return HENKA_ERROR_LIMIT;
    sandbox3d_door_state_binding* next=henka_realloc(scene->door_states,
        (scene->door_state_count+1U)*sizeof(binding));
    if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
    scene->door_states=next;next[scene->door_state_count++]=binding;
    return HENKA_SUCCESS;
}

static henka_result hud_text(char** out,const char* value)
{
    /* The shared settings codec already bounds field bytes. Do not impose
     * another capacity; reject control characters and invalid Unicode. */
    if (!out || *out || !value ||
        !henka_dialogue_text_is_valid(value,false) || strpbrk(value,"\r\n\t"))
        return HENKA_ERROR_INVALID_ARGUMENT;
    bool nonblank=false;
    for (const unsigned char* at=(const unsigned char*)value;*at;++at)
    {
        /* Validated UTF-8 makes these complete scalar sequences; reject
         * C1 controls and Unicode line/paragraph separators as well. */
        if ((*at==0xc2U && at[1]>=0x80U && at[1]<=0x9fU) ||
            (*at==0xe2U && at[1]==0x80U && (at[2]==0xa8U || at[2]==0xa9U)))
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (*at!=' ') nonblank=true;
    }
    if (!nonblank) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=henka_malloc(strlen(value)+1U);
    if (!*out) return HENKA_ERROR_OUT_OF_MEMORY;
    memcpy(*out,value,strlen(value)+1U);
    return HENKA_SUCCESS;
}

static henka_result scene_hud_field(sandbox3d_runtime_scene* scene,const char* suffix,const char* value)
{
    char token[SANDBOX3D_ROUTE_TOKEN_BYTES];const char* field=NULL;
    henka_result result=split_record(suffix,token,&field);
    if (result!=HENKA_SUCCESS) return result;
    size_t i=0U;
    for (;i<scene->hud_count;++i) if (!strcmp(scene->hud[i].token,token)) break;
    if (i==scene->hud_count)
    {
        if (i>=SIZE_MAX/sizeof(*scene->hud)) return HENKA_ERROR_LIMIT;
        sandbox3d_project_hud_field* next=henka_realloc(scene->hud,(i+1U)*sizeof(*next));
        if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
        scene->hud=next;next[i]=(sandbox3d_project_hud_field){0};++scene->hud_count;
        memcpy(next[i].token,token,strlen(token)+1U);
    }
    sandbox3d_project_hud_field* hud=&scene->hud[i];
    if (!strcmp(field,"presentation"))
    {
        if (hud->edge_notice || strcmp(value,"notice")) return HENKA_ERROR_INVALID_ARGUMENT;
        hud->edge_notice=true;
        return HENKA_SUCCESS;
    }
    if (!strcmp(field,"label")) return hud_text(&hud->label,value);
    if (!strcmp(field,"missing")) return hud_text(&hud->missing,value);
    if (!strcmp(field,"true")) return hud_text(&hud->when_true,value);
    if (!strcmp(field,"false")) return hud_text(&hud->when_false,value);
    if (!strcmp(field,"identity"))
    {
        if (hud->key) return HENKA_ERROR_INVALID_ARGUMENT;
        const char* at=value;uint64_t key=0U;
        result=parse_grant_id(&at,':',UINT64_MAX,&hud->project.entity_id);
        if (result==HENKA_SUCCESS) result=parse_grant_id(&at,':',UINT64_MAX,&hud->project.behavior_id);
        if (result==HENKA_SUCCESS) result=parse_grant_id(&at,0,UINT32_MAX,&key);
        if (result==HENKA_SUCCESS) hud->key=(uint32_t)key;
        return result;
    }
    if (!strcmp(field,"type"))
    {
        if (hud->type!=HENKA_SCRIPT_STATE_VALUE_NONE) return HENKA_ERROR_INVALID_ARGUMENT;
        if (!strcmp(value,"i32")) hud->type=HENKA_SCRIPT_STATE_VALUE_I32;
        else if (!strcmp(value,"bool")) hud->type=HENKA_SCRIPT_STATE_VALUE_BOOL;
        else return HENKA_ERROR_INVALID_ARGUMENT;
        return HENKA_SUCCESS;
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_result automatic_trigger_field(henka_automatic_dialogue_trigger* trigger,uint32_t** keys,
    char graph[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES],const char* field,const char* value)
{
    if (!strcmp(field,"owner")) return numeric_id(value,UINT64_MAX,&trigger->requester.entity_id);
    if (!strcmp(field,"behavior")) return numeric_id(value,UINT64_MAX,&trigger->requester.behavior_id);
    if (!strcmp(field,"graph")) return copy_path(graph,value);
    if (!strcmp(field,"dispatch_started"))
    {
        if (strcmp(value,"true") && strcmp(value,"false")) return HENKA_ERROR_INVALID_ARGUMENT;
        trigger->dispatch_started=!strcmp(value,"true");
        return HENKA_SUCCESS;
    }
    const char* condition=NULL;
    henka_result result=namespace_key(field,"condition",&condition);
    uint64_t number=0U;
    if(result!=HENKA_SUCCESS) return result;
    if (!strcmp(field,"threshold"))
    {
        result=numeric_id(value,SIZE_MAX,&number);
        if(result==HENKA_SUCCESS) trigger->threshold=(size_t)number;
        return result;
    }
    if (!strcmp(field,"once_key"))
    {
        result=numeric_id(value,UINT32_MAX,&number);
        if(result==HENKA_SUCCESS) trigger->once_key=(uint32_t)number;
        return result;
    }
    if(!condition || strcmp(value,"true")) return HENKA_ERROR_INVALID_ARGUMENT;
    result=numeric_id(condition,UINT32_MAX,&number);
    if(result!=HENKA_SUCCESS) return result;
    if(trigger->condition_count>=SIZE_MAX/sizeof(uint32_t)) return HENKA_ERROR_LIMIT;
    uint32_t* next=henka_realloc(*keys,(trigger->condition_count+1U)*sizeof(*next));
    if(!next) return HENKA_ERROR_OUT_OF_MEMORY;
    *keys=next;trigger->condition_keys=next;
    next[trigger->condition_count++]=(uint32_t)number;
    return HENKA_SUCCESS;
}

static henka_result scene_automatic_dialogue_field(sandbox3d_runtime_scene* scene,const char* field,const char* value)
{
    scene->automatic_dialogue_declared=true;
    return automatic_trigger_field(&scene->automatic_dialogue,&scene->automatic_dialogue_keys,
        scene->automatic_dialogue_graph,field,value);
}
static henka_result scene_automatic_event_field(sandbox3d_runtime_scene* scene,const char* field,const char* value)
{
    char token[SANDBOX3D_ROUTE_TOKEN_BYTES];
    henka_result result=split_record(field,token,&field);
    if(result!=HENKA_SUCCESS)return result;
    sandbox3d_automatic_event* event=NULL;
    for(size_t i=0U;i<scene->automatic_event_count;++i)
        if(!strcmp(scene->automatic_events[i].token,token)){event=&scene->automatic_events[i];break;}
    if(!event)
    {
        if(scene->automatic_event_count>=SIZE_MAX/sizeof(*event))return HENKA_ERROR_LIMIT;
        sandbox3d_automatic_event* next=henka_realloc(scene->automatic_events,(scene->automatic_event_count+1U)*sizeof(*next));
        if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
        scene->automatic_events=next;event=&next[scene->automatic_event_count++];
        *event=(sandbox3d_automatic_event){0};memcpy(event->token,token,strlen(token)+1U);
    }
    if(!strcmp(field,"order"))return numeric_id(value,UINT64_MAX,&event->order);
    if(!strcmp(field,"after_ms"))
    {
        uint64_t ms=0U;
        result=numeric_id(value,UINT64_MAX/UINT64_C(1000000),&ms);
        if(result==HENKA_SUCCESS)event->trigger.after_nanoseconds=ms*UINT64_C(1000000);
        return result;
    }
    return automatic_trigger_field(&event->trigger,&event->keys,event->graph,field,value);
}
static henka_result scene_clock_field(sandbox3d_runtime_scene* scene,const char* field,const char* value)
{
    if(strcmp(field,"identity") || scene->clock_key)return HENKA_ERROR_INVALID_ARGUMENT;
    const char* at=value;uint64_t key=0U;
    henka_result result=parse_grant_id(&at,':',UINT64_MAX,&scene->clock_identity.entity_id);
    if(result==HENKA_SUCCESS)result=parse_grant_id(&at,':',UINT64_MAX,&scene->clock_identity.behavior_id);
    if(result==HENKA_SUCCESS)result=parse_grant_id(&at,0,UINT32_MAX,&key);
    if(result==HENKA_SUCCESS)scene->clock_key=(uint32_t)key;
    return result;
}

static sandbox3d_choice_comparison choice_comparison(const char* value)
{
    if(!strcmp(value,"eq"))return SANDBOX3D_CHOICE_EQ;
    if(!strcmp(value,"ne"))return SANDBOX3D_CHOICE_NE;
    if(!strcmp(value,"lt"))return SANDBOX3D_CHOICE_LT;
    if(!strcmp(value,"le"))return SANDBOX3D_CHOICE_LE;
    if(!strcmp(value,"gt"))return SANDBOX3D_CHOICE_GT;
    if(!strcmp(value,"ge"))return SANDBOX3D_CHOICE_GE;
    return SANDBOX3D_CHOICE_COMPARE_NONE;
}
static bool choice_compare(int64_t left,sandbox3d_choice_comparison comparison,int64_t right)
{
    switch(comparison)
    {
        case SANDBOX3D_CHOICE_EQ:return left==right;
        case SANDBOX3D_CHOICE_NE:return left!=right;
        case SANDBOX3D_CHOICE_LT:return left<right;
        case SANDBOX3D_CHOICE_LE:return left<=right;
        case SANDBOX3D_CHOICE_GT:return left>right;
        case SANDBOX3D_CHOICE_GE:return left>=right;
        default:return false;
    }
}
static henka_result scene_choice_field(sandbox3d_runtime_scene* scene,const char* field,const char* value)
{
    uint64_t target=0U,node=0U,choice=0U,number=0U;
    henka_result result=parse_grant_id(&field,'.',UINT64_MAX,&target);
    if(result==HENKA_SUCCESS)result=parse_grant_id(&field,'.',UINT64_MAX,&node);
    if(result==HENKA_SUCCESS)result=parse_grant_id(&field,'.',UINT64_MAX,&choice);
    if(result!=HENKA_SUCCESS)return result;
    sandbox3d_dialogue_choice_rule* rule=NULL;
    for(size_t i=0U;i<scene->choice_rule_count;++i)
        if(scene->choice_rules[i].target==target && scene->choice_rules[i].node==node && scene->choice_rules[i].choice==choice)
        {rule=&scene->choice_rules[i];break;}
    if(!rule)
    {
        if(scene->choice_rule_count>=SIZE_MAX/sizeof(*rule))return HENKA_ERROR_LIMIT;
        sandbox3d_dialogue_choice_rule* next=henka_realloc(scene->choice_rules,(scene->choice_rule_count+1U)*sizeof(*next));
        if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
        scene->choice_rules=next;rule=&next[scene->choice_rule_count++];
        *rule=(sandbox3d_dialogue_choice_rule){0};rule->target=target;rule->node=node;rule->choice=choice;
    }
    if(!strcmp(field,"graph_id"))return numeric_id(value,UINT64_MAX,&rule->graph);
    if(!strcmp(field,"behavior"))return numeric_id(value,UINT64_MAX,&rule->behavior);
    if(!strcmp(field,"threshold"))
    {
        result=numeric_id(value,SIZE_MAX,&number);
        if(result==HENKA_SUCCESS)rule->threshold=(size_t)number;
        return result;
    }
    if(!strcmp(field,"sum_compare"))
    {
        rule->sum_comparison=choice_comparison(value);
        return rule->sum_comparison?HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
    }
    if(!strcmp(field,"sum_budget"))
    {
        result=parse_i32(value,&rule->budget);
        if(result==HENKA_SUCCESS)rule->fixed_budget=true;
        return result;
    }
    if(!strcmp(field,"sum_budget_key"))
    {
        result=numeric_id(value,UINT32_MAX,&number);
        if(result==HENKA_SUCCESS)rule->budget_key=(uint32_t)number;
        return result;
    }
    const char* key=NULL;
    result=namespace_key(field,"bool",&key);
    if(result!=HENKA_SUCCESS)return result;
    if(key)
    {
        result=numeric_id(key,UINT32_MAX,&number);
        if(result!=HENKA_SUCCESS || (strcmp(value,"true") && strcmp(value,"false")))
            return HENKA_ERROR_INVALID_ARGUMENT;
        if(rule->bool_count>=SIZE_MAX/sizeof(*rule->bool_terms))return HENKA_ERROR_LIMIT;
        sandbox3d_choice_bool_term* next=henka_realloc(rule->bool_terms,(rule->bool_count+1U)*sizeof(*next));
        if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
        rule->bool_terms=next;next[rule->bool_count++]=(sandbox3d_choice_bool_term){(uint32_t)number,!strcmp(value,"true")};
        return HENKA_SUCCESS;
    }
    result=namespace_key(field,"i32",&key);
    if(result!=HENKA_SUCCESS)return result;
    if(key)
    {
        result=parse_grant_id(&key,'.',UINT32_MAX,&number);
        const sandbox3d_choice_comparison comparison=choice_comparison(key);
        int32_t literal=0;
        if(result!=HENKA_SUCCESS || !comparison || parse_i32(value,&literal)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        if(rule->int_count>=SIZE_MAX/sizeof(*rule->int_terms))return HENKA_ERROR_LIMIT;
        sandbox3d_choice_i32_term* next=henka_realloc(rule->int_terms,(rule->int_count+1U)*sizeof(*next));
        if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
        rule->int_terms=next;next[rule->int_count++]=(sandbox3d_choice_i32_term){(uint32_t)number,comparison,literal};
        return HENKA_SUCCESS;
    }
    result=namespace_key(field,"sum",&key);
    if(result!=HENKA_SUCCESS)return result;
    if(key)
    {
        int32_t cost=0;
        result=numeric_id(key,UINT32_MAX,&number);
        if(result!=HENKA_SUCCESS || parse_i32(value,&cost)!=HENKA_SUCCESS || cost<0)
            return HENKA_ERROR_INVALID_ARGUMENT;
        if(rule->sum_count>=SIZE_MAX/sizeof(*rule->sum_terms))return HENKA_ERROR_LIMIT;
        sandbox3d_choice_sum_term* next=henka_realloc(rule->sum_terms,(rule->sum_count+1U)*sizeof(*next));
        if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
        rule->sum_terms=next;next[rule->sum_count++]=(sandbox3d_choice_sum_term){(uint32_t)number,cost};
        return HENKA_SUCCESS;
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_result scene_summary_field(sandbox3d_runtime_scene* scene,const char* field,const char* value)
{
    uint64_t target=0U,node=0U,choice=0U,key=0U;
    henka_result result=parse_grant_id(&field,'.',UINT64_MAX,&target);
    if(result==HENKA_SUCCESS)result=parse_grant_id(&field,'.',UINT64_MAX,&node);
    if(result==HENKA_SUCCESS)result=parse_grant_id(&field,'.',UINT64_MAX,&choice);
    if(result!=HENKA_SUCCESS)return result;
    sandbox3d_dialogue_summary* summary=NULL;
    for(size_t i=0U;i<scene->summary_count;++i)
        if(scene->summaries[i].target==target && scene->summaries[i].node==node)
        {
            if(scene->summaries[i].choice!=choice)return HENKA_ERROR_INVALID_ARGUMENT;
            summary=&scene->summaries[i];break;
        }
    if(!summary)
    {
        if(scene->summary_count>=SIZE_MAX/sizeof(*summary))return HENKA_ERROR_LIMIT;
        sandbox3d_dialogue_summary* next=henka_realloc(scene->summaries,(scene->summary_count+1U)*sizeof(*next));
        if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
        scene->summaries=next;summary=&next[scene->summary_count++];
        *summary=(sandbox3d_dialogue_summary){0};summary->target=target;summary->node=node;summary->choice=choice;
        summary->rule_index=SIZE_MAX;
    }
    if(!strcmp(field,"title"))return hud_text(&summary->title,value);
    if(!strcmp(field,"total_label"))return hud_text(&summary->total_label,value);
    if(!strcmp(field,"budget_label"))return hud_text(&summary->budget_label,value);
    if(!strcmp(field,"prefix"))return hud_text(&summary->prefix,value);
    if(!strcmp(field,"format"))
    {
        if(summary->format_declared || (strcmp(value,"cents") && strcmp(value,"integer")))
            return HENKA_ERROR_INVALID_ARGUMENT;
        summary->format_declared=true;summary->cents=!strcmp(value,"cents");return HENKA_SUCCESS;
    }
    const char* term=NULL;
    result=namespace_key(field,"term",&term);
    if(result!=HENKA_SUCCESS || !term)return HENKA_ERROR_INVALID_ARGUMENT;
    result=numeric_id(term,UINT32_MAX,&key);
    if(result!=HENKA_SUCCESS)return result;
    for(size_t i=0U;i<summary->label_count;++i)
        if(summary->labels[i].key==(uint32_t)key)return HENKA_ERROR_INVALID_ARGUMENT;
    if(summary->label_count>=SIZE_MAX/sizeof(*summary->labels))return HENKA_ERROR_LIMIT;
    sandbox3d_dialogue_summary_label* next=henka_realloc(summary->labels,(summary->label_count+1U)*sizeof(*next));
    if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
    summary->labels=next;next[summary->label_count++]=(sandbox3d_dialogue_summary_label){(uint32_t)key,NULL};
    return hud_text(&next[summary->label_count-1U].label,value);
}

static henka_result scene_billiards_field(sandbox3d_runtime_scene* scene,const char* field,const char* value)
{
    henka_scene_document_id* slot=NULL;
    uint64_t id=0,index=0;const char* suffix=NULL;
    henka_result r=numeric_id(value,UINT64_MAX,&id);
    if(r!=HENKA_SUCCESS)return r;
    if(!strcmp(field,"table"))slot=&scene->billiards.table;
    else if(!strcmp(field,"surface"))slot=&scene->billiards.surface;
    else if(!strcmp(field,"cue"))slot=&scene->billiards.balls[0];
    else
    {
        r=namespace_key(field,"ball",&suffix);
        if(r!=HENKA_SUCCESS)return r;
        if(suffix)
        {
            r=numeric_id(suffix,SANDBOX3D_BILLIARDS_BALLS-1U,&index);
            if(r!=HENKA_SUCCESS)return r;
            slot=&scene->billiards.balls[index];
        }
        else
        {
            r=namespace_key(field,"pocket",&suffix);
            if(r!=HENKA_SUCCESS||!suffix)return HENKA_ERROR_INVALID_ARGUMENT;
            r=numeric_id(suffix,SANDBOX3D_BILLIARDS_POCKETS,&index);
            if(r!=HENKA_SUCCESS)return r;
            slot=&scene->billiards.pockets[index-1U];
        }
    }
    if(!slot||*slot)return HENKA_ERROR_INVALID_ARGUMENT;
    *slot=id;scene->billiards_declared=true;return HENKA_SUCCESS;
}

static henka_result scene_air_hockey_field(sandbox3d_runtime_scene* scene,const char* field,const char* value)
{
    henka_scene_document_id* slot=NULL;
    uint64_t id=0,index=0;const char* suffix=NULL;
    henka_result r=numeric_id(value,UINT64_MAX,&id);
    if(r!=HENKA_SUCCESS)return r;
    if(!strcmp(field,"table"))slot=&scene->air_hockey.table;
    else if(!strcmp(field,"puck"))slot=&scene->air_hockey.bodies[0];
    else if(!strcmp(field,"player"))slot=&scene->air_hockey.bodies[1];
    else if(!strcmp(field,"opponent"))slot=&scene->air_hockey.bodies[2];
    else
    {
        r=namespace_key(field,"rail",&suffix);
        if(r!=HENKA_SUCCESS)return r;
        if(suffix)
        {
            r=numeric_id(suffix,SANDBOX3D_AIR_HOCKEY_RAILS,&index);
            if(r!=HENKA_SUCCESS)return r;
            slot=&scene->air_hockey.bodies[2U+index];
        }
        else
        {
            r=namespace_key(field,"goal",&suffix);
            if(r!=HENKA_SUCCESS||!suffix)return HENKA_ERROR_INVALID_ARGUMENT;
            r=numeric_id(suffix,SANDBOX3D_AIR_HOCKEY_GOALS,&index);
            if(r!=HENKA_SUCCESS)return r;
            slot=&scene->air_hockey.bodies[8U+index];
        }
    }
    if(!slot||*slot)return HENKA_ERROR_INVALID_ARGUMENT;
    *slot=id;scene->air_hockey_declared=true;return HENKA_SUCCESS;
}

static henka_result scene_foosball_field(sandbox3d_runtime_scene* scene,const char* field,const char* value)
{
    henka_scene_document_id* slot=NULL;
    uint64_t id=0,index=0;const char* suffix=NULL;
    henka_result r=numeric_id(value,UINT64_MAX,&id);
    if(r!=HENKA_SUCCESS)return r;
    if(!strcmp(field,"table"))slot=&scene->foosball.table;
    else if(!strcmp(field,"ball"))slot=&scene->foosball.ball;
    else
    {
        r=namespace_key(field,"rail",&suffix);
        if(r!=HENKA_SUCCESS)return r;
        if(suffix)
        {
            r=numeric_id(suffix,6U,&index);if(r!=HENKA_SUCCESS)return r;
            slot=&scene->foosball.boxes[index-1U];
        }
        else
        {
            r=namespace_key(field,"goal",&suffix);if(r!=HENKA_SUCCESS)return r;
            if(suffix)
            {
                r=numeric_id(suffix,2U,&index);if(r!=HENKA_SUCCESS)return r;
                slot=&scene->foosball.boxes[5U+index];
            }
            else
            {
                r=namespace_key(field,"actor",&suffix);if(r!=HENKA_SUCCESS||!suffix)return HENKA_ERROR_INVALID_ARGUMENT;
                r=numeric_id(suffix,SANDBOX3D_FOOS_ACTORS,&index);if(r!=HENKA_SUCCESS)return r;
                slot=&scene->foosball.actors[index-1U];
            }
        }
    }
    if(!slot||*slot)return HENKA_ERROR_INVALID_ARGUMENT;
    *slot=id;scene->foosball_declared=true;return HENKA_SUCCESS;
}

const sandbox3d_screen_binding* sandbox3d_project_scene_find_screen(const sandbox3d_runtime_scene* scene,henka_scene_document_id id)
{
    if(scene)for(size_t i=0;i<scene->screen_count;++i)
        if(scene->screens[i].screen==id)return &scene->screens[i];
    return NULL;
}

static henka_result scene_screen_field(sandbox3d_runtime_scene* scene,const char* field,const char* value)
{
    const char* key=field;
    uint64_t id=0U;
    if(parse_grant_id(&key,'.',UINT64_MAX,&id)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
    if(strcmp(key,"video")&&strcmp(key,"audio")&&strcmp(key,"loop"))return HENKA_ERROR_INVALID_ARGUMENT;
    size_t i=0U;while(i<scene->screen_count&&scene->screens[i].screen!=id)++i;
    if(i==scene->screen_count)
    {
        if(i>=SIZE_MAX/sizeof(*scene->screens))return HENKA_ERROR_LIMIT;
        sandbox3d_screen_binding* next=henka_realloc(scene->screens,(i+1U)*sizeof(*next));
        if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
        scene->screens=next;next[i]=(sandbox3d_screen_binding){0};next[i].screen=id;next[i].looping=true;
        ++scene->screen_count;
    }
    sandbox3d_screen_binding* screen=&scene->screens[i];
    if(!strcmp(key,"video"))return screen->video[0]?HENKA_ERROR_INVALID_ARGUMENT:copy_path(screen->video,value);
    if(!strcmp(key,"audio"))return screen->audio[0]?HENKA_ERROR_INVALID_ARGUMENT:copy_path(screen->audio,value);
    if(screen->loop_declared||(strcmp(value,"true")&&strcmp(value,"false")))return HENKA_ERROR_INVALID_ARGUMENT;
    screen->looping=!strcmp(value,"true");screen->loop_declared=true;return HENKA_SUCCESS;
}

static henka_result scene_field(sandbox3d_runtime_scene* scene,const char* field,const char* value)
{
    if (!strcmp(field,"path")) return copy_path(scene->path,value);
    const char* billiards_key=NULL;
    const henka_result billiards_result=namespace_key(field,"billiards",&billiards_key);
    if(billiards_result!=HENKA_SUCCESS)return billiards_result;
    if(billiards_key)return scene_billiards_field(scene,billiards_key,value);
    const char* hockey_key=NULL;
    const henka_result hockey_result=namespace_key(field,"air_hockey",&hockey_key);
    if(hockey_result!=HENKA_SUCCESS)return hockey_result;
    if(hockey_key)return scene_air_hockey_field(scene,hockey_key,value);
    const char* foos_key=NULL;
    const henka_result foos_result=namespace_key(field,"foosball",&foos_key);
    if(foos_result!=HENKA_SUCCESS)return foos_result;
    if(foos_key)return scene_foosball_field(scene,foos_key,value);
    const char* screen_key=NULL;
    const henka_result screen_result=namespace_key(field,"screen",&screen_key);
    if(screen_result!=HENKA_SUCCESS)return screen_result;
    if(screen_key)return scene_screen_field(scene,screen_key,value);
    const char* grant_key=NULL;
    const henka_result result=namespace_key(field,"project_state",&grant_key);
    if (result!=HENKA_SUCCESS) return result;
    if (grant_key) return scene_project_grant(scene,grant_key,value);
    const char* door_key=NULL;
    const henka_result door_result=namespace_key(field,"door_state",&door_key);
    if(door_result!=HENKA_SUCCESS)return door_result;
    if(door_key)return scene_door_state(scene,door_key,value);
    const char* hud_key=NULL;
    const henka_result hud_result=namespace_key(field,"hud",&hud_key);
    if (hud_result!=HENKA_SUCCESS) return hud_result;
    if (hud_key) return scene_hud_field(scene,hud_key,value);
    const char* automatic_key=NULL;
    const henka_result automatic_result=namespace_key(field,"automatic_dialogue",&automatic_key);
    if (automatic_result!=HENKA_SUCCESS) return automatic_result;
    if (automatic_key) return scene_automatic_dialogue_field(scene,automatic_key,value);
    const char* event_key=NULL;
    const henka_result event_result=namespace_key(field,"automatic_event",&event_key);
    if(event_result!=HENKA_SUCCESS)return event_result;
    if(event_key)return scene_automatic_event_field(scene,event_key,value);
    const char* clock_key=NULL;
    const henka_result clock_result=namespace_key(field,"clock",&clock_key);
    if(clock_result!=HENKA_SUCCESS)return clock_result;
    if(clock_key)return scene_clock_field(scene,clock_key,value);
    const char* choice_key=NULL;
    const henka_result choice_result=namespace_key(field,"choice",&choice_key);
    if(choice_result!=HENKA_SUCCESS)return choice_result;
    if(choice_key)return scene_choice_field(scene,choice_key,value);
    const char* summary_key=NULL;
    const henka_result summary_result=namespace_key(field,"summary",&summary_key);
    if(summary_result!=HENKA_SUCCESS)return summary_result;
    if(summary_key)return scene_summary_field(scene,summary_key,value);
    return scope_field(scene->scope,field,value);
}

static henka_result route_field(sandbox3d_runtime_route* route,const char* field,const char* value)
{
    bool handled=false;
    const henka_result travel_result=sandbox3d_route_travel_field(&route->travel,field,value,&handled);
    if (handled || travel_result!=HENKA_SUCCESS) return travel_result;
    if(!strcmp(field,"exhaust_profile"))
    {
        const size_t n=strlen(value);
        if(!n||n>=sizeof(route->exhaust_profile_path))return HENKA_ERROR_INVALID_ARGUMENT;
        memcpy(route->exhaust_profile_path,value,n+1U);
        return HENKA_SUCCESS;
    }
    if (!strcmp(field,"source") || !strcmp(field,"destination"))
    {
        if (!token_valid(value)) return HENKA_ERROR_INVALID_ARGUMENT;
        memcpy(!strcmp(field,"source") ? route->source_token : route->destination_token,value,strlen(value)+1U);
        return HENKA_SUCCESS;
    }
    if (!strcmp(field,"exit_id")) return numeric_id(value,UINT64_MAX,&route->exit_id);
    if (!strcmp(field,"spawn_id")) return numeric_id(value,UINT64_MAX,&route->spawn_id);
    if (!strcmp(field,"condition_object")) return numeric_id(value,UINT64_MAX,&route->condition_identity.entity_id);
    if (!strcmp(field,"condition_behavior")) return numeric_id(value,UINT64_MAX,&route->condition_identity.behavior_id);
    if (!strcmp(field,"condition_key"))
    {
        uint64_t key=0U;
        const henka_result result=numeric_id(value,UINT32_MAX,&key);
        if (result==HENKA_SUCCESS) route->condition_key=(uint32_t)key;
        return result;
    }
    const char* required_key=NULL;
    const henka_result required_result=namespace_key(field,"condition_all",&required_key);
    if(required_result!=HENKA_SUCCESS)return required_result;
    if(required_key)
    {
        uint64_t number=0U;
        if(strcmp(value,"true")||numeric_id(required_key,UINT32_MAX,&number)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t i=0;i<route->required_true_count;++i)
            if(route->required_true_keys[i]==(uint32_t)number)return HENKA_ERROR_INVALID_ARGUMENT;
        if(route->required_true_count>=SIZE_MAX/sizeof(*route->required_true_keys))return HENKA_ERROR_LIMIT;
        uint32_t* next=henka_realloc(route->required_true_keys,
            (route->required_true_count+1U)*sizeof(*next));
        if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
        route->required_true_keys=next;
        next[route->required_true_count++]=(uint32_t)number;return HENKA_SUCCESS;
    }
    const char* cutoff_key=NULL;
    const henka_result cutoff_result=namespace_key(field,"cutoff",&cutoff_key);
    if(cutoff_result!=HENKA_SUCCESS)return cutoff_result;
    if(cutoff_key)
    {
        uint64_t target=0U,required=0U;
        if(numeric_id(cutoff_key,UINT32_MAX,&target)!=HENKA_SUCCESS ||
            numeric_id(value,UINT32_MAX,&required)!=HENKA_SUCCESS || target==required)
            return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t i=0U;i<route->cutoff_count;++i)
            if(route->cutoffs[i].target_key==(uint32_t)target)return HENKA_ERROR_INVALID_ARGUMENT;
        if(route->cutoff_count>=SIZE_MAX/sizeof(*route->cutoffs))return HENKA_ERROR_LIMIT;
        sandbox3d_route_cutoff* next=henka_realloc(route->cutoffs,
            (route->cutoff_count+1U)*sizeof(*next));
        if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
        route->cutoffs=next;
        next[route->cutoff_count++]=(sandbox3d_route_cutoff){(uint32_t)target,(uint32_t)required};
        return HENKA_SUCCESS;
    }
    if (!strcmp(field,"condition_bool"))
    {
        if (route->condition_value.type!=HENKA_SCRIPT_STATE_VALUE_NONE ||
            (strcmp(value,"true") && strcmp(value,"false"))) return HENKA_ERROR_INVALID_ARGUMENT;
        route->condition_value=(henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=!strcmp(value,"true")}};
        return HENKA_SUCCESS;
    }
    if (!strcmp(field,"condition_i32"))
    {
        if (route->condition_value.type!=HENKA_SCRIPT_STATE_VALUE_NONE) return HENKA_ERROR_INVALID_ARGUMENT;
        int32_t parsed=0;
        const henka_result result=parse_i32(value,&parsed);
        if (result==HENKA_SUCCESS) route->condition_value=(henka_script_state_value){HENKA_SCRIPT_STATE_VALUE_I32,{.i32=parsed}};
        return result;
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_result inherit_startup_scope(henka_settings* scope,const henka_settings* manifest)
{
    if (henka_settings_get_entry_count(scope)!=0U) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=HENKA_SUCCESS;
    for (size_t i=0U;i<henka_settings_get_entry_count(manifest) && result==HENKA_SUCCESS;++i)
    {
        const char *key=NULL,*value=NULL,*suffix=NULL;
        result=henka_settings_get_entry_at(manifest,i,&key,&value);
        if (result==HENKA_SUCCESS) result=namespace_key(key,"dialogue",&suffix);
        if (result==HENKA_SUCCESS && (suffix || !strcmp(key,"player_mode") ||
            !strcmp(key,"player_controller_id") || !strcmp(key,"player_eye_height")))
            result=scope_field(scope,key,value);
    }
    return result;
}

static henka_result validate_scene_scope(sandbox3d_runtime_scene* scene,const char* root)
{
    henka_result result=sandbox3d_game_authoring_validate_runtime_scope(scene->scope,root,&scene->player_id);
    uint64_t canonical=0U;
    if (result==HENKA_SUCCESS) result=numeric_id(
        henka_settings_get_string(scene->scope,"player_controller_id",""),UINT64_MAX,&canonical);
    if (result==HENKA_SUCCESS && canonical!=scene->player_id) result=HENKA_ERROR_INVALID_ARGUMENT;
    return result;
}

static bool air_hockey_owns_object(const sandbox3d_runtime_scene* scene,henka_scene_document_id id)
{
    if(!scene->air_hockey_declared||!id)return false;
    if(scene->air_hockey.table==id)return true;
    for(size_t i=0;i<SANDBOX3D_AIR_HOCKEY_BODIES;++i)
        if(scene->air_hockey.bodies[i]==id)return true;
    return false;
}

static bool foosball_owns_object(const sandbox3d_runtime_scene* scene,henka_scene_document_id id)
{
    if(!scene->foosball_declared||!id)return false;
    for(size_t i=0;i<SANDBOX3D_FOOS_BINDING_IDS;++i)
        if(sandbox3d_foosball_binding_id(&scene->foosball,i)==id)return true;
    return false;
}

static henka_result validate_project_grant_document(const sandbox3d_runtime_scene* scene,const char* root)
{
    if (!scene->project_grant_count&&!scene->door_state_count&&!scene->billiards_declared&&!scene->air_hockey_declared&&!scene->foosball_declared&&!scene->screen_count) return HENKA_SUCCESS;
    henka_scene_document* document=NULL;
    henka_result result=henka_scene_document_create(&document);
    if (result==HENKA_SUCCESS) result=henka_scene_document_load_file(document,root,scene->path);
    for (size_t i=0U;result==HENKA_SUCCESS && i<scene->project_grant_count;++i)
    {
        const henka_script_project_state_grant* grant=&scene->project_grants[i];
        henka_scene_document_behavior behavior;
        result=henka_scene_document_get_behavior(document,grant->requester.entity_id,grant->requester.behavior_id,&behavior);
        if (result==HENKA_SUCCESS && (!behavior.enabled || behavior.language!=HENKA_SCRIPT_LANGUAGE_LUA))
            result=HENKA_ERROR_INVALID_ARGUMENT;
    }
    for(size_t i=0;result==HENKA_SUCCESS&&i<scene->door_state_count;++i)
    {
        henka_scene_document_object object;
        result=henka_scene_document_get_object(document,scene->door_states[i].door_id,&object);
        if(result==HENKA_SUCCESS&&!object.hinged_door.enabled)result=HENKA_ERROR_INVALID_ARGUMENT;
    }
    if(result==HENKA_SUCCESS && scene->billiards_declared)
    {
        result=sandbox3d_billiards_validate_binding(document,&scene->billiards);
        char key[32];(void)snprintf(key,sizeof key,"dialogue.%llu",(unsigned long long)scene->billiards.table);
        if(result==HENKA_SUCCESS && (scene->billiards.table==scene->player_id ||
            henka_settings_has_key(scene->scope,key)))result=HENKA_ERROR_INVALID_ARGUMENT;
    }
    if(result==HENKA_SUCCESS&&scene->air_hockey_declared)
    {
        result=sandbox3d_air_hockey_validate_binding(document,&scene->air_hockey);
        for(size_t i=0;result==HENKA_SUCCESS&&i<=SANDBOX3D_AIR_HOCKEY_BODIES;++i)
        {
            const henka_scene_document_id id=i?scene->air_hockey.bodies[i-1U]:scene->air_hockey.table;
            char key[32];(void)snprintf(key,sizeof key,"dialogue.%llu",(unsigned long long)id);
            if(id==scene->player_id||henka_settings_has_key(scene->scope,key))
                result=HENKA_ERROR_INVALID_ARGUMENT;
            if(scene->billiards_declared)
            {
                if(scene->billiards.table==id||scene->billiards.surface==id)result=HENKA_ERROR_INVALID_ARGUMENT;
                for(size_t j=0;j<SANDBOX3D_BILLIARDS_BALLS;++j)
                    if(scene->billiards.balls[j]==id)result=HENKA_ERROR_INVALID_ARGUMENT;
                for(size_t j=0;j<SANDBOX3D_BILLIARDS_POCKETS;++j)
                    if(scene->billiards.pockets[j]==id)result=HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    if(result==HENKA_SUCCESS&&scene->foosball_declared)
    {
        result=sandbox3d_foosball_validate_binding(document,&scene->foosball);
        for(size_t i=0;result==HENKA_SUCCESS&&i<SANDBOX3D_FOOS_BINDING_IDS;++i)
        {
            const henka_scene_document_id id=sandbox3d_foosball_binding_id(&scene->foosball,i);
            char key[32];(void)snprintf(key,sizeof key,"dialogue.%llu",(unsigned long long)id);
            if(id==scene->player_id||henka_settings_has_key(scene->scope,key)||air_hockey_owns_object(scene,id))
                result=HENKA_ERROR_INVALID_ARGUMENT;
            if(scene->billiards_declared)
            {
                if(scene->billiards.table==id||scene->billiards.surface==id)result=HENKA_ERROR_INVALID_ARGUMENT;
                for(size_t j=0;j<SANDBOX3D_BILLIARDS_BALLS;++j)
                    if(scene->billiards.balls[j]==id)result=HENKA_ERROR_INVALID_ARGUMENT;
                for(size_t j=0;j<SANDBOX3D_BILLIARDS_POCKETS;++j)
                    if(scene->billiards.pockets[j]==id)result=HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    for(size_t i=0;result==HENKA_SUCCESS&&i<scene->screen_count;++i)
    {
        const sandbox3d_screen_binding* screen=&scene->screens[i];
        const henka_scene_document_id id=screen->screen;
        henka_scene_document_object object={0};
        result=henka_scene_document_get_object(document,id,&object);
        char key[32];(void)snprintf(key,sizeof key,"dialogue.%llu",(unsigned long long)id);
        /* A screen owns an inline render-only panel and its own F action.
         * Never hijack behavior, physics, door, proxy, dialogue or recreation authority. */
        if(result==HENKA_SUCCESS&&(!object.visible||!object.renderer.enabled||
            object.renderer.material_path[0]||object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_NONE||
            object.renderer.base_color_uv_set!=0||!object.interaction.enabled||
            object.interaction.proxy_parent_id||object.behavior_count||object.physics.enabled||
            object.hinged_door.enabled||object.audio.enabled||id==scene->player_id||
            henka_settings_has_key(scene->scope,key)||air_hockey_owns_object(scene,id)||
            foosball_owns_object(scene,id)||!screen->video[0]||
            (screen->audio[0]&&!strcmp(screen->audio,screen->video))))
            result=HENKA_ERROR_INVALID_ARGUMENT;
        if(result==HENKA_SUCCESS&&scene->billiards_declared)
        {
            if(scene->billiards.table==id||scene->billiards.surface==id)result=HENKA_ERROR_INVALID_ARGUMENT;
            for(size_t j=0;j<SANDBOX3D_BILLIARDS_BALLS;++j)
                if(scene->billiards.balls[j]==id)result=HENKA_ERROR_INVALID_ARGUMENT;
            for(size_t j=0;j<SANDBOX3D_BILLIARDS_POCKETS;++j)
                if(scene->billiards.pockets[j]==id)result=HENKA_ERROR_INVALID_ARGUMENT;
        }
        char* resolved=NULL;
        if(result==HENKA_SUCCESS)result=henka_path_resolve_confined_file(root,screen->video,false,&resolved);
        henka_free(resolved);resolved=NULL;
        if(result==HENKA_SUCCESS&&screen->audio[0])
            result=henka_path_resolve_confined_file(root,screen->audio,false,&resolved);
        henka_free(resolved);
        /* A malformed/missing path rejects the declaration before Play.
         * Decoder admission remains lazy and bounded on the F edge. */
        if(result!=HENKA_SUCCESS&&result!=HENKA_ERROR_OUT_OF_MEMORY&&result!=HENKA_ERROR_LIMIT)
            result=HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_scene_document_destroy(document);
    return result;
}

static int compare_hud_fields(const void* a,const void* b)
{
    return strcmp(((const sandbox3d_project_hud_field*)a)->token,((const sandbox3d_project_hud_field*)b)->token);
}

static henka_result validate_hud_fields(sandbox3d_project_routes* routes,bool enabled)
{
    for (size_t i=0U;i<routes->scene_count;++i)
    {
        sandbox3d_runtime_scene* scene=&routes->scenes[i];
        if (scene->hud_count && !enabled) return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0U;j<scene->hud_count;++j)
        {
            const sandbox3d_project_hud_field* field=&scene->hud[j];
            if ((field->edge_notice && field->type!=HENKA_SCRIPT_STATE_VALUE_BOOL) ||
                !field->label || !field->missing || !field->project.entity_id || !field->project.behavior_id || !field->key ||
                (field->type==HENKA_SCRIPT_STATE_VALUE_BOOL &&
                 (!field->when_true || !field->when_false || !strcmp(field->when_true,field->when_false))) ||
                (field->type==HENKA_SCRIPT_STATE_VALUE_I32 && (field->when_true || field->when_false)) ||
                (field->type!=HENKA_SCRIPT_STATE_VALUE_BOOL && field->type!=HENKA_SCRIPT_STATE_VALUE_I32))
                return HENKA_ERROR_INVALID_ARGUMENT;
            bool matched=false;
            for (size_t k=0U;k<routes->scene_count;++k)
            for (size_t l=0U;l<routes->scenes[k].project_grant_count;++l)
            {
                const henka_script_project_state_grant* grant=&routes->scenes[k].project_grants[l];
                if (grant->project.entity_id==field->project.entity_id && grant->project.behavior_id==field->project.behavior_id &&
                    grant->project_key==field->key && grant->type==field->type) matched=true;
            }
            for(size_t k=0;k<routes->scene_count;++k)
            for(size_t l=0;l<routes->scenes[k].door_state_count;++l)
                if(field->type==HENKA_SCRIPT_STATE_VALUE_BOOL&&sandbox3d_door_state_key_matches(
                    &routes->scenes[k].door_states[l],field->project,field->key))matched=true;
            if (!matched) return HENKA_ERROR_INVALID_ARGUMENT;
            for (size_t k=0U;k<j;++k)
                if (scene->hud[k].project.entity_id==field->project.entity_id &&
                    scene->hud[k].project.behavior_id==field->project.behavior_id &&
                    scene->hud[k].key==field->key) return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (scene->hud_count>1U) qsort(scene->hud,scene->hud_count,sizeof(*scene->hud),compare_hud_fields);
    }
    return HENKA_SUCCESS;
}

static henka_result validate_project_state_grants(sandbox3d_project_routes* routes,bool enabled)
{
    bool any=false;
    for(size_t i=0U;i<routes->route_count;++i)
        any=any||routes->routes[i].exhaust_profile_path[0]!='\0';
    for (size_t i=0U;i<routes->scene_count;++i)
    {
        const sandbox3d_runtime_scene* scene=&routes->scenes[i];
        any=any || scene->project_grant_count!=0U || scene->door_state_count!=0U;
        const henka_result validation=henka_script_project_state_validate_grants(scene->project_grants,scene->project_grant_count);
        if (validation!=HENKA_SUCCESS) return validation;
        for (size_t j=0U;j<scene->project_grant_count;++j)
        for (size_t k=0U;k<i;++k)
        for (size_t l=0U;l<routes->scenes[k].project_grant_count;++l)
        {
            const henka_script_project_state_grant *a=&scene->project_grants[j],*b=&routes->scenes[k].project_grants[l];
            if (a->project.entity_id==b->project.entity_id && a->project.behavior_id==b->project.behavior_id &&
                a->project_key==b->project_key && a->type!=b->type) return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    for(size_t i=0;i<routes->scene_count;++i)
    for(size_t j=0;j<routes->scenes[i].door_state_count;++j)
    {
        const sandbox3d_door_state_binding* door=&routes->scenes[i].door_states[j];
        for(size_t k=0;k<routes->scene_count;++k)
        {
            const sandbox3d_runtime_scene* other=&routes->scenes[k];
            if(sandbox3d_door_state_key_matches(door,other->clock_identity,other->clock_key))
                return HENKA_ERROR_INVALID_ARGUMENT;
            for(size_t l=0;l<other->door_state_count;++l)
                if(&other->door_states[l]!=door && sandbox3d_door_state_key_matches(
                    door,other->door_states[l].project,other->door_states[l].key))
                    return HENKA_ERROR_INVALID_ARGUMENT;
            for(size_t l=0;l<other->project_grant_count;++l)
            {
                const henka_script_project_state_grant* grant=&other->project_grants[l];
                if(sandbox3d_door_state_key_matches(door,grant->project,grant->project_key)&&
                    (grant->write||grant->type!=HENKA_SCRIPT_STATE_VALUE_BOOL))
                    return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    if (any!=enabled) return HENKA_ERROR_INVALID_ARGUMENT;
    routes->project_state_enabled=enabled;
    return validate_hud_fields(routes,enabled);
}

static henka_result validate_scene_paths(const char* root,const char* startup,const henka_settings* manifest,
    sandbox3d_project_routes* routes)
{
    sandbox3d_project_scene_catalog* catalog=henka_malloc(sizeof(*catalog));
    if (!catalog) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result result=sandbox3d_project_scene_catalog_build(root,catalog);
    sandbox3d_project_file_identity identities[SANDBOX3D_PROJECT_SCENE_CATALOG_MAX_SCENES];
    routes->startup=SIZE_MAX;
    for (size_t i=0U;result==HENKA_SUCCESS && i<routes->scene_count;++i)
    {
        sandbox3d_runtime_scene* scene=&routes->scenes[i];
        size_t matches=0U;
        for (size_t j=0U;j<catalog->count;++j)
            if (!strcmp(scene->path,catalog->entries[j].relative_path)) ++matches;
        if (matches!=1U) { result=HENKA_ERROR_INVALID_ARGUMENT;break; }
        char* full=NULL;
        result=henka_path_resolve_confined_file(root,scene->path,false,&full);
        if (result==HENKA_SUCCESS) result=sandbox3d_project_path_get_file_identity(full,&identities[i]);
        henka_free(full);
        for (size_t j=0U;result==HENKA_SUCCESS && j<i;++j)
        {
            bool alias=false;
            result=sandbox3d_project_path_equal(scene->path,routes->scenes[j].path,&alias);
            if (result==HENKA_SUCCESS && (alias || (identities[i].volume_id==identities[j].volume_id &&
                identities[i].file_id==identities[j].file_id))) result=HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (result==HENKA_SUCCESS && !strcmp(scene->path,startup))
        {
            if (routes->startup!=SIZE_MAX) result=HENKA_ERROR_INVALID_ARGUMENT;
            else { routes->startup=i;result=inherit_startup_scope(scene->scope,manifest); }
        }
        if (result==HENKA_SUCCESS) result=validate_scene_scope(scene,root);
        if (result==HENKA_SUCCESS) result=validate_project_grant_document(scene,root);
    }
    if (result==HENKA_SUCCESS && routes->startup==SIZE_MAX) result=HENKA_ERROR_INVALID_ARGUMENT;
    henka_free(catalog);
    return result;
}

static bool same_project_key(const henka_script_project_state_grant* grant,
    henka_script_state_identity project,uint32_t key)
{
    return grant->project.entity_id==project.entity_id &&
        grant->project.behavior_id==project.behavior_id && grant->project_key==key;
}
size_t sandbox3d_project_scene_automatic_count(const sandbox3d_runtime_scene* scene)
{
    return scene?scene->automatic_event_count+(scene->automatic_dialogue_declared?1U:0U):0U;
}
const henka_automatic_dialogue_trigger* sandbox3d_project_scene_automatic_at(
    const sandbox3d_runtime_scene* scene,size_t index,const char** graph)
{
    if(graph)*graph=NULL;
    if(!scene)return NULL;
    if(scene->automatic_dialogue_declared)
    {
        if(index==0U)
        {
            if(graph)*graph=scene->automatic_dialogue_graph;
            return &scene->automatic_dialogue;
        }
        --index;
    }
    if(index>=scene->automatic_event_count)return NULL;
    if(graph)*graph=scene->automatic_events[index].graph;
    return &scene->automatic_events[index].trigger;
}

static const henka_script_project_state_grant* automatic_scene_grant(const sandbox3d_runtime_scene* scene,
    const henka_automatic_dialogue_trigger* trigger,uint32_t key)
{
    return henka_script_project_state_find_grant(scene->project_grants,scene->project_grant_count,
        trigger->requester,key);
}
static int compare_automatic_events(const void* a,const void* b)
{
    const uint64_t left=((const sandbox3d_automatic_event*)a)->order;
    const uint64_t right=((const sandbox3d_automatic_event*)b)->order;
    return (left>right)-(left<right);
}
static henka_result validate_clock_declarations(const sandbox3d_project_routes* routes)
{
    for(size_t i=0U;i<routes->scene_count;++i)
    {
        const sandbox3d_runtime_scene* scene=&routes->scenes[i];
        if(!scene->clock_key)continue;
        if(!routes->project_state_enabled || !scene->clock_identity.entity_id || !scene->clock_identity.behavior_id)
            return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t k=0U;k<routes->scene_count;++k)
        {
            const sandbox3d_runtime_scene* other=&routes->scenes[k];
            if(k!=i && other->clock_key==scene->clock_key &&
                other->clock_identity.entity_id==scene->clock_identity.entity_id &&
                other->clock_identity.behavior_id==scene->clock_identity.behavior_id)return HENKA_ERROR_INVALID_ARGUMENT;
            for(size_t j=0U;j<other->project_grant_count;++j)
                if(same_project_key(&other->project_grants[j],scene->clock_identity,scene->clock_key))
                    return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return HENKA_SUCCESS;
}
henka_result sandbox3d_project_routes_validate_clock_state(const sandbox3d_project_routes* routes,
    const henka_script_state_store* state)
{
    if(!routes || !state)return HENKA_ERROR_INVALID_ARGUMENT;
    size_t matched=0U;
    for(size_t i=0U;i<routes->scene_count;++i)
    {
        const sandbox3d_runtime_scene* scene=&routes->scenes[i];
        if(!scene->clock_key)continue;
        uint64_t value=0U;bool present=false;
        const henka_result result=henka_script_state_store_get_host_time_ns(state,scene->clock_identity,scene->clock_key,&value,&present);
        if(result!=HENKA_SUCCESS)return result;
        if(present)++matched;
    }
    return matched==henka_script_state_store_get_host_time_count(state)?HENKA_SUCCESS:HENKA_ERROR_INVALID_STATE;
}

henka_result sandbox3d_project_routes_validate_door_state(const sandbox3d_project_routes* routes,
    const henka_script_state_store* state)
{
    if(!routes||!state)return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<routes->scene_count;++i)
    for(size_t j=0;j<routes->scenes[i].door_state_count;++j)
    {
        const sandbox3d_door_state_binding* b=&routes->scenes[i].door_states[j];
        henka_script_state_value value;bool present;
        const henka_result r=henka_script_state_store_get(state,b->project,b->key,&value,&present);
        if(r!=HENKA_SUCCESS)return r;
        if(present&&value.type!=HENKA_SCRIPT_STATE_VALUE_BOOL)return HENKA_ERROR_INVALID_STATE;
    }
    return HENKA_SUCCESS;
}

static henka_result validate_automatic_dialogues(sandbox3d_project_routes* routes,const char* root)
{
    henka_result result=validate_clock_declarations(routes);
    if(result!=HENKA_SUCCESS)return result;
    for(size_t i=0U;i<routes->scene_count;++i)
    {
        sandbox3d_runtime_scene* scene=&routes->scenes[i];
        if(scene->automatic_event_count>1U)
            qsort(scene->automatic_events,scene->automatic_event_count,sizeof(*scene->automatic_events),compare_automatic_events);
        for(size_t k=0U;k<scene->automatic_event_count;++k)
        {
            sandbox3d_automatic_event* event=&scene->automatic_events[k];
            if(!event->order || (k && event->order==scene->automatic_events[k-1U].order))return HENKA_ERROR_INVALID_ARGUMENT;
            if(event->trigger.after_nanoseconds)
            {
                if(!scene->clock_key)return HENKA_ERROR_INVALID_ARGUMENT;
                event->trigger.clock_identity=scene->clock_identity;event->trigger.clock_key=scene->clock_key;
            }
        }
        const size_t count=sandbox3d_project_scene_automatic_count(scene);
        if(!count)continue;
        henka_scene_document* document=NULL;
        result=henka_scene_document_create(&document);
        if(result==HENKA_SUCCESS)result=henka_scene_document_load_file(document,root,scene->path);
        for(size_t e=0U;result==HENKA_SUCCESS && e<count;++e)
        {
            const char* graph=NULL;
            const henka_automatic_dialogue_trigger* trigger=sandbox3d_project_scene_automatic_at(scene,e,&graph);
            if(!trigger || !routes->project_state_enabled || !trigger->requester.entity_id ||
                !trigger->requester.behavior_id || !trigger->once_key ||
                (trigger->condition_count && !trigger->threshold) ||
                (!trigger->condition_count && (trigger->threshold || !trigger->after_nanoseconds)) ||
                trigger->threshold>trigger->condition_count || trigger->requester.entity_id==scene->player_id ||
                !graph || !*graph){result=HENKA_ERROR_INVALID_ARGUMENT;break;}
            for(size_t previous=0U;previous<e;++previous)
                if(sandbox3d_project_scene_automatic_at(scene,previous,NULL)->requester.entity_id==trigger->requester.entity_id)
                    result=HENKA_ERROR_INVALID_ARGUMENT;
            const henka_script_project_state_grant* once=automatic_scene_grant(scene,trigger,trigger->once_key);
            if(!once || once->type!=HENKA_SCRIPT_STATE_VALUE_BOOL || once->write)
            {result=HENKA_ERROR_INVALID_ARGUMENT;break;}
            for(size_t k=0U;result==HENKA_SUCCESS && k<routes->scene_count;++k)
            {
                const sandbox3d_runtime_scene* other=&routes->scenes[k];
                for(size_t j=0U;j<other->project_grant_count;++j)
                    if(&other->project_grants[j]!=once && same_project_key(&other->project_grants[j],once->project,once->project_key))
                        result=HENKA_ERROR_INVALID_ARGUMENT;
                for(size_t j=0U;j<other->hud_count;++j)
                    if(other->hud[j].project.entity_id==once->project.entity_id &&
                        other->hud[j].project.behavior_id==once->project.behavior_id && other->hud[j].key==once->project_key)
                        result=HENKA_ERROR_INVALID_ARGUMENT;
            }
            for(size_t j=0U;result==HENKA_SUCCESS && j<trigger->condition_count;++j)
            {
                const henka_script_project_state_grant* condition=automatic_scene_grant(scene,trigger,trigger->condition_keys[j]);
                if(!condition || condition->type!=HENKA_SCRIPT_STATE_VALUE_BOOL ||
                    same_project_key(condition,once->project,once->project_key))
                {result=HENKA_ERROR_INVALID_ARGUMENT;break;}
                for(size_t k=0U;k<j;++k)
                    if(same_project_key(automatic_scene_grant(scene,trigger,trigger->condition_keys[k]),
                        condition->project,condition->project_key))result=HENKA_ERROR_INVALID_ARGUMENT;
            }
            char key[32];
            (void)snprintf(key,sizeof(key),"dialogue.%llu",(unsigned long long)trigger->requester.entity_id);
            if(henka_settings_has_key(scene->scope,key))result=HENKA_ERROR_INVALID_ARGUMENT;
            for(size_t j=0U;j<routes->route_count;++j)
                if(routes->routes[j].source==i && routes->routes[j].exit_id==trigger->requester.entity_id)
                    result=HENKA_ERROR_INVALID_ARGUMENT;
            henka_scene_document_object object={0};
            if(result==HENKA_SUCCESS)result=henka_scene_document_get_object(document,trigger->requester.entity_id,&object);
            if(result==HENKA_SUCCESS && object.interaction.enabled)result=HENKA_ERROR_INVALID_ARGUMENT;
            henka_dialogue_asset* asset=NULL;
            if(result==HENKA_SUCCESS)result=henka_dialogue_asset_load_file(root,graph,&asset);
            henka_dialogue_asset_destroy(asset);
        }
        henka_scene_document_destroy(document);
        if(result!=HENKA_SUCCESS)return result;
    }
    return HENKA_SUCCESS;
}

static const henka_script_project_state_grant* choice_grant(const sandbox3d_runtime_scene* scene,
    const sandbox3d_dialogue_choice_rule* rule,uint32_t key,henka_script_state_value_type type)
{
    const henka_script_project_state_grant* grant=henka_script_project_state_find_grant(scene->project_grants,
        scene->project_grant_count,(henka_script_state_identity){rule->target,rule->behavior},key);
    if(!grant || grant->type!=type)return NULL;
    /* The once claim remains internal: no rule can infer or expose it. */
    for(size_t i=0U;i<sandbox3d_project_scene_automatic_count(scene);++i)
    {
        const henka_automatic_dialogue_trigger* trigger=sandbox3d_project_scene_automatic_at(scene,i,NULL);
        const henka_script_project_state_grant* once=automatic_scene_grant(scene,trigger,trigger->once_key);
        if(once && same_project_key(grant,once->project,once->project_key))return NULL;
    }
    return grant;
}
static bool same_grant(const henka_script_project_state_grant* a,const henka_script_project_state_grant* b)
{
    return a && b && same_project_key(a,b->project,b->project_key);
}
static henka_result validate_choice_rule(const sandbox3d_runtime_scene* scene,const sandbox3d_dialogue_choice_rule* rule)
{
    if(!rule->target || !rule->behavior || !rule->graph || !rule->node || !rule->choice ||
        (!rule->bool_count && !rule->int_count && !rule->sum_count) || rule->threshold>rule->bool_count ||
        (rule->sum_count && (!rule->sum_comparison || (rule->fixed_budget==(rule->budget_key!=0U)))) ||
        (!rule->sum_count && (rule->sum_comparison || rule->fixed_budget || rule->budget_key)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0U;i<rule->bool_count;++i)
    {
        const henka_script_project_state_grant* grant=choice_grant(scene,rule,rule->bool_terms[i].key,HENKA_SCRIPT_STATE_VALUE_BOOL);
        if(!grant)return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t j=0U;j<i;++j)
            if(same_grant(grant,choice_grant(scene,rule,rule->bool_terms[j].key,HENKA_SCRIPT_STATE_VALUE_BOOL)))
                return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for(size_t i=0U;i<rule->int_count;++i)
    {
        const henka_script_project_state_grant* grant=choice_grant(scene,rule,rule->int_terms[i].key,HENKA_SCRIPT_STATE_VALUE_I32);
        if(!grant || !rule->int_terms[i].comparison)return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t j=0U;j<i;++j)
            if(same_grant(grant,choice_grant(scene,rule,rule->int_terms[j].key,HENKA_SCRIPT_STATE_VALUE_I32)))
                return HENKA_ERROR_INVALID_ARGUMENT;
    }
    int64_t maximum=0;
    for(size_t i=0U;i<rule->sum_count;++i)
    {
        const henka_script_project_state_grant* grant=choice_grant(scene,rule,rule->sum_terms[i].key,HENKA_SCRIPT_STATE_VALUE_BOOL);
        if(!grant || rule->sum_terms[i].cost<0)return HENKA_ERROR_INVALID_ARGUMENT;
        if(maximum>INT64_MAX-rule->sum_terms[i].cost)return HENKA_ERROR_NUMERIC_RANGE;
        maximum+=rule->sum_terms[i].cost;
        for(size_t j=0U;j<i;++j)
            if(same_grant(grant,choice_grant(scene,rule,rule->sum_terms[j].key,HENKA_SCRIPT_STATE_VALUE_BOOL)))
                return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if(rule->budget_key && !choice_grant(scene,rule,rule->budget_key,HENKA_SCRIPT_STATE_VALUE_I32))
        return HENKA_ERROR_INVALID_ARGUMENT;
    return HENKA_SUCCESS;
}
static const char* choice_graph_path(const sandbox3d_runtime_scene* scene,henka_scene_document_id target)
{
    for(size_t i=0U;i<sandbox3d_project_scene_automatic_count(scene);++i)
    {
        const char* graph=NULL;
        const henka_automatic_dialogue_trigger* trigger=sandbox3d_project_scene_automatic_at(scene,i,&graph);
        if(trigger && trigger->requester.entity_id==target)return graph;
    }
    char key[32];(void)snprintf(key,sizeof(key),"dialogue.%llu",(unsigned long long)target);
    return henka_settings_get_string(scene->scope,key,NULL);
}
static henka_result validate_choice_rules(const sandbox3d_project_routes* routes,const char* root)
{
    for(size_t i=0U;i<routes->scene_count;++i)
    {
        const sandbox3d_runtime_scene* scene=&routes->scenes[i];
        if(scene->choice_rule_count && !routes->project_state_enabled)return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t j=0U;j<scene->choice_rule_count;++j)
        {
            const sandbox3d_dialogue_choice_rule* rule=&scene->choice_rules[j];
            henka_result result=validate_choice_rule(scene,rule);
            if(result!=HENKA_SUCCESS)return result;
            bool processed=false;
            for(size_t k=0U;k<j;++k)if(scene->choice_rules[k].target==rule->target){processed=true;break;}
            if(processed)continue;
            const char* path=choice_graph_path(scene,rule->target);
            if(!path || !*path)return HENKA_ERROR_INVALID_ARGUMENT;
            henka_dialogue_asset* asset=NULL;
            result=henka_dialogue_asset_load_file(root,path,&asset);
            if(result!=HENKA_SUCCESS)return result;
            const henka_dialogue_graph* graph=henka_dialogue_asset_get_graph(asset);
            for(size_t k=j;result==HENKA_SUCCESS && k<scene->choice_rule_count;++k)
            {
                const sandbox3d_dialogue_choice_rule* candidate=&scene->choice_rules[k];
                if(candidate->target!=rule->target)continue;
                bool exists=false;
                if(graph && graph->id==candidate->graph)
                    for(size_t n=0U;n<graph->node_count;++n)
                        if(graph->nodes[n].id==candidate->node)
                            for(size_t c=0U;c<graph->nodes[n].choice_count;++c)
                                if(graph->nodes[n].choices[c].id==candidate->choice)exists=true;
                if(!exists)result=HENKA_ERROR_INVALID_ARGUMENT;
            }
            henka_dialogue_asset_destroy(asset);
            if(result!=HENKA_SUCCESS)return result;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result validate_summaries(sandbox3d_project_routes* routes)
{
    for(size_t i=0U;i<routes->scene_count;++i)
    {
        sandbox3d_runtime_scene* scene=&routes->scenes[i];
        for(size_t j=0U;j<scene->summary_count;++j)
        {
            sandbox3d_dialogue_summary* summary=&scene->summaries[j];
            if(!summary->title || !summary->total_label || !summary->budget_label || !summary->format_declared ||
                !strcmp(summary->total_label,summary->budget_label))return HENKA_ERROR_INVALID_ARGUMENT;
            for(size_t k=0U;k<scene->choice_rule_count;++k)
            {
                const sandbox3d_dialogue_choice_rule* rule=&scene->choice_rules[k];
                if(rule->target==summary->target && rule->node==summary->node && rule->choice==summary->choice)
                {summary->rule_index=k;break;}
            }
            if(summary->rule_index==SIZE_MAX)return HENKA_ERROR_INVALID_ARGUMENT;
            const sandbox3d_dialogue_choice_rule* rule=&scene->choice_rules[summary->rule_index];
            if(!rule->sum_count || rule->sum_count!=summary->label_count)return HENKA_ERROR_INVALID_ARGUMENT;
            /* Reorder labels to the validated authoritative sum-term ordering.
             * Definitions contain labels only; the rule owns every amount. */
            for(size_t k=0U;k<rule->sum_count;++k)
            {
                size_t match=k;
                while(match<summary->label_count && summary->labels[match].key!=rule->sum_terms[k].key)++match;
                if(match==summary->label_count)return HENKA_ERROR_INVALID_ARGUMENT;
                const sandbox3d_dialogue_summary_label tmp=summary->labels[k];
                summary->labels[k]=summary->labels[match];summary->labels[match]=tmp;
                if(!summary->labels[k].label || !strcmp(summary->labels[k].label,summary->total_label) ||
                    !strcmp(summary->labels[k].label,summary->budget_label))return HENKA_ERROR_INVALID_ARGUMENT;
                for(size_t n=0U;n<k;++n)
                    if(!strcmp(summary->labels[n].label,summary->labels[k].label))return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    }
    return HENKA_SUCCESS;
}

const sandbox3d_dialogue_summary* sandbox3d_project_scene_find_summary(const sandbox3d_runtime_scene* scene,
    henka_scene_document_id target,henka_dialogue_id graph,henka_dialogue_id node)
{
    if(!scene)return NULL;
    for(size_t i=0U;i<scene->summary_count;++i)
    {
        const sandbox3d_dialogue_summary* summary=&scene->summaries[i];
        if(summary->target==target && summary->node==node && summary->rule_index<scene->choice_rule_count &&
            scene->choice_rules[summary->rule_index].graph==graph)return summary;
    }
    return NULL;
}

bool sandbox3d_project_scene_has_choice_rules(const sandbox3d_runtime_scene* scene,henka_scene_document_id target)
{
    if(!scene)return false;
    for(size_t i=0U;i<scene->choice_rule_count;++i)if(scene->choice_rules[i].target==target)return true;
    return false;
}
static henka_result choice_read(const sandbox3d_runtime_scene* scene,const henka_script_state_store* state,
    const sandbox3d_dialogue_choice_rule* rule,uint32_t key,henka_script_state_value_type type,
    henka_script_state_value* value,bool* present)
{
    return henka_script_project_state_read_grant(state,choice_grant(scene,rule,key,type),type,value,present);
}
henka_result sandbox3d_project_dialogue_evaluate_sum(const sandbox3d_runtime_scene* scene,
    const henka_script_state_store* state,const sandbox3d_dialogue_choice_rule* rule,
    bool* selected,size_t selected_count,sandbox3d_dialogue_sum* out_sum)
{
    if(!out_sum)return HENKA_ERROR_INVALID_ARGUMENT;
    *out_sum=(sandbox3d_dialogue_sum){0};
    if(!scene || !state || !rule || !rule->sum_count || (selected && selected_count<rule->sum_count))
        return HENKA_ERROR_INVALID_ARGUMENT;
    int64_t sum=0,budget=rule->budget;
    bool present=false,budget_present=rule->fixed_budget;
    henka_script_state_value value={0};
    henka_result result=HENKA_SUCCESS;
    for(size_t i=0U;result==HENKA_SUCCESS && i<rule->sum_count;++i)
    {
        result=choice_read(scene,state,rule,rule->sum_terms[i].key,HENKA_SCRIPT_STATE_VALUE_BOOL,&value,&present);
        const bool included=result==HENKA_SUCCESS && present && value.as.boolean;
        if(selected)selected[i]=included;
        if(included)
        {
            if(rule->sum_terms[i].cost<0 || sum>INT64_MAX-rule->sum_terms[i].cost)
                result=HENKA_ERROR_NUMERIC_RANGE;
            else sum+=rule->sum_terms[i].cost;
        }
    }
    if(result==HENKA_SUCCESS && rule->budget_key)
    {
        result=choice_read(scene,state,rule,rule->budget_key,HENKA_SCRIPT_STATE_VALUE_I32,&value,&present);
        budget_present=result==HENKA_SUCCESS && present;
        if(budget_present)budget=value.as.i32;
    }
    if(result==HENKA_SUCCESS)*out_sum=(sandbox3d_dialogue_sum){sum,budget,budget_present};
    return result;
}

henka_result sandbox3d_project_scene_choice_available(const sandbox3d_runtime_scene* scene,
    const henka_script_state_store* state,henka_scene_document_id target,
    henka_dialogue_id graph,henka_dialogue_id node,henka_dialogue_id choice,bool* available)
{
    if(!available)return HENKA_ERROR_INVALID_ARGUMENT;
    *available=false;
    if(!scene || !target || !graph || !node || !choice)return HENKA_ERROR_INVALID_ARGUMENT;
    const sandbox3d_dialogue_choice_rule* rule=NULL;
    for(size_t i=0U;i<scene->choice_rule_count;++i)
    {
        const sandbox3d_dialogue_choice_rule* candidate=&scene->choice_rules[i];
        if(candidate->target==target && candidate->graph!=graph)return HENKA_ERROR_INVALID_ARGUMENT;
        if(candidate->target==target && candidate->node==node && candidate->choice==choice){rule=candidate;break;}
    }
    if(!rule){*available=true;return HENKA_SUCCESS;}
    size_t matched=0U;
    bool checks=true,present=false;
    henka_script_state_value value={0};
    henka_result result=HENKA_SUCCESS;
    for(size_t i=0U;result==HENKA_SUCCESS && i<rule->bool_count;++i)
    {
        result=choice_read(scene,state,rule,rule->bool_terms[i].key,HENKA_SCRIPT_STATE_VALUE_BOOL,&value,&present);
        if(result==HENKA_SUCCESS && (present&&value.as.boolean)==rule->bool_terms[i].expected)++matched;
    }
    checks=matched>=(rule->threshold?rule->threshold:rule->bool_count);
    for(size_t i=0U;result==HENKA_SUCCESS && i<rule->int_count;++i)
    {
        result=choice_read(scene,state,rule,rule->int_terms[i].key,HENKA_SCRIPT_STATE_VALUE_I32,&value,&present);
        if(result==HENKA_SUCCESS && (!present || !choice_compare(value.as.i32,rule->int_terms[i].comparison,rule->int_terms[i].literal)))
            checks=false;
    }
    if(result==HENKA_SUCCESS && rule->sum_count)
    {
        sandbox3d_dialogue_sum sum={0};
        result=sandbox3d_project_dialogue_evaluate_sum(scene,state,rule,NULL,0U,&sum);
        if(result==HENKA_SUCCESS && (!sum.budget_present || !choice_compare(sum.total,rule->sum_comparison,sum.budget)))
            checks=false;
    }
    *available=result==HENKA_SUCCESS && checks;
    return result;
}

static henka_result validate_required_route_state(const sandbox3d_runtime_route* route,
    const sandbox3d_runtime_scene* source,bool project_enabled)
{
    if(!route||!source)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=sandbox3d_route_travel_validate_condition(&route->travel,project_enabled,
        source->project_grants,source->project_grant_count,route->condition_identity,route->condition_key,
        route->condition_value.type);
    if(result!=HENKA_SUCCESS||!route->required_true_count)return result;
    if(!route->travel.project_condition||!route->required_true_keys)return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_script_project_state_grant* primary=henka_script_project_state_find_grant(
        source->project_grants,source->project_grant_count,route->condition_identity,route->condition_key);
    if(!primary)return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<route->required_true_count;++i)
    {
        const henka_script_project_state_grant* grant=henka_script_project_state_find_grant(
            source->project_grants,source->project_grant_count,route->condition_identity,route->required_true_keys[i]);
        if(!grant||grant->type!=HENKA_SCRIPT_STATE_VALUE_BOOL||
            same_project_key(primary,grant->project,grant->project_key))return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t j=0;j<i;++j)
        {
            const henka_script_project_state_grant* earlier=henka_script_project_state_find_grant(
                source->project_grants,source->project_grant_count,route->condition_identity,route->required_true_keys[j]);
            if(!earlier||same_project_key(earlier,grant->project,grant->project_key))return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_project_route_project_allowed(const sandbox3d_runtime_route* route,
    const sandbox3d_runtime_scene* source,bool project_enabled,
    const henka_script_state_store* state,bool* allowed)
{
    if(!allowed)return HENKA_ERROR_INVALID_ARGUMENT;
    *allowed=false;
    if(!route||!source||!state||!route->travel.project_condition)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=validate_required_route_state(route,source,project_enabled);
    if(result!=HENKA_SUCCESS)return result;
    bool primary=false;
    result=sandbox3d_route_travel_project_condition(&route->travel,project_enabled,
        source->project_grants,source->project_grant_count,state,route->condition_identity,
        route->condition_key,route->condition_value,&primary);
    if(result!=HENKA_SUCCESS||!primary)return result;
    for(size_t i=0;i<route->required_true_count;++i)
    {
        const henka_script_project_state_grant* grant=henka_script_project_state_find_grant(
            source->project_grants,source->project_grant_count,route->condition_identity,route->required_true_keys[i]);
        henka_script_state_value actual={0};bool present=false;
        result=henka_script_project_state_read_grant(state,grant,HENKA_SCRIPT_STATE_VALUE_BOOL,&actual,&present);
        if(result!=HENKA_SUCCESS||!present||!actual.as.boolean)return result;
    }
    *allowed=true;return HENKA_SUCCESS;
}

static const henka_script_project_state_grant* cutoff_grant(
    const sandbox3d_runtime_route* route,const sandbox3d_runtime_scene* source,uint32_t key)
{
    return henka_script_project_state_find_grant(source->project_grants,source->project_grant_count,
        route->condition_identity,key);
}

static henka_result validate_cutoff_pair(const sandbox3d_runtime_route* route,
    const sandbox3d_runtime_scene* source,const sandbox3d_route_cutoff* cutoff)
{
    if(!route->travel.project_condition||!cutoff||!cutoff->target_key||!cutoff->required_key)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_script_project_state_grant* target=cutoff_grant(route,source,cutoff->target_key);
    const henka_script_project_state_grant* required=cutoff_grant(route,source,cutoff->required_key);
    const henka_script_project_state_grant* primary=cutoff_grant(route,source,route->condition_key);
    if(!target||!required||!primary||target->write||target->type!=HENKA_SCRIPT_STATE_VALUE_BOOL||
        required->type!=HENKA_SCRIPT_STATE_VALUE_BOOL||
        same_project_key(target,required->project,required->project_key)||
        same_project_key(target,primary->project,primary->project_key))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0U;i<route->required_true_count;++i)
    {
        const henka_script_project_state_grant* condition=cutoff_grant(route,source,route->required_true_keys[i]);
        if(!condition||same_project_key(target,condition->project,condition->project_key))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_project_route_apply_cutoffs(const sandbox3d_runtime_route* route,
    const sandbox3d_runtime_scene* source,henka_script_state_store* state)
{
    if(!route||!source||!state)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!route->cutoff_count)return HENKA_SUCCESS;
    if(!route->cutoffs)return HENKA_ERROR_INVALID_ARGUMENT;
    bool allowed=false;
    henka_result result=sandbox3d_project_route_project_allowed(route,source,true,state,&allowed);
    if(result!=HENKA_SUCCESS)return result;
    if(!allowed)return HENKA_ERROR_INVALID_STATE;
    henka_script_state_store* staged=NULL;
    result=henka_script_state_store_clone(state,&staged);
    for(size_t i=0U;result==HENKA_SUCCESS&&i<route->cutoff_count;++i)
    {
        const sandbox3d_route_cutoff* cutoff=&route->cutoffs[i];
        result=validate_cutoff_pair(route,source,cutoff);
        if(result!=HENKA_SUCCESS)break;
        const henka_script_project_state_grant* target=cutoff_grant(route,source,cutoff->target_key);
        const henka_script_project_state_grant* required=cutoff_grant(route,source,cutoff->required_key);
        henka_script_state_value observed={0},prior={0};bool found=false,committed=false;
        result=henka_script_project_state_read_grant(state,required,HENKA_SCRIPT_STATE_VALUE_BOOL,&observed,&found);
        if(result==HENKA_SUCCESS)
            result=henka_script_project_state_read_grant(state,target,HENKA_SCRIPT_STATE_VALUE_BOOL,&prior,&committed);
        if(result==HENKA_SUCCESS&&!committed)
        {
            henka_script_state_value locked={HENKA_SCRIPT_STATE_VALUE_BOOL,{.boolean=!found||!observed.as.boolean}};
            result=henka_script_state_store_set(staged,target->project,target->project_key,locked);
        }
    }
    if(result==HENKA_SUCCESS)result=henka_script_state_store_commit_candidate(state,staged);
    henka_script_state_store_destroy(staged);
    return result;
}

/* The target is native-owned, never an ordinary writer, clock, door or
 * dialogue-once alias. Different narrative cutoffs must own independent
 * target identities; a target cannot recursively become another clue. */
static henka_result validate_route_cutoffs(const sandbox3d_project_routes* routes)
{
    for(size_t i=0U;i<routes->route_count;++i)
    {
        const sandbox3d_runtime_route* route=&routes->routes[i];
        const sandbox3d_runtime_scene* source=&routes->scenes[route->source];
        for(size_t j=0U;j<route->cutoff_count;++j)
        {
            const sandbox3d_route_cutoff* cutoff=&route->cutoffs[j];
            henka_result result=validate_cutoff_pair(route,source,cutoff);
            if(result!=HENKA_SUCCESS)return result;
            const henka_script_project_state_grant* target=cutoff_grant(route,source,cutoff->target_key);
            const henka_script_project_state_grant* clue=cutoff_grant(route,source,cutoff->required_key);
            for(size_t k=0U;k<routes->scene_count;++k)
            {
                const sandbox3d_runtime_scene* scene=&routes->scenes[k];
                if(same_project_key(target,scene->clock_identity,scene->clock_key))return HENKA_ERROR_INVALID_ARGUMENT;
                for(size_t l=0U;l<scene->project_grant_count;++l)
                {
                    const henka_script_project_state_grant* grant=&scene->project_grants[l];
                    if(same_project_key(target,grant->project,grant->project_key)&&grant->write)
                        return HENKA_ERROR_INVALID_ARGUMENT;
                }
                for(size_t l=0U;l<scene->door_state_count;++l)
                    if(sandbox3d_door_state_key_matches(&scene->door_states[l],target->project,target->project_key))
                        return HENKA_ERROR_INVALID_ARGUMENT;
                for(size_t l=0U;l<sandbox3d_project_scene_automatic_count(scene);++l)
                {
                    const henka_automatic_dialogue_trigger* trigger=sandbox3d_project_scene_automatic_at(scene,l,NULL);
                    const henka_script_project_state_grant* once=automatic_scene_grant(scene,trigger,trigger->once_key);
                    if(once&&same_project_key(target,once->project,once->project_key))
                        return HENKA_ERROR_INVALID_ARGUMENT;
                }
                for(size_t l=0U;l<scene->hud_count;++l)
                    if(same_project_key(target,scene->hud[l].project,scene->hud[l].key))
                        return HENKA_ERROR_INVALID_ARGUMENT;
            }
            for(size_t k=0U;k<routes->route_count;++k)
            {
                const sandbox3d_runtime_route* other=&routes->routes[k];
                const sandbox3d_runtime_scene* other_source=&routes->scenes[other->source];
                for(size_t l=0U;l<other->cutoff_count;++l)
                {
                    if(i==k&&j==l)continue;
                    const henka_script_project_state_grant* other_target=cutoff_grant(other,other_source,other->cutoffs[l].target_key);
                    const henka_script_project_state_grant* other_clue=cutoff_grant(other,other_source,other->cutoffs[l].required_key);
                    if(!other_target||!other_clue||
                        same_project_key(target,other_target->project,other_target->project_key)||
                        same_project_key(target,other_clue->project,other_clue->project_key)||
                        same_project_key(clue,other_target->project,other_target->project_key))
                        return HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
        }
    }
    return HENKA_SUCCESS;
}

static henka_result validate_routes(sandbox3d_project_routes* routes,const char* root)
{
    for (size_t i=0U;i<routes->route_count;++i)
    {
        sandbox3d_runtime_route* route=&routes->routes[i];
        route->source=find_token(routes,route->source_token);
        route->destination=find_token(routes,route->destination_token);
        if (route->source==SIZE_MAX || route->destination==SIZE_MAX || route->source==route->destination ||
            !route->exit_id || !route->spawn_id || !route->condition_identity.entity_id ||
            !route->condition_identity.behavior_id || !route->condition_key ||
            route->condition_value.type==HENKA_SCRIPT_STATE_VALUE_NONE ||
            route->spawn_id!=routes->scenes[route->destination].player_id)
            return HENKA_ERROR_INVALID_ARGUMENT;
        const sandbox3d_runtime_scene* source=&routes->scenes[route->source];
        if((source->billiards_declared&&source->billiards.table==route->exit_id)||
            (air_hockey_owns_object(source,route->exit_id)||foosball_owns_object(source,route->exit_id)||sandbox3d_project_scene_find_screen(source,route->exit_id)))return HENKA_ERROR_INVALID_ARGUMENT;
        henka_result result=validate_required_route_state(route,source,routes->project_state_enabled);
        if(result!=HENKA_SUCCESS)return result;
        henka_camera_path* path=NULL;
        result=sandbox3d_route_travel_compile(&route->travel,&path);
        henka_camera_path_destroy(path);
        if(result!=HENKA_SUCCESS)return result;
        if(route->exhaust_profile_path[0])
        {
            double duration=0;
            if(!routes->project_state_enabled||!route->travel.rig_root)return HENKA_ERROR_INVALID_ARGUMENT;
            result=sandbox3d_route_travel_entry_duration(&route->travel,&duration);
            if(result==HENKA_SUCCESS)
                result=route_exhaust_profile_load(root,route->exhaust_profile_path,duration,&route->exhaust);
            if(result!=HENKA_SUCCESS)return result;
        }
        for (size_t j=0U;j<i;++j)
            if (routes->routes[j].source==route->source && routes->routes[j].exit_id==route->exit_id)
                return HENKA_ERROR_INVALID_ARGUMENT;
        char key[32];
        (void)snprintf(key,sizeof(key),"dialogue.%llu",(unsigned long long)route->exit_id);
        if (henka_settings_has_key(routes->scenes[route->source].scope,key)) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    /* Every declared runtime scene is reachable through explicit authored
     * edges; final scenes may have no outgoing edge. No automatic traversal. */
    bool reached[SANDBOX3D_PROJECT_SCENE_CATALOG_MAX_SCENES]={false};
    reached[routes->startup]=true;
    for (size_t pass=0U;pass<routes->scene_count;++pass)
    {
        bool changed=false;
        for (size_t i=0U;i<routes->route_count;++i)
            if (reached[routes->routes[i].source] && !reached[routes->routes[i].destination])
            { reached[routes->routes[i].destination]=true;changed=true; }
        if (!changed) break;
    }
    for (size_t i=0U;i<routes->scene_count;++i) if (!reached[i]) return HENKA_ERROR_INVALID_ARGUMENT;
    return HENKA_SUCCESS;
}

static bool same_exhaust_identity(const thermal_binding* a,const thermal_binding* b)
{
    return a->identity.entity_id==b->identity.entity_id&&a->identity.behavior_id==b->identity.behavior_id&&a->key==b->key;
}
static bool same_exhaust_vehicle(const route_exhaust_profile* a,const route_exhaust_profile* b)
{
    const vehicle_exhaust_desc* x=&a->config.vehicle,*y=&b->config.vehicle;
    return a->thermal.initial_wall_c==b->thermal.initial_wall_c&&
        a->parked_air.temperature_c==b->parked_air.temperature_c&&
        a->parked_air.pressure_pa==b->parked_air.pressure_pa&&
        a->parked_air.relative_humidity==b->parked_air.relative_humidity&&
        x->mass_kg==y->mass_kg&&x->rolling_resistance==y->rolling_resistance&&x->drag_area_m2==y->drag_area_m2&&
        x->tire_radius_m==y->tire_radius_m&&x->final_drive==y->final_drive&&x->drivetrain_efficiency==y->drivetrain_efficiency&&
        x->idle_rpm==y->idle_rpm&&x->max_rpm==y->max_rpm&&x->displacement_m3==y->displacement_m3&&
        x->volumetric_efficiency==y->volumetric_efficiency&&x->idle_manifold_pa==y->idle_manifold_pa&&
        x->max_brake_mean_effective_pressure_pa==y->max_brake_mean_effective_pressure_pa&&
        x->air_fuel_ratio==y->air_fuel_ratio&&x->fuel_water_yield==y->fuel_water_yield&&
        x->gas_idle_c==y->gas_idle_c&&x->gas_full_load_c==y->gas_full_load_c&&
        x->wall_heat_capacity_j_k==y->wall_heat_capacity_j_k&&
        x->wall_ambient_conductance_w_k==y->wall_ambient_conductance_w_k&&
        x->gas_wall_effectiveness==y->gas_wall_effectiveness&&x->outlet_area_m2==y->outlet_area_m2;
}
static henka_result validate_exhaust_catalog(sandbox3d_project_routes* routes)
{
    size_t count=0;
    for(size_t i=0;i<routes->route_count;++i)if(routes->routes[i].exhaust)++count;
    if(!count)return HENKA_SUCCESS;
    if(count>SIZE_MAX/sizeof(*routes->exhaust_vehicles))return HENKA_ERROR_LIMIT;
    routes->exhaust_vehicles=henka_calloc(count,sizeof(*routes->exhaust_vehicles));
    if(!routes->exhaust_vehicles)return HENKA_ERROR_OUT_OF_MEMORY;
    for(size_t i=0;i<routes->route_count;++i)
    {
        const route_exhaust_profile* profile=routes->routes[i].exhaust;
        if(!profile)continue;
        const thermal_binding* b=&profile->thermal;
        for(size_t j=0;j<routes->scene_count;++j)
        {
            const sandbox3d_runtime_scene* scene=&routes->scenes[j];
            if(scene->clock_key==b->key&&scene->clock_identity.entity_id==b->identity.entity_id&&
                scene->clock_identity.behavior_id==b->identity.behavior_id)return HENKA_ERROR_INVALID_ARGUMENT;
            for(size_t k=0;k<scene->project_grant_count;++k)
                if(same_project_key(&scene->project_grants[k],b->identity,b->key))return HENKA_ERROR_INVALID_ARGUMENT;
            for(size_t k=0;k<scene->door_state_count;++k)
                if(sandbox3d_door_state_key_matches(&scene->door_states[k],b->identity,b->key))return HENKA_ERROR_INVALID_ARGUMENT;
        }
        bool found=false;
        for(size_t j=0;j<routes->exhaust_vehicle_count;++j)
            if(same_exhaust_identity(&routes->exhaust_vehicles[j]->thermal,b))
            {
                if(!same_exhaust_vehicle(routes->exhaust_vehicles[j],profile))return HENKA_ERROR_INVALID_ARGUMENT;
                found=true;break;
            }
        if(!found)routes->exhaust_vehicles[routes->exhaust_vehicle_count++]=profile;
    }
    return HENKA_SUCCESS;
}

henka_result sandbox3d_project_routes_validate_exhaust_state(const sandbox3d_project_routes* routes,
    const henka_script_state_store* store)
{
    if(!routes||!store)return HENKA_ERROR_INVALID_ARGUMENT;
    size_t matched=0;
    for(size_t i=0;i<routes->exhaust_vehicle_count;++i)
    {
        const thermal_binding* binding=&routes->exhaust_vehicles[i]->thermal;
        double value=0;bool present=false;
        const henka_result result=henka_script_state_store_get_host_float64(store,binding->identity,binding->key,&value,&present);
        if(result!=HENKA_SUCCESS)return result;
        if(present)
        {
            if(!isfinite(value)||value< -50||value>700)return HENKA_ERROR_INVALID_STATE;
            ++matched;
        }
    }
    return matched==henka_script_state_store_get_host_float64_count(store)?HENKA_SUCCESS:HENKA_ERROR_INVALID_STATE;
}

henka_result sandbox3d_project_routes_load(const char* root,const henka_settings* manifest,
    const char* startup,sandbox3d_project_routes** out)
{
    if (!out || *out || !root || !*root || !manifest || !startup || !*startup)
        return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_project_routes* routes=NULL;
    henka_result result=HENKA_SUCCESS;
    bool project_enabled=false;
    for (size_t i=0U;i<henka_settings_get_entry_count(manifest) && result==HENKA_SUCCESS;++i)
    {
        const char *key=NULL,*value=NULL,*scene_suffix=NULL,*route_suffix=NULL,*field=NULL;
        result=henka_settings_get_entry_at(manifest,i,&key,&value);
        if (result!=HENKA_SUCCESS) break;
        if (!strcmp(key,"project_state_enabled"))
        {
            if (strcmp(value,"true")) { result=HENKA_ERROR_INVALID_ARGUMENT;break; }
            project_enabled=true;continue;
        }
        const char* malformed_project=NULL;
        result=namespace_key(key,"project_state_enabled",&malformed_project);
        if (result!=HENKA_SUCCESS || malformed_project) { result=HENKA_ERROR_INVALID_ARGUMENT;break; }
        result=namespace_key(key,"project_state",&malformed_project);
        if (result!=HENKA_SUCCESS || malformed_project) { result=HENKA_ERROR_INVALID_ARGUMENT;break; }
        if (result==HENKA_SUCCESS) result=namespace_key(key,"runtime_scene",&scene_suffix);
        if (result==HENKA_SUCCESS) result=namespace_key(key,"runtime_route",&route_suffix);
        if (result!=HENKA_SUCCESS || (!scene_suffix && !route_suffix)) continue;
        if (!routes)
        {
            routes=henka_calloc(1U,sizeof(*routes));
            if (!routes) { result=HENKA_ERROR_OUT_OF_MEMORY;break; }
        }
        char token[SANDBOX3D_ROUTE_TOKEN_BYTES];
        result=split_record(scene_suffix ? scene_suffix : route_suffix,token,&field);
        if (result!=HENKA_SUCCESS) break;
        if (scene_suffix)
        {
            sandbox3d_runtime_scene* scene=NULL;
            result=scene_record(routes,token,&scene);
            if (result==HENKA_SUCCESS) result=scene_field(scene,field,value);
        }
        else
        {
            sandbox3d_runtime_route* route=NULL;
            result=route_record(routes,token,&route);
            if (result==HENKA_SUCCESS) result=route_field(route,field,value);
        }
    }
    if (result==HENKA_SUCCESS && routes)
    {
        /* An explicitly admitted one-scene project State domain needs no
         * invented exit. Legacy route catalogs and multi-scene catalogs
         * still require authored edges and exact startup reachability. */
        if (!routes->scene_count || (!routes->route_count &&
            (!project_enabled || routes->scene_count!=1U))) result=HENKA_ERROR_INVALID_ARGUMENT;
        if (result==HENKA_SUCCESS) result=validate_project_state_grants(routes,project_enabled);
        if (result==HENKA_SUCCESS) result=validate_scene_paths(root,startup,manifest,routes);
        if (result==HENKA_SUCCESS) result=validate_routes(routes,root);
        if (result==HENKA_SUCCESS) result=validate_exhaust_catalog(routes);
        if (result==HENKA_SUCCESS) result=validate_automatic_dialogues(routes,root);
        if (result==HENKA_SUCCESS) result=validate_route_cutoffs(routes);
        for(size_t i=0U;result==HENKA_SUCCESS && i<routes->route_count;++i)
        {
            const sandbox3d_runtime_route* route=&routes->routes[i];
            if(!route->travel.project_condition)continue;
            const sandbox3d_runtime_scene* source=&routes->scenes[route->source];
            for(size_t j=0U;j<sandbox3d_project_scene_automatic_count(source);++j)
            {
                const henka_automatic_dialogue_trigger* trigger=sandbox3d_project_scene_automatic_at(source,j,NULL);
                if(route->condition_identity.entity_id==trigger->requester.entity_id &&
                    route->condition_identity.behavior_id==trigger->requester.behavior_id &&
                    route->condition_key==trigger->once_key)result=HENKA_ERROR_INVALID_ARGUMENT;
                /* An automatic once record is host-owned and must never be
                 * substituted for a required state, even via a grant alias. */
                const henka_script_project_state_grant* once=automatic_scene_grant(source,trigger,trigger->once_key);
                for(size_t k=0;k<route->required_true_count&&result==HENKA_SUCCESS;++k)
                {
                    const henka_script_project_state_grant* grant=henka_script_project_state_find_grant(
                        source->project_grants,source->project_grant_count,route->condition_identity,route->required_true_keys[k]);
                    if(once&&grant&&same_project_key(grant,once->project,once->project_key))result=HENKA_ERROR_INVALID_ARGUMENT;
                }
            }
        }
        if (result==HENKA_SUCCESS) result=validate_choice_rules(routes,root);
        if (result==HENKA_SUCCESS) result=validate_summaries(routes);
    }
    if (result==HENKA_SUCCESS && project_enabled && !routes) result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS) *out=routes;
    else sandbox3d_project_routes_destroy(routes);
    return result;
}

void sandbox3d_project_routes_destroy(sandbox3d_project_routes* routes)
{
    if (!routes) return;
    for (size_t i=0U;i<routes->scene_count;++i)
    {
        henka_settings_destroy(routes->scenes[i].scope);
        henka_free(routes->scenes[i].project_grants);
        henka_free(routes->scenes[i].door_states);
        henka_free(routes->scenes[i].screens);
        for (size_t j=0U;j<routes->scenes[i].hud_count;++j)
        {
            sandbox3d_project_hud_field* field=&routes->scenes[i].hud[j];
            henka_free(field->label);henka_free(field->missing);
            henka_free(field->when_true);henka_free(field->when_false);
        }
        henka_free(routes->scenes[i].hud);
        henka_free(routes->scenes[i].automatic_dialogue_keys);
        for(size_t j=0U;j<routes->scenes[i].automatic_event_count;++j)
            henka_free(routes->scenes[i].automatic_events[j].keys);
        henka_free(routes->scenes[i].automatic_events);
        for(size_t j=0U;j<routes->scenes[i].choice_rule_count;++j)
        {
            henka_free(routes->scenes[i].choice_rules[j].bool_terms);
            henka_free(routes->scenes[i].choice_rules[j].int_terms);
            henka_free(routes->scenes[i].choice_rules[j].sum_terms);
        }
        henka_free(routes->scenes[i].choice_rules);
        for(size_t j=0U;j<routes->scenes[i].summary_count;++j)
        {
            sandbox3d_dialogue_summary* summary=&routes->scenes[i].summaries[j];
            henka_free(summary->title);henka_free(summary->total_label);henka_free(summary->budget_label);henka_free(summary->prefix);
            for(size_t k=0U;k<summary->label_count;++k)henka_free(summary->labels[k].label);
            henka_free(summary->labels);
        }
        henka_free(routes->scenes[i].summaries);
    }
    for(size_t i=0U;i<routes->route_count;++i)
    {
        henka_free(routes->routes[i].required_true_keys);
        henka_free(routes->routes[i].cutoffs);
        route_exhaust_profile_destroy(routes->routes[i].exhaust);
        sandbox3d_route_travel_dispose(&routes->routes[i].travel);
    }
    henka_free(routes->exhaust_vehicles);
    henka_free(routes->scenes);henka_free(routes->routes);henka_free(routes);
}

const sandbox3d_runtime_scene* sandbox3d_project_routes_find_scene(const sandbox3d_project_routes* routes,
    const char* path)
{
    if (!routes || !path) return NULL;
    for (size_t i=0U;i<routes->scene_count;++i)
        if (!strcmp(routes->scenes[i].path,path)) return &routes->scenes[i];
    return NULL;
}

const sandbox3d_runtime_route* sandbox3d_project_routes_find_exit(const sandbox3d_project_routes* routes,
    const sandbox3d_runtime_scene* source,henka_scene_document_id exit_id)
{
    if (!routes || !source) return NULL;
    for (size_t i=0U;i<routes->route_count;++i)
        if (&routes->scenes[routes->routes[i].source]==source && routes->routes[i].exit_id==exit_id)
            return &routes->routes[i];
    return NULL;
}
