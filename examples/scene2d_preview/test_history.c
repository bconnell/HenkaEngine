#include "edit_history.h"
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

int main(void)
{
    for (size_t cycle = 0U; cycle < 1000U; ++cycle)
    {
        preview_edit_history h = {0};
        test_state s = {{7U, 0.0f, 0.0f, INT32_MIN, INT32_MAX, true}, false, 0U};
        CHECK(!preview_history_dirty(&h));
        for (size_t i = 1U; i <= 40U; ++i)
        {
            preview_edit_value next = s.value;
            next.x = (float)i;
            CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_SUCCESS);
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
            CHECK(s.value.x == (float)(39U - i));
        }
        CHECK(h.revision == 8U && preview_history_dirty(&h));
        CHECK(preview_history_step(&h, false, apply, &s) == HENKA_ERROR_INVALID_STATE);
        for (size_t i = 0U; i < 32U; ++i)
        {
            CHECK(preview_history_step(&h, true, apply, &s) == HENKA_SUCCESS);
            CHECK(s.value.x == (float)(9U + i));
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
        next.x = NAN;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_ERROR_INVALID_ARGUMENT);
        next.x = 1.0f; next.id = 8U;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_ERROR_INVALID_ARGUMENT);
        next.id = 7U; h.last_revision = UINT64_MAX;
        CHECK(preview_history_edit(&h, &s.value, &next, apply, &s) == HENKA_ERROR_LIMIT);
        CHECK(s.calls == calls);
    }
    puts("1000 bounded history cycles: 32000 rejected undos, 32000 successful undos/redos each, branching, dirty tracking and exhaustion passed");
    return 0;
}
