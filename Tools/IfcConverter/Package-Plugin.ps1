# Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$EngineDirectory,
    [Parameter(Mandatory = $true)][string]$OutputDirectory,
    [switch]$EditorOnly
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$pluginRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$engine = [IO.Path]::GetFullPath($EngineDirectory)
$destination = [IO.Path]::GetFullPath($OutputDirectory)
$uat = Join-Path $engine 'Engine/Build/BatchFiles/RunUAT.bat'
if (-not (Test-Path -LiteralPath $uat -PathType Leaf)) { throw "RunUAT was not found: $uat" }
# BuildPlugin clears its output directory. Never pass it an existing directory.
if (Test-Path -LiteralPath $destination) { throw "Packaging output already exists: $destination" }
$actionProbe = Join-Path $destination 'HostProject/Plugins/FragmentsUnreal/Intermediate/Build/Win64/x64/UnrealEditor/Development/FragmentsEditor/FragmentsImporterEditorSubsystem.cpp.dep.json'
if ($actionProbe.Length -ge 260) {
    throw 'Unreal build action paths would exceed 260 characters. Choose a shorter -OutputDirectory, such as C:/Releases/FragmentsUnreal-UE57.'
}
$bundle = Join-Path $pluginRoot 'Binaries/ThirdParty/IfcConverter/Native'
& (Join-Path $PSScriptRoot 'Build-NativeBundle.ps1')

# BuildPlugin copies the entire source tree into a temporary host project. Give it
# a clean source tree so caches, .git and tool node_modules cannot enter that copy,
# and its output cannot recursively copy itself when it is under Intermediate.
$job = Join-Path $pluginRoot "Intermediate/IfcConverterBundle/package-$([Guid]::NewGuid().ToString('N'))"
$inputRoot = Join-Path $job 'Input/FragmentsUnreal'
New-Item -ItemType Directory -Path $inputRoot -Force | Out-Null
foreach ($directory in @('Source','Content','Resources','ThirdParty','Config')) {
    Copy-Item -LiteralPath (Join-Path $pluginRoot $directory) -Destination $inputRoot -Recurse
}
foreach ($file in @('FragmentsUnreal.uplugin','LICENSE','NOTICE','README.md','CHANGELOG.md')) {
    Copy-Item -LiteralPath (Join-Path $pluginRoot $file) -Destination $inputRoot
}
$inputBundleParent = Join-Path $inputRoot 'Binaries/ThirdParty/IfcConverter'
$fixtureDirectory = Join-Path $inputRoot 'Tools/IfcConverter/test/fixtures'
New-Item -ItemType Directory -Path $fixtureDirectory -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'test/fixtures/wall.ifc') -Destination $fixtureDirectory
New-Item -ItemType Directory -Path $inputBundleParent -Force | Out-Null
Copy-Item -LiteralPath $bundle -Destination $inputBundleParent -Recurse
$inputPrefix = [IO.Path]::GetFullPath($inputRoot).TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
if ($destination.StartsWith($inputPrefix, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Packaging output must not be inside the staging input tree.'
}
$arguments = @('BuildPlugin', "-Plugin=$(Join-Path $inputRoot 'FragmentsUnreal.uplugin')", "-Package=$destination")
if ($EditorOnly) { $arguments += '-NoTargetPlatforms' } else { $arguments += '-TargetPlatforms=Win64' }
& $uat @arguments
if ($LASTEXITCODE -ne 0) { throw "Unreal BuildPlugin failed (exit $LASTEXITCODE)." }
$packagedExe = Join-Path $destination 'Binaries/ThirdParty/IfcConverter/Native/Win64/FragmentsIfcConverter.exe'
if (-not (Test-Path -LiteralPath $packagedExe -PathType Leaf)) { throw 'Packaged native converter is missing.' }
if ((Get-FileHash -LiteralPath $packagedExe).Hash -ne (Get-FileHash -LiteralPath (Join-Path $bundle 'Win64/FragmentsIfcConverter.exe')).Hash) { throw 'Packaged native converter hash mismatch.' }
Write-Host "Verified packaged plugin: $destination"
