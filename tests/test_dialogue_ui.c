#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <henka/engine.h>
#include <henka/ui_font.h>
#include <math.h>
#include <string.h>
#include <henka/ui_dialogue.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#include "../engine/src/ui/ui_internal.h"

static const henka_dialogue_choice entry_choices[] = {
    {71U,"Ask about a long but fully wrapped choice instead of silently truncating its explanation.",20U},
    {42U,"Leave",0U}
};
static const henka_dialogue_choice answer_choices[] = {{93U,"Again",10U},{16U,"Close",0U}};
static const henka_dialogue_node nodes[] = {
    {20U,"Guide","Information",answer_choices,2U},
    {10U,"Clerk","Welcome!\nChoose an option.",entry_choices,2U}
};
static const henka_dialogue_graph graph = {5U,10U,nodes,2U};
static const henka_ui_rect bounds = {20.0f,20.0f,320.0f,300.0f};

static henka_dialogue_event draw(henka_ui_context* ui, henka_ui_dialogue* widget,
    henka_dialogue* dialogue, henka_ui_rect rect, henka_ui_frame_desc input, bool cancel)
{
    henka_dialogue_event event;
    assert(henka_ui_begin_frame(ui,&input)==HENKA_SUCCESS);
    assert(henka_ui_dialogue_draw(ui,widget,dialogue,rect,cancel,&event)==HENKA_SUCCESS);
    assert(henka_ui_end_frame(ui)==HENKA_SUCCESS);
    return event;
}

static henka_ui_frame_desc frame(void)
{
    henka_ui_frame_desc f={0};
    f.framebuffer_width=640;f.framebuffer_height=480;
    return f;
}

static henka_vec2 first_choice_center(const henka_ui_context* ui, henka_ui_rect rect)
{
    for (size_t i=0U;i<ui->draw_quad_count;++i)
    {
        const henka_ui_rect r=ui->draw_quads[i].bounds;
        if (ui->draw_quads[i].kind==HENKA_UI_DRAW_QUAD_SOLID &&
            fabsf(r.x-(rect.x+12.0f))<0.01f &&
            fabsf(r.width-(rect.width-24.0f))<0.01f && r.height>20.0f)
            return (henka_vec2){r.x+r.width*0.5f,r.y+r.height*0.5f};
    }
    assert(false);
    return (henka_vec2){0};
}

