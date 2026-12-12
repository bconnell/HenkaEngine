#include "preview_catalog.h"
#include <locale.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);goto cleanup;}} while (0)
int main(void)
{
    const char* path="catalog-preview-regression.hstr";
    char* args[]={"preview",".","catalog-preview-regression.hstr","2451545","2451545","0","0","--frames","100000"};
    char* capture_args[]={"preview",".","catalog.hstr","2451545","2451545","0","0","--frames","2","--capture","preview.bmp"};
    char* no_frames_capture_args[]={"preview",".","catalog.hstr","2451545","2451545","0","0","--capture","preview.bmp"};
    char* duplicate_capture_args[]={"preview",".","catalog.hstr","2451545","2451545","0","0","--frames","2","--capture","preview.bmp","--capture","other.bmp"};
    star_preview_options options={0};
    star_preview_options capture_options={0};
    star_preview_catalog cached={0},replacement={0};
    bool owns=false;
    int result=1;
    CHECK(setlocale(LC_NUMERIC,"C")!=NULL);
    CHECK(star_preview_parse(9,args,&options) && options.frames==100000U);
    args[8]="100001";CHECK(!star_preview_parse(9,args,&options) && options.frames==100000U);
    args[8]="0";CHECK(!star_preview_parse(9,args,&options));
    CHECK(star_preview_parse(11,capture_args,&capture_options) && capture_options.frames==2U &&
        strcmp(capture_options.capture_path,"preview.bmp")==0);
    CHECK(!star_preview_parse(9,no_frames_capture_args,&capture_options) && capture_options.frames==2U &&
        strcmp(capture_options.capture_path,"preview.bmp")==0);
    CHECK(!star_preview_parse(13,duplicate_capture_args,&capture_options) && capture_options.frames==2U &&
        strcmp(capture_options.capture_path,"preview.bmp")==0);
    CHECK(!star_preview_parse(10,capture_args,&capture_options) && capture_options.frames==2U &&
        strcmp(capture_options.capture_path,"preview.bmp")==0);
    args[3]="NaN";CHECK(!star_preview_parse(7,args,&options));
    args[3]="2451545";args[5]="91";CHECK(!star_preview_parse(7,args,&options));
    args[5]="0";CHECK(star_preview_parse(7,args,&options) && options.frames==0U);
    henka_star_frame frame;
    CHECK(henka_star_frame_evaluate(2451545,0,0,&frame)==HENKA_SUCCESS);
    const henka_star_catalog_entry stars[]={{1,frame.sidereal_degrees,0,0},
        {2,fmod(frame.sidereal_degrees+180.0,360.0),0,0},{3,frame.sidereal_degrees,0,9}};
    unsigned char wire[100];
    CHECK(henka_star_catalog_asset_create(stars,3,".",path,wire,sizeof(wire))==HENKA_SUCCESS);owns=true;
    float pixels[8U*4U*4U],prior[8U*4U*4U];size_t count=99;
    CHECK(star_preview_load_pixels(&options,8,4,pixels,128,&count)==HENKA_SUCCESS && count==1U);
    double flux=0;
    for (size_t i=0;i<128U;i+=4U)
    {
        CHECK(pixels[i+3U]==1.0f);
        if (i>=32U) CHECK(pixels[i]==STAR_PREVIEW_BACKGROUND);
        flux+=(double)pixels[i]-STAR_PREVIEW_BACKGROUND;
    }
    CHECK(fabs(flux-STAR_PREVIEW_FLUX_SCALE)<1e-5);
    memcpy(prior,pixels,sizeof(pixels));count=99;
    CHECK(star_preview_load_pixels(&options,8,4,pixels,127,&count)==HENKA_ERROR_LIMIT && count==99 && memcmp(prior,pixels,sizeof(pixels))==0);
    CHECK(star_preview_catalog_load(&options,&cached)==HENKA_SUCCESS && cached.count==3U);
    henka_star_catalog_entry* const identity=cached.entries;
    CHECK(star_preview_catalog_load(&options,&cached)==HENKA_ERROR_INVALID_ARGUMENT && cached.entries==identity && cached.count==3U);
    CHECK(remove(path)==0);owns=false;
    CHECK(star_preview_load_pixels(&options,8,4,pixels,128,&count)!=HENKA_SUCCESS && count==99 && memcmp(prior,pixels,sizeof(pixels))==0);
    CHECK(star_preview_catalog_load(&options,&replacement)!=HENKA_SUCCESS && !replacement.entries && replacement.count==0U);
    CHECK(star_preview_render_pixels(&options,&cached,8,4,pixels,128,&count)==HENKA_SUCCESS && count==1U && memcmp(prior,pixels,sizeof(pixels))==0);
    const henka_star_catalog_entry changed={1,frame.sidereal_degrees,0,2};
    CHECK(henka_star_catalog_asset_create(&changed,1,".",path,wire,sizeof(wire))==HENKA_SUCCESS);owns=true;
    CHECK(star_preview_catalog_load(&options,&replacement)==HENKA_SUCCESS && replacement.count==1U);
    CHECK(star_preview_render_pixels(&options,&replacement,8,4,pixels,128,&count)==HENKA_SUCCESS && count==1U && memcmp(prior,pixels,sizeof(pixels))!=0);
    CHECK(star_preview_render_pixels(&options,&cached,8,4,pixels,128,&count)==HENKA_SUCCESS && count==1U && memcmp(prior,pixels,sizeof(pixels))==0);
    CHECK(star_preview_load_pixels(&options,8,4,NULL,128,&count)==HENKA_ERROR_INVALID_ARGUMENT);
    puts("Catalog preview: HSTR loading, immutable snapshot, rejected reload, replacement and failure preservation passed");result=0;
cleanup:
    star_preview_catalog_destroy(&replacement);
    star_preview_catalog_destroy(&cached);
    if (owns) (void)remove(path);
    return result;
}
