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
    *declaration=(sandbox3d_route_travel){0};
}

static bool exact_pose(const henka_camera_path_key* key,const henka_camera* camera)
{
    return key->position.x==camera->position.x && key->position.y==camera->position.y &&
        key->position.z==camera->position.z && key->yaw_radians==camera->yaw_radians &&
        key->pitch_radians==camera->pitch_radians && key->roll_radians==camera->roll_radians;
}

static henka_result compile_path(const sandbox3d_route_travel* declaration,
    const henka_camera* live_camera,henka_camera_path** out_path)
{
    if (!declaration || !out_path) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!declaration->key_count)
    {
        if (declaration->entry_declared) return HENKA_ERROR_INVALID_ARGUMENT;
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
    if (result==HENKA_SUCCESS && live_camera && !prefix && !exact_pose(&ordered[0],live_camera))
        result=HENKA_ERROR_INVALID_STATE;
    if (result==HENKA_SUCCESS && prefix)
    {
        ordered[0]=(henka_camera_path_key){0,live_camera->position,live_camera->yaw_radians,
            live_camera->pitch_radians,live_camera->roll_radians,HENKA_CAMERA_PATH_EASE_IN_OUT};
        for (size_t i=prefix;i<count+prefix;++i) ordered[i].seconds+=declaration->entry_seconds;
    }
    if (result==HENKA_SUCCESS) result=henka_camera_path_create(ordered,count+prefix,out_path);
    henka_free(ordered);
    return result;
}

henka_result sandbox3d_route_travel_compile(const sandbox3d_route_travel* declaration,
    henka_camera_path** out_path)
{
    return compile_path(declaration,NULL,out_path);
}

henka_result sandbox3d_route_travel_compile_entry(const sandbox3d_route_travel* declaration,
    const henka_camera* live_camera,henka_camera_path** out_path)
{
    if (!henka_camera_is_valid(live_camera)) return HENKA_ERROR_INVALID_ARGUMENT;
    return compile_path(declaration,live_camera,out_path);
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
