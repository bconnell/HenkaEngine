#ifndef HENKA_FRAME_CAPTURE_BMP_H
#define HENKA_FRAME_CAPTURE_BMP_H
#include <stdbool.h>
/* Publish a complete top-down 24-bit BMP from bottom-up RGBA bytes. Optional
 * digest covers the exact serialized bytes and is returned only on successful
 * publication. Existing destination ownership policy remains unchanged. */
bool henka_frame_capture_bmp_publish(const char* path, int width, int height,
    const unsigned char* rgba_pixels, bool publish_new, char out_sha256[65U]);
#endif
