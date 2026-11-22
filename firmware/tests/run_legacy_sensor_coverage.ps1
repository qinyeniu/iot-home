param(
    [double]$MinLine = 90.0,
    [double]$MinBranch = 85.0
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$runRoot = Join-Path $env:TEMP ("iot-home-legacy-sensor-cov-" + (Get-Date -Format "yyyyMMdd-HHmmss"))
$testDir = Join-Path $repoRoot "firmware/node_zigbee/tests/host"
$buildDir = Join-Path $runRoot "build"

$components = @(
    @{ Name = "aht21";   Target = "test_aht21_contract";   Source = "firmware/node_zigbee/components/sensors/aht21.c" },
    @{ Name = "bmp280";  Target = "test_bmp280_contract";  Source = "firmware/node_zigbee/components/sensors/bmp280.c" },
    @{ Name = "ens160";  Target = "test_ens160_contract";  Source = "firmware/node_zigbee/components/sensors/ens160.c" },
    @{ Name = "mpu6050"; Target = "test_mpu6050_contract"; Source = "firmware/node_zigbee/components/sensors/mpu6050.c" }
)

Write-Host "=== node_zigbee coverage build ==="
& cmake -G Ninja -S $testDir -B $buildDir `
    "-DCMAKE_C_FLAGS=--coverage -O0" `
    "-DCMAKE_EXE_LINKER_FLAGS=--coverage" | Out-Null
if ($LASTEXITCODE -ne 0) {
    Write-Host "cmake configure failed"
    exit $LASTEXITCODE
}

& cmake --build $buildDir | Out-Null
if ($LASTEXITCODE -ne 0) {
    Write-Host "coverage build failed"
    exit $LASTEXITCODE
}

& ctest --test-dir $buildDir --output-on-failure | Out-Null
if ($LASTEXITCODE -ne 0) {
    Write-Host "host tests failed"
    exit $LASTEXITCODE
}

$failures = 0
$rows = @()

foreach ($component in $components) {
    $name = $component.Name
    $source = Join-Path $repoRoot $component.Source
    $sourceLeaf = Split-Path $source -Leaf
    $targetDir = Join-Path $buildDir ("CMakeFiles/" + $component.Target + ".dir")

    Write-Host ("=== {0} ===" -f $name)
    $notes = Get-ChildItem $targetDir -Recurse -Filter ($sourceLeaf + ".gcno") |
        Select-Object -First 1
    if ($null -eq $notes) {
        Write-Host ("{0}: gcov notes not found" -f $name)
        $failures++
        continue
    }

    # MinGW object files are named "<source>.c.obj"; gcov looks for
    # "<source>.gcno". Copy them to a temp dir without the .c suffix.
    $gcovInput = Join-Path $buildDir ("gcov-input-" + $name)
    New-Item -ItemType Directory -Force -Path $gcovInput | Out-Null
    $baseName = [System.IO.Path]::GetFileNameWithoutExtension($sourceLeaf)
    Copy-Item $notes.FullName (Join-Path $gcovInput ($baseName + ".gcno")) -Force
    $dataFile = $notes.FullName -replace "\.gcno$", ".gcda"
    if (Test-Path $dataFile) {
        Copy-Item $dataFile (Join-Path $gcovInput ($baseName + ".gcda")) -Force
    }

    Push-Location $buildDir
    $gcovOutput = & gcov -b -c -o $gcovInput $source 2>&1
    Pop-Location
    if ($LASTEXITCODE -ne 0) {
        Write-Host ("{0}: gcov failed" -f $name)
        $failures++
        continue
    }

    $lineMatch = [regex]::Match(($gcovOutput -join "`n"),
        "Lines executed:([0-9.]+)% of ([0-9]+)")
    $branchMatch = [regex]::Match(($gcovOutput -join "`n"),
        "Taken at least once:([0-9.]+)% of ([0-9]+)")
    if (-not $lineMatch.Success -or -not $branchMatch.Success) {
        Write-Host ("{0}: unable to parse gcov summary" -f $name)
        $failures++
        continue
    }

    $linePercent = [double]::Parse($lineMatch.Groups[1].Value,
        [System.Globalization.CultureInfo]::InvariantCulture)
    $lineCount = [int]$lineMatch.Groups[2].Value
    $branchPercent = [double]::Parse($branchMatch.Groups[1].Value,
        [System.Globalization.CultureInfo]::InvariantCulture)
    $branchCount = [int]$branchMatch.Groups[2].Value
    $pass = $linePercent -ge $MinLine -and $branchPercent -ge $MinBranch
    if (-not $pass) {
        $failures++
    }

    $rows += [pscustomobject]@{
        Module = $name
        Line = "{0:N2}% ({1})" -f $linePercent, $lineCount
        Branch = "{0:N2}% ({1})" -f $branchPercent, $branchCount
        Result = if ($pass) { "PASS" } else { "FAIL" }
    }
}

$rows | Format-Table -AutoSize

if ($failures -ne 0) {
    Write-Host ("LEGACY SENSOR COVERAGE GATE FAILED: {0} module(s)" -f $failures)
    exit 1
}

Write-Host ("ALL LEGACY SENSOR COVERAGE GATES PASSED (line >= {0}%, branch >= {1}%)" -f
    $MinLine, $MinBranch)
exit 0
