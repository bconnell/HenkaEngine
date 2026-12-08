# Advanced sky and weather staging

Base: integrated sky stack repair, PR #102, commit `5ea9da8dc7b6f5ebc19d9f8134701381e5e0b977`.
Existing hosted run 47925591862 passed all three gates. Run 47925579328 passed Release and sanitizer but failed packaged product-startup Add Cube/Game Authoring. Do not treat the second run as fully accepted. No new hosted workflows requested.

## Unified deterministic weather tracks

The scene now exposes a caller-owned 256-key weather track with integer ticks, hold/linear/smooth interpolation, clamped or cyclic evaluation and deterministic random access. Cloud blending shares the prior validated cloud interpolation, including unauthored disabled endpoint handling. Aerial extinction, rain, snow, precipitation wind, periodic offsets and storm strength/phase participate in one sample. Looping tracks interpolate the last key to the first over an explicit seam; exact keys preserve authored values. All keys are validated before sampling, including future keys. The atomic scene apply updates only weather fields, preserves solar time, direct light state and texture ownership, and consumes a single content/render revision or none on equality. Both revision watermarks are preflighted; no partial weather publication.

This track is explicitly sampled by the application. It is not an implicit clock, wind integration, persisted timeline asset, or editor control. HSCN v18 still owns its existing cloud/haze values; precipitation and the track remain runtime data. Do not advance the independent cloud/precipitation clocks and apply authored phases as competing authorities. Regression covers seam and maximum tick, periodic phases, smooth and held interpolation, malformed future keys, disabled cloud endpoints, full track capacity, revision rollback, no-op and mode rejection. Native acceptance pending.

## Next gates

- Persist and edit weather tracks through a defined authored asset boundary.
- Verify runtime timeline playback in native renderer and editor, including cloud/IBL/shadow coherence.
- Measure sky rendering cost and resource budgets; no new claims of visual or performance acceptance.
- Reconcile existing stack with current main via Codex; no direct main modifications or additional CI.

## Persistent weather assets and explicit playback

HWTK v1 stores a bounded authored track, explicit tick rate (1–1,000,000 ticks/s), loop period, and up to 256 keys using little-endian fixed-width records and CRC32. Maximum size 27,676 bytes. Exact-size preflight, count-only encoding, scratch decode and semantic validation preserve the destination on malformed input. File operations are explicit and confined to trusted roots, use exclusive sibling temporary files and the existing atomic replacement primitive; no power-loss or symlink sandbox guarantee. Stable-tick transactional edits erase before insert, support full-capacity replacement, and reject a missing initial key. Caller-owned integer playback saturates nonlooping tracks or uses overflow-safe modular addition for loops; scene publication must succeed before cursor publication. It does not drive solar time. Tests cover corruption/truncation, repaired CRC invalid fields, max capacity, loop overflow, rollback and key edits. File I/O/native UI and full engine validation remain open. No CI requested.

Native sky regression now additionally decodes a two-key weather asset, advances to a rain/storm key, checks actual framebuffer differences, re-seeks without a revision change, and checks repeat rendering and loop reset. File regression checks explicit round trip, preservation of a preexisting temporary and destination, bounded-buffer rejection and path traversal refusal. These tests are written but not executed in this environment. The native visual gate may reveal temporal renderer differences and must not be weakened merely to obtain a pass.

## Native weather authoring workbench

The opt-in `henka_weather_workbench` example renders the scene's real procedural environment with a scrollable key-authoring panel: play/pause, key seeking, second stepping, looping, key insert/delete, precipitation/cloud/haze/phase and outgoing curve editing, one-entry undo/redo, explicit HWTK save/load. Edits stage a candidate track and publish only after canonical scene sampling succeeds. Preview converts bounded elapsed time to integer ticks; solar time remains paused and no independent weather clock competes with the track. It borrows the existing engine scene and UI, not a custom renderer. Build explicitly with `cmake --build <configured-build-directory> --target henka_weather_workbench --config Release`. The example is excluded from default builds and packaging. Native build, interactive layout and rendering acceptance remain pending. It is not a production Sandbox3D inspector, HSCN integration or full timeline graph.

### Isolated playback acceptance evidence (2026-12-08)

The exact 1,243-byte player seek/advance excerpt in `engine/src/core/weather_track.c` at commit `8d02d605825ba27deef90239e3722ad4ae9706a9` matched FNV-1a 32-bit checksum 1464847938. The isolated C11 harness ran 300,900 cases: 900 explicit loop-boundary combinations, 100,000 deterministic randomized modular advances, 100,000 saturating nonlooping advances, and 100,000 scene rejection/cursor rollback checks. An independent unsigned 128-bit arithmetic oracle supplied expected values. GCC flags: -std=c11 -Wall -Wextra -Werror -Wconversion -Wshadow -pedantic -O2 -fsanitize=undefined -fno-sanitize-recover=all. All passed. Track validation and canonical scene publication were minimal interface doubles, not production engine code. This evidence establishes the isolated cursor arithmetic and success-gated publication behavior; it does not validate HWTK encoding/decoding, native renderer, file I/O, workbench layout, or integrated engine behavior. Those remain explicit acceptance gates. No hosted runs requested.
