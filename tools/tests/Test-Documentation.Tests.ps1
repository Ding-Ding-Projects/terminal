$script:RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$script:Validator = Join-Path $script:RepositoryRoot 'tools/Test-Documentation.ps1'

function Copy-DocumentationFixture {
    param([string]$Destination)

    New-Item -ItemType Directory -Path $Destination -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $script:RepositoryRoot 'README.md') -Destination $Destination
    Copy-Item -LiteralPath (Join-Path $script:RepositoryRoot 'ROADMAP.md') -Destination $Destination
    Copy-Item -LiteralPath (Join-Path $script:RepositoryRoot 'HANDOFF.md') -Destination $Destination
    Copy-Item -LiteralPath (Join-Path $script:RepositoryRoot 'doc') -Destination $Destination -Recurse
}

Describe 'Test-Documentation.ps1' {
    It 'accepts the maintained repository documentation surface' {
        { & $script:Validator -RepositoryRoot $script:RepositoryRoot } | Should Not Throw
    }

    It 'rejects a missing required feature heading' {
        $fixture = Join-Path $TestDrive 'missing-heading'
        Copy-DocumentationFixture -Destination $fixture
        $feature = Join-Path $fixture 'doc/features/experience/material-appearance.md'
        (Get-Content -Raw -LiteralPath $feature).Replace('## Security and privacy', '## Privacy notes') |
            Set-Content -LiteralPath $feature -NoNewline

        $message = $null
        try { & $script:Validator -RepositoryRoot $fixture } catch { $message = $_.Exception.Message }
        $message | Should Match "missing the required heading '## Security and privacy'"
    }

    It 'rejects a broken local link' {
        $fixture = Join-Path $TestDrive 'broken-link'
        Copy-DocumentationFixture -Destination $fixture
        Add-Content -LiteralPath (Join-Path $fixture 'doc/README.md') -Value "`n[Broken](./missing-local-target.md)"

        $message = $null
        try { & $script:Validator -RepositoryRoot $fixture } catch { $message = $_.Exception.Message }
        $message | Should Match 'missing-local-target\.md'
    }
}
