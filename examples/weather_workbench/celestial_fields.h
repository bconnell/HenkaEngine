#ifndef HENKA_CELESTIAL_FIELDS_H
#define HENKA_CELESTIAL_FIELDS_H

#include <henka/celestial_clock.h>
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CELESTIAL_FIELD_COUNT 6U
#define CELESTIAL_FIELD_CAPACITY 32U
typedef struct celestial_fields
{
    char value[CELESTIAL_FIELD_COUNT][CELESTIAL_FIELD_CAPACITY];
} celestial_fields;

static inline void celestial_fields_format(celestial_fields* fields, const henka_celestial_clock* c)
{
    (void)snprintf(fields->value[0],CELESTIAL_FIELD_CAPACITY,"%.17g",c->epoch_julian_date);
    (void)snprintf(fields->value[1],CELESTIAL_FIELD_CAPACITY,"%.17g",c->latitude_degrees);
    (void)snprintf(fields->value[2],CELESTIAL_FIELD_CAPACITY,"%.17g",c->longitude_degrees);
    (void)snprintf(fields->value[3],CELESTIAL_FIELD_CAPACITY,"%.9g",(double)c->peak_sun_intensity);
    (void)snprintf(fields->value[4],CELESTIAL_FIELD_CAPACITY,"%.9g",(double)c->full_moon_intensity);
    (void)snprintf(fields->value[5],CELESTIAL_FIELD_CAPACITY,"%" PRId64,c->offset_seconds);
}

static inline henka_result celestial_fields_parse(const celestial_fields* fields, henka_celestial_clock* out)
{
    double values[5];
    char* end;
    if (fields == NULL || out == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<CELESTIAL_FIELD_COUNT;++i)
    {
        const char* s=fields->value[i];
        const char* limit=memchr(s,'\0',CELESTIAL_FIELD_CAPACITY);
        if (limit == NULL || limit == s) return HENKA_ERROR_INVALID_ARGUMENT;
        for (const char* p=s;p<limit;++p)
            if ((*p<'0' || *p>'9') && *p!='+' && *p!='-' &&
                (i==5U || (*p!='.' && *p!='e' && *p!='E')))
                return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t i=0;i<5U;++i)
    {
        errno=0;
        values[i]=strtod(fields->value[i],&end);
        if (errno==ERANGE || end==fields->value[i] || *end || !isfinite(values[i]))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    errno=0;
    const intmax_t offset=strtoimax(fields->value[5],&end,10);
    if (errno==ERANGE || end==fields->value[5] || *end || offset<INT64_MIN || offset>INT64_MAX ||
        values[3]<0.0 || values[3]>64.0 || values[4]<0.0 || values[4]>16.0)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_celestial_clock candidate={values[0],values[1],values[2],
        (float)values[3],(float)values[4],(int64_t)offset};
    henka_celestial_sample sample;
    const henka_result r=henka_celestial_clock_sample(&candidate,candidate.offset_seconds,&sample);
    if (r==HENKA_SUCCESS) *out=candidate;
    return r;
}

#endif
