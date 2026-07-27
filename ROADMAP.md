# Fork roadmap

Last updated: 2026-07-26

This roadmap covers the `Ding-Ding-Projects/terminal` fork. It does not replace the
Microsoft Windows Terminal roadmap or promise an upstream release. Items are
complete only when their implementation, tests, documentation, default-branch
integration, remote push, and release evidence are all verified.

## Implementation complete (local verification passed 2026-07-26); release gate pending

- Material Design 3-inspired appearance settings with persisted density,
  accent, font, radius, spacing, and per-element overrides.
- English, playful Hong Kong-style Cantonese, and compact bilingual language
  modes, with independent tone levels from 1 through 5.
- A non-blocking notification centre with persistent, accessible history.
- A bounded ICU regex builder that shares the terminal search dialect and
  reports matches and capture groups safely.
- GitHub Desktop and configurable external-editor launch integration.
- Local Git-backed version history with retention, browse, diff, label,
  restore, prune, and export behavior.
- Repository documentation, GitHub Pages, wiki synchronization, and a
  push/dispatch build-test-release workflow.

## Delivery gates

Every item above must satisfy these gates before being marked complete:

1. Settings and user data remain backward compatible or have a documented
   migration and fallback.
2. English, Cantonese, and bilingual modes work at narrow widths and common
   display scales without clipping.
3. Keyboard, screen-reader, contrast, reduced-motion, and focus behavior are
   verified for new user interfaces.
4. Unit tests cover valid, invalid, boundary, persistence, and recovery paths.
5. The Windows installer is signed, its public certificate and checksums are
   published, and installation is verified in a clean current-user profile.
6. GitHub Actions tests first and creates exactly one unique, non-draft release
   only after every required job succeeds.
7. Pages, wiki, rolling Discussion, and handoff evidence identify the exact
   pushed commit and actual verification state. An empty Project shell predates
   the user's direction to stop Projects tracking; no item or further Project
   updates are part of this task.

## Next

- Add packaged UI automation coverage for settings persistence, bilingual
  layouts, each regex-enabled search surface, notification history,
  external-editor discovery, and version restoration.
- Replace per-run CI certificates with a stable, securely managed publisher
  certificate if the fork begins distributing long-lived updateable builds.
- Establish measured performance budgets for regex evaluation, settings
  startup, notification retention, and history pruning.

## Historical upstream plans

The repository retains Microsoft project roadmaps for historical context:

- [Terminal 2023 roadmap](./doc/roadmap-2023.md)
- [Terminal 2022 roadmap](./doc/roadmap-2022.md)
- [Terminal 2.0 roadmap](./doc/terminal-v2-roadmap.md)
- [Terminal 1.0 roadmap](./doc/terminal-v1-roadmap.md)

