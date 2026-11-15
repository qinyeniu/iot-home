$ErrorActionPreference = "Stop"

$testRoot = Split-Path -Parent $PSScriptRoot
$buildRoot = Join-Path $testRoot "build-host"
New-Item -ItemType Directory -Force -Path $buildRoot | Out-Null

cmake -G Ninja -S $PSScriptRoot -B $buildRoot
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

cmake --build $buildRoot
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

ctest --test-dir $buildRoot --output-on-failure
exit $LASTEXITCODE
