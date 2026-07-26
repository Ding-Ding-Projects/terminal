---
layout: default
title: Material appearance
---

# Material appearance

Status: persisted model, responsive editor, live scoped preview, and committed
runtime resource application are implemented; the Release x64 Settings editor
build is verified locally, while packaged visual QA remains pending.

## Behavior

The appearance surface applies Material Design 3-inspired tokens to application
chrome while preserving terminal-buffer typography and colors as functional
data. Unsaved changes preview only inside the editor; committed values are
reapplied during startup and settings reload. Users can select the existing
light or dark app theme plus interface density, accent color, font family, font
scale, font weight, corner radius, spacing scale, and per-element overrides.
High contrast keeps system colors. Defaults stay
legible with CJK fallback fonts and at 100%, 125%, 150%, and 200% scale.

## Configuration

Global settings persist under the `interface.*` JSON keys. Current defaults are
comfortable density, accent `#6750A4`, `Segoe UI Variable`, size scale `1.0`,
weight `400`, radius `20.0`, spacing scale `1.0`, and an empty
`interface.elementOverrides` JSON object. Invalid or unavailable fonts fall
back to the platform UI font and a CJK-safe family. Colors accept `#RRGGBB`
and compatibility `#AARRGGBB` input; Material chrome normalizes alpha to
opaque before applying the same contrast-safe preview and runtime rendering.

## Failure modes

Malformed colors and override JSON stay out of the committed runtime resource
path. Numeric values are normalized at model deserialization boundaries. A failed
live preview must not corrupt the saved settings file or make controls
unreachable. Reset restores the complete default token set.

## Security and privacy

Appearance settings contain no credentials and stay in the existing local
settings store. The font picker reads installed font metadata locally and adds
the app's bundled/common UI faces; it never fetches remote fonts. Element
overrides must not load remote styles or scripts.

## Verification

- Round-trip every setting through JSON serialization and application restart.
- Test invalid colors, fonts, weights, radii, spacing, and override JSON.
- Capture light, dark, compact, comfortable, and spacious layouts at supported
  display scales and narrow widths.
- Verify focus indicators, contrast, reduced motion, and English/Cantonese/CJK
  fallback rendering.
