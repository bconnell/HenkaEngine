#include <henka/engine.h>
#include <henka/assets.h>
#include <henka/persistence.h>
#include <henka/scene.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(e) do { if (!(e)) { fprintf(stderr, "terrain-material:%d: %s\n", __LINE__, #e); return 1; } } while (0)
#define OK(e) REQUIRE((e) == HENKA_SUCCESS)

static bool same_layer(const henka_material_layer* a,const henka_material_layer* b)
{
    return a->base_color.x==b->base_color.x && a->base_color.y==b->base_color.y &&
        a->base_color.z==b->base_color.z && a->base_color.w==b->base_color.w &&
        a->base_color_texture==b->base_color_texture && a->normal_texture==b->normal_texture &&
        a->metallic_roughness_texture==b->metallic_roughness_texture &&
        a->metallic==b->metallic && a->roughness==b->roughness &&
        a->texture_scale_meters==b->texture_scale_meters && a->normal_scale==b->normal_scale;
}

static bool write_pixel(const char* path)
{
    const unsigned char ppm[]={'P','6','\n','1',' ','1','\n','2','5','5','\n',127,166,201};
    FILE* f=NULL;
#if defined(_WIN32)
    if (fopen_s(&f,path,"wb")!=0) return false;
#else
    f=fopen(path,"wb");
#endif
    if (!f) return false;
    bool ok=fwrite(ppm,1,sizeof(ppm),f)==sizeof(ppm);
    return fclose(f)==0 && ok;
}

