#include <henka/henka.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "video_avi_fixture.inc"
static void write_new(const char* path,const unsigned char* data,size_t n)
{
    FILE* f=NULL;
#ifdef _WIN32
    assert(fopen_s(&f,path,"wbx")==0);
#else
    f=fopen(path,"wbx");assert(f);
#endif
    assert(fwrite(data,1U,n,f)==n&&fclose(f)==0);
}
static void assert_color(const unsigned char* p,bool red)
{
    for(size_t i=0;i<32U*32U;++i)
    {
        const unsigned dominant=p[i*4U+(red?0U:2U)];
        assert(dominant>220U&&p[i*4U+1U]<25U&&p[i*4U+(red?2U:0U)]<25U&&p[i*4U+3U]==255U);
    }
}
int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const char* valid="native-video-fixture.avi",*bad="native-video-invalid.avi",*truncated="native-video-truncated.avi",*mismatch="native-video-mismatch.avi";
    write_new(valid,avi_fixture,sizeof(avi_fixture));
    unsigned char invalid[sizeof(avi_fixture)];memcpy(invalid,avi_fixture,sizeof invalid);
    /* Locate the actual first media chunk and corrupt its JPEG marker,
       preserving the RIFF/index structure so decode must reject it. */
    size_t marker=0U;
    for(size_t i=0U;i+12U<=sizeof invalid;++i)if(!memcmp(invalid+i,"00dc",4U)){marker=i+8U;break;}
    assert(marker);invalid[marker]=0U;write_new(bad,invalid,sizeof invalid);
    write_new(truncated,avi_fixture,sizeof(avi_fixture)-1U);
    memcpy(invalid,avi_fixture,sizeof invalid);size_t avih=0U;
    for(size_t i=0U;i+24U<=sizeof invalid;++i)if(!memcmp(invalid+i,"avih",4U)){avih=i+8U;break;}
    assert(avih);invalid[avih+16U]=5U;write_new(mismatch,invalid,sizeof invalid);
    henka_video_clip* v=NULL;assert(henka_video_open_mjpeg_avi(".","../native-video-fixture.avi",&v)!=HENKA_SUCCESS&&!v);
    assert(henka_video_open_mjpeg_avi(".",truncated,&v)!=HENKA_SUCCESS&&!v);
    assert(henka_video_open_mjpeg_avi(".",mismatch,&v)!=HENKA_SUCCESS&&!v);
    assert(henka_video_open_mjpeg_avi(".",valid,&v)==HENKA_SUCCESS);
    henka_video_info info={0};assert(henka_video_get_info(v,&info)==HENKA_SUCCESS);
    assert(info.width==32&&info.height==32&&info.frame_count==4U&&info.scale==1U&&info.rate==2U&&info.rgba8_frame_bytes==4096U);
    uint32_t frame=999U;
    assert(henka_video_frame_at_us(v,0U,&frame)==HENKA_SUCCESS&&frame==0U);
    assert(henka_video_frame_at_us(v,499999U,&frame)==HENKA_SUCCESS&&frame==0U);
    assert(henka_video_frame_at_us(v,500000U,&frame)==HENKA_SUCCESS&&frame==1U);
    assert(henka_video_frame_at_us(v,1000000U,&frame)==HENKA_SUCCESS&&frame==2U);
    assert(henka_video_frame_at_us(v,UINT64_MAX,&frame)==HENKA_SUCCESS&&frame==3U);
    unsigned char pixels[4096];
    /* Real codec output; seek back and forth, no resident whole movie. */
    for(uint32_t i=0;i<4U;++i){assert(henka_video_read_rgba8(v,i,pixels,sizeof pixels)==HENKA_SUCCESS);assert_color(pixels,i<2U);}
    assert(henka_video_read_rgba8(v,0,pixels,sizeof pixels)==HENKA_SUCCESS);assert_color(pixels,true);
    unsigned char prior[sizeof pixels];memcpy(prior,pixels,sizeof prior);
    assert(henka_video_read_rgba8(v,4U,pixels,sizeof pixels)==HENKA_ERROR_INVALID_ARGUMENT&&!memcmp(pixels,prior,sizeof prior));
    assert(henka_video_read_rgba8(v,1U,pixels,sizeof pixels-1U)==HENKA_ERROR_INVALID_ARGUMENT&&!memcmp(pixels,prior,sizeof prior));
    henka_video_close(v);v=NULL;
    assert(henka_video_open_mjpeg_avi(".",bad,&v)==HENKA_SUCCESS);
    assert(henka_video_read_rgba8(v,0,pixels,sizeof pixels)==HENKA_ERROR_ASSET_SOURCE&&!memcmp(pixels,prior,sizeof prior));
    assert(henka_video_read_rgba8(v,3,pixels,sizeof pixels)==HENKA_SUCCESS);assert_color(pixels,false);
    henka_video_close(v);v=NULL;
    /* Maximum-width rational rate/scale stresses the clock remainder
       arithmetic without requiring a nonportable 128-bit integer. */
    memcpy(invalid,avi_fixture,sizeof invalid);size_t strh=0U;
    for(size_t i=0U;i+52U<=sizeof invalid;++i)if(!memcmp(invalid+i,"strh",4U)){strh=i+8U;break;}
    assert(strh);
    memset(invalid+strh+20U,255,8U); /* scale=rate=UINT32_MAX => 1 fps */
    invalid[avih]=0x40U;invalid[avih+1U]=0x42U;invalid[avih+2U]=0x0fU;invalid[avih+3U]=0U;
    assert(remove(mismatch)==0);write_new(mismatch,invalid,sizeof invalid);
    assert(henka_video_open_mjpeg_avi(".",mismatch,&v)==HENKA_SUCCESS);
    assert(henka_video_frame_at_us(v,1999999U,&frame)==HENKA_SUCCESS&&frame==1U);
    assert(henka_video_frame_at_us(v,UINT64_C(4294967294999999),&frame)==HENKA_SUCCESS&&frame==3U);
    henka_video_close(v);
    assert(remove(valid)==0&&remove(bad)==0&&remove(truncated)==0&&remove(mismatch)==0);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("Native MJPEG AVI decode: 4 real frames, random access, exact rational clock, malformed/escape rejection PASS");return 0;
}
