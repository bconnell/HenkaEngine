#include <henka/tileset2d_asset.h>
#include <henka/tilemap2d_navigation.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)

int main(void)
{
    const henka_tileset2d_collision collision[]={{1,1,false,false},{2,2,true,false},{3,4,false,true}};
    henka_tilemap2d_rule rule={1,2,0,0,INT32_MIN,1};
    const henka_tileset2d_asset source={{4,1,1,1,UINT64_MAX,3,1},collision,&rule};
    unsigned char bytes[100],again[100],prior[100];
    henka_tileset2d_collision decoded_collision[3];
    henka_tilemap2d_rule decoded_rule[1];
    henka_tileset2d_asset decoded={0};
    henka_tileset2d_header h;
    henka_tileset2d_storage storage={decoded_collision,decoded_rule,3,1};
    size_t n=0,m=0;
    CHECK(henka_tileset2d_asset_encode(&source,NULL,0,&n)==HENKA_SUCCESS && n==sizeof(bytes));
    memset(bytes,0xa5,sizeof(bytes));memcpy(prior,bytes,sizeof(bytes));
    CHECK(henka_tileset2d_asset_encode(&source,bytes,n-1,&m)==HENKA_ERROR_LIMIT && m==n && !memcmp(prior,bytes,n));
    CHECK(henka_tileset2d_asset_encode(&source,bytes,n,&n)==HENKA_SUCCESS);
    CHECK(henka_tileset2d_asset_inspect(bytes,n,&h)==HENKA_SUCCESS && h.seed==UINT64_MAX && h.collision_count==3 && h.rule_count==1);
    CHECK(henka_tileset2d_asset_decode(bytes,n,&storage,&decoded)==HENKA_SUCCESS && decoded.rules[0].priority==INT32_MIN);
    CHECK(henka_tileset2d_asset_encode(&decoded,again,sizeof(again),&m)==HENKA_SUCCESS && m==n && !memcmp(bytes,again,n));
    for (size_t i=0U;i<n;++i)
    {
        CHECK(henka_tileset2d_asset_decode(bytes,i,&storage,&decoded)!=HENKA_SUCCESS);
        for (unsigned bit=0U;bit<8U;++bit)
        {
            bytes[i]^=(unsigned char)(1U<<bit);
            CHECK(henka_tileset2d_asset_decode(bytes,n,&storage,&decoded)==HENKA_ERROR_ASSET_SOURCE);
            bytes[i]^=(unsigned char)(1U<<bit);
        }
    }
    storage.rule_capacity=0;
    CHECK(henka_tileset2d_asset_decode(bytes,n,&storage,&decoded)==HENKA_ERROR_LIMIT);
    storage.rule_capacity=1;
    CHECK(henka_tileset2d_asset_encode(&decoded,again,sizeof(again),&m)==HENKA_SUCCESS && !memcmp(bytes,again,n));
    for (int i=0;i<10000;++i)
    {
        rule.priority=i-5000;
        CHECK(henka_tileset2d_asset_encode(&source,bytes,n,&n)==HENKA_SUCCESS);
        CHECK(henka_tileset2d_asset_decode(bytes,n,&storage,&decoded)==HENKA_SUCCESS && decoded.rules[0].priority==rule.priority);
        CHECK(henka_tileset2d_asset_encode(&decoded,again,n,&m)==HENKA_SUCCESS && !memcmp(bytes,again,n));
    }
    const henka_tilemap2d_atlas_grid grid={4,1,0,0,1,1,4,1,0,0,1,false};
    henka_tilemap2d_definition defs[4];
    CHECK(henka_tileset2d_asset_definitions(&decoded,&grid,7,defs,4,&m)==HENKA_SUCCESS && m==4);
    CHECK(defs[0].collision_layer==1 && defs[1].trigger && defs[2].one_way && defs[3].collision_layer==0);
    henka_tilemap2d_chunk chunks[1];henka_tilemap2d map;
    CHECK(henka_tilemap2d_init(&map,chunks,1)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_set(&map,1,0,1)==HENKA_SUCCESS);
    CHECK(henka_tilemap2d_set(&map,2,0,2)==HENKA_SUCCESS);
    const henka_tilemap2d_layout layout={{0,0},{1,1},1};
    henka_sprite2d_item sprites[2];henka_physics2d_box boxes[2];
    CHECK(henka_tilemap2d_build_all_terrain_sprites(&map,defs,4,decoded.rules,decoded.header.rule_count,decoded.header.seed,layout,0,0,0,sprites,2,&m)==HENKA_SUCCESS && m==2);
    CHECK(sprites[0].region.x==1 && sprites[1].region.x==1);
    CHECK(henka_tilemap2d_build_all_collision(&map,defs,4,layout,boxes,2,&m)==HENKA_SUCCESS && m==2);
    CHECK(boxes[0].id==sprites[0].entity_id && boxes[0].layer==1 && !boxes[0].trigger && boxes[1].trigger);
    henka_tilemap2d_navigation_node work[6];henka_tilemap2d_point path[6];
    CHECK(henka_tilemap2d_find_path(&map,(henka_tilemap2d_rect){0,0,3,2},defs,4,
        (henka_tilemap2d_navigation_policy){1,false,false},(henka_tilemap2d_point){0,0},(henka_tilemap2d_point){2,0},work,6,path,6,&m)==HENKA_SUCCESS && m==5);
    puts("H2TS: round trips, truncation, bit flips, capacity, canonical render/collision/navigation agreement");
    return 0;
}
