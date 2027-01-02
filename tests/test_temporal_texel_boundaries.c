/* Execute the actual production presentation shader at native texel centers. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include "renderer/renderer_presentation_shader.h"

typedef struct temporal_gl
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
} temporal_gl;
static temporal_gl gl;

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

static GLuint compile_shader(GLenum type,const char* const* sources,GLsizei count)
{
    GLuint shader=gl.CreateShader(type);
    GLint okay=GL_FALSE;
    if(!shader)return 0U;
    gl.ShaderSource(shader,count,sources,NULL);gl.CompileShader(shader);
    gl.GetShaderiv(shader,GL_COMPILE_STATUS,&okay);
    if(okay!=GL_TRUE)
    {
        char message[4096]={0};
        gl.GetShaderInfoLog(shader,(GLsizei)sizeof(message)-1,NULL,message);
        fprintf(stderr,"Temporal shader compile: %s\n",message);
        gl.DeleteShader(shader);return 0U;
    }
    return shader;
}

static GLuint make_program(void)
{
    GLuint vertex=compile_shader(GL_VERTEX_SHADER,&henka_presentation_tone_vertex,1);
    GLuint fragment=compile_shader(GL_FRAGMENT_SHADER,henka_presentation_tone_fragment,
        (GLsizei)(sizeof(henka_presentation_tone_fragment)/sizeof(henka_presentation_tone_fragment[0])));
    GLuint program=0U;
    if(vertex&&fragment)
    {
        program=gl.CreateProgram();
        if(program)
        {
            GLint linked=GL_FALSE;
            gl.AttachShader(program,vertex);gl.AttachShader(program,fragment);gl.LinkProgram(program);
            gl.GetProgramiv(program,GL_LINK_STATUS,&linked);
            if(linked!=GL_TRUE)
            {
                char message[4096]={0};gl.GetProgramInfoLog(program,(GLsizei)sizeof(message)-1,NULL,message);
                fprintf(stderr,"Temporal shader link: %s\n",message);gl.DeleteProgram(program);program=0U;
            }
        }
    }
    if(vertex)gl.DeleteShader(vertex);
    if(fragment)gl.DeleteShader(fragment);
    return program;
}
static void texture(GLuint id,unsigned unit,int w,int h,GLint internal,GLenum format,GLenum filter,const float* data)
{
    gl.ActiveTexture((GLenum)(GL_TEXTURE0+unit));glBindTexture(GL_TEXTURE_2D,id);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,(GLint)filter);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,(GLint)filter);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,internal,w,h,0,format,GL_FLOAT,data);
}
static float presentation(float x)
{
    const float v=(x*(2.51f*x+.03f))/(x*(2.43f*x+.59f)+.14f);
    return powf(fminf(fmaxf(v,0.f),1.f),1.f/2.2f);
}
static void set_i(GLuint program,const char* name,int value)
{gl.Uniform1i(gl.GetUniformLocation(program,name),value);}
static void set_f(GLuint program,const char* name,float value)
{gl.Uniform1f(gl.GetUniformLocation(program,name),value);}
static bool sample(int x,int y,float expected,const char* label,int w,int h)
{
    unsigned char result[4]={0};
    glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,result);
    const float actual=(float)result[0]/255.f;
    const bool pass=fabsf(actual-expected)<=2.f/255.f&&glGetError()==GL_NO_ERROR;
    printf("%dx%d %s (%d,%d): actual %.6f expected %.6f %s\n",w,h,label,x,y,(double)actual,(double)expected,pass?"PASS":"FAIL");
    return pass;
}
typedef enum depth_case { DEPTH_EDGE_VALID, DEPTH_ALL_VALID, DEPTH_EDGE_INVALID, HISTORY_DISABLED, REPROJECT_OUTSIDE, SHARPEN_EDGE } depth_case;
static bool fixture(GLuint program,GLuint fbo,const GLuint textures[6],int w,int h,bool transpose,depth_case mode)
{
    const size_t count=(size_t)w*(size_t)h;
    float* hdr=calloc(count*4U,sizeof(float));
    float* history=calloc(count*4U,sizeof(float));
    float* depth=calloc(count,sizeof(float));
    float* previous_depth=calloc(count,sizeof(float));
    float* motion=calloc(count*2U,sizeof(float));
    bool pass=false;
    if(!hdr||!history||!depth||!previous_depth||!motion)goto cleanup;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)
    {
        const size_t i=(size_t)y*(size_t)w+(size_t)x;
        const int longitudinal=transpose?y:x, extent=transpose?h:w;
        const bool edge=longitudinal==0||longitudinal==extent-1;
        const int short_axis=transpose?x:y;
        const float luminance=short_axis==0?.03f:short_axis==1?
            ((mode==SHARPEN_EDGE&&!edge)?.5f:.125f):1.f;
        for(unsigned c=0;c<3U;++c){hdr[i*4U+c]=luminance;history[i*4U+c]=edge?230.f/255.f:77.f/255.f;}
        hdr[i*4U+3U]=history[i*4U+3U]=1.f;
        depth[i]=.5f;
        previous_depth[i]=(mode==DEPTH_EDGE_VALID&&!edge)||(mode==DEPTH_EDGE_INVALID&&edge)||mode==SHARPEN_EDGE?.9f:.5f;
        if(mode==REPROJECT_OUTSIDE&&edge)
            motion[i*2U+(transpose?1U:0U)]=(longitudinal==0?2.f:-2.f)/(float)extent;
    }
    texture(textures[0],0U,w,h,GL_RGBA16F,GL_RGBA,GL_LINEAR,hdr);
    texture(textures[1],1U,w,h,GL_RGBA8,GL_RGBA,GL_LINEAR,history);
    texture(textures[2],2U,w,h,GL_DEPTH_COMPONENT24,GL_DEPTH_COMPONENT,GL_NEAREST,depth);
    texture(textures[3],3U,w,h,GL_DEPTH_COMPONENT24,GL_DEPTH_COMPONENT,GL_NEAREST,previous_depth);
    texture(textures[4],4U,w,h,GL_RG16F,GL_RG,GL_NEAREST,motion);
    texture(textures[5],5U,w,h,GL_RGBA8,GL_RGBA,GL_NEAREST,NULL);
    gl.BindFramebuffer(GL_FRAMEBUFFER,fbo);
    gl.FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,textures[5],0);
    if(gl.CheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)goto cleanup;
    glDrawBuffer(GL_COLOR_ATTACHMENT0);glReadBuffer(GL_COLOR_ATTACHMENT0);
    glViewport(0,0,w,h);glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);glDisable(GL_DITHER);
    gl.UseProgram(program);
    set_i(program,"hdrTexture",0);set_i(program,"historyTexture",1);
    set_i(program,"depthTexture",2);set_i(program,"historyDepthTexture",3);set_i(program,"motionTexture",4);
    set_i(program,"useTemporalHistory",mode==HISTORY_DISABLED?0:1);
    set_i(program,"useMotionVectors",mode==REPROJECT_OUTSIDE?1:0);
    set_f(program,"temporalBlend",.9f);set_f(program,"sharpenStrength",mode==SHARPEN_EDGE?.2f:0.f);
    glDrawArrays(GL_TRIANGLES,0,3);
    const float current=presentation(.125f);
    float outer_expected=(mode==DEPTH_EDGE_VALID||mode==DEPTH_ALL_VALID)?current*.1f+(230.f/255.f)*.9f:current;
    float inner_expected=(mode==DEPTH_EDGE_VALID||mode==HISTORY_DISABLED)?current:current*.1f+(77.f/255.f)*.9f;
    if(mode==SHARPEN_EDGE)
    {
        const float adjacent=(transpose?h:w)>1?presentation(.5f):current;
        outer_expected=fminf(fmaxf(current+.2f*(current-(current+adjacent+presentation(.03f)+presentation(1.f))*.25f),0.f),1.f);
        const float middle=presentation(.5f);
        const float neighbor=(transpose?h:w)==3?current:middle;
        inner_expected=fminf(fmaxf(middle+.2f*(middle-(neighbor*2.f+presentation(.03f)+presentation(1.f))*.25f),0.f),1.f);
    }
    const char* descriptions[]={"valid edge prior depth","valid edge prior color","invalid edge prior depth","history disabled","out-of-domain reprojection","sharpen edge"};
    pass=sample(transpose?1:0,transpose?0:1,outer_expected,descriptions[mode],w,h);
    pass=sample(transpose?1:w-1,transpose?h-1:1,outer_expected,descriptions[mode],w,h)&&pass;
    if((transpose?h:w)>2)pass=sample(transpose?1:w/2,transpose?h/2:1,inner_expected,"interior control",w,h)&&pass;
cleanup:
    free(motion);free(previous_depth);free(depth);free(history);free(hdr);
    return pass;
}
static bool run(void)
{
    if(!load_gl())return false;
    GLuint program=make_program(),fbo=0U,vao=0U,textures[6]={0};
    bool pass=program!=0U;
    if(!pass)goto cleanup;
    gl.GenFramebuffers(1,&fbo);gl.GenVertexArrays(1,&vao);glGenTextures(6,textures);
    gl.BindVertexArray(vao);
    for(int mode=DEPTH_EDGE_VALID;mode<=SHARPEN_EDGE;++mode)
    {
        pass=fixture(program,fbo,textures,1920,3,false,(depth_case)mode)&&pass;
        pass=fixture(program,fbo,textures,3,1920,true,(depth_case)mode)&&pass;
        pass=fixture(program,fbo,textures,1,3,false,(depth_case)mode)&&pass;
        pass=fixture(program,fbo,textures,3,1,true,(depth_case)mode)&&pass;
        pass=fixture(program,fbo,textures,3,3,false,(depth_case)mode)&&pass;
        pass=fixture(program,fbo,textures,3,3,true,(depth_case)mode)&&pass;
    }
cleanup:
    gl.BindFramebuffer(GL_FRAMEBUFFER,0U);gl.BindVertexArray(0U);gl.UseProgram(0U);
    glDeleteTextures(6,textures);
    if(fbo)gl.DeleteFramebuffers(1,&fbo);
    if(vao)gl.DeleteVertexArrays(1,&vao);
    if(program)gl.DeleteProgram(program);
    return pass;
}
static henka_result initialize(henka_engine* engine,void* state)
{
    bool* pass=state;*pass=run();henka_engine_request_exit(engine);return HENKA_SUCCESS;
}
int main(void)
{
    bool pass=false;henka_engine_config config={0};
    config.application_name="Native temporal texel boundaries";
    config.window_width=128;config.window_height=128;config.enable_vsync=false;config.window_start_hidden=true;
    config.asset_base_path=".";config.on_initialize=initialize;config.user_data=&pass;
    henka_engine* engine=NULL;henka_result r=henka_engine_create(&config,&engine);
    if(r==HENKA_SUCCESS){r=henka_engine_run(engine);henka_engine_destroy(engine);}
    return r==HENKA_SUCCESS&&pass&&henka_memory_get_allocation_count()==0U?0:1;
}
