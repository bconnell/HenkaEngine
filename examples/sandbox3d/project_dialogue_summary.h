#ifndef SANDBOX3D_PROJECT_DIALOGUE_SUMMARY_H
#define SANDBOX3D_PROJECT_DIALOGUE_SUMMARY_H

#include <henka/ui_dialogue.h>
#include <henka/memory.h>
#include "project_routes.h"
#include <stdio.h>
#include <string.h>

/* Transient display projection only. Exact source labels and the single
 * existing sum rule are borrowed. No economy state or independent amounts
 * are retained; the same checked evaluator feeds Choose and this view. */
typedef struct sandbox3d_project_dialogue_summary_runtime
{
    const sandbox3d_dialogue_summary* source;
    bool* previous;
    bool* candidate;
    size_t capacity;
    henka_ui_dialogue_summary_row* rows;
    char (*amounts)[32]; /* enough for INT64_MIN, sign, decimal point and NUL */
    int64_t last_total,last_budget;
    henka_ui_dialogue_summary view;
} sandbox3d_project_dialogue_summary_runtime;

static inline void sandbox3d_project_dialogue_summary_release(sandbox3d_project_dialogue_summary_runtime* runtime)
{
    if(!runtime)return;
    henka_free(runtime->previous);henka_free(runtime->candidate);
    henka_free(runtime->rows);henka_free(runtime->amounts);
    *runtime=(sandbox3d_project_dialogue_summary_runtime){0};
}

static inline henka_result sandbox3d_project_dialogue_summary_format(char output[32],int64_t value,bool cents)
{
    int written=0;
    if(cents)
    {
        const uint64_t magnitude=value<0?(uint64_t)(-(value+1))+1U:(uint64_t)value;
        written=snprintf(output,32,"%s%llu.%02llu",value<0?"-":"",
            (unsigned long long)(magnitude/100U),(unsigned long long)(magnitude%100U));
    }
    else written=snprintf(output,32,"%lld",(long long)value);
    return written>0 && written<32?HENKA_SUCCESS:HENKA_ERROR_NUMERIC_RANGE;
}

static inline henka_result sandbox3d_project_dialogue_summary_reserve(sandbox3d_project_dialogue_summary_runtime* runtime,
    size_t count)
{
    if(count<=runtime->capacity)return HENKA_SUCCESS;
    if(count>SIZE_MAX-2U || count+2U>SIZE_MAX/sizeof(*runtime->rows) ||
        count+2U>SIZE_MAX/sizeof(*runtime->amounts) || count>SIZE_MAX/sizeof(bool))
        return HENKA_ERROR_LIMIT;
    bool* previous=henka_calloc(count,sizeof(*previous));
    bool* candidate=henka_calloc(count,sizeof(*candidate));
    henka_ui_dialogue_summary_row* rows=henka_calloc(count+2U,sizeof(*rows));
    char (*amounts)[32]=henka_calloc(count+2U,sizeof(*amounts));
    if(!previous || !candidate || !rows || !amounts)
    {
        henka_free(previous);henka_free(candidate);henka_free(rows);henka_free(amounts);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    henka_free(runtime->previous);henka_free(runtime->candidate);
    henka_free(runtime->rows);henka_free(runtime->amounts);
    runtime->previous=previous;runtime->candidate=candidate;runtime->rows=rows;runtime->amounts=amounts;
    runtime->capacity=count;
    return HENKA_SUCCESS;
}

static inline henka_result sandbox3d_project_dialogue_summary_publish(sandbox3d_project_dialogue_summary_runtime* runtime,
    const sandbox3d_dialogue_summary* source,bool available,size_t row_count,bool changed)
{
    if(changed || !runtime->view.revision)
    {
        if(runtime->view.revision==UINT64_MAX)
        {
            /* The revision is an input ownership receipt, never wrap and
             * silently reactivate an old pointer/keyboard scope. */
            runtime->source=source;
            runtime->view.owner=source;runtime->view.title=source->title;
            runtime->view.prefix=source->prefix;runtime->view.available=false;
            runtime->view.rows=NULL;runtime->view.row_count=0U;
            return HENKA_ERROR_LIMIT;
        }
        ++runtime->view.revision;
    }
    runtime->source=source;
    runtime->view.owner=source;runtime->view.title=source->title;
    runtime->view.prefix=source->prefix;
    runtime->view.available=available;
    runtime->view.rows=available?runtime->rows:NULL;
    runtime->view.row_count=available?row_count:0U;
    return HENKA_SUCCESS;
}

static inline henka_result sandbox3d_project_dialogue_summary_prepare(sandbox3d_project_dialogue_summary_runtime* runtime,
    const sandbox3d_runtime_scene* scene,const henka_script_state_store* state,
    const sandbox3d_dialogue_summary* source)
{
    if(!runtime || !scene || !source || source->rule_index>=scene->choice_rule_count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const sandbox3d_dialogue_choice_rule* rule=&scene->choice_rules[source->rule_index];
    const bool source_changed=runtime->source!=source;
    henka_result result=rule->sum_count && rule->sum_count==source->label_count && source->labels?
        sandbox3d_project_dialogue_summary_reserve(runtime,rule->sum_count):HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_dialogue_sum sum={0};
    if(result==HENKA_SUCCESS)
        result=sandbox3d_project_dialogue_evaluate_sum(scene,state,rule,runtime->candidate,runtime->capacity,&sum);
    if(result==HENKA_SUCCESS && !sum.budget_present)result=HENKA_ERROR_INVALID_STATE;
    if(result!=HENKA_SUCCESS)
    {
        const henka_result publish=sandbox3d_project_dialogue_summary_publish(runtime,source,false,0U,
            source_changed || runtime->view.available);
        return publish==HENKA_SUCCESS?result:publish;
    }
    const bool changed=source_changed || !runtime->view.available ||
        sum.total!=runtime->last_total || sum.budget!=runtime->last_budget ||
        memcmp(runtime->previous,runtime->candidate,rule->sum_count*sizeof(bool))!=0;
    if(!changed)return HENKA_SUCCESS;
    size_t used=0U;
    for(size_t i=0U;result==HENKA_SUCCESS && i<rule->sum_count;++i)
        if(runtime->candidate[i])
        {
            result=sandbox3d_project_dialogue_summary_format(runtime->amounts[used],rule->sum_terms[i].cost,source->cents);
            runtime->rows[used]=(henka_ui_dialogue_summary_row){source->labels[i].label,runtime->amounts[used],false};
            ++used;
        }
    if(result==HENKA_SUCCESS)
    {
        result=sandbox3d_project_dialogue_summary_format(runtime->amounts[used],sum.total,source->cents);
        runtime->rows[used]=(henka_ui_dialogue_summary_row){source->total_label,runtime->amounts[used],true};++used;
    }
    if(result==HENKA_SUCCESS)
    {
        result=sandbox3d_project_dialogue_summary_format(runtime->amounts[used],sum.budget,source->cents);
        runtime->rows[used]=(henka_ui_dialogue_summary_row){source->budget_label,runtime->amounts[used],true};++used;
    }
    if(result!=HENKA_SUCCESS)
    {
        const henka_result publish=sandbox3d_project_dialogue_summary_publish(runtime,source,false,0U,true);
        return publish==HENKA_SUCCESS?result:publish;
    }
    result=sandbox3d_project_dialogue_summary_publish(runtime,source,true,used,true);
    if(result==HENKA_SUCCESS)
    {
        memcpy(runtime->previous,runtime->candidate,rule->sum_count*sizeof(bool));
        runtime->last_total=sum.total;runtime->last_budget=sum.budget;
    }
    return result;
}

#endif
