#include <henka/texture.h>

#include <float.h>
#include <math.h>
#include <stdio.h>

#define CHECK(expression) do { if (!(expression)) { fprintf(stderr,"line %d: %s\n",__LINE__,#expression); return 1; } } while (0)

static bool same(henka_texture_descriptor a,henka_texture_descriptor b)
{
    return a.color_space==b.color_space && a.min_filter==b.min_filter && a.mag_filter==b.mag_filter &&
        a.wrap_u==b.wrap_u && a.wrap_v==b.wrap_v && a.generate_mipmaps==b.generate_mipmaps &&
        a.vertical_flip==b.vertical_flip && a.usage==b.usage && a.anisotropy==b.anisotropy;
}

int main(void)
{
    const henka_texture_descriptor color=henka_texture_descriptor_default_color();
    const henka_texture_descriptor data=henka_texture_descriptor_default_data();
    const henka_texture_descriptor normal=henka_texture_descriptor_default_normal();
    henka_texture_descriptor candidate,out;
    CHECK(henka_texture_descriptor_validate(&color)==HENKA_SUCCESS);
    CHECK(henka_texture_descriptor_validate(&data)==HENKA_SUCCESS);
    CHECK(henka_texture_descriptor_validate(&normal)==HENKA_SUCCESS);
    CHECK(henka_texture_descriptor_normalize(NULL,&out)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_texture_descriptor_normalize(&color,NULL)==HENKA_ERROR_INVALID_ARGUMENT);
    for (unsigned int i=0U;i<100000U;++i)
    {
        candidate=color;
        candidate.anisotropy=(float)i/3137.0f;
        const float bounded=fminf(candidate.anisotropy,16.0f);
        const float expected=floorf(bounded*1000.0f+0.5f)/1000.0f;
        CHECK(henka_texture_descriptor_normalize(&candidate,&out)==HENKA_SUCCESS);
        CHECK(out.anisotropy==expected);
        candidate.anisotropy=expected;
        CHECK(same(candidate,out));
        CHECK(henka_texture_descriptor_normalize(&out,&out)==HENKA_SUCCESS && same(candidate,out));
    }
    candidate=color; candidate.anisotropy=FLT_MAX;
    CHECK(henka_texture_descriptor_normalize(&candidate,&out)==HENKA_SUCCESS && out.anisotropy==16.0f);
    candidate.anisotropy=-0.0f;
    CHECK(henka_texture_descriptor_normalize(&candidate,&out)==HENKA_SUCCESS && out.anisotropy==0.0f && !signbit(out.anisotropy));
    const henka_texture_descriptor saved=normal;
    out=saved;
#define REJECT(field,value) do { candidate=color; candidate.field=(value); CHECK(henka_texture_descriptor_normalize(&candidate,&out)==HENKA_ERROR_INVALID_ARGUMENT && same(out,saved)); } while (0)
    REJECT(color_space,(henka_texture_color_space)-1);
    REJECT(min_filter,(henka_texture_filter)-1);
    REJECT(mag_filter,(henka_texture_filter)-1);
    REJECT(wrap_u,(henka_texture_wrap)-1);
    REJECT(wrap_v,(henka_texture_wrap)-1);
    REJECT(usage,(henka_texture_usage)-1);
    REJECT(color_space,(henka_texture_color_space)99);
    REJECT(min_filter,(henka_texture_filter)99);
    REJECT(mag_filter,HENKA_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR);
    REJECT(wrap_u,(henka_texture_wrap)99);
    REJECT(wrap_v,(henka_texture_wrap)99);
    REJECT(usage,(henka_texture_usage)99);
    REJECT(generate_mipmaps,false);
    REJECT(usage,HENKA_TEXTURE_USAGE_NORMAL);
    REJECT(usage,HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS);
    REJECT(usage,HENKA_TEXTURE_USAGE_OCCLUSION);
    REJECT(usage,HENKA_TEXTURE_USAGE_GENERIC_DATA);
    REJECT(anisotropy,-1.0f);
    REJECT(anisotropy,NAN);
    REJECT(anisotropy,INFINITY);
    REJECT(anisotropy,-INFINITY);
#undef REJECT
    candidate=data; candidate.usage=HENKA_TEXTURE_USAGE_UI;
    CHECK(henka_texture_descriptor_normalize(&candidate,&out)==HENKA_ERROR_INVALID_ARGUMENT && same(out,saved));
    puts("texture descriptors: 100000 normalization/idempotence cases plus defaults, bounds and rollback passed");
    return 0;
}
