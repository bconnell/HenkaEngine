/* Included by renderer_opengl.c: shares its GL authority and resources. */
#include "../sprite2d_texture_contract.h"
#define HENKA_SPRITE2D_STREAM_QUADS 1024U
#define HENKA_SPRITE2D_STREAM_BYTES (HENKA_SPRITE2D_STREAM_QUADS * 6U * sizeof(henka_sprite2d_vertex))

_Static_assert(HENKA_LIGHT2D_MAX_POINTS==8U && HENKA_LIGHT2D_MAX_OCCLUDERS==16U,
    "Sprite shader lighting array sizes must match the runtime contract");

static const char* sprite2d_vertex_source =
    "#version 330 core\n"
    "layout(location=0) in vec3 position; layout(location=1) in vec2 uv; layout(location=2) in vec4 tint;\n"
    "uniform vec2 center; uniform vec2 halfExtent; out vec2 spriteUv; out vec4 spriteTint; out vec2 worldXY;\n"
    "void main(){ gl_Position=vec4((position.xy-center)/halfExtent,0.0,1.0); spriteUv=uv; spriteTint=tint; worldXY=position.xy; }\n";
static const char* sprite2d_fragment_source =
    "#version 330 core\n"
    "in vec2 spriteUv; in vec4 spriteTint; in vec2 worldXY; uniform sampler2D atlas; uniform bool encodeDisplay; out vec4 outColor;\n"
    "uniform bool lightingEnabled; uniform vec3 ambient; uniform int litMin,litMax,spriteLayer,pointCount,blockerCount;\n"
    "uniform vec4 pointPose[8],pointColor[8],blockRect[16]; uniform int pointMin[8],pointMax[8],pointMask[8],blockMask[16];\n"
    "vec3 encodeSrgb(vec3 v){ v=clamp(v,0.0,1.0); return mix(12.92*v,1.055*pow(v,vec3(1.0/2.4))-0.055,step(vec3(0.0031308),v)); }\n"
    "bool slab(float o,float d,float lo,float hi,inout float a,inout float b){ if(abs(d)<1e-7) return o>=lo&&o<=hi;"
    "float t0=(lo-o)/d,t1=(hi-o)/d; a=max(a,min(t0,t1)); b=min(b,max(t0,t1)); return a<=b; }\n"
    "bool blocked(vec2 origin,vec2 point,vec4 rect){ vec2 d=point-origin; float a=0.0,b=1.0;"
    "if(!slab(origin.x,d.x,rect.x,rect.z,a,b)||!slab(origin.y,d.y,rect.y,rect.w,a,b)) return false;"
    "return a<1.0&&b>0.0; }\n"
    "bool visibleSource(int i,vec2 origin){ for(int j=0;j<blockerCount;++j){"
    "if((uint(pointMask[i])&uint(blockMask[j]))!=0u&&blocked(origin,worldXY,blockRect[j]))return false;}return true;}\n"
    "float visibility(int i,vec2 origin,float distanceToLight){"
    "if(pointMask[i]==0||blockerCount==0)return 1.0;float radius=pointColor[i].a;"
    "if(radius==0.0)return visibleSource(i,origin)?1.0:0.0;"
    "vec2 delta=worldXY-origin;vec2 axis=distanceToLight>1e-7?vec2(-delta.y,delta.x)/distanceToLight:vec2(0,1);"
    "float result=0.0;for(int k=-2;k<=2;++k){if(visibleSource(i,origin+axis*(0.5*float(k)*radius)))result+=0.2;}return result;}\n"
    "vec3 illumination(){ if(!lightingEnabled||spriteLayer<litMin||spriteLayer>litMax) return vec3(1.0);"
    "vec3 sum=ambient; for(int i=0;i<pointCount;++i){ if(spriteLayer<pointMin[i]||spriteLayer>pointMax[i]) continue;"
    "vec4 p=pointPose[i]; float d=length(worldXY-p.xy); if(d>=p.z||p.w==0.0) continue;"
    "float f=1.0-d/p.z;sum+=pointColor[i].rgb*(p.w*f*f*visibility(i,p.xy,d));}return sum;}\n"
    "void main(){ vec4 c=texture(atlas,spriteUv)*spriteTint; c.rgb=clamp(c.rgb*illumination(),0.0,1.0);"
    "outColor=vec4(encodeDisplay?encodeSrgb(c.rgb):c.rgb,c.a); }\n";

