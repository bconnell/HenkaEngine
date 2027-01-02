#include "test_suite.h"
#include "../engine/src/core/memory_internal.h"
#include "../examples/sandbox3d/uv_paint.h"
#include "../examples/sandbox3d/sculpt_capture.h"
#include "../examples/sandbox3d/uv_drag.h"
#include "../examples/sandbox3d/uv_transform_fields.h"

#include <stdint.h>

#include <henka/authoring_mesh.h>

#include "../examples/sandbox3d/modeling_selection.h"

static void test_dense_atlas_input(void)
{
    /* Both small and large meshes can paint. Partial whole-face hit
     * testing remains disabled because unseen UV faces are ambiguous. */
    for (unsigned int partial=0;partial<2;++partial)
        for (unsigned int painting=0;painting<2;++painting)
            for (unsigned int component=0;component<2;++component)
                for (unsigned int preview=0;preview<2;++preview)
                    for (unsigned int busy=0;busy<2;++busy)
                    {
                        const bool expected=!preview && !busy &&
                            (!partial || painting || component);
                        HENKA_TEST_ASSERT(sandbox3d_uv_atlas_accepts_input(
                            preview!=0,busy!=0,partial!=0,painting!=0,component!=0)==expected);
                    }
    sandbox3d_paint paint={0};
    sandbox3d_uv_drag now={.frame=10,.owner=4,.revision=5,
        .paint_owner=(uintptr_t)&paint,.paint_revision=paint.edit_revision,
        .hit=0,.rect={0,0,160,160},.start={20,80}}, drag={0};
    henka_vec2 delta;
    const bool admitted=sandbox3d_uv_atlas_accepts_input(false,false,true,true,false);
    HENKA_TEST_ASSERT(sandbox3d_uv_drag_step(&drag,now,
        (henka_ui_interaction_state){.pressed=true,.active=true,.held=true},
        admitted,&delta)==SANDBOX3D_UV_IDLE && drag.captured);
    ++now.frame;
    HENKA_TEST_ASSERT(sandbox3d_uv_drag_step(&drag,now,
        (henka_ui_interaction_state){.released=true,.active=true},
        admitted,&delta)==SANDBOX3D_UV_PICK);
    const sandbox3d_tile blank=paint.image;
    sandbox3d_tile painted=blank;
    HENKA_TEST_ASSERT(sandbox3d_paint_brush(&painted,8,32,8,32,2,0));
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint,&painted)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,true));
    HENKA_TEST_ASSERT(memcmp(&paint.image,&blank,sizeof(blank))==0);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,false));
    HENKA_TEST_ASSERT(memcmp(&paint.image,&painted,sizeof(painted))==0);
    sandbox3d_paint_destroy(&paint);
}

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
    for (size_t i=0;i<13;++i)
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
        if (i==10) ++now.paint_owner;
        if (i==11) ++now.paint_revision;
        if (i==12) ++now.paint_layer;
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

static void test_paint_radius(void)
{
    for (unsigned radius=0;radius<=sandbox3d_paint_full_radius();++radius)
    {
        sandbox3d_tile image={0};
        HENKA_TEST_ASSERT(sandbox3d_paint_brush(&image,0,0,0,0,4,radius));
        for (unsigned y=0;y<SANDBOX3D_TILE;++y)
            for (unsigned x=0;x<SANDBOX3D_TILE;++x)
                HENKA_TEST_ASSERT(image.pixel[y][x]==(x*x+y*y<=radius*radius ? 4 : 0));
    }
    sandbox3d_tile stroke={0};
    HENKA_TEST_ASSERT(sandbox3d_paint_brush(&stroke,5,10,20,10,6,3));
    for (int y=0;y<SANDBOX3D_TILE;++y)
        for (int x=0;x<SANDBOX3D_TILE;++x)
        {
            const int dx=x<5 ? 5-x : x>20 ? x-20 : 0;
            const int dy=y-10;
            HENKA_TEST_ASSERT(stroke.pixel[y][x]==(dx*dx+dy*dy<=9 ? 6 : 0));
        }
    HENKA_TEST_ASSERT(sandbox3d_paint_brush(&stroke,5,10,20,10,0,2));
    HENKA_TEST_ASSERT(!stroke.pixel[12][11] && stroke.pixel[13][11]==6);
}

