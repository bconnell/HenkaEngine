#include "numeric_fields.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
static int test_signed_priority(void)
{
    int32_t out=17;
    char text[32];
    const char* invalid[]={"", "-", "+1", "--1", " 1", "- 1", "1.0", "2147483648", "-2147483649"};
    for (size_t i=0U;i<sizeof(invalid)/sizeof(invalid[0]);++i)
        CHECK(!clip_parse_int32(invalid[i],strlen(invalid[i])+1U,&out) && out==17);
    CHECK(!clip_parse_int32(NULL,1U,&out) && out==17);
    CHECK(!clip_parse_int32("-",1U,&out) && out==17);
    CHECK(!clip_parse_int32("1",2U,NULL));
    CHECK(clip_parse_int32("-2147483648",12U,&out) && out==INT32_MIN);
    CHECK(clip_parse_int32("2147483647",11U,&out) && out==INT32_MAX);
    CHECK(clip_parse_int32("-0",3U,&out) && out==0);
    uint64_t rng=UINT64_C(20261210);
    for (unsigned int i=0U;i<100000U;++i)
    {
        rng=rng*UINT64_C(6364136223846793005)+UINT64_C(1442695040888963407);
        const int32_t value=(int32_t)((int64_t)(rng>>32U)-(int64_t)INT32_MAX-1);
        (void)snprintf(text,sizeof(text),"%" PRId32,value);
        CHECK(clip_parse_int32(text,sizeof(text),&out) && out==value);
        CHECK(!clip_parse_int32(text,strlen(text),&out) && out==value);
    }
    return 0;
}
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
    CHECK(test_signed_priority()==0);
    puts("numeric fields: 100000 unsigned and 100000 signed exact parses and rejection checks passed");
    return 0;
}
