param(
    [string]$BuildDir = "build/provisioning-host-tests"
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).Path
Set-Location -LiteralPath $repoRoot

$outputDir = Join-Path $repoRoot $BuildDir
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null

$ccFlags = @(
    "-std=c11",
    "-Wall",
    "-Wextra",
    "-Werror",
    "-fanalyzer",
    "-DNDEBUG"
)

$productInc = "firmware/common/iot_product_config/include"
$sessionInc = "firmware/common/iot_provisioning_session/include"
$httpInc = "firmware/common/iot_provisioning_http/include"
$commandInc = "firmware/common/iot_provisioning_command/include"
$ownerInc = "firmware/common/iot_provisioning_wifi_owner/include"
$runtimeInc = "firmware/gateway/components/iot_provisioning_runtime/include"
$runtimeTestInc = "firmware/gateway/components/iot_provisioning_runtime/tests/include"

$sessionSrc = "firmware/common/iot_provisioning_session/iot_provisioning_session.c"
$credentialSrc = "firmware/common/iot_product_config/iot_credentials_validation.c"
$uriSrc = "firmware/common/iot_product_config/iot_mqtt_uri_validation.c"
$commandSrc = "firmware/common/iot_provisioning_command/iot_provisioning_command.c"
$ownerSrc = "firmware/common/iot_provisioning_wifi_owner/iot_provisioning_wifi_owner.c"
$cjsonInc = "C:/Espressif/v5.5.4/esp-idf/components/json/cJSON"
$cjsonSrc = "$cjsonInc/cJSON.c"

$baseSources = @($sessionSrc, $credentialSrc, $uriSrc)
$httpSources = @(
    "firmware/common/iot_provisioning_http/iot_provisioning_http.c",
    $cjsonSrc
) + $baseSources

$cases = @(
    @{
        Name = "session"
        Includes = @($sessionInc, $productInc)
        Sources = @($sessionSrc, $credentialSrc, $uriSrc)
        Test = "firmware/common/iot_provisioning_session/tests/test_iot_provisioning_session.c"
        Flags = @()
    },
    @{
        Name = "command"
        Includes = @($commandInc, $sessionInc, $productInc)
        Sources = @($commandSrc) + $baseSources
        Test = "firmware/common/iot_provisioning_command/tests/test_iot_provisioning_command.c"
        Flags = @()
    },
    @{
        Name = "wifi_owner"
        Includes = @($ownerInc, $sessionInc, $productInc)
        Sources = @($ownerSrc) + $baseSources
        Test = "firmware/common/iot_provisioning_wifi_owner/tests/test_iot_provisioning_wifi_owner.c"
        Flags = @()
    },
    @{
        Name = "wifi_event"
        Includes = @(
            "firmware/common/iot_provisioning_wifi_event/include",
            $commandInc,
            $sessionInc,
            $productInc
        )
        Sources = @(
            "firmware/common/iot_provisioning_wifi_event/iot_provisioning_wifi_event.c",
            $commandSrc
        ) + $baseSources
        Test = "firmware/common/iot_provisioning_wifi_event/tests/test_iot_provisioning_wifi_event.c"
        Flags = @()
    },
    @{
        Name = "wifi_phase"
        Includes = @(
            "firmware/common/iot_provisioning_wifi_phase/include",
            $sessionInc,
            $productInc
        )
        Sources = @(
            "firmware/common/iot_provisioning_wifi_phase/iot_provisioning_wifi_phase.c"
        ) + $baseSources
        Test = "firmware/common/iot_provisioning_wifi_phase/tests/test_iot_provisioning_wifi_phase.c"
        Flags = @()
    },
    @{
        Name = "worker"
        Includes = @("firmware/common/iot_provisioning_worker/include")
        Sources = @("firmware/common/iot_provisioning_worker/iot_provisioning_worker.c")
        Test = "firmware/common/iot_provisioning_worker/tests/test_iot_provisioning_worker.c"
        Flags = @()
    },
    @{
        Name = "recovery_quiesce"
        Includes = @("firmware/common/iot_provisioning_recovery_quiesce/include")
        Sources = @(
            "firmware/common/iot_provisioning_recovery_quiesce/iot_provisioning_recovery_quiesce.c"
        )
        Test = "firmware/common/iot_provisioning_recovery_quiesce/tests/test_iot_provisioning_recovery_quiesce.c"
        Flags = @()
    },
    @{
        Name = "http"
        Includes = @($httpInc, $sessionInc, $productInc, $cjsonInc)
        Sources = $httpSources
        Test = "firmware/common/iot_provisioning_http/tests/test_iot_provisioning_http.c"
        Flags = @()
    },
    @{
        Name = "routes"
        Includes = @($httpInc, $sessionInc, $productInc, $cjsonInc)
        Sources = $httpSources
        Test = "firmware/gateway/components/iot_provisioning_runtime/tests/test_provisioning_routes.c"
        Flags = @()
    },
    @{
        Name = "runtime"
        Includes = @($runtimeInc, $runtimeTestInc)
        Sources = @(
            "firmware/gateway/components/iot_provisioning_runtime/iot_provisioning_runtime.c"
        )
        Test = "firmware/gateway/components/iot_provisioning_runtime/tests/test_iot_provisioning_runtime.c"
        Flags = @("-DIOT_PROVISIONING_RUNTIME_HOST_TEST")
    },
    @{
        Name = "worker_policy"
        Includes = @($runtimeInc, $commandInc, $ownerInc, $sessionInc, $productInc)
        Sources = @(
            "firmware/gateway/components/iot_provisioning_runtime/iot_provisioning_runtime_worker_policy.c",
            $commandSrc,
            $ownerSrc
        ) + $baseSources
        Test = "firmware/gateway/components/iot_provisioning_runtime/tests/test_iot_provisioning_worker_policy.c"
        Flags = @()
    },
    @{
        Name = "commit_map"
        Includes = @($runtimeInc, $runtimeTestInc, $sessionInc, $productInc)
        Sources = @(
            "firmware/gateway/components/iot_provisioning_runtime/iot_provisioning_runtime_commit_map.c"
        )
        Test = "firmware/gateway/components/iot_provisioning_runtime/tests/test_iot_provisioning_runtime_commit_map.c"
        Flags = @()
    },
    @{
        Name = "worker_support"
        Includes = @($runtimeTestInc, $runtimeInc, $sessionInc, $httpInc)
        Sources = @(
            "firmware/gateway/components/iot_provisioning_runtime/iot_provisioning_runtime_worker_support.c"
        )
        Test = "firmware/gateway/components/iot_provisioning_runtime/tests/test_iot_provisioning_worker_support.c"
        Flags = @()
    }
)

