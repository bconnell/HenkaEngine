#include <henka/tileset2d_asset.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);goto cleanup;}} while (0)

static FILE* create(const char* path)
{
#if defined(_WIN32)
    FILE* f=NULL;
    return fopen_s(&f,path,"wbx")==0?f:NULL;
#else
    return fopen(path,"wbx");
#endif
}
int main(void)
{
    const char* path="tileset2d-file-regression.h2ts";
    const char* temp="tileset2d-file-regression.h2ts.h2ts-tmp";
    const henka_tileset2d_collision collision={1,1,false,false};
    const henka_tileset2d_asset source={{2,1,1,1,7,1,0},&collision,NULL};
    henka_tileset2d_asset replacement=source;
    replacement.header.seed=9;
    unsigned char bytes[56],saved[56];
    size_t n=0;
    henka_tileset2d_header h;
    bool own_file=false,own_temp=false;
    int status=1;
    FILE* f=NULL;
    henka_tileset2d_loaded* loaded=NULL;
    CHECK(henka_tileset2d_asset_create_file(&source,".",path,bytes,sizeof(bytes))==HENKA_SUCCESS);
    own_file=true;
    CHECK(henka_tileset2d_open(".",path,&loaded)==HENKA_SUCCESS && henka_tileset2d_view(loaded)->header.seed==7);
    CHECK(henka_tileset2d_open(".",path,&loaded)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_tileset2d_asset_read_file(".",path,saved,sizeof(saved),&n,&h)==HENKA_SUCCESS && n==sizeof(saved) && h.seed==7);
    CHECK(henka_tileset2d_asset_create_file(&replacement,".",path,bytes,sizeof(bytes))!=HENKA_SUCCESS);
    CHECK(henka_tileset2d_asset_read_file(".",path,bytes,sizeof(bytes),&n,&h)==HENKA_SUCCESS && !memcmp(saved,bytes,n));
    f=create(temp);CHECK(f!=NULL);own_temp=true;
    CHECK(fputc(42,f)==42);
    {const int closed=fclose(f);f=NULL;CHECK(closed==0);}
    CHECK(henka_tileset2d_asset_save_file(&replacement,".",path,bytes,sizeof(bytes))!=HENKA_SUCCESS);
#if defined(_WIN32)
    CHECK(fopen_s(&f,temp,"rb")==0 && f!=NULL);
#else
    f=fopen(temp,"rb");CHECK(f!=NULL);
#endif
    CHECK(fgetc(f)==42 && fgetc(f)==EOF && !ferror(f));
    {const int closed=fclose(f);f=NULL;CHECK(closed==0);}
    CHECK(remove(temp)==0);own_temp=false;
    CHECK(henka_tileset2d_asset_save_file(&replacement,".",path,bytes,sizeof(bytes))==HENKA_SUCCESS);
    CHECK(henka_tileset2d_asset_read_file(".",path,bytes,sizeof(bytes),&n,&h)==HENKA_SUCCESS && h.seed==9);
    n=123;h.seed=321;
    CHECK(henka_tileset2d_asset_read_file(".",path,bytes,sizeof(bytes)-1U,&n,&h)==HENKA_ERROR_LIMIT && n==123 && h.seed==321);
    CHECK(henka_tileset2d_asset_read_file(".","../outside.h2ts",bytes,sizeof(bytes),&n,&h)!=HENKA_SUCCESS && n==123 && h.seed==321);
    CHECK(henka_tileset2d_view(loaded)->header.seed==7 && henka_tileset2d_view(loaded)->collisions[0].layer==1);
    status=0;
cleanup:
    henka_tileset2d_close(loaded);
    if (f) (void)fclose(f);
    if (own_temp && remove(temp)!=0) status=1;
    if (own_file && remove(path)!=0) status=1;
    return status;
}