static void test_keyboard_pointer_and_revision(void)
{
    henka_dialogue* dialogue=NULL;
    henka_dialogue_event event;
    henka_ui_context* ui=NULL;
    henka_ui_dialogue widget={0};
    henka_ui_frame_desc f=frame();
    assert(henka_dialogue_create(&graph,&dialogue)==HENKA_SUCCESS);
    assert(henka_ui_create(&ui)==HENKA_SUCCESS);henka_ui_set_visible(ui,true);
    assert(!henka_ui_dialogue_captures_input(dialogue));
    assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
    assert(henka_ui_dialogue_captures_input(dialogue));
    f.navigation_enter_pressed=true; /* opening key cannot choose */
    assert(draw(ui,&widget,dialogue,bounds,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    assert(ui->navigation_id_count==3U);
    assert(strstr(ui->navigation_ids[0],":choice:71") && strstr(ui->navigation_ids[1],":choice:42"));
    f=frame();f.navigation_down_pressed=true;
    assert(draw(ui,&widget,dialogue,bounds,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    f=frame();f.navigation_enter_pressed=true;
    event=draw(ui,&widget,dialogue,bounds,f,false);
    assert(event.kind==HENKA_DIALOGUE_EVENT_CHOICE && event.choice_id==71U && event.to_node==20U);
    /* Same Enter repeated across a revision cannot activate the new node. */
    assert(draw(ui,&widget,dialogue,bounds,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    f=frame();draw(ui,&widget,dialogue,bounds,f,false);
    f.mouse_position=first_choice_center(ui,bounds);f.mouse_left_pressed=true;f.mouse_left_down=true;
    assert(draw(ui,&widget,dialogue,bounds,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    /* External revision changes between press and release. */
    henka_dialogue_view view;
    assert(henka_dialogue_get_view(dialogue,&view)==HENKA_SUCCESS);
    assert(henka_dialogue_choose(dialogue,view.revision,93U,&event)==HENKA_SUCCESS);
    f.mouse_left_pressed=false;f.mouse_left_down=false;f.mouse_left_released=true;
    assert(draw(ui,&widget,dialogue,bounds,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    f=frame();draw(ui,&widget,dialogue,bounds,f,false);
    f.mouse_position=first_choice_center(ui,bounds);f.mouse_left_pressed=true;f.mouse_left_down=true;
    assert(draw(ui,&widget,dialogue,bounds,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    /* Same row and choice ID, but a geometry change between press/release. */
    f.mouse_left_pressed=false;f.mouse_left_down=false;f.mouse_left_released=true;
    assert(draw(ui,&widget,dialogue,(henka_ui_rect){20,20,340,300},f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    f=frame();draw(ui,&widget,dialogue,bounds,f,false);
    f.mouse_position=first_choice_center(ui,bounds);f.mouse_left_pressed=true;f.mouse_left_down=true;
    assert(draw(ui,&widget,dialogue,bounds,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    f.mouse_left_pressed=false;f.mouse_left_down=false;f.mouse_left_released=true;
    event=draw(ui,&widget,dialogue,bounds,f,false);
    assert(event.kind==HENKA_DIALOGUE_EVENT_CHOICE && event.choice_id==71U);
    /* Escape remains available even after the viewport becomes unusable. */
    f=frame();
    event=draw(ui,&widget,dialogue,(henka_ui_rect){0,0,20,20},f,true);
    assert(event.kind==HENKA_DIALOGUE_EVENT_CANCELLED && !henka_ui_dialogue_captures_input(dialogue));
    f=frame();assert(draw(ui,&widget,dialogue,bounds,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    henka_ui_dialogue_reset(&widget,ui);henka_ui_destroy(ui);henka_dialogue_destroy(dialogue);
}

static void test_pagination_bounds_and_failure(void)
{
    static const henka_dialogue_choice choices[]={{11U,"First",0U},{12U,"Second",0U},{13U,"Third",0U}};
    static const henka_dialogue_node pages[]={{1U,"Guide","One\nTwo\nThree\nFour\nFive\nSix\nSeven\nEight\nNine\nTen\nEleven\nTwelve",choices,3U}};
    const henka_dialogue_graph page_graph={7U,1U,pages,1U};
    const henka_ui_rect narrow={20,20,230,150};
    henka_dialogue* dialogue=NULL;
    henka_dialogue_event event;
    henka_ui_context* ui=NULL;
    henka_ui_dialogue widget={0};
    henka_ui_frame_desc f=frame();
    assert(henka_dialogue_create(&page_graph,&dialogue)==HENKA_SUCCESS);
    assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
    assert(henka_ui_create(&ui)==HENKA_SUCCESS);henka_ui_set_visible(ui,true);
    draw(ui,&widget,dialogue,narrow,f,false);
    assert(widget.first_item==0U);
    assert(ui->navigation_id_count==2U && strstr(ui->navigation_ids[0],":more:"));
    f.navigation_down_pressed=true;draw(ui,&widget,dialogue,narrow,f,false);
    f=frame();f.navigation_enter_pressed=true;
    assert(draw(ui,&widget,dialogue,narrow,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    assert(widget.first_item>0U);
    f=frame();draw(ui,&widget,dialogue,narrow,f,false);
    assert(ui->navigation_id_count>=2U);
    /* Rendered quads remain inside the requested panel. */
    for(size_t i=0U;i<ui->draw_quad_count;++i){
        henka_ui_rect r=ui->draw_quads[i].bounds;
        assert(r.x>=narrow.x-0.01f && r.y>=narrow.y-0.01f);
        assert(r.x+r.width<=narrow.x+narrow.width+0.01f && r.y+r.height<=narrow.y+narrow.height+0.01f);
    }
    /* Back is a presentation action, not a runtime choice. */
    f=frame();f.mouse_position=(henka_vec2){narrow.x+45.0f,narrow.y+narrow.height-26.0f};
    f.mouse_left_pressed=true;f.mouse_left_down=true;
    assert(draw(ui,&widget,dialogue,narrow,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    f.mouse_left_pressed=false;f.mouse_left_down=false;f.mouse_left_released=true;
    assert(draw(ui,&widget,dialogue,narrow,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    assert(widget.first_item==0U);
    /* Every choice becomes visible in authored order across pages. */
    unsigned int seen=0U;
    size_t old_first=SIZE_MAX;
    for(size_t page=0U;page<16U;++page)
    {
        bool more=false;
        f=frame();draw(ui,&widget,dialogue,narrow,f,false);
        assert(widget.first_item!=old_first);old_first=widget.first_item;
        for(size_t i=0U;i<ui->navigation_id_count;++i)
        {
            if(strstr(ui->navigation_ids[i],":choice:11")) seen|=1U;
            if(strstr(ui->navigation_ids[i],":choice:12")) {assert(seen&1U);seen|=2U;}
            if(strstr(ui->navigation_ids[i],":choice:13")) {assert(seen&2U);seen|=4U;}
            if(strstr(ui->navigation_ids[i],":more:"))more=true;
        }
        if(!more)break;
        f.mouse_position=(henka_vec2){narrow.x+narrow.width*0.5f,narrow.y+narrow.height-26.0f};
        f.mouse_left_pressed=true;f.mouse_left_down=true;
        assert(draw(ui,&widget,dialogue,narrow,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        f.mouse_left_pressed=false;f.mouse_left_down=false;f.mouse_left_released=true;
        assert(draw(ui,&widget,dialogue,narrow,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    }
    assert(seen==7U);
    /* No underlying game dispatch even if layout cannot fit. */
    assert(henka_ui_begin_frame(ui,&f)==HENKA_SUCCESS);
    /* Defense in depth: a previously enrolled background control must
     * not acquire keyboard focus when dialogue geometry cannot be drawn. */
    (void)henka_ui_navigation_button(ui,"background",(henka_ui_rect){300,300,80,30},"Wrong scope");
    assert(ui->navigation_id_count==1U);
    assert(henka_ui_dialogue_draw(ui,&widget,dialogue,(henka_ui_rect){0,0,28,28},false,&event)!=HENKA_SUCCESS);
    assert(event.kind==HENKA_DIALOGUE_EVENT_NONE && henka_ui_dialogue_captures_input(dialogue));
    assert(ui->navigation_id_count==0U && !ui->navigation_enrollment_enabled);
    assert(henka_ui_end_frame(ui)==HENKA_SUCCESS);
    henka_ui_dialogue_reset(&widget,ui);henka_ui_destroy(ui);henka_dialogue_destroy(dialogue);
}

static void test_simultaneous_activation(void)
{
    henka_dialogue* dialogue=NULL;
    henka_dialogue_event event;
    henka_ui_context* ui=NULL;
    henka_ui_dialogue widget={0};
    henka_ui_frame_desc f=frame();
    assert(henka_dialogue_create(&graph,&dialogue)==HENKA_SUCCESS);
    assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
    assert(henka_ui_create(&ui)==HENKA_SUCCESS);henka_ui_set_visible(ui,true);
    f.navigation_down_pressed=true;
    assert(draw(ui,&widget,dialogue,bounds,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    f=frame();f.navigation_enter_pressed=true;
    f.mouse_position=(henka_vec2){bounds.x+bounds.width-45.0f,bounds.y+bounds.height-26.0f};
    f.mouse_left_pressed=true;f.mouse_left_released=true;
    event=draw(ui,&widget,dialogue,bounds,f,false);
    assert(event.kind==HENKA_DIALOGUE_EVENT_CANCELLED && event.choice_id==0U && event.revision==2U);
    assert(!henka_ui_dialogue_captures_input(dialogue));
    assert(draw(ui,&widget,dialogue,bounds,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
    henka_ui_dialogue_reset(&widget,ui);henka_ui_destroy(ui);henka_dialogue_destroy(dialogue);
}

static void test_allocation_failure(void)
{
    henka_dialogue* dialogue=NULL;
    henka_dialogue_event event;
    henka_ui_context* ui=NULL;
    henka_ui_dialogue widget={0};
    henka_ui_frame_desc f=frame();
    assert(henka_dialogue_create(&graph,&dialogue)==HENKA_SUCCESS);
    assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
    assert(henka_ui_create(&ui)==HENKA_SUCCESS);henka_ui_set_visible(ui,true);
    assert(henka_ui_begin_frame(ui,&f)==HENKA_SUCCESS);
    henka_memory_test_fail_after(0U);
    assert(henka_ui_dialogue_draw(ui,&widget,dialogue,bounds,false,&event)!=HENKA_SUCCESS);
    henka_memory_test_disable_failures();
    assert(event.kind==HENKA_DIALOGUE_EVENT_NONE && henka_ui_dialogue_captures_input(dialogue));
    assert(ui->draw_quad_count==0U);
    assert(henka_ui_end_frame(ui)==HENKA_SUCCESS);
    draw(ui,&widget,dialogue,bounds,f,false);
    assert(henka_ui_dialogue_captures_input(dialogue));
    henka_ui_dialogue_reset(&widget,ui);henka_ui_destroy(ui);henka_dialogue_destroy(dialogue);
}

static void make_font(henka_ui_font_resource** out_font, henka_ui_font_raster_profile** out_profile)
{
    FILE* file;
    long length;
    void* bytes;
    uint32_t codepoints[96U];
    henka_ui_font_asset_desc asset={0};
    henka_ui_font_raster_profile_desc profile={0};
    henka_ui_font_diagnostic diagnostic;
#if defined(_MSC_VER)
    assert(fopen_s(&file,"tests/fixtures/fonts/AtkinsonHyperlegible-Regular.ttf","rb")==0);
#else
    file=fopen("tests/fixtures/fonts/AtkinsonHyperlegible-Regular.ttf","rb");
#endif
    assert(file && fseek(file,0L,SEEK_END)==0);
    length=ftell(file);assert(length>0 && (unsigned long)length<=HENKA_UI_FONT_MAX_SOURCE_BYTES);
    assert(fseek(file,0L,SEEK_SET)==0);bytes=malloc((size_t)length);assert(bytes);
    assert(fread(bytes,1U,(size_t)length,file)==(size_t)length);assert(fclose(file)==0);
    for(size_t i=0U;i<95U;++i)codepoints[i]=(uint32_t)(32U+i);
    codepoints[95U]=0x2026U;
    asset.bytes=bytes;asset.byte_count=(size_t)length;asset.asset_identity="test/AtkinsonHyperlegible-Regular.ttf";
    asset.expected_sha256_hex="7FB917C89019896D0B52EE84B7CBB3304C18CB90B19A62F5E32712BD23E97669";
    asset.required_codepoints=codepoints;asset.required_codepoint_count=96U;
    asset.raster_pixel_height=20U;asset.atlas_width=1024U;asset.atlas_height=1024U;
    assert(henka_ui_font_resource_create_from_asset(&asset,out_font,&diagnostic)==HENKA_SUCCESS);
    free(bytes);
    profile.graphics_context_identity=UINT64_C(0x4449414c4f4701);
    profile.output_scale_numerator=1U;profile.output_scale_denominator=1U;
    profile.atlas_width=1024U;profile.atlas_height=1024U;
    assert(henka_ui_font_raster_profile_create(*out_font,&profile,out_profile,&diagnostic)==HENKA_SUCCESS);
}

static void test_measured_font(void)
{
    henka_ui_font_resource* font=NULL;
    henka_ui_font_raster_profile* profile=NULL;
    make_font(&font,&profile);
    for(uint16_t scale=100U;scale<=200U;scale+=100U)
    {
        henka_ui_context* ui=NULL;
        henka_dialogue* dialogue=NULL;
        henka_dialogue_event event;
        henka_ui_dialogue widget={0};
        henka_ui_rect rect={20,20,340,300};
        henka_ui_frame_desc f=frame();f.framebuffer_width=1280;f.framebuffer_height=720;
        assert(henka_ui_create(&ui)==HENKA_SUCCESS);henka_ui_set_visible(ui,true);
        assert(henka_ui_context_set_font_profile(ui,profile,scale)==HENKA_SUCCESS);
        assert(henka_dialogue_create(&graph,&dialogue)==HENKA_SUCCESS);
        assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
        draw(ui,&widget,dialogue,rect,f,false);
        assert(ui->navigation_id_count==3U);
        assert(strstr(ui->navigation_ids[0],":choice:71"));
        size_t glyphs=0U;
        for(size_t i=0U;i<ui->draw_quad_count;++i)
        {
            henka_ui_rect r=ui->draw_quads[i].bounds;
            if(ui->draw_quads[i].kind==HENKA_UI_DRAW_QUAD_GLYPH) ++glyphs;
            assert(r.x>=rect.x-1.0f && r.y>=rect.y-1.0f);
            assert(r.x+r.width<=rect.x+rect.width+1.0f && r.y+r.height<=rect.y+rect.height+1.0f);
        }
        assert(glyphs>80U); /* Complete, not a one-line truncated long choice. */
        henka_vec2 point=first_choice_center(ui,rect);
        f.mouse_position=(henka_vec2){point.x*(float)scale/100.0f,point.y*(float)scale/100.0f};
        f.mouse_left_pressed=true;f.mouse_left_down=true;
        assert(draw(ui,&widget,dialogue,rect,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        f.mouse_left_pressed=false;f.mouse_left_down=false;f.mouse_left_released=true;
        assert(draw(ui,&widget,dialogue,rect,f,false).choice_id==71U);
        henka_ui_dialogue_reset(&widget,ui);henka_ui_destroy(ui);henka_dialogue_destroy(dialogue);
    }
    henka_ui_font_raster_profile_destroy(profile);henka_ui_font_resource_destroy(font);
}

typedef struct visual_fixture
{
    henka_ui_context* ui;
    henka_dialogue* dialogue;
    henka_ui_dialogue widget;
    uint16_t scale;
    unsigned int frames;
    const char* output;
    henka_vec2 pointer;
} visual_fixture;

static void visual_update(henka_engine* engine,double delta,void* user_data)
{
    visual_fixture* v=user_data;
    henka_ui_frame_desc f=frame();
    henka_dialogue_event event;
    const float scale=(float)v->scale/100.0f;
    const henka_ui_rect rect={180.0f/scale,100.0f/scale,920.0f/scale,520.0f/scale};
    char target[512];
    (void)delta;
    f.framebuffer_width=1280;f.framebuffer_height=720;
    assert(henka_ui_dialogue_captures_input(v->dialogue));
    if(v->frames==0U)f.navigation_down_pressed=true;
    if(v->frames==2U||v->frames==3U)
    {
        f.mouse_position=(henka_vec2){v->pointer.x*scale,v->pointer.y*scale};
        f.mouse_left_pressed=v->frames==2U;f.mouse_left_down=v->frames==2U;f.mouse_left_released=v->frames==3U;
    }
    event=draw(v->ui,&v->widget,v->dialogue,rect,f,v->frames==5U);
    if(v->frames==0U||v->frames==1U||v->frames==4U)
    {
        const char* stage=v->frames==0U?"entry":v->frames==1U?"focused":"answer";
        assert(snprintf(target,sizeof(target),"%s/dialogue-%u-%s.bmp",v->output,(unsigned int)v->scale,stage)>0);
        assert(henka_engine_request_frame_capture(engine,target)==HENKA_SUCCESS);
        if(v->frames==1U)v->pointer=first_choice_center(v->ui,rect);
    }
    if(v->frames==3U)assert(event.kind==HENKA_DIALOGUE_EVENT_CHOICE && event.choice_id==71U);
    if(v->frames==5U)
    {
        assert(event.kind==HENKA_DIALOGUE_EVENT_CANCELLED && !henka_ui_dialogue_captures_input(v->dialogue));
        henka_engine_request_exit(engine);
    }
    ++v->frames;
}

static void visual_capture(const char* output)
{
    for(uint16_t scale=100U;scale<=200U;scale+=100U)
    {
        henka_ui_font_resource* font=NULL;
        henka_ui_font_raster_profile* profile=NULL;
        make_font(&font,&profile);
        visual_fixture v={0};v.scale=scale;v.output=output;
        henka_engine* engine=NULL;
        henka_engine_config config={0};
        henka_dialogue_event event;
        henka_engine_ui_font_resource_update* update=NULL;
        config.application_name="Native dialogue widget acceptance";
        config.window_width=1280;config.window_height=720;
        config.window_start_hidden=true;config.enable_vsync=false;
        config.asset_base_path=".";config.user_data_base_path=output;
        config.on_update=visual_update;config.user_data=&v;
        assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
        assert(henka_ui_create(&v.ui)==HENKA_SUCCESS);henka_ui_set_visible(v.ui,true);
        assert(henka_engine_set_ui_context(engine,v.ui)==HENKA_SUCCESS);
        const henka_ui_font_context_scale_binding binding={v.ui,profile};
        assert(henka_engine_ui_font_resource_update_prepare(engine,&binding,1U,scale,&update)==HENKA_SUCCESS);
        henka_engine_ui_font_resource_update_publish(engine,update);
        assert(henka_dialogue_create(&graph,&v.dialogue)==HENKA_SUCCESS);
        assert(henka_dialogue_start(v.dialogue,&event)==HENKA_SUCCESS);
        assert(henka_engine_run(engine)==HENKA_SUCCESS && v.frames==6U);
        assert(henka_engine_set_ui_context(engine,NULL)==HENKA_SUCCESS);
        henka_ui_dialogue_reset(&v.widget,v.ui);henka_ui_destroy(v.ui);henka_dialogue_destroy(v.dialogue);
        henka_ui_font_raster_profile_destroy(profile);henka_ui_font_resource_destroy(font);
        henka_engine_destroy(engine);
    }
}

int main(int argc,char** argv)
{
    const size_t baseline=henka_memory_get_allocation_count();
    test_keyboard_pointer_and_revision();
    test_pagination_bounds_and_failure();
    test_simultaneous_activation();
    test_allocation_failure();
    test_measured_font();
    if(argc==3 && strcmp(argv[1],"--visual")==0) visual_capture(argv[2]);
    else assert(argc==1);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("native dialogue widget tests passed");
    return 0;
}
