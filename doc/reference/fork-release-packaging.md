---
layout: default
title: Fork release packaging
---

# Fork release packaging

## Package identity compatibility

The fork CI intentionally keeps the package `Name` as `WindowsTerminalDev`.
Runtime Dev-brand detection uses that stem to select the packaged `wtd.exe`
execution alias. Renaming only the `Name` would make the Dev build look for
`wt.exe`, which its manifest does not expose.

This compatibility name does not make the package a Microsoft build. The
manifest `Publisher` is `CN=DingDingChae Terminal CI`, the self-signed
certificate has that exact subject, and the publisher-derived package family
identifier is distinct. Release filenames, versions, tags, and display
metadata also identify the fork.

## Release behavior

Every branch push and manual dispatch restores dependencies, builds x64, x86,
and ARM64 packages, runs the executable x64 test suites, validates package
contents and identities, and then creates one architecture bundle. A successful
run publishes one uniquely tagged, non-draft release. Main-branch runs also
build and deploy this documentation through GitHub Pages after validation.

The inherited spelling workflow remains active for checking and reporting. On
`Ding-Ding-Projects/terminal`, fork-specific guards disable its experimental
bot-assisted apply path and update job, preventing that auxiliary workflow from
creating an unrequested follow-up commit after the task's push.

## Signing configuration

Each run creates a non-exportable RSA signing key in the temporary runner's
current-user certificate store. The corresponding self-signed certificate is
restricted to code signing. CI signs and verifies every architecture package
and the resulting bundle, exports only the public `.cer`, and removes the
private key and temporary trust before uploading artifacts.

## Installation and trust

`Install-ForkPackage.ps1` accepts only one bundle and one public certificate by
default. It checks the expected self-signed subject and code-signing usage,
requires the bundle signer thumbprint to match, asks before adding that exact
certificate to `CurrentUser\TrustedPeople`, verifies again, and installs. If
installation fails after the script added trust, it removes that certificate.

The certificate intentionally remains trusted after a successful install so
Windows can continue to validate the installed package. Users should remove it
when they uninstall the associated fork build and no longer need that release.

## Failure modes

- Missing build components, tests, architectures, or package identity fields
  stop packaging before any release is created.
- A signing, timestamp, signature, checksum, or bundle failure prevents artifact
  publication and triggers private-key cleanup.
- A failed release-asset or metadata check deletes the partially created release
  and unique tag.
- Pages failure prevents a main-branch release and is reported separately; it
  never changes the signatures or trust state of staged packages.

## Security and verification

- Never substitute a certificate from another release, even when its subject
  text looks identical; compare the exact thumbprint and published checksum.
- Verify `SHA256SUMS.txt`, all inner MSIX signatures, and the bundle signature.
- Confirm the release is non-draft and targets the triggering commit.
- Install in a clean current-user profile and confirm `wtd.exe`, package launch,
  settings persistence, and uninstall behavior before promoting a build.
