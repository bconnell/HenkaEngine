#ifndef HENKA_STAR_PREVIEW_OBSERVATION_H
#define HENKA_STAR_PREVIEW_OBSERVATION_H
#include <henka/star_catalog_raster.h>
#include <henka/solar_position.h>
#include "../star_catalog_import/star_catalog_csv.h"

#define STAR_PREVIEW_WIDTH 1024U
#define STAR_PREVIEW_HEIGHT (STAR_PREVIEW_WIDTH/2U)
#define STAR_PREVIEW_BACKGROUND 0.001f
#define STAR_PREVIEW_FLUX_SCALE 12.0f

typedef struct star_preview_options {
    const char* root;
    const char* path;
    const char* capture_path;
    double tt,ut1,latitude,longitude;
    uint32_t frames;
    float magnitude,flux_scale;
    bool atmospheric,twilight;
    henka_star_raster_atmosphere atmosphere;
} star_preview_options;

static inline bool star_preview_number(const char* text,double lo,double hi,float* out)
{
    double value;
    if (!text || strlen(text)>64U || !csv_number(text,&value) || value<lo || value>hi) return false;
    *out=(float)value;return true;
}

static inline bool star_preview_date_valid(const star_preview_options* o)
{
    henka_star_frame frame;
    return o && henka_star_j2000_frame_evaluate(o->tt,o->ut1,o->latitude,o->longitude,&frame)==HENKA_SUCCESS;
}

/* C numeric locale is selected by the standalone tool, not by the engine. */
static inline bool star_preview_parse(int argc,char* const* argv,star_preview_options* out)
{
    if (!out || !argv || argc<7 || argc>20) return false;
    for (int i=1;i<argc;++i) if (!argv[i] || !*argv[i]) return false;
    star_preview_options next={0};
    next.root=argv[1];next.path=argv[2];
    next.magnitude=8.0f;next.flux_scale=STAR_PREVIEW_FLUX_SCALE;
    next.atmosphere=(henka_star_raster_atmosphere){0,0,1};
    for (int i=3;i<=6;++i) if (strlen(argv[i])>64U) return false;
    if (!csv_number(argv[3],&next.tt) || !csv_number(argv[4],&next.ut1) ||
        !csv_number(argv[5],&next.latitude) || !csv_number(argv[6],&next.longitude) ||
        !star_preview_date_valid(&next)) return false;
    bool magnitude_set=false,flux_set=false,capture_set=false;
    for (int i=7;i<argc;)
    {
        if (strcmp(argv[i],"--frames")==0)
        {
            uint64_t frames;
            if (next.frames || i+1>=argc || strlen(argv[i+1])>6U || !csv_id(argv[i+1],&frames) || frames>100000U) return false;
            next.frames=(uint32_t)frames;i+=2;
        }
        else if (strcmp(argv[i],"--capture")==0)
        {
            if (capture_set || i+1>=argc || !argv[i+1][0] || strncmp(argv[i+1],"--",2U)==0) return false;
            next.capture_path=argv[i+1];capture_set=true;i+=2;
        }
        else if (strcmp(argv[i],"--magnitude")==0)
        {
            if (magnitude_set || i+1>=argc || !star_preview_number(argv[i+1],-30,30,&next.magnitude)) return false;
            magnitude_set=true;i+=2;
        }
        else if (strcmp(argv[i],"--flux")==0)
        {
            if (flux_set || i+1>=argc || !star_preview_number(argv[i+1],0,65504,&next.flux_scale)) return false;
            flux_set=true;i+=2;
        }
        else if (strcmp(argv[i],"--atmosphere")==0)
        {
            if (next.atmospheric || i+3>=argc ||
                !star_preview_number(argv[i+1],0,8,&next.atmosphere.zenith_optical_depth) ||
                !star_preview_number(argv[i+2],0,1,&next.atmosphere.horizon_fade_sine) ||
                !star_preview_number(argv[i+3],0,1,&next.atmosphere.visibility)) return false;
            next.atmospheric=true;i+=4;
        }
        else if (strcmp(argv[i],"--twilight")==0)
        {
            if (next.twilight) return false;
            next.twilight=true;++i;
        }
        else return false;
    }
    if (capture_set && next.frames==0U) return false;
    *out=next;return true;
}

/* Advance both explicit time scales equally without conflating them.
 * No implicit system clock or cumulative playback. Reject rather than clamp
 * at the engine's supported date boundary. */
static inline bool star_preview_shift(const star_preview_options* in,int hours,star_preview_options* out)
{
    if (!out || !star_preview_date_valid(in) || hours < -24 || hours > 24) return false;
    star_preview_options next=*in;
    const double days=(double)hours/24.0;
    next.tt+=days;next.ut1+=days;
    if (!star_preview_date_valid(&next)) return false;
    *out=next;return true;
}

/* Artist-controlled night visibility: smoothstep between the geometric
 * horizon and -18 degrees solar elevation. This is not photometric sky
 * brightness or refraction. The Sun direction is an incident light ray. */
static inline henka_result star_preview_atmosphere(const star_preview_options* o,henka_star_raster_atmosphere* out)
{
    if (!o || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_star_raster_atmosphere next=o->atmosphere;
    if (o->twilight)
    {
        henka_solar_position sun;
        const henka_result r=henka_solar_position_evaluate(o->ut1,o->latitude,o->longitude,&sun);
        if (r!=HENKA_SUCCESS) return r;
        const double elevation=asin(fmax(-1.0,fmin(1.0,-(double)sun.direction.y)));
        const double t=fmax(0.0,fmin(1.0,-elevation/0.31415926535897932385));
        next.visibility=(float)(next.visibility*t*t*(3.0-2.0*t));
    }
    *out=next;return HENKA_SUCCESS;
}
#endif
