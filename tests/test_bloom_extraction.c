/* Compile and execute exactly the production bloom extraction GLSL against
 * floating-point HDR fixtures. Compare a pixel-area/soft-knee oracle. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <henka/engine.h>
#include "renderer/renderer_bloom_shader.h"

typedef struct bloom_gl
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
} bloom_gl;
static bloom_gl gl;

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
        fprintf(stderr,"Bloom extraction compile: %s\n",message);
        gl.DeleteShader(shader);return 0U;
    }
    return shader;
}

static void texture(GLuint id,int width,int height,const float* rgba)
{
    glBindTexture(GL_TEXTURE_2D,id);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,width,height,0,GL_RGBA,GL_FLOAT,rgba);
}

static double overlap(double lo,double hi,int i)
{ return fmax(0.0,fmin(hi,(double)i+1.0)-fmax(lo,(double)i)); }

static double extraction(const float* p,int channel,double threshold)
{
    const double peak=fmax(0.0,fmax(p[0],fmax(p[1],p[2])));
    threshold=fmax(0.0,threshold);
    if(peak<=0.0)return 0.0;
    const double knee=threshold*.5;
    double excess=fmax(0.0,peak-threshold);
    if(knee>0.0)
    {
        const double q=fmax(0.0,fmin(2.0*knee,peak-threshold+knee));
        excess=fmax(excess,q*q/(4.0*knee));
    }
    return fmax(0.0,p[channel])*excess/peak;
}

/* Independent continuous rectangular pixel-footprint integration over all
 * source texels. This deliberately does not reproduce shader integer spans. */
static double reference(const float* pixels,int width,int height,int dw,int dh,
    int dx,int dy,int channel,double threshold)
{
    const double x0=(double)dx*width/dw,x1=(double)(dx+1)*width/dw;
    const double y0=(double)dy*height/dh,y1=(double)(dy+1)*height/dh;
    double sum=0.0;
    for(int y=0;y<height;++y)for(int x=0;x<width;++x)
    {
        const float* source=&pixels[((size_t)y*(size_t)width+(size_t)x)*4U];
        sum+=extraction(source,channel,threshold)*overlap(x0,x1,x)*overlap(y0,y1,y);
    }
    return sum/((x1-x0)*(y1-y0));
}

static bool check(GLuint program,GLuint fbo,GLuint source,GLuint output,
    const float* rgba,int width,int height,float threshold,const char* label,double* max_error)
{
    const int dw=width>1?width/2:1,dh=height>1?height/2:1;
    float pixels[8U*8U*4U]={0};
    texture(source,width,height,rgba);
    texture(output,dw,dh,NULL);
    gl.BindFramebuffer(GL_FRAMEBUFFER,fbo);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,output,0);
    if(gl.CheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)return false;
    glViewport(0,0,dw,dh);
    gl.ActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,source);
    gl.Uniform1i(gl.GetUniformLocation(program,"hdrTexture"),0);
    gl.Uniform1f(gl.GetUniformLocation(program,"threshold"),threshold);
    glDrawArrays(GL_TRIANGLES,0,3);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(0,0,dw,dh,GL_RGBA,GL_FLOAT,pixels);
    if(glGetError()!=GL_NO_ERROR)return false;
    double error=0.0;
    for(int y=0;y<dh;++y)for(int x=0;x<dw;++x)for(int c=0;c<3;++c)
    {
        const float got=pixels[((size_t)y*(size_t)dw+(size_t)x)*4U+(size_t)c];
        const double want=reference(rgba,width,height,dw,dh,x,y,c,threshold);
        if(!isfinite(got)||got<0.f)return false;
        error=fmax(error,fabs((double)got-want));
    }
    *max_error=fmax(*max_error,error);
    if(error>0.00001)
        fprintf(stderr,"Bloom extraction %s %dx%d error %.8g\n",label,width,height,error);
    return error<=0.00001;
}

static bool benchmark_extraction(GLuint program,GLuint fbo,GLuint source,GLuint output)
{
    enum { W=640,H=480,ITERATIONS=24 };
    float* data=malloc((size_t)W*H*4U*sizeof(*data));
    if(!data)return false;
    for(size_t i=0;i<(size_t)W*H;++i)
    {
        data[i*4U]=(float)(i%19U)*.2f;
        data[i*4U+1U]=(float)(i%7U)*.1f;
        data[i*4U+2U]=(float)(i%13U)*.15f;data[i*4U+3U]=1.f;
    }
    texture(source,W,H,data);texture(output,W/2,H/2,NULL);free(data);
    gl.BindFramebuffer(GL_FRAMEBUFFER,fbo);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,output,0);
    if(gl.CheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)return false;
    glViewport(0,0,W/2,H/2);
    glBindTexture(GL_TEXTURE_2D,source);gl.Uniform1f(gl.GetUniformLocation(program,"threshold"),1.f);
    for(int i=0;i<4;++i)glDrawArrays(GL_TRIANGLES,0,3);
    glFinish();
    const Uint64 start=SDL_GetPerformanceCounter();
    for(int i=0;i<ITERATIONS;++i)glDrawArrays(GL_TRIANGLES,0,3);
    glFinish();
    const Uint64 stop=SDL_GetPerformanceCounter(),frequency=SDL_GetPerformanceFrequency();
    if(!frequency||glGetError()!=GL_NO_ERROR)return false;
    printf("Warmed %dx%d HDR extraction, %d draws completion wall time %.6f ms/draw\n",
        W,H,ITERATIONS,(double)(stop-start)*1000.0/(double)frequency/ITERATIONS);
    return true;
}

