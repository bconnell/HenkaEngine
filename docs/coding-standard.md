# Coding Standard

## Language and naming

- Use C17.
- Use the `henka_` prefix for public types and functions.
- Keep public headers in `engine/include/henka/`.

## Ownership

- Public APIs should document ownership where it matters.
- Match create and destroy functions clearly.
- Do not return borrowed memory without saying so.
- Keep renderer-owned resources explicit. Meshes and shaders should have obvious lifecycle calls.
- Make shared asset ownership obvious when an asset manager returns cached resources.

## Error handling

- Use `henka_result` for structured failures.
- Validate arguments where practical.
- Do not allow silent failure paths.
- Log meaningful failure information for startup, asset, platform, and renderer problems.
- Initialize optional or conditionally produced output locals to an explicit
  safe sentinel before calls, and retain the success guard before consuming
  them. This is required for guarded pointer, UV, distance and geometry results;
  do not suppress uninitialized-value diagnostics to accommodate one compiler.
- Validate changed code with the project's existing strict compiler gates.
  Passing a different toolchain does not prove MSVC or platform acceptance.


## File organization

- Keep files focused on a single responsibility.
- Prefer small headers with explicit includes over tangled transitive dependencies.
- Remove dead code.
- Do not add future-only stubs that are not wired into the engine or tests.

## Rendering boundaries

- Application code should use Henka APIs, not raw OpenGL.
- Keep SDL out of public headers.
- Keep OpenGL in renderer implementation files.
- Keep texture upload and binding behind the renderer abstraction.

## User-facing text

- Write runtime help, README usage text, and visible error messages for the person using the engine or sandbox.
- Explain what is visible, what controls are available, what the user can try, and what is currently limited.
- Keep internal implementation or workflow language out of user-facing text.

## Production editor icons

Treat production editor icons as Henka-authored content where the engine's
modeling tools can produce a production-ready result. For each new or
replacement icon, first attempt to author it with Henka's own tools and retain
the editable source asset alongside the normal saved/imported asset pipeline.
Validate save/reload, rendering, packaging, and legibility at the actual UI
sizes and supported scales. Use shape and state cues that remain understandable
without color alone.

If Henka cannot reasonably create a required production-ready icon, record the
specific modeling/content-authoring limitation. A temporary externally authored
stand-in must be labeled as such and does not establish native authoring
readiness.

## Scope discipline

- Build the next useful layer and document later systems as future work.
- Avoid speculative abstractions that are not needed by the current code.
- Prefer a small real scene path over a large unfinished framework.

## Behavioral contracts and evidence

For shared or high-impact behavior, record the input domain and ownership,
success postconditions, failure postconditions, invariants, and the assumptions
made about callers, platform APIs, dependencies, arithmetic and resource
availability. Prefer existing checked helpers and transactional prepare/commit
boundaries. A rejected candidate must leave the live state and any previously
committed output unchanged where the interface promises transactionality.

Test the behavior independently of the implementation: use explicit expected
values, mathematical oracles, negative controls, allocation/I/O failure
injection and cross-subsystem round trips as appropriate. A test or proof must
not call the same implementation to obtain its expected answer. Do not weaken
the contract, remove assertions, relax warnings, or substitute mock behavior
merely to obtain a passing result. Follow the contract through callers,
persistence/transport representations, third-party boundaries and supported
compiler configurations. Assertions and regressions are evidence, not a formal
proof of untested behavior.

Any reusable proof or test result must identify the exact source (including
dirty changes), specification, verifier/test harness, relevant toolchain and
flags, dependency revisions, configuration and assumptions. A relevant change
invalidates that result until verified again. No proof cache is authoritative
without integrity validation, explicit trust boundaries, and independent
verification. Record coverage and unresolved assumptions rather than claim
whole-engine proof or platform acceptance from a passing focused check.

Path confinement by string validation alone is lexical; it does not establish
filesystem containment across symlinks or reparse points. Treat the root and
filesystem topology as separate trust assumptions at asset and persistence
boundaries.
