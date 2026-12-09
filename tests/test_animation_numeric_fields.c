#include "numeric_fields.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(void)
{
    char text[32]; uint64_t out=99U;
    const char* invalid[]={"", "-1", "+1", " 1", "1 ", "1.0", "1e2", "18446744073709551616"};
    for (size_t i=0U;i<sizeof(invalid)/sizeof(invalid[0]);++i)
    {
        CHECK(!clip_parse_uint(invalid[i],strlen(invalid[i])+1U,UINT64_MAX,&out));
        CHECK(out==99U);
    }
    CHECK(!clip_parse_uint(NULL,1U,UINT64_MAX,&out));
    CHECK(!clip_parse_uint("1",0U,UINT64_MAX,&out));
    CHECK(!clip_parse_uint("1",2U,UINT64_MAX,NULL));
    CHECK(!clip_parse_uint("1",1U,UINT64_MAX,&out));
    CHECK(!clip_parse_uint("1",2U,0U,&out) && out==99U);
    CHECK(clip_parse_uint("0",2U,0U,&out) && out==0U);
    CHECK(clip_parse_uint("18446744073709551615",21U,UINT64_MAX,&out) && out==UINT64_MAX);
    CHECK(clip_parse_uint("4294967295",11U,UINT32_MAX,&out) && out==UINT32_MAX);
    CHECK(!clip_parse_uint("4294967296",11U,UINT32_MAX,&out) && out==UINT32_MAX);
    uint64_t rng=UINT64_C(20261209);
    for (unsigned int i=0U;i<100000U;++i)
    {
        rng=rng*UINT64_C(6364136223846793005)+UINT64_C(1442695040888963407);
        (void)snprintf(text,sizeof(text),"%" PRIu64,rng);
        CHECK(clip_parse_uint(text,sizeof(text),rng,&out) && out==rng);
        if (rng) CHECK(!clip_parse_uint(text,sizeof(text),rng-1U,&out) && out==rng);
    }
    puts("numeric fields: 100000 exact parses and range rejection checks passed");
    return 0;
}
