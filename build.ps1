param([switch]$Test)
$ErrorActionPreference = 'Stop'
$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (!$cmake) {
    $finder = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $cmake = & $finder -latest -products '*' -find 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe' | Select-Object -First 1
}
if (!$cmake) { throw 'Install CMake and the Visual Studio C++ desktop tools.' }
& "$PSScriptRoot/tools/ffmpeg/build.ps1"
$build = Join-Path $PSScriptRoot 'build'
& $cmake -S $PSScriptRoot -B $build -G 'Visual Studio 17 2022' -A x64
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& $cmake --build $build --config Release --parallel
if ($LASTEXITCODE) { exit $LASTEXITCODE }
if ($Test) {
    $ctest = Join-Path (Split-Path $cmake) 'ctest.exe'
    & $ctest --test-dir $build -C Release --output-on-failure
    exit $LASTEXITCODE
}
