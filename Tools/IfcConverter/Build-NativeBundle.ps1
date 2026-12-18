# Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
[CmdletBinding()]
param([switch]$Offline)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$pluginRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
& (Join-Path $PSScriptRoot 'native/Build-Proof.ps1') -Offline:$Offline
$work = Join-Path $pluginRoot 'Intermediate/NativeIfcProof'
$bundle = Join-Path $pluginRoot 'Binaries/ThirdParty/IfcConverter/Native/Win64'
New-Item -ItemType Directory -Force $bundle | Out-Null
Copy-Item -LiteralPath (Join-Path $work 'build-vs2022/Release/native-ifc-proof.exe') -Destination (Join-Path $bundle 'FragmentsIfcConverter.exe') -Force
# Distribute pinned corresponding source, local modifications, and dependency licenses.
$archives = Join-Path $bundle 'source/archives'
$nativeSource = Join-Path $bundle 'source/native'
New-Item -ItemType Directory -Force $archives,$nativeSource | Out-Null
Get-ChildItem -LiteralPath (Join-Path $work 'downloads') -Filter '*.tar.gz' -File | Copy-Item -Destination $archives -Force
Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'native') -File | Copy-Item -Destination $nativeSource -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'bundle-lock.json') -Destination (Join-Path $bundle 'source') -Force
foreach ($dependency in Get-ChildItem -LiteralPath (Join-Path $work 'prepared') -Directory) {
    $licenses = Join-Path $bundle "licenses/$($dependency.Name)"
    New-Item -ItemType Directory -Path $licenses -Force | Out-Null
    Get-ChildItem -LiteralPath $dependency.FullName -File | Where-Object { $_.Name -match '^(LICENSE|COPYING|NOTICE)' } | Copy-Item -Destination $licenses -Force
}
Copy-Item -LiteralPath (Join-Path $pluginRoot 'LICENSE'),(Join-Path $pluginRoot 'NOTICE') -Destination $bundle -Force
Write-Host "Prepared native IFC bundle: $bundle"
