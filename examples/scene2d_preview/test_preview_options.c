#include "preview_options.h"
#include <stdio.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)
int main(void)
{
    char* basic[]={"preview",".","scene.hscene"};
    char* combined[]={"preview",".","scene.hscene","--tiles","layer.h2tm","atlas.png","16","32","--frames","100000"};
    char* edit[]={"preview",".","scene.hscene","--edit","--tiles","layer.h2tm","atlas.png","1","16384"};
    char* conflict[]={"preview",".","scene.hscene","--edit","--frames","1"};
    char* duplicate[]={"preview",".","scene.hscene","--frames","1","--frames","2"};
    preview_options p={0};
    CHECK(preview_parse_options(3,basic,&p) && !p.editing && !p.frames && !p.tile_path);
    CHECK(preview_parse_options(10,combined,&p) && p.frames==100000 && p.tile_width==16 && p.tile_height==32 && strcmp(p.atlas_path,"atlas.png")==0);
    CHECK(preview_parse_options(9,edit,&p) && p.editing && !p.frames && p.tile_height==16384);
    CHECK(!preview_parse_options(6,conflict,&p) && p.editing && p.tile_height==16384);
    CHECK(!preview_parse_options(7,duplicate,&p) && p.editing);
    for (int n=4;n<=7;++n) CHECK(!preview_parse_options(n,combined,&p) && p.editing);
    combined[6]="16385";CHECK(!preview_parse_options(10,combined,&p) && p.editing);
    combined[6]="-1";CHECK(!preview_parse_options(10,combined,&p));
    combined[6]="000000";CHECK(!preview_parse_options(10,combined,&p));
    combined[6]="16";combined[9]="0";CHECK(!preview_parse_options(10,combined,&p));
    combined[9]="1";CHECK(preview_parse_options(10,combined,&p) && p.frames==1);
    puts("Preview options: old invocation, composed edit/automation, bounds and conflicts passed");return 0;
}
