#include "test_suite.h"
#include "../examples/sandbox3d/uv_paint.h"
#include "../examples/sandbox3d/sculpt_capture.h"
#include "../examples/sandbox3d/uv_drag.h"
#include "../examples/sandbox3d/uv_transform_fields.h"

#include <stdint.h>

#include <henka/authoring_mesh.h>

#include "../examples/sandbox3d/modeling_selection.h"

static void test_uv_drag(void)
{
    const henka_ui_interaction_state press={.pressed=true,.active=true,.held=true};
    const henka_ui_interaction_state hold={.held=true,.active=true};
    const henka_ui_interaction_state release={.released=true,.active=true};
    const sandbox3d_uv_drag start={.frame=10,.owner=4,.revision=5,.selected=1,.hit=9,.corner=3,
        .rect={0,0,160,160},.start={20,80}};
    sandbox3d_uv_drag drag={0}, now=start;
    henka_vec2 delta;
    for (unsigned int mode=0;mode<4;++mode)
    {
        now=start;
        now.mode=mode<3?mode:0;
        now.island=mode==3;
        HENKA_TEST_ASSERT(sandbox3d_uv_drag_step(&drag,now,press,true,&delta)==SANDBOX3D_UV_IDLE);
        ++now.frame;
        now.start=(henka_vec2){60,60};
        now.hit=HENKA_AUTHORING_INVALID_ID;
        HENKA_TEST_ASSERT(sandbox3d_uv_drag_step(&drag,now,hold,true,&delta)==SANDBOX3D_UV_GUIDE);
        HENKA_TEST_ASSERT(delta.x==0.25f && delta.y==0.125f);
        ++now.frame;
        now.start.y=120;
        HENKA_TEST_ASSERT(sandbox3d_uv_drag_step(&drag,now,release,true,&delta)==SANDBOX3D_UV_MOVE);
        HENKA_TEST_ASSERT(delta.x==0.25f && delta.y==-0.25f);
        HENKA_TEST_ASSERT(!drag.captured && drag.hit==9 && drag.corner==3);
        HENKA_TEST_ASSERT(sandbox3d_uv_drag_step(&drag,now,release,true,&delta)==SANDBOX3D_UV_IDLE);
    }
    for (size_t i=0;i<10;++i)
    {
        now=start;
        HENKA_TEST_ASSERT(sandbox3d_uv_drag_step(&drag,now,press,true,&delta)==SANDBOX3D_UV_IDLE);
        ++now.frame;
        now.start.x+=20;
        if (i==0) ++now.frame;
        if (i==1) ++now.owner;
        if (i==2) ++now.revision;
        if (i==3) ++now.mode;
        if (i==4) now.rect.y+=10;
        if (i==5) now.split=true;
        if (i==6) now.island=true;
        if (i==7) ++now.selected;
        if (i==8) now.start.x=NAN;
        HENKA_TEST_ASSERT(sandbox3d_uv_drag_step(&drag,now,release,i!=9,&delta)==SANDBOX3D_UV_IDLE);
        HENKA_TEST_ASSERT(!drag.captured);
    }
    now=start;
    HENKA_TEST_ASSERT(sandbox3d_uv_drag_step(&drag,now,press,true,&delta)==SANDBOX3D_UV_IDLE);
    ++now.frame;
    now.start.x+=1;
    HENKA_TEST_ASSERT(sandbox3d_uv_drag_step(&drag,now,release,true,&delta)==SANDBOX3D_UV_PICK);
}

static void test_numeric_uv_fields(void)
{
    sandbox3d_uv_transform_fields fields = {"-2","0.5","450","-3","4","0.125","-0.25"};
    sandbox3d_uv_transform_values v;
    HENKA_TEST_ASSERT(sandbox3d_uv_transform_parse(&fields, &v));
    HENKA_TEST_ASSERT(v.scale.x == -2 && v.scale.y == 0.5f);
    HENKA_TEST_ASSERT(v.pivot.x == -3 && v.pivot.y == 4);
    HENKA_TEST_ASSERT(v.offset.x == 0.125f && v.offset.y == -0.25f);
    HENKA_TEST_ASSERT(v.radians == 1.5707963267948966f);
    fields = (sandbox3d_uv_transform_fields){"1","1","360","0","0","0","0"};
    HENKA_TEST_ASSERT(!sandbox3d_uv_transform_parse(&fields, &v));
    fields = (sandbox3d_uv_transform_fields){"0","1","30","0","0","0","0"};
    HENKA_TEST_ASSERT(!sandbox3d_uv_transform_parse(&fields, &v));
    fields = (sandbox3d_uv_transform_fields){"1","1","30","nan","0","0","0"};
    HENKA_TEST_ASSERT(!sandbox3d_uv_transform_parse(&fields, &v));
    fields = (sandbox3d_uv_transform_fields){"1","1","30x","0","0","0","0"};
    HENKA_TEST_ASSERT(!sandbox3d_uv_transform_parse(&fields, &v));
    HENKA_TEST_ASSERT(v.scale.x == -2 && v.pivot.y == 4);
}

