# Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
[CmdletBinding()]
param([string]$BundleDirectory)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
if (-not $BundleDirectory) { $BundleDirectory = Join-Path $PSScriptRoot '../../Binaries/ThirdParty/IfcConverter/Win64' }
$bundle = [IO.Path]::GetFullPath($BundleDirectory)
$node = Join-Path $bundle 'node.exe'
if (-not (Test-Path -LiteralPath $node -PathType Leaf)) { throw "Bundled runtime is missing: $node" }
$pins = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'bundle-lock.json') -Raw | ConvertFrom-Json
if ((Get-FileHash -LiteralPath $node -Algorithm SHA256).Hash.ToLowerInvariant() -ne $pins.node.exeSha256) {
    throw 'Bundled Node executable does not match the committed runtime pin.'
}
$savedOptions = [Environment]::GetEnvironmentVariable('NODE_OPTIONS', 'Process')
$savedPath = [Environment]::GetEnvironmentVariable('NODE_PATH', 'Process')
try {
    [Environment]::SetEnvironmentVariable('NODE_OPTIONS', $null, 'Process')
    [Environment]::SetEnvironmentVariable('NODE_PATH', $null, 'Process')
    & $node (Join-Path $PSScriptRoot 'test-bundle.mjs') --bundle $bundle
    if ($LASTEXITCODE -ne 0) { throw "Bundle distribution test failed (exit $LASTEXITCODE)." }
} finally {
    [Environment]::SetEnvironmentVariable('NODE_OPTIONS', $savedOptions, 'Process')
    [Environment]::SetEnvironmentVariable('NODE_PATH', $savedPath, 'Process')
}
