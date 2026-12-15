#ifndef HENKA_SKELETON_ASSET_STREAM_H
#define HENKA_SKELETON_ASSET_STREAM_H

#include <henka/skeleton.h>
#include <stdio.h>

/* Embedded rig records use the same exact binary32 hex representation as
 * the legacy settings codec. The caller owns the stream and its framing. */
henka_result henka_skeleton_write_asset_stream(const henka_skeleton* skeleton, FILE* file);
henka_result henka_skeleton_read_asset_stream(FILE* file, henka_skeleton* out);

#endif
