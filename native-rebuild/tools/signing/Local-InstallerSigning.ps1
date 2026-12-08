. (Join-Path $PSScriptRoot 'Signing-Common.ps1')

function Find-LumeReleaseInnoCompiler {
    param([Alias('Path', 'IsccPath')][string]$ExplicitPath)

    $selected = if ($ExplicitPath) { $ExplicitPath } else { $env:LUME_ISCC }
    if ($selected) {
        $file = Get-Item -LiteralPath $selected -ErrorAction Stop
        if ($file -isnot [IO.FileInfo]) { throw "Inno Setup compiler path is not a file: $selected" }
        return $file.FullName
    }

    $command = Get-Command ISCC.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($command) { return $command.Source }

    $userPrograms = if ($env:LOCALAPPDATA) { Join-Path $env:LOCALAPPDATA 'Programs' }
    $installRoots = @(
        $userPrograms,
        [Environment]::GetEnvironmentVariable('ProgramFiles(x86)'),
        $env:ProgramFiles
    )
    foreach ($root in $installRoots) {
        if (!$root) { continue }
        $candidate = Join-Path $root 'Inno Setup 6/ISCC.exe'
        if (Test-Path -LiteralPath $candidate -PathType Leaf) { return $candidate }
    }
    throw 'Install Inno Setup 6 or supply ISCC.exe with -ExplicitPath or LUME_ISCC.'
}

function New-LumeSignedInstaller {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$Stage,
        [Parameter(Mandatory)][ValidatePattern('\A[0-9]+\.[0-9]+\.[0-9]+\z')][string]$Version,
        [Parameter(Mandatory)][string]$WorkDirectory,
        [Parameter(Mandatory)][string]$InnoCompiler,
        [Parameter(Mandatory)]$Context
    )

    $ErrorActionPreference = 'Stop'
    $compiler = Find-LumeReleaseInnoCompiler -ExplicitPath $InnoCompiler
    $source = Get-Item -LiteralPath $Stage
    if ($source -isnot [IO.DirectoryInfo]) { throw "Installer stage is not a directory: $Stage" }
    $stagePrefix = $source.FullName.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    $work = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($WorkDirectory).TrimEnd('\', '/')
    if (($work + [IO.Path]::DirectorySeparatorChar).StartsWith($stagePrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw 'The installer work directory must be outside the input stage.'
    }
    if (Test-Path -LiteralPath $work) {
        if (!(Test-Path -LiteralPath $work -PathType Container) -or (Get-ChildItem -LiteralPath $work -Force | Select-Object -First 1)) {
            throw 'The installer work directory must be empty.'
        }
    }

    $ownedFiles = @(foreach ($name in Get-LumeOwnedSigningFiles) {
        $file = Join-Path $source.FullName $name
        if (Test-Path -LiteralPath $file -PathType Leaf) { $name; continue }
        if ($name -notin @('LumeSetupShutdown.exe', 'lume-mpv-stream.dll')) {
            throw "Required Lume executable or library is missing from the installer stage: $name"
        }
    })
    $recipe = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../../packaging/WindowsBeautySetup.iss')).Path
    $powershell = Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'
    $helper = Join-Path $PSScriptRoot 'Invoke-FileSigning.ps1'
    $signer = New-LumeInnoSigningCommand -PowerShellPath $powershell -HelperPath $helper

    # Work on a private copy so a failed attempt cannot partially sign the input.
    $payload = Join-Path $work 'payload'
    $output = Join-Path $work 'output'
    $uninstallers = Join-Path $work 'signed-uninstallers'
    $evidence = Join-Path $work 'signing-evidence'
    $null = New-Item -ItemType Directory -Path $output, $uninstallers, $evidence -Force
    Copy-Item -LiteralPath $source.FullName -Destination $payload -Recurse -Force
    foreach ($name in $ownedFiles) {
        $null = Invoke-LumeCodeSignFile -Path (Join-Path $payload $name) -Context $Context
    }

    # The callback needs only public selectors and the location for its retained evidence.
    $configuration = Join-Path $work 'signing.json'
    $configurationJson = @{
        Thumbprint = $Context.Thumbprint
        Subject = $Context.Subject
        CertificateStoreLocation = $Context.CertificateStoreLocation
        TimestampUrl = $Context.TimestampUrl
        SignToolPath = $Context.SignToolPath
        EvidenceDirectory = $evidence
    } | ConvertTo-Json
    [IO.File]::WriteAllText($configuration, $configurationJson, [Text.UTF8Encoding]::new($true))

    $previousConfiguration = [Environment]::GetEnvironmentVariable('LUME_SIGNING_CONFIGURATION', 'Process')
    try {
        [Environment]::SetEnvironmentVariable('LUME_SIGNING_CONFIGURATION', $configuration, 'Process')
        & $compiler "/DPayloadDir=$payload" "/DReleaseVersion=$Version" "/DOutputDir=$output" `
            "/DSignedUninstallerDirectory=$uninstallers" "/Srelease=$signer" $recipe | ForEach-Object { Write-Host $_ }
        if ($LASTEXITCODE -ne 0) { throw "Signed Inno compilation failed ($LASTEXITCODE)." }
    } finally {
        [Environment]::SetEnvironmentVariable('LUME_SIGNING_CONFIGURATION', $previousConfiguration, 'Process')
    }

    $prefix = $uninstallers + [IO.Path]::DirectorySeparatorChar
    $uninstallerRecords = @(Get-ChildItem -LiteralPath $evidence -Filter '*.json' -File | ForEach-Object {
        Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json
    } | Where-Object {
        ([IO.Path]::GetFullPath([string]$_.path)).StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)
    })
    if (!$uninstallerRecords.Count) { throw 'Inno did not produce signed uninstaller evidence.' }
    foreach ($record in $uninstallerRecords) {
        $null = Assert-LumeRetainedSigningRecord -Record $record -Context $Context -EvidenceDirectory $evidence
    }

    $installer = Join-Path $output "LUME-$Version.exe"
    return (Assert-LumeSignedFile -Path $installer -Context $Context)
}
