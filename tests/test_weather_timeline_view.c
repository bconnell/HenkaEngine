#include "../examples/weather_workbench/timeline_view.h"

#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"timeline view line %d: %s\n",__LINE__,#x); return 1; } } while (0)

int main(void)
{
    const uint64_t bounds[] = {0, 1, 7, 1023, 1024, 1025, UINT32_MAX,
        UINT64_C(9007199254740993), UINT64_MAX - 1U, UINT64_MAX};
    CHECK(weather_timeline_last_tick(10, 0) == 10);
    CHECK(weather_timeline_last_tick(10, 11) == 10);
    CHECK(weather_timeline_last_tick(0, 1) == 0);
    CHECK(weather_timeline_last_tick(10, UINT64_MAX) == UINT64_MAX - 1U);
    for (size_t i = 0; i < sizeof(bounds) / sizeof(bounds[0]); ++i)
    {
        const uint64_t last = bounds[i];
        uint64_t previous = 0;
        CHECK(weather_timeline_tick(last, 0) == 0);
        CHECK(weather_timeline_tick(last, WEATHER_TIMELINE_STEPS) == last);
        CHECK(weather_timeline_tick(last, UINT32_MAX) == last);
        for (uint32_t j = 0; j <= WEATHER_TIMELINE_STEPS; ++j)
        {
            const uint64_t tick = weather_timeline_tick(last, j);
            CHECK(tick >= previous && tick <= last);
            if (j != 0U) CHECK(tick - previous <= last / WEATHER_TIMELINE_STEPS + 1U);
            previous = tick;
        }
    }
    CHECK(weather_timeline_tick(UINT64_MAX, 512) == UINT64_MAX / 2U);
    CHECK(weather_timeline_tick(1200, 256) == 300);
    puts("weather timeline view: 10250 bounded monotonic projections and seam checks passed");
    return 0;
}
