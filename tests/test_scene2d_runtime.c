#include <henka/scene2d_runtime.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
#define OK(x) CHECK((x) == HENKA_SUCCESS)
static bool close_to(float a, float b) { return fabsf(a - b) < 0.002f; }

static henka_camera camera(void)
{
    henka_camera c = {0};
    c.position.z = 10.0f; c.near_plane = 0.1f; c.far_plane = 100.0f;
    c.movement_speed = 5.0f; c.fast_movement_multiplier = 2.0f;
    return c;
}
static int test_camera_effect(void)
{
    const henka_camera2d_viewport viewport={801,601};
    henka_camera base=camera(),a,b;
    OK(henka_camera2d_configure(&base,viewport,(henka_vec2){0,0},6));
    henka_camera2d_profile profile={0};
    const henka_camera2d_effect effect={UINT64_C(1234567),20U,7U,{20,10},0.5f};
    OK(henka_camera2d_effect_sample(&base,viewport,&profile,&effect,10,&a));
    OK(henka_camera2d_effect_sample(&base,viewport,&profile,&effect,10,&b));
    CHECK(a.position.x==b.position.x && a.position.y==b.position.y);
    CHECK(close_to(a.orthographic_height,9) && base.orthographic_height==6);
    OK(henka_camera2d_effect_sample(&base,viewport,&profile,&effect,UINT64_MAX,&a));
    CHECK(a.position.x==base.position.x && a.position.y==base.position.y && a.orthographic_height==6);
    profile.pixel_aligned=true;profile.pixels_per_unit=16;profile.integer_zoom=2;
    CHECK(henka_camera2d_effect_sample(&base,viewport,&profile,&effect,10,&a)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(a.orthographic_height==6);
    /* Base has 100 px/unit, but the presentation profile uses 32.
     * A ten-pixel shake must stay ten pixels after a viewport resize. */
    const henka_camera2d_viewport even={800,600};
    const henka_camera2d_effect pulse={0,20U,7U,{0,10},0};
    OK(henka_camera2d_effect_sample(&base,even,&profile,&pulse,0,&b));
    henka_vec2 shifted;
    OK(henka_camera2d_world_to_screen(&b,even,(henka_vec2){0,0},&shifted));
    fprintf(stderr,"Vertical shake %g pixels\n",(double)shifted.y-300.0);
    CHECK(shifted.y==310.0f && base.position.y==0.0f);
    henka_camera2d_effect shake=effect;shake.zoom_delta=0;
    OK(henka_camera2d_effect_sample(&base,viewport,&profile,&shake,3,&a));
    henka_vec2 pixel;
    OK(henka_camera2d_world_to_screen(&a,viewport,(henka_vec2){0,0},&pixel));
    CHECK(close_to(pixel.x,roundf(pixel.x)) && close_to(pixel.y,roundf(pixel.y)));
    return 0;
}
static int test_particles(void)
{
    henka_sprite2d_item source={0},items[128],again[128];
    source.world=henka_transform_identity();
    source.region=(henka_sprite2d_region){16,16,0,0,16,16,16,{0.5f,0.5f},false,false,false};
    source.entity_id=1;source.texture_key=1;source.tint=(henka_vec4){1,1,1,1};source.visible=true;
    henka_particle2d_config c={.seed=17,.delay_ticks=2,.interval_ticks=4,.burst_count=2,
        .lifetime_ticks=12,.duration_ticks=9,.velocity_min={6,0},.velocity_max={6,0},
        .acceleration={0,12},.start_scale=1,.end_scale=2,.end_alpha=0,.spin_min=0,.spin_max=0};
    size_t n,m;
    OK(henka_particle2d_validate(&c,&n));CHECK(n==6);
    OK(henka_particle2d_sample(&c,&source,2,NULL,0,&n));CHECK(n==0);
    OK(henka_particle2d_sample(&c,&source,3,items,128,&n));CHECK(n==2 && items[0].world.position.x==0);
    OK(henka_particle2d_sample(&c,&source,11,items,128,&n));CHECK(n==6);
    CHECK(close_to(items[0].world.position.x,0.8f) && close_to(items[0].world.position.y,0.1066667f));
    CHECK(close_to(items[0].world.scale.x,1.6666667f) && close_to(items[0].tint.w,0.3333333f));
    CHECK(items[4].world.position.x==0 && items[4].entity_id==1);
    OK(henka_particle2d_sample(&c,&source,15,items,128,&n));CHECK(n==4);
    OK(henka_particle2d_sample(&c,&source,23,items,128,&n));CHECK(n==0);
    c.duration_ticks=0;c.velocity_max.x=9;c.spin_max=2;c.additive=true;
    OK(henka_particle2d_sample(&c,&source,UINT64_MAX,items,128,&n));
    OK(henka_particle2d_sample(&c,&source,UINT64_MAX,again,128,&m));
    CHECK(n==6 && m==n && items[0].world.position.x==again[0].world.position.x);
    CHECK(items[0].world.position.x!=items[1].world.position.x && items[0].material_key==HENKA_SPRITE2D_MATERIAL_ADDITIVE);
    source.world.position.x=999999;
    CHECK(henka_particle2d_validate_source(&c,&source,&m)==HENKA_ERROR_NUMERIC_RANGE);
    source.world.position.x=0;
    again[0].entity_id=99;
    CHECK(henka_particle2d_sample(&c,&source,UINT64_MAX,again,1,&m)==HENKA_ERROR_LIMIT && m==6 && again[0].entity_id==99);
    henka_particle2d_config trail=c;
    trail.delay_ticks=0;trail.interval_ticks=1;trail.burst_count=1;trail.lifetime_ticks=3;
    trail.duration_ticks=0;trail.velocity_min=trail.velocity_max=(henka_vec2){0,0};
    trail.acceleration=(henka_vec2){0,0};
    henka_particle2d_birth_origin history[3]={{3,{30,0},true},{1,{10,0},true},{2,{20,0},true}};
    source.world.position.x=30;
    OK(henka_particle2d_sample_history(&trail,&source,4,history,3,items,128,&n));
    CHECK(n==3 && items[0].world.position.x==10 && items[1].world.position.x==20 && items[2].world.position.x==30);
    history[1].valid=false;again[0].entity_id=99;
    CHECK(henka_particle2d_sample_history(&trail,&source,4,history,3,again,128,&m)==HENKA_ERROR_INVALID_STATE &&
        again[0].entity_id==99);
    source.world.position.x=0;
    c.burst_count=128;
    CHECK(henka_particle2d_validate(&c,&m)==HENKA_ERROR_LIMIT);
    c.burst_count=2;c.start_scale=NAN;
    CHECK(henka_particle2d_validate(&c,&m)==HENKA_ERROR_INVALID_ARGUMENT);
    return 0;
}

static int test_lighting(void)
{
    henka_light2d_frame f={0};
    f.ambient=(henka_vec3){0.1f,0.2f,0.3f};f.minimum_layer=0;f.maximum_layer=5;
    f.point_count=1;f.points[0]=(henka_light2d_point){{0,0},4,2,{1,0.5f,0},0,2,1};
    f.occluder_count=1;f.occluders[0]=(henka_light2d_occluder){{0.5f,-0.25f},{1,0.25f},1};
    henka_vec3 value;
    OK(henka_light2d_evaluate(&f,(henka_vec2){-2,0},1,&value));
    CHECK(close_to(value.x,0.6f) && close_to(value.y,0.45f) && close_to(value.z,0.3f));
    OK(henka_light2d_evaluate(&f,(henka_vec2){2,0},1,&value));
    CHECK(close_to(value.x,0.1f) && close_to(value.y,0.2f));
    OK(henka_light2d_evaluate(&f,(henka_vec2){0.5f,0},1,&value));
    CHECK(value.x>1.6f); /* Endpoint touch is not an occlusion. */
    f.occluders[0].mask=UINT32_C(0x80000000);
    OK(henka_light2d_evaluate(&f,(henka_vec2){2,0},1,&value));CHECK(close_to(value.x,0.6f));
    f.points[0].shadow_mask=UINT32_C(0x80000000);
    OK(henka_light2d_evaluate(&f,(henka_vec2){2,0},1,&value));CHECK(close_to(value.x,0.1f));
    f.soft_radius[0]=2.0f;
    OK(henka_light2d_evaluate(&f,(henka_vec2){2,0},1,&value));
    CHECK(value.x>0.1f && value.x<0.6f);
    f.soft_radius[0]=5.0f;
    CHECK(henka_light2d_validate(&f)==HENKA_ERROR_INVALID_ARGUMENT);
    f.soft_radius[0]=0;
    OK(henka_light2d_evaluate(&f,(henka_vec2){-2,0},3,&value));CHECK(close_to(value.x,0.1f));
    OK(henka_light2d_evaluate(&f,(henka_vec2){-2,0},6,&value));CHECK(value.x==1 && value.y==1 && value.z==1);
    f.points[0].radius=0;
    CHECK(henka_light2d_evaluate(&f,(henka_vec2){0,0},0,&value)==HENKA_ERROR_INVALID_ARGUMENT && value.x==1);
    return 0;
}

static int test_repeat(void)
{
    henka_camera view=camera();
    const henka_camera2d_viewport viewport={800,600};
    OK(henka_camera2d_configure(&view,viewport,(henka_vec2){0,0},3));
    henka_sprite2d_item source={0},copies[32],prior;
    source.world=henka_transform_identity();
    source.region=(henka_sprite2d_region){16,16,0,0,16,16,16,{0.5f,0.5f},false,false,false};
    source.tint=(henka_vec4){1,1,1,1};source.entity_id=3;source.texture_key=1;source.visible=true;
    size_t n=0;
    OK(henka_sprite2d_repeat(&view,&source,true,true,NULL,0,&n));
    CHECK(n==24U);
    copies[0]=source;prior=copies[0];
    CHECK(henka_sprite2d_repeat(&view,&source,true,true,copies,23,&n)==HENKA_ERROR_LIMIT &&
        n==24U && copies[0].entity_id==prior.entity_id && copies[0].world.position.x==0);
    OK(henka_sprite2d_repeat(&view,&source,true,true,copies,32,&n));
    CHECK(n==24U && copies[0].world.position.x==-2 && copies[0].world.position.y==-2 &&
        copies[n-1].world.position.x==2 && copies[n-1].world.position.y==2);
    for (size_t i=0;i<n;++i)
    {
        CHECK(copies[i].entity_id==source.entity_id && copies[i].texture_key==source.texture_key);
        CHECK(copies[i].world.position.x!=0 || copies[i].world.position.y!=0);
    }
    view.position.x=100.25f;view.position.y=0;
    OK(henka_sprite2d_repeat(&view,&source,true,false,copies,32,&n));
    CHECK(n==5U && copies[0].world.position.x==98 && copies[n-1].world.position.x==102);
    view.position.y=20;
    OK(henka_sprite2d_repeat(&view,&source,true,false,copies,32,&n));CHECK(!n);
    view.position.y=0;view.orthographic_height=100;
    CHECK(henka_sprite2d_repeat(&view,&source,true,true,NULL,0,&n)==HENKA_ERROR_LIMIT &&
        n>HENKA_SPRITE2D_MAX_REPEAT_COPIES);
    source.visible=false;
    OK(henka_sprite2d_repeat(&view,&source,true,true,NULL,0,&n));CHECK(!n);
    return 0;
}

static int test_camera_profile(void)
{
    henka_camera original=camera(),continuous,view,prior;
    const henka_camera2d_viewport viewport={800,600};
    OK(henka_camera2d_configure(&original,viewport,(henka_vec2){0,0},12));
    const henka_camera2d_profile p={{{0,0},0,4},true,true,{{-20,-20},{20,20}},32,2};
    OK(henka_camera2d_apply_profile(&original,viewport,&p,true,(henka_vec2){0.01f,0},(henka_vec2){0,0},0.016f,&continuous,&view));
    CHECK(continuous.position.x>0 && view.position.x==0);
    for (unsigned i=0;i<120;++i)
        OK(henka_camera2d_apply_profile(&continuous,viewport,&p,true,(henka_vec2){0.1f,0},(henka_vec2){0,0},0.016f,&continuous,&view));
    CHECK(continuous.position.x>0.09f && view.position.x>0.08f);
    OK(henka_camera2d_apply_profile(&continuous,viewport,&p,true,(henka_vec2){1000,1000},(henka_vec2){0,0},1,&continuous,&view));
    CHECK(view.position.x<=13.751f && view.position.y<=15.313f);
    henka_vec2 screen;
    OK(henka_camera2d_world_to_screen(&view,viewport,(henka_vec2){0,0},&screen));
    CHECK(close_to(screen.x,roundf(screen.x)) && close_to(screen.y,roundf(screen.y)));
    /* The clamped midpoint lies on the pixel grid at seven pixels/unit.
     * The float lens cannot represent 600/7 exactly. */
    henka_camera2d_profile small=p;
    small.pixels_per_unit=7.0f;
    small.integer_zoom=1U;
    small.bounds=(henka_camera2d_bounds){{0,0},{2,2}};
    OK(henka_camera2d_apply_profile(&original,viewport,&small,false,
        (henka_vec2){0,0},(henka_vec2){0,0},0,&continuous,&view));
    CHECK(view.position.x==1.0f && view.position.y==1.0f);
    OK(henka_camera2d_world_to_screen(&view,viewport,(henka_vec2){0,0},&screen));
    CHECK(screen.x==393.0f && screen.y==307.0f);
    prior=view;
    const henka_camera2d_viewport odd={801,601};
    CHECK(henka_camera2d_apply_profile(&original,odd,&small,false,
        (henka_vec2){0,0},(henka_vec2){0,0},0,&continuous,&view)==HENKA_ERROR_NUMERIC_RANGE);
    CHECK(view.position.x==prior.position.x && view.position.y==prior.position.y);
    small.bounds=(henka_camera2d_bounds){{0,0},{1,1}};
    OK(henka_camera2d_apply_profile(&original,odd,&small,false,
        (henka_vec2){0,0},(henka_vec2){0,0},0,&continuous,&view));
    CHECK(view.position.x==0.5f && view.position.y==0.5f);
    prior=view;
    henka_camera2d_profile impossible=p;
    impossible.bounds=(henka_camera2d_bounds){{0.001f,0.001f},{0.001f,0.001f}};
    CHECK(henka_camera2d_apply_profile(&continuous,viewport,&impossible,false,(henka_vec2){0,0},(henka_vec2){0,0},0,&original,&view)==HENKA_ERROR_NUMERIC_RANGE);
    CHECK(view.position.x==prior.position.x && original.position.x==0);
    return 0;
}

static int test_camera(void)
{
    henka_camera c = camera(), saved, split;
    henka_camera2d_viewport v = {801, 601};
    henka_vec2 p, world, anchor = {135.5f, 300.5f};
    henka_camera2d_bounds bounds = {{-5,-5},{5,5}};
    henka_camera2d_follow f = {{2,2}, 0.5f, 4.0f};
    OK(henka_camera2d_configure(&c,v,(henka_vec2){1e-9f,-1e-9f},1000000.0f));
    saved=c;
    OK(henka_camera2d_zoom_at(&c,v,(henka_vec2){0,0},0.5f,1.0f,1000000.0f));
    CHECK(c.position.x==saved.position.x && c.position.y==saved.position.y);
    OK(henka_camera2d_configure(&c, v, (henka_vec2){3,-2}, 12));
    OK(henka_camera2d_world_to_screen(&c, v, (henka_vec2){3,-2}, &p));
    CHECK(close_to(p.x,400.5f) && close_to(p.y,300.5f));
    for (int y = -10; y <= 10; ++y)
        for (int x = -10; x <= 10; ++x)
        {
            OK(henka_camera2d_world_to_screen(&c,v,(henka_vec2){(float)x,(float)y},&p));
            OK(henka_camera2d_screen_to_world(&c,v,p,&world));
            CHECK(close_to(world.x,(float)x) && close_to(world.y,(float)y));
        }
    OK(henka_camera2d_screen_to_world(&c,v,anchor,&world));
    OK(henka_camera2d_zoom_at(&c,v,anchor,2,1,30));
    OK(henka_camera2d_world_to_screen(&c,v,world,&p));
    CHECK(close_to(p.x,anchor.x) && close_to(p.y,anchor.y) && c.orthographic_height == 6);
    OK(henka_camera2d_pan(&c,v,(henka_vec2){20,-30}));
    OK(henka_camera2d_world_to_screen(&c,v,world,&p));
    CHECK(close_to(p.x,anchor.x+20) && close_to(p.y,anchor.y-30));
    for (int size = 600; size <= 601; ++size)
    {
        v = (henka_camera2d_viewport){size+200,size};
        OK(henka_camera2d_resize(&c,v));
        OK(henka_camera2d_pixel_align(&c,v,32,3));
        OK(henka_camera2d_world_to_screen(&c,v,(henka_vec2){0,0},&p));
        CHECK(close_to(p.x,roundf(p.x)) && close_to(p.y,roundf(p.y)));
        OK(henka_camera2d_world_to_screen(&c,v,(henka_vec2){1.0f/32.0f,0},&world));
        CHECK(close_to(world.x-p.x,3));
    }
    OK(henka_camera2d_configure(&c,v,(henka_vec2){100,100},20));
    OK(henka_camera2d_clamp(&c,v,bounds));
    CHECK(c.position.x == 0 && c.position.y == 0);
    OK(henka_camera2d_configure(&c,v,(henka_vec2){0,0},4));
    OK(henka_camera2d_follow_target(&c,v,(henka_vec2){0.5f,0.5f},(henka_vec2){0,0},f,1,NULL));
    CHECK(c.position.x == 0 && c.position.y == 0);
    split = c;
    OK(henka_camera2d_follow_target(&c,v,(henka_vec2){3,0},(henka_vec2){2,0},f,1,NULL));
    for (int i = 0; i < 10; ++i)
        OK(henka_camera2d_follow_target(&split,v,(henka_vec2){3,0},(henka_vec2){2,0},f,0.1f,NULL));
    CHECK(close_to(c.position.x,split.position.x) && c.position.x > 2.9f);
    OK(henka_camera2d_follow_target(&c,v,(henka_vec2){50,0},(henka_vec2){0,0},f,1,&bounds));
    CHECK(close_to(c.position.x,5.0f-2.0f*(float)v.width/(float)v.height));
    memcpy(&saved,&c,sizeof(c));
    CHECK(henka_camera2d_zoom_at(&c,v,anchor,0,1,30) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved,&c,sizeof(c)) == 0);
    CHECK(henka_camera2d_follow_target(&c,v,(henka_vec2){0,0},(henka_vec2){0,0},f,NAN,NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved,&c,sizeof(c)) == 0);
    CHECK(henka_camera2d_resize(&c,(henka_camera2d_viewport){0,600}) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved,&c,sizeof(c)) == 0);
    OK(henka_camera2d_parallax((henka_vec2){10,-8},(henka_vec2){0.5f,1.25f},&p));
    CHECK(p.x == 5 && p.y == 2);
    return 0;
}
static int test_animation(void)
{
    henka_sprite2d_frame frames[3] = {{10,2},{20,3},{30,4}};
    henka_sprite2d_sample s, saved;
    const uint64_t loop[] = {10,10,20,20,20,30,30,30,30};
    const uint64_t ping[] = {10,10,20,20,20,30,30,30,30,20,20,20};
    for (uint64_t tick = 0; tick < 1000; ++tick)
    {
        OK(henka_sprite2d_sample_clip(frames,3,HENKA_SPRITE2D_LOOP,tick,&s));
        CHECK(s.region_id == loop[tick%9] && !s.finished && !s.reverse);
        OK(henka_sprite2d_sample_clip(frames,3,HENKA_SPRITE2D_PING_PONG,tick,&s));
        CHECK(s.region_id == ping[tick%12] && s.reverse == (tick%12 >= 9));
        CHECK(s.elapsed_ticks < frames[s.frame_index].duration_ticks);
    }
    OK(henka_sprite2d_sample_clip(frames,3,HENKA_SPRITE2D_ONCE,UINT64_MAX,&s));
    CHECK(s.finished && s.region_id == 30 && s.elapsed_ticks == 3);
    OK(henka_sprite2d_sample_clip(frames,1,HENKA_SPRITE2D_PING_PONG,UINT64_MAX,&s));
    CHECK(s.region_id == 10 && s.elapsed_ticks == 1 && !s.reverse);
    OK(henka_sprite2d_sample_clip(frames,2,HENKA_SPRITE2D_PING_PONG,5,&s));
    CHECK(s.region_id == 10 && !s.reverse);
    memcpy(&saved,&s,sizeof(s));
    frames[2].duration_ticks = 0;
    CHECK(henka_sprite2d_sample_clip(frames,3,HENKA_SPRITE2D_LOOP,0,&s) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&saved,&s,sizeof(s)) == 0);
    frames[2].duration_ticks = UINT32_MAX;
    OK(henka_sprite2d_sample_clip(frames,3,HENKA_SPRITE2D_PING_PONG,UINT64_MAX,&s));
    CHECK(s.elapsed_ticks < frames[s.frame_index].duration_ticks);
    return 0;
}

