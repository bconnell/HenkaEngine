#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "project_route_travel.h"

#include <henka/memory.h>
#include <errno.h>
#include <float.h>
#include <locale.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct sandbox3d_route_travel_key
{
    size_t ordinal;
    henka_camera_path_key key;
};
struct sandbox3d_route_rig_heading { size_t ordinal;float yaw; };
struct sandbox3d_route_rig_tilt { size_t ordinal;float pitch,roll; };
struct sandbox3d_route_rig_adjustment { size_t ordinal;double seconds;float vertical,pitch,roll; };
struct sandbox3d_route_rig_light { uint32_t index;henka_vec3 position,direction; };


static bool ascii_digit(char c)
{
    return c >= '0' && c <= '9';
}

static char ascii_lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

/* Match a complete namespace token case-insensitively. The caller separately
 * requires the exact spelling, so aliases cannot be ignored as other fields. */
static bool namespace_match(const char* field,const char* name)
{
    while (*name)
    {
        if (ascii_lower(*field) != *name) return false;
        ++field;++name;
    }
    return *field == '\0' || *field == '.';
}

static bool ordinal_parse(const char* text,size_t* out)
{
    if (!ascii_digit(*text) || (*text=='0' && text[1])) return false;
    size_t number=0;
    for (;*text;++text)
    {
        if (!ascii_digit(*text)) return false;
        const size_t digit=(size_t)(*text-'0');
        if (number > (SIZE_MAX-digit)/10U) return false;
        number=number*10U+digit;
    }
    *out=number;
    return true;
}

#if defined(_WIN32)
typedef _locale_t route_numeric_locale;
static route_numeric_locale create_numeric_locale(void) {return _create_locale(LC_NUMERIC,"C");}
static void destroy_numeric_locale(route_numeric_locale loc) {_free_locale(loc);}
static double locale_number(const char* text,char** end,route_numeric_locale loc) {return _strtod_l(text,end,loc);}
#else
typedef locale_t route_numeric_locale;
static route_numeric_locale create_numeric_locale(void) {return newlocale(LC_NUMERIC_MASK,"C",(locale_t)0);}
static void destroy_numeric_locale(route_numeric_locale loc) {freelocale(loc);}
static double locale_number(const char* text,char** end,route_numeric_locale loc) {return strtod_l(text,end,loc);}
#endif

/* Explicit ASCII decimal grammar and local C numeric locale; no global
 * setlocale, NaN/Inf, hex, whitespace, trailing junk, or comma decimal aliases. */
static bool decimal(const char** cursor,route_numeric_locale loc,char separator,double* out)
{
    const char* start=*cursor;
    const char* p=start;
    if (*p=='-') ++p;
    if (!ascii_digit(*p)) return false;
    bool nonzero=false;
    while (ascii_digit(*p)) {if (*p!='0')nonzero=true;++p;}
    if (*p=='.')
    {
        ++p;
        if (!ascii_digit(*p)) return false;
        while (ascii_digit(*p)) {if (*p!='0')nonzero=true;++p;}
    }
    if (*p=='e' || *p=='E')
    {
        ++p;
        if (*p=='+' || *p=='-') ++p;
        if (!ascii_digit(*p)) return false;
        while (ascii_digit(*p)) ++p;
    }
    if (*p!=separator) return false;
    char* end=NULL;
    errno=0;
    const double value=locale_number(start,&end,loc);
    /* Representable subnormal numbers may set ERANGE. Do not silently turn
     * nonzero source literals into zero; all other parse errors fail. */
    if (end!=p || !isfinite(value) || (value==0 && nonzero) ||
        (errno!=0 && errno!=ERANGE)) return false;
    *out=value;*cursor=p+(separator?1:0);
    return true;
}

henka_result sandbox3d_route_parse_decimal_list(const char* text,double* out,size_t count)
{
    if(!text||!out||!count||count>SIZE_MAX/sizeof(double))return HENKA_ERROR_INVALID_ARGUMENT;
    route_numeric_locale loc=create_numeric_locale();
    if(!loc)return HENKA_ERROR_PLATFORM;
    /* Validate the complete grammar before writing the caller's array.
     * The second pass uses the same immutable text and private locale. */
    const char* cursor=text;
    double item=0.0;
    bool valid=true;
    for(size_t i=0;i<count;++i)
        if(!decimal(&cursor,loc,i+1U==count?'\0':',',&item)){valid=false;break;}
    if(valid)
    {
        cursor=text;
        for(size_t i=0;i<count;++i)
            if(!decimal(&cursor,loc,i+1U==count?'\0':',',&out[i])){valid=false;break;}
    }
    destroy_numeric_locale(loc);
    return valid?HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
}

static bool narrow_float(double value,float* out)
{
    if (fabs(value)>(double)FLT_MAX) return false;
    const float converted=(float)value;
    if (!isfinite(converted) || (converted==0 && value!=0)) return false;
    *out=converted;
    return true;
}

