param(
    [Parameter(Mandatory)][string]$VcpkgRoot,
    [Parameter(Mandatory)][string]$PackageDirectory,
    [Parameter(Mandatory)][string]$SourceArchive
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$VcpkgRoot = (Resolve-Path -LiteralPath $VcpkgRoot).Path
$triplet = 'x64-windows-static-release'
$install = Join-Path $VcpkgRoot "installed/$triplet"
$licenses = (New-Item -ItemType Directory -Path "$PackageDirectory/FFmpeg-Licenses" -Force).FullName
$ffmpeg = Join-Path $install 'tools/ffmpeg/ffmpeg.exe'

$encoders = & $ffmpeg -hide_banner -encoders | Out-String
foreach ($encoder in @('libx264', 'libaom-av1', 'libsvtav1', 'libopus', 'aac', 'h264_nvenc')) {
    if ($encoders -notmatch "\b$encoder\b") { throw "The FFmpeg build lacks $encoder." }
}
$filters = & $ffmpeg -hide_banner -filters | Out-String
$devices = & $ffmpeg -hide_banner -devices | Out-String
if ($filters -notmatch '\bddagrab\b' -or $devices -notmatch '\bgdigrab\b') {
    throw 'The FFmpeg build lacks Windows screen capture support.'
}

$archive = [System.IO.Path]::GetFullPath($SourceArchive)
$archiveParent = (Split-Path -Parent $archive)
$sources = (New-Item -ItemType Directory -Path (Join-Path $archiveParent ('ffmpeg-sources-' + [Guid]::NewGuid()))).FullName
try {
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

ClipCam links these FFmpeg libraries. The build uses microsoft/vcpkg at commit $revision.
With Git, Visual Studio 2022 C++ tools, and the Windows SDK installed, run:

    .\build.ps1 -VcpkgRoot out/ffmpeg-vcpkg
    .\package.ps1 -VcpkgRoot out/ffmpeg-vcpkg -PackageDirectory out/package -SourceArchive out/sources.zip

The component folders contain the code used by the build and the vcpkg port recipes.
"@ | Set-Content -LiteralPath "$sources/README.txt"
    Copy-Item -LiteralPath $PSCommandPath, "$PSScriptRoot/build.ps1", "$PSScriptRoot/$triplet.cmake" -Destination $sources
    tar.exe -acf $archive -C $sources .
    if ($LASTEXITCODE) { throw 'Could not archive the FFmpeg sources.' }
} finally {
    $resolved = (Resolve-Path -LiteralPath $sources).Path
    if ((Split-Path -Parent $resolved) -eq $archiveParent) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
