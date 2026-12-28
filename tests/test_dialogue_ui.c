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

static const henka_dialogue_choice compact_choices[]={{1U,"Continue",0U},{2U,"Leave",0U}};
static const henka_dialogue_node compact_short_node[]={
        {1U,"Cashier","Welcome. How can I help?",compact_choices,2U}};
static const henka_dialogue_node compact_long_node[]={
        {1U,"Guide","One\nTwo\nThree\nFour\nFive\nSix\nSeven\nEight\nNine\nTen\nEleven\nTwelve\nThirteen\nFourteen\nFifteen\nSixteen\nSeventeen\nEighteen\nNineteen\nTwenty\nTwenty-one\nTwenty-two\nTwenty-three\nTwenty-four\nTwenty-five\nTwenty-six\nTwenty-seven\nTwenty-eight\nTwenty-nine\nThirty",compact_choices,2U}};
static const henka_dialogue_graph compact_graphs[]={{10U,1U,compact_short_node,1U},{11U,1U,compact_long_node,1U}};

static void test_content_aware_dialogue_height(void)
{
    henka_ui_font_resource* font=NULL;
    henka_ui_font_raster_profile* profile=NULL;
    make_font(&font,&profile);
    for(uint16_t scale=100U;scale<=200U;scale+=100U)
    {
        float physical_scale=(float)scale/100.0f;
        const henka_ui_rect safe={160.0f/physical_scale,60.0f/physical_scale,
            960.0f/physical_scale,600.0f/physical_scale};
        for(size_t g=0U;g<2U;++g)
        {
            henka_ui_context* ui=NULL;
            henka_dialogue* dialogue=NULL;
            henka_dialogue_event event;
            henka_ui_dialogue widget={0};
            henka_ui_frame_desc f=frame();f.framebuffer_width=1280;f.framebuffer_height=720;
            assert(henka_ui_create(&ui)==HENKA_SUCCESS);henka_ui_set_visible(ui,true);
            assert(henka_ui_context_set_font_profile(ui,profile,scale)==HENKA_SUCCESS);
            assert(henka_dialogue_create(&compact_graphs[g],&dialogue)==HENKA_SUCCESS);
            assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
            draw(ui,&widget,dialogue,safe,f,false);
            henka_ui_rect panel=ui->draw_quads[0].bounds;
            printf("Dialogue %u%% %s: panel %.1fx%.1f at %.1f,%.1f; framebuffer occupancy %.1f%%\n",
                (unsigned int)scale,g==0U?"short":"long",panel.width*physical_scale,panel.height*physical_scale,
                panel.x*physical_scale,panel.y*physical_scale,
                100.0f*panel.width*panel.height*physical_scale*physical_scale/(1280.0f*720.0f));
            fflush(stdout);
            assert(panel.x==safe.x && panel.width==safe.width);
            assert(fabsf((panel.y+panel.height)-(safe.y+safe.height))<0.01f);
            if(g==0U)
            {
                assert(panel.height<safe.height*0.8f && panel.y>safe.y);
                assert(ui->navigation_id_count==3U);
                const henka_vec2 pointer=first_choice_center(ui,safe);
                f.mouse_position=(henka_vec2){pointer.x*physical_scale,pointer.y*physical_scale};
                f.mouse_left_down=true;f.mouse_left_pressed=true;
                assert(draw(ui,&widget,dialogue,safe,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
                f.mouse_left_down=false;f.mouse_left_pressed=false;f.mouse_left_released=true;
                assert(draw(ui,&widget,dialogue,safe,f,false).choice_id==1U);
            }
            else
            {
                assert(panel.height<=safe.height && panel.height>safe.height*0.8f);
                assert(ui->navigation_id_count==2U && strstr(ui->navigation_ids[0],":more:"));
                /* All authored choices remain available in order after paging. */
                bool seen_first=false,seen_second=false;
                size_t previous=SIZE_MAX;
                for(size_t page=0U;page<32U;++page)
                {
                    f=frame();f.framebuffer_width=1280;f.framebuffer_height=720;
                    draw(ui,&widget,dialogue,safe,f,false);
                    assert(widget.first_item!=previous);previous=widget.first_item;
                    size_t count=ui->navigation_id_count;
                    bool more=false;
                    for(size_t i=0U;i<count;++i)
                    {
                        if(strstr(ui->navigation_ids[i],":more:"))more=true;
                        if(strstr(ui->navigation_ids[i],":choice:1"))seen_first=true;
                        if(strstr(ui->navigation_ids[i],":choice:2")){assert(seen_first);seen_second=true;}
                    }
                    if(!more)break;
                    f.mouse_position=(henka_vec2){(safe.x+safe.width*0.5f)*physical_scale,
                        (safe.y+safe.height-26.0f)*physical_scale};
                    f.mouse_left_down=true;f.mouse_left_pressed=true;
                    assert(draw(ui,&widget,dialogue,safe,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
                    f.mouse_left_down=false;f.mouse_left_pressed=false;f.mouse_left_released=true;
                    assert(draw(ui,&widget,dialogue,safe,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
                }
                assert(seen_first && seen_second && henka_ui_dialogue_captures_input(dialogue));
            }
            henka_ui_dialogue_reset(&widget,ui);henka_ui_destroy(ui);henka_dialogue_destroy(dialogue);
        }
    }
    henka_ui_font_raster_profile_destroy(profile);henka_ui_font_resource_destroy(font);
}

/* Exact rendered palette token contrast, using sRGB relative luminance.
 * Fully covered glyph pixels are the reference; antialias edges naturally
 * blend with their backing. Both themes are caller-selected and retained. */
static float srgb_linear(float v)
{
    return v<=0.04045f?v/12.92f:powf((v+0.055f)/1.055f,2.4f);
}
static float luminance(henka_vec4 c)
{
    return 0.2126f*srgb_linear(c.x)+0.7152f*srgb_linear(c.y)+0.0722f*srgb_linear(c.z);
}
static float contrast(henka_vec4 a,henka_vec4 b)
{
    const float aa=luminance(a),bb=luminance(b);
    return (fmaxf(aa,bb)+0.05f)/(fminf(aa,bb)+0.05f);
}
static size_t dialogue_choice_quad(const henka_ui_context* ui,henka_ui_rect safe)
{
    for(size_t i=0U;i<ui->draw_quad_count;++i)
    {
        const henka_ui_draw_quad q=ui->draw_quads[i];
        if(q.kind==HENKA_UI_DRAW_QUAD_SOLID && fabsf(q.bounds.x-safe.x-12.0f)<0.01f &&
            fabsf(q.bounds.width-safe.width+24.0f)<0.01f && q.bounds.height>20.0f) return i;
    }
    assert(false);return 0U;
}
static void test_dialogue_chrome_contrast_and_focus(void)
{
    henka_ui_font_resource* font=NULL;
    henka_ui_font_raster_profile* profile=NULL;
    make_font(&font,&profile);
    for(unsigned int theme=0U;theme<2U;++theme)
    for(uint16_t scale=100U;scale<=200U;scale+=100U)
    {
        henka_ui_context* ui=NULL;
        henka_dialogue* dialogue=NULL;
        henka_dialogue_event event;
        henka_ui_dialogue widget={0};
        const float physical_scale=(float)scale/100.0f;
        const henka_ui_rect safe={160.0f/physical_scale,60.0f/physical_scale,
            960.0f/physical_scale,600.0f/physical_scale};
        henka_ui_frame_desc f=frame();f.framebuffer_width=1280;f.framebuffer_height=720;
        assert(henka_ui_create(&ui)==HENKA_SUCCESS);henka_ui_set_visible(ui,true);
        assert(henka_ui_set_theme(ui,(henka_ui_theme)theme)==HENKA_SUCCESS);
        assert(henka_ui_context_set_font_profile(ui,profile,scale)==HENKA_SUCCESS);
        assert(henka_dialogue_create(&compact_graphs[0],&dialogue)==HENKA_SUCCESS);
        assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
        assert(draw(ui,&widget,dialogue,safe,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        size_t choice=dialogue_choice_quad(ui,safe);
        const henka_vec4 idle_fill=ui->draw_quads[choice].color;
        const henka_vec4 idle_edge=ui->draw_quads[choice+1U].color;
        const henka_vec4 text=ui->draw_quads[choice+5U].color;
        assert(ui->draw_quads[choice+5U].kind==HENKA_UI_DRAW_QUAD_GLYPH);
        printf("Dialogue %s %u%% idle label %.2f:1 edge %.2f:1\n",theme?"dark":"light",(unsigned int)scale,
            contrast(text,idle_fill),contrast(idle_edge,idle_fill));fflush(stdout);
        assert(contrast(text,idle_fill)>=4.5f && contrast(idle_edge,idle_fill)>=3.0f);
        f.navigation_down_pressed=true;
        assert(draw(ui,&widget,dialogue,safe,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        f.navigation_down_pressed=false;
        assert(draw(ui,&widget,dialogue,safe,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        choice=dialogue_choice_quad(ui,safe);
        assert(ui->draw_quads[choice+1U].bounds.height==2.0f);
        assert(contrast(ui->draw_quads[choice+1U].color,ui->draw_quads[choice].color)>=3.0f);
        henka_ui_reset_navigation_focus(ui);
        const henka_vec2 point=first_choice_center(ui,safe);
        f.mouse_position=(henka_vec2){point.x*physical_scale,point.y*physical_scale};
        assert(draw(ui,&widget,dialogue,safe,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        choice=dialogue_choice_quad(ui,safe);
        const henka_vec4 hover=ui->draw_quads[choice].color;
        assert(memcmp(&idle_fill,&hover,sizeof(hover))!=0);
        assert(contrast(text,hover)>=4.5f && contrast(ui->draw_quads[choice+1U].color,hover)>=3.0f);
        f.mouse_left_down=true;f.mouse_left_pressed=true;
        assert(draw(ui,&widget,dialogue,safe,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        choice=dialogue_choice_quad(ui,safe);
        const henka_vec4 pressed=ui->draw_quads[choice].color;
        assert(memcmp(&hover,&pressed,sizeof(pressed))!=0);
        assert(contrast(text,pressed)>=4.5f && contrast(ui->draw_quads[choice+1U].color,pressed)>=3.0f);
        f.mouse_left_down=false;f.mouse_left_pressed=false;f.mouse_left_released=true;
        assert(draw(ui,&widget,dialogue,safe,f,false).choice_id==1U);
        assert(henka_ui_get_theme(ui)==(henka_ui_theme)theme);
        printf("Dialogue %s %u%% hover label %.2f:1 pressed label %.2f:1; focus border 2 logical units\n",
            theme?"dark":"light",(unsigned int)scale,contrast(text,hover),contrast(text,pressed));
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
    henka_ui_theme theme;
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
    if(v->frames>=2U&&v->frames<=4U)
    {
        f.mouse_position=(henka_vec2){v->pointer.x*scale,v->pointer.y*scale};
        f.mouse_left_pressed=v->frames==3U;f.mouse_left_down=v->frames==3U;f.mouse_left_released=v->frames==4U;
    }
    event=draw(v->ui,&v->widget,v->dialogue,rect,f,v->frames==6U);
    if(v->frames<=3U||v->frames==5U)
    {
        const char* stage=v->frames==0U?"entry":v->frames==1U?"focused":v->frames==2U?"hovered":v->frames==3U?"pressed":"answer";
        assert(snprintf(target,sizeof(target),"%s/dialogue-%s%u-%s.bmp",v->output,
            v->theme==HENKA_UI_THEME_DARK?"dark-":"",(unsigned int)v->scale,stage)>0);
        assert(henka_engine_request_frame_capture(engine,target)==HENKA_SUCCESS);
        if(v->frames==1U)v->pointer=first_choice_center(v->ui,rect);
    }
    if(v->frames==4U)assert(event.kind==HENKA_DIALOGUE_EVENT_CHOICE && event.choice_id==71U);
    if(v->frames==6U)
    {
        assert(event.kind==HENKA_DIALOGUE_EVENT_CANCELLED && !henka_ui_dialogue_captures_input(v->dialogue));
        henka_engine_request_exit(engine);
    }
    ++v->frames;
}

static void visual_capture(const char* output)
{
    for(unsigned int theme=0U;theme<2U;++theme)
    for(uint16_t scale=100U;scale<=200U;scale+=100U)
    {
        henka_ui_font_resource* font=NULL;
        henka_ui_font_raster_profile* profile=NULL;
        make_font(&font,&profile);
        visual_fixture v={0};v.scale=scale;v.output=output;v.theme=(henka_ui_theme)theme;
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
        assert(henka_ui_set_theme(v.ui,v.theme)==HENKA_SUCCESS);
        assert(henka_engine_set_ui_context(engine,v.ui)==HENKA_SUCCESS);
        const henka_ui_font_context_scale_binding binding={v.ui,profile};
        assert(henka_engine_ui_font_resource_update_prepare(engine,&binding,1U,scale,&update)==HENKA_SUCCESS);
        henka_engine_ui_font_resource_update_publish(engine,update);
        assert(henka_dialogue_create(&graph,&v.dialogue)==HENKA_SUCCESS);
        assert(henka_dialogue_start(v.dialogue,&event)==HENKA_SUCCESS);
        assert(henka_engine_run(engine)==HENKA_SUCCESS && v.frames==7U);
        assert(henka_engine_set_ui_context(engine,NULL)==HENKA_SUCCESS);
        henka_ui_dialogue_reset(&v.widget,v.ui);henka_ui_destroy(v.ui);henka_dialogue_destroy(v.dialogue);
        henka_ui_font_raster_profile_destroy(profile);henka_ui_font_resource_destroy(font);
        henka_engine_destroy(engine);
    }
}

typedef struct compact_visual_fixture
{
    henka_ui_context* ui;
    henka_dialogue* dialogue;
    henka_ui_dialogue widget;
    uint16_t scale;
    henka_ui_theme theme;
    unsigned int frames;
    const char* output;
    const char* variant;
} compact_visual_fixture;

static void compact_visual_update(henka_engine* engine,double delta,void* user_data)
{
    compact_visual_fixture* v=user_data;
    const float scale=(float)v->scale/100.0f;
    const henka_ui_rect safe={160.0f/scale,60.0f/scale,960.0f/scale,600.0f/scale};
    henka_ui_frame_desc input=frame();
    char target[512];
    (void)delta;
    input.framebuffer_width=1280;input.framebuffer_height=720;
    assert(henka_ui_dialogue_captures_input(v->dialogue));
    assert(draw(v->ui,&v->widget,v->dialogue,safe,input,v->frames>0U).kind==
        (v->frames==0U?HENKA_DIALOGUE_EVENT_NONE:HENKA_DIALOGUE_EVENT_CANCELLED));
    if(v->frames==0U)
    {
        assert(snprintf(target,sizeof(target),"%s/compact-%s%u-%s.bmp",v->output,
            v->theme==HENKA_UI_THEME_DARK?"dark-":"",(unsigned int)v->scale,v->variant)>0);
        assert(henka_engine_request_frame_capture(engine,target)==HENKA_SUCCESS);
    }
    else henka_engine_request_exit(engine);
    ++v->frames;
}

static void compact_visual_capture(const char* output)
{
    for(unsigned int theme=0U;theme<2U;++theme)
    for(uint16_t scale=100U;scale<=200U;scale+=100U)
    {
        for(size_t variant=0U;variant<2U;++variant)
        {
            henka_ui_font_resource* font=NULL;
            henka_ui_font_raster_profile* profile=NULL;
            make_font(&font,&profile);
            compact_visual_fixture v={0};v.scale=scale;v.output=output;v.theme=(henka_ui_theme)theme;
            v.variant=variant==0U?"short":"long";
            henka_engine* engine=NULL;
            henka_engine_config config={0};
            henka_dialogue_event event;
            henka_engine_ui_font_resource_update* update=NULL;
            config.application_name="Native compact dialogue acceptance";
            config.window_width=1280;config.window_height=720;
            config.window_start_hidden=true;config.enable_vsync=false;
            config.asset_base_path=".";config.user_data_base_path=output;
            config.on_update=compact_visual_update;config.user_data=&v;
            assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
            assert(henka_ui_create(&v.ui)==HENKA_SUCCESS);henka_ui_set_visible(v.ui,true);
        assert(henka_ui_set_theme(v.ui,v.theme)==HENKA_SUCCESS);
            assert(henka_engine_set_ui_context(engine,v.ui)==HENKA_SUCCESS);
            const henka_ui_font_context_scale_binding binding={v.ui,profile};
            assert(henka_engine_ui_font_resource_update_prepare(engine,&binding,1U,scale,&update)==HENKA_SUCCESS);
            henka_engine_ui_font_resource_update_publish(engine,update);
            assert(henka_dialogue_create(&compact_graphs[variant],&v.dialogue)==HENKA_SUCCESS);
            assert(henka_dialogue_start(v.dialogue,&event)==HENKA_SUCCESS);
            assert(henka_engine_run(engine)==HENKA_SUCCESS && v.frames==2U);
            assert(henka_engine_set_ui_context(engine,NULL)==HENKA_SUCCESS);
            henka_ui_dialogue_reset(&v.widget,v.ui);henka_ui_destroy(v.ui);henka_dialogue_destroy(v.dialogue);
            henka_ui_font_raster_profile_destroy(profile);henka_ui_font_resource_destroy(font);
            henka_engine_destroy(engine);
        }
    }
}

typedef struct choice_visibility { unsigned mask;bool error; } choice_visibility;
static henka_result visibility_gate(void* data,henka_dialogue_id graph_id,henka_dialogue_id node,
    henka_dialogue_id choice,bool* available)
{
    const choice_visibility* state=data;
    assert(graph_id==22U && node==1U && (choice==1U || choice==2U));
    *available=(state->mask&(1U<<(unsigned)(choice-1U)))!=0U;
    return state->error?HENKA_ERROR_INVALID_STATE:HENKA_SUCCESS;
}
static henka_dialogue_event draw_choice_fault(henka_ui_context* ui,henka_ui_dialogue* widget,
    henka_dialogue* dialogue,henka_ui_rect rect,henka_ui_frame_desc input,henka_result expected)
{
    henka_dialogue_event event;
    assert(henka_ui_begin_frame(ui,&input)==HENKA_SUCCESS);
    assert(henka_ui_dialogue_draw(ui,widget,dialogue,rect,false,&event)==expected);
    assert(henka_ui_end_frame(ui)==HENKA_SUCCESS);
    return event;
}
static void test_conditioned_choices(void)
{
    const henka_dialogue_choice choices[]={{1U,"First",0U},{2U,"Second",0U}};
    const henka_dialogue_node node={1U,"Guide","Choose",choices,2U};
    const henka_dialogue_graph gate_graph={22U,1U,&node,1U};
    henka_ui_font_resource* font=NULL;henka_ui_font_raster_profile* profile=NULL;
    make_font(&font,&profile);
    for(uint16_t scale=100U;scale<=200U;scale+=100U)
    {
        henka_dialogue* dialogue=NULL;henka_ui_context* ui=NULL;
        henka_dialogue_event event;henka_ui_dialogue widget={0};
        choice_visibility state={1U,false};
        const henka_ui_rect rect={20,20,340,300};
        assert(henka_dialogue_create(&gate_graph,&dialogue)==HENKA_SUCCESS);
        assert(henka_dialogue_set_choice_gate(dialogue,visibility_gate,&state)==HENKA_SUCCESS);
        assert(henka_ui_create(&ui)==HENKA_SUCCESS);henka_ui_set_visible(ui,true);
        assert(henka_ui_context_set_font_profile(ui,profile,scale)==HENKA_SUCCESS);
        assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
        henka_ui_frame_desc f=frame();f.framebuffer_width=1280;f.framebuffer_height=720;
        assert(draw(ui,&widget,dialogue,rect,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        assert(ui->navigation_id_count==2U && strstr(ui->navigation_ids[0],":choice:1"));
        const uint64_t epoch=widget.scope_epoch;
        henka_vec2 point=first_choice_center(ui,rect);
        f.mouse_position=(henka_vec2){point.x*(float)scale/100.0f,point.y*(float)scale/100.0f};
        f.mouse_left_pressed=true;f.mouse_left_down=true;
        assert(draw(ui,&widget,dialogue,rect,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        state.mask=2U; /* same count, different underlying stable ID */
        f.mouse_left_pressed=false;f.mouse_left_down=false;f.mouse_left_released=true;
        assert(draw(ui,&widget,dialogue,rect,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        assert(widget.scope_epoch>epoch && ui->navigation_id_count==2U && strstr(ui->navigation_ids[0],":choice:2"));
        f.mouse_left_released=false;f.navigation_down_pressed=true;
        assert(draw(ui,&widget,dialogue,rect,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        state.mask=1U;f.navigation_down_pressed=false;f.navigation_enter_pressed=true;
        assert(draw(ui,&widget,dialogue,rect,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        f.navigation_enter_pressed=false;f.navigation_down_pressed=true;f.mouse_position=(henka_vec2){0,0};
        assert(draw(ui,&widget,dialogue,rect,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        f.navigation_down_pressed=false;f.navigation_enter_pressed=true;
        event=draw(ui,&widget,dialogue,rect,f,false);
        assert(event.kind==HENKA_DIALOGUE_EVENT_ENDED && event.choice_id==1U);
        assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
        state.mask=0U;f.navigation_enter_pressed=false;
        assert(draw(ui,&widget,dialogue,rect,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        assert(ui->navigation_id_count==1U && strstr(ui->navigation_ids[0],":cancel:"));
        state.error=true;
        assert(draw_choice_fault(ui,&widget,dialogue,rect,f,HENKA_ERROR_INVALID_STATE).kind==HENKA_DIALOGUE_EVENT_NONE);
        assert(ui->navigation_id_count==1U && strstr(ui->navigation_ids[0],":cancel:"));
        f.navigation_down_pressed=true;
        assert(draw_choice_fault(ui,&widget,dialogue,rect,f,HENKA_ERROR_INVALID_STATE).kind==HENKA_DIALOGUE_EVENT_NONE);
        f.navigation_down_pressed=false;f.navigation_enter_pressed=true;
        assert(draw_choice_fault(ui,&widget,dialogue,rect,f,HENKA_SUCCESS).kind==HENKA_DIALOGUE_EVENT_CANCELLED);
        henka_ui_dialogue_reset(&widget,ui);henka_ui_destroy(ui);henka_dialogue_destroy(dialogue);
    }
    henka_ui_font_raster_profile_destroy(profile);henka_ui_font_resource_destroy(font);
}

typedef struct conditioned_visual
{
    henka_ui_context* ui;
    henka_dialogue* dialogue;
    henka_ui_dialogue widget;
    choice_visibility visibility;
    henka_vec2 center;
    const char* output;
    uint16_t scale;
    unsigned frame_index;
} conditioned_visual;

static void conditioned_visual_update(henka_engine* engine,double delta,void* data)
{
    conditioned_visual* v=data;(void)delta;
    const float scale=(float)v->scale/100.0f;
    const henka_ui_rect rect={180.0f/scale,100.0f/scale,920.0f/scale,520.0f/scale};
    henka_ui_frame_desc input=frame();input.framebuffer_width=1280;input.framebuffer_height=720;
    const unsigned step=v->frame_index++;
    if(step==2U)v->visibility.mask=2U;
    if(step>0U)
    {
        input.mouse_position=(henka_vec2){v->center.x*scale,v->center.y*scale};
        input.mouse_left_pressed=step==1U || step==3U;input.mouse_left_down=input.mouse_left_pressed;
        input.mouse_left_released=step==2U || step==4U;
    }
    const henka_dialogue_event event=draw(v->ui,&v->widget,v->dialogue,rect,input,false);
    if(step==0U || step==2U)
    {
        char path[512];
        assert(snprintf(path,sizeof(path),"%s/conditioned-%u-%s.bmp",v->output,(unsigned)v->scale,
            step==0U?"first":"second")>0);
        assert(henka_engine_request_frame_capture(engine,path)==HENKA_SUCCESS);
        v->center=first_choice_center(v->ui,rect);
    }
    if(step<4U)assert(event.kind==HENKA_DIALOGUE_EVENT_NONE);
    else
    {
        assert(event.kind==HENKA_DIALOGUE_EVENT_ENDED && event.choice_id==2U);
        henka_engine_request_exit(engine);
    }
}
static void conditioned_visual_capture(const char* output)
{
    const henka_dialogue_choice choices[]={{1U,"Before state change",0U},{2U,"After state change",0U}};
    const henka_dialogue_node node={1U,"Guide","Choose an available option.",choices,2U};
    const henka_dialogue_graph conditioned_graph={22U,1U,&node,1U};
    for(uint16_t scale=100U;scale<=200U;scale+=100U)
    {
        henka_ui_font_resource* font=NULL;henka_ui_font_raster_profile* profile=NULL;
        make_font(&font,&profile);
        conditioned_visual v={0};v.scale=scale;v.output=output;v.visibility.mask=1U;
        henka_engine* engine=NULL;henka_engine_config config={0};
        henka_dialogue_event event;henka_engine_ui_font_resource_update* update=NULL;
        config.application_name="Native conditioned dialogue visual acceptance";
        config.window_width=1280;config.window_height=720;config.window_start_hidden=true;
        config.asset_base_path=".";config.user_data_base_path=output;
        config.on_update=conditioned_visual_update;config.user_data=&v;
        assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
        assert(henka_ui_create(&v.ui)==HENKA_SUCCESS);henka_ui_set_visible(v.ui,true);
        assert(henka_ui_set_theme(v.ui,HENKA_UI_THEME_DARK)==HENKA_SUCCESS);
        assert(henka_engine_set_ui_context(engine,v.ui)==HENKA_SUCCESS);
        const henka_ui_font_context_scale_binding binding={v.ui,profile};
        assert(henka_engine_ui_font_resource_update_prepare(engine,&binding,1U,scale,&update)==HENKA_SUCCESS);
        henka_engine_ui_font_resource_update_publish(engine,update);
        assert(henka_dialogue_create(&conditioned_graph,&v.dialogue)==HENKA_SUCCESS);
        assert(henka_dialogue_set_choice_gate(v.dialogue,visibility_gate,&v.visibility)==HENKA_SUCCESS);
        assert(henka_dialogue_start(v.dialogue,&event)==HENKA_SUCCESS);
        assert(henka_engine_run(engine)==HENKA_SUCCESS && v.frame_index==5U);
        assert(henka_engine_set_ui_context(engine,NULL)==HENKA_SUCCESS);
        henka_ui_dialogue_reset(&v.widget,v.ui);henka_ui_destroy(v.ui);henka_dialogue_destroy(v.dialogue);
        henka_ui_font_raster_profile_destroy(profile);henka_ui_font_resource_destroy(font);
        henka_engine_destroy(engine);
    }
}

static henka_dialogue_event draw_summary(henka_ui_context* ui,henka_ui_dialogue* widget,
    henka_dialogue* dialogue,henka_ui_rect rect,const henka_ui_dialogue_summary* summary,
    henka_ui_frame_desc input,bool cancel)
{
    henka_dialogue_event event;
    assert(henka_ui_begin_frame(ui,&input)==HENKA_SUCCESS);
    assert(henka_ui_dialogue_draw_with_summary(ui,widget,dialogue,rect,summary,cancel,&event)==HENKA_SUCCESS);
    assert(henka_ui_end_frame(ui)==HENKA_SUCCESS);
    return event;
}

static void test_dialogue_summary(void)
{
    const henka_dialogue_choice choice={1U,"Continue",0U};
    const henka_dialogue_node node={1U,"Guide","Choose",&choice,1U};
    const henka_dialogue_graph summary_graph={52U,1U,&node,1U};
    const henka_ui_rect rect={20,20,340,300};
    henka_ui_font_resource* font=NULL;henka_ui_font_raster_profile* profile=NULL;
    make_font(&font,&profile);
    for(uint16_t scale=100U;scale<=200U;scale+=100U)
    {
        henka_dialogue* dialogue=NULL;henka_ui_context* ui=NULL;henka_ui_dialogue widget={0};
        henka_dialogue_event event;
        assert(henka_dialogue_create(&summary_graph,&dialogue)==HENKA_SUCCESS);
        assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
        assert(henka_ui_create(&ui)==HENKA_SUCCESS);henka_ui_set_visible(ui,true);
        assert(henka_ui_context_set_font_profile(ui,profile,scale)==HENKA_SUCCESS);
        henka_ui_dialogue_summary_row rows[]={{"Selected item","3.00",false},{"Total","3.00",true},{"Available","5.00",true}};
        henka_ui_dialogue_summary summary={rows,1U,"Selection","$",rows,3U,true};
        henka_ui_frame_desc f=frame();f.framebuffer_width=1280;f.framebuffer_height=720;
        assert(draw_summary(ui,&widget,dialogue,rect,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        assert(ui->navigation_id_count==2U && strstr(ui->navigation_ids[0],":choice:1"));
        const uint64_t epoch=widget.scope_epoch;
        const henka_vec2 point=first_choice_center(ui,rect);
        /* Values belong at the trailing edge of the receipt, rather than
         * making the eye hunt after each uneven label. The header and
         * footer must not satisfy this witness. */
        const float header_end=ui->draw_quads[0].bounds.y+30.0f;
        size_t value_glyphs=0U;
        for(size_t i=0U;i<ui->draw_quad_count;++i)
        {
            const henka_ui_draw_quad q=ui->draw_quads[i];
            if(q.kind==HENKA_UI_DRAW_QUAD_GLYPH && q.bounds.x>rect.x+rect.width*.7f &&
               q.bounds.y>=header_end && q.bounds.y+q.bounds.height<point.y-14.0f)
                ++value_glyphs;
        }
        assert(value_glyphs>=9U);
        f.mouse_position=(henka_vec2){point.x*(float)scale/100.0f,point.y*(float)scale/100.0f};
        f.mouse_left_pressed=true;f.mouse_left_down=true;
        assert(draw_summary(ui,&widget,dialogue,rect,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        rows[0].value="4.00";rows[1].value="4.00";++summary.revision;
        f.mouse_left_pressed=false;f.mouse_left_down=false;f.mouse_left_released=true;
        assert(draw_summary(ui,&widget,dialogue,rect,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_NONE && widget.scope_epoch>epoch);
        f.mouse_left_released=false;f.navigation_down_pressed=true;f.mouse_position=(henka_vec2){0,0};
        assert(draw_summary(ui,&widget,dialogue,rect,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        rows[2].value="6.00";++summary.revision;
        f.navigation_down_pressed=false;f.navigation_enter_pressed=true;
        assert(draw_summary(ui,&widget,dialogue,rect,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        summary.available=false;summary.rows=NULL;summary.row_count=0U;++summary.revision;
        f.navigation_enter_pressed=false;
        assert(draw_summary(ui,&widget,dialogue,rect,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        assert(ui->navigation_id_count==1U && strstr(ui->navigation_ids[0],":cancel:"));
        f.navigation_down_pressed=true;
        assert(draw_summary(ui,&widget,dialogue,rect,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        f.navigation_down_pressed=false;f.navigation_enter_pressed=true;
        assert(draw_summary(ui,&widget,dialogue,rect,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_CANCELLED);
        henka_ui_dialogue_reset(&widget,ui);henka_ui_destroy(ui);henka_dialogue_destroy(dialogue);
    }
    /* Small logical viewport: summary rows paginate in the same authority,
     * including the final choice, rather than clipping or overlaying it. */
    henka_dialogue* dialogue=NULL;henka_ui_context* ui=NULL;henka_ui_dialogue widget={0};
    henka_dialogue_event event;assert(henka_dialogue_create(&summary_graph,&dialogue)==HENKA_SUCCESS);
    assert(henka_dialogue_start(dialogue,&event)==HENKA_SUCCESS);
    assert(henka_ui_create(&ui)==HENKA_SUCCESS);henka_ui_set_visible(ui,true);
    const henka_ui_dialogue_summary_row rows[]={{"Item A","1.00",false},{"Item B","2.00",false},
        {"Item C","3.00",false},{"Item D","4.00",false},{"Total","10.00",true},{"Available","12.00",true}};
    const henka_ui_dialogue_summary summary={rows,1U,"Selection","$",rows,6U,true};
    const henka_ui_rect compact_summary_bounds={10,10,300,190};
    henka_ui_frame_desc f=frame();f.framebuffer_width=320;f.framebuffer_height=240;
    bool reached=false;
    for(unsigned page=0U;page<12U && !reached;++page)
    {
        assert(draw_summary(ui,&widget,dialogue,compact_summary_bounds,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        size_t more=SIZE_MAX;
        for(size_t i=0U;i<ui->navigation_id_count;++i)
        {
            if(strstr(ui->navigation_ids[i],":choice:1"))reached=true;
            if(strstr(ui->navigation_ids[i],":more:"))more=i;
        }
        for(size_t i=0U;i<ui->draw_quad_count;++i)
        {
            const henka_ui_rect b=ui->draw_quads[i].bounds;
            assert(b.x>=compact_summary_bounds.x-.01f && b.y>=compact_summary_bounds.y-.01f &&
                b.x+b.width<=compact_summary_bounds.x+compact_summary_bounds.width+.01f && b.y+b.height<=compact_summary_bounds.y+compact_summary_bounds.height+.01f);
        }
        if(reached)break;
        assert(more!=SIZE_MAX);
        for(size_t i=0U;i<=more;++i)
        {
            f.navigation_down_pressed=true;
            assert(draw_summary(ui,&widget,dialogue,compact_summary_bounds,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        }
        f.navigation_down_pressed=false;f.navigation_enter_pressed=true;
        assert(draw_summary(ui,&widget,dialogue,compact_summary_bounds,&summary,f,false).kind==HENKA_DIALOGUE_EVENT_NONE);
        f.navigation_enter_pressed=false;
    }
    assert(reached);
    assert(draw_summary(ui,&widget,dialogue,compact_summary_bounds,&summary,f,true).kind==HENKA_DIALOGUE_EVENT_CANCELLED);
    henka_ui_dialogue_reset(&widget,ui);henka_ui_destroy(ui);henka_dialogue_destroy(dialogue);
    henka_ui_font_raster_profile_destroy(profile);henka_ui_font_resource_destroy(font);
}

typedef struct summary_visual
{
    henka_ui_context* ui;henka_dialogue* dialogue;henka_ui_dialogue widget;
    henka_ui_dialogue_summary summary;henka_ui_dialogue_summary_row rows[3];
    henka_vec2 center;const char* output;uint16_t scale;unsigned frame_index;
} summary_visual;
static void summary_visual_update(henka_engine* engine,double delta,void* data)
{
    summary_visual* v=data;(void)delta;const float scale=(float)v->scale/100.0f;
    const henka_ui_rect rect={160.0f/scale,60.0f/scale,960.0f/scale,600.0f/scale};
    henka_ui_frame_desc f=frame();f.framebuffer_width=1280;f.framebuffer_height=720;
    const unsigned step=v->frame_index++;
    if(step==2U)
    {
        v->rows[0].label="Other selected item";v->rows[0].value="7.25";v->rows[1].value="7.25";
        ++v->summary.revision;
    }
    if(step>0U)
    {
        f.mouse_position=(henka_vec2){v->center.x*scale,v->center.y*scale};
        f.mouse_left_pressed=step==1U || step==3U;f.mouse_left_down=f.mouse_left_pressed;
        f.mouse_left_released=step==2U || step==4U;
    }
    const henka_dialogue_event event=draw_summary(v->ui,&v->widget,v->dialogue,rect,&v->summary,f,false);
    if(step==0U || step==2U)
    {
        char path[512];assert(snprintf(path,sizeof(path),"%s/summary-%u-%s.bmp",v->output,(unsigned)v->scale,
            step==0U?"first":"second")>0);
        assert(henka_engine_request_frame_capture(engine,path)==HENKA_SUCCESS);
        v->center=first_choice_center(v->ui,rect);
    }
    if(step<4U)assert(event.kind==HENKA_DIALOGUE_EVENT_NONE);
    else
    {
        assert(event.kind==HENKA_DIALOGUE_EVENT_ENDED && event.choice_id==1U);
        henka_engine_request_exit(engine);
    }
}
static void summary_visual_capture(const char* output)
{
    const henka_dialogue_choice choice={1U,"Continue",0U};
    const henka_dialogue_node node={1U,"Guide","Review your selection.",&choice,1U};
    const henka_dialogue_graph summary_visual_graph={52U,1U,&node,1U};
    for(uint16_t scale=100U;scale<=200U;scale+=100U)
    {
        henka_ui_font_resource* font=NULL;henka_ui_font_raster_profile* profile=NULL;make_font(&font,&profile);
        summary_visual v={0};v.output=output;v.scale=scale;
        v.rows[0]=(henka_ui_dialogue_summary_row){"Selected item","3.00",false};
        v.rows[1]=(henka_ui_dialogue_summary_row){"Total","3.00",true};
        v.rows[2]=(henka_ui_dialogue_summary_row){"Available","5.00",true};
        v.summary=(henka_ui_dialogue_summary){v.rows,1U,"Selection","$",v.rows,3U,true};
        henka_engine* engine=NULL;henka_engine_config config={0};
        henka_dialogue_event event;henka_engine_ui_font_resource_update* update=NULL;
        config.application_name="Native dialogue summary visual acceptance";
        config.window_width=1280;config.window_height=720;config.window_start_hidden=true;
        config.asset_base_path=".";config.user_data_base_path=output;config.on_update=summary_visual_update;config.user_data=&v;
        assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
        assert(henka_ui_create(&v.ui)==HENKA_SUCCESS);henka_ui_set_visible(v.ui,true);
        assert(henka_ui_set_theme(v.ui,HENKA_UI_THEME_DARK)==HENKA_SUCCESS);
        assert(henka_engine_set_ui_context(engine,v.ui)==HENKA_SUCCESS);
        const henka_ui_font_context_scale_binding binding={v.ui,profile};
        assert(henka_engine_ui_font_resource_update_prepare(engine,&binding,1U,scale,&update)==HENKA_SUCCESS);
        henka_engine_ui_font_resource_update_publish(engine,update);
        assert(henka_dialogue_create(&summary_visual_graph,&v.dialogue)==HENKA_SUCCESS);
        assert(henka_dialogue_start(v.dialogue,&event)==HENKA_SUCCESS);
        assert(henka_engine_run(engine)==HENKA_SUCCESS && v.frame_index==5U);
        assert(henka_engine_set_ui_context(engine,NULL)==HENKA_SUCCESS);
        henka_ui_dialogue_reset(&v.widget,v.ui);henka_ui_destroy(v.ui);henka_dialogue_destroy(v.dialogue);
        henka_ui_font_raster_profile_destroy(profile);henka_ui_font_resource_destroy(font);henka_engine_destroy(engine);
    }
}

int main(int argc,char** argv)
{
    const size_t baseline=henka_memory_get_allocation_count();
    test_keyboard_pointer_and_revision();
    test_conditioned_choices();
    test_dialogue_summary();
    test_pagination_bounds_and_failure();
    test_simultaneous_activation();
    test_allocation_failure();
    test_measured_font();
    test_content_aware_dialogue_height();
    test_dialogue_chrome_contrast_and_focus();
    if(argc==3 && strcmp(argv[1],"--visual")==0)
    {
        visual_capture(argv[2]);
        compact_visual_capture(argv[2]);
    }
    else if(argc==3 && strcmp(argv[1],"--visual-conditioned")==0)conditioned_visual_capture(argv[2]);
    else if(argc==3 && strcmp(argv[1],"--visual-summary")==0)summary_visual_capture(argv[2]);
    else assert(argc==1);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("native dialogue widget tests passed");
    return 0;
}
