---
layout: default
title: Repository documentation
---

# Repository documentation

This hub indexes documentation maintained with the `Ding-Ding-Projects/terminal`
fork. Official Windows Terminal user documentation remains at
[Microsoft Learn](https://learn.microsoft.com/windows/terminal/).

## Fork feature documentation

- [Feature index](./features/README.md)
- [Experience features](./features/experience/README.md)
- [Productivity features](./features/productivity/README.md)
- [HTTP API and Postman applicability](./api/README.md)

## Existing engineering documentation

- [Cascadia engineering notes](./cascadia/README.md)
- [Feature and design specifications](./specs/README.md)
- [User-documentation redirects and retained notes](./user-docs/README.md)
- [Reference assets and generated data](./reference/README.md)
- [Build instructions](./building.md)
- [Code organization](./ORGANIZATION.md)
- [Testing with TAEF](./TAEF.md)
- [Accessibility plan and history](./terminal-a11y-2023.md)

## Planning and operations

- [Fork roadmap](https://github.com/Ding-Ding-Projects/terminal/blob/main/ROADMAP.md)
- [Fork handoff](https://github.com/Ding-Ding-Projects/terminal/blob/main/HANDOFF.md)
- [Contributing](https://github.com/Ding-Ding-Projects/terminal/blob/main/CONTRIBUTING.md)
- [Security policy](https://github.com/Ding-Ding-Projects/terminal/blob/main/SECURITY.md)

The rendered Pages landing page is [index.md](./index.md). Validate this tree
before a push with:

```powershell
pwsh -NoProfile -File .\tools\Test-Documentation.ps1
```
