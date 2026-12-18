@echo off
setlocal EnableExtensions DisableDelayedExpansion
chcp 65001 >nul 2>&1
title Vice64 0.9.0 - 1-Click Uninstaller
set "V64_INSTALLER=%~dp0Install-Vice64.cmd"
if not exist "%V64_INSTALLER%" (
    echo.
    echo [ERROR] Install-Vice64.cmd was not found in:
    echo         %~dp0
    echo         Please extract the entire ZIP archive before running Uninstall-Vice64.cmd.
    echo.
    pause
    exit /b 2
)
call "%V64_INSTALLER%" /uninstall %*
exit /b %ERRORLEVEL%
