$ErrorActionPreference = "Stop"

$componentRoot = Split-Path -Parent $PSScriptRoot
$buildRoot = Join-Path $componentRoot "build-host-ninja"
New-Item -ItemType Directory -Force -Path $buildRoot | Out-Null

cmake -G Ninja -S (Join-Path $componentRoot "test") -B $buildRoot
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

cmake --build $buildRoot
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}

ctest --test-dir $buildRoot --output-on-failure
exit $LASTEXITCODE
