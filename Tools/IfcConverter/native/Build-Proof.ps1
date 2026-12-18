# Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
[CmdletBinding()]
param([switch]$Offline, [string]$CMake)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$pluginRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..'))
$work = Join-Path $pluginRoot 'Intermediate/NativeIfcProof'
$downloads = Join-Path $work 'downloads'
$prepared = Join-Path $work 'prepared'
New-Item -ItemType Directory -Force $downloads,$prepared | Out-Null
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$installation = & $vswhere -latest -version '[17.0,18.0)' -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $installation) { throw 'Visual Studio 2022 C++ tools are required for this Windows proof.' }
if (-not $CMake) {
    $command = Get-Command cmake -ErrorAction SilentlyContinue
    if ($command) { $CMake = $command.Source }
    else {
        $CMake = Join-Path $installation 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
    }
}
if (-not (Test-Path -LiteralPath $CMake)) { throw 'Install CMake and Visual Studio C++ build tools, or pass -CMake.' }
$lock = Get-Content (Join-Path $PSScriptRoot '../bundle-lock.json') -Raw | ConvertFrom-Json
$records = @(Get-Content (Join-Path $PSScriptRoot 'dependencies.json') -Raw | ConvertFrom-Json)
$webRecord = [pscustomobject]@{name='webifc'; revision=$lock.webIfcSource.revision; sha256=$lock.webIfcSource.sha256; repo='ThatOpen/engine_web-ifc'}
foreach ($record in @($webRecord) + $records) {
    $archive = Join-Path $downloads "$($record.name).tar.gz"
    $existingWebArchive = Join-Path $pluginRoot "Intermediate/IfcConverterBundle/downloads/$($lock.webIfcSource.archive)"
    if ($record.name -eq 'webifc' -and -not (Test-Path -LiteralPath $archive) -and (Test-Path -LiteralPath $existingWebArchive)) {
        Copy-Item -LiteralPath $existingWebArchive -Destination $archive
    }
    if (-not (Test-Path -LiteralPath $archive)) {
        if ($Offline) { throw "Offline build needs cached archive: $archive" }
        Invoke-WebRequest -Uri "https://codeload.github.com/$($record.repo)/tar.gz/$($record.revision)" -OutFile $archive -TimeoutSec 300
    }
    if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne $record.sha256) { throw "Hash mismatch: $archive" }
    $source = Join-Path $prepared $record.name
    $stamp = Join-Path $source '.proof-source-sha256'
    if (-not (Test-Path -LiteralPath $stamp)) {
        if (Test-Path -LiteralPath $source) { throw "Incomplete source tree: $source. Move it before retrying." }
        New-Item -ItemType Directory -Path $source | Out-Null
        if ($record.name -eq 'webifc') {
            & tar -xf $archive --strip-components=1 -C $source "engine_web-ifc-$($record.revision)/src/cpp" "engine_web-ifc-$($record.revision)/LICENSE.md"
        } else { & tar -xf $archive --strip-components=1 -C $source }
        if ($LASTEXITCODE) { throw "Extraction failed: $archive" }
        Set-Content -LiteralPath $stamp -Value $record.sha256
    } elseif ((Get-Content -LiteralPath $stamp -Raw).Trim() -ne $record.sha256) { throw "Source version changed: $source" }
}
$build = Join-Path $work 'build-vs2022'
& $CMake -S $PSScriptRoot -B $build -G 'Visual Studio 17 2022' -A x64 "-DCMAKE_GENERATOR_INSTANCE=$installation" "-DPROOF_DEPS=$prepared"
if ($LASTEXITCODE) { throw 'Native proof configure failed.' }
& $CMake --build $build --config Release --target native-ifc-proof --parallel 8
if ($LASTEXITCODE) { throw 'Native proof build failed.' }
Write-Host "Native executable: $build/Release/native-ifc-proof.exe"
