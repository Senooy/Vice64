@echo off
setlocal EnableExtensions DisableDelayedExpansion
chcp 65001 >nul 2>&1
title Vice64 0.9.0 - Desinstallateur 1-Click
set "V64_INSTALLER=%~dp0Install-Vice64.cmd"
if not exist "%V64_INSTALLER%" (
    echo.
    echo [ERREUR] Install-Vice64.cmd est introuvable dans :
    echo          %~dp0
    echo          Extrayez toute l'archive ZIP avant de lancer Uninstall-Vice64.cmd.
    echo.
    pause
    exit /b 2
)
call "%V64_INSTALLER%" /uninstall %*
exit /b %ERRORLEVEL%
