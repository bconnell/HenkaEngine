# Package Provenance

Henka's Windows package flow records and verifies the build that produced the runnable sandbox.

## Build record

`_local/bld/<compact-build-key>/henka-build-info.json` is written transactionally
after a successful Windows build. It records:

- the full source commit
- whether tracked or untracked working-tree changes were present
- a deterministic source identity derived from the committed and candidate file contents
- the local branch when one is checked out
- the GitHub ref and pull-request head ref when available
- whether the checkout is detached
- build configuration and architecture
- CMake path and version
- the selected executable path
- the executable SHA-256
- build and file timestamps

Detached checkouts are valid. This is required for pull-request validation, where the checked-out commit may not have a local branch name.

The file stays under the ignored project-owned build root and is not committed.

The Windows sandbox package includes the repository license and a
`licenses/` directory populated from verified pinned, enabled dependencies.
`LICENSES.sha256` records exact notice bytes and the package metadata records
its digest and provider revision list. Build provenance also records the target's
CMake-declared app-local DLL identities and hashes, with legitimate empty lists.
The packager rejects undeclared or mismatched files and publishes a verified
DLL manifest; separately owned, verified CI-only OpenGL fallback is excluded.
Activation and backup recovery reject
missing, changed or unlisted required notice entries. This complements the
font notice policy; it does not independently certify every copied runtime
DLL or game-specific distribution obligation.


## Package checks

The package command requires an explicit validated build configuration. It rejects:

- a missing or obsolete build record
- a build record from another commit or source state
- a build record from another dirty candidate with the same `working-tree` label
- an executable from another configuration
- an executable whose SHA-256 no longer matches the build record
- a copied executable whose SHA-256 differs from the source build
- package inputs that contain reparse points

`PACKAGE_INFO.txt` carries the verified commit, ref, source state, source identity, configuration, architecture, and executable hashes into the runnable folder. The source identity is computed from the `HEAD` commit and the SHA-256 of each tracked and non-ignored untracked file, in deterministic path order. It distinguishes two dirty candidates that would otherwise both be labeled `working-tree`.

## Transactional refresh

A package is assembled in a unique staging directory before it replaces the active package. Existing user data is copied into the staged package unless `-ResetUserData` is used.

The previous package remains untouched until the staged package is complete. During activation, the previous package is moved to a unique backup, the staged package becomes active, and the backup is removed only after activation succeeds. A failure before activation restores the previous package.

A leftover staging directory still stops packaging for inspection because it may represent an incomplete transaction. A leftover backup is removed automatically only when the active package is independently proven complete and both the active package and backup are free of reparse points. If that proof or cleanup fails, packaging stops with the exact retained path instead of reporting success.

A package created from a working tree is identified as `working-tree`. A package created after commit and a clean rebuild is identified as `clean`.

## Hosted continuous delivery

The Windows CI workflow prepares a clean Windows x64 Release candidate from
the same build that passed its Release tests. It validates both native engine
packages, writes exact ZIP inventories and SHA-256 checksums, and freezes the
clean archives before installing the CI-only OpenGL software runtime for
packaged Release native project playback validation. Migrated user data, operator configuration,
debug artifacts and CI-only graphics sidecars are rejected from delivery.

Use the run's `henka-release-candidate-<commit>-<attempt>` artifact to inspect the
two archives and `candidate.json` / `SHA256SUMS`. This is **a candidate**, not
release approval. The separate `delivery-ready` job depends on all six native
CI jobs, downloads the same candidate artifact by its exact artifact ID,
verifies its commit, source tree, exact run and producing attempt, and every
archived member. A failed-job rerun may reuse the still-available Release
artifact from the same run and source, with both attempts recorded. It
publishes a small `Henka-Delivery-Ready.json` attestation. Failed or skipped
required jobs prevent that attestation. No duplicate binary archive is uploaded.

The artifact contains only the generic engine sandbox and dedicated server, not
a private game or a Steam distribution. The hosted gate does not replace
platform-specific physical device acceptance where required. Public release,
commercial distribution and deployment remain separate owner-approved actions.

## KTX2/Basis provenance

The KTX2/Basis path uses the pinned KhronosGroup KTX-Software revision
`91ace88675ac59a97e55d0378a6602a9ae6b98bd` (the v4.3.2 release source). Henka
builds its static library with tools, tests, Vulkan upload, and OpenGL upload
disabled. KTX1 compatibility objects remain present because libktx's public
stream vtable references them, but Henka accepts only KTX2 at its boundary.
Only the internal C boundary in
`engine/src/renderer/ktx_boundary.c` includes `ktx.h`; the public engine API
does not expose KTX types. Downstream packages must preserve KTX-Software's
`LICENSE.md`, `LICENSES/`, and `NOTICE.md` notices when redistributing it.