foreach ($case in $cases) {
    $exe = Join-Path $outputDir ("test_" + $case.Name + ".exe")
    $arguments = @($ccFlags) + $case.Flags
    foreach ($includeDir in $case.Includes) {
        $arguments += "-I$includeDir"
    }
    $arguments += $case.Sources
    $arguments += $case.Test
    $arguments += @("-o", $exe)

    & gcc @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "compile failed: $($case.Name)"
    }
    & $exe
    if ($LASTEXITCODE -ne 0) {
        throw "test failed: $($case.Name)"
    }
    Write-Output "PASS $($case.Name)"
}

& (Join-Path $PSScriptRoot "verify_provisioning_secret_logging.ps1")
Write-Output "PASS secret_logging"

& (Join-Path $PSScriptRoot "verify_mqtt_error_logging.ps1")
Write-Output "PASS mqtt_error_logging"

& (Join-Path $PSScriptRoot "verify_provisioning_acceptance_contract.ps1")
Write-Output "PASS acceptance_script"

& (Join-Path $PSScriptRoot "verify_provisioning_http_fallbacks.ps1")
Write-Output "PASS http_fallbacks"

& (Join-Path $PSScriptRoot "verify_provisioning_post_commit_contract.ps1")
Write-Output "PASS post_commit_script"

& (Join-Path $PSScriptRoot "verify_provisioning_after_wifi_switch_contract.ps1")
Write-Output "PASS wifi_switch_runner"

& (Join-Path $PSScriptRoot "verify_provisioning_status_capture_contract.ps1")
Write-Output "PASS status_capture"

& (Join-Path $PSScriptRoot "verify_provisioning_reprovision_command.ps1")
Write-Output "PASS reprovision_command"

& (Join-Path $PSScriptRoot "verify_provisioning_page_streaming.ps1")
Write-Output "PASS page_streaming"

& (Join-Path $PSScriptRoot "verify_provisioning_captive_portal.ps1")
Write-Output "PASS captive_portal"

& (Join-Path $PSScriptRoot "verify_provisioning_ap_ht20.ps1")
Write-Output "PASS ap_ht20"

& (Join-Path $PSScriptRoot "verify_provisioning_country_code.ps1")
Write-Output "PASS country_code"

& (Join-Path $PSScriptRoot "verify_provisioning_page_recovery.ps1")
Write-Output "PASS page_recovery"
