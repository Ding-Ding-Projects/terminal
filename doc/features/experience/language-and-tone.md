---
layout: default
title: Language and tone
---

# Language and tone

Status: persisted settings, localized resources, and the responsive editor are
implemented; packaged narrow-layout and assistive-technology QA remain pending.

## Behavior

The interface offers exactly three baseline language modes: English, playful
Hong Kong-style Cantonese, and bilingual. Bilingual layouts keep the primary
label prominent and use a compact secondary label or progressive disclosure.
English and Cantonese each have an independent funny-level slider from 1
(fully professional) to 5 (most playful). Destructive, financial, security,
accessibility, and error messages remain direct and accurate at every level.

## Configuration

`interface.languageMode` accepts `english`, `cantonese`, or `bilingual`.
`interface.funnyLevel.english` and `interface.funnyLevel.cantonese` accept
integers from 1 through 5. Current defaults are English mode, English level 1,
and Cantonese level 3. Unknown values fall back to those defaults without
discarding otherwise valid settings.

## Failure modes

Missing translations fall back to English and record a non-blocking
diagnostic. Bilingual text must wrap rather than clip. Invalid tone levels are
clamped to the supported range. Locale loading failure must not block startup.

## Security and privacy

Localization resources are packaged with the application and remain separate
from logic. Language and tone preferences stay local. User text is never sent
to a translation or language service.

## Verification

- A focused settings-model run passed 3 of 3 tests, including the three language
  modes, independent tone bounds, serialization, and fallback defaults.
- English, `zh-TW`, and `yue-HK` resource files parse as XML and contain no
  duplicate resource keys.
- Packaged UI QA remains required for common and longest strings at narrow
  widths and supported display scales, including bilingual wrapping.
- Final accessibility verification must confirm fallback behavior and that
  errors, security notices, and destructive confirmations stay plain and
  equivalent in meaning at level 5.