static henka_result parse_key(const char* value,henka_camera_path_key* out)
{
    route_numeric_locale loc=create_numeric_locale();
    if (!loc) return HENKA_ERROR_PLATFORM;
    double v[7]={0};
    const char* cursor=value;
    bool valid=true;
    for (size_t i=0;i<7;++i)
        if (!decimal(&cursor,loc,',',&v[i])) {valid=false;break;}
    destroy_numeric_locale(loc);
    henka_camera_path_key key={0};
    if (!valid || v[0]<0 ||
        !narrow_float(v[1],&key.position.x) || !narrow_float(v[2],&key.position.y) ||
        !narrow_float(v[3],&key.position.z) || !narrow_float(v[4],&key.yaw_radians) ||
        !narrow_float(v[5],&key.pitch_radians) || !narrow_float(v[6],&key.roll_radians))
        return HENKA_ERROR_INVALID_ARGUMENT;
    key.seconds=v[0];
    if (!strcmp(cursor,"linear")) key.outgoing=HENKA_CAMERA_PATH_LINEAR;
    else if (!strcmp(cursor,"ease")) key.outgoing=HENKA_CAMERA_PATH_EASE_IN_OUT;
    else if (!strcmp(cursor,"continuous")) key.outgoing=HENKA_CAMERA_PATH_CONTINUOUS;
    else return HENKA_ERROR_INVALID_ARGUMENT;
    *out=key;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_route_travel_field(sandbox3d_route_travel* declaration,
    const char* field,const char* value,bool* handled)
{
    if (!declaration || !field || !value || !handled) return HENKA_ERROR_INVALID_ARGUMENT;
    *handled=false;
    if (namespace_match(field,"condition_scope"))
    {
        *handled=true;
        if (strcmp(field,"condition_scope") || declaration->scope_declared ||
            (strcmp(value,"scene") && strcmp(value,"project"))) return HENKA_ERROR_INVALID_ARGUMENT;
        declaration->scope_declared=true;
        declaration->project_condition=!strcmp(value,"project");
        return HENKA_SUCCESS;
    }
    if (!namespace_match(field,"travel")) return HENKA_SUCCESS;
    *handled=true;
    if (!strcmp(field,"travel.entry_seconds"))
    {
        if (declaration->entry_declared) return HENKA_ERROR_INVALID_ARGUMENT;
        route_numeric_locale loc=create_numeric_locale();
        if (!loc) return HENKA_ERROR_PLATFORM;
        const char* cursor=value;
        double seconds=0;
        const bool valid=decimal(&cursor,loc,'\0',&seconds);
        destroy_numeric_locale(loc);
        if (!valid || seconds<=0) return HENKA_ERROR_INVALID_ARGUMENT;
        declaration->entry_seconds=seconds;
        declaration->entry_declared=true;
        return HENKA_SUCCESS;
    }
    if(namespace_match(field,"travel.rig"))
    {
        if(!strcmp(field,"travel.rig.root"))
        {
            if(declaration->rig_root || !ascii_digit(*value) || *value=='0')return HENKA_ERROR_INVALID_ARGUMENT;
            uint64_t id=0U;
            for(const char* digit=value;*digit;++digit)
            {
                if(!ascii_digit(*digit) || id>(UINT64_MAX-(uint64_t)(*digit-'0'))/10U)
                    return HENKA_ERROR_INVALID_ARGUMENT;
                id=id*10U+(uint64_t)(*digit-'0');
            }
            declaration->rig_root=id;return HENKA_SUCCESS;
        }
        route_numeric_locale loc=create_numeric_locale();
        if(!loc)return HENKA_ERROR_PLATFORM;
        const char* cursor=value;
        if(!strcmp(field,"travel.rig.offset"))
        {
            double v[3]={0};henka_vec3 offset={0};
            const bool valid=!declaration->rig_offset_declared && decimal(&cursor,loc,',',&v[0]) &&
                decimal(&cursor,loc,',',&v[1]) && decimal(&cursor,loc,'\0',&v[2]) &&
                narrow_float(v[0],&offset.x) && narrow_float(v[1],&offset.y) && narrow_float(v[2],&offset.z);
            destroy_numeric_locale(loc);
            if(!valid)return HENKA_ERROR_INVALID_ARGUMENT;
            declaration->rig_offset=offset;declaration->rig_offset_declared=true;return HENKA_SUCCESS;
        }

        const char adjustment_prefix[]="travel.rig.adjustment.";
        if(!strncmp(field,adjustment_prefix,sizeof(adjustment_prefix)-1U))
        {
            sandbox3d_route_rig_adjustment item={0};double vertical=0,pitch=0,roll=0;
            const bool valid=ordinal_parse(field+sizeof(adjustment_prefix)-1U,&item.ordinal) &&
                decimal(&cursor,loc,',',&item.seconds) && decimal(&cursor,loc,',',&vertical) &&
                decimal(&cursor,loc,',',&pitch) && decimal(&cursor,loc,'\0',&roll) && item.seconds>=0 &&
                narrow_float(vertical,&item.vertical) && narrow_float(pitch,&item.pitch) && narrow_float(roll,&item.roll);
            destroy_numeric_locale(loc);
            if(!valid)return HENKA_ERROR_INVALID_ARGUMENT;
            size_t lo=0U,hi=declaration->rig_adjustment_count;
            while(lo<hi)
            {
                const size_t mid=lo+(hi-lo)/2U;
                if(declaration->rig_adjustments[mid].ordinal<item.ordinal)lo=mid+1U;else hi=mid;
            }
            if(lo<declaration->rig_adjustment_count && declaration->rig_adjustments[lo].ordinal==item.ordinal)
                return HENKA_ERROR_INVALID_ARGUMENT;
            if(declaration->rig_adjustment_count==declaration->rig_adjustment_capacity)
            {
                const size_t max=SIZE_MAX/sizeof(*declaration->rig_adjustments);
                if(declaration->rig_adjustment_count>=max)return HENKA_ERROR_NUMERIC_RANGE;
                const size_t capacity=declaration->rig_adjustment_capacity==0U?1U:
                    declaration->rig_adjustment_capacity>max/2U?max:declaration->rig_adjustment_capacity*2U;
                sandbox3d_route_rig_adjustment* next=henka_realloc(declaration->rig_adjustments,capacity*sizeof(*next));
                if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
                declaration->rig_adjustments=next;declaration->rig_adjustment_capacity=capacity;
            }
            memmove(declaration->rig_adjustments+lo+1U,declaration->rig_adjustments+lo,
                (declaration->rig_adjustment_count-lo)*sizeof(*declaration->rig_adjustments));
            declaration->rig_adjustments[lo]=item;++declaration->rig_adjustment_count;
            return HENKA_SUCCESS;
        }

        const char tilt_prefix[]="travel.rig.tilt.";
        if(!strncmp(field,tilt_prefix,sizeof(tilt_prefix)-1U))
        {
            sandbox3d_route_rig_tilt tilt={0};double pitch=0.0,roll=0.0;
            const bool valid=ordinal_parse(field+sizeof(tilt_prefix)-1U,&tilt.ordinal) &&
                decimal(&cursor,loc,',',&pitch) && decimal(&cursor,loc,'\0',&roll) &&
                narrow_float(pitch,&tilt.pitch) && narrow_float(roll,&tilt.roll);
            destroy_numeric_locale(loc);
            if(!valid)return HENKA_ERROR_INVALID_ARGUMENT;
            size_t lo=0U,hi=declaration->rig_tilt_count;
            while(lo<hi)
            {
                const size_t mid=lo+(hi-lo)/2U;
                if(declaration->rig_tilts[mid].ordinal<tilt.ordinal)lo=mid+1U;else hi=mid;
            }
            if(lo<declaration->rig_tilt_count && declaration->rig_tilts[lo].ordinal==tilt.ordinal)
                return HENKA_ERROR_INVALID_ARGUMENT;
            if(declaration->rig_tilt_count==declaration->rig_tilt_capacity)
            {
                const size_t max=SIZE_MAX/sizeof(*declaration->rig_tilts);
                if(declaration->rig_tilt_count>=max)return HENKA_ERROR_NUMERIC_RANGE;
                const size_t capacity=declaration->rig_tilt_capacity==0U?1U:
                    declaration->rig_tilt_capacity>max/2U?max:declaration->rig_tilt_capacity*2U;
                sandbox3d_route_rig_tilt* next=henka_realloc(declaration->rig_tilts,capacity*sizeof(*next));
                if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
                declaration->rig_tilts=next;declaration->rig_tilt_capacity=capacity;
            }
            memmove(declaration->rig_tilts+lo+1U,declaration->rig_tilts+lo,
                (declaration->rig_tilt_count-lo)*sizeof(*declaration->rig_tilts));
            declaration->rig_tilts[lo]=tilt;++declaration->rig_tilt_count;
            return HENKA_SUCCESS;
        }

        const char articulation_prefix[]="travel.rig.articulation.";
        const char speed_prefix[]="travel.rig.speed_indicator.";
        const bool periodic=!strncmp(field,articulation_prefix,sizeof(articulation_prefix)-1U);
        const bool speed=!strncmp(field,speed_prefix,sizeof(speed_prefix)-1U);
        if(periodic || speed)
        {
            const char* id_text=field+(periodic?sizeof(articulation_prefix):sizeof(speed_prefix))-1U;
            uint64_t id=0U;
            bool valid=ascii_digit(*id_text) && *id_text!='0';
            for(const char* digit=id_text;valid && *digit;++digit)
            {
                if(!ascii_digit(*digit) || id>(UINT64_MAX-(uint64_t)(*digit-'0'))/10U)valid=false;
                else id=id*10U+(uint64_t)(*digit-'0');
            }
            double v[5]={0};sandbox3d_route_rig_articulation joint={0};
            for(size_t i=0U;valid && i<5U;++i)valid=decimal(&cursor,loc,i==4U?'\0':',',&v[i]);
            destroy_numeric_locale(loc);
            if(!valid || v[4]<=0.0 || v[3]==0.0 || fabs(v[3])>(speed?6.28318530717958647692:3.14159265358979323846) ||
                !narrow_float(v[0],&joint.axis.x) || !narrow_float(v[1],&joint.axis.y) ||
                !narrow_float(v[2],&joint.axis.z) || !narrow_float(v[3],&joint.radians))
                return HENKA_ERROR_INVALID_ARGUMENT;
            joint.axis=henka_vec3_normalize(joint.axis);
            if(!isfinite(henka_vec3_length(joint.axis)) ||
                fabsf(henka_vec3_length(joint.axis)-1.0f)>4.0f*FLT_EPSILON)return HENKA_ERROR_INVALID_ARGUMENT;
            joint.document_id=id;joint.parameter=v[4];
            joint.mode=speed?SANDBOX3D_ROUTE_RIG_SPEED_INDICATOR:SANDBOX3D_ROUTE_RIG_PERIODIC;
            size_t lo=0U,hi=declaration->rig_articulation_count;
            while(lo<hi){const size_t mid=lo+(hi-lo)/2U;if(declaration->rig_articulations[mid].document_id<id)lo=mid+1U;else hi=mid;}
            if(lo<declaration->rig_articulation_count && declaration->rig_articulations[lo].document_id==id)
                return HENKA_ERROR_INVALID_ARGUMENT;
            if(declaration->rig_articulation_count==declaration->rig_articulation_capacity)
            {
                const size_t max=SIZE_MAX/sizeof(*declaration->rig_articulations);
                if(declaration->rig_articulation_count>=max)return HENKA_ERROR_NUMERIC_RANGE;
                const size_t capacity=declaration->rig_articulation_capacity==0U?1U:
                    declaration->rig_articulation_capacity>max/2U?max:declaration->rig_articulation_capacity*2U;
                sandbox3d_route_rig_articulation* next=henka_realloc(declaration->rig_articulations,capacity*sizeof(*next));
                if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
                declaration->rig_articulations=next;declaration->rig_articulation_capacity=capacity;
            }
            memmove(declaration->rig_articulations+lo+1U,declaration->rig_articulations+lo,
                (declaration->rig_articulation_count-lo)*sizeof(*declaration->rig_articulations));
            declaration->rig_articulations[lo]=joint;++declaration->rig_articulation_count;
            return HENKA_SUCCESS;
        }
        const char light_prefix[]="travel.rig.light.";
        if(!strncmp(field,light_prefix,sizeof(light_prefix)-1U))
        {
            size_t index=0U;double v[6]={0};sandbox3d_route_rig_light light={0};
            bool valid=ordinal_parse(field+sizeof(light_prefix)-1U,&index) && index<UINT32_MAX;
            for(size_t i=0U;valid && i<6U;++i)valid=decimal(&cursor,loc,i==5U?'\0':',',&v[i]);
            destroy_numeric_locale(loc);
            if(!valid || !narrow_float(v[0],&light.position.x) || !narrow_float(v[1],&light.position.y) ||
                !narrow_float(v[2],&light.position.z) || !narrow_float(v[3],&light.direction.x) ||
                !narrow_float(v[4],&light.direction.y) || !narrow_float(v[5],&light.direction.z))
                return HENKA_ERROR_INVALID_ARGUMENT;
            light.index=(uint32_t)index;
            light.direction=henka_vec3_normalize(light.direction);
            if(!isfinite(henka_vec3_length(light.direction)) ||
                fabsf(henka_vec3_length(light.direction)-1.0f)>4.0f*FLT_EPSILON)return HENKA_ERROR_INVALID_ARGUMENT;
            size_t lo=0U,hi=declaration->rig_light_count;
            while(lo<hi){const size_t mid=lo+(hi-lo)/2U;if(declaration->rig_lights[mid].index<light.index)lo=mid+1U;else hi=mid;}
            if(lo<declaration->rig_light_count && declaration->rig_lights[lo].index==light.index)
                return HENKA_ERROR_INVALID_ARGUMENT;
            if(declaration->rig_light_count==declaration->rig_light_capacity)
            {
                const size_t max=SIZE_MAX/sizeof(*declaration->rig_lights);
                if(declaration->rig_light_count>=max)return HENKA_ERROR_NUMERIC_RANGE;
                const size_t capacity=declaration->rig_light_capacity==0U?1U:
                    declaration->rig_light_capacity>max/2U?max:declaration->rig_light_capacity*2U;
                sandbox3d_route_rig_light* next=henka_realloc(declaration->rig_lights,capacity*sizeof(*next));
                if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
                declaration->rig_lights=next;declaration->rig_light_capacity=capacity;
            }
            memmove(declaration->rig_lights+lo+1U,declaration->rig_lights+lo,
                (declaration->rig_light_count-lo)*sizeof(*declaration->rig_lights));
            declaration->rig_lights[lo]=light;++declaration->rig_light_count;
            return HENKA_SUCCESS;
        }
        const char prefix[]="travel.rig.heading.";
        sandbox3d_route_rig_heading heading={0};double yaw=0.0;
        const bool valid=!strncmp(field,prefix,sizeof(prefix)-1U) &&
            ordinal_parse(field+sizeof(prefix)-1U,&heading.ordinal) && decimal(&cursor,loc,'\0',&yaw) &&
            narrow_float(yaw,&heading.yaw);
        destroy_numeric_locale(loc);
        if(!valid)return HENKA_ERROR_INVALID_ARGUMENT;
        if(declaration->rig_heading_count==declaration->rig_heading_capacity)
        {
            const size_t max=SIZE_MAX/sizeof(*declaration->rig_headings);
            if(declaration->rig_heading_count>=max)return HENKA_ERROR_NUMERIC_RANGE;
            const size_t capacity=declaration->rig_heading_capacity==0U?1U:
                declaration->rig_heading_capacity>max/2U?max:declaration->rig_heading_capacity*2U;
            sandbox3d_route_rig_heading* next=henka_realloc(declaration->rig_headings,capacity*sizeof(*next));
            if(!next)return HENKA_ERROR_OUT_OF_MEMORY;
            declaration->rig_headings=next;declaration->rig_heading_capacity=capacity;
        }
        declaration->rig_headings[declaration->rig_heading_count++]=heading;return HENKA_SUCCESS;
    }
    sandbox3d_route_travel_key entry={0};
    const char prefix[]="travel.key.";
    if (strncmp(field,prefix,sizeof(prefix)-1U) ||
        !ordinal_parse(field+sizeof(prefix)-1U,&entry.ordinal)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=parse_key(value,&entry.key);
    if (result!=HENKA_SUCCESS) return result;
    if (declaration->key_count==declaration->key_capacity)
    {
        const size_t max=SIZE_MAX/sizeof(*declaration->keys);
        if (declaration->key_count>=max) return HENKA_ERROR_NUMERIC_RANGE;
        const size_t capacity=declaration->key_capacity==0 ? 1U :
            declaration->key_capacity>max/2U ? max : declaration->key_capacity*2U;
        sandbox3d_route_travel_key* next=henka_realloc(declaration->keys,capacity*sizeof(*next));
        if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
        declaration->keys=next;declaration->key_capacity=capacity;
    }
    declaration->keys[declaration->key_count++]=entry;
    return HENKA_SUCCESS;
}

void sandbox3d_route_travel_dispose(sandbox3d_route_travel* declaration)
{
    if (!declaration) return;
    henka_free(declaration->keys);
    henka_free(declaration->rig_headings);
    henka_free(declaration->rig_tilts);
    henka_free(declaration->rig_adjustments);
    henka_free(declaration->rig_lights);
    henka_free(declaration->rig_articulations);
    *declaration=(sandbox3d_route_travel){0};
}

static bool exact_pose(const henka_camera_path_key* key,const henka_camera* camera)
{
    return key->position.x==camera->position.x && key->position.y==camera->position.y &&
        key->position.z==camera->position.z && key->yaw_radians==camera->yaw_radians &&
        key->pitch_radians==camera->pitch_radians && key->roll_radians==camera->roll_radians;
}

static henka_result compile_path(const sandbox3d_route_travel* declaration,
    const henka_camera* live_camera,bool heading_path,henka_vec3 initial_attitude,henka_camera_path** out_path)
{
    if (!declaration || !out_path) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!declaration->key_count)
    {
        if (declaration->entry_declared || declaration->rig_root || declaration->rig_offset_declared ||
            declaration->rig_heading_count || declaration->rig_tilt_count || declaration->rig_adjustment_count || declaration->rig_light_count || declaration->rig_articulation_count)return HENKA_ERROR_INVALID_ARGUMENT;
        *out_path=NULL;return HENKA_SUCCESS;
    }
    const size_t count=declaration->key_count;
    if (count<2U || !declaration->keys ||
        (declaration->entry_declared && (!isfinite(declaration->entry_seconds) || declaration->entry_seconds<=0)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t prefix=live_camera && declaration->entry_declared ? 1U : 0U;
    if (count>SIZE_MAX/sizeof(henka_camera_path_key)-prefix) return HENKA_ERROR_NUMERIC_RANGE;
    henka_camera_path_key* ordered=henka_malloc((count+prefix)*sizeof(*ordered));
    if (!ordered) return HENKA_ERROR_OUT_OF_MEMORY;
    for (size_t i=0;i<count;++i) ordered[i+prefix].seconds=NAN;
    henka_result result=HENKA_SUCCESS;
    for (size_t i=0;i<count;++i)
    {
        const sandbox3d_route_travel_key* entry=&declaration->keys[i];
        if (entry->ordinal>=count || !isnan(ordered[entry->ordinal+prefix].seconds))
        {result=HENKA_ERROR_INVALID_ARGUMENT;break;}
        ordered[entry->ordinal+prefix]=entry->key;
    }
    if(result==HENKA_SUCCESS && (declaration->rig_root || declaration->rig_offset_declared || declaration->rig_heading_count || declaration->rig_tilt_count || declaration->rig_adjustment_count || declaration->rig_light_count || declaration->rig_articulation_count))
    {
        if(!declaration->rig_root || !declaration->rig_offset_declared || declaration->rig_heading_count!=count ||
            (declaration->rig_tilt_count && (declaration->rig_tilt_count!=count || !declaration->rig_tilts)) ||
            (declaration->rig_adjustment_count && declaration->rig_tilt_count))
            result=HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t i=0U;result==HENKA_SUCCESS && i<declaration->rig_tilt_count;++i)
            if(declaration->rig_tilts[i].ordinal!=i)result=HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t i=0U;result==HENKA_SUCCESS && i<declaration->rig_articulation_count;++i)
        {
            if(!declaration->rig_articulations ||
                declaration->rig_articulations[i].document_id==declaration->rig_root)
                result=HENKA_ERROR_INVALID_ARGUMENT;
        }
        /* pitch is unused in a heading-only path; use NaN as its ordered
         * presence sentinel only after the ordinary camera key validation. */
        if(result==HENKA_SUCCESS && heading_path)
        {
            for(size_t i=prefix;i<count+prefix;++i)ordered[i].pitch_radians=NAN;
            for(size_t i=0U;result==HENKA_SUCCESS && i<count;++i)
            {
                const sandbox3d_route_rig_heading* h=&declaration->rig_headings[i];
                if(h->ordinal>=count || !isnan(ordered[h->ordinal+prefix].pitch_radians))
                    result=HENKA_ERROR_INVALID_ARGUMENT;
                else
                {
                    ordered[h->ordinal+prefix].yaw_radians=h->yaw;
                    ordered[h->ordinal+prefix].pitch_radians=0.0f;
                    ordered[h->ordinal+prefix].roll_radians=0.0f;
                    if(declaration->rig_tilt_count)
                    {
                        ordered[h->ordinal+prefix].pitch_radians=declaration->rig_tilts[h->ordinal].pitch;
                        ordered[h->ordinal+prefix].roll_radians=declaration->rig_tilts[h->ordinal].roll;
                    }
                }
            }
        }
    }
    bool movement=false;
    for(size_t i=1;result==HENKA_SUCCESS && i<count;++i)
    {
        if (ordered[i+prefix].position.x!=ordered[prefix].position.x ||
            ordered[i+prefix].position.y!=ordered[prefix].position.y ||
            ordered[i+prefix].position.z!=ordered[prefix].position.z) movement=true;
    }
    if (result==HENKA_SUCCESS && (!movement || ordered[prefix].seconds!=0)) result=HENKA_ERROR_INVALID_ARGUMENT;
    if (result==HENKA_SUCCESS && declaration->entry_declared)
    {
        double previous=0;
        for (size_t i=prefix;i<count+prefix;++i)
        {
            const double shifted=ordered[i].seconds+declaration->entry_seconds;
            if (!isfinite(shifted) || shifted<=previous)
            {result=HENKA_ERROR_INVALID_ARGUMENT;break;}
            previous=shifted;
        }
    }
    if (result==HENKA_SUCCESS && live_camera && !prefix && !heading_path && !exact_pose(&ordered[0],live_camera))
        result=HENKA_ERROR_INVALID_STATE;
    if (result==HENKA_SUCCESS && prefix)
    {
        ordered[0]=(henka_camera_path_key){0,live_camera->position,live_camera->yaw_radians,
            live_camera->pitch_radians,live_camera->roll_radians,HENKA_CAMERA_PATH_EASE_IN_OUT};
        if(heading_path){ordered[0].yaw_radians=initial_attitude.y;ordered[0].pitch_radians=initial_attitude.x;ordered[0].roll_radians=initial_attitude.z;}
        for (size_t i=prefix;i<count+prefix;++i) ordered[i].seconds+=declaration->entry_seconds;
    }
    if (result==HENKA_SUCCESS) result=henka_camera_path_create(ordered,count+prefix,out_path);
    henka_free(ordered);
    return result;
}

/* Independent authored presentation adjustment. Unlike inserting new
 * camera keys, this never refits the authoritative route or heading
 * tangents. Its separate time domain must cover exactly the authored route. */
static henka_result compile_adjustment(const sandbox3d_route_travel* declaration,henka_camera_path** out)
{
    const size_t count=declaration->rig_adjustment_count;
    if(!count){*out=NULL;return HENKA_SUCCESS;}
    if(!declaration->rig_root||declaration->rig_tilt_count||count<2U||!declaration->rig_adjustments||
        !declaration->key_count||!declaration->keys)return HENKA_ERROR_INVALID_ARGUMENT;
    double duration=0;
    for(size_t i=0;i<declaration->key_count;++i)duration=fmax(duration,declaration->keys[i].key.seconds);
    const size_t prefix=declaration->entry_declared?1U:0U;
    if(count>SIZE_MAX/sizeof(henka_camera_path_key)-prefix)return HENKA_ERROR_NUMERIC_RANGE;
    const sandbox3d_route_rig_adjustment* first=&declaration->rig_adjustments[0];
    if(first->seconds!=0||declaration->rig_adjustments[count-1U].seconds!=duration||
        (!prefix&&(first->vertical!=0||first->pitch!=0||first->roll!=0)))return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera_path_key* keys=henka_malloc((count+prefix)*sizeof(*keys));
    if(!keys)return HENKA_ERROR_OUT_OF_MEMORY;
    if(prefix)keys[0]=(henka_camera_path_key){0,{0,0,0},0,0,0,HENKA_CAMERA_PATH_EASE_IN_OUT};
    henka_result result=HENKA_SUCCESS;
    for(size_t i=0U;i<count;++i)
    {
        const sandbox3d_route_rig_adjustment* item=&declaration->rig_adjustments[i];
        if(item->ordinal!=i){result=HENKA_ERROR_INVALID_ARGUMENT;break;}
        keys[i+prefix]=(henka_camera_path_key){item->seconds+(prefix?declaration->entry_seconds:0),
            {0,item->vertical,0},0,item->pitch,item->roll,HENKA_CAMERA_PATH_CONTINUOUS};
    }
    if(result==HENKA_SUCCESS)result=henka_camera_path_create(keys,count+prefix,out);
    henka_free(keys);return result;
}

henka_result sandbox3d_route_travel_compile(const sandbox3d_route_travel* declaration,
    henka_camera_path** out_path)
{
    if(!declaration || !out_path)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera_path* path=NULL;
    henka_result result=compile_path(declaration,NULL,false,(henka_vec3){0},&path);
    if(result==HENKA_SUCCESS && declaration->rig_root)
    {
        henka_camera_path* heading=NULL;
        result=compile_path(declaration,NULL,true,(henka_vec3){0},&heading);
        henka_camera_path_destroy(heading);
        if(result==HENKA_SUCCESS)
        {
            henka_camera_path* adjustment=NULL;result=compile_adjustment(declaration,&adjustment);
            henka_camera_path_destroy(adjustment);
        }
    }
    if(result==HENKA_SUCCESS)*out_path=path;
    else henka_camera_path_destroy(path);
    return result;
}

henka_result sandbox3d_route_travel_entry_duration(const sandbox3d_route_travel* declaration,double* out)
{
    if(!declaration||!out||!declaration->keys||declaration->key_count<2U)return HENKA_ERROR_INVALID_ARGUMENT;
    bool found=false;double duration=0;
    for(size_t i=0;i<declaration->key_count;++i)
        if(declaration->keys[i].ordinal==declaration->key_count-1U)
        {
            if(found)return HENKA_ERROR_INVALID_ARGUMENT;
            duration=declaration->keys[i].key.seconds;found=true;
        }
    if(!found||!isfinite(duration)||duration<=0)return HENKA_ERROR_INVALID_ARGUMENT;
    if(declaration->entry_declared)duration+=declaration->entry_seconds;
    if(!isfinite(duration)||duration<=0)return HENKA_ERROR_INVALID_ARGUMENT;
    *out=duration;return HENKA_SUCCESS;
}

henka_result sandbox3d_route_travel_compile_entry(const sandbox3d_route_travel* declaration,
    const henka_camera* live_camera,henka_camera_path** out_path)
{
    if (!henka_camera_is_valid(live_camera)) return HENKA_ERROR_INVALID_ARGUMENT;
    return compile_path(declaration,live_camera,false,(henka_vec3){0},out_path);
}


typedef struct sandbox3d_route_rig_member
{
    henka_entity entity,parent;
    henka_transform local,expected;
    size_t children;
} sandbox3d_route_rig_member;
struct sandbox3d_route_visual_rig
{
    henka_scene* scene;
    henka_entity root;
    henka_transform original,expected;
    henka_vec3 offset;
    henka_camera_path* heading;
    henka_camera_path* adjustment;
    sandbox3d_route_rig_member* members;
    size_t count;
    const sandbox3d_route_rig_light* light_defs; /* immutable route catalog */
    henka_scene_light_desc* light_originals;
    henka_scene_light_pose_update* light_updates;
    size_t light_count;
    const sandbox3d_route_rig_articulation* joint_defs; /* borrowed immutable route catalog */
    size_t joint_count;
    bool has_speed_indicator;
    size_t* joint_members;
    henka_entity* pose_entities;
    henka_scene_entity_presentation_update* pose_updates;
    henka_transform* previous_poses;
};
static bool same_transform(henka_transform a,henka_transform b)
{
    return a.position.x==b.position.x && a.position.y==b.position.y && a.position.z==b.position.z &&
        a.rotation.x==b.rotation.x && a.rotation.y==b.rotation.y && a.rotation.z==b.rotation.z &&
        a.rotation.w==b.rotation.w && a.scale.x==b.scale.x && a.scale.y==b.scale.y && a.scale.z==b.scale.z;
}
static bool close_scalar(float a,float b)
{
    return isfinite(a) && isfinite(b) && fabsf(a-b)<=4.0f*FLT_EPSILON*fmaxf(1.0f,fmaxf(fabsf(a),fabsf(b)));
}
static bool close_position(henka_vec3 a,henka_vec3 b)
{
    return close_scalar(a.x,b.x) && close_scalar(a.y,b.y) && close_scalar(a.z,b.z);
}
static bool finite_route_vec(henka_vec3 v)
{
    return isfinite(v.x)&&isfinite(v.y)&&isfinite(v.z);
}
/* Rig axes are world +Y heading, followed by local +X pitch and local
 * +Z roll. Do not use the general Euler helper's different convention. */
static henka_quat rig_rotation(float yaw,float pitch,float roll)
{
    const henka_quat heading=henka_quat_from_axis_angle((henka_vec3){0,1,0},yaw);
    if(pitch==0.0f && roll==0.0f)return heading;
    return henka_quat_multiply(henka_quat_multiply(heading,
        henka_quat_from_axis_angle((henka_vec3){1,0,0},pitch)),
        henka_quat_from_axis_angle((henka_vec3){0,0,1},roll));
}
static bool close_rotation(henka_quat a,henka_quat b)
{
    const double dot=(double)a.x*b.x+(double)a.y*b.y+(double)a.z*b.z+(double)a.w*b.w;
    const float sign=dot<0.0?-1.0f:1.0f;
    return close_scalar(a.x,sign*b.x)&&close_scalar(a.y,sign*b.y)&&
        close_scalar(a.z,sign*b.z)&&close_scalar(a.w,sign*b.w);
}
/* Invert the explicit Y-X-Z basis at admission. A pitch at the gimbal
 * singularity has no unique authored heading; reject instead of guessing. */
static bool rig_initial_attitude(henka_quat rotation,henka_vec3* out)
{
    const henka_vec3 back=henka_quat_rotate_vec3(rotation,(henka_vec3){0,0,1});
    const henka_vec3 right=henka_quat_rotate_vec3(rotation,(henka_vec3){1,0,0});
    const double horizontal=hypot(back.x,back.z);
    if(!finite_route_vec(back)||!finite_route_vec(right)||!isfinite(horizontal)||horizontal<=4.0*FLT_EPSILON)return false;
    henka_vec3 attitude={(float)atan2(-(double)back.y,horizontal),atan2f(back.x,back.z),0};
    const henka_quat unrolled=rig_rotation(attitude.y,attitude.x,0);
    const henka_vec3 base_right=henka_quat_rotate_vec3(unrolled,(henka_vec3){1,0,0});
    const henka_vec3 base_up=henka_quat_rotate_vec3(unrolled,(henka_vec3){0,1,0});
    attitude.z=atan2f(henka_vec3_dot(right,base_up),henka_vec3_dot(right,base_right));
    if(!finite_route_vec(attitude)||!close_rotation(rig_rotation(attitude.y,attitude.x,attitude.z),rotation))return false;
    *out=attitude;return true;
}
static sandbox3d_route_motion_vec3 rig_omega(float yaw,float pitch,double yaw_rate,double pitch_rate,double roll_rate)
{
    const henka_quat heading=rig_rotation(yaw,0,0);
    const henka_quat yaw_pitch=rig_rotation(yaw,pitch,0);
    const henka_vec3 pitch_axis=henka_quat_rotate_vec3(heading,(henka_vec3){1,0,0});
    const henka_vec3 roll_axis=henka_quat_rotate_vec3(yaw_pitch,(henka_vec3){0,0,1});
    return (sandbox3d_route_motion_vec3){pitch_rate*pitch_axis.x+roll_rate*roll_axis.x,
        yaw_rate+pitch_rate*pitch_axis.y+roll_rate*roll_axis.y,
        pitch_rate*pitch_axis.z+roll_rate*roll_axis.z};
}
static sandbox3d_route_motion_vec3 omega_cross(sandbox3d_route_motion_vec3 w,henka_vec3 v)
{
    return (sandbox3d_route_motion_vec3){w.y*v.z-w.z*v.y,w.z*v.x-w.x*v.z,w.x*v.y-w.y*v.x};
}

static henka_vec3 rigid_offset(henka_transform pose,henka_vec3 local)
{
    const henka_vec3 scaled={local.x*pose.scale.x,local.y*pose.scale.y,local.z*pose.scale.z};
    return henka_quat_rotate_vec3(pose.rotation,scaled);
}
static henka_vec3 rig_seat(const sandbox3d_route_visual_rig* rig,henka_transform pose)
{
    return rigid_offset(pose,rig->offset);
}
static henka_result route_point_from_pose(const henka_camera_path* heading,henka_transform pose,
    henka_vec3 seat_offset,henka_vec3 local_point,henka_vec3 local_axis,double elapsed,sandbox3d_route_point_motion* out)
{
    henka_camera_path_motion motion={0};
    henka_result result=henka_camera_path_sample_motion(heading,elapsed,&motion);
    if(result!=HENKA_SUCCESS)return result;
    const henka_vec3 seat=rigid_offset(pose,seat_offset),point=rigid_offset(pose,local_point),axis=rigid_offset(pose,local_axis);
    const double axis_length=hypot(hypot((double)axis.x,axis.y),axis.z);
    if(!finite_route_vec(seat)||!finite_route_vec(point)||!finite_route_vec(axis)||!isfinite(axis_length)||axis_length<=0.0)
        return HENKA_ERROR_NUMERIC_RANGE;
    sandbox3d_route_point_motion value={0};
    value.position=henka_vec3_add(pose.position,point);
    value.direction=(henka_vec3){(float)(axis.x/axis_length),(float)(axis.y/axis_length),(float)(axis.z/axis_length)};
    /* Same rigid body derivative used by the speed indicator. Camera =
     * root + rotated seat; point = root + rotated local point. */
    value.angular_velocity.y=motion.yaw_radians_per_second;
    if(motion.pitch_radians_per_second==0.0 && motion.roll_radians_per_second==0.0)
    {
        value.root_velocity=(sandbox3d_route_motion_vec3){motion.x-motion.yaw_radians_per_second*(double)seat.z,
            motion.y,motion.z+motion.yaw_radians_per_second*(double)seat.x};
        value.point_velocity=(sandbox3d_route_motion_vec3){value.root_velocity.x+motion.yaw_radians_per_second*(double)point.z,
            value.root_velocity.y,value.root_velocity.z-motion.yaw_radians_per_second*(double)point.x};
    }
    else
    {
        henka_camera attitude=henka_camera_create_perspective(1.0f,1.0f,0.1f,100.0f);
        result=henka_camera_path_sample(heading,elapsed,&attitude);
        if(result!=HENKA_SUCCESS)return result;
        value.angular_velocity=rig_omega(attitude.yaw_radians,attitude.pitch_radians,
            motion.yaw_radians_per_second,motion.pitch_radians_per_second,motion.roll_radians_per_second);
        const sandbox3d_route_motion_vec3 seat_velocity=omega_cross(value.angular_velocity,seat);
        const sandbox3d_route_motion_vec3 point_velocity=omega_cross(value.angular_velocity,point);
        value.root_velocity=(sandbox3d_route_motion_vec3){motion.x-seat_velocity.x,motion.y-seat_velocity.y,motion.z-seat_velocity.z};
        value.point_velocity=(sandbox3d_route_motion_vec3){value.root_velocity.x+point_velocity.x,
            value.root_velocity.y+point_velocity.y,value.root_velocity.z+point_velocity.z};
    }
    value.root_speed=hypot(hypot(value.root_velocity.x,value.root_velocity.y),value.root_velocity.z);
    value.yaw_radians_per_second=motion.yaw_radians_per_second;
    if(!finite_route_vec(value.position)||!finite_route_vec(value.direction)||!isfinite(value.root_speed)||
        !isfinite(value.point_velocity.x)||!isfinite(value.point_velocity.y)||!isfinite(value.point_velocity.z)||
        !isfinite(value.angular_velocity.x)||!isfinite(value.angular_velocity.y)||!isfinite(value.angular_velocity.z))return HENKA_ERROR_NUMERIC_RANGE;
    *out=value;return HENKA_SUCCESS;
}
henka_result sandbox3d_route_path_point_motion(const henka_camera_path* heading,henka_transform initial,
    henka_vec3 seat_offset,henka_vec3 local_point,henka_vec3 local_axis,double elapsed,sandbox3d_route_point_motion* out)
{
    const double quaternion_length=hypot(hypot((double)initial.rotation.x,initial.rotation.y),
        hypot((double)initial.rotation.z,initial.rotation.w));
    if(!heading||!out||!isfinite(elapsed)||elapsed<0.0||!finite_route_vec(initial.position)||
        !finite_route_vec(initial.scale)||initial.scale.x==0.0f||initial.scale.y==0.0f||initial.scale.z==0.0f||
        !isfinite(quaternion_length)||quaternion_length<=FLT_MIN||!finite_route_vec(seat_offset)||
        !finite_route_vec(local_point)||!finite_route_vec(local_axis))return HENKA_ERROR_INVALID_ARGUMENT;
    initial.rotation=henka_quat_normalize(initial.rotation);
    henka_camera camera=henka_camera_create_perspective(1.0f,1.0f,0.1f,100.0f);
    henka_result result=henka_camera_path_sample(heading,0.0,&camera);
    if(result!=HENKA_SUCCESS)return result;
    const henka_quat entry=rig_rotation(camera.yaw_radians,camera.pitch_radians,camera.roll_radians);
    if(camera.pitch_radians==0.0f && camera.roll_radians==0.0f &&
        (!close_scalar(initial.rotation.x,0.0f)||!close_scalar(initial.rotation.z,0.0f)))return HENKA_ERROR_INVALID_ARGUMENT;
    if(!close_rotation(entry,initial.rotation)||
        !close_position(henka_vec3_add(initial.position,rigid_offset(initial,seat_offset)),camera.position))return HENKA_ERROR_INVALID_STATE;
    result=henka_camera_path_sample(heading,elapsed,&camera);
    if(result!=HENKA_SUCCESS)return result;
    henka_transform pose=initial;
    if(elapsed!=0.0)
    {
        pose.rotation=rig_rotation(camera.yaw_radians,camera.pitch_radians,camera.roll_radians);
        pose.position=henka_vec3_subtract(camera.position,rigid_offset(pose,seat_offset));
    }
    pose.rotation=henka_quat_normalize(pose.rotation);
    if(!close_position(henka_vec3_add(pose.position,rigid_offset(pose,seat_offset)),camera.position))
        return HENKA_ERROR_INVALID_STATE;
    return route_point_from_pose(heading,pose,seat_offset,local_point,local_axis,elapsed,out);
}

/* The base heading path and its exact root translation remain unchanged.
 * Apply only authored vertical displacement and attitude about that root. */
static henka_result rig_adjusted_pose(const sandbox3d_route_visual_rig* rig,double elapsed,
    henka_transform* out,henka_camera* out_heading,henka_camera* out_adjustment)
{
    henka_camera heading=henka_camera_create_perspective(1.0f,1.0f,0.1f,100.0f),adjustment=heading;
    henka_result result=henka_camera_path_sample(rig->heading,elapsed,&heading);
    if(result==HENKA_SUCCESS)result=henka_camera_path_sample(rig->adjustment,elapsed,&adjustment);
    if(result!=HENKA_SUCCESS)return result;
    henka_transform pose=rig->original;
    if(elapsed!=0.0)
    {
        pose.rotation=rig_rotation(heading.yaw_radians,0,0);
        pose.position=henka_vec3_subtract(heading.position,rig_seat(rig,pose));
        pose.rotation=rig_rotation(heading.yaw_radians,adjustment.pitch_radians,adjustment.roll_radians);
        pose.position.y+=adjustment.position.y;
    }
    if(!finite_route_vec(pose.position))return HENKA_ERROR_NUMERIC_RANGE;
    *out=pose;
    if(out_heading)*out_heading=heading;
    if(out_adjustment)*out_adjustment=adjustment;
    return HENKA_SUCCESS;
}

static henka_result rig_adjusted_point_motion(const sandbox3d_route_visual_rig* rig,
    henka_vec3 local_point,henka_vec3 local_axis,double elapsed,sandbox3d_route_point_motion* out)
{
    if(!out||!isfinite(elapsed)||elapsed<0||!finite_route_vec(local_point)||!finite_route_vec(local_axis))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_transform pose={0};henka_camera heading={0},adjustment={0};
    henka_result result=rig_adjusted_pose(rig,elapsed,&pose,&heading,&adjustment);
    sandbox3d_route_point_motion base={0};
    if(result==HENKA_SUCCESS)result=sandbox3d_route_path_point_motion(rig->heading,rig->original,rig->offset,
        (henka_vec3){0},(henka_vec3){0,0,1},elapsed,&base);
    henka_camera_path_motion correction={0};
    if(result==HENKA_SUCCESS)result=henka_camera_path_sample_motion(rig->adjustment,elapsed,&correction);
    if(result!=HENKA_SUCCESS)return result;
    sandbox3d_route_point_motion value={0};
    const henka_vec3 point=rigid_offset(pose,local_point),axis=rigid_offset(pose,local_axis);
    const double length=hypot(hypot(axis.x,axis.y),axis.z);
    if(!finite_route_vec(point)||!finite_route_vec(axis)||!isfinite(length)||length<=0)return HENKA_ERROR_NUMERIC_RANGE;
    value.position=henka_vec3_add(pose.position,point);
    value.direction=(henka_vec3){(float)(axis.x/length),(float)(axis.y/length),(float)(axis.z/length)};
    value.root_velocity=base.root_velocity;
    value.root_velocity.y+=correction.y;
    value.angular_velocity=rig_omega(heading.yaw_radians,adjustment.pitch_radians,
        base.yaw_radians_per_second,correction.pitch_radians_per_second,correction.roll_radians_per_second);
    const sandbox3d_route_motion_vec3 tangent=omega_cross(value.angular_velocity,point);
    value.point_velocity=(sandbox3d_route_motion_vec3){value.root_velocity.x+tangent.x,
        value.root_velocity.y+tangent.y,value.root_velocity.z+tangent.z};
    value.root_speed=hypot(hypot(value.root_velocity.x,value.root_velocity.y),value.root_velocity.z);
    value.yaw_radians_per_second=base.yaw_radians_per_second;
    if(!finite_route_vec(value.position)||!finite_route_vec(value.direction)||!isfinite(value.root_speed)||
        !isfinite(value.point_velocity.x)||!isfinite(value.point_velocity.y)||!isfinite(value.point_velocity.z)||
        !isfinite(value.angular_velocity.x)||!isfinite(value.angular_velocity.y)||!isfinite(value.angular_velocity.z))
        return HENKA_ERROR_NUMERIC_RANGE;
    *out=value;return HENKA_SUCCESS;
}

bool sandbox3d_route_visual_rig_has_adjustment(const sandbox3d_route_visual_rig* rig)
{
    return rig&&rig->adjustment;
}

henka_result sandbox3d_route_visual_rig_filter_camera(const void* context,double elapsed,
    const henka_camera* base,henka_camera_path_pose* out)
{
    const sandbox3d_route_visual_rig* rig=(const sandbox3d_route_visual_rig*)context;
    if(!rig||!rig->adjustment||!base||!out||!henka_camera_is_valid(base)||!isfinite(elapsed)||elapsed<0)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=sandbox3d_route_visual_rig_validate(rig);
    if(result!=HENKA_SUCCESS)return result;
    henka_transform pose={0};henka_camera heading={0},adjustment={0};
    result=rig_adjusted_pose(rig,elapsed,&pose,&heading,&adjustment);
    if(result!=HENKA_SUCCESS)return result;
    if(!close_position(heading.position,base->position))return HENKA_ERROR_INVALID_STATE;
    henka_camera_path_pose value={henka_vec3_add(pose.position,rig_seat(rig,pose)),
        base->yaw_radians,base->pitch_radians,base->roll_radians};
    if(elapsed==0.0 || (adjustment.pitch_radians==0&&adjustment.roll_radians==0))
    {
        value.position=base->position;
        value.position.y+=adjustment.position.y;
    }
    else
    {
        const henka_quat yaw=rig_rotation(heading.yaw_radians,0,0);
        const henka_quat inverse={-yaw.x,-yaw.y,-yaw.z,yaw.w};
        const henka_quat delta=henka_quat_multiply(pose.rotation,inverse);
        const henka_vec3 forward=henka_quat_rotate_vec3(delta,henka_camera_get_forward(base));
        const henka_vec3 up=henka_quat_rotate_vec3(delta,henka_camera_get_up(base));
        henka_camera rotated=*base;rotated.position=(henka_vec3){0};
        if(!henka_camera_look_at_with_up(&rotated,forward,up))return HENKA_ERROR_NUMERIC_RANGE;
        value.yaw_radians=rotated.yaw_radians;
        value.pitch_radians=rotated.pitch_radians;
        value.roll_radians=rotated.roll_radians;
    }
    if(!finite_route_vec(value.position))return HENKA_ERROR_NUMERIC_RANGE;
    *out=value;return HENKA_SUCCESS;
}

static bool same_light(henka_scene_light_desc a,henka_scene_light_desc b)
{
    return a.type==b.type && a.position.x==b.position.x && a.position.y==b.position.y && a.position.z==b.position.z &&
        a.direction.x==b.direction.x && a.direction.y==b.direction.y && a.direction.z==b.direction.z &&
        a.color.x==b.color.x && a.color.y==b.color.y && a.color.z==b.color.z && a.intensity==b.intensity &&
        a.range==b.range && a.inner_cone_cosine==b.inner_cone_cosine && a.outer_cone_cosine==b.outer_cone_cosine &&
        a.enabled==b.enabled&&a.upper_cutoff.enabled==b.upper_cutoff.enabled&&
        a.upper_cutoff.up.x==b.upper_cutoff.up.x&&a.upper_cutoff.up.y==b.upper_cutoff.up.y&&
        a.upper_cutoff.up.z==b.upper_cutoff.up.z&&
        a.upper_cutoff.fade_start_radians==b.upper_cutoff.fade_start_radians&&
        a.upper_cutoff.fade_end_radians==b.upper_cutoff.fade_end_radians;
}
static henka_vec3 rig_light_position(const sandbox3d_route_rig_light* light,henka_transform pose)
{
    const henka_vec3 scaled={light->position.x*pose.scale.x,light->position.y*pose.scale.y,light->position.z*pose.scale.z};
    return henka_vec3_add(pose.position,henka_quat_rotate_vec3(pose.rotation,scaled));
}
static henka_vec3 rig_light_direction(const sandbox3d_route_rig_light* light,henka_transform pose)
{
    return henka_vec3_normalize(henka_quat_rotate_vec3(pose.rotation,light->direction));
}
henka_result sandbox3d_route_visual_rig_validate_light_sources(const sandbox3d_route_travel* declaration,
    const henka_scene* authored,const henka_scene* live)
{
    if(!declaration)return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0U;i<declaration->rig_light_count;++i)
    {
        const uint32_t index=declaration->rig_lights[i].index;
        henka_scene_light_desc original={0},current={0};
        if(henka_scene_get_light(authored,index,&original)!=HENKA_SUCCESS ||
            henka_scene_get_light(live,index,&current)!=HENKA_SUCCESS ||
            original.type!=HENKA_SCENE_LIGHT_SPOT || !original.enabled || !same_light(original,current))
            return HENKA_ERROR_INVALID_STATE;
    }
    return HENKA_SUCCESS;
}
static henka_result rig_light_prepare(sandbox3d_route_visual_rig* rig,const sandbox3d_route_travel* declaration)
{
    const size_t count=declaration->rig_light_count;
    if(!count)return HENKA_SUCCESS;
    if(count>SIZE_MAX/sizeof(*rig->light_originals) || count>SIZE_MAX/sizeof(*rig->light_updates))
        return HENKA_ERROR_NUMERIC_RANGE;
    rig->light_originals=henka_malloc(count*sizeof(*rig->light_originals));
    rig->light_updates=henka_malloc(count*sizeof(*rig->light_updates));
    if(!rig->light_originals || !rig->light_updates)return HENKA_ERROR_OUT_OF_MEMORY;
    rig->light_defs=declaration->rig_lights;rig->light_count=count;
    for(size_t i=0U;i<count;++i)
    {
        const sandbox3d_route_rig_light* light=&rig->light_defs[i];
        henka_scene_light_desc original={0};
        if(henka_scene_get_light(rig->scene,light->index,&original)!=HENKA_SUCCESS ||
            original.type!=HENKA_SCENE_LIGHT_SPOT || !original.enabled ||
            !close_position(original.position,rig_light_position(light,rig->original)) ||
            !close_position(original.direction,rig_light_direction(light,rig->original)))
            return HENKA_ERROR_INVALID_STATE;
        rig->light_originals[i]=original;
        rig->light_updates[i]=(henka_scene_light_pose_update){light->index,original,original.position,original.direction,original.upper_cutoff.up};
    }
    return HENKA_SUCCESS;
}
static henka_result rig_lights_prepare_pose(sandbox3d_route_visual_rig* rig,henka_transform pose,bool restore)
{
    if(!rig->light_count)return HENKA_SUCCESS;
    for(size_t i=0U;i<rig->light_count;++i)
    {
        henka_scene_light_pose_update* update=&rig->light_updates[i];
        update->position=restore?rig->light_originals[i].position:rig_light_position(&rig->light_defs[i],pose);
        update->direction=restore?rig->light_originals[i].direction:rig_light_direction(&rig->light_defs[i],pose);
        const henka_scene_spot_cutoff* c=&rig->light_originals[i].upper_cutoff;
        if(c->enabled)
        {
            if(restore)update->upper_cutoff_up=c->up;
            else
            {
                const henka_quat orig=rig->original.rotation;
                const henka_quat inverse={-orig.x,-orig.y,-orig.z,orig.w};
                const henka_quat relative=henka_quat_multiply(pose.rotation,inverse);
                const henka_vec3 rotated=henka_quat_rotate_vec3(relative,c->up);
                const henka_vec3 projected=henka_vec3_subtract(rotated,
                    henka_vec3_scale(update->direction,henka_vec3_dot(rotated,update->direction)));
                update->upper_cutoff_up=henka_vec3_normalize(projected);
            }
        }
        else update->upper_cutoff_up=(henka_vec3){0,0,0};
    }
    return henka_scene_validate_light_pose_updates(rig->scene,rig->light_updates,rig->light_count);
}
static henka_result rig_lights_publish(sandbox3d_route_visual_rig* rig)
{
    const henka_result result=henka_scene_update_light_poses(rig->scene,rig->light_updates,rig->light_count);
    if(result==HENKA_SUCCESS)
        for(size_t i=0U;i<rig->light_count;++i)
        {
            henka_scene_light_pose_update* update=&rig->light_updates[i];
            update->expected.position=update->position;update->expected.direction=update->direction;
            if(update->expected.upper_cutoff.enabled)
                update->expected.upper_cutoff.up=update->upper_cutoff_up;
        }
    return result;
}
void sandbox3d_route_visual_rig_destroy(sandbox3d_route_visual_rig* rig)
{
    if(!rig)return;
    henka_camera_path_destroy(rig->heading);henka_camera_path_destroy(rig->adjustment);henka_free(rig->members);
    henka_free(rig->light_originals);henka_free(rig->light_updates);
    henka_free(rig->joint_members);henka_free(rig->pose_entities);
    henka_free(rig->pose_updates);henka_free(rig->previous_poses);henka_free(rig);
}
henka_result sandbox3d_route_visual_rig_validate(const sandbox3d_route_visual_rig* rig)
{
    if(!rig)return HENKA_SUCCESS;
    for(size_t i=0U;i<rig->light_count;++i)
    {
        henka_scene_light_desc current={0};
        if(henka_scene_get_light(rig->scene,rig->light_updates[i].index,&current)!=HENKA_SUCCESS ||
            !same_light(current,rig->light_updates[i].expected))return HENKA_ERROR_INVALID_STATE;
    }
    for(size_t i=0U;i<rig->count;++i)
    {
        const sandbox3d_route_rig_member* member=&rig->members[i];
        henka_entity parent=HENKA_INVALID_ENTITY;henka_transform local={0};size_t children=0U;
        henka_result result=henka_scene_get_entity_parent(rig->scene,member->entity,&parent);
        if(result==HENKA_SUCCESS)result=henka_scene_get_entity_local_transform(rig->scene,member->entity,&local);
        if(result==HENKA_SUCCESS)result=henka_scene_get_entity_child_count(rig->scene,member->entity,&children);
        if(result!=HENKA_SUCCESS || parent!=member->parent || children!=member->children ||
            !same_transform(local,i==0U?rig->expected:member->expected))return HENKA_ERROR_INVALID_STATE;
    }
    return HENKA_SUCCESS;
}
/* Bind the declaration to unique direct visual children resolved by the
 * owning host. A direct-child joint cannot alias the root, an ancestor,
 * or another joint's subtree. Preserve exact rest and the expected live
 * local transforms for the existing generation/hierarchy lease. */
