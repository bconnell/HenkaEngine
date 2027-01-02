# Native 3D character production

> **Status:** Native morph, skeleton, skinning and animation foundations are
> available within their documented scope. The native scene and standalone
> editable project paths persist rest rigs, current skin bindings, clip slots
> and explicit gameplay-start choices. Full character creation and production
> asset workflows, complete graphical and hardware acceptance, and generalized
> runtime animation remain open.

## Current scope and reading order

The implementation milestones below retain their original acceptance boundaries.
An early milestone's statement that a later feature is absent or pending is not
the current product limitation; read the current supported path alongside the
later milestone and exact candidate evidence.

| Current implemented path | Relevant contract and remaining boundary |
| --- | --- |
| Numeric and viewport bone editing | [Viewport rig selection](#viewport-rig-selection) and [direct joint translation and rotation](#direct-joint-translation-and-rotation); complete graphical and unified rig/pose history acceptance remains open. |
| Weights and preview | [Viewport weight painting](#viewport-weight-painting), [transactional weight edit history](#transactional-weight-edit-history) and [expandable skin influences](#expandable-skin-influences); dense surface heatmaps, representative latency and GPU skinning remain open. |
| Clip timeline and file assets | [Native animation timeline](#native-animation-timeline-and-clip-draft-ownership), [self-contained skin binding assets](#self-contained-skin-binding-assets-hskn-v1v2) and [expandable clip libraries](#expandable-character-clip-libraries); full production animation authoring is separate. |
| File-backed authoring and gameplay | [Explicit authored gameplay animation startup](#explicit-authored-gameplay-animation-startup) describes native metadata v7 and the shared Play coordinator. The [completion matrix](engine-completion-matrix.md#animation-scene-metadata) records the earlier scene metadata checks, and [saved skeletal slots in Play](current-capabilities.md#saved-skeletal-slots-in-play) records explicit runtime fades. |
| Remaining production work | Complete anatomy, garments, character creator and rig migration; physically credible contacts and turning, general animation graphs, live cursor persistence, representative graphics, hardware and packaged user workflow acceptance. |

The editor's session-owned live cursor, preview and undo history are distinct
from the durable authored rig, weights, clip slots and startup binding. No claim
of full production character completion follows from the native playback path.

## Safe character generation acceptance

The character generator is governed by the
[Safe Character Generation Standard](adult-only-character-creation.md).
Adult-only generation is the default. A distinct future child-character
generator may emit only fully clothed, integral-geometry characters, with
no underlying unclothed body or removal controls. The generation boundary,
not ordinary modeling or existing asset import/export, enforces these
constraints. Generic native mesh and morph APIs are not age attestations.
The product gate remains open until end-to-end native generator acceptance.

## Native sparse morph presets and sculpt export

The authoring runtime exports `henka/authoring_morph.h` through its public
umbrella headers. A morph set owns the immutable native rest mesh, and each
named target holds sparse local-space offsets addressed by stable logical
vertex IDs. Target identities are caller-selected nonzero 64-bit IDs, with
finite authored ranges containing the neutral value zero. Registration
copies and validates target data, rejects duplicate names, IDs and vertex
rows, and stores targets and deltas in canonical ID order. No fixed target
or per-vertex influence quota is imposed.

Evaluation accepts independent target selections, applies them from the
rest source rather than accumulating previous previews, and uses double
precision in canonical target-ID order. Selection ordering therefore does
not change the result. It retains topology, component identities, material
bindings and UV intent. Unknown/duplicate controls, nonfinite or out-of-range
values, numeric overflow and nonrenderable face geometry reject the
candidate. Only a completed candidate is published; the rest source and
prior caller-owned output remain unchanged. This is not a guarantee of
anatomical validity, self-intersection-free deformation, texture quality
or compatible skin/rig updates.

The self-contained `HMRP` v1 native preset stores the exact rest HAMS,
canonical sparse morph definitions, and every selected IEEE binary32
value; the existing atomic no-clobber stream authority publishes only
valid complete new files. The loader validates the whole document,
including exact ordered stable IDs, wire records, ranges, native evaluated
geometry and EOF before publishing. No platform-sized structs or pointers
are in the file. Output is owned by the caller. The format currently
represents mesh shape selections only; it does not store a complete
character's wardrobe, materials, rig, skeleton or animation assets beyond
the source mesh's existing native references.

During a sculpt preview, finish the stroke, enter a **Morph name** and choose
**Save New Morph**. The editor saves a new `.hmrp` file in the engine user
data directory. Apply and Cancel remain available after export. Saving does
not consume the preview, change the committed mesh or add an undo step.
Choose another name if the destination already exists.

The native `henka_authoring_morph_set_capture` API compares stable vertex,
edge and face identities and ordered corner connectivity. It records only
changed positions. Weight zero restores the committed rest mesh. Weight
one must exactly reproduce the sculpted positions using binary32 offsets.
It rejects unchanged shapes, topology edits and unrepresentable offsets.
UVs and appearance come from the rest mesh.

To reuse a saved preset, select an editable mesh with the matching committed
rest positions, stable logical identities and ordered connectivity. Enter
Vertex selection mode, expand **Sculpt Brush**, enter the saved **Morph name**
(without the extension), then choose **Preview Saved Morph**. Finish or cancel
any other preview first. The preview evaluates the saved selections on the
current mesh and preserves its appearance and UVs. **Apply Brush** commits the
shape through the ordinary authoring history; **Cancel Brush** preserves the
original. A mismatch or invalid file leaves the current source unchanged.

Focused tests cover sparse replay, invalid presets, live quad preview, save,
reload, overwrite refusal, apply, undo and redo. Programmatic weight adjustment
is available through the native API. General preset-library blending in the
editor, clothing fitting, rig migration and complete character creator
integration remain open.

## Integrated regression baseline

The December 31, 2026 [Windows CI baseline](https://github.com/bconnell/HenkaEngine/actions/runs/52994512602),
merged at `6c004ecab7df09302c07d17c21f385e097428e2d`, passed the registered
native authoring-morph, skeleton, skin-binding, skeletal-animation,
skeletal-player and Sandbox object-authoring tests. This establishes the
exercised runtime and scene-connected authoring contracts, not complete
human visual acceptance, arbitrary rig/asset round-trip or packaged character
creation. Subsequent implementation milestones retain the limitations of their
original isolated evidence; later integrated tests supersede historical
statements that the registered tests had not yet been executed.

## Skeletal rest hierarchy

The headless runtime exports `henka/skeleton.h` and `henka/skeleton_asset.h` through its umbrella header. A zero-initialized skeleton is an empty authoring draft. Append, replace and remove-last operations validate the candidate hierarchy. Joint indices are ordered and stable under those operations; a parent must precede its child, so cycles are rejected. Multiple roots are supported. Unique ASCII names, positive bone lengths, finite translations and unit rigid rotations are mandatory. Local +Y defines bone direction.

Joint storage grows through checked allocation up to the actual memory and uint32_t index representation; UINT32_MAX denotes no parent. There is no fixed 128-joint quota. A pose contains local transforms for the same ordered joints. Evaluation composes local rigid transforms with double-precision intermediate rotation and translation and emits column-major rest-global, pose-global and skin matrices. Skin matrices are posed global times inverse rest global; a null pose yields the exact identity skin palette. Nonunit scales, nonunit rotations, nonfinite values and unrepresentable global transforms are rejected. The output palette remains untouched on failure.

The version 1 skeleton settings record stores every joint name and exact binary32 rest fields as hexadecimal words. No native struct padding, pointer or platform-sized integer is serialized. File publication uses the existing atomic settings owner; loading validates the complete hierarchy and evaluability before publishing. Trusted caller-selected asset paths are required. The independent skeleton does not yet participate in Scene Document, asset-manager identities or editor undo. Dependent binding and clip migration is explicit; callers must not reinterpret old joint indices after removing joints.

The standalone `henka_skeleton_tests` target contains analytic hierarchy, rotation/inverse-bind, invalid edit, capacity, overflow and malformed settings coverage. The standalone runtime regressions pass in Windows Debug and Release. No persistent editor rig, skinning, timeline or Play acceptance is claimed by this slice.

## Rest binding, normalized weights and pose previews

The headless runtime now exports `henka/skin_binding.h`. A binding owns a private authoring-mesh clone, an exact ordered skeleton snapshot and one expandable immutable influence block per occupied physical vertex slot. Callers address vertices by stable logical ID; the snapshot never changes its topology. Automatic binding selects a caller-selected number of nearest rest-space bone segments and normalizes inverse squared distance weights, with equal weighting for exact zero-distance ties and deterministic bone-index tie breaking. Explicit weight replacement rejects duplicate, unknown, negative, zero or nonfinite influences and normalizes accepted records. A rest-space smoothstep brush targets an active joint weight, redistributing remaining weight without pruning any positive influence. Removing a sole influence without an alternate is a no-op. Every brush dab is transactional.

CPU linear blend deformation uses the pose's inverse bind palette and immutable rest source, not an earlier posed mesh. The output preserves topology, vertex identity, material regions and UVs; normal/tangent reconstruction uses the existing authoring evaluator. The null pose returns an exact rest clone. Finite mesh geometry is required, but global collision, triangle folding and deforming concave polygon correctness are not guaranteed by the skinning kernel.

The Sandbox authoring object owns a session rig and skin binding. While bound, rest-rig edits are explicitly rejected. Successful geometry publications invalidate binding freshness by revision without silently deleting painted weights. A stale binding requires explicit unbind/rebind. Only current bindings may be painted or posed. Skin preview refresh uses the existing transactional mesh/render/bounds path, retains the last valid pose on failure and restores the rest scene on cancel. Generic preview replacement or baking a skin pose through the generic commit path is rejected. This is a CPU authoring preview, not animated scene/Play or GPU skinning. At this original preview milestone, binding/rig drafts were session-owned. The later file and scene/project metadata paths and viewport controls are now documented above and below; GPU skinning and full graphical/production acceptance remain separate.

Regression sources cover analytic automatic weights, two-joint deformation, immutable snapshot isolation, weight normalization and influence retention, explicit rejection and overflow, and scene-connected pose preview rollback and geometry revision invalidation. Native skin-binding runtime regressions pass in Windows Debug and Release; feature-specific graphical acceptance remains outstanding.

## Sparse skeletal animation clips

The native headless clip owner stores an exact validated rest skeleton and expandable sparse local transform keys sorted by bone index and millisecond tick. Keys can be inserted, replaced, deleted or moved; moving onto an occupied time and shortening duration below an existing key are rejected. Unkeyed tracks evaluate to rest; tracks hold their nearest endpoint outside their keyed interval. Step and linear/shortest-arc quaternion interpolation are supported. Sampling clamps, loops, or ping-pongs a 64-bit elapsed tick without period overflow; loop endpoints are not implicitly interpolated. The pose mixer supports alias-safe local crossfades and optional per-bone weights. Rig comparison checks ordered names, parents, bone lengths and rest transforms, rather than only bone count.

The native version 1 clip file embeds its complete rest skeleton through the skeleton settings authority, plus ordered key records encoded as fixed-width binary32 hexadecimal fields. Loading rejects duplicate/out-of-order keys, malformed records and over-limit counts before returning an owned candidate. Saves use the existing atomic settings publication path. Trusted caller-selected paths are required. Tests cover interpolation, endpoint semantics, 64-bit clock boundaries, retiming, masked blend, capacity and actual file save/load with malformed duplicate rejection. Native skeletal animation regressions pass in Windows Debug and Release. A clip can be sampled into the pose consumed by the existing CPU skin preview; timeline UI, playback lifecycle, scene persistence and Play materialization are not completed by this slice.

## Native Rig & Skin controls

Object Details now has a Rig & Skin disclosure for the existing selected native authoring object. The form exposes bounded numeric joint names, earlier parent indices or root, positive length, local XYZ and unit quaternion XYZW. Bone navigation loads the selected joint; append, replace and remove-last publish only validated drafts. Auto Bind exposes a positive influence count or all bones; four is the editable starting value, not an engine limit. Bound hierarchies are locked; unbind requires a second explicit discard confirmation. Invalid geometry revisions keep stale weights but refuse painting and posing. Selected-vertex weight inspection displays the actual normalized influences and the radial brush controls target the selected joint. Joint preview edits operate on the last visible pose or rest pose, preserve other joints, reset a joint to rest, and cancel back to the committed rest render. Generic Apply controls exclude skin previews. Form ownership is scoped to the selected object and revision and reset on unregister and selection change.

This milestone established numeric native authoring with actual CPU-deformed mesh preview. Later sections cover viewport bone gizmos, radial weight painting, transaction history and persistence. The original numeric controls remain a supported alternative; dense surface heatmaps and unified persistent editing history remain open. The scene-connected regression covers authored weight changes, posed vertex movement, painting lock during pose preview and source restoration. Registered native regression execution is covered by the baseline above; screenshot and full interaction acceptance remain open.

## Deterministic skeletal player and crossfades

The headless skeletal player is a copyable cursor borrowing immutable, caller-owned clips. It starts, seeks, pauses, resumes, advances and crossfades between clips with exactly compatible ordered rest rigs. Clamp playback pauses at its last endpoint, while loop and ping-pong use bounded canonical phase arithmetic; even UINT64_MAX elapsed ticks cannot overflow the phase or fade clocks. A positive-duration transition advances both clocks and blends local poses, then adopts the incoming clip when the fade completes. Paused fades do not advance; nested transitions and seeking during a fade are rejected. The caller must keep both clips alive and unchanged while referenced. The cursor itself owns no heap storage; sampling reuses a correctly sized initialized output, and crossfades directly combine two sparse track streams without allocating intermediate poses.

The native object authoring bridge samples clips or players only for a current skin binding with the exact rest rig. Advancing a player evaluates a copy of its cursor and publishes the visible skin preview first; if evaluation or render publication fails, the previous cursor and last valid visible geometry remain. Native regressions include analytic sampling and crossfades, wrong-rig rejection, extreme clock values, visible animated vertex movement, scene revision exhaustion and cancellation back to rest. Registered native skeletal-player and object-authoring regression execution is covered by the baseline above. This preview bridge alone does not establish broader runtime or production acceptance. Later sections cover the actual editor timeline, persisted scene metadata and explicitly authored Play integration; general animation state graphs remain open.

## Native animation timeline and clip draft ownership

Each native authoring object owns an expandable library of skeletal clip slots. Each occupied slot retains the exact rest rig; incompatible rig changes are rejected while its clips remain. Key recording captures the selected joint's actual last visible pose, or its rest value when no pose preview is active, at the entered tick. Key insertion/replacement, retiming, duration changes and deletion use the native clip authority and reset an obsolete playback cursor. Mutation is rejected during active playback. Cancellation restores rest geometry and clears the cursor without deleting the clip. Destroy releases the owned clip; no draft silently replaces another.

The native Animation Clip panel exposes a selected-bone timeline ruler, key-location marks (128 display buckets; exact key timestamps remain in the numeric field), click-to-seek, previous/next key navigation, linear/step key recording, retiming, duration controls and clamp/loop/ping-pong playback. The selected object advances using bounded frame delta seconds with fractional millisecond retention. Nonselected registered objects and Play-locked authoring objects pause; invalid delta or failed publication pauses the editor cursor with a status message. Frame publication remains transactional and uses CPU mesh cloning and the existing render/bounds preview path, not GPU skinning; no real-time performance guarantee is established. Numeric joint editing is blocked during active playback.

Clip save/load uses explicit named files under the engine user-data animations directory, through the existing confined relative path and atomic settings owners. Saving may replace the explicitly named file; loading requires an empty draft and an exactly matching rest rig. Discarding a draft requires a second confirmation and never deletes the saved file. Named clip files remain independent from the native scene checkpoint, which also persists bound weights and the full slot library. The timeline exposes one selected clip at a time; gameplay startup is configured separately. Native regression source covers real pose key capture, fractional frame ticks, playback locks, pause, scrub, retiming, rig compatibility and rest cancellation. Windows build, execution and screenshot acceptance remain pending.

## Self-contained skin binding assets (HSKN v1/v2)

The headless skin binding owner can save and load one atomic binary character binding asset containing its rigid rest skeleton, native HAMS mesh, and exact stable-vertex influence records. No external geometry file, physical slot identity, pointer or native struct layout is required. The existing HAMS serializer/parser is reused through an internal stream boundary; standalone HAMS reads still reject trailing bytes. The existing reserved-temp, flush and atomic-replace owner publishes complete binding files.

The reader validates version, joint hierarchy and names, mesh capacities and topology, record count, stable vertex identity/order, ascending unique bone indices, finite positive normalized weights and end of stream. Float fields preserve binary32 representations, including painted weights without a second normalization. Sparse source slots compact through HAMS while stable vertex IDs remain authoritative. A nonempty output is rejected without replacement; an empty output remains empty on failure. Only trusted caller-selected paths are supported. No new dependency or reduced vertex ceiling is introduced. Editor asset selection, Scene Document/Play integration, animation library ownership, undo/redo and visual/performance acceptance remain pending.

Regression source exercises sparse logical IDs, exact custom-weight roundtrip, actual pose deformation after load, nonempty-output preservation, trailing-data rejection and successful replacement. Native skin-binding asset regressions pass in Windows Debug and Release.

## Native character binding import and export

Rig & Skin now exposes an explicit named HSKN file under the confined engine user-data characters directory. Save / Replace Rest Binding stores the immutable rest mesh, rig and painted weights rather than baking the current display pose. A stale binding can be saved explicitly as its last bound rest snapshot. Import creates a separate native scene entity and authoring bridge from the embedded source, retains the restored rig/weights, registers the object and binds the normal static authoring collider when physics is available. Failure removes only the newly created entity and its owned state. Selection does not change midway through Details traversal; select the imported character in the hierarchy. Play-locked imports are refused. Existing geometry, selection, history, clip and character objects are not overwritten.

This is independent scene character import/export, not a multi-clip character package, Asset Browser, Scene Document or native asset-manifest integration. Runtime material asset references must remain resolvable. Native test source exercises saving during a pose preview, rest-source restoration, separate object ownership and independent visible deformation. Registered native regression execution is covered by the baseline above; broader graphical acceptance remains open.

### Viewport rig selection

The Rig & Skin disclosure exposes **Show Bones / X-ray Select** for the active
character. Bone origins and +Y tips come from the same evaluated rest or visible
pose palette used by deformation, transformed into scene world space. Selected
bones are highlighted in amber; other bones are cyan. In Select tool mode the
explicit bone interaction consumes viewport clicks, including misses, rather
than changing mesh or object selection. Closest projected segment within eight
pixels wins, with stable bone order on ties. The selected bone loads the same
local numeric rest/pose controls. Animation playback locks editing; collapse,
object/revision changes and Play disable the mode. This is an X-ray overlay,
not depth-tested geometry or a drag gizmo. Segments with unprojectable endpoints
are omitted. Native graphical acceptance is pending.

### Viewport weight painting

With a current binding in rest mode, select a bone, set radius/strength/target,
then enable Viewport Weight Paint. Select-tool left drag issues an initial
surface dab and subsequent dabs after at least four pixels of movement, at
most one dab per frame. Ray intersection reuses the native face picker's
triangle fan, excluding its near-edge fallback. The closest hit is converted
from scene world to rest mesh space; the existing normalized, atomic radial
weight brush owns each dab. A miss changes no weight. A failed dab ends the
stroke; earlier successful dabs remain. Leaving the viewport or entering
navigation requires a new press. Bone selection and weight paint modes are
mutually exclusive. Blue-to-red X-ray markers read the selected bone's actual
weight; up to 1,024 physical slots are sampled to bound overlay work.
This is radial painting, not a depth-isolated or geodesic surface brush.
Concave fan limitations, high-speed stroke interpolation, whole-stroke
undo/redo, dense surface heatmaps and measured performance remain outstanding.

### Native clip library and crossfade authoring

Each character owns eight lazy clip slots; the selected slot supplies the
existing timeline, save/load and edit commands. Empty slots allocate nothing.
Slot switches restore rest geometry before changing ownership selection. Every
populated slot pins the exact rest rig. A compatible loaded slot can be a
crossfade target; the current source and incoming clocks advance through the
existing player, and the editor adopts the incoming slot only after a
successful visible frame at fade completion. Paused fades retain both clocks
and pin draft mutations. Resume uses the same cursor, not a restart. Explicit
cancel restores rest. The slot list, target slot, fade duration and transition
progress are exposed in the native panel. This is a bounded session library
with individual clip files, not a persisted transition graph or full character
package. The registered native clip/player tests are covered by the baseline above; broader runtime integration and graphical acceptance remain open.

### Bounded inverse kinematics

The native rigid skeleton exposes a caller-budgeted cyclic coordinate
descent solver targeting the selected effector's model-space bone tip.
An ancestor root bounds the chain; optional per-bone shortest-arc angular
limits constrain rotations relative to rest (zero locks, pi unrestricted).
Only chain-local rotations change. Up to 32 passes, deterministic opposite
direction handling, rollback of worsening steps, and final palette/segment
validation bound the solver. It returns the measured residual and whether
the tolerance was reached, including for unreachable targets. It does not
promise a global optimum. Invalid inputs leave both pose and report intact.
The Rig & Skin editor exposes the selected tip, root index, model-space
target and uniform angular limit; the resulting pose goes through the
existing scene preview and key recording authority. Per-joint limit editing,
hinge/swing-twist axes, persistent IK targets, interactive manipulation and
native acceptance remain outstanding. Regression source covers reachable,
locked, antiparallel, unreachable and invalid-chain cases.

### Transactional weight edit history

An explicit edit owns one before-state snapshot of the immutable binding's
weight array. Each complete viewport stroke commits one undo record; individual
numeric commands acquire their own transaction. Cancellation restores every
weight exactly. A failed viewport dab rolls back the whole stroke; normal
release or loss of viewport scope commits the successful dabs. No-op edits
retain redo; a new committed edit truncates redo. Undo/redo swap owned arrays
without allocations. History retains at most 16 steps and 8 MiB per binding,
plus a single in-progress snapshot; large meshes retain fewer steps. Direct
headless mutations outside a transaction invalidate old history only when
weights change. Save, unbind and geometry/pose publication reject an open
weight edit. Native Undo/Redo Weight Edit controls are scoped to the current
rest binding. History is session-only; persistent history and unified rig/clip
history remain outstanding. Native regressions are authored for grouped edits,
exact undo/redo, no-op, cancel, redo truncation and eviction; execution pending.

### Direct joint translation and rotation

With X-ray Bone Select active, Select picks a joint and the existing Move
and Rotate tools reuse the native gizmo model, hit testing, snapping and
drag solver at the selected joint origin. World results are converted into
model space and through the actual posed parent. Current bound rigs publish
real skin previews; unbound rigs without clip references edit the rest
joint. Rigid joint scaling is unsupported; world rotation requires positive
uniform entity scale. Numeric controls remain available otherwise. Every
drag evaluates against one fixed baseline, never the previous frame.
Normal release retains the last valid edit; Escape or scope loss attempts
to restore the exact prior rest/pose through native publication. A failed
restoration retains the last valid state and logs the failure. Rig and
timeline panels lock while dragging. Gizmo misses cannot fall through to
entity or component editing. Mathematical regressions cover parent-rotated
translation, noncommuting rotation and failure preservation. Interactive
native validation and unified rig/pose history remain pending.

### Bounded continuous viewport stroke sampling

The native weight paint input now samples the pointer segment between the last
processed position and the current position. Initial press issues exactly one
dab; motion below four viewport pixels accumulates until the next segment.
Each eligible segment is divided into equal intervals, with the current
endpoint included, and at most 16 ray tests and radial dabs are issued per
frame. Segments up to 64 pixels have intervals of at most four pixels; larger
jumps coarsen spacing to preserve bounded work. Each sample uses the actual
camera and rest-surface ray picker. A surface miss is skipped rather than
inventing a hit; a projection or brush error cancels the existing entire
stroke transaction. Viewport dimension changes or failed local-coordinate
conversion likewise cancel the stroke, rather than connecting incompatible
screen coordinate systems. Existing single-stroke undo/redo remains the sole
history authority. Sampling requires no heap allocation; ray and brush costs
still depend on the mesh. Regressions cover initial press, small motion,
ordered and reversed segments, bounded long jumps, extreme finite coordinates
and invalid inputs. Native compilation, interactive painting, dense surface
heatmaps and representative frame-time measurements remain pending.

### Expandable character clip libraries

Eight initially empty slots are a starting layout, not a content limit.
Additional slots grow the owned pointer array using checked geometric allocation;
individual clips keep their identity across growth. Allocation failure preserves
existing contents, and playback or a pending crossfade prevents slot changes.
The editor paginates the library in groups of eight and provides an Add Empty
Clip Slot command; all slots can be reached, including by crossfade target index.
This changes no existing individual clip format. Whole-library persistence and
native execution/graphical acceptance remain pending. The regression exercises
multiple reallocations, earlier pointer identity, clips beyond the original
range and transition adoption of an expanded slot.

### Scalable skeletal key storage and streamed clip files

The former 2,048-key runtime ceiling is removed. The sorted key array grows
through checked allocation, bounded by representable size and allocation
success rather than a fixed engine quota. Track ranges and lower bounds use
binary search, so pose evaluation skips entire tracks and the timeline queries
its display buckets without scanning all stored keys each frame. Insertion
in the middle of a sorted array still shifts later keys.

The existing v1 settings representation remains the writer for clips with up
to 2,048 keys and the reader for existing v1 files. Larger clips use HCL2:
explicit magic, hexadecimal duration and 64-bit key count, exact embedded
rig records, and the existing fixed-width key representation. The atomic
stream writer avoids the settings-map entry ceiling and whole-file buffering.
The reader incrementally allocates only for records received, checks ordered
unique keys and rig validity, rejects truncation/trailing data, and never
replaces a nonempty output. This is a format extension, not a key count cap.
A newer Henka reader is required for HCL2; the old v1 files remain readable.
The 32-bit millisecond timestamp and existing rigid skeleton representation
are unchanged. Native execution, allocation-pressure and performance evidence
remain pending. Regressions cover more than 8,000 keys, track queries, pose
sampling, lossless streamed roundtrip and malformed trailing data.

### Expandable, resource-aware weight history

The earlier fixed 16-step and 8 MiB history ceilings are removed. An edit
reserves its full before-state and enough metadata for a new undo record
before changing weights. A completed edit stores only changed physical
slots and their exact previous weights when that representation is smaller;
if optional compression cannot allocate, the reserved full snapshot is
retained. The immutable rest topology makes slot identities stable within
this binding. Undo and redo swap recorded values or full arrays without
allocation. No-op edits preserve redo, a new edit truncates redo, and an
explicit history clear releases storage without changing current weights.
The editor displays actual allocated history payload, metadata, pending
snapshot memory and step counts; clearing requires confirmation. There is
no automatic eviction based on a predetermined memory budget. An allocation
failure before an edit preserves the current weights and history. History
remains session-owned and memory-resident; disk-backed retention, operating
system resource-pressure monitoring, native acceptance and profiling are
separate outstanding work. Regression sources exercise 65 retained edits,
exact undo/redo, sparse storage, metadata and snapshot allocation failure,
full-record fallback, and explicit release.

### User-selected IK effort and precision

The former fixed maximum of 32 solver passes is removed. The caller requests
positive effort in the existing unsigned iteration representation; the solver
stops early at the tolerance or when a whole pass no longer improves the
residual. The editor exposes pass count and target tolerance and can refine
from its last visible pose. The report distinguishes target attainment,
stagnation, requested effort exhaustion, and final output precision loss.
The initial 32-pass field value is an editable starting choice, not a limit.
The current solve is synchronous; cancellation and hardware/time-sliced
scheduling for very expensive solves remain outstanding. The existing
rigid hierarchy and rotation constraints are unchanged. Native regression
source exercises high effort, one-pass exhaustion, continued refinement,
convergence, and invalid-request preservation.

### Lossless queued weight stroke scheduling

The earlier 16-sample frame cap and long-segment coarsening are superseded.
Captured screen segments enter a checked, dynamically growing FIFO with
camera, viewport and brush parameters. Samples are generated lazily at
intervals no larger than the selected spacing, including each endpoint;
no full sample array or fixed sample count is required. The editor exposes
spacing and a separate measured work time per frame. Defaults of four pixels
and four milliseconds are editable starting choices, not capability ceilings.
Faster processing completes more samples in a time slice; slower processing
retains pending segments across frames. Release drains the captured input
before committing one undo step. Escape or lost ownership with pending work
rolls back the transaction instead of silently accepting a partial stroke.
Camera changes close capture without connecting incompatible projections;
a changed object transform cancels rather than misapplying queued rays.
A new stroke waits until the prior transaction finishes. The scheduler
cannot interrupt a single expensive ray/brush operation; spatial acceleration,
measured frame-time acceptance, depth-aware picking and native interactive
validation remain outstanding. Regression source covers all 125 samples of
a 500-pixel segment, subpixel resolution, FIFO wrap and growth, preserved
capture state, allocation failure and representation errors.

## Expandable skin influences

Influences are caller-sized, limited by actual distinct rig membership, checked memory and numeric representation. The public weight view borrows immutable binding storage; the setter copies its input. Paint retains every positive influence and fails transactionally on unrepresentable weights. Snapshot/undo ownership shares immutable influence blocks and counts actual unique block allocation bytes separately from history indices. HSKN v1 remains readable and is written for up to four influences; HSKN v2 extends the same records to the actual rig count. Native editor controls accept a positive count or all. Regression source exercises sixteen automatic influences, thirteen painted influences, history, allocation rollback, asset roundtrip and analytic deformation. Native validation pending; GPU skinning remains outstanding.

## Scalable automatic influence selection

Automatic binding retains the requested nearest segments in a reusable maximum heap, ordered by squared distance and then stable bone index. Selection takes O(B log(K+1)) comparisons for B bones and K retained influences, with O(K) scratch storage reused across vertices, rather than repeatedly shifting an ordered list. Exact zero-distance ties, lower-index tie preference and canonical normalized bone ordering are preserved. Regression source covers late-arriving nearer segments, coincident bones, ties at the requested count, a single influence, nonuniform inverse-square weights and allocation balance. Native nearest-influence selection regressions pass in Windows Debug and Release; representative performance measurement remains outstanding.

## Sparse brush-dab preparation

Each dab prepares only changed immutable influence rows and an expandable slot/delta list. It no longer allocates or copies a mesh-capacity-sized pointer table on every dab. A miss requires no transaction allocation, and partial candidate failure releases only unpublished rows while preserving live weights and undo history. Commit swaps the prepared rows without additional allocation. Stroke-level history still reserves its existing full before-state at stroke begin; the dab optimization does not change undo/redo semantics. Vertex discovery still scans physical slots; spatial indexing and native latency measurements remain outstanding. Regression source covers an allocation-denied miss, failure after the first prepared row, exact state preservation, successful multirow publication and undo/redo.

## Indexed rest-space brush discovery

A binding can retain an optional sorted index of occupied rest vertices along the widest rest-coordinate axis, built at creation and after a validated asset load. Binary range lookup rejects vertices outside the brush's axis-aligned slab before exact three-dimensional radius and falloff evaluation. Stable physical slots remain the authoritative weight identity. Index allocation failure preserves the complete direct-scan path and never denies the binding or drops brush effects. Derived index storage is released with the binding and is not serialized. Worst-case slab occupancy remains linear; this is not a full three-dimensional spatial tree or measured frame-time guarantee. Regression source compares indexed and allocation-denied scan results across sparse slots and an exact radius boundary. Native indexed-brush equivalence regressions pass in Windows Debug and Release; representative profiling remains outstanding.

## Sparse first-touch stroke transactions

This supersedes the earlier full before-state reservation and optional history compression described above. Beginning an edit now reserves only history metadata, with no mesh-slot snapshot. Each changed vertex transfers its original immutable row into a checked expandable, slot-ordered journal on first touch; later dabs keep that original. All new journal storage is reserved before a dab publishes any live row. Failure leaves the current dab unpublished and the active transaction cancellable. Commit discards net-zero edits and transfers the existing journal to history without allocation; cancel, undo and redo transfer row ownership without allocation. History payload and pending snapshot diagnostics report actual allocated journal capacity. No persisted format changes. A wide stroke may touch every vertex; journal storage follows actual touched slots, not a fixed product limit. Sorted journal merging can revisit existing entries on newly touched slots; profiling and further indexing remain open. Native regression execution and performance acceptance remain pending.

## Linear canonical influence painting

Brush updates construct the selected joint directly at its ordered bone position, preserving every positive unselected influence. They validate and normalize the already ordered row without a general-purpose sort; arbitrary external and automatically generated input still passes through canonical sorting. The existing ascending-order double-precision sum and float normalization are retained, as are numeric failure, transactional publication and HSKN compatibility. The row construction and normalization are linear in actual influence count. Regression source covers unordered manual input, first/middle/last brush insertions, removal, normalized weight sum and cancellation. Native ordered weight-update regressions pass in Windows Debug and Release; measured speedup remains outstanding.

## Resource-adaptive multi-axis brush indexing

Optional acceleration uses the existing measured host working-byte advisory and checked representation arithmetic. When the additional allocation fits that advisory, rest vertices can be indexed along all three coordinate axes in one owned allocation. Each brush selects the smallest binary slab before the same exact three-dimensional radius and falloff test. Unknown telemetry or unsuccessful expanded allocation retains the widest-axis index; unsuccessful index allocation retains exact direct scanning. The advisory is not a memory reservation or product capacity restriction. A wide or densely overlapping query can still require linear candidate evaluation, and retained acceleration can now be explicitly resized or released, and stroke entry trims it when measured available working bytes fall below retained bytes. The regression fixture includes same-Y off-axis vertices, sparse slots and exact boundary comparisons with the allocation-denied path. Actual multi-axis activation depends on host telemetry; native and measured performance validation remain pending. No asset format change.

## Expandable skeletal ownership across the authoring pipeline

Skeletons, poses, palettes and segment lists are owning values backed by checked allocations for their actual membership. Initialize outputs to zero, use the clone functions for independent rig and pose ownership, and destroy each owner when finished. Never shallow-copy a live owning value. Successful output operations replace initialized destinations; allocation and validation failures preserve them. The C struct layout changes and consumers must rebuild. Existing settings, HCL2 and HSKN field layouts remain unchanged; new readers accept existing assets, while older readers retain their former 128-joint restriction.

Bindings and clips clone their rest rigs, readers expand from received records, IK scratch follows actual hierarchy size, and native editor previews and drag baselines own independent poses. Viewport drawing and picking traverse the evaluated segment count without a fixed projected-bone array. This removes the former joint-count quota, not the rigid transform contract, name representation or uint32_t index encoding. Regression sources exercise 1,026 joints in a deep hierarchy, 300-joint clip and binding assets, a 257-joint editor import, allocation failure and independent ownership. Native compilation, execution, visual acceptance and measured runtime performance remain pending; repeated evaluation allocations and GPU skinning remain separate work.

## Reclaimable brush acceleration

A caller can reconcile the retained spatial index to an explicit byte allowance and query actual retained bytes. The engine chooses three axes, the widest single axis, or exact scanning according to representability, allowance and allocation success. Zero bytes releases derived storage. A failed upgrade retains the smaller index; a downgrade releases the larger index before rebuilding. At stroke entry, measured working-byte telemetry can trigger downward reconciliation; individual dabs never rebuild indexes. Unknown telemetry retains the existing index. Rebuilding upward is explicit, avoiding automatic per-stroke churn. This never evicts authoritative weights or undo history. Regression source exercises both transitions, zero-byte release, allocation-denied upgrade and exact brush equality. Native execution and measured latency remain pending.

## Fused skeletal playback sampling

Validated immutable clip rigs are compared directly, without allocating validation-name scratch for each cursor operation. Both single-clip and crossfade sampling write the selected local transforms into a matching-sized initialized pose owner; a different-sized or empty destination requires one checked allocation before any publication. Crossfades walk the two sorted sparse track streams together, preserving exact endpoint, interpolation and clock semantics without materializing two full temporary poses. External rig and generic masked-pose APIs retain their full validation. Regression source compares a 300-joint fused fade against separately sampled and blended poses, tests allocation-denied output creation and checks storage reuse under allocation denial. Native fused playback sampling regressions pass in Windows Debug and Release; measured latency and editor preview/deformation allocation work remain outstanding.

## Native preview sampling integration correction

The native animation editor samples into independent reusable pose scratch and exchanges ownership with the visible pose only after deformation, render mesh, bounds and collider publication succeed. Steady-state playback reuses two pose allocations; the previous visible pose and cursor survive failed publication. Manual preview retains its independent copy contract. Scratch is released on cancellation, non-skin preview publication, commit, unbind and destruction. The former 60-second tick rejection is replaced by an explicit finite uint64 millisecond representation check. Regression sources exercise alternating storage, visible-pose rollback, long elapsed time and numeric overflow. Native compilation, execution and profiling remain pending; mesh/palette/render allocations are not eliminated.

The legacy HCL v1 reader no longer rejects more than 2,048 records. That value is retained only as a backward-compatible writer selection threshold for HCL2 streaming. Legacy declared counts are checked against actual distinct settings keys; rig count preflight requires two records per joint. Regression source constructs an independent 2,049-key v1 fixture and a false oversized declaration. Native expanded legacy clip regression passes in Windows Debug and Release.


## Explicit authored gameplay animation startup

In the native **Animation Clip** panel, an author can opt a current skin binding into gameplay by choosing **Use Selected Clip at Gameplay Start**, then selecting Once, Loop or Ping-pong with **Cycle Gameplay Playback Mode**. The independent Gameplay Start readout names the configured slot and mode even when an unrelated slot is selected in the editor. **Disable Gameplay Start** removes the binding; an object with an enabled startup clip cannot discard that slot or unbind its skin until it is explicitly disabled. Merely previewing/selecting a clip does not establish a gameplay binding.

Native metadata v7 wraps the existing bound v6 clip library with a required explicit startup slot and playback mode. Valid v1–v6 metadata remains non-autoplaying, and opt-out writes the original v6 schema. Load rejects an unauthorized empty or out-of-range slot, invalid mode, missing binding, unknown fields and lossy migrations. Both the scene checkpoint and standalone editable character project checkpoint preserve this authored choice.

Editor Play and the standalone project player share the existing game-authoring coordinator. The isolated candidate's configured native clip owners are prepared before Play-session callbacks. Any invalid dependency, allocation or render-mesh publication error rejects the whole candidate; no Edit geometry, saved files or callbacks are published. The same authoritative skin/clip path drives subsequent fixed-tick evaluation and explicit runtime clip activation. Stop discards runtime geometry and clip state; a fresh Play starts explicitly bound clips at phase zero. Other clip slots remain opt-in only. This is initial playback, not an animation state machine, scripted transition graph, IK locomotion or guaranteed real-time skinning.

### Linear classification of surface, line and point geometry

The renderer bridge validates the source topology as before, then scans
active edges once and marks their endpoint physical slots in a transient
bitset (one bit per admitted vertex-capacity slot). A validated face corner
is incident to its boundary edge; isolated points are therefore precisely
active vertices without an incident edge. Sparse stable logical IDs are
resolved to physical slots rather than indexed directly. The existing
surface, loose-line and isolated-point publication order and mesh creation
paths are preserved. Allocation or classification failures publish no mesh.
This removes the repeated vertex-by-edge scan from every skin pose
publication without changing topology, shading, tangents, animation poses,
or render quality. It is not a claim that all per-tick mesh allocation or
skeleton evaluation work is eliminated.
