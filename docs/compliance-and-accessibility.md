# Compliance and accessibility

This page is the entry point for Henka Engine's release controls, accessibility
status, and verification requirements. It describes the evidence available for
the engine, not independent certification or legal advice.

## Governance and public records

- [Engine license](../LICENSE) and [contribution requirements](../CONTRIBUTING.md).
- [Responsible security reporting](../SECURITY.md) and [community conduct](../CODE_OF_CONDUCT.md).
- [Support and sponsorship terms](../SUPPORT.md).
- [Coding standard](coding-standard.md), [completion matrix](engine-completion-matrix.md),
  and [current capability status](current-capabilities.md).
- [Build and package provenance](package-provenance.md) and
  [supported platform status](platform-support.md).

A passing build or test proves only the tested source and workload. A capability
is not release-ready merely because a branch exists or a demonstration runs.
Platform, packaging, license, security, privacy, accessibility and real product
acceptance are independent release considerations.

## Accessibility status

| Area | Current evidence | Open acceptance |
| --- | --- | --- |
| Typography and UI scale | Bundled readable font, license and integrity checks, global UI scale, layout and typography tests. | Physical high-DPI monitor and scaling review across supported display configurations. |
| Keyboard and focus | Menu navigation and native G/R/S component editing have exercised keyboard paths. Physical right-Shift and right-Ctrl now support their built-in modifier behavior. Right Alt remains separately addressable without automatic Left Alt or Ctrl aliasing, preserving AltGr text input; native event and persistence regressions verify the key routes. Actual focused-panel Ctrl+M maximize/restore passed at 100% and 200% UI scale; the existing packaged gate now checks this behavior. Dirty-scene confirmation has verified visible keyboard focus and Save/Discard/Cancel at 100% and 200% scale without an unsafe default Enter action; saved edits survive a fresh process. Native Scene Objects keyboard navigation selects canonical nested rows, changes pages without changing selected objects, and preserves pointer selection; exercised at 100% and 200% UI scale. A measured responsive pager keeps full labels and distinct controls at narrow scaled widths; native and packaged-parser regressions reject overlap. Inspector group reordering now preserves canonical group identity; actual pointer and keyboard reordering and fresh-settings reopen passed at 100% and 200% scale. | End-to-end keyboard-only editor workflows, visible focus and accessible control order, including modal and error states. |
| Visual feedback | Source topology markers and explicit state labels; narrower selection overlays and consistent winding selection have been tested. | Independent contrast, color-independent status, legibility under varied display conditions, and physical high-DPI interaction acceptance. Native screen-space picking and simulated DPI transitions are covered. An ordered rendering regression and matched 200% capture verify that the compass projection label is no longer obscured by its information backing. A subsequent compact, measured information strip retained legible 60×20 physical-pixel projection text (11.57:1 sampled contrast), readable hovered text and separated position labels, without intercepting ordinary scene selection. |
| Assistive technology | No complete independently verified assistive-technology result. | Screen-reader exposure, accessible names/roles/states and platform assistive-technology integration. |
| Game-facing accessibility | The roadmap documents scalable UI, input remapping, captions, contrast and motion options. | Native product acceptance of these features in real exported games. |

See [editor UI](ui.md), [editor controls](editor-controls.md),
[manual editor QA](qa/sandbox3d-manual-checklist.md) and the
[accessibility and layout roadmap](roadmap-next-phases.md#accessibility-and-layout-acceptance).
No WCAG or other accessibility certification is claimed.

Editor presentation improves alongside the actual game-authoring workflows:
use a cohesive native icon system, contextual rather than crowded toolbars,
clear spacing and visual hierarchy, compact viewport overlays and collapsible
inspector regions where applicable. Retain working interactions, canonical
state, shortcuts and keyboard accessibility. Validate each changed workflow
in actual rendered captures at its supported UI scales and viewport sizes,
with negative checks for overlap, clipped labels and inaccessible controls;
do not replace functioning engine systems merely for cosmetic change.

## Distribution and compliance boundaries

The repository includes an MIT license, bundled font license files, third-party
license records, pinned dependencies, and package provenance controls.
The Windows sandbox packaging path now stages the engine license and notices
from the exact enabled, pinned dependencies. It publishes a hashed notice
manifest and verifies required provider entries before activation. Missing
source notices, an altered or missing file, or an omitted enabled provider
must fail the gate. The exact pinned KTX `NOTICE.md` is an upstream tracked
symbolic alias of `LICENSE.md`. Only that verified path, commit, mode and
blob pair is materialized from canonical Git bytes as an ordinary notice
file; arbitrary reparse points, unexpected link targets, modified source
bytes and package notice tampering remain rejected. Portable policy regressions passed; complete Windows
package execution with the actual pinned inputs remains unverified for this
candidate. The app-local runtime DLL gate records CMake-declared dependencies and hashes;
undeclared, missing or altered DLLs are rejected. CI-only software OpenGL is
excluded only through its verified pinned-source and target ownership receipt.
Windows and serviced MSVC runtime dependencies are a separate distribution
review. Existing local user-data preservation is not a sanitized distributable
export; the package metadata identifies that scope. The dedicated server uses
a target-specific build receipt and separate configured notice matrix, without
client SDL/KTX notices. Its local operator settings and saves remain distinct
from distributable files; smoke uses a separate owned save root. Portable
policy checks have passed, and the included Windows CI now includes a bounded
server package and isolated recovery gate. Actual Windows server package execution and
final linked-object inventory remain open. External game and server templates
preserve the selected engine notice without replacing project licensing, and
mark their build output as development-only. Full distribution and asset-rights
verification are separate. Project-specific privacy, consumer protection, publishing, content and
advertising obligations require separate evidence before commercial use.
An engine demonstration does not establish these obligations for a particular
game or deployment.

## Verification and regression gates

Required gates are evidence-backed. For each reproducible defect, retain a
failing observation, repair the owning contract, and add or strengthen a
persistent regression when it can detect recurrence. Cover dependent interfaces
and error cases; never weaken a gate merely to make it pass.

| Gate | Minimum evidence |
| --- | --- |
| Requirements and compliance | Current requirements, scope, applicable public records, dependency and entitlement boundaries. |
| Implementation and regression | Root cause, independent review, red-to-green test, affected behavior and dependencies. |
| Execution and accessibility | Actual editor, runtime or package behavior; keyboard, pointer, scaling, focus and feedback where relevant; negative controls. |
| Integration and recovery | Exact source identity, full applicable tests, state and file ownership, cleanup, and outstanding exclusions. |

Native selection, editable scene growth, render/capture protocol isolation and
standalone player output recovery have focused regression coverage. The
[completion matrix](engine-completion-matrix.md) records the detailed findings
and scopes. Cloud software-rendered execution does not substitute for physical
Windows, GPU, audio or assistive-technology testing where those are required.