static henka_result rig_joint_prepare(sandbox3d_route_visual_rig* rig,const sandbox3d_route_travel* declaration,
    const henka_entity* joints,size_t count)
{
    if(!count)return HENKA_SUCCESS;
    if(!joints || !declaration->rig_articulations || count>=rig->count ||
        count>SIZE_MAX/sizeof(*rig->joint_members) ||
        count>=SIZE_MAX/sizeof(*rig->pose_entities) ||
        count>=SIZE_MAX/sizeof(*rig->pose_updates) ||
        count>=SIZE_MAX/sizeof(*rig->previous_poses))return HENKA_ERROR_INVALID_ARGUMENT;
    rig->joint_members=henka_malloc(count*sizeof(*rig->joint_members));
    rig->pose_entities=henka_malloc((count+1U)*sizeof(*rig->pose_entities));
    rig->pose_updates=henka_calloc(count+1U,sizeof(*rig->pose_updates));
    rig->previous_poses=henka_malloc((count+1U)*sizeof(*rig->previous_poses));
    if(!rig->joint_members || !rig->pose_entities || !rig->pose_updates || !rig->previous_poses)
        return HENKA_ERROR_OUT_OF_MEMORY;
    rig->joint_defs=declaration->rig_articulations;rig->joint_count=count;
    rig->pose_entities[0]=rig->root;
    for(size_t i=0U;i<count;++i)
    {
        const sandbox3d_route_rig_articulation* joint=&rig->joint_defs[i];
        if(!joint->document_id || joint->document_id==declaration->rig_root ||
            (i && joint->document_id<=rig->joint_defs[i-1U].document_id) ||
            (joint->mode!=SANDBOX3D_ROUTE_RIG_PERIODIC && joint->mode!=SANDBOX3D_ROUTE_RIG_SPEED_INDICATOR) ||
            !isfinite(joint->parameter) || joint->parameter<=0.0 ||
            !isfinite(joint->radians) || joint->radians==0.0f ||
            fabsf(joint->radians)>(joint->mode==SANDBOX3D_ROUTE_RIG_SPEED_INDICATOR?
                6.28318530717958647692f:3.14159265358979323846f) ||
            !isfinite(henka_vec3_length(joint->axis)) ||
            fabsf(henka_vec3_length(joint->axis)-1.0f)>4.0f*FLT_EPSILON)
            return HENKA_ERROR_INVALID_ARGUMENT;
        if(joint->mode==SANDBOX3D_ROUTE_RIG_SPEED_INDICATOR)rig->has_speed_indicator=true;
        size_t member=1U;
        while(member<rig->count && rig->members[member].entity!=joints[i])++member;
        if(member==rig->count || rig->members[member].parent!=rig->root)
            return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t j=0U;j<i;++j)if(rig->joint_members[j]==member)return HENKA_ERROR_INVALID_ARGUMENT;
        rig->joint_members[i]=member;rig->pose_entities[i+1U]=joints[i];
        henka_interaction_desc interaction={0};
        if(henka_scene_get_entity_interaction(rig->scene,joints[i],&interaction)!=HENKA_SUCCESS ||
            interaction.enabled)return HENKA_ERROR_INVALID_STATE;
        henka_transform rest=rig->members[member].local;
        rest.rotation=henka_quat_normalize(rest.rotation);
        if(!same_transform(rest,rig->members[member].local))return HENKA_ERROR_INVALID_STATE;
    }
    henka_transform root_rest=rig->original;root_rest.rotation=henka_quat_normalize(root_rest.rotation);
    if(!same_transform(root_rest,rig->original))return HENKA_ERROR_INVALID_STATE;
    return HENKA_SUCCESS;
}

