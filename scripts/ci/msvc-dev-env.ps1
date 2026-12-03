<#
  scripts/ci/msvc-dev-env.ps1 — load the MSVC developer environment into later steps
  SPDX-License-Identifier: GPL-3.0-only
  Part of HobbyCAD (ayourk/hobbycad)

  Runs vcvarsall.bat for the Visual Studio instance and toolset that
  select-msvc-toolset.ps1 chose, and hands every variable it added or changed
  to the following steps through GITHUB_ENV. This is the job
  ilammy/msvc-dev-cmd did, done the same way; that action still declares
  Node 20 and is no longer maintained.

  PATH goes through GITHUB_ENV whole, not through GITHUB_PATH: vcvarsall
  appends some directories (Visual Studio's own CMake, Ninja and vcpkg) as
  well as prepending others, and GITHUB_PATH can only prepend, which would
  put Visual Studio's vcpkg and cmake ahead of the ones the build uses.

  VCPKG_ROOT is left alone: vcvarsall points it at Visual Studio's bundled
  vcpkg, while these builds use their own pinned clone.

  Usage:
    msvc-dev-env.ps1 -Arch x64|arm64 -VsPath DIR -Toolset 14.44.35207

  -Arch names the target. On an arm64 machine building for arm64 the build is
  native; on an x64 machine building for arm64 it is a cross build.

  Outside GitHub Actions (no GITHUB_ENV), the variables are printed instead.
#>
param(
    [Parameter(Mandatory = $true)][ValidateSet('x64', 'arm64')][string]$Arch,
    [Parameter(Mandatory = $true)][string]$VsPath,
    [Parameter(Mandatory = $true)][string]$Toolset
)
$ErrorActionPreference = 'Stop'

$vcvars = Join-Path $VsPath 'VC\Auxiliary\Build\vcvarsall.bat'
if (-not (Test-Path $vcvars)) { throw "vcvarsall.bat not found under $VsPath" }

# vcvarsall names a build by host and target; the bare target means native.
$hostArch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'x64' }
$vcArch = if ($hostArch -eq $Arch) { $Arch } else { "${hostArch}_$Arch" }

function Read-Environment([string[]]$Lines) {
    $vars = @{}   # case-insensitive, as Windows variable names are
    foreach ($line in $Lines) {
        $eq = $line.IndexOf('=')
        if ($eq -gt 0) { $vars[$line.Substring(0, $eq)] = $line.Substring($eq + 1) }
    }
    return $vars
}

$before = Read-Environment (& cmd.exe /d /c 'set')
# The check is that vcvarsall produced the compiler asked for, not its exit
# status, which is not reliable. "call" keeps cmd from stripping the quotes.
$output = & cmd.exe /d /c "call `"$vcvars`" $vcArch -vcvars_ver=$Toolset & set"
$after = Read-Environment $output
if (-not $after.ContainsKey('VCToolsVersion')) {
    $output | Select-Object -First 20 | ForEach-Object { Write-Host $_ }
    throw "vcvarsall.bat $vcArch -vcvars_ver=$Toolset did not set up a compiler"
}
if (-not $after['VCToolsVersion'].StartsWith($Toolset)) {
    throw "vcvarsall.bat gave toolset $($after['VCToolsVersion']), not $Toolset"
}

# vcvarsall prepends to these lists without checking what is already there,
# so a directory can appear twice. The first occurrence is the one that
# counts, so dropping the later ones keeps the same lookup order.
function Remove-Duplicate([string]$List) {
    $seen = @{}
    $kept = foreach ($dir in $List.Split(';')) {
        $key = $dir.TrimEnd('\')
        if (-not $dir -or $seen.ContainsKey($key)) { continue }
        $seen[$key] = $true
        $dir
    }
    return ($kept -join ';')
}

$envLines = @()
foreach ($name in ($after.Keys | Sort-Object)) {
    if ($name -eq 'VCPKG_ROOT') { continue }
    if ($before.ContainsKey($name) -and $before[$name] -ceq $after[$name]) { continue }
    $value = $after[$name]
    if (@('PATH', 'INCLUDE', 'LIB', 'LIBPATH') -contains $name) { $value = Remove-Duplicate $value }
    $envLines += "$name=$value"
}

Write-Host "MSVC $($after['VCToolsVersion']) ($vcArch): $($envLines.Count) variables"
if ($env:GITHUB_ENV) {
    [IO.File]::AppendAllText($env:GITHUB_ENV, (($envLines -join "`n") + "`n"))
} else {
    $envLines | ForEach-Object { Write-Host "  $_" }
}
