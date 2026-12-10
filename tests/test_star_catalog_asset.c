#include <henka/star_catalog_asset.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);goto cleanup;} } while (0)
static bool equal(const henka_star_catalog_entry* a,const henka_star_catalog_entry* b)
{
    return a->id==b->id && a->right_ascension_degrees==b->right_ascension_degrees &&
        a->declination_degrees==b->declination_degrees && a->magnitude==b->magnitude;
}
static FILE* open_test(const char* path,const char* mode)
{
#if defined(_WIN32)
    FILE* f=NULL;
    if (fopen_s(&f,path,mode)!=0) return NULL;
    return f;
#else
    return fopen(path,mode);
#endif
}
int main(void)
{
    const char* path="star-catalog-regression.hstr",*temp="star-catalog-regression.hstr.hstr-tmp";
    const henka_star_catalog_entry input[3]={{1,0,-90,-30},{2,123.456,0,0},{UINT64_MAX,360,90,30}};
    henka_star_catalog_entry out[3]={{99,1,2,3}},*large=NULL,*loaded=NULL;
    unsigned char bytes[100],copy[100],*wire=NULL;
    size_t n=99,k=99;
    FILE* f=NULL;
    bool own_path=false,own_temp=false;
    int result=1;
    CHECK(henka_star_catalog_asset_encode(input,3,NULL,0,&n)==HENKA_SUCCESS && n==100);
    memset(bytes,73,sizeof(bytes));
    CHECK(henka_star_catalog_asset_encode(input,3,bytes,99,&n)==HENKA_ERROR_LIMIT && bytes[0]==73);
    CHECK(henka_star_catalog_asset_encode(input,3,bytes,sizeof(bytes),&n)==HENKA_SUCCESS);
    CHECK(memcmp(bytes,"HSTR\1\0\0\0\3\0\0\0",12)==0);
    CHECK(henka_star_catalog_asset_decode(bytes,n,NULL,0,&k)==HENKA_SUCCESS && k==3);
    CHECK(henka_star_catalog_asset_decode(bytes,n,out,2,&k)==HENKA_ERROR_LIMIT && k==3 && out[0].id==99);
    CHECK(henka_star_catalog_asset_decode(bytes,n,out,3,&k)==HENKA_SUCCESS && k==3);
    for (size_t i=0;i<3;++i) CHECK(equal(&out[i],&input[i]));
    k=99;
    for (size_t i=0;i<n;++i)
        CHECK(henka_star_catalog_asset_decode(bytes,i,out,3,&k)==HENKA_ERROR_ASSET_SOURCE && k==99);
    for (size_t i=0;i<n*8U;++i)
    {
        memcpy(copy,bytes,n); copy[i/8U]^=(unsigned char)(1U<<(i%8U));
        CHECK(henka_star_catalog_asset_decode(copy,n,out,3,&k)==HENKA_ERROR_ASSET_SOURCE && k==99);
    }
    for (size_t i=0;i<3;++i) CHECK(equal(&out[i],&input[i]));
    CHECK(henka_star_catalog_asset_decode(bytes,n,(henka_star_catalog_entry*)bytes,3,&k)==HENKA_ERROR_INVALID_ARGUMENT);
    large=calloc(HENKA_STAR_CATALOG_MAX_ENTRIES,sizeof(*large));
    loaded=calloc(HENKA_STAR_CATALOG_MAX_ENTRIES,sizeof(*loaded)); wire=malloc(HENKA_STAR_CATALOG_ASSET_MAX_BYTES);
    CHECK(large && loaded && wire);
    for (size_t i=0;i<HENKA_STAR_CATALOG_MAX_ENTRIES;++i)
        large[i]=(henka_star_catalog_entry){i+1U,(double)(i%361U),(double)(i%181U)-90.0,(float)(i%61U)-30.0f};
    CHECK(henka_star_catalog_asset_encode(large,HENKA_STAR_CATALOG_MAX_ENTRIES,wire,HENKA_STAR_CATALOG_ASSET_MAX_BYTES,&n)==HENKA_SUCCESS && n==HENKA_STAR_CATALOG_ASSET_MAX_BYTES);
    CHECK(henka_star_catalog_asset_decode(wire,n,loaded,HENKA_STAR_CATALOG_MAX_ENTRIES,&k)==HENKA_SUCCESS && k==HENKA_STAR_CATALOG_MAX_ENTRIES);
    for (size_t i=0;i<k;++i) CHECK(equal(&large[i],&loaded[i]));
    large[1].id=1; n=99;
    CHECK(henka_star_catalog_asset_encode(large,2,bytes,sizeof(bytes),&n)==HENKA_ERROR_INVALID_ARGUMENT && n==99);
    large[1].id=2; large[1].magnitude=NAN;
    CHECK(henka_star_catalog_asset_encode(large,2,bytes,sizeof(bytes),&n)==HENKA_ERROR_INVALID_ARGUMENT && n==99);
    CHECK(henka_star_catalog_asset_create(input,3,".",path,bytes,sizeof(bytes))==HENKA_SUCCESS);own_path=true;
    CHECK(henka_star_catalog_asset_create(input,2,".",path,bytes,sizeof(bytes))==HENKA_ERROR_PLATFORM);
    CHECK(henka_star_catalog_asset_load(".",path,bytes,sizeof(bytes),out,3,&k)==HENKA_SUCCESS && k==3);
    for (size_t i=0;i<3;++i) CHECK(equal(&out[i],&input[i]));
    CHECK(henka_star_catalog_asset_save(input,3,".",path,bytes,sizeof(bytes))==HENKA_SUCCESS);
    f=open_test(temp,"wbx"); CHECK(f); own_temp=true; CHECK(fputc(73,f)==73); {int rc=fclose(f);f=NULL;CHECK(rc==0);}
    CHECK(henka_star_catalog_asset_save(input,2,".",path,bytes,sizeof(bytes))==HENKA_ERROR_PLATFORM);
    f=open_test(temp,"rb"); CHECK(f && fgetc(f)==73 && fgetc(f)==EOF); {int rc=fclose(f);f=NULL;CHECK(rc==0);}
    CHECK(henka_star_catalog_asset_load(".",path,bytes,sizeof(bytes),out,3,&k)==HENKA_SUCCESS && k==3);
    CHECK(henka_star_catalog_asset_load(".",path,bytes,99,out,3,&k)==HENKA_ERROR_LIMIT && k==3);
    CHECK(henka_star_catalog_asset_load(".",path,out,sizeof(out),out,3,&k)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_star_catalog_asset_load(".","../outside.hstr",bytes,sizeof(bytes),out,3,&k)!=HENKA_SUCCESS);
    f=open_test(path,"ab");CHECK(f && fputc(1,f)==1);{int rc=fclose(f);f=NULL;CHECK(rc==0);}
    CHECK(henka_star_catalog_asset_load(".",path,bytes,sizeof(bytes),out,3,&k)==HENKA_ERROR_LIMIT);
    for (size_t i=0;i<3;++i) CHECK(equal(&out[i],&input[i]));
    puts("HSTR: 65536-entry round trip, 800 bit flips, 100 truncated prefixes, bounds, alias, exclusive publication and filesystem checks passed");
    result=0;
cleanup:
    if (f) (void)fclose(f);
    if (own_temp) (void)remove(temp);
    if (own_path) (void)remove(path);
    free(wire);free(loaded);free(large);
    return result;
}
