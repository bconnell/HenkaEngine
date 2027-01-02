/* Execute the actual production projection functions using a native OpenGL
 * framebuffer; independent double-precision slab oracle. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <henka/engine.h>

typedef struct projection_test
{
    const char* shader_path;
    bool passed;
} projection_test;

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
    LOAD(GetUniformLocation); LOAD(Uniform1i); LOAD(Uniform3f);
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
        fprintf(stderr, "Probe projection regression compile: %s\n", log);
        gl.DeleteShader(shader); return 0U;
    }
    return shader;
}

typedef struct projection_case
{
    const char* label;
    float center[3];
    float extents[3];
    float origin[3];
    float direction[3];
    bool enabled;
} projection_case;

/* Reference in double precision, using interval intersection rather than
 * the production shader's per-axis clipping implementation. A true outside
 * miss must retain the supplied direction, not synthesize a box hit. */
static void expected(const projection_case* item, double want[3])
{
    double near_distance=-INFINITY, far_distance=INFINITY;
    double length=0.0;
    for (int i=0;i<3;++i) {
        want[i]=(double)item->direction[i];
        length+=want[i]*want[i];
    }
    if (!item->enabled || length==0.0) return;
    for (int i=0;i<3;++i) {
        const double o=(double)item->origin[i]-(double)item->center[i];
        const double d=(double)item->direction[i];
        const double e=(double)item->extents[i];
        if (d==0.0) {
            if (o < -e || o > e) return;
        } else {
            const double a=(-e-o)/d, b=(e-o)/d;
            near_distance=fmax(near_distance,fmin(a,b));
            far_distance=fmin(far_distance,fmax(a,b));
        }
    }
    if (far_distance<=0.0 || !isfinite(far_distance) || far_distance<near_distance) return;
    length=0.0;
    double hit[3];
    for (int i=0;i<3;++i) {
        hit[i]=(double)item->origin[i]-(double)item->center[i]+far_distance*(double)item->direction[i];
        length+=hit[i]*hit[i];
    }
    if (length==0.0) return;
    length=sqrt(length);
    for (int i=0;i<3;++i) want[i]=hit[i]/length;
}

