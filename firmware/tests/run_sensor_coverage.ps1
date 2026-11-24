param(
    [double]$MinLine = 90.0,
    [double]$MinBranch = 85.0
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$runRoot = Join-Path $env:TEMP ("iot-home-sensor-cov-" + (Get-Date -Format "yyyyMMdd-HHmmss"))

$components = @(
    @{ Name = "iot_sensor_core";   TestDir = "firmware/common/iot_sensor_core/test";   Source = "firmware/common/iot_sensor_core/iot_sensor_core.c" },
    @{ Name = "iot_sensor_aht21";  TestDir = "firmware/common/iot_sensor_aht21/test";  Source = "firmware/common/iot_sensor_aht21/iot_sensor_aht21.c" },
    @{ Name = "iot_sensor_bh1750"; TestDir = "firmware/common/iot_sensor_bh1750/test"; Source = "firmware/common/iot_sensor_bh1750/iot_sensor_bh1750.c" },
    @{ Name = "iot_sensor_bmp280"; TestDir = "firmware/common/iot_sensor_bmp280/test"; Source = "firmware/common/iot_sensor_bmp280/iot_sensor_bmp280.c" },
    @{ Name = "iot_sensor_mpu6050";TestDir = "firmware/common/iot_sensor_mpu6050/test";Source = "firmware/common/iot_sensor_mpu6050/iot_sensor_mpu6050.c" },
    @{ Name = "iot_sensor_ens160"; TestDir = "firmware/common/iot_sensor_ens160/test"; Source = "firmware/common/iot_sensor_ens160/iot_sensor_ens160.c" },
    @{ Name = "iot_sensor_ld2410c";TestDir = "firmware/common/iot_sensor_ld2410c/test";Source = "firmware/common/iot_sensor_ld2410c/iot_sensor_ld2410c.c" }
)

function Read-GcovJson {
    param([string]$Path)

    $stream = [System.IO.File]::OpenRead($Path)
    try {
        $gzip = New-Object System.IO.Compression.GZipStream(
            $stream, [System.IO.Compression.CompressionMode]::Decompress)
        try {
            $memory = New-Object System.IO.MemoryStream
            $gzip.CopyTo($memory)
            $text = [System.Text.Encoding]::UTF8.GetString($memory.ToArray())
            return ($text | ConvertFrom-Json)
        } finally {
            $gzip.Dispose()
        }
    } finally {
        $stream.Dispose()
    }
}

$failures = 0
$rows = @()

foreach ($component in $components) {
    $name = $component.Name
    $buildDir = Join-Path $runRoot $name
    $testDir = Join-Path $repoRoot $component.TestDir
    $source = Join-Path $repoRoot $component.Source
    $sourceLeaf = Split-Path $source -Leaf
    $baseName = [System.IO.Path]::GetFileNameWithoutExtension($sourceLeaf)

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

    $notes = @(Get-ChildItem $buildDir -Recurse -Filter ($sourceLeaf + ".gcno"))
    if ($notes.Count -eq 0) {
        Write-Host ("{0}: gcov notes not found" -f $name)
        $failures++
        continue
    }

    $lineHits = @{}
    $branchHits = @{}
    $jsonCount = 0
    $mergeFailed = $false
    $noteIndex = 0

    foreach ($note in $notes) {
        $noteIndex++
        $gcovInput = Join-Path $buildDir ("gcov-input-" + $noteIndex)
        New-Item -ItemType Directory -Force -Path $gcovInput | Out-Null
        Copy-Item $note.FullName (Join-Path $gcovInput ($baseName + ".gcno")) -Force

        $dataFile = $note.FullName -replace "\.gcno$", ".gcda"
        if (Test-Path $dataFile) {
            Copy-Item $dataFile (Join-Path $gcovInput ($baseName + ".gcda")) -Force
        }

        Push-Location $gcovInput
        $gcovOutput = & gcov -b -c -j -o . $source 2>&1
        $gcovExit = $LASTEXITCODE
        Pop-Location
        if ($gcovExit -ne 0) {
            Write-Host ("{0}: gcov failed" -f $name)
            $mergeFailed = $true
            break
        }

        $jsonFile = Get-ChildItem $gcovInput -Filter "*.gcov.json.gz" |
            Select-Object -First 1
        if ($null -eq $jsonFile) {
            Write-Host ("{0}: gcov JSON not found" -f $name)
            $mergeFailed = $true
            break
        }

        $gcovData = Read-GcovJson $jsonFile.FullName
        $fileData = $gcovData.files |
            Where-Object { [System.IO.Path]::GetFileName($_.file) -eq $sourceLeaf } |
            Select-Object -First 1
        if ($null -eq $fileData) {
            Write-Host ("{0}: source not present in gcov JSON" -f $name)
            $mergeFailed = $true
            break
        }

        foreach ($line in @($fileData.lines)) {
            $lineKey = [int]$line.line_number
            if (-not $lineHits.ContainsKey($lineKey)) {
                $lineHits[$lineKey] = 0
            }
            if ([int]$line.count -gt $lineHits[$lineKey]) {
                $lineHits[$lineKey] = [int]$line.count
            }

            $branches = @($line.branches)
            for ($branchIndex = 0; $branchIndex -lt $branches.Count; $branchIndex++) {
                $branch = $branches[$branchIndex]
                $branchKey = "{0}|{1}|{2}|{3}|{4}|{5}" -f $lineKey,
                    $branchIndex, $branch.source_block_id,
                    $branch.destination_block_id, $branch.throw,
                    $branch.fallthrough
                if (-not $branchHits.ContainsKey($branchKey)) {
                    $branchHits[$branchKey] = 0
                }
                if ([int]$branch.count -gt $branchHits[$branchKey]) {
                    $branchHits[$branchKey] = [int]$branch.count
                }
            }
        }
        $jsonCount++
    }

    if ($mergeFailed -or $jsonCount -eq 0 -or $lineHits.Count -eq 0) {
        if (-not $mergeFailed) {
            Write-Host ("{0}: no coverage data" -f $name)
        }
        $failures++
        continue
    }

    $lineTotal = $lineHits.Count
    $lineExecuted = @($lineHits.Values | Where-Object { $_ -gt 0 }).Count
    $linePercent = 100.0 * $lineExecuted / $lineTotal

    $branchTotal = $branchHits.Count
    $branchTaken = @($branchHits.Values | Where-Object { $_ -gt 0 }).Count
    $branchPercent = if ($branchTotal -gt 0) {
        100.0 * $branchTaken / $branchTotal
    } else {
        100.0
    }

    $pass = $linePercent -ge $MinLine -and $branchPercent -ge $MinBranch
    if (-not $pass) {
        $failures++
    }

    $rows += [pscustomobject]@{
        Module = $name
        Line = "{0:N2}% ({1})" -f $linePercent, $lineTotal
        Branch = "{0:N2}% ({1})" -f $branchPercent, $branchTotal
        Result = if ($pass) { "PASS" } else { "FAIL" }
    }
}

$rows | Format-Table -AutoSize

if ($failures -ne 0) {
    Write-Host ("PRODUCTION SENSOR COVERAGE GATE FAILED: {0} module(s)" -f $failures)
    exit 1
}

Write-Host ("ALL PRODUCTION SENSOR COVERAGE GATES PASSED (line >= {0}%, branch >= {1}%)" -f
    $MinLine, $MinBranch)
exit 0