static void test_layer_orientation(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    sandbox3d_paint paint={0},loaded={0};
    paint.image.pixel[0][0]=3;
    paint.image.pixel[2][7]=8;
    const sandbox3d_tile original=paint.image;
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_DUPLICATE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_transform_layer(&paint,SANDBOX3D_ROTATE_CLOCKWISE)==HENKA_SUCCESS);
    const sandbox3d_tile rotated=*sandbox3d_active_tile(&paint);
    HENKA_TEST_ASSERT(rotated.pixel[0][63]==3 && rotated.pixel[7][61]==8 && !rotated.pixel[2][7]);
    HENKA_TEST_ASSERT(!memcmp(&original,&paint.image,sizeof(original)));
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,true));
    henka_memory_test_fail_after(0);
    const henka_result r=sandbox3d_transform_layer(&paint,SANDBOX3D_FLIP_VERTICAL);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(r==HENKA_ERROR_OUT_OF_MEMORY && !memcmp(&original,sandbox3d_active_tile(&paint),sizeof(original)));
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,false));
    HENKA_TEST_ASSERT(!memcmp(&rotated,sandbox3d_active_tile(&paint),sizeof(rotated)));
    const sandbox3d_tile empty={0};
    henka_memory_test_fail_after(0);
    const henka_result clear_failed=sandbox3d_paint_commit(&paint,&empty);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(clear_failed==HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(!memcmp(&rotated,sandbox3d_active_tile(&paint),sizeof(rotated)));
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint,&empty)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(paint.active==1 && paint.extra==1 && !memcmp(&paint.image,&original,sizeof(original)));
    HENKA_TEST_ASSERT(!memcmp(&empty,sandbox3d_active_tile(&paint),sizeof(empty)));
    const uint64_t cleared=paint.edit_revision;
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint,&empty)==HENKA_SUCCESS && paint.edit_revision==cleared);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,true));
    HENKA_TEST_ASSERT(!memcmp(&rotated,sandbox3d_active_tile(&paint),sizeof(rotated)));
    henka_settings* settings=NULL;
    HENKA_TEST_ASSERT(henka_settings_create(&settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_write(&paint,settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_read(&loaded,settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!memcmp(&rotated,sandbox3d_active_tile(&loaded),sizeof(rotated)));
    HENKA_TEST_ASSERT(sandbox3d_transform_layer(&loaded,SANDBOX3D_ROTATE_COUNTERCLOCKWISE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!memcmp(&original,sandbox3d_active_tile(&loaded),sizeof(original)));
    HENKA_TEST_ASSERT(sandbox3d_transform_layer(&loaded,SANDBOX3D_FLIP_HORIZONTAL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_active_tile(&loaded)->pixel[2][56]==8);
    HENKA_TEST_ASSERT(sandbox3d_transform_layer(&loaded,SANDBOX3D_FLIP_VERTICAL)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_active_tile(&loaded)->pixel[61][56]==8);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&loaded,SANDBOX3D_LAYER_VISIBILITY)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_transform_layer(&loaded,SANDBOX3D_FLIP_VERTICAL)==HENKA_ERROR_INVALID_STATE);
    henka_settings_destroy(settings);
    sandbox3d_paint_destroy(&loaded);
    sandbox3d_paint_destroy(&paint);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

static void test_layer_merge(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    sandbox3d_paint paint={0}, loaded={0};
    paint.image.pixel[0][0]=3;
    paint.image.pixel[1][1]=4;
    const sandbox3d_tile original=paint.image;
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_MERGE_DOWN)==HENKA_ERROR_INVALID_STATE);
    for (size_t budget=0;budget<3;++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result r=sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_DUPLICATE);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(r==HENKA_ERROR_OUT_OF_MEMORY && !paint.extra && !paint.undo);
        HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
    }
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_DUPLICATE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!memcmp(sandbox3d_active_tile(&paint),&original,sizeof(original)));
    sandbox3d_tile upper={0}, expected={0};
    upper.pixel[0][0]=9;
    upper.pixel[63][63]=6;
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint,&upper)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!memcmp(&paint.image,&original,sizeof(original)));
    sandbox3d_paint_composite(&paint,NULL,&expected);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_VISIBILITY)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_MERGE_DOWN)==HENKA_ERROR_INVALID_STATE);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,true));
    henka_memory_test_fail_after(0);
    const henka_result failed=sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_MERGE_DOWN);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failed==HENKA_ERROR_OUT_OF_MEMORY && paint.redo && paint.extra==1);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_MERGE_DOWN)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!paint.active && !paint.extra && !paint.redo && !memcmp(&paint.image,&expected,sizeof(expected)));
    for (int i=0;i<3;++i)
    {
        HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,true));
        HENKA_TEST_ASSERT(paint.active==1 && !memcmp(&paint.image,&original,sizeof(original)));
        HENKA_TEST_ASSERT(!memcmp(sandbox3d_active_tile(&paint),&upper,sizeof(upper)));
        HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,false));
        HENKA_TEST_ASSERT(!memcmp(&paint.image,&expected,sizeof(expected)));
    }
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,true));
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_DUPLICATE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(paint.active==2 && paint.layers[0]!=paint.layers[1]);
    henka_settings* settings=NULL;
    HENKA_TEST_ASSERT(henka_settings_create(&settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_write(&paint,settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_read(&loaded,settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(loaded.active==2 && loaded.extra==2 && !memcmp(sandbox3d_active_tile(&loaded),&upper,sizeof(upper)));
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&loaded,SANDBOX3D_LAYER_MERGE_DOWN)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(loaded.active==1 && !memcmp(sandbox3d_active_tile(&loaded),&upper,sizeof(upper)));
    henka_settings_destroy(settings);
    sandbox3d_paint_destroy(&paint);
    sandbox3d_paint_destroy(&loaded);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

static void test_paint_layers(void)
{
    const size_t baseline = henka_memory_get_allocation_count();
    sandbox3d_paint paint = {0}, loaded = {0};
    sandbox3d_tile a = {0}, b = {0}, out = {0};
    paint.image.pixel[1][2] = 8;
    a.pixel[1][2] = 3;
    b.pixel[1][2] = 6;
    b.pixel[0][0] = 9;
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_DELETE)==HENKA_ERROR_INVALID_STATE);
    for (size_t budget=0; budget<3; ++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result result = sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_ADD);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(result==HENKA_ERROR_OUT_OF_MEMORY && !paint.extra && !paint.undo);
        HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
    }
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_ADD)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint,&a)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_ADD)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint,&b)==HENKA_SUCCESS);
    sandbox3d_paint_composite(&paint,NULL,&out);
    HENKA_TEST_ASSERT(!memcmp(&out,&b,sizeof(out)));
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_LOWER)==HENKA_SUCCESS);
    sandbox3d_paint_composite(&paint,NULL,&out);
    HENKA_TEST_ASSERT(out.pixel[1][2]==3 && out.pixel[0][0]==9 && paint.active==1);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_VISIBILITY)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint,&a)==HENKA_ERROR_INVALID_STATE);
    sandbox3d_paint_composite(&paint,NULL,&out);
    HENKA_TEST_ASSERT(!memcmp(&out,&a,sizeof(out)));
    henka_settings* settings = NULL;
    HENKA_TEST_ASSERT(henka_settings_create(&settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_write(&paint,settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_read(&loaded,settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(loaded.extra==2 && loaded.active==1 && loaded.layers[0]->hidden);
    HENKA_TEST_ASSERT(!memcmp(&loaded.layers[0]->image,&b,sizeof(b)));
    HENKA_TEST_ASSERT(!loaded.undo && !loaded.redo);
    const size_t live = henka_memory_get_allocation_count();
    for (size_t budget=0; budget<3; ++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result result = sandbox3d_paint_read(&loaded,settings);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(result==HENKA_ERROR_OUT_OF_MEMORY && loaded.extra==2);
        HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==live);
    }
    HENKA_TEST_ASSERT(henka_settings_set_string(settings,"paint64.layer2.row63","bad")==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_read(&loaded,settings)==HENKA_ERROR_ASSET_SOURCE);
    HENKA_TEST_ASSERT(henka_settings_set_string(settings,"paint64.extra","18446744073709551616")==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_read(&loaded,settings)==HENKA_ERROR_ASSET_SOURCE);
    HENKA_TEST_ASSERT(loaded.active==1 && loaded.extra==2 && loaded.layers[0]->hidden);
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&loaded,SANDBOX3D_LAYER_DELETE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(loaded.active==0 && loaded.extra==1);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&loaded,true));
    HENKA_TEST_ASSERT(loaded.extra==2 && loaded.layers[0]->hidden);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&loaded,false));
    for (int i=0;i<6;++i) HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,true));
    HENKA_TEST_ASSERT(!paint.extra && !paint.active && !paint.undo && paint.image.pixel[1][2]==8);
    for (int i=0;i<6;++i) HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,false));
    HENKA_TEST_ASSERT(paint.extra==2 && paint.active==1 && paint.layers[0]->hidden);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint,true));
    HENKA_TEST_ASSERT(sandbox3d_layer_change(&paint,SANDBOX3D_LAYER_RAISE)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!paint.redo && paint.active==2);
    sandbox3d_paint_composite(&paint,NULL,&out);
    HENKA_TEST_ASSERT(!memcmp(&out,&b,sizeof(out)));
    henka_settings_destroy(settings);
    sandbox3d_paint_destroy(&paint);
    sandbox3d_paint_destroy(&loaded);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count()==baseline);
}