static void uniform_vec3(GLuint program,const char* name,const float values[3])
{
    gl.Uniform3f(gl.GetUniformLocation(program,name),values[0],values[1],values[2]);
}
static bool check_sample(GLuint program,const projection_case* item,bool secondary,float* max_error)
{
    unsigned char rgba[4]={0};
    double want[3];
    expected(item,want);
    gl.Uniform1i(gl.GetUniformLocation(program,"testSecondary"),secondary?1:0);
    gl.Uniform1i(gl.GetUniformLocation(program,"useReflectionProbe"),item->enabled?1:0);
    gl.Uniform1i(gl.GetUniformLocation(program,"useReflectionProbeBoxProjection"),item->enabled?1:0);
    gl.Uniform1i(gl.GetUniformLocation(program,"useReflectionProbeMapSecondary"),item->enabled?1:0);
    gl.Uniform1i(gl.GetUniformLocation(program,"useReflectionProbeBoxProjectionSecondary"),item->enabled?1:0);
    uniform_vec3(program,"testOrigin",item->origin);
    uniform_vec3(program,"testDirection",item->direction);
    uniform_vec3(program,"reflectionProbePosition",item->center);
    uniform_vec3(program,"reflectionProbeExtents",item->extents);
    uniform_vec3(program,"reflectionProbePositionSecondary",item->center);
    uniform_vec3(program,"reflectionProbeExtentsSecondary",item->extents);
    glDrawArrays(GL_TRIANGLES,0,3);
    glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
    if (glGetError()!=GL_NO_ERROR) return false;
    float error=0.0f;
    for (int i=0;i<3;++i) error=fmaxf(error,fabsf((float)rgba[i]/127.5f-1.0f-(float)want[i]));
    *max_error=fmaxf(*max_error,error);
    if (rgba[3]!=255 || error>.009f) {
        fprintf(stderr,"%s %s mismatch: RGB=(%u,%u,%u) expected (%g,%g,%g), error %.6f\n",
            item->label,secondary?"secondary":"primary",(unsigned)rgba[0],(unsigned)rgba[1],(unsigned)rgba[2],
            want[0],want[1],want[2],(double)error);
        return false;
    }
    return true;
}
static bool run_projection(const char* shader_path)
{
    const projection_case cases[]={
        {"ordinary",{0,0,0},{4,5,6},{1,2,3},{.6f,.0f,.8f},true},
        {"interior negative",{0,0,0},{4,5,6},{1,2,3},{-.8f,0,-.6f},true},
        {"axis-parallel face",{0,0,0},{1,1,1},{1,0,0},{0,1,0},true},
        {"axis-parallel lower face",{0,0,0},{1,1,1},{-1,0,0},{0,1,0},true},
        {"axis-parallel edge",{0,0,0},{1,1,1},{1,0,1},{0,1,0},true},
        {"outside parallel slab",{0,0,0},{1,1,1},{1.5f,0,0},{0,1,0},true},
        {"outside divergent ray",{0,0,0},{1,1,1},{2,0,0},{0,1,0},true},
        {"outside diagonal miss",{0,0,0},{1,1,1},{2,0,0},{-.6f,.8f,0},true},
        {"outside true hit",{0,0,0},{1,1,1},{2,.25f,0},{-1,0,0},true},
        {"boundary outward",{0,0,0},{1,1,1},{1,0,0},{1,0,0},true},
        {"large authored volume",{0,0,0},{65536,65536,65536},{-40000,10000,0},{1,0,0},true},
        {"translated",{65536,4000,-8192},{2,3,4},{65537,4001,-8190},{0,0,1},true},
        {"nearly parallel",{0,0,0},{1,1,1},{.9f,0,0},{1e-30f,1,0},true},
        {"tiny box",{0,0,0},{.0001f,.0001f,.0001f},{.00005f,0,0},{0,1,0},true},
        {"zero ray",{0,0,0},{2,3,4},{1,0,0},{0,0,0},true},
        {"disabled",{0,0,0},{1,1,1},{1,0,0},{0,1,0},false}
    };
    char* source=production_prefix(shader_path);
    GLuint vertex=0U,fragment=0U,program=0U,vao=0U;
    GLint ok=GL_FALSE;
    bool pass=false;
    float max_error=0.0f;
    const char* vs="#version 330 core\nuniform vec3 testOrigin; out vec3 fragWorldPosition; void main(){vec2 p[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3)); gl_Position=vec4(p[gl_VertexID],0,1); fragWorldPosition=testOrigin;}";
    const char* post="\nuniform vec3 testDirection; uniform bool testSecondary; void main(){vec3 d=testSecondary?parallaxCorrectSecondaryReflectionDirection(testDirection):parallaxCorrectReflectionDirection(testDirection); outColor=vec4(d*0.5+0.5,1.0);}";
    if (source==NULL || !load_gl()) goto cleanup;
    const char* fs[2]={source,post};
    vertex=compile_shader(GL_VERTEX_SHADER,&vs,1);
    fragment=compile_shader(GL_FRAGMENT_SHADER,fs,2);
    if (!vertex || !fragment) goto cleanup;
    program=gl.CreateProgram();
    if (!program) goto cleanup;
    gl.AttachShader(program,vertex); gl.AttachShader(program,fragment); gl.LinkProgram(program);
    gl.GetProgramiv(program,GL_LINK_STATUS,&ok);
    if (ok!=GL_TRUE) {
        char log[2048]={0};
        gl.GetProgramInfoLog(program,(GLsizei)sizeof(log)-1,NULL,log);
        fprintf(stderr,"Projection regression link: %s\n",log);goto cleanup;
    }
    gl.GenVertexArrays(1,&vao);gl.BindVertexArray(vao);
    gl.UseProgram(program);
    glViewport(0,0,1,1);glDisable(GL_BLEND);glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);glDisable(GL_DITHER);glDisable(GL_FRAMEBUFFER_SRGB);
    glReadBuffer(GL_BACK);
    pass=true;
    for (size_t i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        if (!check_sample(program,&cases[i],false,&max_error)) pass=false;
        if (!check_sample(program,&cases[i],true,&max_error)) pass=false;
    }
    printf("Native production reflection projection: %zu cases, max direction component error %.6f\n",
        2U*sizeof(cases)/sizeof(cases[0]),(double)max_error);
cleanup:
    if (program) {gl.UseProgram(0U);gl.DeleteProgram(program);}
    if (vertex) gl.DeleteShader(vertex);
    if (fragment) gl.DeleteShader(fragment);
    if (vao) {gl.BindVertexArray(0U);gl.DeleteVertexArrays(1,&vao);}
    free(source);
    return pass;
}

static henka_result initialize(henka_engine* engine,void* context)
{
    projection_test* test=(projection_test*)context;
    test->passed=run_projection(test->shader_path);
    henka_engine_request_exit(engine);
    return HENKA_SUCCESS;
}
int main(int argc,char** argv)
{
    if (argc!=2) return 2;
    projection_test test={argv[1],false};
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    config.application_name="Native Reflection Probe Projection Test";
    config.window_width=128;config.window_height=128;config.enable_vsync=false;
    config.window_start_hidden=true;config.asset_base_path=".";
    config.on_initialize=initialize;config.user_data=&test;
    henka_result result=henka_engine_create(&config,&engine);
    if (result==HENKA_SUCCESS){result=henka_engine_run(engine);henka_engine_destroy(engine);}
    return result==HENKA_SUCCESS && test.passed ? 0 : 1;
}
