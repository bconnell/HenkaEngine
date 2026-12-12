/* Fixed-width hexadecimal encoding is independent of decimal locale and
 * preserves every finite binary32 parameter exactly. No native struct bytes,
 * padding, pointer values or platform-sized integers enter the record. */
#define MODIFIER_RECIPE_WORDS 13U
#define MODIFIER_RECIPE_RECORD_BYTES (MODIFIER_RECIPE_WORDS*8U+1U)

static bool recipe_platform_supported(void)
{
    return sizeof(float)==sizeof(uint32_t) && FLT_RADIX==2 && FLT_MANT_DIG==24 &&
        FLT_MAX_EXP==128;
}

bool henka_authoring_modifier_recipe_validate(const henka_authoring_modifier_recipe* recipe)
{
    if (!recipe || recipe->count>HENKA_AUTHORING_MAX_MODIFIERS) return false;
    for (size_t i=0;i<recipe->count;++i)
    {
        const henka_authoring_modifier* m=&recipe->items[i];
        if (m->type<HENKA_AUTHORING_MODIFIER_MIRROR || m->type>=HENKA_AUTHORING_MODIFIER_COUNT ||
            m->axis<HENKA_AUTHORING_MODIFIER_X || m->axis>HENKA_AUTHORING_MODIFIER_Z ||
            !modifier_finite(m->origin) || !modifier_finite(m->offset) || !isfinite(m->amount) ||
            m->copies>HENKA_AUTHORING_MAX_ARRAY_COPIES ||
            (m->enabled && !modifier_valid(m))) return false;
        if (m->enabled && m->type>=HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION &&
            (!(m->offset.x>0) || !(m->offset.y>0) || !(m->offset.z>0))) return false;
    }
    return true;
}

