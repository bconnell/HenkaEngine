# Contributing

Henka Engine is in an early foundation phase. Contributions should favor clarity, scoped changes, and honest documentation over feature sprawl.

Start with the [contributor documentation guide](docs/README.md#contributor-orientation) to find subsystem ownership, build instructions, and validation requirements.

## Ground rules

- Build from the repository root with CMake.
- Keep the public API small and explicit.
- Use the `henka_` prefix for public symbols.
- Match every create function with a destroy function.
- Validate inputs and return structured errors instead of failing silently.
- Keep files focused. If a source file starts carrying multiple responsibilities, split it.
- Update docs when behavior or project status changes.
- Write user-facing text for the person using the engine or sandbox, not for the developer implementing the feature.

## Contribution review and roadmap alignment

Thank you for taking the time to contribute. Reviewers assess proposed changes
against the [roadmap](docs/roadmap.md), the [completion and acceptance checklist](docs/engine-completion-matrix.md)
and the project's existing architecture and design decisions.

- **Roadmap-aligned changes:** contributions that implement an established
  direction may be integrated after all applicable engineering and acceptance
  gates pass. A successful CI run alone does not establish acceptance.
- **Improvements to existing work:** if a contribution overlaps with work
  already underway, compare the implementations on correctness, maintainability,
  measurable behavior, compatibility, and performance. Prefer the better
  approach, reconcile overlapping changes, preserve regression coverage, and
  credit the contributor. Do not reject a better solution merely because a
  maintainer started a different one first.
- **New or undecided directions:** proposals outside the established roadmap,
  or involving a design decision not yet made by the project owner, require the
  owner's direction before integration. Discuss the scope before investing in
  significant implementation work. An open proposal is welcome, not a promise
  that a new feature will be merged.

Reviewers should explain decisions constructively, distinguish required fixes
from optional suggestions, preserve author and license attribution, and request
only changes justified by the project contract. Maintain the same quality,
security, compatibility and validation requirements for maintainer and community
contributions. Maintainers are responsible for applying all project acceptance
criteria, including those not directly available to outside contributors.

## Finding the right editor module

Keep `examples/sandbox3d/main.c` as the application coordinator rather than the
home for unrelated reusable behavior. The following existing modules provide
narrow entry points for common contributions:

| Responsibility | Source in `examples/sandbox3d/` |
| --- | --- |
| Capture option parsing, reference kind and IBL diagnostic classification | `capture_options.c`, `capture_options.h` |
| Editor layout, text and workspace state | `editor_layout.c`, `editor_text_layout.c`, `workspace_tools.c`, `workspace_persistence.c` |
| Editor numeric field parsing | `editor_numeric_fields.c`, `editor_numeric_fields.h` |
| Modeling selection and operator behavior | `modeling_selection.c`, `modeling_selection_commands.c`, `modeling_operator.c` |
| Asset authoring and document transitions | `authoring_asset_controller.c`, `authoring_asset_document.c`, `document_transition.c` |
| Project Play sessions, progress and travel | `play_session.c`, `project_progress.c`, `project_route_travel.c` |
| Runtime-independent realism detail and studio fixtures | `realism_detail.c`, `studio_environment.c` |

For further extractions, first characterize the existing behavior with tests;
move coherent responsibilities to independently compiled modules with explicit
inputs, and keep private application state at its owner. Preserve command names,
serialization, ownership, and observable rendering behavior. Update the affected
native tests and source-contract checks to follow the implementation, rather
than weaken or duplicate the contracts. Avoid splitting files solely by length
or introducing a new shared mutable state object to make a move easier.

## Suggested workflow

1. Create a branch for the change.
2. Identify the impacted implementation, documentation and dependent contracts. Use the [active capability closure checklist](docs/engine-completion-matrix.md#active-capability-closure-checklist) to track every applicable surface, including the programmatic harness. Build affected targets when source changes require it.
3. Run focused local regressions for the changed boundary. Reuse existing evidence only where relevant source, configuration, dependencies, environment and acceptance contract are unchanged. Broaden validation for shared architecture and cumulative integration/release. Do not skip required gates or repeat successful unrelated jobs merely to diagnose a failure.
4. Run the sandbox if the change affects startup, platform, input, or rendering.
5. Keep commits descriptive and scoped to the change.

## Before opening a pull request

- Confirm generated files and local build output are not staged.
- For documentation-only changes, run documentation truth, public hygiene and repository integrity checks. For code changes, run applicable product tests; full required PR checks remain mandatory.
- Ordinary work-branch pushes do not trigger duplicate Windows CI; pull requests, main pushes and explicit dispatch do. See [building and validation](docs/building.md#tests).
- Make sure README and docs still describe the current state accurately.
- Use neutral, feature-specific branch names, full commit messages, and pull request titles and descriptions. Run the public-content check against the proposed metadata before publication. CI also verifies introduced commit messages and submitted metadata; it cannot retract text sent before the check ran.
- Call out known limitations clearly. Do not gloss over them.
- Check runtime help and visible error messages for clarity and tone.