static void test_paint_transactions(void)
{
    const size_t baseline = henka_memory_get_allocation_count();
    sandbox3d_paint paint = {0};
    sandbox3d_tile first = {0}, second = {0}, third = {0};
    first.pixel[63][63] = 15;
    for (unsigned y = 0; y < 64; ++y)
        for (unsigned x = 0; x < 64; ++x)
            second.pixel[y][x] = (unsigned char)((x + y) % 16);
    third.pixel[0][0] = 1;
    HENKA_TEST_ASSERT(!sandbox3d_paint_move_history(&paint, true));
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint, &first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint, &second) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint, true));
    HENKA_TEST_ASSERT(memcmp(&paint.image, &first, sizeof(first)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint, &first) == HENKA_SUCCESS);
    henka_memory_test_fail_after(0);
    const henka_result failed = sandbox3d_paint_commit(&paint, &third);
    const bool redo = sandbox3d_paint_move_history(&paint, false);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(failed == HENKA_ERROR_OUT_OF_MEMORY && redo);
    HENKA_TEST_ASSERT(memcmp(&paint.image, &second, sizeof(second)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint, true));
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint, true));
    const sandbox3d_tile blank = {0};
    HENKA_TEST_ASSERT(memcmp(&paint.image, &blank, sizeof(blank)) == 0);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint, false));
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint, &third) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!sandbox3d_paint_move_history(&paint, false));
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint, true));
    HENKA_TEST_ASSERT(memcmp(&paint.image, &first, sizeof(first)) == 0);
    third.pixel[63][63] = 16;
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&paint, &third) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_tile_export(&third, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&paint, false));
    HENKA_TEST_ASSERT(paint.image.pixel[0][0] == 1 && paint.image.pixel[63][63] == 0);
    sandbox3d_paint_clear_history(&paint);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == baseline);
}

