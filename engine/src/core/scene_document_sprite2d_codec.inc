/* Shared 32 byte descriptor record. Bits 2 and 3 belong to sprite regions. */
static void henka_scene_document_encode_descriptor(henka_scene_document_writer* writer,
    const henka_texture_descriptor* d, uint32_t flags)
{
    henka_scene_document_writer_u32(writer,(uint32_t)d->color_space);
    henka_scene_document_writer_u32(writer,(uint32_t)d->min_filter);
    henka_scene_document_writer_u32(writer,(uint32_t)d->mag_filter);
    henka_scene_document_writer_u32(writer,(uint32_t)d->wrap_u);
    henka_scene_document_writer_u32(writer,(uint32_t)d->wrap_v);
    henka_scene_document_writer_u32(writer,(uint32_t)d->usage);
    henka_scene_document_writer_u32(writer,flags);
    henka_scene_document_writer_float(writer,d->anisotropy);
}

static bool henka_scene_document_decode_descriptor(henka_scene_document_reader* reader,
    henka_texture_descriptor* d, uint32_t* out_flags)
{
    henka_texture_descriptor canonical;
    uint32_t color,min_filter,mag_filter,wrap_u,wrap_v,usage,flags;
    if (
        !henka_scene_document_reader_u32(reader,&color) || color>HENKA_TEXTURE_COLOR_SPACE_LINEAR ||
        !henka_scene_document_reader_u32(reader,&min_filter) || min_filter>HENKA_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR ||
        !henka_scene_document_reader_u32(reader,&mag_filter) || mag_filter>HENKA_TEXTURE_FILTER_LINEAR ||
        !henka_scene_document_reader_u32(reader,&wrap_u) || wrap_u>HENKA_TEXTURE_WRAP_MIRRORED_REPEAT ||
        !henka_scene_document_reader_u32(reader,&wrap_v) || wrap_v>HENKA_TEXTURE_WRAP_MIRRORED_REPEAT ||
        !henka_scene_document_reader_u32(reader,&usage) || usage>HENKA_TEXTURE_USAGE_UI ||
        !henka_scene_document_reader_u32(reader,&flags) || flags>15U ||
        !henka_scene_document_reader_float(reader,&d->anisotropy)) return false;
    d->color_space=(henka_texture_color_space)color;
    d->min_filter=(henka_texture_filter)min_filter;
    d->mag_filter=(henka_texture_filter)mag_filter;
    d->wrap_u=(henka_texture_wrap)wrap_u;
    d->wrap_v=(henka_texture_wrap)wrap_v;
    d->usage=(henka_texture_usage)usage;
    d->generate_mipmaps=(flags&1U)!=0U;
    d->vertical_flip=(flags&2U)!=0U;
    if (henka_texture_descriptor_normalize(d,&canonical)!=HENKA_SUCCESS ||
        d->anisotropy!=canonical.anisotropy || (d->anisotropy==0.0f && signbit(d->anisotropy))) return false;
    *out_flags=flags;
    return true;
}

/* Optional v20 object payload. All scalar fields use the document's existing
 * little-endian scalar codec. Signed ordering is biased, never host-cast. */
static void henka_scene_document_encode_sprite2d(henka_scene_document_writer* writer,
    const henka_scene_document_sprite2d* s)
{
    const henka_texture_descriptor* d=&s->descriptor;
    const henka_sprite2d_region* r=&s->region;
    const uint32_t flags=(d->generate_mipmaps?1U:0U)|(d->vertical_flip?2U:0U)|
        (r->flip_x?4U:0U)|(r->flip_y?8U:0U);
    henka_scene_document_writer_string(writer,s->atlas_path);
    henka_scene_document_encode_descriptor(writer,d,flags);
    henka_scene_document_writer_u32(writer,r->texture_width);
    henka_scene_document_writer_u32(writer,r->texture_height);
    henka_scene_document_writer_u32(writer,r->x);
    henka_scene_document_writer_u32(writer,r->y);
    henka_scene_document_writer_u32(writer,r->width);
    henka_scene_document_writer_u32(writer,r->height);
    henka_scene_document_writer_float(writer,r->pixels_per_unit);
    henka_scene_document_writer_float(writer,r->pivot.x);
    henka_scene_document_writer_float(writer,r->pivot.y);
    henka_scene_document_writer_float(writer,s->tint.x);
    henka_scene_document_writer_float(writer,s->tint.y);
    henka_scene_document_writer_float(writer,s->tint.z);
    henka_scene_document_writer_float(writer,s->tint.w);
    henka_scene_document_writer_u32(writer,(uint32_t)((int64_t)s->layer+INT64_C(2147483648)));
    henka_scene_document_writer_u32(writer,(uint32_t)((int64_t)s->order+INT64_C(2147483648)));
}

static bool henka_scene_document_decode_sprite2d(henka_scene_document_reader* reader,
    henka_scene_document_sprite2d* out)
{
    henka_scene_document_sprite2d s={0};
    henka_texture_descriptor* d=&s.descriptor;
    henka_sprite2d_region* r=&s.region;
    uint32_t flags,layer,order;
    const size_t path_start=reader->position;
    if (!henka_scene_document_reader_string(reader,s.atlas_path,sizeof(s.atlas_path)) ||
        strlen(s.atlas_path)!=reader->position-path_start-2U ||
        !henka_scene_document_decode_descriptor(reader,d,&flags) ||
        !henka_scene_document_reader_u32(reader,&r->texture_width) ||
        !henka_scene_document_reader_u32(reader,&r->texture_height) ||
        !henka_scene_document_reader_u32(reader,&r->x) ||
        !henka_scene_document_reader_u32(reader,&r->y) ||
        !henka_scene_document_reader_u32(reader,&r->width) ||
        !henka_scene_document_reader_u32(reader,&r->height) ||
        !henka_scene_document_reader_float(reader,&r->pixels_per_unit) ||
        !henka_scene_document_reader_float(reader,&r->pivot.x) ||
        !henka_scene_document_reader_float(reader,&r->pivot.y) ||
        !henka_scene_document_reader_float(reader,&s.tint.x) ||
        !henka_scene_document_reader_float(reader,&s.tint.y) ||
        !henka_scene_document_reader_float(reader,&s.tint.z) ||
        !henka_scene_document_reader_float(reader,&s.tint.w) ||
        !henka_scene_document_reader_u32(reader,&layer) ||
        !henka_scene_document_reader_u32(reader,&order)) return false;
    r->texture_vertically_flipped=d->vertical_flip;
    r->flip_x=(flags&4U)!=0U;
    r->flip_y=(flags&8U)!=0U;
    s.layer=(int32_t)((int64_t)layer-INT64_C(2147483648));
    s.order=(int32_t)((int64_t)order-INT64_C(2147483648));
    s.enabled=true;
    *out=s;
    return true;
}
