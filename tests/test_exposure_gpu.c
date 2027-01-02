/* Execute the native GPU-only reduction and adaptation foundation on real OpenGL.
 * The fixture reads final results only for independent verification. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include "renderer/exposure_policy.h"
#include "core/memory_internal.h"
#include "renderer/renderer_exposure_shader.h"

typedef struct exposure_gl
{
    PFNGLCREATESHADERPROC CreateShader;
    PFNGLSHADERSOURCEPROC ShaderSource;
    PFNGLCOMPILESHADERPROC CompileShader;
    PFNGLGETSHADERIVPROC GetShaderiv;
    PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog;
    PFNGLDELETESHADERPROC DeleteShader;
    PFNGLCREATEPROGRAMPROC CreateProgram;
    PFNGLATTACHSHADERPROC AttachShader;
    PFNGLLINKPROGRAMPROC LinkProgram;
    PFNGLGETPROGRAMIVPROC GetProgramiv;
    PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog;
    PFNGLDELETEPROGRAMPROC DeleteProgram;
    PFNGLUSEPROGRAMPROC UseProgram;
    PFNGLGENVERTEXARRAYSPROC GenVertexArrays;
    PFNGLBINDVERTEXARRAYPROC BindVertexArray;
    PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays;
    PFNGLGENFRAMEBUFFERSPROC GenFramebuffers;
    PFNGLBINDFRAMEBUFFERPROC BindFramebuffer;
    PFNGLFRAMEBUFFERTEXTURE2DPROC FramebufferTexture2D;
    PFNGLCHECKFRAMEBUFFERSTATUSPROC CheckFramebufferStatus;
    PFNGLDELETEFRAMEBUFFERSPROC DeleteFramebuffers;
    PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation;
    PFNGLUNIFORM1FPROC Uniform1f;
    PFNGLUNIFORM1IPROC Uniform1i;
    PFNGLACTIVETEXTUREPROC ActiveTexture;
} exposure_gl;
static exposure_gl gl;

static bool load_gl(void)
{
#define LOAD(name) do{SDL_FunctionPointer address=SDL_GL_GetProcAddress("gl" #name); \
    if(address==NULL||sizeof(address)!=sizeof(gl.name))return false; \
    memcpy(&gl.name,&address,sizeof(address));}while(0)
    LOAD(CreateShader);LOAD(ShaderSource);LOAD(CompileShader);LOAD(GetShaderiv);
    LOAD(GetShaderInfoLog);LOAD(DeleteShader);LOAD(CreateProgram);LOAD(AttachShader);
    LOAD(LinkProgram);LOAD(GetProgramiv);LOAD(GetProgramInfoLog);LOAD(DeleteProgram);
    LOAD(UseProgram);LOAD(GenVertexArrays);LOAD(BindVertexArray);LOAD(DeleteVertexArrays);
    LOAD(GenFramebuffers);LOAD(BindFramebuffer);LOAD(FramebufferTexture2D);LOAD(CheckFramebufferStatus);
    LOAD(DeleteFramebuffers);LOAD(GetUniformLocation);LOAD(Uniform1f);LOAD(Uniform1i);LOAD(ActiveTexture);
#undef LOAD
    return true;
}

static GLuint compile_shader(GLenum type,const char* source)
{
    GLuint shader=gl.CreateShader(type);
    GLint okay=GL_FALSE;
    if(!shader)return 0U;
    gl.ShaderSource(shader,1,&source,NULL);gl.CompileShader(shader);
    gl.GetShaderiv(shader,GL_COMPILE_STATUS,&okay);
    if(okay!=GL_TRUE)
    {
        char message[4096]={0};
        gl.GetShaderInfoLog(shader,(GLsizei)sizeof(message)-1,NULL,message);
        fprintf(stderr,"Exposure shader compile: %s\n",message);
        gl.DeleteShader(shader);return 0U;
    }
    return shader;
}

typedef struct meter_owner
{
    GLuint source;
    GLuint* levels;
    henka_exposure_meter_layout layout;
    int width,height;
} meter_owner;

static GLuint make_program(const char* fragment_source)
{
    const char* vertex_source="#version 330 core\nvoid main(){vec2 p[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));gl_Position=vec4(p[gl_VertexID],0,1);}";
    GLuint vertex=compile_shader(GL_VERTEX_SHADER,vertex_source);
    GLuint fragment=compile_shader(GL_FRAGMENT_SHADER,fragment_source);
    GLuint program=0U;
    if(vertex&&fragment)
    {
        program=gl.CreateProgram();
        if(program)
        {
            gl.AttachShader(program,vertex);gl.AttachShader(program,fragment);gl.LinkProgram(program);
            GLint linked=GL_FALSE;gl.GetProgramiv(program,GL_LINK_STATUS,&linked);
            if(linked!=GL_TRUE)
            {
                char message[4096]={0};gl.GetProgramInfoLog(program,(GLsizei)sizeof(message)-1,NULL,message);
                fprintf(stderr,"Exposure shader link: %s\n",message);gl.DeleteProgram(program);program=0U;
            }
        }
    }
    if(vertex)gl.DeleteShader(vertex);
    if(fragment)gl.DeleteShader(fragment);
    return program;
}
static void texture(GLuint id,int w,int h,GLint internal,GLenum format,const float* data)
{
    glBindTexture(GL_TEXTURE_2D,id);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,internal,w,h,0,format,GL_FLOAT,data);
}
static void meter_destroy(meter_owner* m)
{
    if(m->source)glDeleteTextures(1,&m->source);
    if(m->levels)glDeleteTextures((GLsizei)m->layout.levels,m->levels);
    henka_free(m->levels);*m=(meter_owner){0};
}

static bool meter_create(meter_owner* m,int w,int h,const float* rgba)
{
    if(!henka_exposure_meter_requirements(w,h,&m->layout))return false;
    m->levels=henka_calloc(m->layout.levels,sizeof(*m->levels));
    if(!m->levels)return false;
    m->width=w;m->height=h;
    gl.ActiveTexture(GL_TEXTURE0);
    glGenTextures(1,&m->source);glGenTextures((GLsizei)m->layout.levels,m->levels);
    if(!m->source){meter_destroy(m);return false;}
    texture(m->source,w,h,GL_RGBA32F,GL_RGBA,rgba);
    for(size_t i=0;i<m->layout.levels;++i)
    {
        if(!m->levels[i]){meter_destroy(m);return false;}
        w=henka_exposure_meter_next_extent(w);h=henka_exposure_meter_next_extent(h);
        texture(m->levels[i],w,h,GL_R32F,GL_RED,NULL);
    }
    if(glGetError()!=GL_NO_ERROR){meter_destroy(m);return false;}
    return true;
}
static GLuint meter_output(const meter_owner* m)
{ return m->levels[m->layout.levels-1U]; }

static bool attach(GLuint fbo,GLuint destination,int width,int height)
{
    gl.BindFramebuffer(GL_FRAMEBUFFER,fbo);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,destination,0);
    if(gl.CheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)return false;
    glViewport(0,0,width,height);
    return true;
}

static bool meter_draw(GLuint program,GLuint fbo,const meter_owner* m,float floor)
{
    gl.UseProgram(program);gl.ActiveTexture(GL_TEXTURE0);
    gl.Uniform1i(gl.GetUniformLocation(program,"sourceTexture"),0);
    gl.Uniform1f(gl.GetUniformLocation(program,"meterFloor"),floor);
    int w=m->width,h=m->height;
    for(size_t i=0;i<m->layout.levels;++i)
    {
        w=henka_exposure_meter_next_extent(w);h=henka_exposure_meter_next_extent(h);
        if(!attach(fbo,m->levels[i],w,h))return false;
        glBindTexture(GL_TEXTURE_2D,i==0U?m->source:m->levels[i-1U]);
        gl.Uniform1i(gl.GetUniformLocation(program,"sourceIsRadiance"),i==0U?1:0);
        glDrawArrays(GL_TRIANGLES,0,3);
    }
    return glGetError()==GL_NO_ERROR;
}

static bool read_value(GLuint fbo,GLuint image,float* value)
{
    if(!attach(fbo,image,1,1))return false;
    glReadBuffer(GL_COLOR_ATTACHMENT0);glReadPixels(0,0,1,1,GL_RED,GL_FLOAT,value);
    return glGetError()==GL_NO_ERROR;
}

static double oracle(const float* rgba,int w,int h,double floor)
{
    double sum=0.0;
    for(int i=0;i<w*h;++i)
    {
        const float* p=&rgba[(size_t)i*4U];
        const double luminance=.2126*fmax(0.0,p[0])+.7152*fmax(0.0,p[1])+.0722*fmax(0.0,p[2]);
        sum+=log2(fmax(luminance,floor));
    }
    return sum/(double)(w*h);
}
static bool check_meter(GLuint program,GLuint fbo,int w,int h,const float* rgba,float floor,double* error)
{
    meter_owner meter={0};
    bool pass=false;
    if(meter_create(&meter,w,h,rgba)&&meter_draw(program,fbo,&meter,floor))
    {
        float actual;
        if(read_value(fbo,meter_output(&meter),&actual))
        {
            const double expected=oracle(rgba,w,h,floor);
            *error=fmax(*error,fabs((double)actual-expected));
            pass=isfinite(actual)&&fabs((double)actual-expected)<.00002;
            if(!pass)fprintf(stderr,"Meter %dx%d GPU %.8f CPU %.8f\n",w,h,(double)actual,expected);
        }
    }
    meter_destroy(&meter);return pass;
}
static void uniform1(GLuint program,const char* name,float value)
{ gl.Uniform1f(gl.GetUniformLocation(program,name),value); }

static bool adapt_draw(GLuint program,GLuint fbo,GLuint mean,GLuint prior,GLuint next,
    const henka_exposure_policy* policy,float dt)
{
    if(!attach(fbo,next,1,1))return false;
    gl.UseProgram(program);
    gl.ActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,mean);
    gl.Uniform1i(gl.GetUniformLocation(program,"meanLogLuminance"),0);
    gl.ActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,prior);
    gl.Uniform1i(gl.GetUniformLocation(program,"previousStops"),1);
    uniform1(program,"keyLuminance",policy->key_luminance);
    uniform1(program,"minimumStops",policy->minimum_stops);uniform1(program,"maximumStops",policy->maximum_stops);
    uniform1(program,"brightenHalfLife",policy->brighten_half_life_seconds);
    uniform1(program,"darkenHalfLife",policy->darken_half_life_seconds);
    uniform1(program,"elapsedSeconds",dt);
    glDrawArrays(GL_TRIANGLES,0,3);
    return glGetError()==GL_NO_ERROR;
}

static bool check_adaptation(GLuint meter_program,GLuint adapt_program,GLuint fbo,
    const henka_exposure_policy* policy,float floor)
{
    meter_owner bright={0},dim={0};
    GLuint exposure[2]={0},invalid=0;
    bool pass=false;float value=0.f,actual=0.f;
    float bright_rgba[7U*5U*4U],dim_rgba[3U*1U*4U];
    for(size_t i=0;i<7U*5U;++i)
    {for(size_t c=0;c<3U;++c)bright_rgba[i*4U+c]=policy->key_luminance*16.f;bright_rgba[i*4U+3U]=1.f;}
    for(size_t i=0;i<3U;++i)
    {for(size_t c=0;c<3U;++c)dim_rgba[i*4U+c]=policy->key_luminance/16.f;dim_rgba[i*4U+3U]=1.f;}
    if(!meter_create(&bright,7,5,bright_rgba)||!meter_create(&dim,3,1,dim_rgba)||
        !meter_draw(meter_program,fbo,&bright,floor)||!meter_draw(meter_program,fbo,&dim,floor))goto cleanup;
    gl.ActiveTexture(GL_TEXTURE0);glGenTextures(2,exposure);glGenTextures(1,&invalid);
    if(!exposure[0]||!exposure[1]||!invalid)goto cleanup;
    const float seed=0.f,bad=NAN;
    texture(exposure[0],1,1,GL_R32F,GL_RED,&seed);texture(exposure[1],1,1,GL_R32F,GL_RED,&seed);
    texture(invalid,1,1,GL_R32F,GL_RED,&bad);
    const float bright_mean=(float)oracle(bright_rgba,7,5,floor),dim_mean=(float)oracle(dim_rgba,3,1,floor);
    const GLuint means[4]={meter_output(&bright),meter_output(&dim),meter_output(&dim),meter_output(&dim)};
    const float means_cpu[4]={bright_mean,dim_mean,dim_mean,dim_mean};
    const float steps[4]={policy->darken_half_life_seconds,policy->brighten_half_life_seconds,
        policy->brighten_half_life_seconds,0.f};
    unsigned current=0U;
    for(size_t i=0;i<4U;++i)
    {
        if(!adapt_draw(adapt_program,fbo,means[i],exposure[current],exposure[1U-current],policy,steps[i])||
            !henka_exposure_adapt(policy,value,means_cpu[i],steps[i],&value))goto cleanup;
        current=1U-current;
        /* Readback only in this test. The next GPU pass uses the texture
         * itself, not the value returned to the CPU verification host. */
        if(!read_value(fbo,exposure[current],&actual)||fabsf(actual-value)>.00002f)goto cleanup;
        printf("GPU exposure transition %zu: %.6f expected %.6f stops\n",i,(double)actual,(double)value);
    }
    if(!adapt_draw(adapt_program,fbo,invalid,exposure[current],exposure[1U-current],policy,.5f)||
        !read_value(fbo,exposure[1U-current],&actual)||fabsf(actual-value)>.00002f)goto cleanup;
    printf("GPU invalid metering sample retained %.6f stops\n",(double)actual);
    /* Explicit seed after a cut / viewport owner replacement; preserve
     * deterministic half-life under seven different frame partitions. */
    gl.ActiveTexture(GL_TEXTURE0);texture(exposure[0],1,1,GL_R32F,GL_RED,&seed);
    current=0U;
    for(unsigned i=0;i<7U;++i)
    {
        if(!adapt_draw(adapt_program,fbo,meter_output(&dim),exposure[current],
            exposure[1U-current],policy,policy->brighten_half_life_seconds/7.f))goto cleanup;
        current=1U-current;
    }
    if(!read_value(fbo,exposure[current],&actual)||fabsf(actual-2.f)>.00002f)goto cleanup;
    printf("GPU explicit reseed and 7-way time partition: %.6f stops\n",(double)actual);
    pass=true;
