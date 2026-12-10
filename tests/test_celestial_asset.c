#include <henka/celestial_asset.h>
#include <henka/persistence.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"celestial asset line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)

static void repair_crc(unsigned char* bytes)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < 48U; ++i)
    {
        crc ^= bytes[i];
        for (unsigned int j = 0; j < 8U; ++j)
            crc = (crc >> 1U) ^ ((crc & 1U) ? UINT32_C(0xedb88320) : 0U);
    }
    for (unsigned int i = 0; i < 4U; ++i) bytes[48U+i] = (unsigned char)((~crc) >> (8U*i));
}

static uint32_t random_word(uint32_t* state)
{
    *state = *state * UINT32_C(1664525) + UINT32_C(1013904223);
    return *state;
}

static FILE* test_open(const char* path,const char* mode)
{
#if defined(_WIN32)
    FILE* file = NULL;
    if (fopen_s(&file,path,mode)!=0) return NULL;
    return file;
#else
    return fopen(path,mode);
#endif
}

int main(void)
{
    unsigned char bytes[HENKA_CELESTIAL_ASSET_BYTES], again[HENKA_CELESTIAL_ASSET_BYTES];
    const henka_celestial_clock initial = {2451545.0,40.5,-90.25,3.0f,0.2f,-86400};
    henka_celestial_clock clock = initial, decoded = {0};
    const char* root = ".";
    const char* path = "celestial-asset-test.hclk";
    const char* temporary = "celestial-asset-test.hclk.hclk-tmp";
    FILE* file = NULL;
    bool owns_file = false, owns_temp = false;
    uint32_t seed = UINT32_C(20261208);
    int result = 1;
    memset(bytes,0xa5,sizeof(bytes));
    CHECK(henka_celestial_asset_encode(&clock,bytes,sizeof(bytes)-1U)==HENKA_ERROR_LIMIT);
    for (size_t i=0;i<sizeof(bytes);++i) CHECK(bytes[i]==0xa5U);
    OK(henka_celestial_asset_encode(&clock,bytes,sizeof(bytes)));
    CHECK(memcmp(bytes,"HCLK\x01\x00\x00\x00",8U)==0);
    OK(henka_celestial_asset_decode(bytes,sizeof(bytes),&decoded));
    OK(henka_celestial_asset_encode(&decoded,again,sizeof(again)));
    CHECK(memcmp(bytes,again,sizeof(bytes))==0 && decoded.offset_seconds==-86400);
    for (size_t i=0;i<sizeof(bytes);++i)
    {
        CHECK(henka_celestial_asset_decode(bytes,i,&decoded)==HENKA_ERROR_ASSET_SOURCE);
        for (unsigned int bit=0;bit<8U;++bit)
        {
            bytes[i]^=(unsigned char)(1U<<bit);
            CHECK(henka_celestial_asset_decode(bytes,sizeof(bytes),&decoded)==HENKA_ERROR_ASSET_SOURCE);
            bytes[i]^=(unsigned char)(1U<<bit);
        }
    }
    OK(henka_celestial_asset_encode(&decoded,again,sizeof(again)));
    CHECK(memcmp(bytes,again,sizeof(bytes))==0);
    const size_t corrupt[] = {4U,8U,16U,24U,32U,36U,40U};
    for (size_t i=0;i<sizeof(corrupt)/sizeof(corrupt[0]);++i)
    {
        memcpy(again,bytes,sizeof(bytes));
        memset(again+corrupt[i],0xff,(i==0U || i==4U || i==5U)?4U:8U);
        if (i==6U) again[47U]=0x7fU;
        repair_crc(again);
        CHECK(henka_celestial_asset_decode(again,sizeof(again),&decoded)==HENKA_ERROR_ASSET_SOURCE);
    }
    OK(henka_celestial_asset_encode(&decoded,again,sizeof(again)));
    CHECK(memcmp(bytes,again,sizeof(bytes))==0);
    for (unsigned int i=0;i<10000U;++i)
    {
        clock=initial;
        clock.latitude_degrees=(double)(random_word(&seed)%180001U)/1000.0-90.0;
        clock.longitude_degrees=(double)(random_word(&seed)%360001U)/1000.0-180.0;
        clock.offset_seconds=(int64_t)random_word(&seed)-INT64_C(2147483648);
        OK(henka_celestial_asset_encode(&clock,bytes,sizeof(bytes)));
        OK(henka_celestial_asset_decode(bytes,sizeof(bytes),&decoded));
        OK(henka_celestial_asset_encode(&decoded,again,sizeof(again)));
        CHECK(memcmp(bytes,again,sizeof(bytes))==0);
    }
    clock=initial;
    file=test_open(path,"wbx"); CHECK(file!=NULL); owns_file=true;
    { const int status=fclose(file); file=NULL; CHECK(status==0); }
    OK(henka_celestial_asset_save(&clock,root,path));
    OK(henka_celestial_asset_load(root,path,&decoded)); CHECK(decoded.offset_seconds==clock.offset_seconds);
    file=test_open(temporary,"wbx"); CHECK(file!=NULL); owns_temp=true;
    CHECK(fputc(73,file)==73);
    { const int status=fclose(file); file=NULL; CHECK(status==0); }
    clock.offset_seconds=100;
    CHECK(henka_celestial_asset_save(&clock,root,path)==HENKA_ERROR_PLATFORM);
    file=test_open(temporary,"rb"); CHECK(file!=NULL);
    CHECK(fgetc(file)==73 && fgetc(file)==EOF);
    { const int status=fclose(file); file=NULL; CHECK(status==0); }
    OK(henka_celestial_asset_load(root,path,&decoded)); CHECK(decoded.offset_seconds==initial.offset_seconds);
    CHECK(henka_celestial_asset_save(&clock,root,"../escape.hclk")!=HENKA_SUCCESS);
    file=test_open(path,"ab"); CHECK(file!=NULL); CHECK(fputc(1,file)==1);
    { const int status=fclose(file); file=NULL; CHECK(status==0); }
    CHECK(henka_celestial_asset_load(root,path,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    CHECK(decoded.offset_seconds==initial.offset_seconds);
    puts("HCLK: 10000 round trips, 416 bit flips, 52 truncations, semantic corruption and file checks passed");
    result=0;
cleanup:
    if (file) (void)fclose(file);
    if (owns_temp) (void)remove(temporary);
    if (owns_file) (void)remove(path);
    return result;
}