henka_result sandbox3d_route_visual_rig_begin(const sandbox3d_route_travel* declaration,
    henka_scene* scene,henka_entity root,const henka_camera* live_camera,sandbox3d_route_visual_rig** out)
{
    return sandbox3d_route_visual_rig_begin_articulated(declaration,scene,root,NULL,0U,live_camera,out);
}

henka_result sandbox3d_route_visual_rig_begin_articulated(const sandbox3d_route_travel* declaration,
    henka_scene* scene,henka_entity root,const henka_entity* joints,size_t joint_count,
    const henka_camera* live_camera,sandbox3d_route_visual_rig** out)
{
    if(!declaration || !scene || !live_camera || !out || *out || !declaration->rig_root ||
        !declaration->rig_offset_declared || !declaration->key_count || !henka_camera_is_valid(live_camera) ||
        joint_count!=declaration->rig_articulation_count || (joint_count && !joints))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_entity parent=HENKA_INVALID_ENTITY;henka_transform original={0};
    henka_result result=henka_scene_get_entity_parent(scene,root,&parent);
    if(result==HENKA_SUCCESS)result=henka_scene_get_entity_local_transform(scene,root,&original);
    if(result!=HENKA_SUCCESS || parent!=HENKA_INVALID_ENTITY ||
        (!declaration->rig_tilt_count && (!close_scalar(original.rotation.x,0.0f) || !close_scalar(original.rotation.z,0.0f))))
        return HENKA_ERROR_INVALID_ARGUMENT;
    /* Heading is world +Y, not camera yaw. Preserve original scale and
     * admit only a calibrated rigid seat with no visible entry snap. */
    henka_vec3 initial={0,2.0f*atan2f(original.rotation.y,original.rotation.w),0};
    if(declaration->rig_tilt_count && !rig_initial_attitude(original.rotation,&initial))return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_route_visual_rig* rig=henka_calloc(1U,sizeof(*rig));
    if(!rig)return HENKA_ERROR_OUT_OF_MEMORY;
    rig->scene=scene;rig->root=root;rig->original=rig->expected=original;rig->offset=declaration->rig_offset;
    if(!close_position(henka_vec3_add(original.position,rig_seat(rig,original)),live_camera->position))
        result=HENKA_ERROR_INVALID_STATE;
    if(result==HENKA_SUCCESS)result=compile_path(declaration,live_camera,true,initial,&rig->heading);
    if(result==HENKA_SUCCESS)result=compile_adjustment(declaration,&rig->adjustment);
    if(result==HENKA_SUCCESS && !declaration->entry_declared)
    {
        henka_camera sampled=*live_camera;
        result=henka_camera_path_sample(rig->heading,0.0,&sampled);
        if(result==HENKA_SUCCESS)
        {
            const henka_quat heading=rig_rotation(sampled.yaw_radians,sampled.pitch_radians,sampled.roll_radians);
            if(!close_rotation(heading,original.rotation))result=HENKA_ERROR_INVALID_STATE;
        }
    }
    const size_t max=henka_scene_get_entity_count(scene);
    size_t capacity=0U;
    if(result==HENKA_SUCCESS)
    {
        if(!max || max>SIZE_MAX/sizeof(*rig->members))result=HENKA_ERROR_NUMERIC_RANGE;
        else
        {
            rig->members=henka_malloc(sizeof(*rig->members));
            if(!rig->members)result=HENKA_ERROR_OUT_OF_MEMORY;
            else capacity=1U;
        }
    }
    if(result==HENKA_SUCCESS){rig->members[0]=(sandbox3d_route_rig_member){.entity=root};rig->count=1U;}
    bool geometry=false;
    for(size_t i=0U;result==HENKA_SUCCESS && i<rig->count;++i)
    {
        sandbox3d_route_rig_member* m=&rig->members[i];
        result=henka_scene_get_entity_parent(scene,m->entity,&m->parent);
        if(result==HENKA_SUCCESS)result=henka_scene_get_entity_local_transform(scene,m->entity,&m->local);
        if(result==HENKA_SUCCESS)m->expected=m->local;
        if(result==HENKA_SUCCESS)result=henka_scene_get_entity_child_count(scene,m->entity,&m->children);
        if(i && henka_scene_is_entity_visible(scene,m->entity) && henka_scene_is_entity_renderer_enabled(scene,m->entity))
        {
            henka_scene_object_info info={0};
            if(henka_scene_get_entity_info(scene,m->entity,&info)==HENKA_SUCCESS && info.has_bounds)geometry=true;
        }
        const size_t children=m->children;
        const henka_entity entity=m->entity;
        if(result==HENKA_SUCCESS && children>max-rig->count)result=HENKA_ERROR_INVALID_STATE;
        if(result==HENKA_SUCCESS && rig->count+children>capacity)
        {
            size_t next=capacity>max/2U?max:capacity*2U;
            if(next<rig->count+children)next=rig->count+children;
            sandbox3d_route_rig_member* grown=henka_realloc(rig->members,next*sizeof(*grown));
            if(!grown)result=HENKA_ERROR_OUT_OF_MEMORY;
            else {rig->members=grown;capacity=next;}
        }
        for(size_t j=0U;result==HENKA_SUCCESS && j<children;++j)
        {
            henka_entity child=HENKA_INVALID_ENTITY;
            result=henka_scene_get_entity_child_at_index(scene,entity,j,&child);
            if(result==HENKA_SUCCESS)rig->members[rig->count++]=(sandbox3d_route_rig_member){.entity=child};
        }
    }
    if(result==HENKA_SUCCESS && !geometry)result=HENKA_ERROR_INVALID_ARGUMENT;
    if(result==HENKA_SUCCESS)result=rig_light_prepare(rig,declaration);
    if(result==HENKA_SUCCESS)result=rig_joint_prepare(rig,declaration,joints,joint_count);
    if(result==HENKA_SUCCESS)*out=rig;
    else sandbox3d_route_visual_rig_destroy(rig);
    return result;
}
/* Use the existing preflighted local presentation batch to publish the
 * root and every animated joint together. Light pose updates are also
 * preflighted against the exact root normalization and revision budget;
 * the single-threaded scene cannot change between these commits. */
