# Fork handoff

Last updated: 2026-07-26

## Current state

- Source task branch before integration: `codex/global-instructions-material-github`
- Baseline commit: `4f225a56aff245bbb9d1400f266c20e1747cc580`
- Verified feature commit: `9f061b5525a39f8507bf16fcf24178cba4341030`
- Target branch: `main`
- Repository: `Ding-Ding-Projects/terminal`
- Status: implementation and local verification are complete. Default-branch,
  workflow, release, Pages, and changelog evidence is maintained live in the
  rolling Discussion linked below rather than predicted in this file.

The working tree contains coordinated source, test, documentation, and
automation changes. Exact commit, Actions run, and release evidence must be
recorded in the rolling Discussion and task handoff after integration; no remote
build or release is described as successful in advance.

## Work represented by this handoff

- Persisted interface language, tone, density, appearance, integration,
  history, and notification settings.
- Responsive Material appearance, language/tone, integration, versions, and
  notification-history settings surfaces with live runtime styling.
- A bounded ICU regex engine, full builder, and integration into terminal find,
  command-palette action/tab filtering, palette suggestions, Settings search,
  and the built-in icon picker.
- GitHub Desktop and external-editor discovery and launch services, including
  the supported `github.exe open` and stable-executable `--cli-open` contracts.
- Isolated local Git-backed settings snapshots with browse, label, diff,
  restore, export, and retention behavior.
- Fork-specific feature documentation, roadmap, handoff, API applicability
  record, Pages source, and documentation validation.
- A GitHub Actions design for multi-architecture build, tests, per-run package
  signing, bundle verification, Pages deployment, and one unique release.
- An intentional `WindowsTerminalDev` package-name compatibility choice: the
  fork publisher creates a distinct package family while the retained stem
  keeps runtime Dev detection aligned with the packaged `wtd.exe` alias.

## Verification evidence

| Check | State | Evidence |
| --- | --- | --- |
| Documentation structure and local links | Verified locally | Validator reported 21 required files, 6 feature files, and 20 maintained Markdown files valid |
| Documentation validator tests | Verified locally | Pester 3.4.0: 3 passed, 0 failed |
| Workflow YAML parse/lint | Verified locally | actionlint 1.7.12 and PyYAML accepted all four touched workflows; pinned official action tag-to-SHA mappings were previously verified through GitHub |
| Embedded workflow scripts | Verified locally | PowerShell's parser accepted all 14 PowerShell blocks and Bash 5.3 accepted all 4 Bash blocks after GitHub-expression substitution |
| Repository PowerShell syntax | Verified locally | Parser accepted the documentation validator, validator tests, and fork installer with zero errors |
| Ephemeral certificate lifecycle | Verified locally | Required subject/EKU/non-exportable key creation succeeded and the exact private key was removed afterward |
| Settings model tests | Verified locally | Material serialization/boundaries/normalization: 3 passed; GitHub Desktop command action: 1 passed |
| Regex engine tests | Verified locally | Focused run: 5 passed, 0 failed; fuzzy filter suite: 38 passed, 0 failed |
| Command-palette regex tests | Verified locally | Focused final-binary run: 5 passed, 0 failed, including rename-triggered refiltering and zero-width matching |
| GitHub Desktop/external-editor tests | Verified locally | Focused final-binary run: 15 passed, 0 failed |
| Local version history tests | Verified locally | Focused final-binary run: 4 passed, 0 failed, including rejection of relative Git launchers |
| Release x64 Settings editor build | Verified locally | Material editor, localization, integrations, history, and Settings search compiled successfully |
| Terminal control/application link | Verified locally | Release x64 Terminal Control library, TerminalApp library/DLL, TestHostApp, and TerminalApp local-test DLL linked successfully |
| Multi-architecture package build | Workflow-owned | The live x64/x86/arm64 result is linked from the rolling Discussion |
| Signed MSIX bundle installation | Release gate | Clean-user installation remains required before treating a produced bundle as installed/accepted |
| Open-issue scan | Verified remotely | The fork had zero open issues at the pre-push scan |
| GitHub Pages | Enabled; workflow-owned | Actions is the configured source; live deployment state is at <https://ding-ding-projects.github.io/terminal/> |
| GitHub wiki | Synchronized | Nine-page feature mirror at wiki commit `e39a8493cb681a6d9a10d549ad1c71a530e43acc`: <https://github.com/Ding-Ding-Projects/terminal/wiki> |
| Rolling Discussion | Live evidence record | <https://github.com/Ding-Ding-Projects/terminal/discussions/1> |
| GitHub Projects | Tracking stopped | An empty `Terminal Material Integration` Project shell was created before the user directed this task to skip Projects; no item was created and no further Project changes were made |
| GitHub release | Workflow-owned | A unique non-draft release is created only after the required run succeeds; the actual state is recorded in the rolling Discussion |

## External-state dependencies

- The first default-branch run must prove that the runner image and repository
  `GITHUB_TOKEN` satisfy the workflow's build and `contents: write` needs.
- The rolling Discussion needs the pushed commit and actual Actions state; a
  factual changelog Announcement and safe agent-owned pin update follow the
  successful push.

Do not describe any external surface as complete until its URL and exact state
have been verified after the default-branch push.

## Completion procedure

1. Inspect the complete diff and preserve unrelated user work.
2. Run documentation validation, relevant unit tests, and an x64 local package
   build where feasible.
3. Commit with an English subject and playful Hong Kong-style Cantonese body.
4. Merge into `main`, push once, and prove the intended commit is contained in
   `origin/main`.
5. Record the Actions run immediately; report it as running until it finishes.
6. Verify the release is non-draft, uniquely tagged, and contains the bundle,
   exact public certificate, installer script, and checksums.
7. Verify Pages and wiki content, then update the rolling Discussion, changelog
   Announcement, pin, and this handoff with factual links. Do not create or
   update a Projects task item for this task; Project tracking stopped at the
   user's direction.
