#include "../examples/sandbox3d/project_screen_runtime.h"
#include <henka/henka.h>
#include "../engine/src/henka_internal.h"
#include "../engine/src/renderer/renderer_opengl_texture_data.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include "video_avi_fixture.inc"

static void hostile_unpack(void)
{
    glPixelStorei(GL_UNPACK_ALIGNMENT,8);
    glPixelStorei(GL_UNPACK_ROW_LENGTH,4);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,1);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS,1);
    glPixelStorei(GL_UNPACK_SWAP_BYTES,1);
    glPixelStorei(GL_UNPACK_LSB_FIRST,1);
}
static void check_unpack(void)
{
    const GLenum fields[]={GL_UNPACK_ALIGNMENT,GL_UNPACK_ROW_LENGTH,GL_UNPACK_SKIP_ROWS,
        GL_UNPACK_SKIP_PIXELS,GL_UNPACK_SWAP_BYTES,GL_UNPACK_LSB_FIRST};
    const GLint expected[]={8,4,1,1,1,1};
    for(size_t i=0;i<sizeof(fields)/sizeof(fields[0]);++i)
    {
        GLint v=-1;glGetIntegerv(fields[i],&v);assert(v==expected[i]);
    }
}
static GLuint texture_id(const henka_texture* t)
{
    const henka_opengl_texture_data* d=t->backend_data;
    assert(d&&d->texture_id);return d->texture_id;
}
static void verify_frame(const henka_texture* t,const unsigned char* expected)
{
    unsigned char actual[16]={0};
    GLint previous=0;glGetIntegerv(GL_TEXTURE_BINDING_2D,&previous);
    glBindTexture(GL_TEXTURE_2D,texture_id(t));
    glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,actual);
    glBindTexture(GL_TEXTURE_2D,(GLuint)previous);
    assert(glGetError()==GL_NO_ERROR);
    assert(!memcmp(actual,expected,sizeof(actual)));
}
static uint32_t bmp_u32(const unsigned char* p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static FILE* open_read(const char* path)
{
    FILE* f=NULL;
#if defined(_WIN32)
    if(fopen_s(&f,path,"rb")!=0)return NULL;
#else
    f=fopen(path,"rb");
#endif
    return f;
}
static void fixture_le(FILE* f,uint32_t n,unsigned bytes)
{
    for(unsigned i=0;i<bytes;++i)assert(fputc((int)((n>>(i*8U))&255U),f)!=EOF);
}
static void fixture_audio(const char* path,uint32_t frames)
{
    FILE* f=NULL;
#ifdef _WIN32
    assert(fopen_s(&f,path,"wbx")==0);
#else
    f=fopen(path,"wbx");assert(f);
#endif
    assert(fwrite("RIFF",1,4,f)==4);fixture_le(f,36U+frames*2U,4);
    assert(fwrite("WAVEfmt ",1,8,f)==8);fixture_le(f,16,4);fixture_le(f,1,2);
    fixture_le(f,1,2);fixture_le(f,8000,4);fixture_le(f,16000,4);
    fixture_le(f,2,2);fixture_le(f,16,2);assert(fwrite("data",1,4,f)==4);
    fixture_le(f,frames*2U,4);
    for(uint32_t n=0;n<frames;++n)fixture_le(f,n%16U<8U?3000U:62536U,2);
    assert(fclose(f)==0);
}
static void verify_screen_authority(henka_engine* engine)
{
    const char* video="screen-test-original.avi",*audio="screen-test-signal.wav",*short_audio="screen-test-short.wav";
    FILE* f=NULL;
#ifdef _WIN32
    assert(fopen_s(&f,video,"wbx")==0);
#else
    f=fopen(video,"wbx");assert(f);
#endif
    assert(fwrite(avi_fixture,1U,sizeof avi_fixture,f)==sizeof avi_fixture&&fclose(f)==0);
    fixture_audio(audio,16000U);fixture_audio(short_audio,8000U);
    henka_scene* scene=NULL;assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity tv=henka_scene_create_entity_named(scene,"TV"),monitor=henka_scene_create_entity_named(scene,"Monitor");
    assert(tv!=HENKA_INVALID_ENTITY&&monitor!=HENKA_INVALID_ENTITY);
    henka_shader* shader=NULL;
    assert(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)==HENKA_SUCCESS);
    henka_material original=henka_material_default();original.shader=shader;
    original.name="Original panel";original.base_color=(henka_vec4){.1f,.2f,.3f,1};
    assert(henka_scene_set_entity_material(scene,tv,original)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_material(scene,monitor,original)==HENKA_SUCCESS);
    const henka_audio_system_config config={8000U};henka_audio_system* mixer=NULL;
    assert(henka_audio_system_create(&config,&mixer)==HENKA_SUCCESS);
    sandbox3d_screen_runtime runtime={0};sandbox3d_screen_binding binding={0};
    binding.screen=1;binding.looping=true;memcpy(binding.video,video,strlen(video)+1U);
    memcpy(binding.audio,short_audio,strlen(short_audio)+1U);
    bool on=true;
    assert(sandbox3d_screen_toggle(&runtime,engine,scene,mixer,".",&binding,tv,&on)==HENKA_ERROR_INVALID_ARGUMENT&&!on&&!runtime.count);
    henka_material current={0};
    assert(henka_scene_get_entity_material(scene,tv,&current)==HENKA_SUCCESS&&
        !strcmp(current.name,original.name)&&current.base_color.x==original.base_color.x&&!current.base_color_texture);
    memcpy(binding.audio,audio,strlen(audio)+1U);
    assert(sandbox3d_screen_toggle(&runtime,engine,scene,mixer,".",&binding,tv,&on)==HENKA_SUCCESS&&on);
    assert(henka_scene_get_entity_material(scene,tv,&current)==HENKA_SUCCESS&&current.base_color_texture);
    henka_texture* tv_texture=current.base_color_texture;
    henka_texture_info previous={0},updated={0};
    assert(henka_texture_get_info(tv_texture,&previous)==HENKA_SUCCESS);
    sandbox3d_screen_binding silent=binding;silent.screen=2;silent.audio[0]='\0';silent.looping=false;
    assert(sandbox3d_screen_toggle(&runtime,engine,scene,mixer,".",&silent,monitor,&on)==HENKA_SUCCESS&&on&&runtime.count==2U);
    assert(henka_audio_system_get_active_voice_count(mixer)==1U);
    assert(sandbox3d_screen_update(&runtime,0.25,true)==HENKA_SUCCESS); /* opening frame has no elapsed time */
    float pcm[8000]; /* 4000 stereo samples = 0.5 s */
    assert(henka_audio_system_mix(mixer,pcm,4000U)==HENKA_SUCCESS);
    bool signal=false;for(size_t i=0;i<8000U;++i)if(pcm[i]!=0.0f)signal=true;
    assert(signal);
    assert(sandbox3d_screen_update(&runtime,0.0,true)==HENKA_SUCCESS); /* audio clock, not wall clock */
    assert(henka_texture_get_info(tv_texture,&updated)==HENKA_SUCCESS&&updated.content_revision==previous.content_revision+1U);
    assert(sandbox3d_screen_update(&runtime,0.5,true)==HENKA_SUCCESS);
    assert(henka_texture_get_info(tv_texture,&previous)==HENKA_SUCCESS&&previous.content_revision==updated.content_revision);
    for(size_t i=0;i<3U;++i)assert(henka_audio_system_mix(mixer,pcm,4000U)==HENKA_SUCCESS);
    assert(sandbox3d_screen_update(&runtime,0.0,true)==HENKA_SUCCESS);
    assert(henka_texture_get_info(tv_texture,&updated)==HENKA_SUCCESS&&updated.content_revision==previous.content_revision+1U);
    assert(sandbox3d_screen_toggle(&runtime,engine,scene,mixer,".",&binding,tv,&on)==HENKA_SUCCESS&&!on&&runtime.count==1U);
    assert(henka_audio_system_get_active_voice_count(mixer)==0U);
    assert(henka_scene_get_entity_material(scene,tv,&current)==HENKA_SUCCESS&&
        !strcmp(current.name,original.name)&&current.base_color.x==original.base_color.x&&!current.base_color_texture);
    assert(henka_scene_get_entity_material(scene,monitor,&current)==HENKA_SUCCESS&&current.base_color_texture);
    henka_scene_destroy_entity(scene,monitor);assert(!henka_scene_is_entity_valid(scene,monitor));
    assert(sandbox3d_screen_update(&runtime,0.5,true)==HENKA_SUCCESS&&runtime.count==0U);
    /* A subsequently open screen may also retire with the entire scene. */
    assert(sandbox3d_screen_toggle(&runtime,engine,scene,mixer,".",&binding,tv,&on)==HENKA_SUCCESS&&on);
    henka_scene_destroy(scene);sandbox3d_screen_retire(&runtime);
    assert(henka_audio_system_get_active_voice_count(mixer)==0U);henka_audio_system_destroy(mixer);
    assert(remove(video)==0&&remove(audio)==0&&remove(short_audio)==0);
    puts("SCREEN-MEDIA-AUTHORITY-PASS");
}