static int test_animation_events(void)
{
    const henka_sprite2d_frame frames[] = {{10,2},{20,3},{30,4}};
    const henka_sprite2d_frame one[] = {{10,1}};
    const henka_sprite2d_frame invalid[] = {{10,0}};
    henka_sprite2d_event events[64], saved[64], partition[64];
    uint64_t n, m;
    OK(henka_sprite2d_clip_events(frames,3,HENKA_SPRITE2D_PING_PONG,0,12,events,64,&n));
    CHECK(n == 4 && events[0].tick == 2 && events[0].region_id == 20 &&
        events[1].tick == 5 && events[1].region_id == 30 &&
        events[2].tick == 9 && events[2].reverse && events[2].frame_index == 1 &&
        events[3].tick == 12 && events[3].region_id == 10 && !events[3].reverse);
    OK(henka_sprite2d_clip_events(frames,3,HENKA_SPRITE2D_ONCE,0,UINT64_MAX,events,64,&n));
    CHECK(n == 3 && events[2].tick == 9 && events[2].finished && events[2].region_id == 30);
    OK(henka_sprite2d_clip_events(frames,3,HENKA_SPRITE2D_ONCE,9,UINT64_MAX,events,64,&n));
    CHECK(n == 0);
    memset(events,0xa5,sizeof(events));
    memcpy(saved,events,sizeof(events));
    CHECK(henka_sprite2d_clip_events(frames,3,HENKA_SPRITE2D_LOOP,0,9,events,2,&n) == HENKA_ERROR_LIMIT);
    CHECK(n == 3 && memcmp(events,saved,sizeof(events)) == 0);
    CHECK(henka_sprite2d_clip_events(invalid,1,HENKA_SPRITE2D_LOOP,0,9,events,64,&n) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(n == 3 && memcmp(events,saved,sizeof(events)) == 0);
    CHECK(henka_sprite2d_clip_events(frames,3,HENKA_SPRITE2D_LOOP,9,0,events,64,&n) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(n == 3 && memcmp(events,saved,sizeof(events)) == 0);
    OK(henka_sprite2d_clip_events(one,1,HENKA_SPRITE2D_LOOP,0,UINT64_MAX,NULL,0,&n));
    CHECK(n == UINT64_MAX);
    CHECK(henka_sprite2d_clip_events(one,1,HENKA_SPRITE2D_LOOP,0,UINT64_MAX,events,64,&n) == HENKA_ERROR_LIMIT);
    CHECK(n == UINT64_MAX && memcmp(events,saved,sizeof(events)) == 0);
    OK(henka_sprite2d_clip_events(one,1,HENKA_SPRITE2D_LOOP,UINT64_MAX-2U,UINT64_MAX,events,64,&n));
    CHECK(n == 2 && events[0].tick == UINT64_MAX-1U && events[1].tick == UINT64_MAX);
    /* Independent tick-by-tick oracle, including one and two-frame ping
     * pong, exact boundaries, partial intervals and one-shot completion. */
    for (int mode=0; mode<=2; ++mode)
        for (size_t count=1; count<=3; ++count)
            for (uint64_t start=0; start<20; ++start)
                for (uint64_t stop=start; stop<40; ++stop)
                {
                    uint64_t expected = 0;
                    henka_sprite2d_sample before, after;
                    henka_sprite2d_playback playback = (henka_sprite2d_playback)mode;
                    OK(henka_sprite2d_clip_events(frames,count,playback,start,stop,events,64,&n));
                    OK(henka_sprite2d_clip_events(frames,count,playback,start,stop,NULL,0,&m));
                    CHECK(n == m);
                    OK(henka_sprite2d_sample_clip(frames,count,playback,start,&before));
                    for (uint64_t tick=start+1U; tick<=stop; ++tick)
                    {
                        OK(henka_sprite2d_sample_clip(frames,count,playback,tick,&after));
                        if ((!after.finished && after.elapsed_ticks == 0U) ||
                            (after.finished && !before.finished))
                        {
                            CHECK(expected < n && events[expected].tick == tick &&
                                events[expected].region_id == after.region_id &&
                                events[expected].frame_index == after.frame_index &&
                                events[expected].reverse == after.reverse &&
                                events[expected].finished == after.finished);
                            ++expected;
                        }
                        before = after;
                    }
                    CHECK(expected == n);
                    {
                        uint64_t left, right, middle = start + (stop-start)/2U;
                        OK(henka_sprite2d_clip_events(frames,count,playback,start,middle,partition,64,&left));
                        OK(henka_sprite2d_clip_events(frames,count,playback,middle,stop,partition+(size_t)left,64-(size_t)left,&right));
                        CHECK(left + right == n);
                        for (size_t i=0;i<(size_t)n;++i)
                            CHECK(events[i].tick == partition[i].tick &&
                                events[i].frame_index == partition[i].frame_index &&
                                events[i].region_id == partition[i].region_id &&
                                events[i].reverse == partition[i].reverse &&
                                events[i].finished == partition[i].finished);
                    }
                }
    return 0;
}

static int test_animation_graph(void)
{
    const henka_sprite2d_frame idle[] = {{10,2},{11,2}};
    const henka_sprite2d_frame walk[] = {{20,1},{21,1}};
    const henka_sprite2d_frame attack[] = {{30,2},{31,2}};
    const henka_animation2d_state_def states[] = {
        {1,idle,2,HENKA_SPRITE2D_LOOP},{2,walk,2,HENKA_SPRITE2D_LOOP},
        {3,attack,2,HENKA_SPRITE2D_ONCE}};
    const henka_animation2d_transition transitions[] = {
        {1,2,0,1,0,5,false},{1,3,0,2,0,10,false},{1,2,0,2,0,10,false},
        {2,1,2,0,1,0,false},{3,1,0,0,0,0,true}};
    const henka_animation2d_graph graph = {states,3,transitions,5};
    henka_animation2d_state state, next, saved_state;
    henka_animation2d_step_result step, saved_step;
    henka_sprite2d_sample sample;
    henka_sprite2d_event events[8], saved_events[8];
    uint64_t n;
    OK(henka_animation2d_start(&graph,1,&state,&sample));
    CHECK(state.state_id == 1 && state.elapsed_ticks == 0 && sample.region_id == 10);
    OK(henka_animation2d_step(&graph,&state,3,2,events,8,&n,&next,&step));
    CHECK(step.transitioned && step.previous_id == 1 && step.current_id == 3 &&
        step.entry.region_id == 30 && step.sample.region_id == 31 && n == 1 &&
        events[0].tick == 2 && next.elapsed_ticks == 2);
    state = next;
    OK(henka_animation2d_step(&graph,&state,0,2,events,8,&n,&next,&step));
    CHECK(!step.transitioned && step.sample.finished && n == 1 && events[0].finished);
    state = next;
    OK(henka_animation2d_step(&graph,&state,0,1,events,8,&n,&next,&step));
    CHECK(step.transitioned && next.state_id == 1 && next.elapsed_ticks == 1 && n == 0);
    state = next;
    OK(henka_animation2d_step(&graph,&state,1,1,events,8,&n,&next,&step));
    CHECK(step.transitioned && next.state_id == 2 && n == 1);
    state = next;
    OK(henka_animation2d_step(&graph,&state,0,1,events,8,&n,&next,&step));
    CHECK(!step.transitioned && next.elapsed_ticks == 2);
    state = next;
    OK(henka_animation2d_step(&graph,&state,1,1,events,8,&n,&next,&step));
    CHECK(!step.transitioned && next.state_id == 2);
    state = next;
    OK(henka_animation2d_step(&graph,&state,0,1,events,8,&n,&next,&step));
    CHECK(step.transitioned && next.state_id == 1);
    state = next;
    memcpy(&saved_state,&next,sizeof(next));
    memcpy(&saved_step,&step,sizeof(step));
    memset(events,0xa5,sizeof(events)); memcpy(saved_events,events,sizeof(events));
    CHECK(henka_animation2d_step(&graph,&state,0,8,events,1,&n,&next,&step) == HENKA_ERROR_LIMIT);
    CHECK(n == 4 && memcmp(&next,&saved_state,sizeof(next)) == 0 &&
        memcmp(&step,&saved_step,sizeof(step)) == 0 && memcmp(events,saved_events,sizeof(events)) == 0);
    OK(henka_animation2d_step(&graph,&state,0,8,NULL,0,&n,&next,&step));
    CHECK(n == 4 && next.state_id == 1 && next.elapsed_ticks == 9);
    {
        const henka_animation2d_transition bad[] = {{1,99,0,0,0,0,false}};
        const henka_animation2d_graph invalid = {states,3,bad,1};
        CHECK(henka_animation2d_step(&invalid,&state,0,1,events,8,&n,&next,&step) == HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(n == 4 && next.elapsed_ticks == 9 && memcmp(events,saved_events,sizeof(events)) == 0);
    }
    {
        const henka_animation2d_state overflow = {1,UINT64_MAX};
        CHECK(henka_animation2d_step(&graph,&overflow,0,1,events,8,&n,&next,&step) == HENKA_ERROR_NUMERIC_RANGE);
        CHECK(n == 4 && next.elapsed_ticks == 9);
    }
    return 0;
}
static henka_sprite2d_item item(uint64_t id, uint64_t texture, int32_t layer, int32_t order, float x, float depth)
{
    henka_sprite2d_item result = {0};
    henka_scene2d_transform planar = {{x,0},0,{1,1},depth};
    (void)henka_scene2d_transform_encode(&planar,&result.world);
    result.region = (henka_sprite2d_region){64,64,0,0,16,16,16,{0.5f,0.5f},false,false,false};
    result.tint = (henka_vec4){1,1,1,1}; result.entity_id = id; result.texture_key = texture;
    result.layer = layer; result.order = order; result.visible = true;
    return result;
}
static int test_batches(void)
{
    henka_camera c = camera();
    henka_camera2d_viewport v = {800,600};
    henka_sprite2d_item items[8]; henka_sprite2d_draw draws[8]; henka_sprite2d_batch batches[8];
    size_t n = 99, b = 99;
    OK(henka_camera2d_configure(&c,v,(henka_vec2){0,0},6));
    items[0] = item(5,1,1,0,0,0); items[1] = item(3,2,0,1,0,0);
    items[2] = item(1,1,0,0,0,0); items[3] = item(2,1,0,0,0,1);
    items[4] = item(4,2,0,2,100,0); items[5] = item(6,2,0,2,0,11);
    items[6] = item(7,2,0,2,0,0); items[6].visible = false;
    items[7] = item(8,2,0,2,0,0); items[7].tint.w = 0;
    OK(henka_sprite2d_prepare(&c,v,items,8,draws,batches,8,&n,&b));
    CHECK(n == 4 && b == 3);
    CHECK(draws[0].entity_id == 1 && draws[1].entity_id == 2 && draws[2].entity_id == 3 && draws[3].entity_id == 5);
    CHECK(batches[0].count == 2 && batches[1].first == 2 && batches[2].first == 3);
    CHECK(close_to(draws[0].vertices[0].position.x,-0.5f) && close_to(draws[0].vertices[0].position.y,-0.5f));
    items[3].material_key = 44;
    OK(henka_sprite2d_prepare(&c,v,items,8,draws,batches,8,&n,&b)); CHECK(b == 4);
    items[7].tint.x = NAN;
    CHECK(henka_sprite2d_prepare(&c,v,items,8,draws,batches,8,&n,&b) == HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(n == 4 && b == 4 && draws[0].entity_id == 1);
    OK(henka_sprite2d_prepare(&c,v,NULL,0,NULL,NULL,0,&n,&b)); CHECK(n == 0 && b == 0);
    {
        const size_t count = HENKA_SPRITE2D_MAX_DRAWS;
        henka_sprite2d_item* many = calloc(count,sizeof(*many));
        henka_sprite2d_draw* output = calloc(count,sizeof(*output));
        henka_sprite2d_batch* groups = calloc(count,sizeof(*groups));
        bool passed = many != NULL && output != NULL && groups != NULL;
        if (passed)
        {
            for (size_t i = 0; i < count; ++i) many[i] = item(count-i,1,0,0,0,0);
            passed = henka_sprite2d_prepare(&c,v,many,count,output,groups,count,&n,&b) == HENKA_SUCCESS && n == count && b == 1;
            for (size_t i = 0; passed && i < count; ++i) passed = output[i].entity_id == i+1;
            size_t hit=SIZE_MAX;
            if (passed) passed=henka_sprite2d_pick(&c,v,(henka_vec2){400,300},output,n,&hit)==HENKA_SUCCESS && hit==n-1U;
        }
        free(groups); free(output); free(many);
        CHECK(passed);
    }
    return 0;
}
static int test_picking(void)
{
    henka_camera c=camera();
    const henka_camera2d_viewport v={800,600};
    henka_sprite2d_item items[3]={item(9,1,1,0,0,0),item(2,1,0,0,0,0),item(10,1,2,0,0,0)};
    henka_sprite2d_draw draws[3];
    henka_sprite2d_batch batches[3];
    size_t n=0U,b=0U,hit=77U;
    const henka_scene2d_transform rotated={{0,0},0.785398163f,{1,1},0};
    OK(henka_camera2d_configure(&c,v,(henka_vec2){0,0},6));
    OK(henka_scene2d_transform_encode(&rotated,&items[0].world));
    items[2].visible=false;
    OK(henka_sprite2d_prepare(&c,v,items,3,draws,batches,3,&n,&b));
    CHECK(n==2U && draws[0].entity_id==2U && draws[1].entity_id==9U);
    OK(henka_sprite2d_pick(&c,v,(henka_vec2){400,300},draws,n,&hit));
    CHECK(hit==1U && draws[hit].source_index==0U);
    OK(henka_sprite2d_pick(&c,v,(henka_vec2){448,252},draws,n,&hit));
    CHECK(hit==0U && draws[hit].source_index==1U);
    OK(henka_sprite2d_pick(&c,v,(henka_vec2){600,300},draws,n,&hit));
    CHECK(hit==SIZE_MAX);
    OK(henka_sprite2d_pick(&c,v,(henka_vec2){800,300},draws,n,&hit));
    CHECK(hit==SIZE_MAX);
    OK(henka_sprite2d_pick(&c,v,(henka_vec2){400,300},NULL,0,&hit));
    CHECK(hit==SIZE_MAX);
    for (size_t i=0U;i<4U;++i) draws[1].vertices[i].position=(henka_vec3){0,0,0};
    OK(henka_sprite2d_pick(&c,v,(henka_vec2){400,300},draws,n,&hit));
    CHECK(hit==0U);
    draws[1].vertices[3].position.x=NAN;
    hit=77U;
    CHECK(henka_sprite2d_pick(&c,v,(henka_vec2){400,300},draws,n,&hit)==HENKA_ERROR_INVALID_ARGUMENT && hit==77U);
    CHECK(henka_sprite2d_pick(&c,v,(henka_vec2){NAN,300},draws,1,&hit)==HENKA_ERROR_INVALID_ARGUMENT && hit==77U);
    CHECK(henka_sprite2d_pick(&c,v,(henka_vec2){400,300},draws,HENKA_SPRITE2D_MAX_DRAWS+1U,&hit)==HENKA_ERROR_INVALID_ARGUMENT && hit==77U);
    CHECK(henka_sprite2d_pick(&c,(henka_camera2d_viewport){0,600},(henka_vec2){400,300},draws,1,&hit)==HENKA_ERROR_INVALID_ARGUMENT && hit==77U);
    return 0;
}
int main(void)
{
    if (test_camera_effect()!=0 || test_camera_profile()!=0 || test_repeat()!=0 || test_lighting()!=0 || test_particles()!=0) return 1;
    if (test_camera() || test_animation() || test_animation_events() || test_animation_graph() || test_batches() || test_picking()) return 1;
    puts("2D camera, animation, geometric picking and 65536-item render preparation passed");
    return 0;
}
