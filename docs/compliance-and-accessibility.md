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
| Keyboard and focus | Menu navigation and native G/R/S component editing have exercised keyboard paths. Physical right-Shift now follows the same built-in modifier behavior as left-Shift; native event and persistence regressions verify the key route. | End-to-end keyboard-only editor workflows, visible focus and accessible control order, including modal and error states. |
| Visual feedback | Source topology markers and explicit state labels; narrower selection overlays and consistent winding selection have been tested. | Independent contrast, color-independent status, legibility under varied display conditions, and consistent logical-pixel interaction targets across zoom and DPI. |
| Assistive technology | No complete independently verified assistive-technology result. | Screen-reader exposure, accessible names/roles/states and platform assistive-technology integration. |
| Game-facing accessibility | The roadmap documents scalable UI, input remapping, captions, contrast and motion options. | Native product acceptance of these features in real exported games. |

See [editor UI](ui.md), [editor controls](editor-controls.md),
[manual editor QA](qa/sandbox3d-manual-checklist.md) and the
[accessibility and layout roadmap](roadmap-next-phases.md#accessibility-and-layout-acceptance).
No WCAG or other accessibility certification is claimed.

## Distribution and compliance boundaries

The repository includes an MIT license, bundled font license files, third-party
license records, pinned dependencies, and package provenance controls.
The Windows sandbox packaging path now stages the engine license and notices
from the exact enabled, pinned dependencies. It publishes a hashed notice
manifest and verifies required provider entries before activation. Missing
source notices, an altered or missing file, or an omitted enabled provider
must fail the gate. Portable policy regressions passed; complete Windows
package execution with the actual pinned inputs remains unverified for this
candidate. An inventory of every copied runtime DLL and other distribution
surface remains necessary before claiming complete license compliance.
Project-specific privacy, consumer protection, publishing, content and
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
