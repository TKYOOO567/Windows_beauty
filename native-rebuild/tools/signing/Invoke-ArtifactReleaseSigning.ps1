param([string]$Path)

function Resolve-LumeReleaseSigningFile {
    param([string]$Value, [string]$Name)

    if ([string]::IsNullOrWhiteSpace($Value)) { throw "$Name must specify a file." }
    $file = Get-Item -LiteralPath $Value -ErrorAction Stop
    if ($file -isnot [IO.FileInfo]) { throw "$Name must specify a file." }
    return $file.FullName
}

function Get-LumeReleaseSignerPolicy {
    $subject = $env:LUME_RELEASE_SIGNER_SUBJECT
    if ([string]::IsNullOrWhiteSpace($subject)) { throw 'LUME_RELEASE_SIGNER_SUBJECT must be set.' }
    $profileEku = $env:LUME_RELEASE_SIGNER_PROFILE_EKU
    if ($profileEku -and $profileEku -cnotmatch '\A[0-2](?:\.[0-9]+)+\z') {
        throw 'LUME_RELEASE_SIGNER_PROFILE_EKU must be a dotted-decimal OID.'
    }
    return @{Subject = $subject; ProfileEku = $profileEku}
}

function Invoke-LumeReleaseSignTool {
    param([string]$SignTool, [string[]]$Arguments)

    $ErrorActionPreference = 'Stop'
    $PSNativeCommandUseErrorActionPreference = $false
    & $SignTool @Arguments 2>&1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "SignTool $($Arguments[0]) failed with exit code $LASTEXITCODE." }
}

function Assert-LumePublicReleaseSignature {
    param([Parameter(Mandatory)][string]$Path)

    $file = Resolve-LumeReleaseSigningFile $Path 'Path'
    $signTool = Resolve-LumeReleaseSigningFile $env:LUME_RELEASE_SIGNTOOL 'LUME_RELEASE_SIGNTOOL'
    $signer = Get-LumeReleaseSignerPolicy
    $signature = Get-AuthenticodeSignature -LiteralPath $file -ErrorAction Stop
    if ($signature.Status -ne 'Valid' -or $signature.SignatureType -ne 'Authenticode' -or -not $signature.SignerCertificate) {
        throw "The release file has no valid embedded Authenticode signature: $file"
    }
    if (-not [string]::Equals($signature.SignerCertificate.Subject, $signer.Subject, [StringComparison]::Ordinal)) {
        throw "The release file signer Subject does not exactly match LUME_RELEASE_SIGNER_SUBJECT: $file"
    }
    if (-not $signature.TimeStamperCertificate) { throw "The release file has no verified timestamp: $file" }

    $usage = $signature.SignerCertificate.Extensions['2.5.29.37']
    if ($usage -isnot [Security.Cryptography.X509Certificates.X509EnhancedKeyUsageExtension] -or
        '1.3.6.1.4.1.311.97.1.0' -notin $usage.EnhancedKeyUsages.Value) {
        throw "The release file lacks the Azure Artifact Signing Public Trust EKU: $file"
    }
    if ($signer.ProfileEku -and $signer.ProfileEku -notin $usage.EnhancedKeyUsages.Value) {
        throw "The release file lacks the expected Artifact Signing profile EKU: $file"
    }
    Invoke-LumeReleaseSignTool -SignTool $signTool -Arguments @('verify', '/pa', '/all', '/tw', $file)
}

function Invoke-LumeArtifactReleaseSigning {
    param([Parameter(Mandatory)][string]$Path)

    $file = Resolve-LumeReleaseSigningFile $Path 'Path'
    $signTool = Resolve-LumeReleaseSigningFile $env:LUME_RELEASE_SIGNTOOL 'LUME_RELEASE_SIGNTOOL'
    $dlib = Resolve-LumeReleaseSigningFile $env:LUME_RELEASE_DLIB 'LUME_RELEASE_DLIB'
    $metadata = Resolve-LumeReleaseSigningFile $env:LUME_RELEASE_SIGNING_METADATA 'LUME_RELEASE_SIGNING_METADATA'
    $null = Get-LumeReleaseSignerPolicy
    Invoke-LumeReleaseSignTool -SignTool $signTool -Arguments @(
        'sign', '/fd', 'SHA256', '/tr', 'http://timestamp.acs.microsoft.com', '/td', 'SHA256',
        '/dlib', $dlib, '/dmdf', $metadata, $file
    )
    Assert-LumePublicReleaseSignature -Path $file
}

if ($MyInvocation.InvocationName -ne '.') {
    try {
        Invoke-LumeArtifactReleaseSigning -Path $Path
        exit 0
    } catch {
        [Console]::Error.WriteLine('Lume release signing failed: ' + $_.Exception.Message)
        exit 1
    }
}
