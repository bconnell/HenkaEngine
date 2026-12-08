# 2D geometry foundation

This page documents the current XY-transform and sprite-geometry APIs. They provide reusable foundations, not a complete 2D game creation and runtime workflow.

## Coordinate and sprite geometry contracts

The initial plane is XY, positive Y up and positive Z facing the camera. The value conversion API in `henka/scene2d.h` maps scalar Z rotation, positive planar scale, position and depth to the existing canonical scene transform. It refuses off-plane rotations and non-unit Z scale rather than silently projecting them. Angles are radians in [-pi, pi], positions/depth within one million units, and planar scale in [0.0001, 10000]. Quaternion sign is irrelevant; the two representations of a half turn are equivalent. Applications still use the canonical scene entity transform setter. This API does not yet enforce a scene-wide plane or parent constraints.

Sprite geometry accepts a bounded pixel rectangle within an atlas (up to 16384 pixels per axis), pixels per unit from 0.0625 to 4096, normalized top-left pivot, horizontal/vertical artwork flips, and the actual texture vertical-flip upload convention. It returns four CCW XY vertices and six indices without allocation. UVs address texel edges: use suitable padding and filtering to avoid atlas bleed. No independent scene identity or resource ownership is introduced.

The graphical client exposes `henka_sprite2d_create_mesh` in `henka/sprite2d.h`, using the existing mesh uploader. Callers own the mesh and can assign it with a compatible unlit material and texture to an existing entity. This compatibility path does not provide dedicated 2D rendering, stable sprite asset identity, automatic sprite-component persistence, or graphical authoring.

## Evidence and next boundary

The standalone CTest target `henka_scene2d_tests` exercises transform conversions at every integer degree, quaternion sign, invalid-input preservation, region bounds, winding, pivots, and UV flips. A dedicated 2D camera, pixel alignment, canonical sprite components, stable asset references, batched rendering, physics, tilemaps, animation, lighting, and graphical authoring are outside this foundation's current scope.
