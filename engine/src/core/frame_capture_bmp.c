#include "frame_capture_bmp.h"
#include "checked.h"
#include "sha256_internal.h"
#include <henka/log.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void henka_write_u16_le(unsigned char* destination, uint16_t value)
{
    destination[0] = (unsigned char)(value & 0xffU);
    destination[1] = (unsigned char)((value >> 8U) & 0xffU);
}

static void henka_write_u32_le(unsigned char* destination, uint32_t value)
{
    destination[0] = (unsigned char)(value & 0xffU);
    destination[1] = (unsigned char)((value >> 8U) & 0xffU);
    destination[2] = (unsigned char)((value >> 16U) & 0xffU);
    destination[3] = (unsigned char)((value >> 24U) & 0xffU);
}

bool henka_frame_capture_bmp_publish(
    const char* path,
    int width,
    int height,
    const unsigned char* rgba_pixels,
    bool publish_new,
    char out_sha256[65U])
{
    FILE* file = NULL;
    char* temporary_path = NULL;
    static const char temporary_suffix[] = ".capture-tmp";
    bool owns_temporary = false;
    unsigned char header[54];
    unsigned char* row = NULL;
    size_t row_bytes;
    size_t row_stride;
    size_t pixel_bytes;
    size_t file_size;
    int output_y;
    bool success = false;
    henka_sha256_state digest;
    char computed[65U] = {0};

    if (out_sha256 != NULL) out_sha256[0] = '\0';
    if (out_sha256 != NULL && !henka_sha256_init(&digest)) return false;

    if (path == NULL || path[0] == '\0' || rgba_pixels == NULL ||
        width <= 0 || height <= 0 || width > 16384 || height > 16384 ||
        (size_t)width > SIZE_MAX / 3U)
    {
        return false;
    }
    row_bytes = (size_t)width * 3U;
    if (row_bytes > SIZE_MAX - 3U)
    {
        return false;
    }
    row_stride = (row_bytes + 3U) & ~(size_t)3U;
    if ((size_t)height > SIZE_MAX / row_stride)
    {
        return false;
    }
    pixel_bytes = row_stride * (size_t)height;
    if (pixel_bytes > SIZE_MAX - 54U || pixel_bytes + 54U > UINT32_MAX)
    {
        return false;
    }
    file_size = pixel_bytes + 54U;

    row = (unsigned char*)henka_malloc(row_stride);
    if (row == NULL)
    {
        return false;
    }
    const size_t path_length = strlen(path);
    size_t temporary_size=0U;
    if (!henka_checked_size_add(path_length,sizeof(temporary_suffix),&temporary_size))
        goto cleanup;
    temporary_path=henka_malloc(temporary_size);
    if (!temporary_path) goto cleanup;
    memcpy(temporary_path,path,path_length);
    memcpy(temporary_path+path_length,temporary_suffix,sizeof(temporary_suffix));
    /* A capture reader must never observe a partially written framebuffer.
     * Reserve a new sibling and publish only after complete write/flush/close.
     * A pre-existing sibling is not ours and is never removed. */
#if defined(_WIN32)
    if (fopen_s(&file, temporary_path, "wbx") != 0) file = NULL;
#else
    file = fopen(temporary_path, "wbx");
#endif
    if (!file) goto cleanup;
    owns_temporary=true;

    memset(header, 0, sizeof(header));
    header[0] = 'B';
    header[1] = 'M';
    henka_write_u32_le(&header[2], (uint32_t)file_size);
    henka_write_u32_le(&header[10], 54U);
    henka_write_u32_le(&header[14], 40U);
    henka_write_u32_le(&header[18], (uint32_t)width);
    henka_write_u32_le(&header[22], (uint32_t)(-(int32_t)height));
    henka_write_u16_le(&header[26], 1U);
    henka_write_u16_le(&header[28], 24U);
    henka_write_u32_le(&header[34], (uint32_t)pixel_bytes);
    if (fwrite(header, 1U, sizeof(header), file) != sizeof(header) ||
        (out_sha256 != NULL && !henka_sha256_update(&digest, header, sizeof(header))))
    {
        goto cleanup;
    }
    for (output_y = 0; output_y < height; ++output_y)
    {
        int source_y = height - 1 - output_y;
        int x;

        memset(row, 0, row_stride);
        for (x = 0; x < width; ++x)
        {
            const unsigned char* source =
                &rgba_pixels[((size_t)source_y * (size_t)width + (size_t)x) * 4U];
            unsigned char* destination = &row[(size_t)x * 3U];
            destination[0] = source[2];
            destination[1] = source[1];
            destination[2] = source[0];
        }
        if (fwrite(row, 1U, row_stride, file) != row_stride ||
            (out_sha256 != NULL && !henka_sha256_update(&digest, row, row_stride)))
        {
            goto cleanup;
        }
    }
    success = fflush(file) == 0 &&
        (out_sha256 == NULL || henka_sha256_final(&digest, computed));

cleanup:
    if (file && fclose(file) != 0) success=false;
    if (success)
    {
        success=(publish_new ? henka_file_publish_new(temporary_path,path)
            : henka_file_atomic_replace(temporary_path,path))==HENKA_SUCCESS;
        if (success && !publish_new) owns_temporary=false;
        if (success && out_sha256 != NULL) memcpy(out_sha256, computed, sizeof(computed));
    }
    if (owns_temporary && remove(temporary_path) != 0)
        HENKA_LOG_WARN("application-owned capture temporary file cleanup failed");
    henka_free(temporary_path);
    henka_free(row);
    return success;
}
