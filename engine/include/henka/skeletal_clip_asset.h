#ifndef HENKA_SKELETAL_CLIP_ASSET_H
#define HENKA_SKELETAL_CLIP_ASSET_H

#include <henka/skeletal_animation.h>

/* Native version 1 settings file with exact binary32 hexadecimal fields,
 * including its complete rest skeleton. Trusted asset paths only.
 * Save atomically publishes a complete candidate; load returns an owned
 * clip or NULL on failure. No native memory layout is serialized. */
henka_result henka_skeletal_clip_save_file(const henka_skeletal_clip* clip,const char* path);
henka_result henka_skeletal_clip_load_file(const char* path,henka_skeletal_clip** out);

#endif