void henka_test_sandbox3d_modeling_selection(void)
{
    test_dense_atlas_input();
    test_paint_transactions();
    test_paint_radius();
    test_layer_orientation();
    test_layer_merge();
    test_paint_layers();
    sandbox3d_tile bucket = {0};
    HENKA_TEST_ASSERT(!sandbox3d_paint_fill(&bucket, 64, 0, 1));
    HENKA_TEST_ASSERT(!sandbox3d_paint_fill(&bucket, 0, 0, 16));
    HENKA_TEST_ASSERT(sandbox3d_paint_fill(&bucket, 63, 63, 12));
    HENKA_TEST_ASSERT(sandbox3d_paint_line(&bucket, 0, 0, 63, 63, 5));
    HENKA_TEST_ASSERT(sandbox3d_paint_fill(&bucket, 0, 63, 0));
    HENKA_TEST_ASSERT(sandbox3d_paint_fill(&bucket, 0, 63, 0));
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            HENKA_TEST_ASSERT(bucket.pixel[y][x] == (x == y ? 5 : x < y ? 0 : 12));
    test_paint_octants();
    test_numeric_uv_fields();
    sandbox3d_sculpt_capture stroke={0};
    const size_t live_before_stroke = henka_memory_get_allocation_count();
    stroke.admitted = 129;
    stroke.active=true;
    stroke.brush.radius=1;
    HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){0},false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){0.1f,0,0},false)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.count==1);
    HENKA_TEST_ASSERT(stroke.has_deferred_center && stroke.deferred_center.x==0.1f);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){0.1f,0,0},true)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.count==2 && !stroke.has_deferred_center);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){NAN,0,0},true)==HENKA_ERROR_INVALID_ARGUMENT);
    for (int i = 2; i < 64; ++i)
        HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke, (henka_vec3){(float)i,0,0}, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.count == 64 && stroke.capacity == 64);
    henka_memory_test_fail_after(0);
    const henka_result growth = sandbox3d_sculpt_sample(&stroke, (henka_vec3){64,0,0}, false);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(growth == HENKA_ERROR_OUT_OF_MEMORY && stroke.count == 64);
    HENKA_TEST_ASSERT(stroke.samples[63].center.x == 63.0f);
    for (int i = 64; i < 129; ++i)
        HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke, (henka_vec3){(float)i,0,0}, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(stroke.count == 129 && stroke.samples[128].center.x == 128.0f);
    HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){1,0,0},true)==HENKA_ERROR_LIMIT);
    sandbox3d_sculpt_finish(&stroke);
    sandbox3d_sculpt_finish(&stroke);
    HENKA_TEST_ASSERT(!stroke.active && !stroke.samples && !stroke.count);
    HENKA_TEST_ASSERT(henka_memory_get_allocation_count() == live_before_stroke);
    stroke.active=true;
    stroke.admitted=1;
    for (size_t frame=0;frame<256;++frame)
    {
        const henka_vec3 center={(float)frame,0,0};
        HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,center,false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(stroke.count==1 && stroke.capacity==1);
        HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){center.x+1,0,0},false)==HENKA_ERROR_LIMIT);
        sandbox3d_sculpt_accept_frame(&stroke);
        HENKA_TEST_ASSERT(stroke.processed==frame+1 && stroke.count==0);
        HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,(henka_vec3){center.x+0.1f,0,0},false)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!stroke.count && stroke.has_deferred_center);
        HENKA_TEST_ASSERT(stroke.deferred_center.x==center.x+0.1f);
        if (frame==0)
        {
            HENKA_TEST_ASSERT(sandbox3d_sculpt_sample(&stroke,center,false)==HENKA_SUCCESS);
            HENKA_TEST_ASSERT(!stroke.count && !stroke.has_deferred_center);
        }
    }
    sandbox3d_sculpt_finish(&stroke);
    HENKA_TEST_ASSERT(!stroke.has_deferred_center);
    HENKA_TEST_ASSERT(!stroke.processed && henka_memory_get_allocation_count()==live_before_stroke);
    sandbox3d_paint tile={0};
    HENKA_TEST_ASSERT(sandbox3d_paint_line(&tile.image,63,0,0,63,15));
    for (unsigned k=0;k<64;++k)
        HENKA_TEST_ASSERT(tile.image.pixel[k][63-k]==15);
    HENKA_TEST_ASSERT(!sandbox3d_paint_line(&tile.image,0,0,64,0,1));
    HENKA_TEST_ASSERT(!sandbox3d_paint_line(&tile.image,0,0,1,1,16));
    const sandbox3d_tile diagonal = tile.image;
    memset(&tile.image, 0, sizeof(tile.image));
    HENKA_TEST_ASSERT(sandbox3d_paint_commit(&tile, &diagonal) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&tile, true));
    HENKA_TEST_ASSERT(tile.image.pixel[0][63]==0);
    HENKA_TEST_ASSERT(sandbox3d_paint_move_history(&tile, false));
    HENKA_TEST_ASSERT(memcmp(&tile.image, &diagonal, sizeof(diagonal)) == 0);
    sandbox3d_paint_clear_history(&tile);
    henka_settings* settings=NULL;
    HENKA_TEST_ASSERT(henka_settings_create(&settings)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_tile_write(&tile.image,settings)==HENKA_SUCCESS);
    sandbox3d_tile loaded={0};
    sandbox3d_tile snapshot={0};
    snapshot.pixel[SANDBOX3D_TILE-1][0]=2;
    unsigned char pixels[SANDBOX3D_TILE*SANDBOX3D_TILE*4];
    sandbox3d_tile_rgba(&snapshot,true,pixels);
    HENKA_TEST_ASSERT(pixels[3]==255);
    sandbox3d_tile_rgba(&snapshot,false,pixels);
    HENKA_TEST_ASSERT(pixels[3]==0);
    HENKA_TEST_ASSERT(sandbox3d_tile_write_index(&snapshot,settings,SIZE_MAX)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(sandbox3d_tile_read_index(&loaded,settings,SIZE_MAX)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(memcmp(&loaded,&snapshot,sizeof(snapshot))==0);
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
