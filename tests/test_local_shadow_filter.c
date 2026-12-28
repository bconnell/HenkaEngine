/* Execute the production GLSL spotlight comparison filter against a small
 * owned depth texture. The independent CPU oracle interpolates the four
 * neighboring legacy 3x3 comparison kernels, not sampled depths. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <henka/engine.h>

typedef struct shadow_test
{
    const char* shader_path;
    bool passed;
} shadow_test;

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
    PFNGLUNIFORM3FPROC Uniform3f;
    PFNGLUNIFORM4FPROC Uniform4f;
    PFNGLGENVERTEXARRAYSPROC GenVertexArrays;
    PFNGLBINDVERTEXARRAYPROC BindVertexArray;
    PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays;
    PFNGLACTIVETEXTUREPROC ActiveTexture;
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
    LOAD(GetUniformLocation); LOAD(Uniform1i); LOAD(Uniform3f); LOAD(Uniform4f);
    LOAD(GenVertexArrays); LOAD(BindVertexArray); LOAD(DeleteVertexArrays); LOAD(ActiveTexture);
#undef LOAD
    return true;
}

static char* production_function(const char* path)
{
    FILE* file = NULL;
    char* source = NULL;
    char* begin;
    char* end;
    int nesting = 0;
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
    begin = strstr(source, "float localShadowFactor(vec3 normal, vec3 lightDir)");
    if (begin == NULL) goto cleanup;
    end = strchr(begin, '{');
    if (end == NULL) goto cleanup;
    do {
        if (*end == '{') ++nesting;
        if (*end == '}') --nesting;
        ++end;
    } while (*end != '\0' && nesting > 0);
    if (nesting != 0) goto cleanup;
    memmove(source, begin, (size_t)(end - begin));
    source[end - begin] = '\0';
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
        fprintf(stderr, "Shader regression compile: %s\n", log);
        gl.DeleteShader(shader); return 0U;
    }
    return shader;
}

static float legacy_center(const float* depth, int cx, int cy, float reference)
{
    float lit = 0.0f;
    for (int y = cy-1; y <= cy+1; ++y)
        for (int x = cx-1; x <= cx+1; ++x) {
            const float sample = x < 0 || x >= 4 || y < 0 || y >= 4 ? 1.0f : depth[y*4+x];
            lit += sample >= reference ? 1.0f : 0.0f;
        }
    return lit/9.0f;
}
static float expected(const float* depth, float u, float v, float z, float ndotl, bool enabled, float w)
{
    if (!enabled || fabsf(w) <= 0.0001f || u < 0.0f || u > 1.0f ||
        v < 0.0f || v > 1.0f || z < 0.0f || z > 1.0f) return 1.0f;
    const float x = u*4.0f-.5f, y = v*4.0f-.5f;
    const int ix = (int)floorf(x), iy = (int)floorf(y);
    const float fx = x-(float)ix, fy = y-(float)iy;
    const float reference = z-fmaxf(.0015f*(1.0f-ndotl),.0005f);
    const float a = legacy_center(depth,ix,iy,reference)*(1.0f-fx)+legacy_center(depth,ix+1,iy,reference)*fx;
    const float b = legacy_center(depth,ix,iy+1,reference)*(1.0f-fx)+legacy_center(depth,ix+1,iy+1,reference)*fx;
    return a*(1.0f-fy)+b*fy;
}

static bool check_sample(GLuint program, const float* depth, float u, float v, float z,
    float ndotl, bool enabled, float w, unsigned int* cases, float* out_error)
{
    unsigned char rgba[4] = {0};
    const float want = expected(depth,u,v,z,ndotl,enabled,w);
    gl.Uniform1i(gl.GetUniformLocation(program,"useLocalShadowMap"), enabled ? 1 : 0);
    gl.Uniform4f(gl.GetUniformLocation(program,"fragLocalShadowPosition"),
        (2.0f*u-1.0f)*w,(2.0f*v-1.0f)*w,(2.0f*z-1.0f)*w,w);
    gl.Uniform3f(gl.GetUniformLocation(program,"testLightDir"),
        sqrtf(fmaxf(0.0f,1.0f-ndotl*ndotl)),ndotl,0.0f);
    glDrawArrays(GL_TRIANGLES,0,3);
    glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
    if (glGetError() != GL_NO_ERROR) return false;
    const float error=fabsf((float)rgba[0]/255.0f-want);
    *out_error=fmaxf(*out_error,error);
    ++*cases;
    if (error > .009f) {
        fprintf(stderr,"Shadow filter mismatch u=%.4f v=%.4f z=%.4f got=%.5f expected=%.5f\n",
            u,v,z,(float)rgba[0]/255.0f,want);
        return false;
    }
    return true;
}

static bool run_filter(const char* shader_path)
{
    char* function = production_function(shader_path);
    GLuint vertex=0U, fragment=0U, program=0U, vao=0U, texture=0U;
    GLint ok=GL_FALSE;
    bool pass=false;
    unsigned int cases=0U;
    float maximum_error=0.0f;
    /* Positive/negative and boundary controls with arbitrary depth step. */
    const float step[16]={.25f,.25f,.75f,.75f,.25f,.25f,.75f,.75f,
        .25f,.25f,.75f,.75f,.25f,.25f,.75f,.75f};
    const float grid[16]={.25f,.75f,.25f,.75f,.75f,.25f,.75f,.25f,
        .25f,.75f,.75f,.25f,.75f,.25f,.25f,.75f};
    const float bias[16]={.5f,.5f,.5f,.5f,.5f,.5f,.5f,.5f,
        .5f,.5f,.5f,.5f,.5f,.5f,.5f,.5f};
    const float border[4]={1,1,1,1};
    const char* vs="#version 330 core\nvoid main(){vec2 p[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3)); gl_Position=vec4(p[gl_VertexID],0,1);}";
    const char* pre="#version 330 core\nuniform sampler2D localShadowMap; uniform bool useLocalShadowMap; uniform vec4 fragLocalShadowPosition; uniform vec3 testLightDir; out vec4 outColor; float saturate(float v){return clamp(v,0.,1.);}\n";
    const char* post="\nvoid main(){float f=localShadowFactor(vec3(0,1,0),testLightDir); outColor=vec4(f,f,f,1.);}";
    if (function == NULL || !load_gl()) goto cleanup;
    const char* fs[3]={pre,function,post};
    vertex=compile_shader(GL_VERTEX_SHADER,&vs,1);
    fragment=compile_shader(GL_FRAGMENT_SHADER,fs,3);
    if (!vertex || !fragment) goto cleanup;
    program=gl.CreateProgram();
    if (!program) goto cleanup;
    gl.AttachShader(program,vertex);gl.AttachShader(program,fragment);gl.LinkProgram(program);
    gl.GetProgramiv(program,GL_LINK_STATUS,&ok);
    if (ok!=GL_TRUE) {
        char log[2048]={0};gl.GetProgramInfoLog(program,(GLsizei)sizeof(log)-1,NULL,log);
        fprintf(stderr,"Shadow regression link: %s\n",log);goto cleanup;
    }
    gl.GenVertexArrays(1,&vao);gl.BindVertexArray(vao);
    gl.ActiveTexture(GL_TEXTURE0);glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
    glTexParameterfv(GL_TEXTURE_2D,GL_TEXTURE_BORDER_COLOR,border);
    gl.UseProgram(program);gl.Uniform1i(gl.GetUniformLocation(program,"localShadowMap"),0);
    glViewport(0,0,1,1);glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);glDisable(GL_DITHER);glDisable(GL_FRAMEBUFFER_SRGB);
    glReadBuffer(GL_BACK);
    glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,4,4,0,GL_DEPTH_COMPONENT,GL_FLOAT,step);
    for (int phase=0;phase<=16;++phase)
        if (!check_sample(program,step,.375f+.25f*(float)phase/16.0f,.375f,.5f,1,true,1,&cases,&maximum_error))
            goto cleanup;
    glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,4,4,0,GL_DEPTH_COMPONENT,GL_FLOAT,grid);
    for (int x=0;x<=16;++x)for(int y=0;y<=16;++y)
        if (!check_sample(program,grid,(float)x/16,(float)y/16,.5f,1,true,1,&cases,&maximum_error))
            goto cleanup;
    if (!check_sample(program,grid,-.01f,.5f,.5f,1,true,1,&cases,&maximum_error) ||
        !check_sample(program,grid,1.01f,.5f,.5f,1,true,1,&cases,&maximum_error) ||
        !check_sample(program,grid,.5f,.5f,.5f,1,false,1,&cases,&maximum_error) ||
        !check_sample(program,grid,.5f,.5f,.5f,1,true,0,&cases,&maximum_error) ||
        !check_sample(program,grid,.5f,.5f,-.02f,1,true,1,&cases,&maximum_error))
        goto cleanup;
    glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,4,4,0,GL_DEPTH_COMPONENT,GL_FLOAT,bias);
    if (!check_sample(program,bias,.5f,.5f,.5004f,1,true,1,&cases,&maximum_error) ||
        !check_sample(program,bias,.5f,.5f,.5006f,1,true,1,&cases,&maximum_error) ||
        !check_sample(program,bias,.5f,.5f,.5014f,0,true,1,&cases,&maximum_error) ||
        !check_sample(program,bias,.5f,.5f,.5016f,0,true,1,&cases,&maximum_error))
        goto cleanup;
    printf("Native production local shadow filter: %u comparison/phase/border/bias cases, max framebuffer error %.6f\n",cases,(double)maximum_error);
    pass=true;
cleanup:
    if (program) {gl.UseProgram(0U);gl.DeleteProgram(program);}
    if (vertex) gl.DeleteShader(vertex);
    if (fragment) gl.DeleteShader(fragment);
    if (vao) {gl.BindVertexArray(0U);gl.DeleteVertexArrays(1,&vao);}
    if (texture) glDeleteTextures(1,&texture);
    free(function);
    return pass;
}
static henka_result initialize(henka_engine* engine,void* context)
{
    shadow_test* test=(shadow_test*)context;
    test->passed=run_filter(test->shader_path);
    henka_engine_request_exit(engine);
    return HENKA_SUCCESS;
}
int main(int argc,char** argv)
{
    if (argc!=2) return 2;
    shadow_test test={argv[1],false};
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    config.application_name="Native Local Shadow Filter Test";
    config.window_width=128;config.window_height=128;config.enable_vsync=false;
    config.asset_base_path=".";config.on_initialize=initialize;config.user_data=&test;
    henka_result result=henka_engine_create(&config,&engine);
    if (result==HENKA_SUCCESS){result=henka_engine_run(engine);henka_engine_destroy(engine);}
    return result==HENKA_SUCCESS && test.passed ? 0 : 1;
}
