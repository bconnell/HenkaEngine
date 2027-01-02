/* Production neutral thin-glass shader and renderer: exact source-over transport, fog and native material capability. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/mesh.h>
#include <henka/scene.h>
#include "henka_internal.h"


typedef struct alpha_gl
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
    PFNGLDRAWBUFFERSPROC DrawBuffers;
    PFNGLCLEARBUFFERFVPROC ClearBufferfv;
    PFNGLUNIFORM4FPROC Uniform4f;
    PFNGLUNIFORM3FPROC Uniform3f;
} alpha_gl;
static alpha_gl gl;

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
    LOAD(DeleteFramebuffers);LOAD(GetUniformLocation);LOAD(Uniform1f);LOAD(Uniform1i);LOAD(ActiveTexture);LOAD(DrawBuffers);LOAD(ClearBufferfv);LOAD(Uniform4f);LOAD(Uniform3f);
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
        fprintf(stderr,"Basic-lit shader compile: %s\n",message);
        gl.DeleteShader(shader);return 0U;
    }
    return shader;
}

static const char* vertex_source =
    "#version 330 core\n"
    "out vec3 fragNormal,fragWorldPosition,fragTangent;out vec2 fragUv,fragUv1;"
    "out float fragTangentHandedness,fragViewDepth;"
    "out vec4 fragVertexColor,fragTerrainWeights,fragLightSpacePosition,"
    "fragCascadeShadowPosition,fragLocalShadowPosition,fragCurrentClipPosition,fragPreviousClipPosition;"
    "uniform float vertexAlpha;"
    "void main(){vec2 p=gl_VertexID==0?vec2(-1,-1):gl_VertexID==1?vec2(3,-1):vec2(-1,3);"
    "gl_Position=vec4(p,-.5,1);fragNormal=vec3(0,0,1);fragWorldPosition=vec3(0);"
    "fragTangent=vec3(1,0,0);fragTangentHandedness=1;fragUv=fragUv1=vec2(.5);"
    "fragVertexColor=vec4(1,1,1,vertexAlpha);fragTerrainWeights=vec4(1,0,0,0);"
    "fragLightSpacePosition=fragCascadeShadowPosition=fragLocalShadowPosition=vec4(0,0,0,1);"
    "fragCurrentClipPosition=vec4(.5,-.25,0,1);fragPreviousClipPosition=vec4(-.375,.25,0,1);fragViewDepth=1;}";

static char* read_shader(const char* path)
{
    FILE* f=NULL; long n=0; size_t size=0; char* s=NULL;
#if defined(_WIN32)
    if(fopen_s(&f,path,"rb")!=0)return NULL;
#else
    f=fopen(path,"rb");
#endif
    if(!f)return NULL;
    if(fseek(f,0,SEEK_END)!=0||(n=ftell(f))<=0||fseek(f,0,SEEK_SET)!=0)goto done;
    size=(size_t)n;
    if(size==SIZE_MAX||(long)size!=n)goto done;
    s=malloc(size+1U);
    if(!s)goto done;
    if(fread(s,1,size,f)!=size){free(s);s=NULL;goto done;}
    s[size]='\0';
done:
    if(fclose(f)!=0){free(s);s=NULL;}
    return s;
}
static GLuint make_program(char* fragment_source)
{
    GLuint vertex=compile_shader(GL_VERTEX_SHADER,&vertex_source,1),fragment=0U,program=0U;
    /* Same explicit optical capability marker as the native compiler;
     * inject only the define into the actual production source. */
    char* newline=strchr(fragment_source,'\n');
    if(newline)
    {
        const size_t header_length=(size_t)(newline-fragment_source)+1U;
        char* header=malloc(header_length+1U);
        if(header)
        {
            memcpy(header,fragment_source,header_length);header[header_length]='\0';
            const char* inputs[]={header,"#define HENKA_THIN_OPTICAL_GLASS_VARIANT 1\n",newline+1};
            fragment=compile_shader(GL_FRAGMENT_SHADER,inputs,3);free(header);
        }
    }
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
                fprintf(stderr,"Basic-lit shader link: %s\n",message);gl.DeleteProgram(program);program=0U;
            }
        }
    }
    if(vertex)gl.DeleteShader(vertex);
    if(fragment)gl.DeleteShader(fragment);
    return program;
}
static void set_i(GLuint program,const char* name,int value)
{gl.Uniform1i(gl.GetUniformLocation(program,name),value);}
static void set_f(GLuint program,const char* name,float value)
{gl.Uniform1f(gl.GetUniformLocation(program,name),value);}
static void set_base(GLuint program,float alpha)
{gl.Uniform4f(gl.GetUniformLocation(program,"baseColor"),1.f,0.f,0.f,alpha);}
static void make_texture(GLuint id,GLenum target,GLint internal,GLenum format,GLenum type,const void* data,int w,int h)
{
    glBindTexture(target,id);
    glTexParameteri(target,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(target,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(target,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(target,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    if(target==GL_TEXTURE_CUBE_MAP)
    {
        glTexParameteri(target,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
        for(unsigned face=0;face<6U;++face)
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X+face,0,internal,w,h,0,format,type,data);
    }
    else glTexImage2D(target,0,internal,w,h,0,format,type,data);
}
typedef struct attachments { float color[4], motion[2]; unsigned char reactive,roughness; float depth; } attachments;
static attachments read_pixel(void)
{
    attachments a={0};
    glReadBuffer(GL_COLOR_ATTACHMENT0);glReadPixels(1,1,1,1,GL_RGBA,GL_FLOAT,a.color);
    glReadBuffer(GL_COLOR_ATTACHMENT1);glReadPixels(1,1,1,1,GL_RG,GL_FLOAT,a.motion);
    glReadBuffer(GL_COLOR_ATTACHMENT2);glReadPixels(1,1,1,1,GL_RED,GL_UNSIGNED_BYTE,&a.reactive);
    glReadBuffer(GL_COLOR_ATTACHMENT3);glReadPixels(1,1,1,1,GL_RED,GL_UNSIGNED_BYTE,&a.roughness);
    glReadPixels(1,1,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&a.depth);
    return a;
}
static double reference_slab(double cosine,double ior)
{
    if(ior==1.0)return 0.0;
    const double ct=sqrt(1.0-(1.0-cosine*cosine)/(ior*ior));
    const double rs=(cosine-ior*ct)/(cosine+ior*ct);
    const double rp=(ior*cosine-ct)/(ior*cosine+ct);
    const double f=(rs*rs+rp*rp)*.5;
    return 2.0*f/(1.0+f);
}
static bool check_optical(GLuint program,float cosine,float index,float coverage,
    const float behind[4],const float incident[3],bool particle,int fog_mode,float distance)
{
    const float motion[]={.25f,-.125f,0.f,0.f},reactive[]={.25f,0.f,0.f,0.f};
    const float roughness[]={.75f,0.f,0.f,0.f},depth=.5f;
    glDisable(GL_BLEND);glDepthMask(GL_TRUE);
    gl.ClearBufferfv(GL_COLOR,0,behind);gl.ClearBufferfv(GL_COLOR,1,motion);
    gl.ClearBufferfv(GL_COLOR,2,reactive);gl.ClearBufferfv(GL_COLOR,3,roughness);gl.ClearBufferfv(GL_DEPTH,0,&depth);
    const attachments prior=read_pixel();
    gl.UseProgram(program);set_base(program,coverage);
    gl.Uniform4f(gl.GetUniformLocation(program,"baseColor"),1.f,1.f,1.f,coverage);
    set_i(program,"alphaMode",2);set_i(program,"useThinOpticalGlass",1);
    set_f(program,"ior",index);set_f(program,"roughness",0.f);
    set_i(program,"useTexture",false);set_i(program,"useVertexColor",false);
    set_i(program,"useLighting",true);set_i(program,"useEnvironment",true);
    set_i(program,"useIBL",false);set_i(program,"useDynamicIBL",false);set_i(program,"environmentMode",0);
    set_f(program,"environmentIntensity",1.f);
    gl.Uniform3f(gl.GetUniformLocation(program,"environmentGroundColor"),incident[0],incident[1],incident[2]);
    gl.Uniform3f(gl.GetUniformLocation(program,"environmentHorizonColor"),incident[0],incident[1],incident[2]);
    gl.Uniform3f(gl.GetUniformLocation(program,"environmentZenithColor"),incident[0],incident[1],incident[2]);
    gl.Uniform3f(gl.GetUniformLocation(program,"cameraPosition"),distance*sqrtf(fmaxf(0.f,1.f-cosine*cosine)),0.f,distance*cosine);
    set_i(program,"fogEnabled",fog_mode>=0);
    set_i(program,"fogMode",fog_mode<0?0:fog_mode);
    set_f(program,"fogStartDistance",.5f);set_f(program,"fogEndDistance",4.f);set_f(program,"fogDensity",.2f);
    gl.Uniform3f(gl.GetUniformLocation(program,"fogColor"),.1f,.3f,.5f);
    set_i(program,"useMotionVectors",true);set_i(program,"useParticleScattering",particle);
    glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
    glDrawArrays(GL_TRIANGLES,0,3);
    const attachments after=read_pixel();
    const double r=reference_slab((double)cosine,(double)index),a=coverage*r;
    double fog_amount=0.0;
    if(fog_mode==0)fog_amount=fmin(1.0,fmax(0.0,((double)distance-.5)/3.5));
    else if(fog_mode==1)fog_amount=1.0-exp(-.2*(double)distance);
    else if(fog_mode==2)fog_amount=1.0-exp(-pow(.2*(double)distance,2.0));
    const double fog_color[]={.1,.3,.5};
    double error=0.0;for(unsigned i=0;i<3U;++i)
    {
        const double reflected=(1.0-fog_amount)*incident[i]+fog_amount*fog_color[i];
        error=fmax(error,fabs(after.color[i]-(a*reflected+(1.0-a)*behind[i])));
    }
    const unsigned expected_reactive=(unsigned)round((double)prior.reactive*(1.0-coverage)+255.0*coverage);
    const GLenum err=glGetError();
    const bool okay=error<=.0007&&fabsf(after.color[3]-1.f)<.001f&&
        memcmp(after.motion,prior.motion,sizeof(after.motion))==0&&after.roughness==prior.roughness&&after.depth==prior.depth&&
        abs((int)after.reactive-(int)expected_reactive)<=1&&err==GL_NO_ERROR;
    printf("fog %d distance %.2f ior %.3f cos %.3f C %.3f R %.9f env %.2f %.2f %.2f behind %.2f %.2f %.2f max error %.8f reactive %u/%u %s\n",
        fog_mode,(double)distance,(double)index,(double)cosine,(double)coverage,r,(double)incident[0],(double)incident[1],(double)incident[2],
        (double)behind[0],(double)behind[1],(double)behind[2],error,after.reactive,expected_reactive,okay?"PASS":"FAIL");
    return okay;
}
static bool check_aerial(GLuint program,bool combined,float distance)
{
    const float behind[]={.25f,.5f,.75f,1.f},motion[]={.25f,-.125f,0.f,0.f};
    const float reactive[]={.25f,0.f,0.f,0.f},rough[]={.75f,0.f,0.f,0.f},depth=.5f;
    gl.UseProgram(program);set_i(program,"useTexture",false);set_i(program,"useVertexColor",false);
    set_i(program,"useThinOpticalGlass",false);set_i(program,"alphaMode",0);
    set_i(program,"useLighting",false);set_i(program,"useEnvironment",true);
    set_i(program,"environmentMode",2);set_i(program,"useIBL",true);set_i(program,"useDynamicIBL",false);
    set_i(program,"useReflectionProbeMap",false);set_f(program,"environmentIntensity",1.f);
    set_f(program,"environmentAerialDensity",.1f);
    gl.Uniform3f(gl.GetUniformLocation(program,"cameraPosition"),distance*sqrtf(.75f),0.f,distance*.5f);
    gl.Uniform3f(gl.GetUniformLocation(program,"environmentSunDirection"),-.4f,-1.f,-.2f);
    gl.Uniform3f(gl.GetUniformLocation(program,"environmentHorizonColor"),.16f,.19f,.24f);
    gl.Uniform4f(gl.GetUniformLocation(program,"environmentAtmosphere"),.32f,.08f,1.f,2.2f);
    gl.Uniform4f(gl.GetUniformLocation(program,"environmentAtmosphereOptics"),.76f,.04f,8.f,6360.f);
    gl.Uniform3f(gl.GetUniformLocation(program,"environmentGroundAlbedo"),.2f,.24f,.18f);
    set_f(program,"environmentHorizonIntensity",1.f);
    set_i(program,"fogEnabled",combined);set_i(program,"fogMode",1);set_f(program,"fogDensity",.2f);
    gl.Uniform3f(gl.GetUniformLocation(program,"fogColor"),.1f,.3f,.5f);
    gl.Uniform4f(gl.GetUniformLocation(program,"baseColor"),1.f,1.f,1.f,1.f);
    glDisable(GL_BLEND);glDepthMask(GL_TRUE);
    gl.ClearBufferfv(GL_COLOR,0,behind);gl.ClearBufferfv(GL_COLOR,1,motion);
    gl.ClearBufferfv(GL_COLOR,2,reactive);gl.ClearBufferfv(GL_COLOR,3,rough);gl.ClearBufferfv(GL_DEPTH,0,&depth);
    glDrawArrays(GL_TRIANGLES,0,3);
    const attachments reference=read_pixel();
    /* Independent existing unlit draw observes the foreground transport of
     * the same known white cubemap radiance; preserve actual background. */
    gl.ClearBufferfv(GL_COLOR,0,behind);gl.ClearBufferfv(GL_COLOR,1,motion);
    gl.ClearBufferfv(GL_COLOR,2,reactive);gl.ClearBufferfv(GL_COLOR,3,rough);gl.ClearBufferfv(GL_DEPTH,0,&depth);
    const attachments prior=read_pixel();
    set_i(program,"useThinOpticalGlass",true);set_i(program,"alphaMode",2);set_f(program,"ior",1.52f);
    glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);
    glDrawArrays(GL_TRIANGLES,0,3);
    const attachments after=read_pixel();
    const double r=reference_slab(.5,1.52);
    double err=0.0,change=0.0;
    for(unsigned i=0;i<3U;++i)
    {
        err=fmax(err,fabs(after.color[i]-(r*reference.color[i]+(1.0-r)*behind[i])));
        change=fmax(change,fabs(reference.color[i]-1.0));
    }
    const GLenum gl_error=glGetError();
    const bool pass=err<=.001&&change>.01&&memcmp(after.motion,prior.motion,sizeof(after.motion))==0&&
        after.roughness==prior.roughness&&after.depth==prior.depth&&after.reactive==255U&&gl_error==GL_NO_ERROR;
    printf("aerial combined=%d distance %.2f measured foreground %.5f %.5f %.5f error %.8f %s\n",
        combined?1:0,(double)distance,(double)reference.color[0],(double)reference.color[1],
        (double)reference.color[2],err,pass?"PASS":"FAIL");
    return pass;
}
static bool run(const char* path)
{
    GLuint fbo=0U,vao=0U,program=0U,textures[7]={0U};
    bool pass=false;char* source=read_shader(path);
    if(!source||!load_gl())goto done;
    program=make_program(source);
    if(!program)goto done;
    if(gl.GetUniformLocation(program,"useThinOpticalGlass")<0){fprintf(stderr,"Thin-optical shader capability absent\n");goto done;}
    gl.GenFramebuffers(1,&fbo);gl.GenVertexArrays(1,&vao);glGenTextures(7,textures);
    gl.BindFramebuffer(GL_FRAMEBUFFER,fbo);gl.BindVertexArray(vao);gl.ActiveTexture(GL_TEXTURE3);
    const GLint formats[]={GL_RGBA16F,GL_RG16F,GL_R8,GL_R8,GL_DEPTH_COMPONENT24};
    const GLenum external[]={GL_RGBA,GL_RG,GL_RED,GL_RED,GL_DEPTH_COMPONENT};
    const GLenum targets[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1,GL_COLOR_ATTACHMENT2,GL_COLOR_ATTACHMENT3,GL_DEPTH_ATTACHMENT};
    for(unsigned i=0;i<5U;++i){make_texture(textures[i],GL_TEXTURE_2D,formats[i],external[i],GL_FLOAT,NULL,3,3);gl.FramebufferTexture2D(GL_FRAMEBUFFER,targets[i],GL_TEXTURE_2D,textures[i],0);}
    gl.DrawBuffers(4,targets);
    if(gl.CheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)goto done;
    const unsigned char white[]={255U,255U,255U,255U};
    gl.ActiveTexture(GL_TEXTURE0);make_texture(textures[5],GL_TEXTURE_2D,GL_RGBA8,GL_RGBA,GL_UNSIGNED_BYTE,white,1,1);
    gl.ActiveTexture(GL_TEXTURE1);make_texture(textures[6],GL_TEXTURE_CUBE_MAP,GL_RGBA8,GL_RGBA,GL_UNSIGNED_BYTE,white,1,1);
    const char* cubes[]={"iblIrradianceMap","iblPrefilterMap","reflectionProbeMap","reflectionProbeMapSecondary","pointShadowMap"};
    gl.UseProgram(program);
    for(unsigned i=0;i<sizeof(cubes)/sizeof(cubes[0]);++i)set_i(program,cubes[i],1);
    glViewport(0,0,3,3);glDisable(GL_SCISSOR_TEST);glDisable(GL_CULL_FACE);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glPixelStorei(GL_PACK_ALIGNMENT,1);
    const float cosines[]={1.f,.75f,.5f,.25f,.1f,.01f,0.f},coverages[]={0.f,.25f,1.f};
    const float incident[][3]={{.25f,.5f,1.f},{1.f,1.f,1.f},{0.f,0.f,0.f},{1.f,1.f,1.f}};
    const float behind[][4]={{.75f,.25f,.125f,1.f},{1.f,1.f,1.f,1.f},{1.f,1.f,1.f,1.f},{0.f,0.f,0.f,1.f}};
    pass=true;
    for(unsigned i=0;i<sizeof(cosines)/sizeof(cosines[0]);++i)
        for(unsigned j=0;j<sizeof(coverages)/sizeof(coverages[0]);++j)
            for(unsigned k=0;k<sizeof(incident)/sizeof(incident[0]);++k)
                pass=check_optical(program,cosines[i],1.52f,coverages[j],behind[k],incident[k],false,-1,1.f)&&pass;
    for(unsigned i=0;i<sizeof(cosines)/sizeof(cosines[0]);++i)
        pass=check_optical(program,cosines[i],1.f,1.f,behind[0],incident[0],false,-1,1.f)&&pass;
    for(unsigned i=0;i<sizeof(cosines)/sizeof(cosines[0]);++i)
        pass=check_optical(program,cosines[i],3.f,1.f,behind[0],incident[0],false,-1,1.f)&&pass;
    const float distances[]={.5f,2.f,8.f};
    for(int fog_mode=0;fog_mode<3;++fog_mode)
        for(unsigned j=0;j<3U;++j)
            for(unsigned k=0;k<4U;++k)
            {
                pass=check_optical(program,.5f,1.52f,1.f,behind[k],incident[k],false,fog_mode,distances[j])&&pass;
                pass=check_optical(program,.5f,1.52f,0.f,behind[k],incident[k],false,fog_mode,distances[j])&&pass;
            }
    for(int fog_mode=0;fog_mode<3;++fog_mode)
        pass=check_optical(program,.5f,1.f,1.f,behind[0],incident[0],false,fog_mode,8.f)&&pass;
    for(unsigned i=1;i<3U;++i)
    {
        pass=check_aerial(program,false,distances[i])&&pass;
        pass=check_aerial(program,true,distances[i])&&pass;
    }
done:
    if(program)
    {
        gl.BindFramebuffer(GL_FRAMEBUFFER,0U);gl.BindVertexArray(0U);gl.UseProgram(0U);
        glDisable(GL_BLEND);glDepthMask(GL_TRUE);glPixelStorei(GL_PACK_ALIGNMENT,4);glDeleteTextures(7,textures);
        if(fbo)gl.DeleteFramebuffers(1,&fbo);
        if(vao)gl.DeleteVertexArrays(1,&vao);
        gl.DeleteProgram(program);
    }
    free(source);return pass;
}
typedef struct test_state {const char* source;bool pass;} test_state;
static henka_result initialize(henka_engine* engine,void* state)
{test_state* t=state;t->pass=run(t->source);henka_engine_request_exit(engine);return HENKA_SUCCESS;}
enum { TEST_SIDE = 16, TEST_BYTES = TEST_SIDE * TEST_SIDE * 4 };

static bool capture(henka_renderer* renderer,const henka_scene* scene,
    unsigned char pixels[TEST_BYTES])
{
    for(unsigned frame=0;frame<3U;++frame)
    {
        if(henka_renderer_begin_frame(renderer)!=HENKA_SUCCESS) return false;
        henka_renderer_clear_frame(renderer);
        if(henka_renderer_draw_scene(renderer,scene)!=HENKA_SUCCESS)
        {
            (void)henka_renderer_abort_frame(renderer);
            return false;
        }
        if(frame==2U)
        {
            GLint prior=GL_BACK;
            glGetIntegerv(GL_READ_BUFFER,&prior);
            glReadBuffer(GL_BACK);
            glReadPixels((renderer->framebuffer_width-TEST_SIDE)/2,
                (renderer->framebuffer_height-TEST_SIDE)/2,
                TEST_SIDE,TEST_SIDE,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
            glReadBuffer((GLenum)prior);
            if(glGetError()!=GL_NO_ERROR)
            {
                (void)henka_renderer_abort_frame(renderer);
                return false;
            }
        }
        if(henka_renderer_end_frame(renderer)!=HENKA_SUCCESS) return false;
    }
    return true;
}

static int max_difference(const unsigned char a[TEST_BYTES],
    const unsigned char b[TEST_BYTES])
{
    int maximum=0;
    for(size_t pixel=0;pixel<TEST_SIDE*TEST_SIDE;++pixel)
        for(size_t channel=0;channel<3U;++channel)
        {
            const int delta=abs((int)a[pixel*4U+channel]-(int)b[pixel*4U+channel]);
            if(delta>maximum) maximum=delta;
        }
    return maximum;
}

#define CHECK(x) do{if(!(x)){fprintf(stderr,"Native thin-glass regression line %d: %s\n",__LINE__,#x);goto cleanup;}}while(0)
static int actual_scene_test(void)
{
    const size_t before=henka_memory_get_allocation_count();
    henka_engine_config config={0};henka_engine* engine=NULL;henka_scene* scene=NULL;
    henka_mesh* plane=NULL;henka_shader* ordinary_shader=NULL;henka_shader* glass_shader=NULL;
    henka_camera camera=henka_camera_create_orthographic(3.f,1.f,.1f,100.f);
    unsigned char baseline[TEST_BYTES],control[TEST_BYTES],glass_capture[TEST_BYTES];
    const henka_vec4 behind={.25f,.5f,.75f,1.f};int result=1;
    config.application_name="Native neutral glass material experiment";config.window_width=128;config.window_height=128;
    config.window_start_hidden=true;config.asset_base_path=".";
    CHECK(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    CHECK(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    CHECK(henka_mesh_create_plane(engine,2.f,2.f,&plane)==HENKA_SUCCESS);
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    CHECK(henka_assets_load_shader(assets,"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&ordinary_shader)==HENKA_SUCCESS);
    const henka_shader_contract_desc contract={HENKA_SHADER_CONTRACT_MATERIAL,3U};
    CHECK(henka_assets_load_shader_with_contract(assets,"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&contract,&glass_shader)==HENKA_SUCCESS);
    CHECK(glass_shader!=ordinary_shader);
    henka_material glass=henka_material_neutral_thin_glass_default();
    glass.shader=glass_shader;
    henka_material back=henka_material_default();back.shader=ordinary_shader;back.type=HENKA_MATERIAL_TYPE_UNLIT;
    back.use_lighting=false;back.base_color=behind;back.cast_shadows=false;back.receive_shadows=false;back.double_sided=true;
    CHECK(henka_material_validate(&glass)==HENKA_SUCCESS);
    henka_material invalid=glass;invalid.shader=ordinary_shader;CHECK(henka_material_validate(&invalid)!=HENKA_SUCCESS);
    invalid=glass;invalid.base_color.x=.8f;CHECK(henka_material_validate(&invalid)!=HENKA_SUCCESS);
    invalid=glass;invalid.roughness=.1f;CHECK(henka_material_validate(&invalid)!=HENKA_SUCCESS);
    invalid=glass;invalid.transmission=.5f;CHECK(henka_material_validate(&invalid)!=HENKA_SUCCESS);
    henka_entity behind_entity=henka_scene_create_entity_named(scene,"Background");
    henka_entity glass_entity=henka_scene_create_entity_named(scene,"Neutral glass");
    CHECK(behind_entity!=HENKA_INVALID_ENTITY&&glass_entity!=HENKA_INVALID_ENTITY);
    CHECK(henka_scene_set_entity_mesh(scene,behind_entity,plane)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_mesh(scene,glass_entity,plane)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_material(scene,behind_entity,back)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_material(scene,glass_entity,glass)==HENKA_SUCCESS);
    henka_transform t=henka_transform_identity();t.rotation=henka_quat_from_axis_angle((henka_vec3){1,0,0},1.57079632679f);
    CHECK(henka_scene_set_entity_transform(scene,behind_entity,t)==HENKA_SUCCESS);
    t.position.z=1.f;CHECK(henka_scene_set_entity_transform(scene,glass_entity,t)==HENKA_SUCCESS);
    camera.position=(henka_vec3){0,0,4};CHECK(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    CHECK(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    henka_scene_set_ambient_color(scene,(henka_vec3){0,0,0});
    henka_scene_environment_desc env=henka_scene_environment_default();
    env.sun.enabled=false;env.moon.enabled=false;env.stars.enabled=false;env.intensity=1.f;
    env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){0,0,0};
    CHECK(henka_scene_set_environment(scene,env)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_visible(scene,glass_entity,false)==HENKA_SUCCESS);
    CHECK(capture(engine->renderer,scene,baseline));
    CHECK(henka_scene_set_entity_visible(scene,glass_entity,true)==HENKA_SUCCESS);
    glass.ior=1.f;CHECK(henka_scene_set_entity_material(scene,glass_entity,glass)==HENKA_SUCCESS);
    CHECK(capture(engine->renderer,scene,glass_capture));
    printf("Equal-index pane vs unobstructed: max RGB error %d\n",max_difference(baseline,glass_capture));
    CHECK(max_difference(baseline,glass_capture)<=2);
    glass.ior=1.52f;CHECK(henka_scene_set_entity_material(scene,glass_entity,glass)==HENKA_SUCCESS);
    const float f=powf((glass.ior-1.f)/(glass.ior+1.f),2.f),r=2.f*f/(1.f+f);
    for(unsigned k=0;k<2U;++k)
    {
        const float incident=(float)k;
        env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){incident,incident,incident};
        CHECK(henka_scene_set_environment(scene,env)==HENKA_SUCCESS);
        CHECK(henka_scene_set_entity_visible(scene,glass_entity,true)==HENKA_SUCCESS);
        back.base_color=behind;CHECK(henka_scene_set_entity_material(scene,behind_entity,back)==HENKA_SUCCESS);
        CHECK(capture(engine->renderer,scene,glass_capture));
        CHECK(henka_scene_set_entity_visible(scene,glass_entity,false)==HENKA_SUCCESS);
        back.base_color=(henka_vec4){behind.x*(1.f-r)+incident*r,behind.y*(1.f-r)+incident*r,behind.z*(1.f-r)+incident*r,1.f};
        CHECK(henka_scene_set_entity_material(scene,behind_entity,back)==HENKA_SUCCESS);
        CHECK(capture(engine->renderer,scene,control));
        const int error=max_difference(control,glass_capture);
        printf("Native scene glass env %.1f vs analytic composited control max RGB error %d\n",(double)incident,error);
        CHECK(error<=3);
        CHECK(max_difference(baseline,glass_capture)>2);
    }
    result=0;
cleanup:
    if(scene)henka_scene_destroy(scene);
    if(plane)henka_mesh_destroy(plane);
    if(engine)henka_engine_destroy(engine);
    if(henka_memory_get_allocation_count()!=before)return 1;
    return result;
}

int main(int argc,char** argv)
{
    if(argc>2)return 2;
    test_state t={argc==2?argv[1]:"assets/shaders/basic_lit.frag",false};henka_engine_config c={0};c.application_name="Neutral thin slab native transport prototype";c.window_width=128;c.window_height=128;c.window_start_hidden=true;c.on_initialize=initialize;c.user_data=&t;c.asset_base_path=".";
    const size_t before=henka_memory_get_allocation_count();henka_engine* e=NULL;henka_result result=henka_engine_create(&c,&e);
    if(result==HENKA_SUCCESS){result=henka_engine_run(e);henka_engine_destroy(e);}
    if(result!=HENKA_SUCCESS||!t.pass||henka_memory_get_allocation_count()!=before)return 1;
    return actual_scene_test();
}
