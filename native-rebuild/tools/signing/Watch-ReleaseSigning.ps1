#Requires -Version 7.4
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$CertificateThumbprint,
    [Parameter(Mandatory)][uri]$TimestampUrl,
    [ValidateSet('CurrentUser', 'LocalMachine')][string]$CertificateStoreLocation = 'CurrentUser',
    [string]$IsccPath,
    [ValidateScript({ $_ -gt 0 })][long]$RunId,
    [switch]$Once,
    [switch]$InstallAtLogon
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'Signing-Common.ps1')
. (Join-Path $PSScriptRoot 'Public-CodeSigning.ps1')
. (Join-Path $PSScriptRoot 'Local-InstallerSigning.ps1')

$repository = 'TKYOOO567/Windows_beauty'
$repositoryId = 1485578361
$workflow = '.github/workflows/release.yml'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../../..')).Path
$stateRoot = Join-Path $repoRoot 'build-artifacts/release-signing'

function Invoke-LumeReleaseGitHub {
    param([string[]]$Arguments)
    if ($Arguments[0] -eq 'api') { $Arguments += @('--hostname', 'github.com') }
    & gh @Arguments
    if ($LASTEXITCODE -ne 0) { throw "GitHub CLI command failed ($LASTEXITCODE): $($Arguments[0])" }
}

function Suspend-LumeGitHubTokenEnvironment {
    $values = @{}
    foreach ($variable in @('GH_TOKEN', 'GITHUB_TOKEN')) {
        $values[$variable] = [Environment]::GetEnvironmentVariable($variable, 'Process')
        [Environment]::SetEnvironmentVariable($variable, $null, 'Process')
    }
    return $values
}

function Restore-LumeGitHubTokenEnvironment {
    param([hashtable]$Values)
    foreach ($variable in $Values.Keys) {
        [Environment]::SetEnvironmentVariable($variable, $Values[$variable], 'Process')
    }
}

function Write-LumeReleaseSigningLog {
    param([string]$Message)
    $line = "$(Get-Date -Format o) $Message"
    Add-Content -LiteralPath (Join-Path $stateRoot 'service.log') -Value $line -Encoding utf8
    Write-Host $line
}

function Confirm-LumeReleaseCommitOnMain {
    param([string]$Commit)
    if ($Commit -cnotmatch '\A[0-9a-f]{40}\z') { throw 'Invalid GitHub source commit.' }
    $status = Invoke-LumeReleaseGitHub -Arguments @('api', "repos/$repository/compare/$Commit...main", '--jq', '.status')
    if ($status -cnotin @('ahead', 'identical')) { throw "Commit $Commit is outside the history of main." }
}

function Get-LumeReleaseTagCommit {
    param([string]$Tag)
    $ref = "refs/tags/$Tag"
    $lines = & git ls-remote --exit-code "https://github.com/$repository.git" $ref "$ref^{}"
    if ($LASTEXITCODE -ne 0) { throw "Could not resolve GitHub tag $Tag." }
    $refs = @{}
    foreach ($line in $lines) {
        $commit, $name = $line -split '\s+', 2
        $refs[$name] = $commit
    }
    if ($refs.ContainsKey("$ref^{}")) { return $refs["$ref^{}"] }
    if (!$refs.ContainsKey($ref)) { throw "Could not resolve GitHub tag $Tag." }
    return $refs[$ref]
}

function Get-LumeGitHubRelease {
    param([string]$Tag)
    $response = & gh release view $Tag --repo "github.com/$repository" --json assets,url 2>&1
    if ($LASTEXITCODE -eq 0) { return ($response | ConvertFrom-Json) }
    if (($response | Out-String).Trim() -ceq 'release not found') { return $null }
    throw "Could not read GitHub Release $Tag."
}

