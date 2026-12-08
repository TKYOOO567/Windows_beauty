function Assert-LumePublicCodeSigningCertificate {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)]
        [Security.Cryptography.X509Certificates.X509Certificate2]$Certificate
    )

    $codeSigningOid = '1.3.6.1.5.5.7.3.3'
    $subjectName = $Certificate.GetNameInfo(
        [Security.Cryptography.X509Certificates.X509NameType]::SimpleName, $false)
    $developmentName = '^(?:Lume[\s_-]*)?(?:Debug|Test|Development)(?:\s+(?:Code Signing|Certificate))?$'
    if ([string]::IsNullOrWhiteSpace($subjectName) -or $Certificate.Subject -eq $Certificate.Issuer -or
        $subjectName -match $developmentName) {
        throw 'A release requires a CA-issued publisher certificate. Self-issued and development certificates are rejected.'
    }
    if (-not $Certificate.HasPrivateKey) {
        throw 'The publisher certificate requires a private key available through its registered Windows provider.'
    }
    $now = Get-Date
    if ($Certificate.NotBefore -gt $now -or $Certificate.NotAfter -le $now) {
        throw 'The publisher certificate is outside its validity period.'
    }
    $eku = $Certificate.Extensions['2.5.29.37']
    if (-not $eku -or $codeSigningOid -notin @($eku.EnhancedKeyUsages | ForEach-Object Value)) {
        throw 'The publisher certificate must explicitly permit Code Signing.'
    }
    $keyUsage = $Certificate.Extensions['2.5.29.15']
    if ($keyUsage -and -not ($keyUsage.KeyUsages -band
            [Security.Cryptography.X509Certificates.X509KeyUsageFlags]::DigitalSignature)) {
        throw 'The publisher certificate does not permit digital signatures.'
    }
    $constraints = $Certificate.Extensions['2.5.29.19']
    if ($constraints -and $constraints.CertificateAuthority) {
        throw 'A release must use an end-entity publisher certificate.'
    }

    $chain = [Security.Cryptography.X509Certificates.X509Chain]::new()
    $sha256 = [Security.Cryptography.SHA256]::Create()
    try {
        $chain.ChainPolicy.RevocationMode = [Security.Cryptography.X509Certificates.X509RevocationMode]::Online
        $chain.ChainPolicy.RevocationFlag = [Security.Cryptography.X509Certificates.X509RevocationFlag]::ExcludeRoot
        $chain.ChainPolicy.UrlRetrievalTimeout = [TimeSpan]::FromSeconds(15)
        [void]$chain.ChainPolicy.ApplicationPolicy.Add([Security.Cryptography.Oid]::new($codeSigningOid))
        if (-not $chain.Build($Certificate) -or $chain.ChainElements.Count -lt 2) {
            $status = ($chain.ChainStatus | ForEach-Object Status) -join ', '
            throw "Windows could not verify the complete publisher code-signing chain with online revocation ($status)."
        }
        $root = $chain.ChainElements[$chain.ChainElements.Count - 1].Certificate
        $rootFingerprint = [BitConverter]::ToString($sha256.ComputeHash($root.RawData)).Replace('-', '')
    } finally {
        $sha256.Dispose()
        $chain.Dispose()
    }

    # Microsoft links this live report from its Trusted Root Program participants page.
    # Windows trust alone also includes locally installed roots.
    # https://learn.microsoft.com/en-us/security/trusted-root/participants-list
    $rootReportUri = 'https://ccadb.my.salesforce-sites.com/microsoft/IncludedCACertificateReportForMSFTCSV'
    try {
        $response = Invoke-WebRequest -Uri $rootReportUri -UseBasicParsing -MaximumRedirection 0 -TimeoutSec 20 -ErrorAction Stop
        $csv = if ($response.Content -is [byte[]]) {
            [Text.Encoding]::UTF8.GetString($response.Content)
        } else {
            [string]$response.Content
        }
        $records = @($csv.TrimStart([char]0xFEFF) | ConvertFrom-Csv -ErrorAction Stop)
        $requiredColumns = @('SHA-256 Fingerprint', 'Microsoft Status', 'Microsoft EKUs')
        if (-not $records.Count -or @($requiredColumns | Where-Object {
                    $_ -cnotin $records[0].PSObject.Properties.Name
                }).Count) {
            throw 'The public root report has an unexpected format.'
        }
        $matchedRoot = $records | Where-Object {
            $_.'SHA-256 Fingerprint' -ieq $rootFingerprint -and $_.'Microsoft Status' -ceq 'Included' -and
            ($_.'Microsoft EKUs' -split '\s*;\s*') -ccontains 'Code Signing'
        } | Select-Object -First 1
    } catch {
        throw "Unable to verify the publisher root against Microsoft's public code-signing list. $($_.Exception.Message)"
    }
    if (-not $matchedRoot) {
        throw 'The publisher root is not currently listed by Microsoft as publicly trusted for Code Signing.'
    }
}