cleanup:
    glDeleteTextures(2,exposure);glDeleteTextures(1,&invalid);
    meter_destroy(&dim);meter_destroy(&bright);return pass;
}

static bool benchmark(GLuint meter_program,GLuint adaptation_program,GLuint fbo,
    const henka_exposure_policy* policy,float floor)
{
    enum {WIDTH=640,HEIGHT=480,FRAMES=24};
    meter_owner owner={0};GLuint exposure[2]={0};bool pass=false;
    float* data=henka_calloc((size_t)WIDTH*HEIGHT*4U,sizeof(*data));
    if(!data)return false;
    for(size_t i=0;i<(size_t)WIDTH*HEIGHT;++i)
    {
        data[i*4U]=.05f+(float)(i%19U)*.2f;data[i*4U+1U]=.08f+(float)(i%7U)*.1f;
        data[i*4U+2U]=.02f+(float)(i%13U)*.15f;data[i*4U+3U]=1.f;
    }
    if(!meter_create(&owner,WIDTH,HEIGHT,data))goto cleanup;
    gl.ActiveTexture(GL_TEXTURE0);glGenTextures(2,exposure);if(!exposure[0]||!exposure[1])goto cleanup;
    const float seed=0.f;texture(exposure[0],1,1,GL_R32F,GL_RED,&seed);
    texture(exposure[1],1,1,GL_R32F,GL_RED,&seed);
    unsigned current=0U;
    for(unsigned i=0;i<3U;++i)
    {
        if(!meter_draw(meter_program,fbo,&owner,floor)||!adapt_draw(adaptation_program,fbo,
            meter_output(&owner),exposure[current],exposure[1U-current],policy,1.f/60.f))goto cleanup;
        current=1U-current;
    }
    glFinish();const Uint64 start=SDL_GetPerformanceCounter();
    for(unsigned i=0;i<FRAMES;++i)
    {
        if(!meter_draw(meter_program,fbo,&owner,floor)||!adapt_draw(adaptation_program,fbo,
            meter_output(&owner),exposure[current],exposure[1U-current],policy,1.f/60.f))goto cleanup;
        current=1U-current;
    }
    glFinish();const Uint64 stop=SDL_GetPerformanceCounter(),frequency=SDL_GetPerformanceFrequency();
    if(!frequency)goto cleanup;
    printf("GPU-only %dx%d meter/adaptation: %zu levels, %zu bytes R32F storage incl state, %d frames completion wall time %.6f ms/frame\n",
        WIDTH,HEIGHT,owner.layout.levels,owner.layout.texture_bytes,FRAMES,(double)(stop-start)*1000/(double)frequency/FRAMES);
    pass=true;
cleanup:
    henka_free(data);glDeleteTextures(2,exposure);meter_destroy(&owner);return pass;
}

