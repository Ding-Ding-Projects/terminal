---
layout: default
title: Regex builder
---

# Regex builder

Status: bounded evaluation and the full builder are implemented across the
fork's genuine search surfaces; packaged UI automation remains pending.

## Behavior

The builder uses the same ICU regular-expression dialect as terminal search.
It supports guided literals, character classes, anchors, groups, alternation,
and quantifiers alongside a raw editor. Case-insensitive, multiline, dot-all,
and comments flags are supported. Sample text produces syntax feedback, live
matches, and capture groups using UTF-16 half-open offsets. Plain-text search
remains the default until regex mode is deliberately enabled.

Evaluation is local and bounded to 4,096 pattern code units, 65,536 sample code
units, 256 reported matches, and 32 reported captures per match. ICU evaluation
uses a 32-unit time limit and a 256 KiB stack limit. Zero-width matching uses
ICU's code-point advancement plus the hard match cap.

## Configuration

The builder synchronizes pattern, flags, validation state, and the associated
search field in both directions. Search surfaces open the full builder rather
than a reduced regex toggle. Copy/export includes the pattern, selected flags,
ICU dialect identification, and escaping guidance; sample text is always
excluded from clipboard export so terminal or document contents are not
persisted accidentally.

The integrated surfaces are terminal-buffer find, action and tab filtering in
the command palette, palette-mode suggestions, Settings search, and the built-in
icon picker. Selector and shortcut-assignment controls that only complete from a
fixed list are not search surfaces and remain plain selectors.

## Failure modes

Oversized input returns a specific limit status. Syntax and runtime failures
return ICU error information without crashing or partially replacing the
active search. Truncated match or capture output is clearly identified. A
builder failure leaves plain-text search available.

## Security and privacy

Patterns and sample text are evaluated locally and are neither transmitted nor
persisted without explicit need and consent. Fixed time, stack, input, match,
and capture limits reduce catastrophic-backtracking and denial-of-service risk.
Export and diagnostics must not copy sample text implicitly.

## Verification

- The focused regex-engine suite passed 5 of 5 tests covering UTF-16 ranges,
  captures, flags, syntax and size failures, output caps, zero-width matching,
  and an adversarial backtracking pattern.
- Filtered-command tests cover regex highlighting and refiltering after a
  command is renamed; the existing fuzzy-filter suite remains at 38 of 38
  passing tests.
- Release x64 compilation has covered the shared control and Settings search
  integration. A final full link and packaged run remain delivery gates.
- Packaged UI automation is still required for plain-text/regex switching,
  bidirectional synchronization, focus, and narrow bilingual layouts on every
  integrated surface.