static const henka_texture* henka_sprite2d_find_texture(const henka_sprite2d_submission* frame, uint64_t key)
{
    size_t lo=0U, hi=frame->texture_count;
    while (lo<hi)
    {
        size_t mid=lo+(hi-lo)/2U;
        if (frame->textures[mid].key<key) lo=mid+1U;
        else hi=mid;
    }
    return lo<frame->texture_count && frame->textures[lo].key==key ? frame->textures[lo].texture : NULL;
}

static bool henka_sprite2d_vertex_valid(const henka_sprite2d_vertex* v)
{
    return isfinite(v->position.x) && fabsf(v->position.x)<=1000000.0f &&
        isfinite(v->position.y) && fabsf(v->position.y)<=1000000.0f &&
        isfinite(v->position.z) && fabsf(v->position.z)<=1000000.0f &&
        v->uv.x>=0.0f && v->uv.x<=1.0f && v->uv.y>=0.0f && v->uv.y<=1.0f &&
        v->tint.x>=0.0f && v->tint.x<=1.0f && v->tint.y>=0.0f && v->tint.y<=1.0f &&
        v->tint.z>=0.0f && v->tint.z<=1.0f && v->tint.w>=0.0f && v->tint.w<=1.0f;
}

static bool henka_sprite2d_submission_valid(
    const henka_renderer* renderer, const henka_sprite2d_submission* frame, henka_viewport viewport)
{
    henka_vec2 center={frame->camera.position.x,frame->camera.position.y}, screen;
    size_t cursor=0U;
    if (frame->draw_count>HENKA_SPRITE2D_MAX_DRAWS || frame->batch_count>frame->draw_count ||
        frame->texture_count>HENKA_SPRITE2D_MAX_DRAWS ||
        (frame->draw_count && (!frame->draws || !frame->batches)) ||
        (frame->texture_count && !frame->textures) ||
        (frame->lighting && henka_light2d_validate(frame->lighting)!=HENKA_SUCCESS) ||
        viewport.x<0 || viewport.y<0 || viewport.width<=0 || viewport.height<=0 ||
        viewport.x>renderer->framebuffer_width || viewport.y>renderer->framebuffer_height ||
        viewport.width>renderer->framebuffer_width-viewport.x ||
        viewport.height>renderer->framebuffer_height-viewport.y ||
        henka_camera2d_world_to_screen(&frame->camera,
            (henka_camera2d_viewport){viewport.width,viewport.height},center,&screen)!=HENKA_SUCCESS)
        return false;
    for (size_t i=0U;i<frame->texture_count;++i)
    {
        const henka_texture* t=frame->textures[i].texture;
        if (!frame->textures[i].key || (i && frame->textures[i-1U].key>=frame->textures[i].key) ||
            !henka_sprite2d_texture_ready(renderer,t) ||
            ((const henka_opengl_texture_data*)t->backend_data)->texture_id==0U)
            return false;
    }
    for (size_t i=0U;i<frame->batch_count;++i)
    {
        const henka_sprite2d_batch* b=&frame->batches[i];
        if (b->first!=cursor || !b->count || b->count>frame->draw_count-cursor ||
            b->material_key>HENKA_SPRITE2D_MATERIAL_ADDITIVE || !henka_sprite2d_find_texture(frame,b->texture_key)) return false;
        for (size_t j=0U;j<b->count;++j)
        {
            const henka_sprite2d_draw* d=&frame->draws[cursor+j];
            if (d->texture_key!=b->texture_key || d->material_key!=b->material_key) return false;
            for (size_t k=0U;k<4U;++k) if (!henka_sprite2d_vertex_valid(&d->vertices[k])) return false;
        }
        cursor+=b->count;
    }
    return cursor==frame->draw_count;
}

