# Rendering Realism

Henka's realism work is a layered rasterized OpenGL rendering stack with physically based material inputs, HDR presentation, image-based lighting, local reflection probes, shadow maps, screen-space effects, and bounded temporal reconstruction.

> **Status:** Active renderer-realism foundation. Each effect keeps an explicit scope and validation boundary. Current evidence covers the supported OpenGL path and its deterministic reference fixtures.

## Contents

- [Current realism stack](#current-realism-stack)
- [Reference-scene overview](#reference-scene-overview)
- [PBR material reference](#pbr-material-reference)
- [Normal-map reference](#normal-map-reference)
- [Color-space reference](#color-space-reference)
- [Energy-response reference](#energy-response-reference)
- [IBL reference](#ibl-reference)
- [Scene-probe reference](#scene-probe-reference)
- [Lighting and shadow reference](#lighting-and-shadow-reference)
- [Subsurface reference](#subsurface-reference)
- [SSGI reference and motion evidence](#ssgi-reference-and-motion-evidence)
- [SSGI performance evidence](#ssgi-performance-evidence)
- [Screen-space indirect diffuse lighting](#screen-space-indirect-diffuse-lighting)
- [Scene-probe diffuse transfer](#scene-probe-diffuse-transfer)
- [Exposure and HDR-range reference](#exposure-and-hdr-range-reference)
- [Direction](#direction)

## Supported Windows OpenGL baseline

The supported renderer boundary is the Windows OpenGL path. A context is
accepted only when it provides OpenGL 3.3 or newer, the required shader entry
point, and the resource limits used by the current renderer:

| Capability | Required minimum | Why it is required |
| --- | ---: | --- |
| Fragment-shader texture image units | 29 | `basic_lit.frag` declares the current material, environment, probe, terrain, and shadow samplers. |
| Combined texture image units | 27 | The renderer binds scene resources through texture unit 26. |
| Draw buffers | 4 | The HDR scene target writes its current color, motion, reactive, and roughness attachments. |
| Color attachments | 4 | The HDR scene target owns four color attachments. |
| 2D texture size | 256 | The bounded IBL prefilter resources use 256x256 source dimensions. |
| Cube-map texture size | 256 | The bounded IBL prefilter cube uses 256x256 faces. |

The runtime probes these limits before accepting the context and reports an
infrastructure block when the context cannot satisfy the supported boundary.
This is a minimum resource contract for the current OpenGL implementation; it
does not claim coverage for other graphics backends or all hardware.

## Current realism stack

### PBR material inputs

The Rendered path currently supports glTF-oriented material inputs for:

- base color;
- metallic/roughness;
- normal mapping;
- occlusion;
- emissive response;
- specular controls;
- IOR;
- transmission;
- volume attenuation;
- clearcoat;
- sheen;
- alpha modes;
- double-sided rendering;
- runtime-authored subsurface amount and tint.

### Transmission and volume

Non-terrain transmission and thickness maps retain their own native texture
units. Terrain layer bindings are only populated on terrain materials. The
native optical-map regression compares black, midpoint and white map samples
against equivalent scalar material controls for each field.

Transmission uses the authored IOR for a bounded environment-refraction direction and authored volume attenuation. The transmitted radiance is restricted to the post-texture dielectric material fraction; fully metallic texels transmit no directional, local or environment light and no longer request transmission-based temporal reactivity. Diffuse energy partitioning retains the existing independent metallic and transmission factors. This follows the [glTF transmission extension material model](https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_materials_transmission/README.md) without claiming full screen-space refraction.

Manager-owned linear texture data supports:

- `KHR_materials_transmission` scalar textures;
- `KHR_materials_volume` thickness textures.

These textures modulate the corresponding renderer response. Screen-space refraction and layered volumes remain unfinished.

The distinct native Neutral Thin Glass material models a smooth, lossless
parallel pane. It uses exact dielectric Fresnel reflection with incoherent
internal interface bounces, and source-over premultiplied transport of the
actual scene behind the pane. The index follows the authored interval 1–3;
coverage is independent of the index. Existing foreground fog and aerial
transport apply to the reflected radiance before composition, and the
reactive buffer receives its coverage while preserving the depth-writing
surface's motion and roughness. This first optical material reflects the
existing environment/probe radiance. It does not model tinted or rough glass,
volume refraction, direct finite local-emitter reflection, or layered panes.
For this optical material, model each physical pane as one curved or planar
surface, not a closed shell with two separately shaded layers: the slab
response already counts both interfaces. In the native Materials disclosure,
explicitly Own Material first, then create a New Neutral Thin Glass definition;
its IOR and coverage controls and material Undo/Redo preserve the prior
portable material. The ordinary alpha, metallic/roughness and particle material paths remain
independent. Native regressions compare exact HDR attachment values and
actual rendered scene composition against independent controls.

### Subsurface response

Subsurface-tinted materials use a bounded view-aware three-lobe direct-light diffusion-profile approximation.

The current response includes:

- authored subsurface amount and tint;
- authored thickness;
- imported linear thickness texture support;
- profile widening from thickness data;
- a bounded back-facing environment contribution;
- reserved diffuse energy so the subsurface term does not stack on a full diffuse response;
- directional, lunar, local-light and environment subsurface radiance restricted
  to the dielectric material fraction after metallic texture or terrain-layer
  evaluation. The existing diffuse partition applies that material fraction
  once; it does not reserve it a second time.

The shared material-instance/editor path can assign, clear, restore, inspect, and transactionally refresh the imported thickness texture while preserving the existing material authority.

Current SSS does not provide true multi-scatter diffusion, skin/wax profiles, screen-space SSS, or ray-traced SSS.

### Image-based lighting

HDR environment lighting derives the following resources transactionally:

- 32-sample cosine-weighted irradiance;
- 128-sample GGX-prefiltered specular environment data across bounded mip levels;
- a 128-sample split-sum BRDF lookup texture.

IBL roughness lookup selects the supported seven-level 256x256 through 4x4
prefilter chain. The resource-derived maximum LOD is authoritative for the
shader lookup. This is a bounded rasterized environment-lighting foundation;
full-scene global illumination and path tracing are not implemented. Broader
probe authoring workflows and other renderer backends remain future expansion.

### Local reflection probes

Local reflection probes use a bounded seven-level cubemap chain. Captured mip 0 is filtered through the existing bounded GGX prefilter program.

The chain contains:

- 64x64;
- 32x32;
- 16x16;
- 8x8;
- 4x4;
- 2x2;
- 1x1 faces.

Local-probe roughness lookup selects the supported seven-level 64x64 through
1x1 prefilter chain. The resource-derived maximum LOD is authoritative for
the shader lookup; probe quality and visual acceptance remain bounded by the
current capture and blending contract.

Box-projected primary and secondary reflection samples share one forward
ray/box intersection. Parallel rays on a box face can still reach another
face, while a ray that misses the authored volume retains its original
sampling direction. Projection uses the actual authored box extent and
normalizes the hit in probe-relative coordinates, including small probes.
The native reflection projection regression executes both production GLSL
paths against a double-precision ray/box interval oracle.

The current probe system is a bounded local approximation. Production probe grids remain future work.

The six cubemap faces are temporary views of the scene, not owners of the
presented temporal camera or scene identity. A successful local-probe
publication invalidates valid presentation history once, and an authored
scene change still invalidates its own history. A failed or skipped capture
does not publish new history state. The native sky regression covers
successive probe publication, stable history after capture, and recapture
after an authored probe edit. In a local software-rendered holdout, single-
and four-probe sequences produced 22 pixel-identical baseline and corrected
frames while removing redundant per-face invalidations. This does not imply
continuous history accumulation for moving authored objects or hardware
visual acceptance.

### Shadows

Current shadow foundations include:

- directional shadows;
- cascaded directional shadows;
- spot shadows;
- point shadows.

Directional cascade selection considers actual projected receiver coverage,
not just camera depth. Missing projection data is not treated as lit when
another cascade contains the receiver. At a PCF footprint edge an alternate
covered cascade can supply the missing visibility, while fully covered
interior samples retain the existing depth split and bias. Native coverage
and matched real caster fixtures exercise the fallback. This does not claim
physically calibrated area-light penumbrae or screen-space contact rays.

### Ambient occlusion

The current renderer provides depth-derived ambient occlusion.

### Screen-space reflections

The bounded SSR path uses the material pass's per-pixel roughness output and provides:

- signed depth-crossing hit refinement;
- surface reconstruction from valid central depth neighbors;
- back-facing-hit rejection;
- edge-invalid-hit rejection;
- quadratic roughness attenuation;
- edge-distance weighting;
- bounded Schlick Fresnel weighting;
- smooth-material screen-space hits;
- filtered environment/probe fallback for rougher materials;
- a bounded roughness-aware resolve;
- environment/probe fallback when required HDR resources are unavailable.

Current SSR remains limited to visible screen-space information. Planar, hierarchical, and off-screen reflection coverage remain future work.

### HDR presentation and temporal reconstruction

The current presentation path provides:

- bloom;
- finite exposure control;
- ACES-style tone mapping;
- a restrained rendered grade;
- reconstruction sharpening;
- bounded temporal history;
- motion data;
- previous-depth validation;
- disocclusion safeguards;
- reactive-mask safeguards;
- history clamping.

Blended basic-lit surfaces and lit particles contribute reactive coverage
through the existing source-over blend. Zero coverage leaves all scene
attachments unchanged; overlapping partial coverage accumulates rather
than silently vanishing from temporal history rejection. Motion and
roughness retain the depth-writing surface's values for blended draws.
The native attachment regression reads the actual RGBA16F, RG16F, R8,
and depth outputs and checks opaque, masked, particle, texture-alpha,
and ordinary transparent controls. This is not transparent-object motion
vector reconstruction.

Bloom extraction applies a hue-preserving soft knee to nonnegative linear
HDR radiance before integrating each source texel over the half-resolution
target's pixel footprint. The knee spans half the threshold on either side
of the existing extraction level: dim-to-bright radiance enters gradually
instead of changing slope abruptly at the threshold. Exact area weighting
retains the contribution from tiny highlights and includes all texels at
odd or one-pixel dimensions. The existing separable Gaussian halo and
presentation strength are unchanged; this does not claim a multi-scale
glare chain, optical point-spread calibration, or eye adaptation. A retained
bloom target whose dimensions no longer match current HDR is not drawn or
sampled until synchronization succeeds. The native HDR extraction oracle and
the native small-highlight scene regression exercise the extraction and
presentation paths independently.

Perspective surface history uses a separate jitter delta when mapping the
presentation history to a current sample. Physical screen-space motion
reduces history weight, and samples outside the reprojected image are
rejected. Temporal reprojection and its color/depth neighborhoods use actual
texel-center bounds instead of a fixed normalized inset; the outermost
texels remain eligible at any supported render-target size. The native
presentation shader regression checks both axes, invalid prior depth,
out-of-domain motion, disabled history, sharpening, and one-texel axes.
Authored scene changes still invalidate history. The native
temporal edge quality test compares a fixed thin-geometry fixture's
current-only and settled frames to an independently rendered higher-resolution
reference; it requires the settled result to improve the measured image error.
This is a bounded static-surface quality regression, not a claim of
artifact-free animated or moving-object reconstruction.

Screen-space indirect diffuse, ambient occlusion, and SSR remain in the linear HDR target until the final exposure, tone-map, and presentation transform.

Bloom extraction keeps the nonnegative linear HDR color ratios of an above-threshold highlight. The native colored-emitter regression compares the same neutral surface against a zero-emission control; red halo radiance must not subtract green or blue from surrounding pixels. This does not establish multi-scale glare or automatic exposure.

Reflection falls back to environment, probe, or analytical lighting when a valid roughness attachment is unavailable.

### Exposure adaptation foundation

Manual viewport exposure remains the authored, persisted stop value. The
temporal color history currently stores tone-mapped/graded pixels; changing
manual exposure invalidates that incompatible color history once, without
discarding the preceding camera and motion state. Identical or rejected
manual values do not invalidate it. A settled native transition test proves
the first changed-exposure frame does not reuse prior-EV color, and the next
eligible frame resumes history.

An internal measurement/adaptation foundation now has a deterministic
linear Rec.709 log-luminance meter, with the black floor derived from the
key luminance and maximum permitted gain. The GPU shader reduces every HDR
texel to a geometric mean with exact equal-area footprints at odd and small
dimensions. A separate GPU 1x1 ping-pong stop update uses caller-supplied
elapsed time and asymmetric half-lives; the independently tested CPU policy
defines manual compensation and exact disabled behavior. The native GPU
fixture exercises extreme moving highlights and bright/dim transitions.
Its 4x4 base reduction was compared to a 2x2 all-texel chain; there is no
fixed number of levels or omitted texel quality shortcut.

This is **not automatic viewport exposure**. The shaders are verified in
native GPU fixtures, not admitted into the renderer's frame graph. No
automatic state changes camera, manual stops, viewport appearance, project
settings, or persistence. Applying auto exposure awaits exposure-aware
temporal reconstruction (including the separate clean weather presentation),
resource admission and resize/scene-cut lifecycle, explicit authoring controls
and persisted opt-in, representative hardware timing, and package acceptance.

### Fullscreen presentation geometry

The shared fullscreen-triangle path maps its oversized clip-space triangle to the complete normalized texture domain.

Material Preview and Rendered preserve Scene View composition while applying their respective shading and post-processing paths. The Windows regression checks normalized edge/corner coverage and the fullscreen-triangle contract. Application captures remain the visual authority for subject placement and quality.

## Reference-scene overview

The Sandbox3D package contains deterministic Henka-owned realism fixtures. These fixtures use the same scene, material, texture, lighting, environment, and post-processing paths exercised by the editor showcase.

### Available reference profiles

```text
--capture-realism-reference wide|close solid|material_preview|rendered
--capture-realism-reference normal_map wide|close solid|material_preview|rendered
--capture-realism-reference color_space wide|close solid|material_preview|rendered
--capture-realism-reference energy wide|close solid|material_preview|rendered
--capture-realism-reference ibl wide|close rendered
--capture-realism-reference scene_probe wide|close rendered
--capture-realism-reference lighting wide|close solid|material_preview|rendered
--capture-realism-reference sss close opaque|thin|thick rendered
--capture-realism-reference ssgi wide|close rendered
--capture-realism-reference ssgi_motion wide|close rendered output_directory
--capture-realism-reference ssgi_performance close rendered
--capture-realism-reference hdr close -2|0|2 rendered
```

### Native artifact provenance and showcase acceptance

Public showcase acceptance requires an original engine-produced artifact and
its native export or capture receipt, exact build/source identity, authored
scene or asset identity, and independently verified artifact hash. Keep the
original bytes and retain explicit lineage for any converted derivative; do
not describe an externally generated image or composite as an engine render.
A native framebuffer receipt attests exact serialized BMP bytes, not the
origin of imported assets or a signed identity. Native exports need their own
format-specific receipts and independent verification before equivalent claims.

If a social platform identifies a showcase artifact as AI-generated, the
public native-artifact acceptance gate fails pending provenance review. Such a
classification is not conclusive evidence of how a file was made, and an
untested platform remains unknown. Do not alter pixels or metadata to evade a
classifier, remove provenance disclosures, or publish material to test a
platform without explicit authorization. Investigate using the original
artifact and transparent native evidence instead. This policy does not imply
that all platform classifications can be controlled or that a file has been
accepted by a platform merely because a local digest matches.

Ordinary reference captures emit `CAPTURE_READY_REFERENCE`. Specialized profiles emit their own readiness metadata described below.

The reference system is calibration and regression infrastructure. Human visual review remains authoritative for appearance, composition, anatomy, material quality, and other subjective visual properties.

## PBR material reference

The main PBR reference scene contains nine bounded UV-sphere subjects:

1. rough metal;
2. polished metal;
3. painted clearcoat;
4. plastic;
5. stone;
6. fabric sheen;
7. dry wood;
8. wet/dry stone;
9. subsurface wax approximation.

### Layouts

**Wide** places all nine subjects in one deterministic row for overview comparison.

**Close** uses a non-overlapping 3x3 grid so every material receives useful inspection area.

### Fixture lighting

The PBR, normal-map, color-space, energy, IBL, and scene-probe profiles include a restrained neutral, shadowless fixture fill. The fill keeps subjects readable while preserving directional-key response, shadows, falloff, and probe contrast.

The lighting and subsurface profiles keep their dedicated spatial-light arrangements.

### Deterministic detail maps

Reference detail maps are generated at 128x128:

| Map | Color/data semantics |
| --- | --- |
| Normal | Linear normal data |
| Macro | Color texture |
| Wood | Color texture |
| Wet/dry | Linear metallic/roughness data |

The generated maps use tileable multi-scale value noise with bounded mid-scale octaves that avoid periodic stripe signals and broad block-like bands. Capture readiness reads runtime texture dimensions and fails below the required minimum.

### Rough/polished metal guard

The close PBR board gives rough-metal and polished-metal subjects the same neutral base color. The checker samples matched regions and requires distinguishable rendered luminance responses under deterministic lighting.

This requirement is fixture-specific.

### Contact-shadow guard

The close capture compares normalized ground beneath the subjects with an unobstructed ground control. The checker requires measurable contact-shadow contrast.

## Normal-map reference

The normal-map fixture uses the same neutral material and camera for:

- four flat controls;
- five subjects using the generated linear normal map.

The map is bound through the ordinary OpenGL material path.

```text
--capture-realism-reference normal_map wide|close solid|material_preview|rendered
```

The dedicated checker requires the five mapped regions to show measurable local rendered response above the four flat controls.

This validates active normal-map binding and tangent-space response. Production surface-authoring quality remains outside this fixture's scope.

## Color-space reference

The color-space fixture uses identical RGBA8 source bytes for:

- four sRGB-tagged subjects;
- five linear-tagged subjects.

The color-space descriptor travels through the ordinary material and OpenGL texture paths.

Base-color textures accept explicit sRGB or linear semantics. Normal, metallic/roughness, occlusion, transmission, and thickness data retain linear semantics.

```text
--capture-realism-reference color_space wide|close solid|material_preview|rendered
```

The checker requires sRGB and linear metadata and measures their paired rendered response.

Universal color management, display mastering, and scene-wide energy calibration remain outside this fixture's scope.

## Energy-response reference

The energy fixture keeps geometry, neutral base color, lighting, environment, and camera fixed.

It contains:

- three dielectric subjects;
- three metallic subjects;
- three secondary-response subjects covering transmission, clearcoat, and sheen.

```text
--capture-realism-reference energy wide|close solid|material_preview|rendered
```

The readiness record identifies the response groups and clipped-channel limit.

The checker requires:

- matching composition across Solid, Material Preview, and Rendered;
- visible group separation;
- bounded Rendered luminance;
- bounded clipping;
- a non-flat ordinary OpenGL PBR response.

This is a gross-energy regression guard for the supported fixture. It does not establish universal energy conservation across arbitrary materials, lights, exposures, or displays.

## IBL reference

The rendered-only IBL fixture uses a dedicated nine-subject metallic roughness ladder from `0.05` through `0.95`.

```text
--capture-realism-reference ibl wide|close rendered
```

`CAPTURE_READY_IBL_REFERENCE` is emitted only after the renderer reports:

- generated irradiance cube ready at resolution 32;
- seven-level prefilter chain ready;
- split-sum BRDF LUT ready at resolution 128.

The prefilter and split-sum integration use bounded 128-sample Hammersley sequences. The split-sum specular term combines the material’s normal-incidence Fresnel value (`F0`) with the integrated coefficient pair (`F0 * A + B`). The view-dependent Schlick factor is retained for analytical and live-sky approximations and for transmission, but is not reapplied to the static split-sum coefficient.

The checker verifies:

- visible roughness resolution across the prefiltered environment response;
- bounded image output;
- all nine close-view subjects remain readable;
- localized bright-knot/lobe regressions remain absent in the supported close-view fixture.

The current checker also includes a synthetic known-bad negative control for the localized reflection-knot defect. Passing that regression does not establish universal IBL accuracy across arbitrary HDR environments, materials, or hardware.

The shared UV-sphere fixture keeps triangle winding aligned with authored outward normals.

Production HDRI authoring, probe-grid blending, and universal IBL accuracy remain future work.

## Scene-probe reference

`SCENE_PROBE_REFERENCE` is rendered-only and uses the same nine-subject calibration fixture.

```text
--capture-realism-reference scene_probe wide|close rendered
```

Readiness requires two enabled local probes with the current scene content revision. The renderer must report:

- bounded probe diffuse transfer;
- probe prefiltering;
- overlap blending.

A restrained shadowless fill keeps all nine subjects readable while directional lighting, falloff, and probe contrast remain visible.

The image guard requires populated, bounded output and nine legible subjects.

The current two-probe OpenGL foundation does not provide a production irradiance volume, production probe grid, or guaranteed hidden/off-screen global illumination.

## Lighting and shadow reference

The lighting fixture isolates spatial light response using:

- nine same-material UV-sphere subjects;
- scene-owned directional/key/fill/rim light sources;
- the shared ground receiver;
- real shadow maps;
- the ordinary OpenGL Rendered path.

```text
--capture-realism-reference lighting wide|close solid|material_preview|rendered
```

Each lighting capture emits `CAPTURE_READY_LIGHTING_REFERENCE` metadata.

The checker requires:

- nine settled centered subjects;
- stable composition across Solid, Material Preview, and Rendered;
- a meaningful Rendered/Material Preview difference;
- measurable luminance differences between deterministic subject regions.

Rendered readiness also requires complete directional, cascade, and point shadow targets and records that state in capture metadata.

The PBR close checker independently requires contact-shadow contrast.

The lighting profile captures Rendered twice and bounds repeat-to-repeat image difference. This guards deterministic shadow/light output across fresh runs. Temporal anti-aliasing and hardware-independent pixel identity are not claimed by this test.

## Subsurface reference

The subsurface fixture uses nine subjects with the same camera, geometry, and lighting and captures three authored variants:

```text
--capture-realism-reference sss close opaque rendered
--capture-realism-reference sss close thin rendered
--capture-realism-reference sss close thick rendered
```

The checker requires:

- matching composition metadata;
- nine settled subjects;
- measurable image response between variants;
- measurable center-subject color response between variants.

This validates that authored subsurface amount and thickness reach the OpenGL material path with stable pixel response.

Production multi-scatter, screen-space, and ray-traced subsurface transport remain future work.

## SSGI reference and motion evidence

### Static SSGI reference

The SSGI profile is Rendered-only because the current indirect-diffuse term runs as a fullscreen post-process over HDR color and depth.

```text
--capture-realism-reference ssgi wide|close rendered
```

`CAPTURE_READY_SSGI_REFERENCE` is emitted only after the renderer reports an active screen-space indirect path for a settled frame.

The checker requires:

- deterministic nine-subject composition;
- non-flat image content;
- all evaluated subject patches remain legible in close capture;
- bounded HDR clipping;
- bounded over-bright pixels;
- bounded bright subject-edge halos;
- at least two enabled local probes;
- nonzero current probe generation;
- zero probe-capture failures.

The motion and performance profiles carry the same probe-health fields.

These checks cover activation, presentation stability, and gross artifacts in the supported OpenGL reference.

### Motion-stability reference

```text
--capture-realism-reference ssgi_motion close rendered output_directory
```

The motion profile emits `CAPTURE_READY_SSGI_MOTION_REFERENCE` records for settled `before` and `after` phases from one process.

The capture flow:

1. settles the initial frame;
2. performs one bounded in-process camera translation;
3. requests completed frames through application-owned OpenGL framebuffer readback;
4. converts the bounded readbacks into inspection images.

The Windows harness verifies:

- deterministic camera delta;
- matching dimensions;
- non-flat content;
- gross brightness bounds;
- bounded luminance-distribution change;
- a real sampled pixel difference.

Each phase also reports:

- temporal history readiness;
- allocation failures;
- motion-vector readiness.

The static baseline can begin with the safe fallback before its first history copy. Once history is valid, settled and moved perspective frames keep the bounded jitter/resolve path active. The moved phase must report valid history, enabled jitter, and a nonzero resolve count.

This evidence covers current-frame continuity for the supported OpenGL fixture. Artifact-free motion at every speed, complete temporal reconstruction quality, and production global illumination remain future work.

## SSGI performance evidence

```text
--capture-realism-reference ssgi_performance close rendered
```

The performance reference uses the same nine-subject scene at a fixed `1280x720` viewport.

The measurement flow:

1. wait for three settled frames;
2. record 32 bounded frame-time samples;
3. record 32 bounded scene-CPU timing samples;
4. record available OpenGL scene-GPU timing samples while SSGI is active.

The checker requires timer-query availability and rejects gross GPU runaway above the 100 ms reference budget.

The 100 ms threshold is a fixed-reference regression budget. It is not a universal frame-rate target or an isolated SSGI shader-cost measurement.

## Screen-space indirect diffuse lighting

Rendered presentation contains a bounded screen-space indirect-diffuse approximation.

For each receiver, the path:

- reconstructs current position and normal from depth;
- samples nearby visible HDR surfaces in eight directions;
- rejects samples outside bounded distance and thickness limits;
- caps source radiance;
- adds gathered indirect contribution in HDR before bloom and tone mapping.

The gather uses:

- symmetric receiver-depth reconstruction;
- depth-edge confidence;
- a small cross-filter on source radiance;
- bounded reconstructed source-facing response.

Back-facing depth samples do not contribute as valid emitters. Source-neighbor depth failure keeps the approximation conservative.

The close-reference image guard compares subject-edge brightness with a paired outward background sample. A localized bright annulus fails the guard. Normal scene illumination and background gradients remain valid.

Current screen-space indirect diffuse cannot see geometry that is outside the current view, hidden behind another surface, or absent from the depth/color buffers. Multi-bounce transport, probe-volume GI, hardware ray tracing, and path tracing are not implemented by this path.

## Scene-probe diffuse transfer

Captured scene-reflection probes can provide opaque materials with a bounded local diffuse color-transfer approximation.

The path uses five clamped cubemap samples around the receiver normal and reports activation through `rendered_reflection_probe_diffuse_active`.

SSGI reference readiness requires:

- screen-space indirect diffuse active;
- probe diffuse active;
- seven-level probe prefilter active;
- bounded two-probe overlap active.

Missing shader support or unavailable probe data falls back to the existing environment-lighting path.

### Probe overlap behavior

When two captured probe volumes contain a receiver, the renderer:

1. deterministically ranks a primary and secondary probe;
2. computes bounded inverse-score weights;
3. blends specular contributions;
4. blends diffuse contributions.

When one capture is valid, that probe is used. The shared environment path remains the fallback when no local capture is valid.

This is a bounded overlap implementation. Production probe-grid filtering, irradiance volumes, guaranteed hidden/off-screen contribution, and multi-bounce transport remain future work.

## Exposure and HDR-range reference

The renderer applies viewport exposure in linear HDR before the final ACES-style tone map.

The public engine boundary accepts finite exposure values from `-16` to `+16` stops and rejects invalid values.

The deterministic HDR-range reference captures the same nine-subject fixture, camera, layout, environment, and Rendered path at:

```text
--capture-realism-reference hdr close -2 rendered
--capture-realism-reference hdr close 0 rendered
--capture-realism-reference hdr close 2 rendered
```

`HDR_RANGE_REFERENCE` readiness records the requested exposure.

`scripts/check_hdr_range_visual_evidence_windows.ps1` verifies:

- identical composition;
- monotonic luminance response;
- spatially non-flat output;
- bounded clipping at `+2` stops.

This validates the supported OpenGL exposure/HDR response. Automatic exposure, HDR display calibration, and full HDR mastering remain future work.

Spectral rendering is not part of the current implementation. It remains research work until RGB PBR, indirect lighting, material import, color management, and reference-scene validation are mature.

## Direction

Future realism work should continue to use deterministic reference scenes and concrete visual defects as its evidence base.

Current reference coverage includes:

- PBR material response;
- lighting and shadows;
- normal mapping;
- texture color space;
- bounded energy response;
- IBL activation and roughness response;
- local scene probes;
- exposure/HDR range;
- bounded subsurface response;
- SSGI activation;
- SSGI motion continuity;
- bounded fixed-reference SSGI performance.

### Follow-up tracks

1. Extend PBR, lighting, and HDR references for roughness/metallic response, deeper IBL calibration, and light/shadow stability.
2. Replace the bounded subsurface approximation when production SSS profile, thickness, ownership, and performance contracts are defined.
3. Extend screen-space indirect-diffuse validation for leaks, halos, over-brightening, and deeper hardware-specific performance characterization.
4. Extend scene-probe diffuse transfer into a bounded irradiance-probe or probe-grid system with explicit capture, filtering, blending, and performance contracts.
5. Extend local reflection-probe placement, capture policy, and indirect-diffuse integration. Bounded two-probe overlap and roughness-aware SSR remain current foundations. Planar, hierarchical, off-screen, and production probe-grid reflection remain future work.
6. Retain rasterization as the broad hardware baseline while future renderer backends prepare for optional hardware ray tracing.
7. Evaluate a path-traced reference renderer later as a visual ground-truth tool for renderer development.

### Explicit particle single scattering

The native material type `HENKA_MATERIAL_TYPE_PARTICLE_SCATTER` is a
depth-tested, alpha-blended, vertex-colored particle presentation mode.
`henka_material_particle_scatter_default()` selects its supported flags.
It uses the same native material shader source and scene/environment/local-light
and shadow inputs as ordinary surfaces. Material shader contract version 2
explicitly compiles its particle-scattering variant; default version 1
retains the existing ordinary shader path. That variant uses an isotropic,
normalized single-scattering response. A shader missing the explicit
capability is rejected for this material type. Ordinary materials,
including blended vertex-color surfaces, do not opt in.

The particle renderer is not a volumetric fluid solver. The caller owns
particle simulation, optical coefficients, world-space mesh generation,
sort, and temporal lifetime. The shared shader approximates ambient
incident radiance with an analytic gradient mean or six-direction
environment quadrature. It applies scene lighting and native shadow
sampling to the particle response, with no emissive shortcut. An
opaque shadow-casting surface proxy, surface transmission, metallic,
subsurface, emissive, terrain or non-base-color texture modes are
incompatible and rejected. Native material and scene-document codecs preserve this explicit material type;
native material loading requires a compatible shader template. Older readers
that do not recognize the type reject it. Ordinary materials retain their existing type
values and shader contract.

This is a rendering primitive; it does not by itself create, simulate,
persist or play a particular vehicle's exhaust, smoke or sound.
