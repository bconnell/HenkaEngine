#include "capture_options.h"
#include <stdio.h>
#include <string.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr,"capture option contract failed at %d: %s\n",__LINE__,#c); return 1; } } while (0)
int main(void)
{
    const char* const views[] = {"wide", "close"};
    const struct { const char* text; sandbox3d_realism_reference_kind kind; } kinds[] = {
        {"lighting", SANDBOX3D_REALISM_REFERENCE_KIND_LIGHTING}, {"hdr",SANDBOX3D_REALISM_REFERENCE_KIND_HDR},
        {"sss",SANDBOX3D_REALISM_REFERENCE_KIND_SSS}, {"ssgi",SANDBOX3D_REALISM_REFERENCE_KIND_SSGI},
        {"ssgi_motion",SANDBOX3D_REALISM_REFERENCE_KIND_SSGI_MOTION}, {"ssgi_performance",SANDBOX3D_REALISM_REFERENCE_KIND_SSGI_PERFORMANCE},
        {"normal_map",SANDBOX3D_REALISM_REFERENCE_KIND_NORMAL_MAP}, {"color_space",SANDBOX3D_REALISM_REFERENCE_KIND_COLOR_SPACE},
        {"energy",SANDBOX3D_REALISM_REFERENCE_KIND_ENERGY}, {"ibl",SANDBOX3D_REALISM_REFERENCE_KIND_IBL},
        {"ibl_normal",SANDBOX3D_REALISM_REFERENCE_KIND_IBL_NORMAL_COLOR}, {"ibl_diffuse",SANDBOX3D_REALISM_REFERENCE_KIND_IBL_DIFFUSE_ONLY},
        {"ibl_specular",SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SPECULAR_ONLY}, {"ibl_simple",SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SIMPLE_ENVIRONMENT},
        {"ibl_empty",SANDBOX3D_REALISM_REFERENCE_KIND_IBL_EMPTY_ENVIRONMENT}, {"ibl_rotation",SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ROTATION},
        {"ibl_mip",SANDBOX3D_REALISM_REFERENCE_KIND_IBL_MIP}, {"ibl_ordinary_mip",SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ORDINARY_MIP},
        {"scene_probe",SANDBOX3D_REALISM_REFERENCE_KIND_SCENE_PROBE}
    };
    const struct { sandbox3d_realism_reference_kind kind; henka_ibl_diagnostic_mode mode; const char* label; } ibl[] = {
        {SANDBOX3D_REALISM_REFERENCE_KIND_IBL,HENKA_IBL_DIAGNOSTIC_NONE,"none"},
        {SANDBOX3D_REALISM_REFERENCE_KIND_IBL_NORMAL_COLOR,HENKA_IBL_DIAGNOSTIC_NORMAL_COLOR,"normal_color"},
        {SANDBOX3D_REALISM_REFERENCE_KIND_IBL_DIFFUSE_ONLY,HENKA_IBL_DIAGNOSTIC_DIFFUSE_ONLY,"diffuse_only"},
        {SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SPECULAR_ONLY,HENKA_IBL_DIAGNOSTIC_SPECULAR_ONLY,"specular_only"},
        {SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SIMPLE_ENVIRONMENT,HENKA_IBL_DIAGNOSTIC_SIMPLE_ENVIRONMENT,"simple_environment"},
        {SANDBOX3D_REALISM_REFERENCE_KIND_IBL_EMPTY_ENVIRONMENT,HENKA_IBL_DIAGNOSTIC_EMPTY_ENVIRONMENT,"empty_environment"},
        {SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ROTATION,HENKA_IBL_DIAGNOSTIC_NONE,"environment_rotation"},
        {SANDBOX3D_REALISM_REFERENCE_KIND_IBL_MIP,HENKA_IBL_DIAGNOSTIC_SPECULAR_ONLY,"forced_prefilter_mip"},
        {SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ORDINARY_MIP,HENKA_IBL_DIAGNOSTIC_NONE,"none"}
    };
    const char* const invalid[] = {NULL,"","IBL","ibl_typo","pbr","wide ","-inf","nan","16.1","-16.1","1x"};
    sandbox3d_terrain_capture_view terrain=SANDBOX3D_TERRAIN_CAPTURE_VIEW_WIDE;
    sandbox3d_physics_capture_view physics=SANDBOX3D_PHYSICS_CAPTURE_VIEW_WIDE;
    sandbox3d_showcase_capture_view show=SANDBOX3D_SHOWCASE_CAPTURE_VIEW_WIDE;
    sandbox3d_realism_reference_capture_view view=SANDBOX3D_REALISM_REFERENCE_CAPTURE_VIEW_WIDE;
    sandbox3d_realism_reference_kind kind=SANDBOX3D_REALISM_REFERENCE_KIND_PBR;
    sandbox3d_sss_reference_variant variant=SANDBOX3D_SSS_REFERENCE_VARIANT_OPAQUE;
    float exposure=0.0f;
    CHECK(sandbox3d_parse_terrain_capture_view("wide",&terrain)&&terrain==SANDBOX3D_TERRAIN_CAPTURE_VIEW_WIDE);
    CHECK(sandbox3d_parse_terrain_capture_view("corner",&terrain)&&terrain==SANDBOX3D_TERRAIN_CAPTURE_VIEW_CORNER);
    CHECK(sandbox3d_parse_terrain_capture_view("close",&terrain)&&terrain==SANDBOX3D_TERRAIN_CAPTURE_VIEW_CLOSE);
    CHECK(sandbox3d_parse_showcase_capture_view("wide",&show)&&show==SANDBOX3D_SHOWCASE_CAPTURE_VIEW_WIDE);
    CHECK(sandbox3d_parse_showcase_capture_view("front",&show)&&show==SANDBOX3D_SHOWCASE_CAPTURE_VIEW_FRONT);
    CHECK(sandbox3d_parse_showcase_capture_view("three-quarter",&show)&&show==SANDBOX3D_SHOWCASE_CAPTURE_VIEW_THREE_QUARTER);
    CHECK(sandbox3d_parse_showcase_capture_view("profile",&show)&&show==SANDBOX3D_SHOWCASE_CAPTURE_VIEW_PROFILE);
    for(size_t i=0;i<sizeof(views)/sizeof(views[0]);++i){
        CHECK(sandbox3d_parse_physics_capture_view(views[i],&physics)&&physics==(sandbox3d_physics_capture_view)i);
        CHECK(sandbox3d_parse_realism_reference_capture_view(views[i],&view)&&view==(sandbox3d_realism_reference_capture_view)i);
    }
    for(size_t i=0;i<sizeof(kinds)/sizeof(kinds[0]);++i){
        CHECK(sandbox3d_parse_realism_reference_kind(kinds[i].text,&kind)&&kind==kinds[i].kind);
        bool expected=false;for(size_t j=0;j<sizeof(ibl)/sizeof(ibl[0]);++j)if(kind==ibl[j].kind)expected=true;
        CHECK(sandbox3d_is_ibl_reference_kind(kind)==expected);
    }
    for(size_t i=0;i<sizeof(ibl)/sizeof(ibl[0]);++i){
        CHECK(sandbox3d_get_ibl_diagnostic_mode(ibl[i].kind)==ibl[i].mode);
        CHECK(strcmp(sandbox3d_ibl_diagnostic_label(ibl[i].kind),ibl[i].label)==0);
    }
    CHECK(!sandbox3d_is_ibl_reference_kind(SANDBOX3D_REALISM_REFERENCE_KIND_PBR));
    CHECK(sandbox3d_get_ibl_diagnostic_mode(SANDBOX3D_REALISM_REFERENCE_KIND_SSGI)==HENKA_IBL_DIAGNOSTIC_NONE);
    CHECK(strcmp(sandbox3d_ibl_diagnostic_label(SANDBOX3D_REALISM_REFERENCE_KIND_SSGI),"none")==0);
    CHECK(sandbox3d_parse_sss_reference_variant("opaque",&variant)&&variant==SANDBOX3D_SSS_REFERENCE_VARIANT_OPAQUE);
    CHECK(sandbox3d_parse_sss_reference_variant("thin",&variant)&&variant==SANDBOX3D_SSS_REFERENCE_VARIANT_THIN);
    CHECK(sandbox3d_parse_sss_reference_variant("thick",&variant)&&variant==SANDBOX3D_SSS_REFERENCE_VARIANT_THICK);
    CHECK(strcmp(sandbox3d_sss_reference_variant_name(SANDBOX3D_SSS_REFERENCE_VARIANT_OPAQUE),"opaque")==0);
    CHECK(strcmp(sandbox3d_sss_reference_variant_name(SANDBOX3D_SSS_REFERENCE_VARIANT_THIN),"thin")==0);
    CHECK(strcmp(sandbox3d_sss_reference_variant_name(variant),"thick")==0);
    CHECK(strcmp(sandbox3d_sss_reference_variant_name((sandbox3d_sss_reference_variant)99),"invalid")==0);
    CHECK(sandbox3d_parse_capture_exposure("-16",&exposure)&&exposure==-16.0f);
    CHECK(sandbox3d_parse_capture_exposure("16",&exposure)&&exposure==16.0f);
    CHECK(sandbox3d_parse_capture_exposure("0.5",&exposure)&&exposure==0.5f);
    for(size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i){
        CHECK(!sandbox3d_parse_terrain_capture_view(invalid[i],&terrain)&&terrain==SANDBOX3D_TERRAIN_CAPTURE_VIEW_CLOSE);
        CHECK(!sandbox3d_parse_physics_capture_view(invalid[i],&physics)&&physics==SANDBOX3D_PHYSICS_CAPTURE_VIEW_CLOSE);
        CHECK(!sandbox3d_parse_showcase_capture_view(invalid[i],&show)&&show==SANDBOX3D_SHOWCASE_CAPTURE_VIEW_PROFILE);
        CHECK(!sandbox3d_parse_realism_reference_capture_view(invalid[i],&view)&&view==SANDBOX3D_REALISM_REFERENCE_CAPTURE_VIEW_CLOSE);
        CHECK(!sandbox3d_parse_realism_reference_kind(invalid[i],&kind)&&kind==SANDBOX3D_REALISM_REFERENCE_KIND_SCENE_PROBE);
        CHECK(!sandbox3d_parse_sss_reference_variant(invalid[i],&variant)&&variant==SANDBOX3D_SSS_REFERENCE_VARIANT_THICK);
        CHECK(!sandbox3d_parse_capture_exposure(invalid[i],&exposure)&&exposure==0.5f);
    }
    CHECK(!sandbox3d_parse_terrain_capture_view("wide",NULL)&&!sandbox3d_parse_physics_capture_view("wide",NULL));
    CHECK(!sandbox3d_parse_showcase_capture_view("wide",NULL)&&!sandbox3d_parse_realism_reference_capture_view("wide",NULL));
    CHECK(!sandbox3d_parse_realism_reference_kind("ibl",NULL)&&!sandbox3d_parse_sss_reference_variant("thin",NULL));
    CHECK(!sandbox3d_parse_capture_exposure("0",NULL));
    puts("capture options contract passed");
    return 0;
}
