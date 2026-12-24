# SPDX-License-Identifier: GPL-3.0-or-later
<#
.SYNOPSIS
Builds the libraries of the Wii U core (Boost, OpenSSL, curl, glslang and others) with the pinned vcpkg.
.DESCRIPTION
Run it once before the first native build and again whenever the recipe in bridge/vcpkg changes; the build
says so. It is the only part that needs a network. Everything vcpkg downloads and builds is kept in -WorkDir:
with that folder in place later builds work offline and reuse the finished libraries.
#>
[CmdletBinding()]
param(
    # Short on purpose: Boost and OpenSSL run into the Windows path limit in a longer folder.
    # Default: ecwiiu-build in the root of this drive.
    [string]$WorkDir,
    [string]$AndroidSdk = $env:ANDROID_HOME,
    [int]$Jobs = 3
)
$ErrorActionPreference = 'Stop'
if (-not $WorkDir) { $WorkDir = (Split-Path -Qualifier $PSScriptRoot) + '\ecwiiu-build' }
$vcpkg = Join-Path $WorkDir 'vcpkg'
$vcpkgRevision = '9849e070ad4c3383890fb1c80ae0c54325e2484a'
function Invoke-Checked([scriptblock]$Command, [string]$What) {
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "$What failed with exit code $LASTEXITCODE" }
}
if (-not (Test-Path "$vcpkg\.git")) {
    New-Item -ItemType Directory -Force $vcpkg | Out-Null
    Invoke-Checked { git -C $vcpkg init --quiet } 'vcpkg folder'
    Invoke-Checked { git -C $vcpkg remote add origin https://github.com/microsoft/vcpkg.git } 'vcpkg folder'
}
if ("$(git -C $vcpkg rev-parse --verify --quiet HEAD)" -ne $vcpkgRevision) {
    # The whole history, not one revision: vcpkg looks up older versions of its recipes there.
    Invoke-Checked { git -C $vcpkg fetch --quiet origin $vcpkgRevision } 'vcpkg download'
    Invoke-Checked { git -C $vcpkg -c core.longpaths=true checkout --quiet --force $vcpkgRevision } 'vcpkg checkout'
}
if (-not $AndroidSdk) {
    $properties = Join-Path (Split-Path (Split-Path $PSScriptRoot)) 'local.properties'
    if (Test-Path $properties) {
        $line = Get-Content $properties | Where-Object { $_ -like 'sdk.dir=*' } | Select-Object -First 1
        if ($line) { $AndroidSdk = $line.Substring(8).Replace('\:', ':').Replace('\\', '\') }
    }
}
if (-not $AndroidSdk) { throw 'Set ANDROID_HOME or pass -AndroidSdk' }
$ndk = Join-Path $AndroidSdk 'ndk\29.0.14206865'
if (-not (Test-Path $ndk)) { throw "NDK 29.0.14206865 is missing: $ndk" }

(Get-Process -Id $PID).PriorityClass = 'BelowNormal'
$env:ANDROID_NDK_HOME = $ndk
$env:VCPKG_ROOT = $vcpkg
$env:VCPKG_DISABLE_METRICS = '1'
$env:VCPKG_MAX_CONCURRENCY = "$Jobs"
$env:VCPKG_BINARY_SOURCES = "clear;files,$WorkDir\cache,readwrite"
New-Item -ItemType Directory -Force "$WorkDir\cache", "$WorkDir\dl" | Out-Null
if (-not (Test-Path "$vcpkg\vcpkg.exe")) {
    Invoke-Checked { powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$vcpkg\scripts\bootstrap.ps1" -disableMetrics } 'vcpkg bootstrap'
}
$recipe = Join-Path $PSScriptRoot 'bridge\vcpkg'
Invoke-Checked {
    & "$vcpkg\vcpkg.exe" install --triplet emucored-arm64-android "--x-manifest-root=$recipe" `
        "--overlay-triplets=$recipe\triplets" "--overlay-ports=$recipe\ports" "--x-install-root=$WorkDir\inst" `
        "--x-buildtrees-root=$WorkDir\bt" "--x-packages-root=$WorkDir\pk" "--downloads-root=$WorkDir\dl" --clean-buildtrees-after-build
} 'vcpkg install'

# What the libraries were built from. bridge/Toolchain.cmake refuses libraries of another recipe.
$stamp = @("vcpkg $(git -C $vcpkg rev-parse HEAD)")
$stamp += Get-ChildItem $recipe -Recurse -File | Sort-Object FullName | ForEach-Object {
    $name = $_.FullName.Substring($recipe.Length + 1).Replace('\', '/')
    "$((Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLower()) $name"
}
[IO.File]::WriteAllLines("$WorkDir\inst\emucored-recipe.txt", $stamp)
