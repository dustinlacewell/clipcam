param([string]$VcpkgRoot = (Join-Path $PSScriptRoot '../../out/ffmpeg-vcpkg'))

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$revision = '486a3d0c50d99d9a58d1bbe479a846f62d831c6f'
$VcpkgRoot = [System.IO.Path]::GetFullPath($VcpkgRoot)
$env:VCPKG_BINARY_SOURCES = 'clear'

if (!(Test-Path -LiteralPath "$VcpkgRoot/.git")) {
    git init --quiet $VcpkgRoot
    if ($LASTEXITCODE) { throw 'Could not prepare a vcpkg checkout.' }
}

$current = git -C $VcpkgRoot rev-parse --verify --quiet HEAD
if ($current -ne $revision) {
    git -C $VcpkgRoot fetch --depth 1 https://github.com/microsoft/vcpkg.git $revision
    if ($LASTEXITCODE) { throw 'Could not fetch the pinned vcpkg recipes.' }
    git -C $VcpkgRoot checkout --quiet --detach FETCH_HEAD
    if ($LASTEXITCODE) { throw 'Could not check out the pinned vcpkg recipes.' }
}

if (!(Test-Path -LiteralPath "$VcpkgRoot/vcpkg.exe")) {
    & "$VcpkgRoot/bootstrap-vcpkg.bat" -disableMetrics
    if ($LASTEXITCODE) { throw 'Could not set up vcpkg.' }
}

& "$VcpkgRoot/vcpkg.exe" install 'ffmpeg[aom,ffmpeg,ffprobe,gpl,nvcodec,opus,svt-av1,x264]:x64-windows-static-release' `
    --classic --host-triplet=x64-windows "--overlay-triplets=$PSScriptRoot"
if ($LASTEXITCODE) { throw 'Could not build the FFmpeg libraries.' }