static henka_result rig_articulated_pose(sandbox3d_route_visual_rig* rig,henka_transform pose,
    const henka_camera* camera,double elapsed,bool restore)
{
    const size_t count=rig->joint_count+1U;
    if(count>(UINT64_MAX-1U)/2U ||
        !henka_scene_has_render_revision_capacity(rig->scene,(uint64_t)count*2U+1U))
        return HENKA_ERROR_LIMIT;
    if(!isfinite(elapsed) || elapsed<0.0)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_transform predicted=pose;predicted.rotation=henka_quat_normalize(predicted.rotation);
    if(camera && !close_position(henka_vec3_add(predicted.position,rig_seat(rig,predicted)),camera->position))
        return HENKA_ERROR_NUMERIC_RANGE;
    henka_result result=HENKA_SUCCESS;
    double root_speed=0.0;
    if(rig->has_speed_indicator && !restore && elapsed>0.0)
    {
        sandbox3d_route_point_motion motion={0};
        result=rig->adjustment?rig_adjusted_point_motion(rig,(henka_vec3){0},(henka_vec3){0,1,0},elapsed,&motion):
            route_point_from_pose(rig->heading,predicted,rig->offset,(henka_vec3){0},(henka_vec3){0,1,0},elapsed,&motion);
        if(result==HENKA_SUCCESS)root_speed=motion.root_speed;
    }
    if(result==HENKA_SUCCESS)result=rig_lights_prepare_pose(rig,predicted,restore || elapsed==0.0);
    for(size_t i=0U;result==HENKA_SUCCESS && i<count;++i)
    {
        henka_scene_object_info info={0};henka_interaction_desc interaction={0};
        result=henka_scene_get_entity_info(rig->scene,rig->pose_entities[i],&info);
        if(result==HENKA_SUCCESS)result=henka_scene_get_entity_interaction(rig->scene,rig->pose_entities[i],&interaction);
        if(result!=HENKA_SUCCESS)break;
        const size_t member=i?rig->joint_members[i-1U]:0U;
        henka_transform next=i?rig->members[member].local:pose;
        rig->previous_poses[i]=i?rig->members[member].expected:rig->expected;
        if(i && !restore && elapsed>0.0)
        {
            const sandbox3d_route_rig_articulation* joint=&rig->joint_defs[i-1U];
            double fraction=0.0;
            if(joint->mode==SANDBOX3D_ROUTE_RIG_SPEED_INDICATOR)
                fraction=root_speed>=joint->parameter?1.0:root_speed/joint->parameter;
            else
            {
                const double phase=fmod(elapsed,joint->parameter)/joint->parameter;
                fraction=0.5*(1.0-cos(6.28318530717958647692*phase));
            }
            const float angle=(float)((double)joint->radians*fraction);
            if(angle!=0.0f)next.rotation=henka_quat_multiply(next.rotation,
                henka_quat_from_axis_angle(joint->axis,angle));
        }
        rig->pose_updates[i]=(henka_scene_entity_presentation_update){
            .name=info.name,.transform=next,.visible=info.visible,.interaction=interaction};
    }
    if(result!=HENKA_SUCCESS)return result;
    result=henka_scene_apply_entity_local_presentation_batch(rig->scene,rig->pose_entities,rig->pose_updates,count);
    if(result!=HENKA_SUCCESS)return result; /* preflight failure leaves entire hierarchy unchanged */
    result=henka_scene_get_entity_local_transform(rig->scene,rig->root,&rig->expected);
    if(result==HENKA_SUCCESS && !same_transform(rig->expected,predicted))result=HENKA_ERROR_INVALID_STATE;
    for(size_t i=0U;result==HENKA_SUCCESS && i<rig->joint_count;++i)
    {
        sandbox3d_route_rig_member* member=&rig->members[rig->joint_members[i]];
        result=henka_scene_get_entity_local_transform(rig->scene,member->entity,&member->expected);
        if(result==HENKA_SUCCESS && (restore || elapsed==0.0) && !same_transform(member->expected,member->local))
            result=HENKA_ERROR_INVALID_STATE;
    }
    if(result==HENKA_SUCCESS)result=rig_lights_publish(rig);
    if(result!=HENKA_SUCCESS)
    {
        /* Defensive rollback of a violated commit invariant. Each original
         * pose was validated under this hierarchy, capacity covers rollback,
         * setters allocate nothing, and no render occurs inside this call. */
        for(size_t i=count;i>0U;--i)
        {
            const size_t at=i-1U;
            const henka_result rolled=henka_scene_set_entity_local_transform(rig->scene,
                rig->pose_entities[at],rig->previous_poses[at]);
            if(rolled!=HENKA_SUCCESS)return rolled;
        }
        rig->expected=rig->previous_poses[0];
        for(size_t i=0U;i<rig->joint_count;++i)
            rig->members[rig->joint_members[i]].expected=rig->previous_poses[i+1U];
    }
    return result;
}

