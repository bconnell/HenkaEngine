# Mesh combination validation

Base commit 52b68834319a03ab8fff749a7af26047f235c51e. The first part supplies the active local space and retains its IDs. Other parts receive explicit ID mappings. Callers retain every source and own the returned candidate. The active instance still supplies its own default material.

The focused GCC C17 test passed with warnings as errors, AddressSanitizer and UndefinedBehaviorSanitizer. A translation of 1e30 exposed a collapsed edge before the guard was added. The regression requires rejection and empty output. All 23 injected allocation failures returned to the allocation baseline and allowed an immediate retry. The test also exercises mirrored winding, UVs, seams, loose edges, shared source data, rotated geometry, distinct material sections, file creation, overwrite refusal and reopening.

LeakSanitizer could not run under process tracing. Windows compilation, dense performance, editor selection, scene ownership transfer, history across capacity changes, and visible save, reopen and playback acceptance remain open. No scene consumes the candidate yet.

## Object membership

The scene list and viewport object picks use Shift to add and Ctrl to toggle. Ctrl takes priority when both are down. An ordinary click replaces the set. Component hits keep their existing priority. Removing the active object leaves the other members selected without choosing a replacement. The details panel and transforms continue to use the active object only.

The native action regression suite and focused membership test passed under GCC C17 with AddressSanitizer and UndefinedBehaviorSanitizer, with leak detection disabled. They exercise selection failure, dry runs, add, toggle, replace, clear, scene reassignment, deletion, and hide and show commands. The sandbox translation unit passed strict syntax checking. Real pointer interaction, active versus passive visual distinction, direct external visibility changes, and combining the selected scene entities remain open.

## Capacity changes in mesh history

A combined candidate with two faces failed to checkpoint against the single face original. The history compared every operation with the first snapshot. Checkpointing now allows growth within the same lineage. Undo and redo check the current descriptor before restoring the destination snapshot. The regression rejects a foreign reopened mesh and a stale original, checks failed undo allocation, restores both material sections and UVs on redo, and verifies that an edit after undo discards redo.

The focused combination test and existing authoring mesh suite passed with the sanitizer configuration above. Building and running the latter took 16.333 seconds, including 0.152 CPU seconds for the 4096 edge bridge. This covers mesh history only. Scene membership, render ownership and references across object removal still require separate acceptance.

## Editor history ownership

A focused AddressSanitizer reproduction injected allocation failure immediately after a test render adapter returned. Selection restoration failed after the editor had adopted the new mesh. The failure handler freed it. The next validation read freed memory. This adapter isolates publication and provides no evidence of graphical behavior.

History now reserves stack capacity before publication and changes the stacks only after the editor accepts the replacement. Component buffers are built against the destination geometry before rendering. The focused reproduction passed after repair. An independent allocation sweep rejected 31 undo attempts and 30 redo attempts before success with zero tracked allocations left. The full authoring mesh suite and combination regression passed under the same GCC sanitizer configuration. The focused Windows job covers the native editor with the real renderer. Its result is pending.

## Build target and integration checks

On Windows run 52415295201 the object membership test failed at link time:
its target used `henka_runtime`, which does not contain the client-owned
`action.c`. The same unresolved symbols were reproduced in a Linux
headless build. The test now links `henka` and is registered only when
`HENKA_BUILD_CLIENT` is enabled. No membership assertions were removed.
The revised Linux headless suite passed 112/112 (15.91 seconds), including
mesh combine. The merged reflection/selection source passed the native
membership executable and the action, sandbox interaction and object
authoring groups on Linux with SDL offscreen, Mesa llvmpipe OpenGL 4.5,
and KTX2 disabled for this focused build. This was real OpenGL execution,
not desktop pointer acceptance or a full Linux product claim.

The native IBL capture and checker are retained in the canonical Windows
CI job, using the already-built editor and pinned software OpenGL. Both
views and their hash/provenance assertions are mandatory; the separate
recovery workflows remain in their branch history rather than duplicating
ordinary integrated CI. Windows exact integrated CI is still required.

## Selection eligibility and Linux editor portability

The prior focused Windows authoring run 52416682070 compiled and passed
mesh/combine/object membership. Its editor invocation changed directory
into the `tests` subdirectory. Six shader/model loads failed because the
assets are copied to the build root; the registered CTest contract uses
that root. This failure is not a passing Windows editor run. The
canonical workflow retains those same groups via CTest.

A red native membership regression demonstrated that an external
hide/show cycle revived passive selection without a new user action.
Visibility and helper-role changes now stamp the affected entity using
the existing scene content revision in the same authoritative mutation.
The action context records that identity for active and passive members;
read queries and future selection operations do not admit stale members.
Single, world-batch and local-batch presentation, direct visibility,
helper round-trip, and unrelated/no-op updates are covered. Explicit
legacy hidden-object inspection remains possible. No scene persistence
format changes or extra global revision increments are required.

Linux strict GCC rejected the script preview line-number buffer because
`size_t` formatting can require more than 16 characters. The buffer now
uses a portable bit-width-derived bound; the complete scoped native
Sandbox build passed after the repair. Linux headless 112/112 passed
again (16.32 seconds), and the native membership and action, interaction,
and object-authoring groups passed using the existing build-root assets
and Mesa offscreen renderer. KTX2 was disabled only for the Linux focused
build; normal Windows CI retains its original KTX2 support.