int main(void)
{
    static const char root[]="build/test_tmp/terrain-material-root";
    static const char peer[]="build/test_tmp/terrain-material-peer";
    static const char src[]="build/test_tmp/terrain-material-root/pixel.ppm";
    static const char peer_src[]="build/test_tmp/terrain-material-peer/pixel.ppm";
    static const char material_path[]="build/test_tmp/terrain-material-root/terrain.material";
    static const char wrong_path[]="build/test_tmp/terrain-material-root/wrong.material";
    OK(henka_path_ensure_parent_directory(src)); OK(henka_path_ensure_parent_directory(peer_src));
    REQUIRE(write_pixel(src) && write_pixel(peer_src));
    (void)remove(material_path); (void)remove(wrong_path);
    henka_engine_config cfg={0};
    cfg.application_name="Terrain material persistence";cfg.window_width=320;cfg.window_height=240;cfg.asset_base_path=".";
    henka_engine* engine=NULL;OK(henka_engine_create(&cfg,&engine));
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_material authored=henka_material_terrain_default();
    OK(henka_assets_load_shader(assets,"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&authored.shader));
    henka_texture_descriptor color=henka_texture_descriptor_default_color();
    henka_texture_descriptor normal=henka_texture_descriptor_default_data();
    normal.usage=HENKA_TEXTURE_USAGE_NORMAL;
    henka_texture_descriptor mr=henka_texture_descriptor_default_data();
    mr.usage=HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS;
    henka_texture *color_tex=NULL,*normal_tex=NULL,*mr_tex=NULL,*peer_tex=NULL;
    OK(henka_assets_load_project_texture(assets,root,"pixel.ppm",&color,&color_tex));
    OK(henka_assets_load_project_texture(assets,root,"pixel.ppm",&normal,&normal_tex));
    OK(henka_assets_load_project_texture(assets,root,"pixel.ppm",&mr,&mr_tex));
    OK(henka_assets_load_project_texture(assets,peer,"pixel.ppm",&color,&peer_tex));
    REQUIRE(peer_tex!=color_tex);
    for (size_t i=0;i<HENKA_MATERIAL_TERRAIN_LAYER_COUNT;++i)
    {
        henka_material_layer* l=&authored.terrain_layers[i];
        float v=(float)i;
        l->base_color=(henka_vec4){.11f+.09f*v,.21f+.07f*v,.09f+.05f*v,1.f};
        l->metallic=.03f*v;l->roughness=.33f+.11f*v;l->texture_scale_meters=.37f+1.13f*v;l->normal_scale=.22f+.39f*v;
        l->base_color_texture=color_tex;l->normal_texture=normal_tex;l->metallic_roughness_texture=mr_tex;
    }
    /* Empty optional sources are explicit, instead of inheriting template
       pointers. Use a mix of all-present and absent layered texture slots. */
    authored.terrain_layers[2].normal_texture=NULL;
    authored.terrain_layers[3].metallic_roughness_texture=NULL;
    OK(henka_material_validate(&authored));
    OK(henka_assets_save_native_material_file(assets,root,"terrain.material",&authored));
    henka_material_asset* asset=NULL;OK(henka_assets_load_native_material_asset(assets,root,"terrain.material",&authored,&asset));
    henka_material loaded=henka_material_default();OK(henka_assets_get_material_asset_material(asset,&loaded));
    REQUIRE(loaded.terrain_layers_enabled);
    for(size_t i=0;i<HENKA_MATERIAL_TERRAIN_LAYER_COUNT;++i) REQUIRE(same_layer(&authored.terrain_layers[i],&loaded.terrain_layers[i]));
    henka_material_dependency_info dependencies={0};OK(henka_assets_get_material_asset_dependencies(asset,&dependencies));REQUIRE(dependencies.dependency_count==10U);
    henka_settings* encoded=NULL;OK(henka_assets_encode_native_material_settings(assets,&authored,&encoded));
    REQUIRE(henka_settings_get_int(encoded,"material.file_version",0)==3);
    henka_material decoded=henka_material_default();OK(henka_assets_decode_native_material_settings_in_root(assets,root,encoded,&authored,&decoded));
    REQUIRE(decoded.terrain_layers_enabled);
    for(size_t i=0;i<HENKA_MATERIAL_TERRAIN_LAYER_COUNT;++i) REQUIRE(same_layer(&authored.terrain_layers[i],&decoded.terrain_layers[i]));
    /* A downgraded version tag cannot silently discard authored terrain
       fields in a native file. Reject without publishing an asset. */
    const char* downgraded="build/test_tmp/terrain-material-root/downgraded.material";
    OK(henka_settings_set_int(encoded,"material.file_version",2));
    OK(henka_settings_save_file(encoded,downgraded));
    henka_material_asset* rejected=NULL;
    REQUIRE(henka_assets_load_native_material_asset(assets,root,"downgraded.material",&authored,&rejected)!=HENKA_SUCCESS && rejected==NULL);
    (void)remove(downgraded);
    OK(henka_settings_set_int(encoded,"material.file_version",3));
    OK(henka_settings_set_string(encoded,"part.0.material.terrain_layer.4.roughness","0.5"));
    OK(henka_settings_save_file(encoded,downgraded));
    REQUIRE(henka_assets_load_native_material_asset(assets,root,"downgraded.material",&authored,&rejected)!=HENKA_SUCCESS && rejected==NULL);
    (void)remove(downgraded);
    OK(henka_settings_remove(encoded,"part.0.material.terrain_layer.4.roughness"));
    OK(henka_settings_remove(encoded,"part.0.material.terrain_layer.2.texture_scale_meters"));
    henka_material unchanged=decoded;
    REQUIRE(henka_assets_decode_native_material_settings_in_root(assets,root,encoded,&authored,&decoded)!=HENKA_SUCCESS);
    REQUIRE(memcmp(&unchanged,&decoded,sizeof(decoded))==0);
    henka_settings_destroy(encoded);encoded=NULL;
    henka_material wrong=authored;wrong.terrain_layers[1].base_color_texture=peer_tex;
    REQUIRE(henka_assets_save_native_material_file(assets,root,"wrong.material",&wrong)!=HENKA_SUCCESS);
    FILE* f=NULL;
#if defined(_WIN32)
    (void)fopen_s(&f,wrong_path,"rb");
#else
    f=fopen(wrong_path,"rb");
#endif
    if (f) {fclose(f);REQUIRE(false);}
    henka_material ordinary=henka_material_default();ordinary.shader=authored.shader;
    OK(henka_assets_encode_native_material_settings(assets,&ordinary,&encoded));
    REQUIRE(henka_settings_get_int(encoded,"material.file_version",0)==2);
    OK(henka_assets_decode_native_material_settings_in_root(assets,root,encoded,&authored,&decoded));
    REQUIRE(!decoded.terrain_layers_enabled);
    henka_settings_destroy(encoded);
    henka_engine_destroy(engine);
    (void)remove(material_path);(void)remove(src);(void)remove(peer_src);
    puts("PASS exact native terrain material scalar/texture round trip, ownership, malformed-state rollback and legacy v2 compatibility.");
    return 0;
}
