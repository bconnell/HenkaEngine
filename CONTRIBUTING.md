# Contributing

Henka Engine is in an early foundation phase. Contributions should favor clarity, scoped changes, and honest documentation over feature sprawl.

## Ground rules

- Build from the repository root with CMake.
- Keep the public API small and explicit.
- Use the `henka_` prefix for public symbols.
- Match every create function with a destroy function.
- Validate inputs and return structured errors instead of failing silently.
- Keep files focused. If a source file starts carrying multiple responsibilities, split it.
- Update docs when behavior or project status changes.
- Write user-facing text for the person using the engine or sandbox, not for the developer implementing the feature.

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