static bool run(bool measure)
{
    if(!load_gl())return false;
    GLuint meter=make_program(henka_exposure_meter_fragment),adapt=make_program(henka_exposure_adaptation_fragment);
    GLuint vao=0U,fbo=0U;bool pass=false;
    if(!meter||!adapt)goto cleanup;
    gl.GenVertexArrays(1,&vao);gl.BindVertexArray(vao);gl.GenFramebuffers(1,&fbo);
    if(!vao||!fbo)goto cleanup;
    glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DITHER);glDisable(GL_FRAMEBUFFER_SRGB);
    const size_t initial=henka_memory_get_allocation_count();
    const henka_exposure_policy policy=henka_exposure_policy_default();
    float floor;if(!henka_exposure_meter_floor(&policy,&floor))goto cleanup;
    meter_owner rejected={0};const float pixel[7U*5U*4U]={.18f,.18f,.18f,1.f};
    henka_memory_test_fail_after(0U);
    const bool failed_owner=meter_create(&rejected,7,5,pixel);
    henka_memory_test_disable_failures();
    const bool no_publication=rejected.source==0U&&rejected.levels==NULL;
    meter_destroy(&rejected);
    if(failed_owner||!no_publication||henka_memory_get_allocation_count()!=initial)goto cleanup;
    printf("Native meter fixture allocation failure rejected without GL texture publication.\n");
    const int sizes[][2]={{1,1},{1,3},{3,1},{2,2},{3,3},{5,7},{7,5},{16,9}};
    double max_error=0.0;
    size_t cases=0;
    for(size_t i=0;i<sizeof(sizes)/sizeof(sizes[0]);++i)
    {
        const int w=sizes[i][0],h=sizes[i][1];float data[16U*9U*4U];
        for(int j=0;j<w*h;++j)
        {
            data[(size_t)j*4U]=(float)(j%17)*.3f;
            data[(size_t)j*4U+1U]=(float)(j%7)*.1f-.1f;
            data[(size_t)j*4U+2U]=(float)(j%13)*.05f;
            data[(size_t)j*4U+3U]=1.f;
        }
        if(!check_meter(meter,fbo,w,h,data,floor,&max_error))goto cleanup;
        ++cases;
        for(int j=0;j<w*h;++j)
        {
            memset(data,0,sizeof(data));data[(size_t)j*4U]=65504.f;
            if(!check_meter(meter,fbo,w,h,data,floor,&max_error))goto cleanup;
            ++cases;
        }
    }
    if(!check_adaptation(meter,adapt,fbo,&policy,floor)||
        (measure&&!benchmark(meter,adapt,fbo,&policy,floor))||
        henka_memory_get_allocation_count()!=initial)goto cleanup;
    printf("Native exposure meter: %zu HDR fixtures incl moving extreme highlight, max log2 error %.8g\n",cases,max_error);
    pass=true;
