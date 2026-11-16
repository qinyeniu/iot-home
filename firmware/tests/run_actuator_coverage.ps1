param(
    [double]$MinLine = 90.0,
    [double]$MinBranch = 85.0
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$runRoot = Join-Path $env:TEMP ("iot-home-actuator-cov-" + (Get-Date -Format "yyyyMMdd-HHmmss"))

$components = @(
    @{ Name = "iot_actuator_core";   TestDir = "firmware/common/iot_actuator_core/test";   Source = "firmware/common/iot_actuator_core/iot_actuator_core.c" },
    @{ Name = "iot_actuator_relay";  TestDir = "firmware/common/iot_actuator_relay/test";  Source = "firmware/common/iot_actuator_relay/iot_actuator_relay.c" },
    @{ Name = "iot_actuator_buzzer"; TestDir = "firmware/common/iot_actuator_buzzer/test"; Source = "firmware/common/iot_actuator_buzzer/iot_actuator_buzzer.c" },
    @{ Name = "iot_actuator_fan";    TestDir = "firmware/common/iot_actuator_fan/test";    Source = "firmware/common/iot_actuator_fan/iot_actuator_fan.c" },
    @{ Name = "iot_actuator_servo";  TestDir = "firmware/common/iot_actuator_servo/test";  Source = "firmware/common/iot_actuator_servo/iot_actuator_servo.c" },
    @{ Name = "iot_actuator_ws2812"; TestDir = "firmware/common/iot_actuator_ws2812/test"; Source = "firmware/common/iot_actuator_ws2812/iot_actuator_ws2812.c" },
    @{ Name = "node_control_command"; TestDir = "firmware/node_control/tests/host";        Source = "firmware/node_control/main/node_control_command.c" }
)

$failures = 0
$rows = @()

foreach ($component in $components) {
    $name = $component.Name
    $buildDir = Join-Path $runRoot $name
    $testDir = Join-Path $repoRoot $component.TestDir
    $source = Join-Path $repoRoot $component.Source
    $sourceLeaf = Split-Path $source -Leaf

    Write-Host ("=== {0} ===" -f $name)
    & cmake -G Ninja -S $testDir -B $buildDir `
        "-DCMAKE_C_FLAGS=--coverage -O0" `
        "-DCMAKE_EXE_LINKER_FLAGS=--coverage" | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host ("{0}: cmake configure failed" -f $name)
        $failures++
        continue
    }

    & cmake --build $buildDir | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host ("{0}: build failed" -f $name)
        $failures++
        continue
    }

    & ctest --test-dir $buildDir --output-on-failure | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host ("{0}: host test failed" -f $name)
        $failures++
        continue
    }

    $notes = Get-ChildItem $buildDir -Recurse -Filter ($sourceLeaf + ".gcno") |
        Select-Object -First 1
    if ($null -eq $notes) {
        Write-Host ("{0}: gcov notes not found" -f $name)
        $failures++
        continue
    }

    # MinGW object files are named "<source>.c.obj"; gcov looks for
    # "<source>.gcno". Copy them to a temp dir without the .c suffix.
    $gcovInput = Join-Path $buildDir "gcov-input"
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
    Write-Host ("ACTUATOR COVERAGE GATE FAILED: {0} module(s)" -f $failures)
    exit 1
}

Write-Host ("ALL ACTUATOR COVERAGE GATES PASSED (line >= {0}%, branch >= {1}%)" -f
    $MinLine, $MinBranch)
exit 0
