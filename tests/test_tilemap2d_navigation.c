#include <henka/tilemap2d_navigation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)
static henka_tilemap2d_chunk chunks[16];
static henka_tilemap2d_navigation_node work[HENKA_TILEMAP2D_MAX_RECT_CELLS];
static henka_tilemap2d_point points[HENKA_TILEMAP2D_MAX_RECT_CELLS];
static const henka_tilemap2d_definition definitions[]={
    {.tile=1,.collision_layer=1}, {.tile=2,.collision_layer=1,.trigger=true},
    {.tile=3,.collision_layer=2,.one_way=true}};
static uint32_t random_state=20261210U;
static uint32_t next_random(void)
{
    random_state=random_state*UINT32_C(1664525)+UINT32_C(1013904223);
    return random_state;
}

int main(void)
{
    henka_tilemap2d map;
    CHECK(henka_tilemap2d_init(&map,chunks,16)==HENKA_SUCCESS);
    const henka_tilemap2d_rect bounds={-17,-17,8,8};
    const henka_tilemap2d_point start={-17,-17},goal={-10,-10};
    const henka_tilemap2d_navigation_policy policy={1,false,false};
    size_t count=99U;
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,policy,start,goal,work,64,points,64,&count)==HENKA_SUCCESS && count==15U);
    CHECK(points[1].x==-17 && points[1].y==-16);
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,policy,start,goal,work,64,NULL,0,&count)==HENKA_SUCCESS && count==15U);
    points[0]=(henka_tilemap2d_point){77,88};
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,policy,start,goal,work,64,points,14,&count)==HENKA_ERROR_LIMIT && count==15U && points[0].x==77);
    count=99U;
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,policy,start,goal,work,63,points,64,&count)==HENKA_ERROR_LIMIT && count==99U);
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,policy,start,goal,work,64,(henka_tilemap2d_point*)work,64,&count)==HENKA_ERROR_INVALID_ARGUMENT && count==99U);
    CHECK(henka_tilemap2d_set(&map,goal.x,goal.y,1)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,policy,start,goal,work,64,points,64,&count)==HENKA_SUCCESS && count==0U);
    CHECK(henka_tilemap2d_set(&map,goal.x,goal.y,2)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,policy,start,goal,work,64,points,64,&count)==HENKA_SUCCESS && count==15U);
    CHECK(henka_tilemap2d_set(&map,goal.x,goal.y,3)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,(henka_tilemap2d_navigation_policy){2,false,false},start,goal,work,64,points,64,&count)==HENKA_SUCCESS && count==0U);
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,policy,start,goal,work,64,points,64,&count)==HENKA_SUCCESS && count==15U);
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,(henka_tilemap2d_navigation_policy){0,true,false},start,goal,work,64,points,64,&count)==HENKA_SUCCESS && count==0U);
    CHECK(henka_tilemap2d_set(&map,-14,-14,99)==HENKA_SUCCESS);
    count=99U;points[0].x=77;
    CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,policy,start,start,work,64,points,64,&count)==HENKA_ERROR_ASSET_SOURCE && count==99U && points[0].x==77);
    /* Independent repeated relaxation, not the implementation's queue. */
    for (unsigned trial=0U;trial<2000U;++trial)
    {
        int distance[64];bool blocked[64];
        CHECK(henka_tilemap2d_init(&map,chunks,16)==HENKA_SUCCESS);
        for (unsigned i=0U;i<64U;++i)
        {
            blocked[i]=(next_random()>>28U)<5U && i!=0U && i!=63U;
            distance[i]=1000;
            if (blocked[i]) CHECK(henka_tilemap2d_set(&map,bounds.x+(int32_t)(i%8U),bounds.y+(int32_t)(i/8U),1)==HENKA_SUCCESS);
        }
        distance[0]=0;
        for (unsigned pass=0U;pass<64U;++pass)
            for (unsigned i=0U;i<64U;++i)
            {
                if (blocked[i]) continue;
                if (i%8U && distance[i-1U]+1<distance[i]) distance[i]=distance[i-1U]+1;
                if (i%8U<7U && distance[i+1U]+1<distance[i]) distance[i]=distance[i+1U]+1;
                if (i>=8U && distance[i-8U]+1<distance[i]) distance[i]=distance[i-8U]+1;
                if (i<56U && distance[i+8U]+1<distance[i]) distance[i]=distance[i+8U]+1;
            }
        CHECK(henka_tilemap2d_find_path(&map,bounds,definitions,3,policy,start,goal,work,64,points,64,&count)==HENKA_SUCCESS);
        CHECK(count==(distance[63]==1000?0U:(size_t)distance[63]+1U));
        for (size_t i=0U;i<count;++i)
        {
            const unsigned cell=(unsigned)(points[i].y-bounds.y)*8U+(unsigned)(points[i].x-bounds.x);
            CHECK(cell<64U && !blocked[cell]);
            if (i) CHECK(abs(points[i].x-points[i-1U].x)+abs(points[i].y-points[i-1U].y)==1);
        }
        if (count) CHECK(points[0].x==start.x && points[0].y==start.y && points[count-1U].x==goal.x && points[count-1U].y==goal.y);
    }
    CHECK(henka_tilemap2d_init(&map,chunks,16)==HENKA_SUCCESS);
    const henka_tilemap2d_rect max_bounds={-1000000,-1000000,65536,1};
    CHECK(henka_tilemap2d_find_path(&map,max_bounds,NULL,0,policy,(henka_tilemap2d_point){-1000000,-1000000},
        (henka_tilemap2d_point){-934465,-1000000},work,65536,points,65536,&count)==HENKA_SUCCESS && count==65536U);
    CHECK(points[65535].x==-934465);
    puts("Navigation: 2000 independent shortest-path comparisons, masks, rollback and maximum area passed");return 0;
}
