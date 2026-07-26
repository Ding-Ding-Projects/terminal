[CmdletBinding(SupportsShouldProcess, ConfirmImpact = 'High')]
param(
    [Parameter()]
    [ValidateScript({ Test-Path -LiteralPath $_ -PathType Leaf })]
    [string]$BundlePath,

    [Parameter()]
    [ValidateScript({ Test-Path -LiteralPath $_ -PathType Leaf })]
    [string]$CertificatePath
)

$ErrorActionPreference = 'Stop'
$expectedSubject = 'CN=DingDingChae Terminal CI'
$codeSigningOid = '1.3.6.1.5.5.7.3.3'

function Resolve-SingleReleaseAsset {
    param(
        [Parameter(Mandatory)]
        [string]$Extension,

        [Parameter(Mandatory)]
        [string]$Description
    )

    $matches = @(Get-ChildItem -LiteralPath $PSScriptRoot -File -Filter "*$Extension")
    if ($matches.Count -ne 1) {
        throw "Expected exactly one $Description ($Extension) beside this installer; found $($matches.Count)."
    }

    return $matches[0].FullName
}

if ([string]::IsNullOrWhiteSpace($BundlePath)) {
    $BundlePath = Resolve-SingleReleaseAsset -Extension '.msixbundle' -Description 'MSIX bundle'
}
if ([string]::IsNullOrWhiteSpace($CertificatePath)) {
    $CertificatePath = Resolve-SingleReleaseAsset -Extension '.cer' -Description 'public signing certificate'
}

$BundlePath = (Resolve-Path -LiteralPath $BundlePath).Path
$CertificatePath = (Resolve-Path -LiteralPath $CertificatePath).Path

if ([System.IO.Path]::GetExtension($BundlePath) -ine '.msixbundle') {
    throw "BundlePath must identify a .msixbundle file: $BundlePath"
}
if ([System.IO.Path]::GetExtension($CertificatePath) -ine '.cer') {
    throw "CertificatePath must identify a .cer file: $CertificatePath"
}

$certificate = [System.Security.Cryptography.X509Certificates.X509Certificate2]::new($CertificatePath)
try {
    if ($certificate.HasPrivateKey) {
        throw 'The release certificate unexpectedly contains a private key.'
    }
    if ($certificate.Subject -cne $expectedSubject -or $certificate.Issuer -cne $expectedSubject) {
        throw "The certificate must be the self-signed fork release certificate '$expectedSubject'."
    }

    $enhancedKeyUsages = @(
        $certificate.Extensions |
            Where-Object { $_ -is [System.Security.Cryptography.X509Certificates.X509EnhancedKeyUsageExtension] } |
            ForEach-Object { $_.EnhancedKeyUsages } |
            ForEach-Object { $_.Value }
    )
    if ($codeSigningOid -notin $enhancedKeyUsages) {
        throw 'The certificate is not restricted to the Code Signing enhanced key usage.'
    }

    $signature = Get-AuthenticodeSignature -LiteralPath $BundlePath
    if ($null -eq $signature.SignerCertificate -or
        $signature.SignerCertificate.Thumbprint -ine $certificate.Thumbprint) {
        throw 'The bundle signature does not match the supplied public certificate.'
    }

    $target = "CurrentUser TrustedPeople and the current Windows user account"
    $action = "Trust certificate $($certificate.Thumbprint), verify, and install $(Split-Path -Leaf $BundlePath)"
    if (-not $PSCmdlet.ShouldProcess($target, $action)) {
        return
    }

    $trustedStore = [System.Security.Cryptography.X509Certificates.X509Store]::new(
        [System.Security.Cryptography.X509Certificates.StoreName]::TrustedPeople,
        [System.Security.Cryptography.X509Certificates.StoreLocation]::CurrentUser)
    $certificateWasAdded = $false
    try {
        $trustedStore.Open([System.Security.Cryptography.X509Certificates.OpenFlags]::ReadWrite)
        $existing = $trustedStore.Certificates.Find(
            [System.Security.Cryptography.X509Certificates.X509FindType]::FindByThumbprint,
            $certificate.Thumbprint,
            $false)
        if ($existing.Count -eq 0) {
            $trustedStore.Add($certificate)
            $certificateWasAdded = $true
        }

        $trustedSignature = Get-AuthenticodeSignature -LiteralPath $BundlePath
        if ($trustedSignature.Status -ne [System.Management.Automation.SignatureStatus]::Valid -or
            $null -eq $trustedSignature.SignerCertificate -or
            $trustedSignature.SignerCertificate.Thumbprint -ine $certificate.Thumbprint) {
            throw "Bundle signature verification failed after trust was established: $($trustedSignature.StatusMessage)"
        }

        if (-not (Get-Command Add-AppxPackage -ErrorAction SilentlyContinue)) {
            Import-Module Appx -UseWindowsPowerShell -ErrorAction Stop
        }
        Add-AppxPackage -Path $BundlePath -ErrorAction Stop
    }
    catch {
        if ($certificateWasAdded) {
            $added = $trustedStore.Certificates.Find(
                [System.Security.Cryptography.X509Certificates.X509FindType]::FindByThumbprint,
                $certificate.Thumbprint,
                $false)
            foreach ($item in $added) {
                $trustedStore.Remove($item)
            }
        }
        throw
    }
    finally {
        $trustedStore.Close()
        $trustedStore.Dispose()
    }

    Write-Host "Installed $(Split-Path -Leaf $BundlePath)."
    Write-Host "The exact release certificate remains trusted for the current user: $($certificate.Thumbprint)"
}
finally {
    $certificate.Dispose()
}
