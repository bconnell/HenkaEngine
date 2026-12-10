#include "frame_limit.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    char text[16];
    uint32_t value;
    for (uint32_t i = 1U; i <= HENKA_PREVIEW_MAX_FRAMES; ++i)
    {
        (void)snprintf(text, sizeof(text), "%u", (unsigned int)i);
        value = 0U;
        assert(preview_parse_frame_limit(text, &value) && value == i);
    }
    const char* invalid[] = {NULL,"","0","-1","+1","1.5"," 1","1 ","100001","999999","0000000","4294967295","1x"};
    for (size_t i = 0U; i < sizeof(invalid)/sizeof(invalid[0]); ++i)
    {
        value = 123U;
        assert(!preview_parse_frame_limit(invalid[i], &value) && value == 123U);
    }
    assert(!preview_parse_frame_limit("1", NULL));
    puts("100000 frame limits and 14 rejection cases passed");
    return 0;
}
