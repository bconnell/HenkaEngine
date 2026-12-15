#ifndef HENKA_PREVIEW_OPTIONS_H
#define HENKA_PREVIEW_OPTIONS_H
#include "frame_limit.h"
#include <string.h>
typedef struct preview_options {
    bool editing;
    uint32_t frames,tile_width,tile_height;
    const char* tile_path;
    const char* atlas_path;
} preview_options;
static inline bool preview_parse_tile_dimension(const char* text,uint32_t* out)
{
    uint32_t value=0U;
    if (!text || !*text || !out) return false;
    for (size_t i=0U;text[i];++i)
    {
        if (i>=5U || text[i]<'0' || text[i]>'9') return false;
        const uint32_t d=(uint32_t)(text[i]-'0');
        if (value>(UINT32_C(16384)-d)/10U) return false;
        value=value*10U+d;
    }
    if (!value) return false;
    *out=value;return true;
}
/* Root and scene are mandatory. Options can appear in either order;
 * repeated options and edit/automation combinations are rejected. */
static inline bool preview_parse_options(int argc,char* const* argv,preview_options* out)
{
    if (!out || !argv || argc<3 || argc>10 || !argv[1] || !*argv[1] || !argv[2] || !*argv[2]) return false;
    preview_options next={0};
    for (int i=3;i<argc;)
    {
        if (!argv[i]) return false;
        if (strcmp(argv[i],"--edit")==0)
        {
            if (next.editing || next.frames) return false;
            next.editing=true;++i;
        }
        else if (strcmp(argv[i],"--frames")==0)
        {
            if (next.editing || next.frames || i+1>=argc || !preview_parse_frame_limit(argv[i+1],&next.frames)) return false;
            i+=2;
        }
        else if (strcmp(argv[i],"--tiles")==0)
        {
            if (next.tile_path || i+4>=argc || !argv[i+1] || !*argv[i+1] || !argv[i+2] || !*argv[i+2] ||
                !preview_parse_tile_dimension(argv[i+3],&next.tile_width) ||
                !preview_parse_tile_dimension(argv[i+4],&next.tile_height)) return false;
            next.tile_path=argv[i+1];next.atlas_path=argv[i+2];i+=5;
        }
        else return false;
    }
    *out=next;return true;
}
#endif
