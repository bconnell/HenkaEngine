/* Native production GLSL coverage and cascade-blend regression. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <henka/engine.h>

typedef struct coverage_test
{
    const char* shader_path;
    bool passed;
} coverage_test;

static struct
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
    PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation;
    PFNGLUNIFORM1IPROC Uniform1i;
    PFNGLUNIFORM1FPROC Uniform1f;
    PFNGLUNIFORM4FPROC Uniform4f;
    PFNGLACTIVETEXTUREPROC ActiveTexture;
    PFNGLGENVERTEXARRAYSPROC GenVertexArrays;
    PFNGLBINDVERTEXARRAYPROC BindVertexArray;
    PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays;
} gl;

static bool load_gl(void)
{
#define LOAD(name) do { SDL_FunctionPointer address = SDL_GL_GetProcAddress("gl" #name); \
    if (address == NULL || sizeof(address) != sizeof(gl.name)) return false; \
    memcpy(&gl.name, &address, sizeof(address)); } while (0)
    LOAD(CreateShader); LOAD(ShaderSource); LOAD(CompileShader);
    LOAD(GetShaderiv); LOAD(GetShaderInfoLog); LOAD(DeleteShader);
    LOAD(CreateProgram); LOAD(AttachShader); LOAD(LinkProgram); LOAD(GetProgramiv);
    LOAD(GetProgramInfoLog); LOAD(DeleteProgram); LOAD(UseProgram);
    LOAD(GetUniformLocation); LOAD(Uniform1i); LOAD(Uniform1f); LOAD(Uniform4f); LOAD(ActiveTexture);
    LOAD(GenVertexArrays); LOAD(BindVertexArray); LOAD(DeleteVertexArrays);
#undef LOAD
    return true;
}

static char* production_prefix(const char* path)
{
    FILE* file = NULL;
    char* source = NULL;
    char* begin;
    long bytes;
#ifdef _WIN32
    if (fopen_s(&file, path, "rb") != 0) return NULL;
#else
    file = fopen(path, "rb");
#endif
    if (file == NULL) return NULL;
    if (fseek(file, 0, SEEK_END) != 0 || (bytes = ftell(file)) <= 0 ||
        bytes > 1024L * 1024L || fseek(file, 0, SEEK_SET) != 0)
        goto cleanup;
    source = (char*)malloc((size_t)bytes + 1U);
    if (source == NULL || fread(source, 1U, (size_t)bytes, file) != (size_t)bytes)
        goto cleanup;
    source[bytes] = '\0';
    begin = strstr(source, "void main()");
    if (begin == NULL) goto cleanup;
    *begin = '\0';
    if (fclose(file) != 0) { free(source); return NULL; }
    return source;
cleanup:
    free(source);
    (void)fclose(file);
    return NULL;
}

static GLuint compile_shader(GLenum type, const char* const* strings, GLsizei count)
{
    GLuint shader = gl.CreateShader(type);
    GLint ok = GL_FALSE;
    if (shader == 0U) return 0U;
    gl.ShaderSource(shader, count, strings, NULL);
    gl.CompileShader(shader);
    gl.GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        char log[2048] = {0};
        gl.GetShaderInfoLog(shader, (GLsizei)sizeof(log)-1, NULL, log);
        fprintf(stderr, "Directional coverage shader compile: %s\n", log);
        gl.DeleteShader(shader); return 0U;
    }
    return shader;
}

typedef struct coverage_case
{
    const char* label;
    float near_projection[4],far_projection[4],view_depth;
    bool near_enabled,far_enabled;
    float near_texel,far_texel,expected;
} coverage_case;
static void depth_texture(GLuint texture,unsigned texture_unit,float level)
{
    float values[16U*16U],border[4]={1.f,1.f,1.f,1.f};
    for(size_t i=0;i<sizeof(values)/sizeof(values[0]);++i)values[i]=level;
    gl.ActiveTexture((GLenum)(GL_TEXTURE0+texture_unit));glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
    glTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_BORDER_COLOR,border);
    glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,16,16,0,GL_DEPTH_COMPONENT,GL_FLOAT,values);
}

static void uniform4(GLuint program,const char* name,const float v[4])
{ gl.Uniform4f(gl.GetUniformLocation(program,name),v[0],v[1],v[2],v[3]); }

static bool check_sample(GLuint program,const GLuint textures[2],const coverage_case* sample,float* max_error)
{
    unsigned char rgba[4]={0};
    depth_texture(textures[0],0U,sample->near_texel);depth_texture(textures[1],1U,sample->far_texel);
    uniform4(program,"testNear",sample->near_projection);uniform4(program,"testFar",sample->far_projection);
    gl.Uniform1f(gl.GetUniformLocation(program,"testViewDepth"),sample->view_depth);
    gl.Uniform1i(gl.GetUniformLocation(program,"useShadowMap"),sample->near_enabled?1:0);
    gl.Uniform1i(gl.GetUniformLocation(program,"useCascadeShadowMap"),sample->far_enabled?1:0);
    glDrawArrays(GL_TRIANGLES,0,3);
    glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
    if(glGetError()!=GL_NO_ERROR)return false;
    const float actual=(float)rgba[0]/255.f,error=fabsf(actual-sample->expected);
    *max_error=fmaxf(*max_error,error);
    if(error>.008f)
    {
        fprintf(stderr,"%s: shadow %.6f expected %.6f\n",sample->label,(double)actual,(double)sample->expected);
        return false;
    }
    return true;
}
static bool run_coverage(const char* shader_path)
{
    const coverage_case samples[]={
        {"foreground near misses, far occludes",{1.2f,0,0,1},{0,0,0,1},4,true,true,.25f,.25f,0},
        {"near misses during overlap",{1.2f,0,0,1},{0,0,0,1},18,true,true,.25f,.25f,0},
        {"far-only beyond blend",{1.2f,0,0,1},{0,0,0,1},24,true,true,.25f,.25f,0},
        {"far misses beyond overlap",{0,0,0,1},{0,1.2f,0,1},24,true,true,.25f,.25f,0},
        {"far misses during overlap",{0,0,0,1},{0,0,1.2f,1},18,true,true,.25f,.25f,0},
        {"both miss",{1.2f,0,0,1},{0,-1.2f,0,1},18,true,true,.25f,.25f,1},
        {"near disabled",{0,0,0,1},{0,0,0,1},4,false,true,.25f,.25f,0},
        {"far disabled",{0,0,0,1},{0,0,0,1},24,true,false,.25f,.25f,0},
        {"both disabled",{0,0,0,1},{0,0,0,1},18,false,false,.25f,.25f,1},
        {"near W invalid",{0,0,0,0},{0,0,0,1},4,true,true,.25f,.25f,0},
        {"far W invalid",{0,0,0,1},{0,0,0,0},24,true,true,.25f,.25f,0},
        {"both valid before split",{0,0,0,1},{0,0,0,1},14,true,true,.75f,.25f,1},
        {"both valid split",{0,0,0,1},{0,0,0,1},18,true,true,.75f,.25f,.5f},
        {"both valid after split",{0,0,0,1},{0,0,0,1},22,true,true,.75f,.25f,0},
        {"both valid occluded",{0,0,0,1},{0,0,0,1},18,true,true,.25f,.25f,0},
        {"both valid lit",{0,0,0,1},{0,0,0,1},18,true,true,.75f,.75f,1},
        {"near footprint on edge",{.99f,0,0,1},{0,0,0,1},4,true,true,.25f,.25f,0},
        {"near footprint at boundary",{1,0,0,1},{0,0,0,1},4,true,true,.25f,.25f,0},
        {"near footprint just outside",{1.01f,0,0,1},{0,0,0,1},4,true,true,.25f,.25f,0},
        {"far footprint on edge",{0,0,0,1},{0,.99f,0,1},24,true,true,.25f,.25f,0},
        {"far footprint at boundary",{0,0,0,1},{0,1,0,1},24,true,true,.25f,.25f,0},
        {"near footprint continuous transition",{.625f,0,0,1},{0,0,0,1},4,true,true,.75f,.25f,.5f},
        {"far footprint continuous transition",{0,0,0,1},{0,.75f,0,1},24,true,true,.25f,.75f,.5f}
    };
    char* source=production_prefix(shader_path);
    GLuint vertex=0U,fragment=0U,program=0U,vao=0U,textures[2]={0};
    GLint linked=GL_FALSE;bool pass=false;float max_error=0.f;
    const char* vs="#version 330 core\nuniform vec4 testNear;uniform vec4 testFar;uniform float testViewDepth;out vec4 fragLightSpacePosition;out vec4 fragCascadeShadowPosition;out float fragViewDepth;void main(){vec2 p[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));gl_Position=vec4(p[gl_VertexID],0,1);fragLightSpacePosition=testNear;fragCascadeShadowPosition=testFar;fragViewDepth=testViewDepth;}";
    const char* post="\nvoid main(){float value=shadowFactor(vec3(0,1,0),vec3(0,1,0));outColor=vec4(value,value,value,1.0);}";
    if(source==NULL||!load_gl())goto cleanup;
    const char* fs[2]={source,post};
    vertex=compile_shader(GL_VERTEX_SHADER,&vs,1);fragment=compile_shader(GL_FRAGMENT_SHADER,fs,2);
    if(!vertex||!fragment)goto cleanup;
    program=gl.CreateProgram();if(!program)goto cleanup;
    gl.AttachShader(program,vertex);gl.AttachShader(program,fragment);gl.LinkProgram(program);
    gl.GetProgramiv(program,GL_LINK_STATUS,&linked);
    if(linked!=GL_TRUE)
    {
        char log[2048]={0};gl.GetProgramInfoLog(program,(GLsizei)sizeof(log)-1,NULL,log);
        fprintf(stderr,"Directional coverage link: %s\n",log);goto cleanup;
    }
    gl.GenVertexArrays(1,&vao);gl.BindVertexArray(vao);glGenTextures(2,textures);
    gl.UseProgram(program);gl.Uniform1i(gl.GetUniformLocation(program,"shadowMap"),0);
    gl.Uniform1i(gl.GetUniformLocation(program,"cascadeShadowMap"),1);
    gl.Uniform1f(gl.GetUniformLocation(program,"cascadeSplitDistance"),18.f);
    gl.Uniform1f(gl.GetUniformLocation(program,"cascadeBlendDistance"),4.f);
    glViewport(0,0,1,1);glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);glDisable(GL_DITHER);glDisable(GL_FRAMEBUFFER_SRGB);
    glReadBuffer(GL_BACK);pass=true;
    for(size_t i=0;i<sizeof(samples)/sizeof(samples[0]);++i)
        if(!check_sample(program,textures,&samples[i],&max_error))pass=false;
    printf("Production directional cascade coverage: %zu fixtures, max framebuffer error %.6f\n",
        sizeof(samples)/sizeof(samples[0]),(double)max_error);
cleanup:
    if(program){gl.UseProgram(0U);gl.DeleteProgram(program);}
    if(vertex)gl.DeleteShader(vertex);
    if(fragment)gl.DeleteShader(fragment);
    if(vao){gl.BindVertexArray(0U);gl.DeleteVertexArrays(1,&vao);}
    glDeleteTextures(2,textures);free(source);
    return pass;
}
static henka_result initialize(henka_engine* engine,void* context)
{
    coverage_test* test=context;
    test->passed=run_coverage(test->shader_path);
    henka_engine_request_exit(engine);return HENKA_SUCCESS;
}
int main(int argc,char** argv)
{
    if(argc!=2)return 2;
    coverage_test test={argv[1],false};
    henka_engine_config config={0};
    config.application_name="Native Directional Coverage";config.window_width=128;config.window_height=128;
    config.window_start_hidden=true;config.enable_vsync=false;config.asset_base_path=".";
    config.on_initialize=initialize;config.user_data=&test;
    henka_engine* engine=NULL;
    henka_result r=henka_engine_create(&config,&engine);
    if(r==HENKA_SUCCESS){r=henka_engine_run(engine);henka_engine_destroy(engine);}
    return r==HENKA_SUCCESS&&test.passed?0:1;
}
