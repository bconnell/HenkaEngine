#ifndef HENKA_KTX2_HEADER_H
#define HENKA_KTX2_HEADER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "../core/checked.h"

/* Shared, allocation-free KTX2 container admission for both the native
 * RGBA fallback and the optional pinned transcoder. This is a bounds check,
 * not a replacement for the transcoder's format/DFD validation. */
typedef struct henka_ktx2_header
{
    uint32_t vk_format,width,height,depth,layers,faces,levels,supercompression;
} henka_ktx2_header;

typedef struct henka_ktx2_level_record
{
    uint64_t offset,length,uncompressed_length;
} henka_ktx2_level_record;

static inline bool henka_ktx2_read_u32(
    const unsigned char* data,size_t data_size,size_t offset,uint32_t* out_value)
{
    if (!data || !out_value || offset>data_size || data_size-offset<4U) return false;
    *out_value=(uint32_t)data[offset] | ((uint32_t)data[offset+1U]<<8U) |
        ((uint32_t)data[offset+2U]<<16U) | ((uint32_t)data[offset+3U]<<24U);
    return true;
}

static inline bool henka_ktx2_read_u64(
    const unsigned char* data,size_t data_size,size_t offset,uint64_t* out_value)
{
    uint32_t lo,hi;
    if (!out_value || offset>data_size || data_size-offset<8U ||
        !henka_ktx2_read_u32(data,data_size,offset,&lo) ||
        !henka_ktx2_read_u32(data,data_size,offset+4U,&hi)) return false;
    *out_value=(uint64_t)lo | ((uint64_t)hi<<32U);
    return true;
}

static inline bool henka_ktx2_read_level(
    const unsigned char* data,size_t data_size,uint32_t index,henka_ktx2_level_record* level)
{
    size_t record;
    if (!level || !henka_checked_size_multiply((size_t)index,24U,&record) ||
        !henka_checked_size_add(80U,record,&record) ||
        record>data_size || data_size-record<24U) return false;
    return henka_ktx2_read_u64(data,data_size,record,&level->offset) &&
        henka_ktx2_read_u64(data,data_size,record+8U,&level->length) &&
        henka_ktx2_read_u64(data,data_size,record+16U,&level->uncompressed_length);
}

static inline bool henka_ktx2_range_is_contained(
    size_t data_size,size_t table_end,uint64_t offset,uint64_t length)
{
    return offset<=(uint64_t)data_size && length<=(uint64_t)data_size-offset &&
        (!length || offset>=(uint64_t)table_end);
}

static inline bool henka_ktx2_preflight(
    const unsigned char* data,size_t data_size,henka_ktx2_header* out_header)
{
    static const unsigned char identifier[12]=
        {0xABU,0x4BU,0x54U,0x58U,0x20U,0x32U,0x30U,0xBBU,0x0DU,0x0AU,0x1AU,0x0AU};
    henka_ktx2_header header={0};
    uint32_t metadata_offset,metadata_length;
    uint64_t global_offset,global_length;
    size_t table_bytes,table_end,inflated_size=0U;
    if (!data || data_size<104U || data_size>HENKA_MAX_TEXTURE_ENCODED_BYTES ||
        memcmp(data,identifier,sizeof(identifier))!=0 ||
        !henka_ktx2_read_u32(data,data_size,12U,&header.vk_format) ||
        !henka_ktx2_read_u32(data,data_size,20U,&header.width) ||
        !henka_ktx2_read_u32(data,data_size,24U,&header.height) ||
        !henka_ktx2_read_u32(data,data_size,28U,&header.depth) ||
        !henka_ktx2_read_u32(data,data_size,32U,&header.layers) ||
        !henka_ktx2_read_u32(data,data_size,36U,&header.faces) ||
        !henka_ktx2_read_u32(data,data_size,40U,&header.levels) ||
        !henka_ktx2_read_u32(data,data_size,44U,&header.supercompression) ||
        !header.width || !header.height ||
        header.width>HENKA_MAX_TEXTURE_DIMENSION || header.height>HENKA_MAX_TEXTURE_DIMENSION ||
        header.depth>1U || header.layers>1U || header.faces!=1U || header.levels>16U)
        return false;
    /* The KTX2 format permits zero in the header to request mip generation;
     * its level index still contains one entry. Leave semantic acceptance to
     * the chosen decoder. */
    const uint32_t stored_levels=header.levels ? header.levels : 1U;
    if (!henka_checked_size_multiply(stored_levels,24U,&table_bytes) ||
        !henka_checked_size_add(80U,table_bytes,&table_end) || table_end>data_size)
        return false;
    for (size_t offset=48U;offset<=56U;offset+=8U)
        if (!henka_ktx2_read_u32(data,data_size,offset,&metadata_offset) ||
            !henka_ktx2_read_u32(data,data_size,offset+4U,&metadata_length) ||
            !henka_ktx2_range_is_contained(data_size,table_end,metadata_offset,metadata_length))
            return false;
    if (!henka_ktx2_read_u64(data,data_size,64U,&global_offset) ||
        !henka_ktx2_read_u64(data,data_size,72U,&global_length) ||
        !henka_ktx2_range_is_contained(data_size,table_end,global_offset,global_length))
        return false;
    /* KTX2 stores smaller mip levels first. Validate ranges in index order
     * (level zero is last in the file), avoiding arithmetic wrap and overlap. */
    uint64_t previous_offset=(uint64_t)data_size;
    for (uint32_t i=0U;i<stored_levels;++i)
    {
        henka_ktx2_level_record level;
        if (!henka_ktx2_read_level(data,data_size,i,&level) || !level.length ||
            !henka_ktx2_range_is_contained(data_size,table_end,level.offset,level.length) ||
            level.offset>previous_offset || level.length>previous_offset-level.offset)
            return false;
        previous_offset=level.offset;
        if (header.supercompression==2U || header.supercompression==3U)
        {
            /* Zstd/Zlib inflation sizes come from untrusted level entries.
             * Apply the existing decoded-byte policy before libktx allocates. */
            if (!level.uncompressed_length || level.uncompressed_length>SIZE_MAX ||
                !henka_checked_size_add(inflated_size,(size_t)level.uncompressed_length,&inflated_size) ||
                inflated_size>HENKA_MAX_TEXTURE_DECODED_BYTES) return false;
        }
        else if (header.supercompression==0U && level.length!=level.uncompressed_length)
            return false;
    }
    if (out_header) *out_header=header;
    return true;
}
#endif
