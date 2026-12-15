#include <henka/tileset2d_asset.h>
#include <henka/memory.h>
#include <stdio.h>
#include <string.h>

static bool parse_unsigned(const char* text,uint64_t maximum,uint64_t* out)
{
    uint64_t n=0U;
    if (!text || !*text || !out) return false;
    for (size_t i=0U;text[i];++i)
    {
        if (i>=20U || text[i]<'0' || text[i]>'9') return false;
        const uint64_t d=(uint64_t)(text[i]-'0');
        if (d>maximum || n>(maximum-d)/10U) return false;
        n=n*10U+d;
    }
    *out=n;return true;
}
static bool parse_priority(const char* text,int32_t* out)
{
    if (!text || !*text) return false;
    const bool negative=text[0]=='-';
    uint64_t magnitude;
    if (!parse_unsigned(text+(negative?1U:0U),negative?UINT64_C(2147483648):INT32_MAX,&magnitude))
        return false;
    *out=(int32_t)(negative?-(int64_t)magnitude:(int64_t)magnitude);
    return true;
}
static void usage(void)
{
    fputs("Usage: henka_tileset2d_tool <root> <metadata.h2ts> command [arguments]\n"
        "  create <atlas-width> <atlas-height> <tile-width> <tile-height>\n"
        "  inspect\n"
        "  collision <tile-id> <decimal-mask> <none|solid|trigger|one-way>\n"
        "  add-rule <terrain> <variant> <required-mask> <forbidden-mask> <priority> <weight>\n"
        "  remove-rule <1-based-rule-index>\n"
        "  seed <uint64>\n",stderr);
}
static void inspect(const henka_tileset2d_asset* a)
{
    const henka_tileset2d_header h=a->header;
    printf("Atlas %u x %u | tiles %u x %u | seed %llu\n",
        (unsigned)h.texture_width,(unsigned)h.texture_height,(unsigned)h.tile_width,
        (unsigned)h.tile_height,(unsigned long long)h.seed);
    for (size_t i=0U;i<h.collision_count;++i)
    {
        const henka_tileset2d_collision c=a->collisions[i];
        printf("Collision tile %llu mask %lu %s\n",(unsigned long long)c.tile,
            (unsigned long)c.layer,c.trigger?"trigger":c.one_way?"one-way":"solid");
    }
    for (size_t i=0U;i<h.rule_count;++i)
    {
        const henka_tilemap2d_rule r=a->rules[i];
        printf("Rule %zu: %llu -> %llu require %u forbid %u priority %ld weight %lu\n",i+1U,
            (unsigned long long)r.terrain,(unsigned long long)r.variant,(unsigned)r.required,
            (unsigned)r.forbidden,(long)r.priority,(unsigned long)r.weight);
    }
}
static bool edit_collision(henka_tileset2d_asset* a,henka_tileset2d_collision* cells,char** argv)
{
    uint64_t id,mask;
    if (!parse_unsigned(argv[4],HENKA_TILEMAP2D_MAX_RECT_CELLS,&id) || !id ||
        !parse_unsigned(argv[5],UINT32_MAX,&mask)) return false;
    const bool none=strcmp(argv[6],"none")==0,solid=strcmp(argv[6],"solid")==0;
    const bool trigger=strcmp(argv[6],"trigger")==0,one_way=strcmp(argv[6],"one-way")==0;
    const uint64_t tile_count=(uint64_t)(a->header.texture_width/a->header.tile_width)*
        (a->header.texture_height/a->header.tile_height);
    if (id>tile_count || (none?mask!=0U:(!mask || !(solid || trigger || one_way)))) return false;
    size_t n=a->header.collision_count,at=0U;
    while (at<n && cells[at].tile<id) ++at;
    const bool exists=at<n && cells[at].tile==id;
    if (none)
    {
        if (exists) {memmove(cells+at,cells+at+1U,(n-at-1U)*sizeof(*cells));--a->header.collision_count;}
        return true;
    }
    if (!exists)
    {
        if (n==HENKA_TILESET2D_MAX_COLLISIONS) return false;
        memmove(cells+at+1U,cells+at,(n-at)*sizeof(*cells));
        ++a->header.collision_count;
    }
    cells[at]=(henka_tileset2d_collision){id,(uint32_t)mask,trigger,one_way};
    return true;
}
static bool edit_add_rule(henka_tileset2d_asset* a,henka_tilemap2d_rule* rules,char** argv)
{
    uint64_t terrain,variant,required,forbidden,weight;
    int32_t priority;
    if (a->header.rule_count==HENKA_TILEMAP2D_MAX_RULES ||
        !parse_unsigned(argv[4],HENKA_TILEMAP2D_MAX_RECT_CELLS,&terrain) || !terrain ||
        !parse_unsigned(argv[5],HENKA_TILEMAP2D_MAX_RECT_CELLS,&variant) || !variant ||
        !parse_unsigned(argv[6],UINT8_MAX,&required) ||
        !parse_unsigned(argv[7],UINT8_MAX,&forbidden) || (required&forbidden) ||
        !parse_priority(argv[8],&priority) || !parse_unsigned(argv[9],UINT32_MAX,&weight) || !weight)
        return false;
    size_t at=0U,n=a->header.rule_count;
    while (at<n && rules[at].terrain<=terrain) ++at;
    memmove(rules+at+1U,rules+at,(n-at)*sizeof(*rules));
    rules[at]=(henka_tilemap2d_rule){terrain,variant,(uint8_t)required,(uint8_t)forbidden,priority,(uint32_t)weight};
    ++a->header.rule_count;
    return true;
}
int main(int argc,char** argv)
{
    if (argc<4 || !argv[1][0] || !argv[2][0]) {usage();return 2;}
    const char* root=argv[1];const char* path=argv[2];const char* command=argv[3];
    const size_t length=strlen(path);
    if (length<5U || strcmp(path+length-5U,".h2ts")!=0) {usage();return 2;}
    unsigned char* bytes=henka_malloc(HENKA_TILESET2D_ASSET_MAX_BYTES);
    unsigned char* original_bytes=NULL;
    henka_tileset2d_loaded* loaded=NULL;
    henka_tileset2d_collision* collisions=NULL;
    henka_tilemap2d_rule* rules=NULL;
    henka_result r=HENKA_ERROR_OUT_OF_MEMORY;
    if (!bytes) goto cleanup;
    if (strcmp(command,"create")==0)
    {
        uint64_t w,h,tw,th;
        r=HENKA_ERROR_INVALID_ARGUMENT;
        if (argc!=8 || !parse_unsigned(argv[4],16384,&w) || !parse_unsigned(argv[5],16384,&h) ||
            !parse_unsigned(argv[6],16384,&tw) || !parse_unsigned(argv[7],16384,&th)) goto cleanup;
        const henka_tileset2d_asset a={{(uint32_t)w,(uint32_t)h,(uint32_t)tw,(uint32_t)th,0U,0U,0U},NULL,NULL};
        r=henka_tileset2d_asset_create_file(&a,root,path,bytes,HENKA_TILESET2D_ASSET_MAX_BYTES);
        if (r==HENKA_SUCCESS) inspect(&a);
        goto cleanup;
    }
    r=henka_tileset2d_open(root,path,&loaded);
    if (r!=HENKA_SUCCESS) goto cleanup;
    const henka_tileset2d_asset* original=henka_tileset2d_view(loaded);
    if (strcmp(command,"inspect")==0 && argc==4) {inspect(original);goto cleanup;}
    original_bytes=henka_malloc(HENKA_TILESET2D_ASSET_MAX_BYTES);
    collisions=henka_calloc(HENKA_TILESET2D_MAX_COLLISIONS,sizeof(*collisions));
    rules=henka_calloc(HENKA_TILEMAP2D_MAX_RULES,sizeof(*rules));
    if (!original_bytes || !collisions || !rules) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    henka_tileset2d_asset a={original->header,collisions,rules};
    if (a.header.collision_count) memcpy(collisions,original->collisions,a.header.collision_count*sizeof(*collisions));
    if (a.header.rule_count) memcpy(rules,original->rules,a.header.rule_count*sizeof(*rules));
    bool edited=false;
    if (strcmp(command,"collision")==0 && argc==7) edited=edit_collision(&a,collisions,argv);
    else if (strcmp(command,"add-rule")==0 && argc==10) edited=edit_add_rule(&a,rules,argv);
    else if (strcmp(command,"remove-rule")==0 && argc==5)
    {
        uint64_t index;
        if (parse_unsigned(argv[4],a.header.rule_count,&index) && index)
        {
            const size_t at=(size_t)index-1U;
            memmove(rules+at,rules+at+1U,(a.header.rule_count-at-1U)*sizeof(*rules));
            --a.header.rule_count;edited=true;
        }
    }
    else if (strcmp(command,"seed")==0 && argc==5) edited=parse_unsigned(argv[4],UINT64_MAX,&a.header.seed);
    if (!edited) {r=HENKA_ERROR_INVALID_ARGUMENT;goto cleanup;}
    size_t previous=0U,current=0U,needed=0U;
    henka_tileset2d_header current_header;
    r=henka_tileset2d_asset_encode(&a,NULL,0U,&needed);
    if (r==HENKA_SUCCESS) r=henka_tileset2d_asset_encode(original,original_bytes,HENKA_TILESET2D_ASSET_MAX_BYTES,&previous);
    if (r==HENKA_SUCCESS) r=henka_tileset2d_asset_read_file(root,path,bytes,HENKA_TILESET2D_ASSET_MAX_BYTES,&current,&current_header);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (current!=previous || memcmp(bytes,original_bytes,current)!=0) {r=HENKA_ERROR_INVALID_STATE;goto cleanup;}
    r=henka_tileset2d_asset_encode(&a,bytes,HENKA_TILESET2D_ASSET_MAX_BYTES,&needed);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (needed!=previous || memcmp(bytes,original_bytes,needed)!=0)
        r=henka_tileset2d_asset_save_file(&a,root,path,bytes,HENKA_TILESET2D_ASSET_MAX_BYTES);
    if (r==HENKA_SUCCESS) inspect(&a);
cleanup:
    henka_free(rules);henka_free(collisions);henka_free(original_bytes);
    henka_tileset2d_close(loaded);henka_free(bytes);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Tileset operation rejected: %s\n",henka_result_to_string(r));
    return r==HENKA_SUCCESS?0:1;
}
