@echo off
setlocal
pwsh -NoProfile -ExecutionPolicy Bypass -File "%~dp0run_provisioning_after_wifi_switch.ps1" %*
set "EXIT_CODE=%ERRORLEVEL%"
echo.
echo Exit code: %EXIT_CODE%
pause
exit /b %EXIT_CODE%
