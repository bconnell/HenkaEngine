#include <henka/animation2d_asset.h>
#include <henka/tileset2d_asset.h>
#include <henka/star_catalog_asset.h>
#include <henka/memory.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Confined asset paths line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(int argc,char** argv)
{
    CHECK(argc==3);
    const char* root=argv[1];
    const char* outside=argv[2];
    const size_t before=henka_memory_get_allocation_count();
    unsigned char bytes[128], original[128];
    size_t n=0, saved_size=0;
    const henka_star_catalog_entry star={1,1,2,3};
    const henka_tileset2d_collision collision={1,1,false,false};
    const henka_tileset2d_asset tile={{2,1,1,1,7,1,0},&collision,NULL};
    henka_sprite2d_frame frame={1,1};
    const henka_animation2d_state_def state={1,&frame,1,HENKA_SPRITE2D_LOOP};
    const henka_animation2d_graph graph={&state,1,NULL,0};
    henka_star_catalog_entry decoded={0};
    henka_tileset2d_header header={0};
    henka_animation2d_asset_counts counts={0};
    CHECK(henka_star_catalog_asset_create(&star,1,outside,"star.hstr",bytes,sizeof(bytes))==HENKA_SUCCESS);
    CHECK(henka_tileset2d_asset_create_file(&tile,outside,"tile.h2ts",bytes,sizeof(bytes))==HENKA_SUCCESS);
    CHECK(henka_animation2d_asset_save_file(&graph,outside,"animation.hag2",bytes,sizeof(bytes))==HENKA_SUCCESS);
    CHECK(henka_star_catalog_asset_load(outside,"star.hstr",original,sizeof(original),&decoded,1,&n)==HENKA_SUCCESS && n==1);
    CHECK(henka_star_catalog_asset_create(&star,1,root,"linked/new.hstr",bytes,sizeof(bytes))!=HENKA_SUCCESS);
    CHECK(henka_star_catalog_asset_save(&star,1,root,"file-link.hstr",bytes,sizeof(bytes))==HENKA_ERROR_PLATFORM);
    n=99;
    CHECK(henka_star_catalog_asset_load(root,"file-link.hstr",bytes,sizeof(bytes),&decoded,1,&n)==HENKA_ERROR_PLATFORM && n==99);

    CHECK(henka_star_catalog_asset_save(&star,0,root,"linked/star.hstr",bytes,sizeof(bytes))!=HENKA_SUCCESS);
    n=99;
    CHECK(henka_star_catalog_asset_load(root,"linked/star.hstr",bytes,sizeof(bytes),&decoded,1,&n)!=HENKA_SUCCESS && n==99);
    CHECK(henka_star_catalog_asset_load(outside,"star.hstr",bytes,sizeof(bytes),&decoded,1,&n)==HENKA_SUCCESS && n==1 && !memcmp(original,bytes,44U));
    CHECK(henka_star_catalog_asset_save(&star,1,root,"newdir/sub/star.hstr",bytes,sizeof(bytes))==HENKA_SUCCESS);
    CHECK(henka_star_catalog_asset_load(root,"newdir/sub/star.hstr",bytes,sizeof(bytes),&decoded,1,&n)==HENKA_SUCCESS && n==1);
    CHECK(henka_star_catalog_asset_save(&star,1,root,"linked/missing/sub/star.hstr",bytes,sizeof(bytes))!=HENKA_SUCCESS);
    CHECK(henka_tileset2d_asset_read_file(outside,"tile.h2ts",original,sizeof(original),&saved_size,&header)==HENKA_SUCCESS);
    henka_tileset2d_asset replacement=tile;
    replacement.header.seed=9;
    CHECK(henka_tileset2d_asset_save_file(&replacement,root,"linked/tile.h2ts",bytes,sizeof(bytes))!=HENKA_SUCCESS);
    n=99;header.seed=321;
    CHECK(henka_tileset2d_asset_read_file(root,"linked/tile.h2ts",bytes,sizeof(bytes),&n,&header)!=HENKA_SUCCESS && n==99 && header.seed==321);
    CHECK(henka_tileset2d_asset_read_file(outside,"tile.h2ts",bytes,sizeof(bytes),&n,&header)==HENKA_SUCCESS && n==saved_size && !memcmp(bytes,original,n));
    CHECK(henka_animation2d_asset_read_file(outside,"animation.hag2",original,sizeof(original),&saved_size,&counts)==HENKA_SUCCESS);
    frame.duration_ticks=2;
    CHECK(henka_animation2d_asset_save_file(&graph,root,"linked/animation.hag2",bytes,sizeof(bytes))!=HENKA_SUCCESS);
    n=99;counts.frames=321;
    CHECK(henka_animation2d_asset_read_file(root,"linked/animation.hag2",bytes,sizeof(bytes),&n,&counts)!=HENKA_SUCCESS && n==99 && counts.frames==321);
    CHECK(henka_animation2d_asset_read_file(outside,"animation.hag2",bytes,sizeof(bytes),&n,&counts)==HENKA_SUCCESS && n==saved_size && !memcmp(bytes,original,n));
    CHECK(henka_memory_get_allocation_count()==before);
    puts("HSTR, H2TS and HAG2 linked ancestor rejection, unchanged external bytes, valid new nested path and allocation baseline passed");
    return 0;
}
