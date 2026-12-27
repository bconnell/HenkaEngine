/* GNU/LLVM linker allocation interception keeps malformed container tests
 * bounded even when the original parser requests an unreasonable allocation. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ktx.h>
#include "../engine/src/henka_internal.h"
#include <henka/memory.h>

static bool guard;
static size_t rejected;
void* __real_malloc(size_t n);
void* __wrap_malloc(size_t n)
{
    if (guard && n>1024U*1024U)
    {
        rejected=n;
        return NULL;
    }
    return __real_malloc(n);
}

static void write_le32(unsigned char* p,uint32_t n)
{
    for (unsigned i=0;i<4U;++i) p[i]=(unsigned char)(n>>(8U*i));
}
static void write_le64(unsigned char* p,uint64_t n)
{
    for (unsigned i=0;i<8U;++i) p[i]=(unsigned char)(n>>(8U*i));
}

static unsigned char* fixture(bool deflate,size_t* n)
{
    ktxTextureCreateInfo c={0};
    ktxTexture2* t=NULL;
    ktx_uint8_t* bytes=NULL;
    ktx_size_t count=0U;
    unsigned char pixels[64];
    memset(pixels,0x70,sizeof(pixels));
    c.vkFormat=37U; /* RGBA8 UNORM */
    c.baseWidth=4U;c.baseHeight=4U;c.baseDepth=1U;c.numDimensions=2U;
    c.numLevels=1U;c.numLayers=1U;c.numFaces=1U;
    assert(ktxTexture2_Create(&c,KTX_TEXTURE_CREATE_ALLOC_STORAGE,&t)==KTX_SUCCESS);
    assert(ktxTexture_SetImageFromMemory(ktxTexture(t),0U,0U,0U,pixels,sizeof(pixels))==KTX_SUCCESS);
    if (deflate) assert(ktxTexture2_DeflateZstd(t,1U)==KTX_SUCCESS);
    assert(ktxTexture_WriteToMemory(ktxTexture(t),&bytes,&count)==KTX_SUCCESS);
    ktxTexture_Destroy(ktxTexture(t));
    *n=count;
    return bytes;
}

static void test_valid(bool deflate)
{
    size_t size=0U,out_size=0U;
    unsigned char* source=fixture(deflate,&size);
    unsigned char* out=NULL;
    int w=0,h=0;
    bool srgb=false;
    assert(henka_ktx2_decode_rgba8(source,size,&out,&out_size,&w,&h,&srgb)==HENKA_SUCCESS);
    assert(w==4 && h==4 && out_size==64U && !srgb);
    for (size_t i=0;i<out_size;++i) assert(out[i]==0x70);
    henka_free(out);
    henka_ktx2_upload upload={0};
    assert(henka_ktx2_prepare_upload(source,size,HENKA_TEXTURE_USAGE_COLOR,
        HENKA_TEXTURE_COLOR_SPACE_LINEAR,0U,&upload)==HENKA_SUCCESS);
    assert(upload.data_size==64U && upload.level_count==1U && !upload.compressed);
    for (size_t i=0;i<upload.data_size;++i) assert(upload.data[i]==0x70);
    henka_ktx2_upload_dispose(&upload);
    free(source);
}

static void reject_before_large_allocation(const unsigned char* source,size_t size)
{
    unsigned char* out=NULL;
    size_t out_size=0U;
    int w=0,h=0;
    bool srgb=false;
    guard=true;
    rejected=0U;
    const henka_result decoded=henka_ktx2_decode_rgba8(source,size,&out,&out_size,&w,&h,&srgb);
    guard=false;
    if (rejected) fprintf(stderr,"Decode attempted unadmitted allocation: %zu bytes.\n",rejected);
    assert(decoded==HENKA_ERROR_ASSET_SOURCE && rejected==0U && !out && !out_size);
    henka_ktx2_upload upload={0};
    guard=true;
    rejected=0U;
    const henka_result prepared=henka_ktx2_prepare_upload(source,size,HENKA_TEXTURE_USAGE_COLOR,
        HENKA_TEXTURE_COLOR_SPACE_LINEAR,0U,&upload);
    guard=false;
    if (rejected) fprintf(stderr,"Upload attempted unadmitted allocation: %zu bytes.\n",rejected);
    assert(prepared==HENKA_ERROR_ASSET_SOURCE && rejected==0U && !upload.data && !upload.data_size);
}

int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    test_valid(false);test_valid(true);
    size_t size=0U;
    unsigned char* source=fixture(false,&size);
    /* Well-formed fixture with only a corrupt DFD length. The real prior
     * decoder attempted to allocate 32 MiB from a 316-byte file. */
    write_le32(source+52U,32U*1024U*1024U);
    reject_before_large_allocation(source,size);
    free(source);
    source=fixture(true,&size);
    /* A short deflated fixture must not drive a 1 GiB inflation allocation. */
    write_le64(source+96U,UINT64_C(1073741824));
    reject_before_large_allocation(source,size);
    free(source);
    source=fixture(false,&size);
    write_le64(source+80U,UINT64_MAX-3U);
    reject_before_large_allocation(source,size);
    free(source);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("KTX2 encoded range and inflated allocation admission PASS");
    return 0;
}
