---
layout: default
title: HTTP API applicability
---

# HTTP API and Postman applicability

## Decision

Postman artifacts are **not applicable** to this repository.

Windows Terminal is a Windows desktop application and console-host codebase. It
does not expose a project-owned HTTP or REST service. Its supported integration
surfaces are Windows APIs, ConPTY, command-line arguments, settings JSON,
virtual-terminal sequences, and app-extension mechanisms.

Outbound HTTP clients used by build utilities and the loopback WinAppDriver
endpoint used by UI tests are consumers of other services; they do not create a
Terminal HTTP API. Consequently this category intentionally contains neither a
category Postman collection nor a master Postman collection.

Revisit this decision if the product begins listening for HTTP requests or
ships a documented HTTP service. At that point, add endpoint documentation,
authentication and privacy guidance, failure behavior, a category collection,
and a master collection before release.
