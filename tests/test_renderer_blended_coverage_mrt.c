/* Zero coverage in the production basic-lit fragment must not write any scene attachment. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <henka/engine.h>
#include <henka/memory.h>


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
    "gl_Position=vec4(p,-.5,1);fragNormal=vec3(0,0,1);fragWorldPosition=vec3(p,0);"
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
static GLuint make_program(char* fragment_source,bool particle)
{
    GLuint vertex=compile_shader(GL_VERTEX_SHADER,&vertex_source,1),fragment=0U,program=0U;
    if(particle)
    {
        char* newline=strchr(fragment_source,'\n');
        if(newline)
        {
            const size_t header_length=(size_t)(newline-fragment_source)+1U;
            char* header=malloc(header_length+1U);
            if(header)
            {
                memcpy(header,fragment_source,header_length);header[header_length]='\0';
                const char* inputs[]={header,"#define HENKA_PARTICLE_SCATTER_VARIANT 1\n",newline+1};
                fragment=compile_shader(GL_FRAGMENT_SHADER,inputs,3);free(header);
            }
        }
    }
    else
    {
        const char* input=fragment_source;fragment=compile_shader(GL_FRAGMENT_SHADER,&input,1);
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
static bool unchanged(attachments a,attachments b)
{
    return memcmp(a.color,b.color,sizeof(a.color))==0&&memcmp(a.motion,b.motion,sizeof(a.motion))==0&&
        a.reactive==b.reactive&&a.roughness==b.roughness&&a.depth==b.depth;
}
static bool henka_test_float_close(float a,float b){return fabsf(a-b)<.001f;}
static bool check_case(GLuint program,GLuint alpha_texture,bool particle,int mode,float base_alpha,
    unsigned char texture_alpha,float vertex_alpha,bool texture_on,bool vertex_on,int diagnostic,
    bool expect_unchanged,bool expect_partial,unsigned passes,float seed_reactive,const char* label)
{
    const float initial_color[]={.25f,.5f,.75f,1.f},initial_motion[]={.25f,-.125f,0.f,0.f};
    const float initial_reactive[]={seed_reactive,0.f,0.f,0.f},initial_roughness[]={.75f,0.f,0.f,0.f},initial_depth=.5f;
    const unsigned char rgba[]={255U,255U,255U,texture_alpha};
    glDisable(GL_BLEND);glDepthMask(GL_TRUE);
    gl.ClearBufferfv(GL_COLOR,0,initial_color);gl.ClearBufferfv(GL_COLOR,1,initial_motion);
    gl.ClearBufferfv(GL_COLOR,2,initial_reactive);gl.ClearBufferfv(GL_COLOR,3,initial_roughness);
    gl.ClearBufferfv(GL_DEPTH,0,&initial_depth);
    attachments before=read_pixel();
    gl.ActiveTexture(GL_TEXTURE0);make_texture(alpha_texture,GL_TEXTURE_2D,GL_RGBA8,GL_RGBA,GL_UNSIGNED_BYTE,rgba,1,1);
    gl.UseProgram(program);set_base(program,base_alpha);
    set_i(program,"alphaMode",mode);set_f(program,"alphaCutoff",.5f);
    set_i(program,"useTexture",texture_on);set_i(program,"useVertexColor",vertex_on);
    set_f(program,"vertexAlpha",vertex_alpha);set_i(program,"iblDiagnosticMode",diagnostic);
    set_i(program,"useLighting",particle);set_i(program,"useParticleScattering",particle);
    set_i(program,"particleEnvironmentSampleCount",0);
    gl.Uniform3f(gl.GetUniformLocation(program,"ambientColor"),.5f,.5f,.5f);
    set_f(program,"roughness",.125f);set_f(program,"ior",1.5f);set_f(program,"specularFactor",1.f);
    set_i(program,"useMotionVectors",true);
    if(mode==2){glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glDepthMask(GL_FALSE);}
    for(unsigned i=0;i<passes;++i)glDrawArrays(GL_TRIANGLES,0,3);
    attachments after=read_pixel();
    bool pass;
    if(expect_unchanged)pass=unchanged(before,after);
    else if(expect_partial)
    {
        const float overlay=particle?.5f:1.f;
        const float opacity=base_alpha*(texture_on?(float)texture_alpha/255.f:1.f)*(vertex_on?vertex_alpha:1.f);
        float expected[4]; memcpy(expected,before.color,sizeof(expected));
        float expected_reactive=(float)before.reactive/255.f;
        for(unsigned i=0;i<passes;++i)
        {
            expected[0]=expected[0]*(1.f-opacity)+overlay*opacity;
            expected[1]*=1.f-opacity;expected[2]*=1.f-opacity;
            expected[3]=expected[3]*(1.f-opacity)+opacity*opacity;
            expected_reactive=roundf(255.f*(expected_reactive*(1.f-opacity)+opacity))/255.f;
        }
        pass=henka_test_float_close(after.color[0],expected[0])&&henka_test_float_close(after.color[1],expected[1])&&
            henka_test_float_close(after.color[2],expected[2])&&henka_test_float_close(after.color[3],expected[3])&&
            henka_test_float_close(after.motion[0],before.motion[0])&&henka_test_float_close(after.motion[1],before.motion[1])&&
            abs((int)after.reactive-(int)roundf(255.f*expected_reactive))<=1&&
            (opacity<1.f/255.f||after.reactive>before.reactive)&&
            after.roughness==before.roughness&&after.depth==before.depth;
    }
    else pass=henka_test_float_close(after.color[0],1.f)&&henka_test_float_close(after.color[1],0.f)&&henka_test_float_close(after.color[2],0.f)&&
        henka_test_float_close(after.motion[0],.4375f)&&henka_test_float_close(after.motion[1],-.25f)&&henka_test_float_close(after.depth,.25f);
    pass=pass&&glGetError()==GL_NO_ERROR;
    printf("%s color %.4f %.4f %.4f %.4f motion %.4f %.4f reactive %u roughness %u depth %.4f %s\n",
        label,(double)after.color[0],(double)after.color[1],(double)after.color[2],(double)after.color[3],
        (double)after.motion[0],(double)after.motion[1],(unsigned)after.reactive,(unsigned)after.roughness,(double)after.depth,pass?"PASS":"FAIL");
    return pass;
}
static bool run(const char* path)
{
    GLuint fbo=0U,vao=0U,programs[2]={0U},textures[7]={0U};
    char* source=read_shader(path);bool pass=false;GLint prior_pack=4;
    if(!source||!load_gl())goto cleanup;
    programs[0]=make_program(source,false);programs[1]=make_program(source,true);
    if(!programs[0]||!programs[1])goto cleanup;
    gl.GenFramebuffers(1,&fbo);gl.GenVertexArrays(1,&vao);glGenTextures(7,textures);
    gl.BindFramebuffer(GL_FRAMEBUFFER,fbo);gl.BindVertexArray(vao);gl.ActiveTexture(GL_TEXTURE3);
    const GLint formats[]={GL_RGBA16F,GL_RG16F,GL_R8,GL_R8,GL_DEPTH_COMPONENT24};
    const GLenum external[]={GL_RGBA,GL_RG,GL_RED,GL_RED,GL_DEPTH_COMPONENT};
    const GLenum targets[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1,GL_COLOR_ATTACHMENT2,GL_COLOR_ATTACHMENT3,GL_DEPTH_ATTACHMENT};
    for(unsigned i=0;i<5U;++i)
    {
        make_texture(textures[i],GL_TEXTURE_2D,formats[i],external[i],GL_FLOAT,NULL,3,3);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER,targets[i],GL_TEXTURE_2D,textures[i],0);
    }
    gl.DrawBuffers(4,targets);
    if(gl.CheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)goto cleanup;
    const unsigned char white[]={255U,255U,255U,255U};
    gl.ActiveTexture(GL_TEXTURE1);make_texture(textures[6],GL_TEXTURE_CUBE_MAP,GL_RGBA8,GL_RGBA,GL_UNSIGNED_BYTE,white,1,1);
    const char* cubes[]={"iblIrradianceMap","iblPrefilterMap","reflectionProbeMap","reflectionProbeMapSecondary","pointShadowMap"};
    for(unsigned j=0;j<2U;++j)
    {
        gl.UseProgram(programs[j]);
        for(unsigned i=0;i<sizeof(cubes)/sizeof(cubes[0]);++i)set_i(programs[j],cubes[i],1);
    }
    glViewport(0,0,3,3);glDisable(GL_SCISSOR_TEST);glDisable(GL_CULL_FACE);glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);
    glGetIntegerv(GL_PACK_ALIGNMENT,&prior_pack);glPixelStorei(GL_PACK_ALIGNMENT,1);
    pass=true;
#define CASE(p,m,b,t,v,tex,vert,diag,unchanged_value,partial,passes,seed,label) \
    do{if(!check_case(programs[p],textures[5],(p)!=0,m,b,t,v,tex,vert,diag,unchanged_value,partial,passes,seed,label))pass=false;}while(0)
    CASE(0,2,0.f,255U,1.f,false,false,0,true,false,1U,0.f,"base alpha zero");
    CASE(0,2,1.f,0U,1.f,true,false,0,true,false,1U,0.f,"texture alpha zero");
    CASE(0,2,1.f,255U,0.f,false,true,0,true,false,1U,0.f,"vertex alpha zero");
    CASE(0,2,0.f,255U,1.f,false,false,1,true,false,1U,0.f,"diagnostic alpha zero");
    CASE(0,2,.25f,255U,1.f,false,false,0,false,true,1U,0.f,"ordinary alpha .25");
    CASE(1,2,1.f,255U,0.f,false,true,0,true,false,1U,0.f,"particle alpha zero");
    CASE(1,2,1.f,255U,.25f,false,true,0,false,true,1U,0.f,"particle alpha .25");
    CASE(0,1,0.f,255U,1.f,false,false,0,true,false,1U,0.f,"masked alpha zero");
    CASE(0,1,1.f,255U,1.f,false,false,0,false,false,1U,0.f,"masked coverage");
    CASE(0,0,0.f,255U,1.f,false,false,0,false,false,1U,0.f,"opaque alpha unchanged");
    CASE(0,2,0.f,255U,1.f,false,false,0,true,false,1U,.375f,"zero coverage preserves prior reactivity");
    CASE(0,2,.25f,255U,1.f,false,false,0,false,true,2U,0.f,"two transparent layers");
    CASE(0,2,1.f,64U,1.f,true,false,0,false,true,1U,0.f,"nonzero texture alpha");
    CASE(0,2,1.f,1U,1.f,true,false,0,false,true,1U,0.f,"minimum nonzero texture coverage");
#undef CASE
cleanup:
    if(source&&programs[0])
    {
        gl.BindFramebuffer(GL_FRAMEBUFFER,0U);gl.BindVertexArray(0U);gl.UseProgram(0U);glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);glPixelStorei(GL_PACK_ALIGNMENT,prior_pack);glDeleteTextures(7,textures);
        if(fbo)gl.DeleteFramebuffers(1,&fbo);
        if(vao)gl.DeleteVertexArrays(1,&vao);
    }
    if(programs[0])gl.DeleteProgram(programs[0]);
    if(programs[1])gl.DeleteProgram(programs[1]);
    free(source);
    return pass;
}
typedef struct test_state { const char* source; bool pass; } test_state;
static henka_result initialize(henka_engine* engine,void* state)
{
    test_state* test=state;test->pass=run(test->source);henka_engine_request_exit(engine);return HENKA_SUCCESS;
}
int main(int argc,char** argv)
{
    test_state test={argc>1?argv[1]:"assets/shaders/basic_lit.frag",false};
    henka_engine_config config={0};
    config.application_name="Native zero-alpha coverage attachments";config.window_width=128;config.window_height=128;
    config.window_start_hidden=true;config.enable_vsync=false;config.asset_base_path=".";
    config.on_initialize=initialize;config.user_data=&test;
    const size_t before=henka_memory_get_allocation_count();
    henka_engine* engine=NULL;henka_result result=henka_engine_create(&config,&engine);
    if(result==HENKA_SUCCESS){result=henka_engine_run(engine);henka_engine_destroy(engine);}
    return result==HENKA_SUCCESS&&test.pass&&henka_memory_get_allocation_count()==before?0:1;
}