henka_result sandbox3d_route_visual_rig_sample_point_motion(const sandbox3d_route_visual_rig* rig,
    henka_vec3 local_point,henka_vec3 local_axis,double elapsed,sandbox3d_route_point_motion* out)
{
    if(!rig || !out)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=sandbox3d_route_visual_rig_validate(rig);
    if(result!=HENKA_SUCCESS)return result;
    return rig->adjustment?rig_adjusted_point_motion(rig,local_point,local_axis,elapsed,out):
        sandbox3d_route_path_point_motion(rig->heading,rig->original,rig->offset,
            local_point,local_axis,elapsed,out);
}

henka_result sandbox3d_route_visual_rig_apply(sandbox3d_route_visual_rig* rig,const henka_camera* camera,double elapsed)
{
    if(!rig)return HENKA_SUCCESS;
    if(!camera)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=sandbox3d_route_visual_rig_validate(rig);
    henka_camera heading=*camera;
    if(result==HENKA_SUCCESS)result=henka_camera_path_sample(rig->heading,elapsed,&heading);
    if(result!=HENKA_SUCCESS)return result;
    henka_transform pose=rig->original;
    if(rig->adjustment)
    {
        result=rig_adjusted_pose(rig,elapsed,&pose,NULL,NULL);
        if(result!=HENKA_SUCCESS)return result;
    }
    else if(elapsed!=0.0)
    {
        pose.rotation=rig_rotation(heading.yaw_radians,heading.pitch_radians,heading.roll_radians);
        pose.position=henka_vec3_subtract(camera->position,rig_seat(rig,pose));
    }
    if(!close_position(henka_vec3_add(pose.position,rig_seat(rig,pose)),camera->position))
        return HENKA_ERROR_NUMERIC_RANGE;
    if(rig->joint_count)return rig_articulated_pose(rig,pose,camera,elapsed,false);
    const henka_transform previous=rig->expected;
    if(rig->light_count)
    {
        if(!henka_scene_has_render_revision_capacity(rig->scene,3U))return HENKA_ERROR_LIMIT;
        result=rig_lights_prepare_pose(rig,pose,elapsed==0.0);
        if(result!=HENKA_SUCCESS)return result;
    }
    result=henka_scene_set_entity_transform(rig->scene,rig->root,pose);
    const bool root_published=result==HENKA_SUCCESS;
    if(result==HENKA_SUCCESS)result=henka_scene_get_entity_local_transform(rig->scene,rig->root,&rig->expected);
    if(result==HENKA_SUCCESS && !close_position(henka_vec3_add(rig->expected.position,rig_seat(rig,rig->expected)),camera->position))
        result=HENKA_ERROR_NUMERIC_RANGE;
    /* Derive from the actual sanitized root, not a parallel pose authority. */
    if(result==HENKA_SUCCESS && rig->light_count)result=rig_lights_prepare_pose(rig,rig->expected,elapsed==0.0);
    if(result==HENKA_SUCCESS && rig->light_count)result=rig_lights_publish(rig);
    if(result!=HENKA_SUCCESS && root_published && rig->light_count)
    {
        const henka_result rollback=henka_scene_set_entity_transform(rig->scene,rig->root,previous);
        if(rollback!=HENKA_SUCCESS)return rollback;
        if(henka_scene_get_entity_local_transform(rig->scene,rig->root,&rig->expected)!=HENKA_SUCCESS ||
            !same_transform(rig->expected,previous))return HENKA_ERROR_INVALID_STATE;
    }
    return result;
}
henka_result sandbox3d_route_visual_rig_restore(sandbox3d_route_visual_rig* rig)
{
    if(!rig)return HENKA_SUCCESS;
    henka_result result=sandbox3d_route_visual_rig_validate(rig);
    if(result==HENKA_SUCCESS && rig->joint_count)
    {
        bool already_restored=same_transform(rig->expected,rig->original);
        for(size_t i=0U;already_restored && i<rig->joint_count;++i)
        {
            const sandbox3d_route_rig_member* member=&rig->members[rig->joint_members[i]];
            already_restored=same_transform(member->expected,member->local);
        }
        for(size_t i=0U;already_restored && i<rig->light_count;++i)
            already_restored=same_light(rig->light_updates[i].expected,rig->light_originals[i]);
        if(already_restored)return HENKA_SUCCESS;
        return rig_articulated_pose(rig,rig->original,NULL,0.0,true);
    }
    if(result==HENKA_SUCCESS && rig->light_count)
    {
        if(!henka_scene_has_render_revision_capacity(rig->scene,3U))return HENKA_ERROR_LIMIT;
        result=rig_lights_prepare_pose(rig,rig->original,true);
    }
    const henka_transform previous=rig->expected;
    bool root_published=false;
    if(result==HENKA_SUCCESS && !same_transform(rig->expected,rig->original))
    {
        result=henka_scene_set_entity_transform(rig->scene,rig->root,rig->original);
        root_published=result==HENKA_SUCCESS;
        if(result==HENKA_SUCCESS)result=henka_scene_get_entity_local_transform(rig->scene,rig->root,&rig->expected);
        if(result==HENKA_SUCCESS && !same_transform(rig->expected,rig->original))result=HENKA_ERROR_INVALID_STATE;
    }
    if(result==HENKA_SUCCESS && rig->light_count)result=rig_lights_publish(rig);
    if(result!=HENKA_SUCCESS && root_published && rig->light_count)
    {
        const henka_result rollback=henka_scene_set_entity_transform(rig->scene,rig->root,previous);
        if(rollback!=HENKA_SUCCESS)return rollback;
        if(henka_scene_get_entity_local_transform(rig->scene,rig->root,&rig->expected)!=HENKA_SUCCESS ||
            !same_transform(rig->expected,previous))return HENKA_ERROR_INVALID_STATE;
    }
    return result;
}

