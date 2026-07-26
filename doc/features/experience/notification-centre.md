---
layout: default
title: Notification centre
---

# Notification centre

Status: Material integration and external-tool notifications with persisted
history are implemented; packaged interaction and accessibility QA remain
pending.

## Behavior

Informational and success events appear as timed, corner-anchored, non-blocking
notifications; warnings and non-decision errors remain until dismissed.
Notifications stack without overlap in a viewport-anchored popup and expose an
adequate dismiss target. New entries raise a live-region event, and dismissed
entries remain available in an accessible persisted history centre. Only the
version restore decision uses a modal confirmation on this surface; progress
coalescing and actions such as retry or undo are future work.

## Configuration

`notifications.historyLimit` controls retained entries and defaults to `100`.
The supported range is 1 through 500. Each entry is bounded to 384 UTF-16 code
units without splitting a surrogate pair, and the serialized JSON value is
bounded to 3,072 UTF-16 code units. Oldest entries are removed until both the
configured count and serialized budget fit. History is stored under
`MaterialNotificationHistory` in the app's local `ApplicationData` settings;
the Settings surface merges newer stored entries before writing so an
external-tool event cannot be erased by a stale in-memory view. A value outside
the supported range falls back to the default. Language and tone follow the
active interface preferences.

## Failure modes

A notification-rendering failure must not block the originating operation. A
failed action remains visible with accurate status details. Corrupt history is
ignored without affecting terminal profiles or settings, and overlong legacy
entries are bounded when loaded or rewritten. Progress-event coalescing and
action callbacks are not implemented yet.

## Security and privacy

Notifications must not contain credentials, command output marked sensitive,
or private file contents by default. History remains local, uses bounded
storage, and is excluded from telemetry and synchronization unless the user
explicitly opts in to a future feature.

## Verification

- Test stacking, timeouts, persistent warnings/errors, dismissal, and history
  pruning; add action and coalescing tests when those features land.
- Verify keyboard dismissal, focus order, screen-reader announcements, contrast,
  and adequate hit targets.
- Exercise English, Cantonese, and bilingual layouts at narrow widths.
- Inject corrupt history and action failures and confirm the terminal remains
  usable.
- Verify the 384-code-unit entry and 3,072-code-unit serialized bounds, including
  surrogate-pair truncation and a concurrent external-tool history write.
