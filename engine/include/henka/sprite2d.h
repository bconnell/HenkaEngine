#ifndef HENKA_SPRITE2D_H
#define HENKA_SPRITE2D_H

#include <henka/mesh.h>
#include <henka/scene2d.h>

/* Compatibility renderer bridge. The caller owns the resulting mesh and
 * applies its texture/material through the existing scene API. The region
 * must describe that texture's dimensions and vertical upload convention.
 * The output slot must be empty. No dedicated sprite batching is implied. */
henka_result henka_sprite2d_create_mesh(
    henka_engine* engine, const henka_sprite2d_region* region, henka_mesh** out_mesh);

#endif
