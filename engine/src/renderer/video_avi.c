#if !defined(_WIN32)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#endif
#include <henka/video.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include "../core/checked.h"
#include <stdio.h>
#include <string.h>
#include <stb_image.h>

typedef struct frame_entry { uint64_t offset; uint32_t length; } frame_entry;
struct henka_video_clip
{
    FILE* file;
    henka_video_info info;
    frame_entry* frames;
    size_t capacity, count;
    unsigned char* encoded;
    size_t encoded_capacity;
};
typedef struct avi_chunk { unsigned char id[4]; uint64_t data,end,next; } avi_chunk;
static uint32_t word(const unsigned char* p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static bool id_is(const unsigned char* id,const char* text){return !memcmp(id,text,4U);}
static bool seek_file(FILE* f,uint64_t off)
{
#ifdef _WIN32
    return off<=INT64_MAX&&_fseeki64(f,(int64_t)off,SEEK_SET)==0;
#else
    return off<=INT64_MAX&&fseeko(f,(off_t)off,SEEK_SET)==0;
#endif
}
static bool extent(FILE* f,uint64_t* out)
{
#ifdef _WIN32
    if(_fseeki64(f,0,SEEK_END)!=0)return false;
    const int64_t n=_ftelli64(f);
#else
    if(fseeko(f,0,SEEK_END)!=0)return false;
    const off_t n=ftello(f);
#endif
    if(n<0)return false;
    *out=(uint64_t)n;return true;
}
static bool read_at(FILE* f,uint64_t pos,void* buffer,size_t n)
{return seek_file(f,pos)&&fread(buffer,1U,n,f)==n;}
static bool chunk(FILE* f,uint64_t at,uint64_t limit,avi_chunk* out)
{
    unsigned char h[8];
    if(at>limit||limit-at<8U||!read_at(f,at,h,sizeof h))return false;
    const uint64_t n=word(h+4U),start=at+8U;
    if(n>limit-start||n+(n&1U)>limit-start)return false;
    memcpy(out->id,h,4U);out->data=start;out->end=start+n;out->next=out->end+(n&1U);
    return true;
}
static bool list_type(FILE* f,const avi_chunk* c,unsigned char* out)
{return id_is(c->id,"LIST")&&c->end-c->data>=4U&&read_at(f,c->data,out,4U);}
static bool read_header(FILE* f,const avi_chunk* c,unsigned char* data,size_t n)
{return c->end-c->data>=n&&read_at(f,c->data,data,n);}
static bool parse_stream(FILE* f,const avi_chunk* list,henka_video_info* info)
{
    bool header=false,format=false;
    int width=0,height=0;
    for(uint64_t at=list->data+4U;at<list->end;)
    {
        avi_chunk c;if(!chunk(f,at,list->end,&c))return false;
        if(id_is(c.id,"strh"))
        {
            unsigned char h[56];
            if(header||!read_header(f,&c,h,sizeof h)||!id_is(h,"vids")||!id_is(h+4,"MJPG")||
                !word(h+20)||!word(h+24)||word(h+28)!=0U||!word(h+32)||word(h+44)!=0U)
                return false;
            info->scale=word(h+20);info->rate=word(h+24);info->frame_count=word(h+32);header=true;
        }
        else if(id_is(c.id,"strf"))
        {
            unsigned char h[40];
            if(format||!read_header(f,&c,h,sizeof h)||word(h)<40U||word(h)>c.end-c.data||
                word(h+4)>INT_MAX||word(h+8)>INT_MAX||!word(h+4)||!word(h+8)||
                h[12]!=1U||h[13]!=0U||h[14]!=24U||h[15]!=0U||!id_is(h+16,"MJPG"))
                return false;
            width=(int)word(h+4);height=(int)word(h+8);format=true;
        }
        at=c.next;
    }
    if(!header||!format||!henka_checked_rgba8_size(width,height,&info->rgba8_frame_bytes))return false;
    info->width=width;info->height=height;return true;
}
static bool parse_headers(FILE* f,const avi_chunk* list,henka_video_info* info)
{
    bool main=false,video=false;uint32_t frames=0,width=0,height=0,microseconds=0;
    for(uint64_t at=list->data+4U;at<list->end;)
    {
        avi_chunk c;if(!chunk(f,at,list->end,&c))return false;
        if(id_is(c.id,"avih"))
        {
            unsigned char h[56];
            if(main||!read_header(f,&c,h,sizeof h)||!word(h)||word(h+24)!=1U||
                !word(h+16)||!word(h+32)||!word(h+36))return false;
            microseconds=word(h);frames=word(h+16);width=word(h+32);height=word(h+36);main=true;
        }
        else if(id_is(c.id,"LIST"))
        {
            unsigned char type[4];if(!list_type(f,&c,type))return false;
            if(id_is(type,"strl"))
            {
                if(video||!parse_stream(f,&c,info))return false;
                video=true;
            }
            /* AVI OpenDML carries a second index and extended RIFF segments. */
            else if(id_is(type,"odml"))return false;
        }
        at=c.next;
    }
    if(!main||!video||frames!=info->frame_count||width!=(uint32_t)info->width||height!=(uint32_t)info->height)
        return false;
    const uint64_t numerator=(uint64_t)info->scale*UINT64_C(1000000);
    const uint64_t rounded=(numerator+info->rate/2U)/info->rate;
    const uint64_t delta=rounded>microseconds?rounded-microseconds:microseconds-rounded;
    return rounded&&rounded<=UINT32_MAX&&delta<=1U; /* AVI integer rounding */
}
static henka_result index_frames(henka_video_clip* v,const avi_chunk* list)
{
    /* Every entry requires a real chunk header and at least 2 JPEG bytes.
       Never allocate by an unverified declared frame count alone. */
    if(v->info.frame_count>(list->end-list->data-4U)/10U)return HENKA_ERROR_ASSET_SOURCE;
    for(uint64_t at=list->data+4U;at<list->end;)
    {
        avi_chunk c;if(!chunk(v->file,at,list->end,&c))return HENKA_ERROR_ASSET_SOURCE;
        if(id_is(c.id,"00dc")||id_is(c.id,"00db"))
        {
            const uint64_t n=c.end-c.data;
            if(n<4U||n>HENKA_MAX_TEXTURE_ENCODED_BYTES||v->count>=v->info.frame_count)
                return HENKA_ERROR_ASSET_SOURCE;
            if(v->count==v->capacity)
            {
                size_t cap=v->capacity?v->capacity*2U:16U;
                if(cap<v->capacity||cap>v->info.frame_count)cap=v->info.frame_count;
                if(cap>SIZE_MAX/sizeof(frame_entry))return HENKA_ERROR_LIMIT;
                frame_entry* grown=henka_realloc(v->frames,cap*sizeof(frame_entry));
                if(!grown)return HENKA_ERROR_OUT_OF_MEMORY;
                v->frames=grown;v->capacity=cap;
            }
            v->frames[v->count++]=(frame_entry){c.data,(uint32_t)n};
        }
        else if(!id_is(c.id,"JUNK"))return HENKA_ERROR_ASSET_SOURCE;
        at=c.next;
    }
    return v->count==v->info.frame_count?HENKA_SUCCESS:HENKA_ERROR_ASSET_SOURCE;
}
henka_result henka_video_open_mjpeg_avi(const char* root,const char* path,henka_video_clip** out)
{
    if(out)*out=NULL;
    if(!root||!path||!out)return HENKA_ERROR_INVALID_ARGUMENT;
    char* resolved=NULL;henka_result r=henka_path_resolve_confined_file(root,path,false,&resolved);
    if(r!=HENKA_SUCCESS)return r;
    FILE* f=NULL;
#ifdef _WIN32
    if(fopen_s(&f,resolved,"rb")!=0)f=NULL;
#else
    f=fopen(resolved,"rb");
#endif
    henka_free(resolved);if(!f)return HENKA_ERROR_ASSET_SOURCE;
    henka_video_clip* v=henka_calloc(1U,sizeof(*v));
    if(!v){fclose(f);return HENKA_ERROR_OUT_OF_MEMORY;}
    v->file=f;
    unsigned char head[12];uint64_t length=0;
    if(!extent(f,&length)||length<12U||!read_at(f,0,head,sizeof head)||!id_is(head,"RIFF")||
        (uint64_t)word(head+4)+8U!=length||!id_is(head+8,"AVI "))
    {henka_video_close(v);return HENKA_ERROR_ASSET_SOURCE;}
    bool headers=false,movi=false;avi_chunk movies={0};
    for(uint64_t at=12U;at<length;)
    {
        avi_chunk c;if(!chunk(f,at,length,&c)){r=HENKA_ERROR_ASSET_SOURCE;break;}
        if(id_is(c.id,"LIST"))
        {
            unsigned char type[4];if(!list_type(f,&c,type)){r=HENKA_ERROR_ASSET_SOURCE;break;}
            if(id_is(type,"hdrl"))
            {
                if(headers||!parse_headers(f,&c,&v->info)){r=HENKA_ERROR_ASSET_SOURCE;break;}
                headers=true;
            }
            else if(id_is(type,"movi"))
            {
                if(movi||!headers){r=HENKA_ERROR_ASSET_SOURCE;break;}
                movi=true;movies=c;
            }
        }
        at=c.next;
    }
    if(r==HENKA_SUCCESS)r=headers&&movi?index_frames(v,&movies):HENKA_ERROR_ASSET_SOURCE;
    if(r!=HENKA_SUCCESS){henka_video_close(v);return r;}
    *out=v;return HENKA_SUCCESS;
}
void henka_video_close(henka_video_clip* v)
{if(v){if(v->file)fclose(v->file);henka_free(v->frames);henka_free(v->encoded);henka_free(v);}}
henka_result henka_video_get_info(const henka_video_clip* v,henka_video_info* out)
{if(!v||!out)return HENKA_ERROR_INVALID_ARGUMENT;*out=v->info;return HENKA_SUCCESS;}
henka_result henka_video_read_rgba8(henka_video_clip* v,uint32_t index,unsigned char* output,size_t n)
{
    if(!v||!output||index>=v->count||n!=v->info.rgba8_frame_bytes)return HENKA_ERROR_INVALID_ARGUMENT;
    const frame_entry e=v->frames[index];
    if(e.length>v->encoded_capacity)
    {
        unsigned char* grown=henka_realloc(v->encoded,e.length);
        if(!grown)return HENKA_ERROR_OUT_OF_MEMORY;
        v->encoded=grown;v->encoded_capacity=e.length;
    }
    unsigned char* encoded=v->encoded;
    int w=0,h=0,channels=0;henka_result r=HENKA_ERROR_ASSET_SOURCE;
    if(read_at(v->file,e.offset,encoded,e.length)&&encoded[0]==0xffU&&encoded[1]==0xd8U&&
        encoded[e.length-2U]==0xffU&&encoded[e.length-1U]==0xd9U&&
        stbi_info_from_memory(encoded,(int)e.length,&w,&h,&channels)&&w==v->info.width&&h==v->info.height)
    {
        unsigned char* pixels=stbi_load_from_memory(encoded,(int)e.length,&w,&h,&channels,STBI_rgb_alpha);
        if(pixels&&w==v->info.width&&h==v->info.height){memcpy(output,pixels,n);r=HENKA_SUCCESS;}
        else if(!pixels&&stbi_failure_reason()&&!strcmp(stbi_failure_reason(),"outofmem"))r=HENKA_ERROR_OUT_OF_MEMORY;
        stbi_image_free(pixels);
    }
    return r;
}
henka_result henka_video_frame_at_us(const henka_video_clip* v,uint64_t t,uint32_t* out)
{
    if(!v||!out)return HENKA_ERROR_INVALID_ARGUMENT;
    /* Compare via exact division so even a huge timestamp cannot overflow. */
    const uint64_t den=(uint64_t)v->info.scale*UINT64_C(1000000);
    const uint64_t whole=t/den,rem=t%den;
    if(whole>=(uint64_t)v->info.frame_count/v->info.rate+1U)
    {*out=v->info.frame_count-1U;return HENKA_SUCCESS;}
    uint64_t frames=whole*v->info.rate;
    /* rem*rate can overflow even though the result is a single u32. Exact
       multiplication/division using binary accumulation of quotient/remainder. */
    uint64_t q=0U,residual=0U;
    for(unsigned bit=32U;bit>0U;--bit)
    {
        q*=2U;residual*=2U;
        if((v->info.rate>>(bit-1U))&1U)residual+=rem;
        q+=residual/den;residual%=den;
    }
    frames+=q;*out=frames>=v->info.frame_count?v->info.frame_count-1U:(uint32_t)frames;
    return HENKA_SUCCESS;
}