static void test_paint_octants(void)
{
    /* A 3:1 slope has no midpoint ties. Check every texel against nearest
       integer interpolation, independently of the incremental rasterizer. */
    for (int axis = 0; axis < 2; ++axis)
    for (int sx = -1; sx <= 1; sx += 2)
    for (int sy = -1; sy <= 1; sy += 2)
    {
        sandbox3d_tile actual = {0}, expected = {0};
        const int x = sx > 0 ? 0 : 63;
        const int y = sy > 0 ? 0 : 63;
        const int u = x + sx * (axis ? 21 : 63);
        const int v = y + sy * (axis ? 63 : 21);
        for (int i = 0; i <= 63; ++i)
        {
            const int j = (i + 1) / 3;
            expected.pixel[y + sy * (axis ? i : j)][x + sx * (axis ? j : i)] = 9;
        }
        HENKA_TEST_ASSERT(sandbox3d_paint_line(&actual, x, y, u, v, 9));
        HENKA_TEST_ASSERT(!sandbox3d_paint_line(&actual, x, y, u, -1, 0));
        HENKA_TEST_ASSERT(memcmp(&actual, &expected, sizeof(actual)) == 0);
        HENKA_TEST_ASSERT(sandbox3d_paint_line(&actual, u, v, x, y, 0));
        memset(&expected, 0, sizeof(expected));
        HENKA_TEST_ASSERT(memcmp(&actual, &expected, sizeof(actual)) == 0);
    }
}

