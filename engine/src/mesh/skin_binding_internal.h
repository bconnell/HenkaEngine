#ifndef HENKA_SKIN_BINDING_INTERNAL_H
#define HENKA_SKIN_BINDING_INTERNAL_H
#include <henka/skin_binding.h>

/* Private pipeline only. The palette must be the unmodified evaluation of
 * this exact binding's immutable skeleton for the current staged pose.
 * Never accept externally supplied matrices or serialized palettes here. */
henka_result henka_skin_binding_apply_evaluated_pose(const henka_skin_binding* binding,
    const henka_skeleton_palette* palette,henka_authoring_mesh** out);
#endif