cleanup:
    gl.BindFramebuffer(GL_FRAMEBUFFER,0U);gl.BindVertexArray(0U);gl.UseProgram(0U);
    if(fbo)gl.DeleteFramebuffers(1,&fbo);
    if(vao)gl.DeleteVertexArrays(1,&vao);
    if(meter)gl.DeleteProgram(meter);
    if(adapt)gl.DeleteProgram(adapt);
    return pass;
}

static henka_result initialize(henka_engine* engine,void* state)
{
    bool* flags=state;flags[0]=run(flags[1]);henka_engine_request_exit(engine);return HENKA_SUCCESS;
}
int main(int argc,char**argv)
{
    if(argc!=1&&(argc!=2||strcmp(argv[1],"--benchmark")!=0))return 2;
    bool flags[2]={false,argc==2};
    henka_engine_config config={0};config.application_name="Native exposure GPU foundation";
    config.window_width=128;config.window_height=128;config.enable_vsync=false;config.window_start_hidden=true;
    config.asset_base_path=".";config.on_initialize=initialize;config.user_data=flags;
    henka_engine* engine=NULL;
    henka_result r=henka_engine_create(&config,&engine);
    if(r==HENKA_SUCCESS){r=henka_engine_run(engine);henka_engine_destroy(engine);}
    return r==HENKA_SUCCESS&&flags[0]?0:1;
}
