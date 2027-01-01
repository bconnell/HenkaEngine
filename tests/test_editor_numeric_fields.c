#include "editor_numeric_fields.h"
#include <limits.h>
#include <stdio.h>
#include <stddef.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr,"numeric fields failed at %d: %s\n",__LINE__,#c); return 1; } } while (0)
int main(void)
{
    float out = 7.0f;
    size_t count = 99U;
    const char* invalid[] = {NULL,""," ","nan","inf","-inf","1x","1e500","1e-500"};
    for (size_t i=0U;i<sizeof(invalid)/sizeof(invalid[0]);++i) {
        CHECK(!sandbox3d_parse_loop_cut_factor(invalid[i],&out)&&out==7.0f);
        CHECK(!sandbox3d_parse_edge_slide_factor(invalid[i],&out)&&out==7.0f);
        CHECK(!sandbox3d_parse_edge_split_factor(invalid[i],&out)&&out==7.0f);
        CHECK(!sandbox3d_parse_vertex_smooth_factor(invalid[i],&out)&&out==7.0f);
        CHECK(!sandbox3d_parse_finite_float(invalid[i],&out)&&out==7.0f);
        CHECK(!sandbox3d_parse_loop_cut_count(invalid[i],&count)&&count==99U);
    }
    CHECK(sandbox3d_parse_loop_cut_factor("0.25",&out)&&out==0.25f);
    CHECK(!sandbox3d_parse_loop_cut_factor("0",&out)&&out==0.25f);
    CHECK(!sandbox3d_parse_loop_cut_factor("1",&out)&&out==0.25f);
    CHECK(sandbox3d_parse_edge_split_factor("0.75",&out)&&out==0.75f);
    CHECK(!sandbox3d_parse_edge_split_factor("1.0",&out)&&out==0.75f);
    CHECK(sandbox3d_parse_edge_slide_factor("-0.5",&out)&&out==-0.5f);
    CHECK(!sandbox3d_parse_edge_slide_factor("-1",&out)&&out==-0.5f);
    CHECK(sandbox3d_parse_edge_slide_factor("0",&out)&&out==0.0f);
    CHECK(sandbox3d_parse_vertex_smooth_factor("0",&out)&&out==0.0f);
    CHECK(sandbox3d_parse_vertex_smooth_factor("1",&out)&&out==1.0f);
    CHECK(!sandbox3d_parse_vertex_smooth_factor("1.1",&out)&&out==1.0f);
    CHECK(sandbox3d_parse_finite_float("-360",&out)&&out==-360.0f);
    CHECK(sandbox3d_parse_loop_cut_count("1",&count)&&count==1U);
    CHECK(sandbox3d_parse_loop_cut_count("1024",&count)&&count==1024U);
    CHECK(!sandbox3d_parse_loop_cut_count("1025",&count)&&count==1024U);
    CHECK(!sandbox3d_parse_loop_cut_count("0",&count)&&count==1024U);
    CHECK(!sandbox3d_parse_loop_cut_count("-1",&count)&&count==1024U);
    {
        char negative_max[64];
        CHECK(snprintf(negative_max,sizeof(negative_max),"  -%lu",ULONG_MAX)>0);
        CHECK(!sandbox3d_parse_loop_cut_count(negative_max,&count)&&count==1024U);
        CHECK(!sandbox3d_parse_loop_cut_count(negative_max+2,&count)&&count==1024U);
    }
    CHECK(!sandbox3d_parse_finite_float("0",NULL)&&!sandbox3d_parse_loop_cut_count("1",NULL));
    puts("numeric editor field contract passed");
    return 0;
}
