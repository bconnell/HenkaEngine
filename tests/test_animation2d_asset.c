#include <henka/animation2d_asset.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
static void repair_crc(unsigned char* bytes,size_t size)
{
    uint32_t crc=UINT32_MAX;
    for (size_t i=0;i<size-4U;++i)
    {
        crc^=bytes[i];
        for (unsigned int j=0;j<8U;++j) crc=(crc>>1U)^((crc&1U)?UINT32_C(0xedb88320):0U);
    }
    for (unsigned int j=0;j<4U;++j) bytes[size-4U+j]=(unsigned char)((~crc)>>(8U*j));
}
int main(void)
{
    const henka_sprite2d_frame f[]={{1,5},{2,7},{3,9}};
    const henka_animation2d_state_def s[]={{1,f,2,HENKA_SPRITE2D_ONCE},{2,f+2,1,HENKA_SPRITE2D_LOOP}};
    henka_animation2d_transition rule={1,2,UINT64_MAX,1,2,INT32_MIN,true};
    const henka_animation2d_graph source={s,2,&rule,1};
    henka_sprite2d_frame frames[3]; henka_animation2d_state_def states[2]; henka_animation2d_transition rules[1];
    henka_animation2d_asset_storage storage={states,frames,rules,{2,3,1}};
    henka_animation2d_graph decoded={0}; henka_animation2d_asset_counts counts;
    unsigned char bytes[132],again[132]; size_t n=0,m=0;
    CHECK(henka_animation2d_asset_encode(&source,NULL,0,&n)==HENKA_SUCCESS && n==sizeof(bytes));
    memset(bytes,0xa5,sizeof(bytes));
    CHECK(henka_animation2d_asset_encode(&source,bytes,n-1,&m)==HENKA_ERROR_LIMIT && m==n);
    for (size_t i=0;i<n;++i) CHECK(bytes[i]==0xa5);
    CHECK(henka_animation2d_asset_encode(&source,bytes,n,&n)==HENKA_SUCCESS);
    CHECK(henka_animation2d_asset_inspect(bytes,n,&counts)==HENKA_SUCCESS && counts.states==2 && counts.frames==3 && counts.transitions==1);
    CHECK(henka_animation2d_asset_decode(bytes,n,&storage,&decoded)==HENKA_SUCCESS);
    CHECK(decoded.states[1].frames==frames+2 && rules[0].priority==INT32_MIN && rules[0].minimum_ticks==UINT64_MAX);
    CHECK(henka_animation2d_asset_encode(&decoded,again,sizeof(again),&m)==HENKA_SUCCESS && m==n && !memcmp(bytes,again,n));
    for (size_t i=0;i<n;++i)
    {
        CHECK(henka_animation2d_asset_decode(bytes,i,&storage,&decoded)!=HENKA_SUCCESS);
        for (unsigned int bit=0;bit<8;++bit)
        {
            bytes[i]^=(unsigned char)(1U<<bit);
            CHECK(henka_animation2d_asset_decode(bytes,n,&storage,&decoded)==HENKA_ERROR_ASSET_SOURCE);
            bytes[i]^=(unsigned char)(1U<<bit);
        }
    }
    const size_t offsets[]={4U,8U,12U,16U,20U,28U,32U,36U,52U,60U,88U,96U,112U,124U};
    for (size_t i=0;i<sizeof(offsets)/sizeof(offsets[0]);++i)
    {
        memcpy(again,bytes,n);
        again[offsets[i]]=(unsigned char)(offsets[i]==112U ? 2U : (offsets[i]==36U || offsets[i]==52U || offsets[i]==60U) ? 0U : 255U);
        repair_crc(again,n);
        CHECK(henka_animation2d_asset_decode(again,n,&storage,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    }
    storage.capacity.frames=2;
    CHECK(henka_animation2d_asset_decode(bytes,n,&storage,&decoded)==HENKA_ERROR_LIMIT);
    storage.capacity.frames=3;
    CHECK(henka_animation2d_asset_decode(bytes,n,&storage,(henka_animation2d_graph*)(void*)states)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_animation2d_asset_encode(&decoded,again,sizeof(again),&m)==HENKA_SUCCESS && !memcmp(bytes,again,n));
    for (int i=0;i<10000;++i)
    {
        rule.priority=i-5000;
        CHECK(henka_animation2d_asset_encode(&source,bytes,n,&n)==HENKA_SUCCESS);
        CHECK(henka_animation2d_asset_decode(bytes,n,&storage,&decoded)==HENKA_SUCCESS && rules[0].priority==rule.priority);
        CHECK(henka_animation2d_asset_encode(&decoded,again,n,&m)==HENKA_SUCCESS && !memcmp(bytes,again,n));
    }
    puts("HAG2: 10000 round trips, 1056 bit flips, 132 truncations, 14 checksum-valid semantic mutations, capacity and overlap checks passed");
    return 0;
}
