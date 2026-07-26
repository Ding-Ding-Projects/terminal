---
layout: default
title: Local version history
---

# Local version history

Status: native service and Material versions panel implemented, with focused
service tests verified locally; packaged UI verification remains pending.

## Behavior

User-owned documents or projects receive complete local snapshots in an
isolated Git repository beside application data, never a `.git` directory in
the user's own folder. A versions panel browses, labels, diffs, restores,
prunes, and exports revisions. Restore is explicitly confirmed and atomically
retains the replaced settings file as a recoverable backup. A successful save
from the Settings UI automatically requests a complete snapshot. History
remains local unless the user explicitly exports a revision.

## Configuration

`history.retention` controls the maximum retained automatic revisions and
defaults to `100`. Each snapshot is an independent root commit behind a private
local ref, so pruning an old revision never rewrites the identifiers that
remain. Resetting the preference does not delete history by itself.

## Failure modes

Snapshot failure does not overwrite the working document. Repository
corruption, lock contention, insufficient space, and restore conflicts produce
clear non-blocking diagnostics and leave the current file intact. Pruning
removes only the oldest private snapshot refs beyond the configured bound.

## Security and privacy

History is stored with current-user permissions in an isolated sibling of the
settings data directory. It is not pushed, synchronized, or placed in user
repositories automatically. Secret or
sensitive document content remains sensitive in every revision; export warns
that deleted text may still exist in history. Git is launched with structured
arguments, prompts and credential helpers disabled, inherited Git configuration
isolated, bounded output, and strict timeouts.

## Verification

- Test initial snapshot, repeated save, label, diff, restore safety snapshot,
  pruning, export, and restart persistence.
- Inject disk-full, lock, corrupt-object, missing-Git, and interrupted-restore
  failures and verify the working file survives unchanged.
- Confirm no `.git` directory appears in a user's project and no network remote
  is configured by default.
- Verify keyboard and screen-reader operation of the versions panel.
- Focused Release x64 tests cover repository ownership, snapshots, labels,
  diffs, restore backups, export, pruning, quoting, timeouts, and environment
  isolation; the latest focused run passed 4 of 4 tests.
