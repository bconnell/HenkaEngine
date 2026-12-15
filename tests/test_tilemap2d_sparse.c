#include <henka/tilemap2d.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(void)
{
    henka_tilemap2d_chunk storage[4],loaded_storage[4];
    henka_tilemap2d map,loaded;
    const henka_tilemap2d_definition defs[]={{1,{2,1,0,0,1,1,1,{0.5f,0.5f},false,false,false},7,0,0,false,false},
        {2,{2,1,1,0,1,1,1,{0.5f,0.5f},false,false,false},7,0,0,false,false}};
    const henka_tilemap2d_layout layout={{0,0},{1,1},1};
    henka_sprite2d_item items[3]={0},prior[3];
    uint8_t bytes[60];size_t count=99,size=0;
    CHECK(henka_tilemap2d_init(&map,storage,4)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_init(&loaded,loaded_storage,4)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_build_all_sprites(&map,defs,2,layout,0,0,0,NULL,0,&count)==HENKA_SUCCESS && count==0);
    CHECK(henka_tilemap2d_set(&map,999999,999999,2)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_set(&map,-999999,-999999,1)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_set(&map,0,0,2)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_encode(&map,bytes,sizeof(bytes),&size)==HENKA_SUCCESS && size==sizeof(bytes));
    CHECK(henka_tilemap2d_decode(&loaded,bytes,size)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_build_all_sprites(&loaded,defs,2,layout,0,-2,3,NULL,0,&count)==HENKA_SUCCESS && count==3);
    memcpy(prior,items,sizeof(items));
    CHECK(henka_tilemap2d_build_all_sprites(&loaded,defs,2,layout,0,-2,3,items,2,&count)==HENKA_ERROR_LIMIT && count==3 && memcmp(prior,items,sizeof(items))==0);
    CHECK(henka_tilemap2d_build_all_sprites(&loaded,defs,2,layout,0,-2,3,items,3,&count)==HENKA_SUCCESS && count==3);
    CHECK(items[0].world.position.x==-999998.5f && items[1].world.position.x==0.5f && items[2].world.position.x==999999.5f);
    CHECK(items[0].entity_id<items[1].entity_id && items[1].entity_id<items[2].entity_id && items[2].region.x==1 && items[1].layer==-2 && items[1].order==3);
    memcpy(prior,items,sizeof(items));count=99;
    CHECK(henka_tilemap2d_build_all_sprites(&loaded,defs,1,layout,0,0,0,items,3,&count)==HENKA_ERROR_ASSET_SOURCE && count==99 && memcmp(prior,items,sizeof(items))==0);
    CHECK(henka_tilemap2d_set(&loaded,1000000,1000000,1)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_build_all_sprites(&loaded,defs,2,layout,0,0,0,items,3,&count)==HENKA_ERROR_NUMERIC_RANGE && count==99 && memcmp(prior,items,sizeof(items))==0);
    /* Distant occupied chunks must not require a dense bounding rectangle. */
    CHECK(henka_tilemap2d_init(&loaded,loaded_storage,4)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_set(&loaded,-90000,-90000,1)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_set(&loaded,90000,90000,1)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_set(&loaded,0,0,2)==HENKA_SUCCESS);
    henka_tilemap2d_definition collision_defs[2]={defs[0],defs[1]};
    collision_defs[0].collision_layer=1;
    collision_defs[1].collision_layer=2;
    collision_defs[1].trigger=true;
    const henka_tilemap2d_rule rule={1,2,0,0,1,1};
    CHECK(henka_tilemap2d_build_all_terrain_sprites(&loaded,collision_defs,2,&rule,1,42,layout,0,0,0,items,3,&count)==HENKA_SUCCESS && count==3);
    CHECK(items[0].region.x==1 && items[2].region.x==1);
    henka_physics2d_box boxes[3]={0},before[3];
    memcpy(before,boxes,sizeof(boxes));
    CHECK(henka_tilemap2d_build_all_collision(&loaded,collision_defs,2,layout,NULL,0,&count)==HENKA_SUCCESS && count==3);
    CHECK(henka_tilemap2d_build_all_collision(&loaded,collision_defs,2,layout,boxes,2,&count)==HENKA_ERROR_LIMIT && count==3 && memcmp(boxes,before,sizeof(boxes))==0);
    CHECK(henka_tilemap2d_build_all_collision(&loaded,collision_defs,2,layout,boxes,3,&count)==HENKA_SUCCESS && count==3);
    CHECK(boxes[0].layer==1 && !boxes[0].trigger && boxes[1].layer==2 && boxes[1].trigger && boxes[2].layer==1);
    for (size_t i=0;i<3;++i)
        CHECK(boxes[i].id==items[i].entity_id && boxes[i].center.x==items[i].world.position.x && boxes[i].center.y==items[i].world.position.y);
    memcpy(prior,items,sizeof(items));count=99;
    const henka_tilemap2d_rule unknown={1,99,255,0,1,1};
    CHECK(henka_tilemap2d_build_all_terrain_sprites(&loaded,collision_defs,2,&unknown,1,0,layout,0,0,0,items,3,&count)==HENKA_ERROR_ASSET_SOURCE && count==99 && memcmp(prior,items,sizeof(items))==0);
    memcpy(before,boxes,sizeof(boxes));
    CHECK(henka_tilemap2d_set(&loaded,1000000,1000000,1)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_build_all_collision(&loaded,collision_defs,2,layout,boxes,3,&count)==HENKA_ERROR_NUMERIC_RANGE && count==99 && memcmp(before,boxes,sizeof(boxes))==0);
    puts("Sparse whole-layer projection: wide coordinates, H2TM round trip, count, IDs and transactional rejection passed");
    return 0;
}
