param(
    [Parameter(Mandatory)][string]$VcpkgRoot,
    [Parameter(Mandatory)][string]$PackageDirectory,
    [Parameter(Mandatory)][string]$SourceArchive
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$VcpkgRoot = (Resolve-Path -LiteralPath $VcpkgRoot).Path
$triplet = 'x64-windows-static-release'
$env:VCPKG_BINARY_SOURCES = 'clear'

& "$VcpkgRoot/bootstrap-vcpkg.bat" -disableMetrics
if ($LASTEXITCODE) { throw 'Could not set up vcpkg.' }
& "$VcpkgRoot/vcpkg.exe" install "ffmpeg[aom,ffmpeg,ffprobe,gpl,nvcodec,opus,svt-av1,x264]:${triplet}" `
    --classic --host-triplet=x64-windows "--overlay-triplets=$PSScriptRoot"
if ($LASTEXITCODE) { throw 'Could not build FFmpeg.' }

$install = Join-Path $VcpkgRoot "installed/$triplet"
$bundle = (New-Item -ItemType Directory -Path "$PackageDirectory/ffmpeg" -Force).FullName
$licenses = (New-Item -ItemType Directory -Path "$bundle/licenses" -Force).FullName
Copy-Item -LiteralPath "$install/tools/ffmpeg/ffmpeg.exe", "$install/tools/ffmpeg/ffprobe.exe" -Destination $bundle

$encoders = & "$bundle/ffmpeg.exe" -hide_banner -encoders | Out-String
foreach ($encoder in @('libx264', 'libaom-av1', 'libsvtav1', 'libopus', 'aac', 'h264_nvenc')) {
    if ($encoders -notmatch "\b$encoder\b") { throw "The FFmpeg build lacks $encoder." }
}
$filters = & "$bundle/ffmpeg.exe" -hide_banner -filters | Out-String
$devices = & "$bundle/ffmpeg.exe" -hide_banner -devices | Out-String
if ($filters -notmatch '\bddagrab\b' -or $devices -notmatch '\bgdigrab\b') {
    throw 'The FFmpeg build lacks Windows screen capture support.'
}
& "$bundle/ffprobe.exe" -version | Select-Object -First 1

$sources = (New-Item -ItemType Directory -Path (Join-Path (Split-Path -Parent $SourceArchive) 'ffmpeg-sources') -Force).FullName
$licensedPorts = Get-ChildItem -LiteralPath "$install/share" -Directory | Where-Object {
    Test-Path -LiteralPath (Join-Path $_.FullName 'copyright') -PathType Leaf
}
foreach ($port in $licensedPorts) {
    $name = $port.Name
    Copy-Item -LiteralPath (Join-Path $port.FullName 'copyright') -Destination "$licenses/$name.txt"
    $portSources = (New-Item -ItemType Directory -Path "$sources/$name" -Force).FullName
    $trees = Get-ChildItem -LiteralPath "$VcpkgRoot/buildtrees/$name/src" -Directory -Filter '*.clean'
    if (!$trees) { throw "Could not find the build sources for $name." }
    foreach ($tree in $trees) {
        Copy-Item -LiteralPath $tree.FullName -Destination "$portSources/$($tree.Name)" -Recurse -Force
    }
    Copy-Item -LiteralPath "$VcpkgRoot/ports/$name" -Destination "$portSources/vcpkg-port" -Recurse -Force
}

$revision = git -C $VcpkgRoot rev-parse HEAD
@"
FFmpeg source files and port recipes for the ClipCam Windows release.

The build uses microsoft/vcpkg at commit $revision.
Clone https://github.com/microsoft/vcpkg.git at that commit.
With Visual Studio 2022 C++ tools and the Windows SDK installed, run:

    .\package.ps1 -VcpkgRoot <vcpkg checkout> -PackageDirectory out/package -SourceArchive out/sources.zip

The component folders contain the code used by the build and the vcpkg port recipes.
"@ | Set-Content -LiteralPath "$sources/README.txt"
Copy-Item -LiteralPath $PSCommandPath, "$PSScriptRoot/$triplet.cmake" -Destination $sources
tar.exe -acf $SourceArchive -C $sources .
