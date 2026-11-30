# Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
[CmdletBinding()]
param(
    [string]$OutputDirectory,
    [switch]$Offline
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$toolRoot = $PSScriptRoot
$pluginRoot = [IO.Path]::GetFullPath((Join-Path $toolRoot '../..'))
if ([Environment]::OSVersion.Platform -ne 'Win32NT' -or -not [Environment]::Is64BitOperatingSystem) {
    throw 'The converter bundle builder requires 64-bit Windows.'
}
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $pluginRoot 'Binaries/ThirdParty/IfcConverter/Win64' }
$destination = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $destination) { throw "Output already exists: $destination. Choose a new -OutputDirectory or move the old generated bundle." }
$bundleLock = Get-Content -LiteralPath (Join-Path $toolRoot 'bundle-lock.json') -Raw | ConvertFrom-Json
$workRoot = Join-Path $pluginRoot 'Intermediate/IfcConverterBundle'
$downloads = Join-Path $workRoot 'downloads'
$jobRoot = Join-Path $workRoot ([Guid]::NewGuid().ToString('N'))
$stage = Join-Path $jobRoot 'Win64'
New-Item -ItemType Directory -Path $downloads,$stage -Force | Out-Null

function Get-VerifiedDownload($Record) {
    $path = Join-Path $downloads $Record.archive
    if (-not (Test-Path -LiteralPath $path)) {
        if ($Offline) { throw "Offline build requires cached download: $path" }
        $partial = "$path.$([Guid]::NewGuid().ToString('N')).download"
        Write-Host "Downloading $($Record.archive)"
        Invoke-WebRequest -UseBasicParsing -Uri $Record.url -OutFile $partial -TimeoutSec 300
        if ((Get-FileHash -LiteralPath $partial -Algorithm SHA256).Hash.ToLowerInvariant() -ne $Record.sha256) {
            throw "Downloaded archive hash mismatch: $($Record.archive)"
        }
        Move-Item -LiteralPath $partial -Destination $path
    }
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -ne $Record.sha256) {
        throw "Cached archive hash mismatch: $path"
    }
    return $path
}

$nodeArchive = Get-VerifiedDownload $bundleLock.node
$webIfcArchive = Get-VerifiedDownload $bundleLock.webIfcSource
$bootstrap = Join-Path $jobRoot 'bootstrap'
Expand-Archive -LiteralPath $nodeArchive -DestinationPath $bootstrap
$nodeRoot = Join-Path $bootstrap "node-v$($bundleLock.node.version)-win-x64"
$bootstrapNode = Join-Path $nodeRoot 'node.exe'
if ((Get-FileHash -LiteralPath $bootstrapNode -Algorithm SHA256).Hash.ToLowerInvariant() -ne $bundleLock.node.exeSha256) {
    throw 'Extracted Node executable hash mismatch.'
}
$app = Join-Path $stage 'app'
$licenses = Join-Path $stage 'Licenses'
$sources = Join-Path $stage 'Sources'
New-Item -ItemType Directory -Path $app,$licenses,$sources -Force | Out-Null
Copy-Item -LiteralPath $bootstrapNode -Destination (Join-Path $stage 'node.exe')
Copy-Item -LiteralPath (Join-Path $nodeRoot 'LICENSE') -Destination (Join-Path $licenses 'Node-LICENSE.txt')
Copy-Item -LiteralPath (Join-Path $pluginRoot 'LICENSE') -Destination (Join-Path $licenses 'FragmentsUnreal-LICENSE.txt')
Copy-Item -LiteralPath $webIfcArchive -Destination (Join-Path $sources $bundleLock.webIfcSource.archive)
Copy-Item -LiteralPath (Join-Path $toolRoot 'Convert.cmd') -Destination $stage
foreach ($file in @('convert.mjs','launch.mjs','verify-bundle.mjs','bundle-lock.json','package.json','package-lock.json')) {
    Copy-Item -LiteralPath (Join-Path $toolRoot $file) -Destination $app
}

# npm is used only while building. It comes from the verified Node archive, not PATH.
# No install scripts run, and no npm executable/cache is redistributed.
$savedNodeOptions = [Environment]::GetEnvironmentVariable('NODE_OPTIONS', 'Process')
$savedNodePath = [Environment]::GetEnvironmentVariable('NODE_PATH', 'Process')
$previousLocation = Get-Location
try {
    [Environment]::SetEnvironmentVariable('NODE_OPTIONS', $null, 'Process')
    [Environment]::SetEnvironmentVariable('NODE_PATH', $null, 'Process')
    Set-Location -LiteralPath $app
    $npmArgs = @((Join-Path $nodeRoot 'node_modules/npm/bin/npm-cli.js'), 'ci', '--ignore-scripts',
        '--omit=dev', '--no-audit', '--no-fund', '--fetch-retries=0', '--registry=https://registry.npmjs.org',
        '--cache', (Join-Path $workRoot 'npm-cache'))
    if ($Offline) { $npmArgs += '--offline' }
    & $bootstrapNode @npmArgs
    if ($LASTEXITCODE -ne 0) { throw "Locked dependency installation failed (exit $LASTEXITCODE)." }
    & $bootstrapNode (Join-Path $toolRoot 'assemble-bundle.mjs') $stage
    if ($LASTEXITCODE -ne 0) { throw "Bundle assembly failed (exit $LASTEXITCODE)." }
    # Publication follows successful verification; an existing destination is never replaced.
    Set-Location -LiteralPath $previousLocation.Path
    $stageAbsolute = [IO.Path]::GetFullPath($stage)
    $jobPrefix = [IO.Path]::GetFullPath($jobRoot).TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
    if (-not $stageAbsolute.StartsWith($jobPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Refusing to move a staging directory outside this build workspace.'
    }
    $parent = Split-Path -Parent $destination
    New-Item -ItemType Directory -Path $parent -Force | Out-Null
    if (Test-Path -LiteralPath $destination) { throw "Destination appeared during build: $destination" }
    Move-Item -LiteralPath $stage -Destination $destination
} finally {
    Set-Location -LiteralPath $previousLocation.Path
    [Environment]::SetEnvironmentVariable('NODE_OPTIONS', $savedNodeOptions, 'Process')
    [Environment]::SetEnvironmentVariable('NODE_PATH', $savedNodePath, 'Process')
}
Write-Host "Prepared converter bundle: $destination"
Write-Host 'Run Test-Bundle.ps1 against this bundle, and again against the packaged plugin before distribution.'
