/* A real rendered frame, not only UI bookkeeping: hiding or showing a UI
 * without rebuilding must never present the previous opposite-visibility
 * draw list. Explicit hidden-context viewport overlays remain valid. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/ui.h>
#include <SDL3/SDL_opengl.h>
#include "../engine/src/henka_internal.h"

typedef struct frame_pixels
{
    unsigned char clear[4], after[4];
} frame_pixels;

static frame_pixels sample(henka_engine* engine,henka_ui_context* ui)
{
    int width=0,height=0;
    frame_pixels pixels={{0},{0}};
    assert(henka_engine_get_framebuffer_size(engine,&width,&height)==HENKA_SUCCESS);
    assert(width>10 && height>10);
    assert(henka_renderer_begin_frame(engine->renderer)==HENKA_SUCCESS);
    henka_renderer_clear_frame(engine->renderer);
    glReadPixels(width/2,height/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixels.clear);
    assert(glGetError()==GL_NO_ERROR);
    assert(henka_renderer_draw_ui(engine->renderer,ui)==HENKA_SUCCESS);
    glReadPixels(width/2,height/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixels.after);
    assert(glGetError()==GL_NO_ERROR);
    assert(henka_renderer_end_frame(engine->renderer)==HENKA_SUCCESS);
    return pixels;
}

static void build(henka_engine* engine,henka_ui_context* ui,henka_vec4 color)
{
    henka_ui_frame_desc frame={0};
    assert(henka_engine_get_framebuffer_size(engine,&frame.framebuffer_width,
        &frame.framebuffer_height)==HENKA_SUCCESS);
    assert(henka_ui_begin_frame(ui,&frame)==HENKA_SUCCESS);
    assert(henka_ui_overlay_rect(ui,(henka_ui_rect){0,0,(float)frame.framebuffer_width,
        (float)frame.framebuffer_height},color)==HENKA_SUCCESS);
    assert(henka_ui_end_frame(ui)==HENKA_SUCCESS);
}

static int clear_pixel(frame_pixels p){return memcmp(p.clear,p.after,3U)==0;}
static int red_pixel(frame_pixels p){return p.after[0]>200U&&p.after[1]<25U&&p.after[2]<25U;}
static int blue_pixel(frame_pixels p){return p.after[0]<25U&&p.after[1]<25U&&p.after[2]>200U;}
static int green_pixel(frame_pixels p){return p.after[0]<25U&&p.after[1]>200U&&p.after[2]<25U;}

int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_engine* engine=NULL;
    henka_ui_context* ui=NULL;
    henka_engine_config config={0};
    config.application_name="Native UI retained presentation";
    config.window_width=128U;config.window_height=96U;
    config.window_start_hidden=true;config.enable_vsync=false;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(henka_ui_create(&ui)==HENKA_SUCCESS);
    assert(henka_engine_set_ui_context(engine,ui)==HENKA_SUCCESS);
    henka_ui_set_visible(ui,true);
    build(engine,ui,(henka_vec4){1,0,0,1});
    frame_pixels first=sample(engine,ui);
    henka_ui_set_visible(ui,false);
    frame_pixels hidden=sample(engine,ui);
    const size_t retained=henka_ui_get_draw_rect_count(ui);
    henka_ui_set_visible(ui,true);
    frame_pixels stale_restore=sample(engine,ui);
    build(engine,ui,(henka_vec4){1,0,0,1});
    frame_pixels restored=sample(engine,ui);
    henka_ui_set_visible(ui,false);
    build(engine,ui,(henka_vec4){0,0,1,1});
    henka_ui_set_visible(ui,false); /* idempotence must retain intentional overlay */
    frame_pixels hidden_overlay=sample(engine,ui);
    henka_ui_set_visible(ui,true);
    frame_pixels show_before_build=sample(engine,ui);
    build(engine,ui,(henka_vec4){0,1,0,1});
    frame_pixels rebuilt=sample(engine,ui);
    /* Keep the presentation and allocation assessments independent. */
    printf("visible %u,%u,%u; hidden %u,%u,%u (clear %u,%u,%u); restored %u,%u,%u;"
        " hidden overlay %u,%u,%u; show-before-build %u,%u,%u; rebuilt %u,%u,%u\n",
        first.after[0],first.after[1],first.after[2],hidden.after[0],hidden.after[1],hidden.after[2],
        hidden.clear[0],hidden.clear[1],hidden.clear[2],restored.after[0],restored.after[1],restored.after[2],
        hidden_overlay.after[0],hidden_overlay.after[1],hidden_overlay.after[2],
        show_before_build.after[0],show_before_build.after[1],show_before_build.after[2],
        rebuilt.after[0],rebuilt.after[1],rebuilt.after[2]);
    printf("hide-show without rebuild %u,%u,%u (clear %u,%u,%u)\n",stale_restore.after[0],stale_restore.after[1],stale_restore.after[2],stale_restore.clear[0],stale_restore.clear[1],stale_restore.clear[2]);
    const bool valid=red_pixel(first)&&clear_pixel(hidden)&&retained>0U&&
        clear_pixel(stale_restore)&&red_pixel(restored)&&blue_pixel(hidden_overlay)&&clear_pixel(show_before_build)&&green_pixel(rebuilt);
    assert(henka_engine_set_ui_context(engine,NULL)==HENKA_SUCCESS);
    henka_ui_destroy(ui);henka_engine_destroy(engine);
    assert(henka_memory_get_allocation_count()==baseline);
    if(!valid)fprintf(stderr,"UI presentation visibility contract failed\n");
    return valid?0:1;
}
