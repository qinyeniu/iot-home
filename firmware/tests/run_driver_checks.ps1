param(
    [switch]$SkipFirmwareBuild,
    [string]$IdfExport = "C:\Espressif\v5.5.4\esp-idf\export.ps1"
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

function Invoke-Checked {
    param(
        [string]$Name,
        [scriptblock]$Action
    )

    Write-Host ""
    Write-Host "=== $Name ==="
    & $Action
    if ($LASTEXITCODE -ne 0) {
        Write-Host "FAILED: $Name (exit=$LASTEXITCODE)"
        exit $LASTEXITCODE
    }
}

Invoke-Checked "iot_sensor_core host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_sensor_core\test\run_host_test.ps1")
}

Invoke-Checked "iot_i2c_bus host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_i2c_bus\test\run_host_test.ps1")
}

Invoke-Checked "iot_sensor_aht21 host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_sensor_aht21\test\run_host_test.ps1")
}

Invoke-Checked "iot_sensor_bh1750 host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_sensor_bh1750\test\run_host_test.ps1")
}

Invoke-Checked "iot_sensor_bmp280 host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_sensor_bmp280\test\run_host_test.ps1")
}

Invoke-Checked "iot_sensor_mpu6050 host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_sensor_mpu6050\test\run_host_test.ps1")
}

Invoke-Checked "iot_sensor_ens160 host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_sensor_ens160\test\run_host_test.ps1")
}

Invoke-Checked "iot_sensor_ld2410c host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_sensor_ld2410c\test\run_host_test.ps1")
}

Invoke-Checked "production sensor static checks" {
    & (Join-Path $repoRoot "firmware\tests\run_sensor_static_checks.ps1")
}

Invoke-Checked "iot_actuator_core host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_actuator_core\test\run_host_test.ps1")
}

Invoke-Checked "iot_actuator_relay host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_actuator_relay\test\run_host_test.ps1")
}

Invoke-Checked "iot_actuator_buzzer host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_actuator_buzzer\test\run_host_test.ps1")
}

Invoke-Checked "iot_actuator_fan host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_actuator_fan\test\run_host_test.ps1")
}

Invoke-Checked "iot_actuator_servo host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_actuator_servo\test\run_host_test.ps1")
}

Invoke-Checked "iot_actuator_ws2812 host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_actuator_ws2812\test\run_host_test.ps1")
}

Invoke-Checked "iot_nodeb_payload host tests" {
    & (Join-Path $repoRoot "firmware\common\iot_nodeb_payload\test\run_host_test.ps1")
}

Invoke-Checked "iot_rule_engine host tests" {
    & (Join-Path $repoRoot "firmware\gateway\components\iot_rule_engine\tests\run_host_test.ps1")
}

Invoke-Checked "node_control host tests" {
    & (Join-Path $repoRoot "firmware\node_control\tests\host\run_host_tests.ps1")
}

Invoke-Checked "node_control endpoint contract" {
    & (Join-Path $repoRoot "firmware\tests\run_node_control_endpoint_checks.ps1")
}

Invoke-Checked "node_zigbee host tests" {
    & (Join-Path $repoRoot "firmware\node_zigbee\tests\host\run_host_tests.ps1")
}

Invoke-Checked "legacy sensor coverage" {
    & (Join-Path $repoRoot "firmware\tests\run_legacy_sensor_coverage.ps1")
}

Invoke-Checked "production sensor coverage" {
    & (Join-Path $repoRoot "firmware\tests\run_sensor_coverage.ps1")
}

if (-not $SkipFirmwareBuild) {
    if (-not $env:IDF_PATH) {
        if (-not (Test-Path -LiteralPath $IdfExport)) {
            Write-Host "ESP-IDF export script not found: $IdfExport"
            Write-Host "Set IDF_PATH or pass -IdfExport <path>."
            exit 1
        }
        . $IdfExport
    }

    Invoke-Checked "node_zigbee firmware build" {
        Push-Location (Join-Path $repoRoot "firmware\node_zigbee")
        try {
            idf.py build
        } finally {
            Pop-Location
        }
    }

    Invoke-Checked "node_control firmware build" {
        Push-Location (Join-Path $repoRoot "firmware\node_control")
        try {
            idf.py build
        } finally {
            Pop-Location
        }
    }
}

Write-Host ""
Write-Host "ALL DRIVER CHECKS PASSED"
