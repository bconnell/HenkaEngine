#ifndef HENKA_SKELETAL_CLIP_ASSET_H
#define HENKA_SKELETAL_CLIP_ASSET_H

#include <henka/skeletal_animation.h>

/* Native clips preserve exact binary32 hexadecimal fields and a complete
 * rest skeleton. Small clips retain v1 settings compatibility; large clips
 * use the streamed HCL2 format. Trusted asset paths only. Save publishes
 * atomically; load requires a NULL output and assigns only on success.
 * No native memory layout is serialized. */
henka_result henka_skeletal_clip_save_file(const henka_skeletal_clip* clip,const char* path);
henka_result henka_skeletal_clip_load_file(const char* path,henka_skeletal_clip** out);

#endif
