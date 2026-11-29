$ErrorActionPreference = "Stop"
$componentRoot = Split-Path -Parent $PSScriptRoot
$buildRoot = Join-Path $componentRoot "build-host"
$idfPath = if ($env:IDF_PATH) { $env:IDF_PATH } else { "C:/Espressif/v5.5.4/esp-idf" }
$cjsonDir = Join-Path $idfPath "components/json/cJSON"

New-Item -ItemType Directory -Force -Path $buildRoot | Out-Null
cmake -G Ninja -S (Join-Path $componentRoot "test") -B $buildRoot `
    "-DCJSON_DIR=$cjsonDir"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build $buildRoot
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
ctest --test-dir $buildRoot --output-on-failure
exit $LASTEXITCODE