henka_result sandbox3d_route_travel_validate_condition(
    const sandbox3d_route_travel* declaration,bool project_enabled,
    const henka_script_project_state_grant* source_grants,size_t source_grant_count,
    henka_script_state_identity requester,uint32_t requester_key,
    henka_script_state_value_type expected)
{
    if (!declaration || !requester.entity_id || !requester.behavior_id || !requester_key ||
        (expected!=HENKA_SCRIPT_STATE_VALUE_BOOL && expected!=HENKA_SCRIPT_STATE_VALUE_I32))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (!declaration->project_condition) return HENKA_SUCCESS;
    if (!declaration->scope_declared || !project_enabled) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=henka_script_project_state_validate_grants(source_grants,source_grant_count);
    if (result!=HENKA_SUCCESS) return result;
    const henka_script_project_state_grant* grant=henka_script_project_state_find_grant(
        source_grants,source_grant_count,requester,requester_key);
    return grant && grant->type==expected ? HENKA_SUCCESS : HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result sandbox3d_route_travel_project_condition(
    const sandbox3d_route_travel* declaration,bool project_enabled,
    const henka_script_project_state_grant* source_grants,size_t source_grant_count,
    const henka_script_state_store* project_state,
    henka_script_state_identity requester,uint32_t requester_key,
    henka_script_state_value expected,bool* allowed)
{
    if (!allowed) return HENKA_ERROR_INVALID_ARGUMENT;
    *allowed=false;
    if (!declaration || !declaration->project_condition || !project_state)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=sandbox3d_route_travel_validate_condition(declaration,project_enabled,
        source_grants,source_grant_count,requester,requester_key,expected.type);
    if (result!=HENKA_SUCCESS) return result;
    const henka_script_project_state_grant* grant=henka_script_project_state_find_grant(
        source_grants,source_grant_count,requester,requester_key);
    henka_script_state_value actual={0};bool present=false;
    result=henka_script_project_state_read_grant(project_state,grant,expected.type,&actual,&present);
    if (result==HENKA_SUCCESS && present)
        *allowed=expected.type==HENKA_SCRIPT_STATE_VALUE_BOOL ?
            actual.as.boolean==expected.as.boolean : actual.as.i32==expected.as.i32;
    return result;
}
