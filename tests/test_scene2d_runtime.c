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
static int test_camera(void)
{
    henka_camera c = camera(), saved, split;
    henka_camera2d_viewport v = {801, 601};
    henka_vec2 p, world, anchor = {135.5f, 300.5f};
    henka_camera2d_bounds bounds = {{-5,-5},{5,5}};
    henka_camera2d_follow f = {{2,2}, 0.5f, 4.0f};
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
        }
        free(groups); free(output); free(many);
        CHECK(passed);
    }
    return 0;
}
int main(void)
{
    if (test_camera() || test_animation() || test_batches()) return 1;
    puts("2D camera, animation and 65536-item render preparation passed");
    return 0;
}
