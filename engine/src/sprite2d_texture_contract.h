#ifndef HENKA_SPRITE2D_TEXTURE_CONTRACT_H
#define HENKA_SPRITE2D_TEXTURE_CONTRACT_H

/* A sprite frame borrows live texture handles; only real, resident RGBA8
 * resources from its renderer are valid. Managed ownership is checked by
 * the engine before queuing and pinning, not by the low-level GL consumer. */
static bool henka_sprite2d_texture_ready(const henka_renderer* renderer,const henka_texture* texture)
{
    return renderer && texture && texture->renderer==renderer && !texture->fallback_alias &&
        texture->owns_backend && texture->backend_data && texture->gpu_format==HENKA_TEXTURE_GPU_FORMAT_RGBA8;
}

#endif
