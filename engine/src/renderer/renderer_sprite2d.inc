/* Included by renderer_opengl.c: shares its GL authority and resources. */
#define HENKA_SPRITE2D_STREAM_QUADS 1024U
#define HENKA_SPRITE2D_STREAM_BYTES (HENKA_SPRITE2D_STREAM_QUADS * 6U * sizeof(henka_sprite2d_vertex))

static const char* sprite2d_vertex_source =
    "#version 330 core\n"
    "layout(location=0) in vec3 position; layout(location=1) in vec2 uv; layout(location=2) in vec4 tint;\n"
    "uniform vec2 center; uniform vec2 halfExtent; out vec2 spriteUv; out vec4 spriteTint;\n"
    "void main(){ gl_Position=vec4((position.xy-center)/halfExtent,0.0,1.0); spriteUv=uv; spriteTint=tint; }\n";
static const char* sprite2d_fragment_source =
    "#version 330 core\n"
    "in vec2 spriteUv; in vec4 spriteTint; uniform sampler2D atlas; uniform bool encodeDisplay; out vec4 outColor;\n"
    "vec3 encodeSrgb(vec3 v){ v=clamp(v,0.0,1.0); return mix(12.92*v,1.055*pow(v,vec3(1.0/2.4))-0.055,step(vec3(0.0031308),v)); }\n"
    "void main(){ vec4 c=texture(atlas,spriteUv)*spriteTint; outColor=vec4(encodeDisplay?encodeSrgb(c.rgb):c.rgb,c.a); }\n";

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
            t==NULL || t->renderer!=renderer || t->asset_manager_owned || t->fallback_alias ||
            !t->owns_backend || !t->backend_data || t->gpu_format!=HENKA_TEXTURE_GPU_FORMAT_RGBA8 ||
            ((const henka_opengl_texture_data*)t->backend_data)->texture_id==0U)
            return false;
    }
    for (size_t i=0U;i<frame->batch_count;++i)
    {
        const henka_sprite2d_batch* b=&frame->batches[i];
        if (b->first!=cursor || !b->count || b->count>frame->draw_count-cursor ||
            b->material_key!=0U || !henka_sprite2d_find_texture(frame,b->texture_key)) return false;
        for (size_t j=0U;j<b->count;++j)
        {
            const henka_sprite2d_draw* d=&frame->draws[cursor+j];
            if (d->texture_key!=b->texture_key || d->material_key!=0U) return false;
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
    g_gl.ActiveTexture(GL_TEXTURE0); g_gl.BindVertexArray(state->sprite2d_vao);
    g_gl.BindBuffer(GL_ARRAY_BUFFER,state->sprite2d_buffer);
    for (size_t b=0U;b<frame->batch_count;++b)
    {
        const henka_sprite2d_batch* batch=&frame->batches[b];
        const henka_texture* texture=henka_sprite2d_find_texture(frame,batch->texture_key);
        const henka_opengl_texture_data* data=texture->backend_data;
        glBindTexture(GL_TEXTURE_2D,data->texture_id);
        for (size_t start=0U;start<batch->count;)
        {
            size_t count=batch->count-start;
            if (count>HENKA_SPRITE2D_STREAM_QUADS) count=HENKA_SPRITE2D_STREAM_QUADS;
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