function Publish-LumeReleaseRun {
    param([long]$CandidateRunId)

    $api = "repos/$repository/actions"
    $run = Invoke-LumeReleaseGitHub -Arguments @('api', "$api/runs/$CandidateRunId") | ConvertFrom-Json
    if ($run.id -ne $CandidateRunId -or $run.repository.id -ne $repositoryId -or
            $run.head_repository.id -ne $repositoryId -or $run.path -cne $workflow -or
            $run.conclusion -cne 'success' -or $run.event -cnotin @('push', 'workflow_dispatch') -or
            ($run.event -ceq 'workflow_dispatch' -and $run.head_branch -cne 'main')) {
        throw 'The input must come from a successful release workflow in this repository on main or a release tag.'
    }
    $listing = Invoke-LumeReleaseGitHub -Arguments @('api', "$api/runs/$CandidateRunId/artifacts?per_page=100") | ConvertFrom-Json
    $artifacts = @($listing.artifacts | Where-Object { $_.name -ceq 'windows-x64-signing-input' -and !$_.expired })
    if ($artifacts.Count -eq 0 -and !$RunId) { return }
    if ($artifacts.Count -ne 1 -or $artifacts[0].digest -cnotmatch '\Asha256:[0-9a-f]{64}\z') {
        throw 'Expected one current signing input with a GitHub SHA-256 digest.'
    }
    Confirm-LumeReleaseCommitOnMain -Commit $run.head_sha
    $artifact = $artifacts[0]

    $tempRoot = (Resolve-Path -LiteralPath ([IO.Path]::GetTempPath())).Path
    $work = Join-Path $tempRoot "lume-sign-$([guid]::NewGuid().ToString('N'))"
    New-Item -ItemType Directory -Path $work | Out-Null
    try {
        $archive = Join-Path $work 'input.zip'
        # PowerShell 7.4 preserves the native command's binary stdout when redirected.
        & gh api "$api/artifacts/$($artifact.id)/zip" --hostname github.com > $archive
        if ($LASTEXITCODE -ne 0) { throw 'Could not download the GitHub signing input.' }
        $archiveHash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
        if ("sha256:$archiveHash" -ine $artifact.digest) { throw 'GitHub build artifact failed SHA-256 verification.' }

        $inputDir = Join-Path $work 'input'
        Expand-Archive -LiteralPath $archive -DestinationPath $inputDir
        $source = Get-Content -LiteralPath (Join-Path $inputDir 'source.json') -Raw | ConvertFrom-Json
        if ($source.version -cnotmatch '\A[0-9]+\.[0-9]+\.[0-9]+\z' -or
                $source.tag -cne "v$($source.version)" -or $source.runId -ne [string]$CandidateRunId -or
                ($run.event -ceq 'push' -and ($source.tag -cne $run.head_branch -or $source.commit -cne $run.head_sha))) {
            throw 'The signing input does not match the requested GitHub release build.'
        }
        $tag = $source.tag
        if ((Get-LumeReleaseTagCommit -Tag $tag) -cne $source.commit) { throw "Release tag $tag does not point to the build commit." }
        if ($source.commit -cne $run.head_sha) { Confirm-LumeReleaseCommitOnMain -Commit $source.commit }
        $release = Get-LumeGitHubRelease -Tag $tag
        if (!$release -and $run.event -cne 'push') { throw "Create Release $tag before signing a manual build." }

        $name = "LUME-$($source.version).exe"
        $output = Join-Path $stateRoot "signed/$tag/$($artifact.id)/$($context.Thumbprint)"
        $candidate = Join-Path $output $name
        $existing = if ($release) { $release.assets | Where-Object { $_.name -ceq $name } }
        if ($existing -and $existing.state -ne 'uploaded') { throw "Release $tag contains an incomplete upload for $name." }
        if ($existing -and !(Test-Path -LiteralPath $candidate -PathType Leaf)) {
            Write-LumeReleaseSigningLog "Release $tag already contains $name. The existing asset was retained."
            return
        }

        $currentCertificate = Get-Item -LiteralPath "Cert:\$($context.CertificateStoreLocation)\My\$($context.Thumbprint)"
        Assert-LumePublicCodeSigningCertificate -Certificate $currentCertificate
        if (!(Test-Path -LiteralPath $candidate -PathType Leaf)) {
            # Only the GitHub CLI uses the publication credential. The signer receives paths and the local certificate.
            $githubEnv = Suspend-LumeGitHubTokenEnvironment
            try {
                $signed = New-LumeSignedInstaller -Stage (Join-Path $inputDir 'payload') -Version $source.version `
                    -WorkDirectory (Join-Path $work 'installer') -InnoCompiler $compiler -Context $context
                New-Item -ItemType Directory -Force -Path $output | Out-Null
                $pending = Join-Path $output "installer-$([guid]::NewGuid().ToString('N')).pending"
                try {
                    Copy-Item -LiteralPath $signed.path -Destination $pending
                    if ((Get-FileHash -LiteralPath $pending -Algorithm SHA256).Hash -ine $signed.sha256) {
                        throw 'The copied installer differs from the signed output.'
                    }
                    [IO.File]::Move($pending, $candidate)
                } finally {
                    if (Test-Path -LiteralPath $pending) { Remove-Item -LiteralPath $pending }
                }
            } finally {
                Restore-LumeGitHubTokenEnvironment -Values $githubEnv
            }
        }
        $signature = Assert-LumeSignedFile -Path $candidate -Context $context
        $digest = "sha256:$($signature.sha256.ToLowerInvariant())"
        if ($existing) {
            if ($existing.digest -cne $digest) { throw "A different $name already exists on Release $tag." }
            return
        }
        if ((Get-LumeReleaseTagCommit -Tag $tag) -cne $source.commit) { throw "Release tag $tag moved during signing." }
        if ($release) {
            Invoke-LumeReleaseGitHub -Arguments @('release', 'upload', $tag, $candidate, '--repo', "github.com/$repository") | Out-Host
        } else {
            Invoke-LumeReleaseGitHub -Arguments @('release', 'create', $tag, $candidate, '--repo', "github.com/$repository",
                '--verify-tag', '--draft', '--title', "Windows Beauty $tag", '--generate-notes') | Out-Host
        }
        $published = Get-LumeGitHubRelease -Tag $tag
        $asset = $published.assets | Where-Object { $_.name -ceq $name }
        if (!$asset -or $asset.digest -cne $digest) { throw "Could not verify the published digest of $name." }
        Write-LumeReleaseSigningLog "Published and verified $name ($digest) in $($published.url)."
    } finally {
        $resolved = (Resolve-Path -LiteralPath $work).Path
        if ((Split-Path -Parent $resolved) -eq $tempRoot -and
                (Split-Path -Leaf $resolved) -cmatch '\Alume-sign-[a-f0-9]{32}\z') {
            Remove-Item -LiteralPath $resolved -Recurse -Force
        }
    }
}

if ($InstallAtLogon -and ($RunId -or $Once)) { throw '-InstallAtLogon starts continuous operation.' }
try {
    $context = New-LumeCodeSigningContext -CertificateThumbprint $CertificateThumbprint `
        -CertificateStoreLocation $CertificateStoreLocation -TimestampUrl $TimestampUrl
    $certificate = Get-Item -LiteralPath "Cert:\$CertificateStoreLocation\My\$($context.Thumbprint)"
    Assert-LumePublicCodeSigningCertificate -Certificate $certificate
    $compiler = Find-LumeReleaseInnoCompiler -ExplicitPath $IsccPath
    & gh auth status --hostname github.com *> $null
    if ($LASTEXITCODE -ne 0) { throw 'Sign in to GitHub CLI with gh auth login --hostname github.com.' }
} catch {
    if (Test-Path -LiteralPath $stateRoot -PathType Container) {
        Write-LumeReleaseSigningLog "Startup failed: $($_.Exception.Message)"
    }
    throw
}
New-Item -ItemType Directory -Force -Path $stateRoot | Out-Null

$account = [Security.Principal.WindowsIdentity]::GetCurrent()
if ($InstallAtLogon) {
    $githubEnv = Suspend-LumeGitHubTokenEnvironment
    try {
        & gh auth status --hostname github.com *> $null
        if ($LASTEXITCODE -ne 0) { throw 'Save the GitHub CLI login with gh auth login so the task can run after logon.' }
    } finally {
        Restore-LumeGitHubTokenEnvironment -Values $githubEnv
    }
    $taskName = 'Lume.WindowsBeauty.ReleaseSigning'
    $task = Get-ScheduledTask -TaskName $taskName -ErrorAction SilentlyContinue
    if ($task -and ($task.State -eq 'Running' -or $task.Actions.Arguments -notlike "*$PSCommandPath*")) {
        throw "A running or differently configured task already uses $taskName."
    }
    $arguments = "-NoProfile -NonInteractive -WindowStyle Hidden -File ""$PSCommandPath"" " +
        "-CertificateThumbprint $($context.Thumbprint) -CertificateStoreLocation $CertificateStoreLocation " +
        "-TimestampUrl ""$($context.TimestampUrl)"" -IsccPath ""$compiler"""
    $action = New-ScheduledTaskAction -Execute (Join-Path $PSHOME 'pwsh.exe') -Argument $arguments -WorkingDirectory $repoRoot
    $trigger = New-ScheduledTaskTrigger -AtLogOn -User $account.Name
    $settings = New-ScheduledTaskSettingsSet -MultipleInstances IgnoreNew -ExecutionTimeLimit ([TimeSpan]::Zero) `
        -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable `
        -RestartCount 3 -RestartInterval ([TimeSpan]::FromMinutes(3))
    Register-ScheduledTask -TaskName $taskName -Action $action -Trigger $trigger -Settings $settings `
        -User $account.Name -Description 'Sign verified Windows Beauty GitHub release builds' -Force | Out-Null
    Start-ScheduledTask -TaskName $taskName
    Write-Host "Local signing task started: $taskName"
    return
}

$mutex = [Threading.Mutex]::new($false, "Local\Lume.WindowsBeauty.ReleaseSigning-$($account.User.Value)")
$locked = $false
try {
    try { $locked = $mutex.WaitOne(0) } catch [Threading.AbandonedMutexException] { $locked = $true }
    if (!$locked) { throw 'A local signing service is already running for this Windows user.' }
    if ($RunId) { Publish-LumeReleaseRun -CandidateRunId $RunId; return }

    $processed = [Collections.Generic.HashSet[long]]::new()
    Write-LumeReleaseSigningLog 'Local signing service started.'
    do {
        try {
            $runs = Invoke-LumeReleaseGitHub -Arguments @('run', 'list', '--repo', "github.com/$repository", '--workflow', 'release.yml',
                '--status', 'success', '--limit', '20', '--json', 'databaseId,event,headBranch') | ConvertFrom-Json
            foreach ($run in $runs) {
                if ($processed.Contains($run.databaseId) -or
                        ($run.event -cne 'push' -and ($run.event -cne 'workflow_dispatch' -or $run.headBranch -cne 'main'))) { continue }
                try {
                    Publish-LumeReleaseRun -CandidateRunId $run.databaseId
                    $null = $processed.Add($run.databaseId)
                } catch {
                    Write-LumeReleaseSigningLog "Run $($run.databaseId): $($_.Exception.Message)"
                    if ($Once) { throw }
                }
            }
        } catch {
            if ($Once) { throw }
            Write-LumeReleaseSigningLog "Poll failed: $($_.Exception.Message)"
        }
        if (!$Once) { Start-Sleep -Seconds 90 }
    } until ($Once)
} finally {
    if ($locked) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}