static bool run(bool benchmark)
{
    if(!load_gl())return false;
    const char* vertex_source="#version 330 core\nout vec2 uv; void main(){vec2 p[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3)); gl_Position=vec4(p[gl_VertexID],0,1);uv=p[gl_VertexID]*.5+.5;}";
    GLuint vertex=compile_shader(GL_VERTEX_SHADER,vertex_source);
    GLuint fragment=compile_shader(GL_FRAGMENT_SHADER,henka_bloom_extract_fragment);
    GLuint program=0U,vao=0U,fbo=0U,images[2]={0};
    bool okay=false;
    if(!vertex||!fragment)goto cleanup;
    program=gl.CreateProgram();
    if(!program)goto cleanup;
    gl.AttachShader(program,vertex);gl.AttachShader(program,fragment);gl.LinkProgram(program);
    GLint linked=GL_FALSE;gl.GetProgramiv(program,GL_LINK_STATUS,&linked);
    if(linked!=GL_TRUE)
    {
        char message[4096]={0};gl.GetProgramInfoLog(program,(GLsizei)sizeof(message)-1,NULL,message);
        fprintf(stderr,"Bloom extraction link: %s\n",message);goto cleanup;
    }
    gl.GenVertexArrays(1,&vao);gl.BindVertexArray(vao);
    gl.GenFramebuffers(1,&fbo);glGenTextures(2,images);
    if(!vao||!fbo||!images[0]||!images[1])goto cleanup;
    glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DITHER);glDisable(GL_FRAMEBUFFER_SRGB);gl.UseProgram(program);
    const int dimensions[][2]={{1,1},{1,3},{3,1},{2,2},{3,3},{5,7},{7,5},{8,6}};
    const float uniform[]={0.f,.49f,.5f,.51f,.99f,1.f,1.01f,1.49f,1.5f,1.51f,6.f};
    float data[8U*8U*4U];
    double max_error=0.0;size_t cases=0U;
    okay=true;
    for(size_t mode=0;mode<sizeof(dimensions)/sizeof(dimensions[0]);++mode)
    {
        const int w=dimensions[mode][0],h=dimensions[mode][1];
        for(size_t step=0;step<sizeof(uniform)/sizeof(uniform[0]);++step)
        {
            for(int i=0;i<w*h;++i)
            {
                data[(size_t)i*4U]=uniform[step];data[(size_t)i*4U+1U]=uniform[step]*.25f;
                data[(size_t)i*4U+2U]=-.2f;data[(size_t)i*4U+3U]=1.f;
            }
            if(!check(program,fbo,images[0],images[1],data,w,h,1.f,"knee",&max_error))okay=false;
            ++cases;
        }
        for(int pixel=0;pixel<w*h;++pixel)
        {
            memset(data,0,sizeof(data));data[(size_t)pixel*4U]=3.3f;data[(size_t)pixel*4U+1U]=1.1f;
            if(!check(program,fbo,images[0],images[1],data,w,h,1.f,"moving highlight",&max_error))okay=false;
            ++cases;
        }
        for(int i=0;i<w*h;++i)
        {
            data[(size_t)i*4U]=(float)(i%11)*.35f;
            data[(size_t)i*4U+1U]=(float)((i*3)%13)*.2f;
            data[(size_t)i*4U+2U]=(float)((i*7)%9)*.3f;
            data[(size_t)i*4U+3U]=1.f;
        }
        if(!check(program,fbo,images[0],images[1],data,w,h,0.f,"zero threshold",&max_error))okay=false;
        ++cases;
    }
    printf("Native production HDR extraction: %zu fixtures, max component error %.8g\n",cases,max_error);
    if(benchmark&&!benchmark_extraction(program,fbo,images[0],images[1]))okay=false;
cleanup:
    gl.BindFramebuffer(GL_FRAMEBUFFER,0U);gl.BindVertexArray(0U);gl.UseProgram(0U);
    if(fbo)gl.DeleteFramebuffers(1,&fbo);
    if(vao)gl.DeleteVertexArrays(1,&vao);
    glDeleteTextures(2,images);
    if(program)gl.DeleteProgram(program);
    if(vertex)gl.DeleteShader(vertex);
    if(fragment)gl.DeleteShader(fragment);
    return okay;
}

static henka_result initialize(henka_engine* engine,void* context)
{
    bool* flags=context;
    flags[0]=run(flags[1]);henka_engine_request_exit(engine);return HENKA_SUCCESS;
}

int main(int argc,char** argv)
{
    if(argc!=1&&(argc!=2||strcmp(argv[1],"--benchmark")!=0))return 2;
    bool flags[2]={false,argc==2};
    henka_engine_config config={0};
    config.application_name="Native HDR Extraction";
    config.window_width=128;config.window_height=128;config.window_start_hidden=true;
    config.enable_vsync=false;config.on_initialize=initialize;config.user_data=flags;
    config.asset_base_path=".";
    henka_engine* engine=NULL;
    henka_result result=henka_engine_create(&config,&engine);
    if(result==HENKA_SUCCESS){result=henka_engine_run(engine);henka_engine_destroy(engine);}
    return result==HENKA_SUCCESS&&flags[0]?0:1;
}
