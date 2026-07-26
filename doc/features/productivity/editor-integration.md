---
layout: default
title: GitHub Desktop and external editors
---

# GitHub Desktop and external editors

Status: implemented, linked, and executable-tested locally; default-branch
delivery and packaged UI verification remain release evidence gates.

## Behavior

The active repository or working folder can be opened in GitHub Desktop, and
the current settings file can be opened in a selected external editor. The
application detects common installed editors and allows a custom executable.
GitHub Desktop is presented separately because it opens repositories or, when
no repository marker exists, the active working folder rather than an arbitrary
file. The command palette exposes an `openInGitHubDesktop` action,
while the Material integration page provides direct repository and settings
launch buttons. Successful launches produce a timed non-blocking notification;
missing tools and launch failures produce persistent non-blocking notifications
that remain available in notification history.

The supported GitHub Desktop CLI wrapper is invoked as
`github.exe open <target>`. A directly selected stable desktop executable is
invoked as `GitHubDesktop.exe --cli-open=<target>`, matching GitHub Desktop's
current Windows launcher contract.

## Configuration

`integration.externalEditorPath` stores the chosen editor executable and
`integration.githubDesktopPath` stores GitHub Desktop. Empty values request
deterministic detection of `github.exe`, GitHub Desktop, Visual Studio Code,
Cursor, Notepad++, Sublime Text, and Notepad from explicit absolute `PATH`
entries and stable installation locations. A custom override must resolve to an
absolute native `.exe` file and is revalidated before each launch. Script
launchers are intentionally rejected so repository and settings paths never
cross a command-shell parsing boundary. The choice persists until changed or
reset.

## Failure modes

Missing, moved, or non-executable paths do not block terminal use. Launch
failures report an actionable error without exposing the target or unrelated
environment data. External-editor launch prefers `settings.json` and uses the
settings directory only when the file is unavailable.

## Security and privacy

Targets must be passed through structured process arguments, never a shell-built
command string. The application does not execute a discovered editor until the
user invokes the action. Paths and recent targets stay local and must not enter
telemetry, notifications, or logs when they may reveal private names.

## Verification

- Test detection, custom selection, persistence, reset, moved executables, and
  no-editor behavior.
- Test folders and files containing spaces, quotes, Unicode, and shell
  metacharacters without command injection.
- Verify GitHub Desktop receives the nearest repository root or active working
  folder and external editors receive the intended file or folder.
- Confirm all launch controls are keyboard reachable and correctly named.
- Focused Release x64 compilation covers the production service, action
  handlers, Terminal page wiring, and both service test sources.
- The final-binary service suite passes all 15 tests, including command-line
  and stable-executable GitHub Desktop contracts, repository traversal, custom
  overrides, PATH hardening, editor fallback, Unicode/spacing, and failures.
- Packaged UI exercise of both launcher contracts remains a release evidence
  gate.