static void verify_decoded_scene_frames(henka_engine* engine)
{
    const char* paths[]={"texture-stream-red.bmp","texture-stream-blue.bmp"};
    for(size_t i=0;i<2U;++i)
    {
        FILE* f=open_read(paths[i]);assert(!f&&errno==ENOENT);
    }
    const char* source="texture-stream-decoded-video.avi";
    FILE* fixture=NULL;
#if defined(_WIN32)
    assert(fopen_s(&fixture,source,"wbx")==0);
#else
    fixture=fopen(source,"wbx");assert(fixture);
#endif
    assert(fwrite(avi_fixture,1U,sizeof(avi_fixture),fixture)==sizeof(avi_fixture)&&fclose(fixture)==0);
    henka_video_clip* clip=NULL;henka_video_info video={0};
    assert(henka_video_open_mjpeg_avi(".",source,&clip)==HENKA_SUCCESS);
    assert(henka_video_get_info(clip,&video)==HENKA_SUCCESS&&video.rgba8_frame_bytes==4096U);
    henka_texture_descriptor d=henka_texture_descriptor_default_color();
    d.generate_mipmaps=false;d.min_filter=HENKA_TEXTURE_FILTER_LINEAR;
    henka_video_player* player=NULL;henka_video_player_view view={0};
    assert(henka_video_player_create(engine,clip,&d,false,&player)==HENKA_SUCCESS);
    assert(henka_video_player_get_view(player,&view)==HENKA_SUCCESS&&!view.playing&&view.duration_us==2000000U);
    henka_texture* stream=view.texture;
    assert(henka_video_player_advance_us(player,500000U)==HENKA_SUCCESS);
    assert(henka_video_player_get_view(player,&view)==HENKA_SUCCESS&&view.time_us==0U&&view.frame==0U);
    assert(henka_video_player_set_playing(player,true)==HENKA_SUCCESS);
    henka_texture_info before={0},after={0};
    assert(henka_texture_get_info(stream,&before)==HENKA_SUCCESS);
    assert(henka_video_player_advance_us(player,250000U)==HENKA_SUCCESS);
    assert(henka_texture_get_info(stream,&after)==HENKA_SUCCESS&&before.content_revision==after.content_revision);
    henka_scene* scene=NULL;henka_mesh* mesh=NULL;henka_shader* shader=NULL;
    assert(henka_scene_create(&scene)==HENKA_SUCCESS);
    assert(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)==HENKA_SUCCESS);
    assert(henka_mesh_create_cube(engine,&mesh)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_perspective(60*HENKA_DEG_TO_RAD,4.0f/3.0f,.1f,100);
    camera.position=(henka_vec3){0,0,4};assert(henka_camera_look_at(&camera,(henka_vec3){0}));
    assert(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Frame texture witness");
    assert(entity!=HENKA_INVALID_ENTITY);
    henka_material material=henka_material_default();
    material.shader=shader;material.base_color=(henka_vec4){1,1,1,1};
    material.base_color_texture=stream;material.use_texture=true;
    material.use_lighting=false;material.cast_shadows=false;material.receive_shadows=false;
    assert(henka_scene_set_entity_mesh(scene,entity,mesh)==HENKA_SUCCESS);
    assert(henka_scene_set_entity_material(scene,entity,material)==HENKA_SUCCESS);
    assert(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    for(size_t i=0;i<2U;++i)
    {
        if(i)assert(henka_video_player_advance_us(player,750000U)==HENKA_SUCCESS);
        assert(henka_video_player_get_view(player,&view)==HENKA_SUCCESS&&view.texture==stream&&view.frame==(uint32_t)i*2U);

        /* The native material is bound once, and never changes on update. */
        for(size_t j=0;j<2U;++j)
        {
            if(j)assert(henka_engine_request_frame_capture(engine,paths[i])==HENKA_SUCCESS);
            assert(henka_renderer_begin_frame(engine->renderer)==HENKA_SUCCESS);
            henka_renderer_clear_frame(engine->renderer);
            assert(henka_renderer_draw_scene(engine->renderer,scene)==HENKA_SUCCESS);
            assert(henka_renderer_end_frame(engine->renderer)==HENKA_SUCCESS);
        }
        FILE* f=open_read(paths[i]);assert(f);unsigned char head[54],bgr[3];
        assert(fread(head,1,sizeof(head),f)==sizeof(head)&&head[0]=='B'&&head[1]=='M'&&bmp_u32(head+18)==320U&&head[28]==24U);
        const uint32_t offset=bmp_u32(head+10);
        assert(fseek(f,(long)(offset+119U*960U+160U*3U),SEEK_SET)==0&&fread(bgr,1,3,f)==3U);
        fclose(f);assert(remove(paths[i])==0);
        const unsigned c=i?0U:2U;
        printf("native decoded video material frame %zu center RGB=%u,%u,%u\n",i,(unsigned)bgr[2],(unsigned)bgr[1],(unsigned)bgr[0]);
        assert(bgr[c]>80U&&(unsigned)bgr[c]>(unsigned)bgr[1]+30U&&(unsigned)bgr[c]>(unsigned)bgr[2U-c]+30U);
    }
    assert(henka_video_player_set_playing(player,false)==HENKA_SUCCESS);
    assert(henka_video_player_advance_us(player,UINT64_MAX)==HENKA_SUCCESS);
    assert(henka_video_player_get_view(player,&view)==HENKA_SUCCESS&&view.frame==2U&&view.time_us==1000000U);
    assert(henka_video_player_set_playing(player,true)==HENKA_SUCCESS);
    assert(henka_video_player_advance_us(player,UINT64_MAX)==HENKA_SUCCESS);
    assert(henka_video_player_get_view(player,&view)==HENKA_SUCCESS&&!view.playing&&view.frame==3U&&view.time_us==view.duration_us);
    assert(henka_video_player_set_playing(player,true)==HENKA_ERROR_INVALID_STATE);
    assert(henka_video_player_seek_us(player,0)==HENKA_SUCCESS);
    assert(henka_video_player_get_view(player,&view)==HENKA_SUCCESS&&view.texture==stream&&view.frame==0U&&!view.playing);
    henka_scene_destroy(scene);henka_mesh_destroy(mesh);henka_video_player_destroy(player);
    player=NULL;
    assert(henka_video_player_create(engine,clip,&d,true,&player)==HENKA_SUCCESS);
    assert(henka_video_player_set_playing(player,true)==HENKA_SUCCESS);
    assert(henka_video_player_advance_us(player,UINT64_C(5000000))==HENKA_SUCCESS);
    assert(henka_video_player_get_view(player,&view)==HENKA_SUCCESS&&view.playing&&view.frame==2U&&view.time_us==1000000U);
    henka_video_player_destroy(player);
    henka_video_close(clip);assert(remove(source)==0);
    /* Real corrupt second encoded frame: the player cannot advance its
       time, frame or texture revision on a failed decode. */
    unsigned char corrupted[sizeof avi_fixture];memcpy(corrupted,avi_fixture,sizeof corrupted);
    unsigned seen=0U;size_t second=0U;
    for(size_t i=0U;i+12U<=sizeof corrupted;++i)if(!memcmp(corrupted+i,"00dc",4U)&&++seen==2U){second=i+8U;break;}
    assert(second);corrupted[second]=0U;
#if defined(_WIN32)
    fixture=NULL;assert(fopen_s(&fixture,source,"wbx")==0);
#else
    fixture=fopen(source,"wbx");assert(fixture);
#endif
    assert(fwrite(corrupted,1U,sizeof corrupted,fixture)==sizeof corrupted&&fclose(fixture)==0);
    clip=NULL;player=NULL;assert(henka_video_open_mjpeg_avi(".",source,&clip)==HENKA_SUCCESS);
    assert(henka_video_player_create(engine,clip,&d,false,&player)==HENKA_SUCCESS);
    assert(henka_video_player_get_view(player,&view)==HENKA_SUCCESS);
    assert(henka_texture_get_info(view.texture,&before)==HENKA_SUCCESS);
    assert(henka_video_player_set_playing(player,true)==HENKA_SUCCESS);
    assert(henka_video_player_advance_us(player,500000U)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_video_player_get_view(player,&view)==HENKA_SUCCESS&&view.frame==0U&&view.time_us==0U);
    assert(henka_texture_get_info(view.texture,&after)==HENKA_SUCCESS&&after.content_revision==before.content_revision);
    assert(henka_video_player_seek_us(player,1000000U)==HENKA_SUCCESS);
    assert(henka_video_player_get_view(player,&view)==HENKA_SUCCESS&&view.frame==2U);
    henka_video_player_destroy(player);henka_video_close(clip);assert(remove(source)==0);
}

int main(void)
{
    const size_t memory=henka_memory_get_allocation_count();
    henka_engine_config config={0};config.application_name="Native frame texture stream";
    config.window_width=320;config.window_height=240;config.asset_base_path=".";
    henka_engine* engine=NULL;assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    unsigned char frame[128];memset(frame,211,sizeof(frame));
    for(unsigned i=0;i<16U;++i)frame[i]=(unsigned char)(i+1U);
    henka_texture_descriptor desc=henka_texture_descriptor_default_color();
    desc.generate_mipmaps=false;desc.min_filter=HENKA_TEXTURE_FILTER_LINEAR;
    hostile_unpack();
    henka_texture* regular=NULL;
    assert(henka_texture_create_from_rgba8_with_descriptor(engine,2,2,frame,&desc,&regular)==HENKA_SUCCESS);
    check_unpack();verify_frame(regular,frame);
    assert(henka_texture_stream_rgba8_update(regular,frame,16U)==HENKA_ERROR_INVALID_ARGUMENT);
    henka_texture_destroy(regular);
    henka_engine_diagnostics base={0},admitted={0},after={0};
    assert(henka_engine_get_diagnostics(engine,&base)==HENKA_SUCCESS);
    henka_texture* stream=NULL;
    assert(henka_texture_create_stream_rgba8(engine,2,2,frame,15U,&desc,&stream)==HENKA_ERROR_INVALID_ARGUMENT&&!stream);
    henka_texture_descriptor invalid=desc;invalid.generate_mipmaps=true;
    assert(henka_texture_create_stream_rgba8(engine,2,2,frame,16U,&invalid,&stream)==HENKA_ERROR_INVALID_ARGUMENT&&!stream);
    assert(henka_texture_create_stream_rgba8(engine,2,2,frame,16U,&desc,&stream)==HENKA_SUCCESS);
    check_unpack();verify_frame(stream,frame);
    henka_texture_info info={0};
    assert(henka_texture_get_info(stream,&info)==HENKA_SUCCESS&&info.content_revision==1U&&info.resident_gpu_bytes==32U);
    const GLuint ids[]={texture_id(stream),texture_id(stream->stream_spare)};
    assert(ids[0]!=ids[1]);const size_t allocations=henka_memory_get_allocation_count();
    assert(henka_engine_get_diagnostics(engine,&admitted)==HENKA_SUCCESS);
    assert(admitted.renderer_tracked_texture_count==base.renderer_tracked_texture_count+2U);
    assert(admitted.renderer_tracked_texture_bytes==base.renderer_tracked_texture_bytes+32U);
    henka_texture* alias=NULL;
    assert(henka_texture_create_borrowed_alias(stream,&alias)==HENKA_ERROR_INVALID_ARGUMENT&&!alias);
    for(unsigned step=0;step<120U;++step)
    {
        for(unsigned i=0;i<16U;++i)frame[i]=(unsigned char)((i*7U+step)%256U);
        assert(henka_texture_stream_rgba8_update(stream,frame,16U)==HENKA_SUCCESS);
        check_unpack();verify_frame(stream,frame);
        assert(texture_id(stream)==ids[(step+1U)%2U]);
        assert(henka_texture_get_info(stream,&info)==HENKA_SUCCESS&&info.content_revision==(uint64_t)step+2U&&info.resident_gpu_bytes==32U);
        assert(henka_memory_get_allocation_count()==allocations);
    }
    unsigned char prior[16];memcpy(prior,frame,sizeof(prior));memset(frame,37,sizeof(frame));
    const GLuint published=texture_id(stream);const uint64_t revision=info.content_revision;
    assert(henka_texture_stream_rgba8_update(stream,frame,15U)==HENKA_ERROR_INVALID_ARGUMENT);
    /* An invalid spare bind must never overwrite the currently visible
       front texture, even when front is the prior GL binding. */
    henka_opengl_texture_data* spare=stream->stream_spare->backend_data;
    const GLuint saved_id=spare->texture_id;
    GLuint unallocated=0U;glGenTextures(1,&unallocated);assert(unallocated);
    spare->texture_id=unallocated;
    glBindTexture(GL_TEXTURE_2D,published);
    assert(henka_texture_stream_rgba8_update(stream,frame,16U)!=HENKA_SUCCESS);
    spare->texture_id=saved_id;
    glDeleteTextures(1,&unallocated);
    check_unpack();assert(texture_id(stream)==published);verify_frame(stream,prior);
    assert(henka_texture_get_info(stream,&info)==HENKA_SUCCESS&&info.content_revision==revision);
    assert(henka_texture_stream_rgba8_update(stream,frame,16U)==HENKA_SUCCESS);verify_frame(stream,frame);
    assert(henka_engine_get_diagnostics(engine,&after)==HENKA_SUCCESS);
    assert(after.renderer_tracked_texture_count==admitted.renderer_tracked_texture_count&&after.renderer_tracked_texture_bytes==admitted.renderer_tracked_texture_bytes);
    verify_decoded_scene_frames(engine);
    verify_screen_authority(engine);
    assert(henka_engine_get_diagnostics(engine,&admitted)==HENKA_SUCCESS);
    glBindTexture(GL_TEXTURE_2D,0U);henka_texture_destroy(stream);
    assert(henka_engine_get_diagnostics(engine,&after)==HENKA_SUCCESS);
    assert(after.renderer_tracked_texture_count+2U==admitted.renderer_tracked_texture_count&&
        after.renderer_tracked_texture_bytes+32U==admitted.renderer_tracked_texture_bytes);
    henka_engine_destroy(engine);assert(henka_memory_get_allocation_count()==memory);
    puts("RGBA8 stream: 120 actual pixel-exact frames, 2 fixed GPU allocations, fault rollback and unpack restoration PASS");return 0;
}