henka_result henka_authoring_modifier_recipe_insert(
    henka_authoring_modifier_recipe* recipe,size_t index,const henka_authoring_modifier* item)
{
    if (!henka_authoring_modifier_recipe_validate(recipe) || !item || index>recipe->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (recipe->count==HENKA_AUTHORING_MAX_MODIFIERS) return HENKA_ERROR_LIMIT;
    henka_authoring_modifier_recipe candidate=*recipe;
    for (size_t i=candidate.count;i>index;--i) candidate.items[i]=candidate.items[i-1U];
    candidate.items[index]=*item;
    ++candidate.count;
    if (!henka_authoring_modifier_recipe_validate(&candidate)) return HENKA_ERROR_INVALID_ARGUMENT;
    *recipe=candidate;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_modifier_recipe_replace(
    henka_authoring_modifier_recipe* recipe,size_t index,const henka_authoring_modifier* item)
{
    if (!henka_authoring_modifier_recipe_validate(recipe) || !item || index>=recipe->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_modifier_recipe candidate=*recipe;
    candidate.items[index]=*item;
    if (!henka_authoring_modifier_recipe_validate(&candidate)) return HENKA_ERROR_INVALID_ARGUMENT;
    *recipe=candidate;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_modifier_recipe_remove(
    henka_authoring_modifier_recipe* recipe,size_t index)
{
    if (!henka_authoring_modifier_recipe_validate(recipe) || index>=recipe->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_modifier_recipe candidate=*recipe;
    for (size_t i=index;i+1U<candidate.count;++i) candidate.items[i]=candidate.items[i+1U];
    --candidate.count;
    candidate.items[candidate.count]=(henka_authoring_modifier){0};
    *recipe=candidate;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_modifier_recipe_move(
    henka_authoring_modifier_recipe* recipe,size_t from,size_t to)
{
    if (!henka_authoring_modifier_recipe_validate(recipe) || from>=recipe->count || to>=recipe->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_modifier_recipe candidate=*recipe;
    const henka_authoring_modifier item=candidate.items[from];
    if (from<to)
        for (size_t i=from;i<to;++i) candidate.items[i]=candidate.items[i+1U];
    else
        for (size_t i=from;i>to;--i) candidate.items[i]=candidate.items[i-1U];
    candidate.items[to]=item;
    *recipe=candidate;
    return HENKA_SUCCESS;
}

static uint32_t recipe_float_bits(float value)
{
    uint32_t bits=0;
    memcpy(&bits,&value,sizeof(bits));
    return bits;
}

static float recipe_bits_float(uint32_t bits)
{
    float value=0;
    memcpy(&value,&bits,sizeof(bits));
    return value;
}

static void recipe_encode_word(char* dest,uint32_t word)
{
    const char digits[]="0123456789abcdef";
    for (size_t i=0;i<8U;++i)
    {
        const unsigned shift=(unsigned)(7U-i)*4U;
        dest[i]=digits[(word>>shift)&15U];
    }
}

static bool recipe_decode_word(const char* text,uint32_t* out)
{
    uint32_t value=0;
    for (size_t i=0;i<8U;++i)
    {
        const char c=text[i];
        uint32_t digit;
        if (c>='0' && c<='9') digit=(uint32_t)(c-'0');
        else if (c>='a' && c<='f') digit=(uint32_t)(c-'a'+10);
        else return false;
        value=(value<<4U)|digit;
    }
    *out=value;
    return true;
}

static void recipe_encode(const henka_authoring_modifier* m,char record[MODIFIER_RECIPE_RECORD_BYTES])
{
    const uint32_t words[MODIFIER_RECIPE_WORDS]={
        (uint32_t)m->type,(uint32_t)m->axis,m->enabled?1U:0U,m->weld?1U:0U,
        recipe_float_bits(m->origin.x),recipe_float_bits(m->origin.y),recipe_float_bits(m->origin.z),
        recipe_float_bits(m->offset.x),recipe_float_bits(m->offset.y),recipe_float_bits(m->offset.z),
        (uint32_t)m->copies,recipe_float_bits(m->amount),m->cut_material_region};
    for (size_t i=0;i<MODIFIER_RECIPE_WORDS;++i) recipe_encode_word(record+i*8U,words[i]);
    record[MODIFIER_RECIPE_RECORD_BYTES-1U]='\0';
}

static bool recipe_decode(const char* record,henka_authoring_modifier* out)
{
    if (!record || strlen(record)!=MODIFIER_RECIPE_RECORD_BYTES-1U) return false;
    uint32_t words[MODIFIER_RECIPE_WORDS];
    for (size_t i=0;i<MODIFIER_RECIPE_WORDS;++i)
        if (!recipe_decode_word(record+i*8U,&words[i])) return false;
    if (words[0]>=(uint32_t)HENKA_AUTHORING_MODIFIER_COUNT ||
        words[1]>(uint32_t)HENKA_AUTHORING_MODIFIER_Z || words[2]>1U || words[3]>1U ||
        words[10]>HENKA_AUTHORING_MAX_ARRAY_COPIES) return false;
    *out=(henka_authoring_modifier){0};
    out->type=(henka_authoring_modifier_type)words[0];out->axis=(henka_authoring_modifier_axis)words[1];
    out->enabled=words[2]!=0U;out->weld=words[3]!=0U;
    out->origin=(henka_vec3){recipe_bits_float(words[4]),recipe_bits_float(words[5]),recipe_bits_float(words[6])};
    out->offset=(henka_vec3){recipe_bits_float(words[7]),recipe_bits_float(words[8]),recipe_bits_float(words[9])};
    out->copies=(size_t)words[10];out->amount=recipe_bits_float(words[11]);out->cut_material_region=words[12];
    return true;
}

static bool recipe_prefix_valid(const char* prefix)
{
    if (!prefix || !prefix[0] || strlen(prefix)>96U) return false;
    for (size_t i=0;prefix[i];++i)
    {
        const char c=prefix[i];
        if (!((c>='a' && c<='z') || (c>='A' && c<='Z') ||
            (c>='0' && c<='9') || c=='.' || c=='_' || c=='-')) return false;
    }
    return true;
}

static bool recipe_key(char key[128],const char* prefix,const char* suffix)
{
    const int length=snprintf(key,128,"%s.%s",prefix,suffix);
    return length>0 && length<128;
}

henka_result henka_authoring_modifier_recipe_write_settings(
    const henka_authoring_modifier_recipe* recipe,henka_settings* settings,const char* prefix)
{
    if (!settings || !recipe_platform_supported() || !recipe_prefix_valid(prefix) ||
        !henka_authoring_modifier_recipe_validate(recipe)) return HENKA_ERROR_INVALID_ARGUMENT;
    char key[128],count[9];
    if (!recipe_key(key,prefix,"version")) return HENKA_ERROR_LIMIT;
    henka_result r=henka_settings_set_string(settings,key,"1");
    if (!recipe_key(key,prefix,"count")) return HENKA_ERROR_LIMIT;
    recipe_encode_word(count,(uint32_t)recipe->count);count[8]='\0';
    if (r==HENKA_SUCCESS) r=henka_settings_set_string(settings,key,count);
    for (size_t i=0;i<recipe->count && r==HENKA_SUCCESS;++i)
    {
        char suffix[16],record[MODIFIER_RECIPE_RECORD_BYTES];
        const int n=snprintf(suffix,sizeof(suffix),"%zu",i);
        if (n<=0 || (size_t)n>=sizeof(suffix) || !recipe_key(key,prefix,suffix))
            return HENKA_ERROR_LIMIT;
        recipe_encode(&recipe->items[i],record);
        r=henka_settings_set_string(settings,key,record);
    }
    return r;
}

henka_result henka_authoring_modifier_recipe_read_settings(
    const henka_settings* settings,const char* prefix,henka_authoring_modifier_recipe* out_recipe)
{
    if (!settings || !out_recipe || !recipe_platform_supported() || !recipe_prefix_valid(prefix))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_modifier_recipe candidate={0};
    char key[128];
    if (!recipe_key(key,prefix,"version")) return HENKA_ERROR_LIMIT;
    const char* version=henka_settings_get_string(settings,key,NULL);
    if (!version || strcmp(version,"1")!=0) return HENKA_ERROR_ASSET_SOURCE;
    if (!recipe_key(key,prefix,"count")) return HENKA_ERROR_LIMIT;
    const char* count=henka_settings_get_string(settings,key,NULL);
    uint32_t size;
    if (!count || strlen(count)!=8U || !recipe_decode_word(count,&size) ||
        size>HENKA_AUTHORING_MAX_MODIFIERS) return HENKA_ERROR_ASSET_SOURCE;
    candidate.count=(size_t)size;
    for (size_t i=0;i<candidate.count;++i)
    {
        char suffix[16];
        const int n=snprintf(suffix,sizeof(suffix),"%zu",i);
        if (n<=0 || (size_t)n>=sizeof(suffix) || !recipe_key(key,prefix,suffix))
            return HENKA_ERROR_LIMIT;
        if (!recipe_decode(henka_settings_get_string(settings,key,NULL),&candidate.items[i]))
            return HENKA_ERROR_ASSET_SOURCE;
    }
    if (!henka_authoring_modifier_recipe_validate(&candidate)) return HENKA_ERROR_ASSET_SOURCE;
    *out_recipe=candidate;
    return HENKA_SUCCESS;
}
