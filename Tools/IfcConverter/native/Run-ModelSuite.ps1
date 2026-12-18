# Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$FragmentsCheckout,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [string]$Node,
    [switch]$ListOnly
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$pluginRoot=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..'))
if (-not $Node) { $Node=Join-Path $pluginRoot 'Binaries/ThirdParty/IfcConverter/Win64/node.exe' }
if (-not (Test-Path -LiteralPath $Node)) { throw 'Pass -Node or prepare the existing converter bundle for the reference run.' }
$suite=Get-Content (Join-Path $PSScriptRoot 'model-suite.json') -Raw | ConvertFrom-Json
$lock=Get-Content (Join-Path $PSScriptRoot '../bundle-lock.json') -Raw | ConvertFrom-Json
$archive=Join-Path $pluginRoot "Intermediate/IfcConverterBundle/downloads/$($lock.webIfcSource.archive)"
if (-not (Test-Path -LiteralPath $archive)) { $archive=Join-Path $pluginRoot 'Intermediate/NativeIfcProof/downloads/webifc.tar.gz' }
if (-not (Test-Path -LiteralPath $archive)) { throw 'Build the native proof first to cache the pinned web-ifc source archive.' }
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne $lock.webIfcSource.sha256) { throw 'web-ifc source archive hash mismatch.' }
$fixtures=Join-Path $pluginRoot 'Intermediate/NativeIfcProof/public-fixtures'
New-Item -ItemType Directory -Force $fixtures | Out-Null
$inputs=@()
foreach ($case in $suite.cases) {
    if ($case.origin -eq 'fragments') { $inputPath=Join-Path $FragmentsCheckout "resources/ifc/$($case.file)" }
    else {
        $inputPath=Join-Path $fixtures $case.file
        if (-not (Test-Path -LiteralPath $inputPath)) {
            & tar -xf $archive --strip-components=4 -C $fixtures "engine_web-ifc-$($suite.webIfcRevision)/tests/ifcfiles/public/$($case.file)"
            if ($LASTEXITCODE) { throw "Could not extract $($case.file)" }
        }
    }
    if (-not (Test-Path -LiteralPath $inputPath)) { throw "Missing comparison input: $inputPath" }
    if ((Get-FileHash -LiteralPath $inputPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $case.sha256) { throw "Comparison input changed: $inputPath" }
    $inputs+=@('--input',[IO.Path]::GetFullPath($inputPath))
}
if ($ListOnly) { $inputs | Write-Output; return }
& $Node (Join-Path $PSScriptRoot 'compare-models.mjs') --executable ([IO.Path]::GetFullPath($Executable)) --output-dir ([IO.Path]::GetFullPath($OutputDirectory)) @inputs
# Nonzero means an actual comparison difference/failure; known differences stay visible.
if ($LASTEXITCODE) { throw "Comparison differences found. Inspect $OutputDirectory/comparison-summary.json (known IDs are recorded in model-suite.json)." }
