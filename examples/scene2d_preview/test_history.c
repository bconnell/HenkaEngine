#include "edit_history.h"
#include <float.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

typedef struct test_state { preview_edit_value value; bool reject; size_t calls; } test_state;
static henka_result apply(void* context, const preview_edit_value* value)
{
    test_state* s = context;
    ++s->calls;
    if (s->reject) return HENKA_ERROR_ASSET_SOURCE;
    s->value = *value;
    return HENKA_SUCCESS;
}

static preview_edit_value initial_value(void)
{
    /* Negative quaternion identity is valid and must survive nonrotation edits. */
    const preview_edit_value v={7U,{{0,0,3},{0,0,0,-1},{1,1,1}},
        {0.5f,0.5f},1.0f,INT32_MIN,INT32_MAX,true,false,false};
    return v;
}

int main(void)
{
    for (size_t cycle = 0U; cycle < 1000U; ++cycle)
    {
        preview_edit_history h = {0};
        test_state s = {initial_value(), false, 0U};
        preview_edit_value snapshots[41];
        snapshots[0]=s.value;
        CHECK(!preview_history_dirty(&h));
        for (size_t i = 1U; i <= 40U; ++i)
        {
            preview_edit_value next = s.value;
            next.transform.position.x = (float)i;
            next.pivot.x=(float)i/40.0f;
            next.opacity=1.0f-(float)i/40.0f;
            next.flip_x=!next.flip_x;
            next.flip_y=(i%3U)==0U;
            CHECK(preview_edit_adjust_pose(&next,0.25f,1.01f,0.99f)==HENKA_SUCCESS);
            CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_SUCCESS);
            snapshots[i]=next;
        }
        CHECK(h.count == 32U && h.cursor == 32U && h.revision == 40U);
        preview_history_saved(&h);
        CHECK(!preview_history_dirty(&h));
        for (size_t i = 0U; i < 32U; ++i)
        {
            const preview_edit_history old = h;
            const preview_edit_value value = s.value;
            s.reject = true;
            CHECK(preview_history_step(&h, false, apply, &s) == HENKA_ERROR_ASSET_SOURCE);
            CHECK(h.cursor == old.cursor && h.revision == old.revision && preview_edit_equal(&value, &s.value));
            s.reject = false;
            CHECK(preview_history_step(&h, false, apply, &s) == HENKA_SUCCESS);
            CHECK(preview_edit_equal(&s.value,&snapshots[39U-i]));
        }
        CHECK(h.revision == 8U && preview_history_dirty(&h));
        CHECK(preview_history_step(&h, false, apply, &s) == HENKA_ERROR_INVALID_STATE);
        for (size_t i = 0U; i < 32U; ++i)
        {
            CHECK(preview_history_step(&h, true, apply, &s) == HENKA_SUCCESS);
            CHECK(preview_edit_equal(&s.value,&snapshots[9U+i]));
        }
        CHECK(!preview_history_dirty(&h));
        CHECK(preview_history_step(&h, false, apply, &s) == HENKA_SUCCESS);
        preview_edit_value next = s.value;
        next.visible = false;
        s.reject = true;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_ERROR_ASSET_SOURCE);
        CHECK(h.count == 32U && h.cursor == 31U && h.revision == 39U);
        s.reject = false;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_SUCCESS);
        CHECK(h.revision == 41U && h.last_revision == 41U && !s.value.visible);
        CHECK(preview_history_step(&h, true, apply, &s) == HENKA_ERROR_INVALID_STATE);
        CHECK(preview_history_dirty(&h));
        const size_t calls = s.calls;
        CHECK(preview_history_edit(&h, &s.value, &s.value, apply, &s) == HENKA_SUCCESS && s.calls == calls);
        next.transform.position.x = NAN;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_ERROR_INVALID_ARGUMENT);
        next.transform.position.x = 1.0f; next.id = 8U;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_ERROR_INVALID_ARGUMENT);
        next.id = 7U; next.pivot.x=1.01f;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_ERROR_INVALID_ARGUMENT);
        next.pivot.x=0.5f; next.opacity=-0.1f;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_ERROR_INVALID_ARGUMENT);
        next.opacity=1.0f; next.transform.scale.z=2.0f;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_ERROR_INVALID_ARGUMENT);
        next.transform.scale.z=1.0f; h.last_revision = UINT64_MAX;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_ERROR_LIMIT);
        CHECK(s.calls == calls);
    }
    preview_edit_value v=initial_value();
    CHECK(preview_edit_adjust_pose(&v,0.0f,FLT_MAX,FLT_MIN)==HENKA_SUCCESS);
    CHECK(v.transform.scale.x==10000.0f && v.transform.scale.y==0.0001f);
    CHECK(v.transform.rotation.w==-1.0f && v.transform.position.z==3.0f);
    const preview_edit_value old=v;
    CHECK(preview_edit_adjust_pose(&v,NAN,1.0f,1.0f)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(preview_edit_adjust_pose(&v,0.0f,0.0f,1.0f)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(preview_edit_adjust_pose(&v,0.0f,1.0f,INFINITY)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(preview_edit_equal(&old,&v));
    CHECK(preview_edit_adjust_pose(&v,0.0f,1.0f,1.0f)==HENKA_SUCCESS && preview_edit_equal(&old,&v));
    CHECK(preview_edit_adjust_pose(&v,(float)PREVIEW_EDIT_PI,1.0f,1.0f)==HENKA_SUCCESS);
    henka_scene2d_transform planar;
    CHECK(henka_scene2d_transform_decode(&v.transform,&planar)==HENKA_SUCCESS);
    CHECK(fabsf(fabsf(planar.rotation_radians)-(float)PREVIEW_EDIT_PI)<0.00001f);
    for (unsigned i=0;i<100000U;++i)
    {
        CHECK(preview_edit_adjust_pose(&v,0.25f,1.0f,1.0f)==HENKA_SUCCESS);
        CHECK(preview_edit_valid(&v));
    }
    puts("1000 full sprite history cycles and 100000 wrapped rotations: pose, pivot, opacity, flips, rollback and bounds passed");
    return 0;
}