static henka_result henka_opengl_create_sprite2d_resources(henka_opengl_renderer_state* state)
{
    GLuint program=0U,vao=0U,buffer=0U;
    henka_sprite2d_vertex* vertices;
    if (state->sprite2d_program!=0U) return HENKA_SUCCESS;
    vertices=henka_malloc(HENKA_SPRITE2D_STREAM_BYTES);
    if (!vertices) return HENKA_ERROR_OUT_OF_MEMORY;
    if (!henka_compile_program_from_source(sprite2d_vertex_source,sprite2d_fragment_source,
        "sprite2d vertex","sprite2d fragment",&program)) goto fail;
    g_gl.GenVertexArrays(1,&vao); g_gl.GenBuffers(1,&buffer);
    if (!vao || !buffer) goto fail;
    g_gl.BindVertexArray(vao); g_gl.BindBuffer(GL_ARRAY_BUFFER,buffer);
    g_gl.BufferData(GL_ARRAY_BUFFER,(GLsizeiptr)HENKA_SPRITE2D_STREAM_BYTES,NULL,GL_STREAM_DRAW);
    g_gl.EnableVertexAttribArray(0);
    g_gl.VertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,(GLsizei)sizeof(*vertices),(const void*)offsetof(henka_sprite2d_vertex,position));
    g_gl.EnableVertexAttribArray(1);
    g_gl.VertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,(GLsizei)sizeof(*vertices),(const void*)offsetof(henka_sprite2d_vertex,uv));
    g_gl.EnableVertexAttribArray(2);
    g_gl.VertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,(GLsizei)sizeof(*vertices),(const void*)offsetof(henka_sprite2d_vertex,tint));
    if (glGetError()!=GL_NO_ERROR) goto fail;
    state->sprite2d_program=program; state->sprite2d_vao=vao; state->sprite2d_buffer=buffer;
    state->sprite2d_vertices=vertices;
    henka_opengl_memory_add_category(state,&state->tracked_mesh_bytes,(uint64_t)HENKA_SPRITE2D_STREAM_BYTES);
    return HENKA_SUCCESS;
fail:
    if (buffer) g_gl.DeleteBuffers(1,&buffer);
    if (vao) g_gl.DeleteVertexArrays(1,&vao);
    if (program) g_gl.DeleteProgram(program);
    henka_free(vertices);
    return HENKA_ERROR_RENDERER;
}

static GLint sprite2d_mask_uniform(uint32_t mask)
{
    return (GLint)(mask<=INT32_MAX?(int64_t)mask:(int64_t)mask-INT64_C(4294967296));
}

static void sprite2d_upload_lighting(GLuint program,const henka_light2d_frame* f)
{
    g_gl.Uniform1i(g_gl.GetUniformLocation(program,"lightingEnabled"),f!=NULL);
    if (!f) return;
    g_gl.Uniform3f(g_gl.GetUniformLocation(program,"ambient"),f->ambient.x,f->ambient.y,f->ambient.z);
    g_gl.Uniform1i(g_gl.GetUniformLocation(program,"litMin"),(GLint)f->minimum_layer);
    g_gl.Uniform1i(g_gl.GetUniformLocation(program,"litMax"),(GLint)f->maximum_layer);
    g_gl.Uniform1i(g_gl.GetUniformLocation(program,"pointCount"),(GLint)f->point_count);
    g_gl.Uniform1i(g_gl.GetUniformLocation(program,"blockerCount"),(GLint)f->occluder_count);
    GLfloat poses[HENKA_LIGHT2D_MAX_POINTS][4],colors[HENKA_LIGHT2D_MAX_POINTS][4];
    GLint mins[HENKA_LIGHT2D_MAX_POINTS],maxs[HENKA_LIGHT2D_MAX_POINTS],masks[HENKA_LIGHT2D_MAX_POINTS];
    GLfloat rects[HENKA_LIGHT2D_MAX_OCCLUDERS][4];
    GLint block_masks[HENKA_LIGHT2D_MAX_OCCLUDERS];
    for (size_t i=0;i<f->point_count;++i)
    {
        const henka_light2d_point* p=&f->points[i];
        poses[i][0]=p->position.x;poses[i][1]=p->position.y;poses[i][2]=p->radius;poses[i][3]=p->intensity;
        colors[i][0]=p->color.x;colors[i][1]=p->color.y;colors[i][2]=p->color.z;colors[i][3]=f->soft_radius[i];
        mins[i]=(GLint)p->minimum_layer;maxs[i]=(GLint)p->maximum_layer;masks[i]=sprite2d_mask_uniform(p->shadow_mask);
    }
    for (size_t i=0;i<f->occluder_count;++i)
    {
        const henka_light2d_occluder* o=&f->occluders[i];
        rects[i][0]=o->minimum.x;rects[i][1]=o->minimum.y;rects[i][2]=o->maximum.x;rects[i][3]=o->maximum.y;
        block_masks[i]=sprite2d_mask_uniform(o->mask);
    }
    if (f->point_count)
    {
        const GLsizei n=(GLsizei)f->point_count;
        g_gl.Uniform4fv(g_gl.GetUniformLocation(program,"pointPose[0]"),n,&poses[0][0]);
        g_gl.Uniform4fv(g_gl.GetUniformLocation(program,"pointColor[0]"),n,&colors[0][0]);
        g_gl.Uniform1iv(g_gl.GetUniformLocation(program,"pointMin[0]"),n,mins);
        g_gl.Uniform1iv(g_gl.GetUniformLocation(program,"pointMax[0]"),n,maxs);
        g_gl.Uniform1iv(g_gl.GetUniformLocation(program,"pointMask[0]"),n,masks);
    }
    if (f->occluder_count)
    {
        const GLsizei n=(GLsizei)f->occluder_count;
        g_gl.Uniform4fv(g_gl.GetUniformLocation(program,"blockRect[0]"),n,&rects[0][0]);
        g_gl.Uniform1iv(g_gl.GetUniformLocation(program,"blockMask[0]"),n,block_masks);
    }
}

