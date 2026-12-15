/* Optional HSCN v21 per-object payload; disabled layers emit no bytes. */
static void henka_scene_document_encode_tilemap2d(henka_scene_document_writer* writer,
    const henka_scene_document_tilemap2d* t)
{
    henka_scene_document_writer_string(writer,t->layer_path);
    henka_scene_document_writer_string(writer,t->atlas_path);
    henka_scene_document_writer_u32(writer,t->texture_width);
    henka_scene_document_writer_u32(writer,t->texture_height);
    henka_scene_document_writer_u32(writer,t->tile_width);
    henka_scene_document_writer_u32(writer,t->tile_height);
    henka_scene_document_writer_u32(writer,(uint32_t)((int64_t)t->layer+INT64_C(2147483648)));
    henka_scene_document_writer_u32(writer,(uint32_t)((int64_t)t->order+INT64_C(2147483648)));
}

static bool henka_scene_document_decode_tilemap2d(henka_scene_document_reader* reader,
    henka_scene_document_tilemap2d* out)
{
    henka_scene_document_tilemap2d t={0};
    uint32_t layer,order;
    size_t start=reader->position;
    if (!henka_scene_document_reader_string(reader,t.layer_path,sizeof(t.layer_path)) ||
        strlen(t.layer_path)!=reader->position-start-2U) return false;
    start=reader->position;
    if (!henka_scene_document_reader_string(reader,t.atlas_path,sizeof(t.atlas_path)) ||
        strlen(t.atlas_path)!=reader->position-start-2U ||
        !henka_scene_document_reader_u32(reader,&t.texture_width) ||
        !henka_scene_document_reader_u32(reader,&t.texture_height) ||
        !henka_scene_document_reader_u32(reader,&t.tile_width) ||
        !henka_scene_document_reader_u32(reader,&t.tile_height) ||
        !henka_scene_document_reader_u32(reader,&layer) ||
        !henka_scene_document_reader_u32(reader,&order)) return false;
    t.layer=(int32_t)((int64_t)layer-INT64_C(2147483648));
    t.order=(int32_t)((int64_t)order-INT64_C(2147483648));
    t.enabled=true;
    *out=t;
    return true;
}
