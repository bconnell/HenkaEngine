#include <henka/video.h>
#include <henka/memory.h>

struct henka_video_player
{
    henka_video_clip* clip;
    henka_texture* texture;
    unsigned char* pixels;
    size_t pixel_bytes;
    uint64_t time_us,duration_us;
    uint32_t frame;
    bool playing,looping;
};
static bool duration(const henka_video_info* i,uint64_t* out)
{
    /* Divide before multiplying; the remainder product is at most two u32s. */
    const uint64_t unit=(uint64_t)i->scale*UINT64_C(1000000);
    const uint64_t divisor=i->rate;
    const uint64_t whole=unit/divisor,rem=unit%divisor;
    if(whole>UINT64_MAX/i->frame_count)return false;
    const uint64_t base=whole*i->frame_count,tail=rem*i->frame_count;
    const uint64_t extra=tail/divisor+(tail%divisor!=0U?1U:0U);
    if(base>UINT64_MAX-extra)return false;
    *out=base+extra;return *out!=0U;
}
henka_result henka_video_player_create(henka_engine* engine,henka_video_clip* clip,
    const henka_texture_descriptor* desc,bool looping,henka_video_player** out)
{
    if(out)*out=NULL;
    if(!engine||!clip||!desc||!out||henka_texture_descriptor_validate(desc)!=HENKA_SUCCESS||
        desc->generate_mipmaps||desc->vertical_flip||desc->min_filter==HENKA_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_video_info info={0};henka_result r=henka_video_get_info(clip,&info);
    if(r!=HENKA_SUCCESS)return r;
    uint64_t length=0;if(!duration(&info,&length))return HENKA_ERROR_LIMIT;
    henka_video_player* p=henka_calloc(1U,sizeof(*p));if(!p)return HENKA_ERROR_OUT_OF_MEMORY;
    p->clip=clip;p->duration_us=length;p->looping=looping;p->pixel_bytes=info.rgba8_frame_bytes;
    p->pixels=henka_malloc(p->pixel_bytes);
    if(!p->pixels)r=HENKA_ERROR_OUT_OF_MEMORY;
    if(r==HENKA_SUCCESS)r=henka_video_read_rgba8(clip,0,p->pixels,p->pixel_bytes);
    if(r==HENKA_SUCCESS)r=henka_texture_create_stream_rgba8(engine,info.width,info.height,
        p->pixels,p->pixel_bytes,desc,&p->texture);
    if(r!=HENKA_SUCCESS){henka_video_player_destroy(p);return r;}
    *out=p;return HENKA_SUCCESS;
}
void henka_video_player_destroy(henka_video_player* p)
{if(p){henka_texture_destroy(p->texture);henka_free(p->pixels);henka_free(p);}}
henka_result henka_video_player_get_view(const henka_video_player* p,henka_video_player_view* out)
{
    if(!p||!out)return HENKA_ERROR_INVALID_ARGUMENT;
    *out=(henka_video_player_view){p->texture,p->time_us,p->duration_us,p->frame,p->playing,p->looping};
    return HENKA_SUCCESS;
}
henka_result henka_video_player_set_playing(henka_video_player* p,bool playing)
{
    if(!p)return HENKA_ERROR_INVALID_ARGUMENT;
    if(playing&&p->time_us==p->duration_us)return HENKA_ERROR_INVALID_STATE; /* seek to restart */
    p->playing=playing;return HENKA_SUCCESS;
}
henka_result henka_video_player_seek_us(henka_video_player* p,uint64_t time)
{
    if(!p)return HENKA_ERROR_INVALID_ARGUMENT;
    if(time>p->duration_us)time=p->duration_us;
    uint32_t frame=0;henka_result r=henka_video_frame_at_us(p->clip,time,&frame);
    if(r!=HENKA_SUCCESS)return r;
    /* No redundant decode/upload for timestamps within the same frame. */
    if(frame!=p->frame)
    {
        r=henka_video_read_rgba8(p->clip,frame,p->pixels,p->pixel_bytes);
        if(r==HENKA_SUCCESS)r=henka_texture_stream_rgba8_update(p->texture,p->pixels,p->pixel_bytes);
        if(r!=HENKA_SUCCESS)return r;
    }
    p->frame=frame;p->time_us=time;
    if(time==p->duration_us)p->playing=false;
    return HENKA_SUCCESS;
}
henka_result henka_video_player_advance_us(henka_video_player* p,uint64_t elapsed)
{
    if(!p)return HENKA_ERROR_INVALID_ARGUMENT;
    if(!p->playing)return HENKA_SUCCESS;
    uint64_t target=0;
    if(p->looping)
    {
        const uint64_t moved=elapsed%p->duration_us;
        target=p->time_us>=p->duration_us-moved?
            p->time_us-(p->duration_us-moved):p->time_us+moved;
    }
    else
    {
        const uint64_t remaining=p->duration_us-p->time_us;
        target=elapsed>=remaining?p->duration_us:p->time_us+elapsed;
    }
    return henka_video_player_seek_us(p,target);
}