henka_result henka_opengl_renderer_draw_sprites2d(henka_renderer* renderer, const henka_sprite2d_submission* frame)
{
    static const unsigned int indices[6]={0,1,2,0,2,3};
    henka_opengl_renderer_state* state;
    henka_viewport viewport;
    henka_opengl_texture_binding_state texture_state;
    GLint program,vao,buffer,draw_fbo,view[4],scissor_box[4],polygon[2];
    GLint src_rgb,dst_rgb,src_a,dst_a,eq_rgb,eq_a,encoding=GL_LINEAR;
    GLboolean depth,cull,blend,scissor,srgb,depth_mask,color_mask[4];
    henka_result result;
    if (renderer==NULL || !renderer->frame_active || renderer->backend_state==NULL || frame==NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    state=renderer->backend_state; viewport=henka_renderer_get_scene_viewport(renderer);
    if (!henka_sprite2d_submission_valid(renderer,frame,viewport)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (frame->draw_count==0U) return HENKA_SUCCESS;
    if (henka_opengl_restore_main_context(state,"sprite2d submission")!=HENKA_SUCCESS) return HENKA_ERROR_RENDERER;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw_fbo);
    if (draw_fbo!=0 || glGetError()!=GL_NO_ERROR) return HENKA_ERROR_RENDERER;
    glGetIntegerv(GL_CURRENT_PROGRAM,&program); glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&buffer); glGetIntegerv(GL_VIEWPORT,view);
    glGetIntegerv(GL_SCISSOR_BOX,scissor_box); glGetIntegerv(GL_POLYGON_MODE,polygon);
    glGetIntegerv(GL_BLEND_SRC_RGB,&src_rgb); glGetIntegerv(GL_BLEND_DST_RGB,&dst_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA,&src_a); glGetIntegerv(GL_BLEND_DST_ALPHA,&dst_a);
    glGetIntegerv(GL_BLEND_EQUATION_RGB,&eq_rgb); glGetIntegerv(GL_BLEND_EQUATION_ALPHA,&eq_a);
    glGetBooleanv(GL_DEPTH_WRITEMASK,&depth_mask); glGetBooleanv(GL_COLOR_WRITEMASK,color_mask);
    depth=glIsEnabled(GL_DEPTH_TEST); cull=glIsEnabled(GL_CULL_FACE); blend=glIsEnabled(GL_BLEND);
    scissor=glIsEnabled(GL_SCISSOR_TEST); srgb=glIsEnabled(GL_FRAMEBUFFER_SRGB);
    henka_opengl_capture_texture_binding_state(&texture_state);
    g_gl.GetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER,GL_BACK_LEFT,GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING,&encoding);
    if (glGetError()!=GL_NO_ERROR) return HENKA_ERROR_RENDERER;
    result=henka_opengl_create_sprite2d_resources(state);
    if (result!=HENKA_SUCCESS) goto restore;
    glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND); g_gl.BlendEquationSeparate(GL_FUNC_ADD,GL_FUNC_ADD);
    g_gl.BlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_SCISSOR_TEST);
    glViewport(viewport.x,renderer->framebuffer_height-viewport.y-viewport.height,viewport.width,viewport.height);
    glScissor(viewport.x,renderer->framebuffer_height-viewport.y-viewport.height,viewport.width,viewport.height);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE); glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
    if (encoding==GL_SRGB) glEnable(GL_FRAMEBUFFER_SRGB); else glDisable(GL_FRAMEBUFFER_SRGB);
    g_gl.UseProgram(state->sprite2d_program);
    g_gl.Uniform2f(g_gl.GetUniformLocation(state->sprite2d_program,"center"),frame->camera.position.x,frame->camera.position.y);
    g_gl.Uniform2f(g_gl.GetUniformLocation(state->sprite2d_program,"halfExtent"),
        frame->camera.orthographic_height*0.5f*frame->camera.aspect_ratio,frame->camera.orthographic_height*0.5f);
    g_gl.Uniform1i(g_gl.GetUniformLocation(state->sprite2d_program,"atlas"),0);
    g_gl.Uniform1i(g_gl.GetUniformLocation(state->sprite2d_program,"encodeDisplay"),encoding!=GL_SRGB);
    sprite2d_upload_lighting(state->sprite2d_program,frame->lighting);
    const GLint layer_location=frame->lighting?g_gl.GetUniformLocation(state->sprite2d_program,"spriteLayer"):-1;
    g_gl.ActiveTexture(GL_TEXTURE0); g_gl.BindVertexArray(state->sprite2d_vao);
    g_gl.BindBuffer(GL_ARRAY_BUFFER,state->sprite2d_buffer);
    for (size_t b=0U;b<frame->batch_count;++b)
    {
        const henka_sprite2d_batch* batch=&frame->batches[b];
        g_gl.BlendFuncSeparate(GL_SRC_ALPHA,batch->material_key==HENKA_SPRITE2D_MATERIAL_ADDITIVE?GL_ONE:GL_ONE_MINUS_SRC_ALPHA,
            GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        const henka_texture* texture=henka_sprite2d_find_texture(frame,batch->texture_key);
        const henka_opengl_texture_data* data=texture->backend_data;
        glBindTexture(GL_TEXTURE_2D,data->texture_id);
        for (size_t start=0U;start<batch->count;)
        {
            size_t count=batch->count-start;
            if (count>HENKA_SPRITE2D_STREAM_QUADS) count=HENKA_SPRITE2D_STREAM_QUADS;
            if (frame->lighting)
            {
                const int32_t layer=frame->draws[batch->first+start].layer;
                size_t run=1U;
                while (run<count && frame->draws[batch->first+start+run].layer==layer) ++run;
                count=run;
                g_gl.Uniform1i(layer_location,(GLint)layer);
            }
            for (size_t i=0U;i<count;++i)
                for (size_t j=0U;j<6U;++j)
                    state->sprite2d_vertices[i*6U+j]=frame->draws[batch->first+start+i].vertices[indices[j]];
            g_gl.BufferSubData(GL_ARRAY_BUFFER,0,(GLsizeiptr)(count*6U*sizeof(henka_sprite2d_vertex)),state->sprite2d_vertices);
            glDrawArrays(GL_TRIANGLES,0,(GLsizei)(count*6U));
            if (glGetError()!=GL_NO_ERROR) { result=HENKA_ERROR_RENDERER; goto restore; }
            start+=count;
        }
    }
restore:
    g_gl.UseProgram((GLuint)program); g_gl.BindVertexArray((GLuint)vao); g_gl.BindBuffer(GL_ARRAY_BUFFER,(GLuint)buffer);
    henka_opengl_restore_texture_binding_state(&texture_state);
    glViewport(view[0],view[1],view[2],view[3]); glScissor(scissor_box[0],scissor_box[1],scissor_box[2],scissor_box[3]);
    glPolygonMode(GL_FRONT_AND_BACK,(GLenum)polygon[0]); glDepthMask(depth_mask);
    glColorMask(color_mask[0],color_mask[1],color_mask[2],color_mask[3]);
    g_gl.BlendEquationSeparate((GLenum)eq_rgb,(GLenum)eq_a);
    g_gl.BlendFuncSeparate((GLenum)src_rgb,(GLenum)dst_rgb,(GLenum)src_a,(GLenum)dst_a);
    if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (srgb) glEnable(GL_FRAMEBUFFER_SRGB); else glDisable(GL_FRAMEBUFFER_SRGB);
    if (glGetError()!=GL_NO_ERROR) result=HENKA_ERROR_RENDERER;
    return result;
}
