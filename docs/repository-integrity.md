# Repository Integrity

Henka's public repository checks separate public-content policy from technical integrity.

`check_public_repo_hygiene.ps1` checks first-party paths, decodable text (including README and documentation), full commit messages, branch names, and pull request metadata for the project's public-content rules. Known text with an invalid encoding is rejected. Licensed third-party content remains outside this editorial check. The publication workflow must run the check before creating any public metadata; the hosted check is an additional barrier, not a way to retract previously published text.

```powershell
.\scripts\check_public_repo_hygiene.ps1 -CandidateBranchName 'fix/editor-selection' -CandidateCommitMessage 'Correct editor selection' -CandidatePullRequestTitle 'Correct editor selection' -CandidatePullRequestBody 'Preserve selection across reload.'
```

Hosted pull request checks also scan the submitted title, description, source branch, and every commit introduced by the source branch. Findings identify the affected field or location and rule without echoing the matched content.

`check_repository_integrity.ps1` checks:

- tracked build output, logs, caches, binaries, local environment files, and signing material
- common private-key and access-token signatures
- merge-conflict markers
- PowerShell parser errors and known Windows PowerShell 5.1 incompatibilities
- process launches that bypass the shared native-process contract
- external GitHub Actions that are not pinned to a full commit
- the pinned SDL source revision
- required private-key ignore patterns

The integrity check runs before compilation in Windows CI. It can also be run locally:

```powershell
.\scripts\check_repository_integrity.ps1
```

New generated output remains beneath the ignored project-owned `_local/` root.
Historical checkout-local `build/` and `out/` paths are legacy locations. The
check does not rewrite, clean, reset, or remove repository content.
