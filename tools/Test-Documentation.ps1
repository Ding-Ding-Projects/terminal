[CmdletBinding()]
param(
    [Parameter()]
    [string]$RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
)

$ErrorActionPreference = 'Stop'
$RepositoryRoot = (Resolve-Path -LiteralPath $RepositoryRoot).Path

$requiredFiles = @(
    'README.md'
    'ROADMAP.md'
    'HANDOFF.md'
    'doc/README.md'
    'doc/index.md'
    'doc/_config.yml'
    'doc/api/README.md'
    'doc/cascadia/README.md'
    'doc/reference/README.md'
    'doc/reference/fork-release-packaging.md'
    'doc/specs/README.md'
    'doc/user-docs/README.md'
    'doc/features/README.md'
    'doc/features/experience/README.md'
    'doc/features/experience/material-appearance.md'
    'doc/features/experience/language-and-tone.md'
    'doc/features/experience/notification-centre.md'
    'doc/features/productivity/README.md'
    'doc/features/productivity/regex-builder.md'
    'doc/features/productivity/editor-integration.md'
    'doc/features/productivity/local-version-history.md'
)

$featureFiles = @(
    'doc/features/experience/material-appearance.md'
    'doc/features/experience/language-and-tone.md'
    'doc/features/experience/notification-centre.md'
    'doc/features/productivity/regex-builder.md'
    'doc/features/productivity/editor-integration.md'
    'doc/features/productivity/local-version-history.md'
)

$requiredFeatureHeadings = @(
    '## Behavior'
    '## Configuration'
    '## Failure modes'
    '## Security and privacy'
    '## Verification'
)

$errors = [System.Collections.Generic.List[string]]::new()

foreach ($relativePath in $requiredFiles) {
    $absolutePath = Join-Path $RepositoryRoot $relativePath
    if (-not (Test-Path -LiteralPath $absolutePath -PathType Leaf)) {
        $errors.Add("Required documentation file is missing: $relativePath")
    }
}

foreach ($relativePath in $featureFiles) {
    $absolutePath = Join-Path $RepositoryRoot $relativePath
    if (-not (Test-Path -LiteralPath $absolutePath -PathType Leaf)) {
        continue
    }

    $content = Get-Content -Raw -LiteralPath $absolutePath
    foreach ($heading in $requiredFeatureHeadings) {
        $escapedHeading = [regex]::Escape($heading)
        if ($content -notmatch "(?m)^$escapedHeading\s*$") {
            $errors.Add("$relativePath is missing the required heading '$heading'.")
        }
    }
}

# The maintained fork surface is intentionally bounded. Legacy upstream documents
# may refer to content that lives in separate Microsoft repositories, so only the
# root handoff and the fork's indexes/feature documents are link-checked here.
$markdownFiles = $requiredFiles |
    Where-Object { $_.EndsWith('.md', [System.StringComparison]::OrdinalIgnoreCase) } |
    Sort-Object -Unique

foreach ($relativePath in $markdownFiles) {
    $absolutePath = Join-Path $RepositoryRoot $relativePath
    if (-not (Test-Path -LiteralPath $absolutePath -PathType Leaf)) {
        continue
    }

    $content = Get-Content -Raw -LiteralPath $absolutePath
    $contentWithoutCode = [regex]::Replace($content, '(?ms)^\s*```.*?^\s*```\s*$', '')
    $contentWithoutCode = [regex]::Replace($contentWithoutCode, '(?ms)^\s*~~~.*?^\s*~~~\s*$', '')

    $targets = [System.Collections.Generic.List[string]]::new()
    foreach ($match in [regex]::Matches($contentWithoutCode, '!?(?:\[[^\]]*\])\(\s*(?<target><[^>]+>|[^\s\)]+)')) {
        $targets.Add($match.Groups['target'].Value)
    }
    foreach ($match in [regex]::Matches($contentWithoutCode, '(?m)^\s*\[[^\]]+\]:\s*(?<target><[^>]+>|\S+)')) {
        $targets.Add($match.Groups['target'].Value)
    }

    foreach ($rawTarget in $targets) {
        $target = $rawTarget.Trim().Trim('<', '>')
        if ([string]::IsNullOrWhiteSpace($target) -or
            $target.StartsWith('#') -or
            $target.StartsWith('//') -or
            $target -match '^[A-Za-z][A-Za-z0-9+.-]*:') {
            continue
        }

        # Strip a Markdown fragment or query before URL-decoding. This preserves
        # encoded filename characters such as the leading %23 in a spec filename.
        $pathPart = ($target -split '[?#]', 2)[0]
        if ([string]::IsNullOrWhiteSpace($pathPart)) {
            continue
        }

        try {
            $pathPart = [uri]::UnescapeDataString($pathPart)
        }
        catch {
            $errors.Add("$relativePath contains an invalid URL-encoded target: $target")
            continue
        }

        if ($pathPart.StartsWith('/') -or $pathPart.StartsWith('\')) {
            $candidate = Join-Path $RepositoryRoot $pathPart.TrimStart('/', '\')
        }
        else {
            $candidate = Join-Path (Split-Path -Parent $absolutePath) $pathPart
        }

        if (-not (Test-Path -LiteralPath $candidate)) {
            $errors.Add("$relativePath contains a missing local target '$target'.")
        }
    }
}

if ($errors.Count -gt 0) {
    throw "Documentation validation failed:`n - $($errors -join "`n - ")"
}

[pscustomobject]@{
    RepositoryRoot = $RepositoryRoot
    RequiredFiles = $requiredFiles.Count
    FeatureFiles = $featureFiles.Count
    MarkdownFilesChecked = $markdownFiles.Count
    Status = 'Valid'
}
