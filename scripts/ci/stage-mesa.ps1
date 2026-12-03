# =====================================================================
#  scripts/ci/stage-mesa.ps1 — stage Mesa's software OpenGL for Windows x64
# =====================================================================
#  Puts the pinned pal1000/mesa-dist-win llvmpipe build in <Dest>\mesa:
#  opengl32.dll, a copy of it named opengl32sw.dll (the name Qt's software
#  OpenGL mode loads), libgallium_wgl.dll, and the license texts from
#  packaging/windows/mesa. HobbyCAD loads them only when the "Allow software
#  OpenGL rendering" preference is on (see packaging/windows/mesa/README.txt).
#
#  The version, URL, SHA-256 and members come from versions.json
#  ("binaries" / "mesa-dist-win"); nothing here is a second pin.
#
#  Usage:  stage-mesa.ps1 -Dest <bin directory> [-Archive <cached .7z>]
#    -Dest     the directory holding hobbycad.exe; <Dest>\mesa is created
#    -Archive  where the archive is kept: used when present (checked like a
#              fresh download), downloaded to that path when not, so a CI
#              cache or the VM share can hold it; the temp directory when
#              not given
#  Needs 7-Zip (7z.exe) on PATH or in its default install directory.
# =====================================================================
param(
    [Parameter(Mandatory = $true)][string]$Dest,
    [string]$Archive = ""
)
$ErrorActionPreference = "Stop"

$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$pin = (Get-Content -Raw (Join-Path $root "versions.json") | ConvertFrom-Json).binaries."mesa-dist-win"
if (-not $pin) { throw "versions.json has no binaries/mesa-dist-win entry" }

# The archive: the kept one when present, else a download to where it is kept.
if (-not $Archive) {
    $Archive = Join-Path ([IO.Path]::GetTempPath()) ([IO.Path]::GetFileName($pin.url))
}
if (-not (Test-Path $Archive)) {
    $parent = Split-Path -Parent $Archive
    if ($parent) { New-Item -ItemType Directory -Force -Path $parent | Out-Null }
    Write-Host "Downloading Mesa $($pin.version): $($pin.url)"
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    Invoke-WebRequest -Uri $pin.url -OutFile $Archive -UseBasicParsing
}
$hash = (Get-FileHash -Algorithm SHA256 $Archive).Hash.ToLowerInvariant()
if ($hash -ne $pin.sha256) {
    throw "Mesa archive checksum mismatch: $Archive is $hash, versions.json pins $($pin.sha256)"
}
Write-Host "Mesa $($pin.version) archive verified ($hash)"

$sevenZip = (Get-Command 7z.exe -ErrorAction SilentlyContinue).Source
if (-not $sevenZip) { $sevenZip = Join-Path $env:ProgramFiles "7-Zip\7z.exe" }
if (-not (Test-Path $sevenZip)) { throw "7-Zip not found (7z.exe on PATH or in Program Files)" }

$work = Join-Path ([IO.Path]::GetTempPath()) ("hc-mesa-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $work | Out-Null
try {
    # Only the pinned members: the archive also carries Vulkan, OpenCL and
    # video drivers HobbyCAD has no use for.
    & $sevenZip x $Archive "-o$work" -y @($pin.files) | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "7-Zip failed to extract $Archive" }

    $mesa = Join-Path $Dest "mesa"
    New-Item -ItemType Directory -Force -Path $mesa | Out-Null
    foreach ($member in $pin.files) {
        $file = Join-Path $work ($member -replace "/", "\")
        if (-not (Test-Path $file)) { throw "$member missing from $Archive" }
        Copy-Item $file $mesa -Force
    }
    Copy-Item (Join-Path $mesa "opengl32.dll") (Join-Path $mesa "opengl32sw.dll") -Force

    $licenses = Join-Path $root "packaging\windows\mesa"
    Copy-Item (Join-Path $licenses "README.txt") $mesa -Force
    New-Item -ItemType Directory -Force -Path (Join-Path $mesa "licenses") | Out-Null
    Copy-Item (Join-Path $licenses "MESA-LICENSE.rst") (Join-Path $mesa "licenses") -Force
    Copy-Item (Join-Path $licenses "mesa-dist-win-LICENSE.txt") (Join-Path $mesa "licenses") -Force
    Copy-Item (Join-Path $licenses "licenses\*") (Join-Path $mesa "licenses") -Force

    Get-ChildItem -Recurse $mesa | ForEach-Object {
        Write-Host ("  {0,12:N0}  {1}" -f $_.Length, $_.FullName.Substring($Dest.Length).TrimStart("\"))
    }
} finally {
    Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
}
