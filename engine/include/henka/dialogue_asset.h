#ifndef HENKA_DIALOGUE_ASSET_H
#define HENKA_DIALOGUE_ASSET_H

#include <henka/dialogue.h>

#define HENKA_DIALOGUE_ASSET_FORMAT_VERSION UINT64_C(1)

typedef struct henka_dialogue_asset henka_dialogue_asset;

/* Load an owned authored graph from the confined project-relative path.
 * Output must be initialized to NULL. Invalid input and failed allocation
 * do not publish an asset or replace an existing live output. The graph
 * is independent of the source file and contains no runtime cursor/state. */
henka_result henka_dialogue_asset_load_file(const char* project_root,
    const char* relative_path, henka_dialogue_asset** out_asset);
const henka_dialogue_graph* henka_dialogue_asset_get_graph(const henka_dialogue_asset* asset);
void henka_dialogue_asset_destroy(henka_dialogue_asset* asset);

/* Validate using the native dialogue graph authority before saving. The
 * caller owns the descriptor data and must not mutate it during this call.
 * Preserve authored node/choice order and exact UTF-8 bytes, including
 * multiline text. Atomic replacement preserves previous bytes on failure.
 * The root is caller-trusted; existing relative descendants must not be
 * reparse points/symlinks. No script/campaign state is read or written. */
henka_result henka_dialogue_asset_save_file(const henka_dialogue_graph* graph,
    const char* project_root, const char* relative_path);

#endif