void henka_test_sandbox3d_modeling_selection(void)
{
    test_paint_octants();
    test_numeric_uv_fields();
    sandbox3d_sculpt_capture stroke={0};
    stroke.active=true;
    stroke.brush.radius=1;
    HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){0},false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){0.1f,0,0},false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.count==1);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){0.1f,0,0},true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.count==2);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){NAN,0,0},true)==HENKA_ERROR_INVALID_ARGUMENT);
    stroke.count=HENKA_AUTHORING_SCULPT_MAX_DABS;
    HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){1,0,0},true)==HENKA_ERROR_LIMIT);
    sandbox3d_paint tile={0};
    HENKA_TEST_ASSERT(sandbox3d_paint_line(&tile.image,63,0,0,63,15));
    for (unsigned k=0;k<64;++k)
        HENKA_TEST_ASSERT(tile.image.pixel[k][63-k]==15);
    HENKA_TEST_ASSERT(!sandbox3d_paint_line(&tile.image,0,0,64,0,1));
    HENKA_TEST_ASSERT(!sandbox3d_paint_line(&tile.image,0,0,1,1,16));
    tile.history=true;
    sandbox3d_paint_swap(&tile);
    HENKA_TEST_ASSERT(tile.image.pixel[0][63]==0);
    sandbox3d_paint_swap(&tile);
    henka_settings* settings=NULL;
    HENKA_TEST_ASSERT(henka_settings_create(&settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_tile_write(&tile.image,settings)==HENKA_SUCCESS);
    sandbox3d_tile loaded={0};
    HENKA_TEST_ASSERT(sandbox3d_tile_read(&loaded,settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&loaded,&tile.image,sizeof(loaded))==0);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings,"paint64.row63","bad")==HENKA_SUCCESS);
    loaded.pixel[0][0]=7;
    HENKA_TEST_ASSERT(sandbox3d_tile_read(&loaded,settings)==HENKA_ERROR_ASSET_SOURCE);
    HENKA_TEST_ASSERT(loaded.pixel[0][0]==7);
    const sandbox3d_tile before = loaded;
    char damaged[SANDBOX3D_TILE + 1];
    memset(damaged, 'f', SANDBOX3D_TILE);
    damaged[SANDBOX3D_TILE - 1] = 'g';
    damaged[SANDBOX3D_TILE] = 0;
    HENKA_TEST_ASSERT(henka_settings_set_string(settings, "paint64.row63", damaged) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_tile_read(&loaded, settings) == HENKA_ERROR_ASSET_SOURCE);
    HENKA_TEST_ASSERT(memcmp(&loaded, &before, sizeof(before)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_tile_write(&tile.image, settings) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_tile_read(&loaded, settings) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&loaded, &tile.image, sizeof(loaded)) == 0);
    henka_settings_destroy(settings);
    test_uv_drag();
    sandbox3d_modeling_selection_session session;
    sandbox3d_modeling_selection_rect rect;
    const sandbox3d_modeling_selection_candidate candidates[] = {
        {7U, {45.0f, 45.0f}, 0.4f, true, false},
        {3U, {20.0f, 20.0f}, 0.2f, true, true},
        {5U, {30.0f, 30.0f}, 0.3f, false, true},
        {3U, {25.0f, 25.0f}, 0.2f, true, true},
        {11U, {90.0f, 90.0f}, 0.1f, true, true}};
    const uint32_t prior_ids[] = {9U, 3U};
    uint32_t result_ids[8];
    uint32_t active_id;
    size_t result_count;

    sandbox3d_modeling_selection_reset(&session);
    HENKA_TEST_ASSERT(!session.active);
    HENKA_TEST_ASSERT(!session.dragging);
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_operation_from_modifiers(false, false) ==
        SANDBOX3D_MODELING_SELECTION_REPLACE);
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_operation_from_modifiers(true, false) ==
        SANDBOX3D_MODELING_SELECTION_ADD);
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_operation_from_modifiers(false, true) ==
        SANDBOX3D_MODELING_SELECTION_SUBTRACT);
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_operation_from_modifiers(true, true) ==
        SANDBOX3D_MODELING_SELECTION_SUBTRACT);

    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_begin(
            &session,
            (henka_vec2){10.0f, 10.0f},
            100.0f,
            80.0f,
            SANDBOX3D_MODELING_SELECTION_REPLACE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(session.active);
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_update(
            &session, (henka_vec2){12.0f, 12.0f}, 4.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!session.dragging);
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_update(
            &session, (henka_vec2){60.0f, 100.0f}, 4.0f) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(session.dragging);
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_get_rect(&session, &rect) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rect.minimum_x, 10.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rect.minimum_y, 10.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rect.maximum_x, 60.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rect.maximum_y, 80.0f, 0.0001f);

    result_count = 99U;
    active_id = 99U;
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_build_result(
            &session,
            candidates,
            sizeof(candidates) / sizeof(candidates[0]),
            false,
            true,
            NULL,
            0U,
            result_ids,
            sizeof(result_ids) / sizeof(result_ids[0]),
            &result_count,
            &active_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(result_count == 1U);
    HENKA_TEST_ASSERT(result_ids[0] == 3U);
    HENKA_TEST_ASSERT(active_id == 3U);

    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_build_result(
            &session,
            candidates,
            sizeof(candidates) / sizeof(candidates[0]),
            true,
            true,
            NULL,
            0U,
            result_ids,
            sizeof(result_ids) / sizeof(result_ids[0]),
            &result_count,
            &active_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(result_count == 2U);
    HENKA_TEST_ASSERT(result_ids[0] == 3U);
    HENKA_TEST_ASSERT(result_ids[1] == 7U);
    HENKA_TEST_ASSERT(active_id == 7U);

    session.operation = SANDBOX3D_MODELING_SELECTION_ADD;
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_build_result(
            &session,
            candidates,
            sizeof(candidates) / sizeof(candidates[0]),
            true,
            false,
            prior_ids,
            sizeof(prior_ids) / sizeof(prior_ids[0]),
            result_ids,
            sizeof(result_ids) / sizeof(result_ids[0]),
            &result_count,
            &active_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(result_count == 4U);
    HENKA_TEST_ASSERT(result_ids[0] == 3U);
    HENKA_TEST_ASSERT(result_ids[1] == 5U);
    HENKA_TEST_ASSERT(result_ids[2] == 7U);
    HENKA_TEST_ASSERT(result_ids[3] == 9U);
    HENKA_TEST_ASSERT(active_id == 7U);

    session.operation = SANDBOX3D_MODELING_SELECTION_SUBTRACT;
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_build_result(
            &session,
            candidates,
            sizeof(candidates) / sizeof(candidates[0]),
            true,
            false,
            prior_ids,
            sizeof(prior_ids) / sizeof(prior_ids[0]),
            result_ids,
            sizeof(result_ids) / sizeof(result_ids[0]),
            &result_count,
            &active_id) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(result_count == 1U);
    HENKA_TEST_ASSERT(result_ids[0] == 9U);
    HENKA_TEST_ASSERT(active_id == 9U);

    session.operation = SANDBOX3D_MODELING_SELECTION_REPLACE;
    result_count = 99U;
    active_id = 99U;
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_build_result(
            &session,
            candidates,
            sizeof(candidates) / sizeof(candidates[0]),
            true,
            false,
            NULL,
            0U,
            result_ids,
            2U,
            &result_count,
            &active_id) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(result_count == 0U);
    HENKA_TEST_ASSERT(active_id == HENKA_AUTHORING_INVALID_ID);

    sandbox3d_modeling_selection_reset(&session);
    HENKA_TEST_ASSERT(
        sandbox3d_modeling_selection_begin(
            &session,
            (henka_vec2){-1.0f, 10.0f},
            100.0f,
            80.0f,
            SANDBOX3D_MODELING_SELECTION_REPLACE) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(!session.active);
}
