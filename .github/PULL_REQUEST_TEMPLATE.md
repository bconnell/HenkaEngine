# Pull Request

## Summary

Describe what changed and why.

## Scope

What is included in this pull request?

## User-visible behavior

Describe any behavior that users, developers, or testers can see.

## Capability closure checklist

For each affected capability, record the matrix row, exact candidate and evidence.
Mark an item verified only with evidence; if unchanged or not applicable, explain
why. Keep applicable open items visible as limitations, not completed work.

- [ ] Core implementation, public contracts and dependencies reviewed
- [ ] Editor, runtime/Play and external-project integration reviewed
- [ ] Asset and persistence lifecycle, undo/redo and recovery reviewed
- [ ] Applicable Action API, programmatic harness/MCP, CLI or headless interface updated and exercised
- [ ] Actual behavior and visual/physical fidelity verified where claimed
- [ ] Native artifact provenance and applicable public showcase acceptance recorded; disputed classification remains open
- [ ] Focused and dependent regression evidence recorded; existing required gates retained
- [ ] Completion matrix, applicable capability status, help and harness docs kept current
- [ ] Exact tested packaging, compatibility and remaining acceptance gaps recorded if affected

See the [active capability closure checklist](../docs/engine-completion-matrix.md#active-capability-closure-checklist).
Use the existing test cadence; reserve targeted local checks for hardware-dependent
or human visual acceptance.

## Validation

List the commands or checks that were run.

- [ ] Build completed
- [ ] Tests completed
- [ ] Packaging checked if affected
- [ ] Sandbox manually checked if startup, input, rendering, UI, camera, scene, or transform behavior changed
- [ ] External project template checked if affected

## Documentation

- [ ] README or docs updated if behavior changed
- [ ] Runtime help or visible text updated if needed
- [ ] Known limitations are documented honestly

## Safety and repository checks

- [ ] No generated build output was committed
- [ ] No package output was committed
- [ ] No logs, screenshots, local settings, save files, or private files were committed
- [ ] No real game content was added to the engine repository
- [ ] No named third-party engine comparisons were added to repo text
- [ ] No secrets, credentials, tokens, or private user data were added

## Known limitations

List anything that still needs manual QA, polish, or a follow-up issue.
