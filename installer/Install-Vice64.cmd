@echo off
setlocal EnableExtensions DisableDelayedExpansion
chcp 65001 >nul 2>&1
title Vice64 0.9.0 - 1-Click Installer for VODKA 0.7.7+
set "V64_SCRIPT_PATH=%~f0"
set "V64_BUNDLE_DIR=%~dp0"
set "V64_NONINTERACTIVE=0"
set "V64_ARGC=0"
:argloop
if "%~1"=="" goto argdone
set /a V64_ARGC+=1
set "V64_ARG_%V64_ARGC%=%~1"
if /I "%~1"=="/help" set "V64_NONINTERACTIVE=1"
if /I "%~1"=="--help" set "V64_NONINTERACTIVE=1"
if /I "%~1"=="-h" set "V64_NONINTERACTIVE=1"
if "%~1"=="/?" set "V64_NONINTERACTIVE=1"
if /I "%~1"=="/silent" set "V64_NONINTERACTIVE=1"
if /I "%~1"=="--silent" set "V64_NONINTERACTIVE=1"
if /I "%~1"=="-silent" set "V64_NONINTERACTIVE=1"
if /I "%~1"=="/y" set "V64_NONINTERACTIVE=1"
if /I "%~1"=="-yes" set "V64_NONINTERACTIVE=1"
if /I "%~1"=="--yes" set "V64_NONINTERACTIVE=1"
if /I "%~1"=="-noninteractive" set "V64_NONINTERACTIVE=1"
if /I "%~1"=="-vodkadir" set "V64_NONINTERACTIVE=1"
shift
goto argloop
:argdone
set "PS_EXE=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if not exist "%PS_EXE%" set "PS_EXE=powershell.exe"
rem Clear PSModulePath so Windows PowerShell 5.1 never loads incompatible PowerShell 7 modules.
set "PSModulePath="
"%PS_EXE%" -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; [Console]::OutputEncoding=[System.Text.UTF8Encoding]::new($false); $p=$env:V64_SCRIPT_PATH; $src=[System.IO.File]::ReadAllText($p, [System.Text.Encoding]::UTF8); $m='#__VICE64_'+'PS_START__'; $i=$src.IndexOf($m); if($i -lt 0){throw 'PowerShell payload not found in Install-Vice64.cmd.'}; $code=$src.Substring($i+$m.Length); & ([scriptblock]::Create($code))"
set "V64_EXIT=%ERRORLEVEL%"
if not "%V64_EXIT%"=="0" (
    if "%V64_NONINTERACTIVE%"=="0" (
        echo.
        echo [ERROR] Vice64 installer exited with code %V64_EXIT%.
        pause
    )
)
exit /b %V64_EXIT%
#__VICE64_PS_START__

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# ---------------------------------------------------------------------------
# Constants & Configuration
# ---------------------------------------------------------------------------
$VICE64_VERSION        = '0.9.0'
$MANIFEST_NAME         = '.vice64-install-manifest.json'
$VISE_MANIFEST_NAME    = '.vise-install-manifest.json'
$ROM_FILENAME          = 'baserom.us.z64'
$ROM_EXPECTED_SIZE     = 8388608
$ROM_EXPECTED_SHA256   = '17CE077343C6133F8C9F2D6D6D9A4AB62C8CD2AA57C40AEA1F490B4C8BB21D91'
$UTF8_NO_BOM           = [System.Text.UTF8Encoding]::new($false)

try {
    [Console]::OutputEncoding = $UTF8_NO_BOM
    [Console]::InputEncoding  = $UTF8_NO_BOM
} catch {}

# Resolve bundle directory from %~dp0 so CWD never matters.
$BundleDir = [System.IO.Path]::GetFullPath($env:V64_BUNDLE_DIR).TrimEnd('\')
if ($BundleDir -match '^[A-Za-z]:$') {
    $BundleDir += '\'
}

# Reconstruct CLI arguments passed through the .cmd wrapper.
$CliArgs = [System.Collections.Generic.List[string]]::new()
$rawArgc = 0
if (-not [string]::IsNullOrWhiteSpace($env:V64_ARGC)) {
    [void][int]::TryParse($env:V64_ARGC, [ref]$rawArgc)
}
for ($ai = 1; $ai -le $rawArgc; $ai++) {
    $val = [Environment]::GetEnvironmentVariable("V64_ARG_$ai")
    if ($null -ne $val) {
        $CliArgs.Add($val)
    }
}

# ---------------------------------------------------------------------------
# Fast C# Byteswap Helper for .v64 / .n64 -> .z64 (<10 ms on 8 MB ROM)
# ---------------------------------------------------------------------------
$script:RomHelperLoaded = $false
function Initialize-RomSwapHelper {
    if ($script:RomHelperLoaded) { return $true }
    try {
        if (-not ('Vice64RomSwapHelper' -as [type])) {
            $cs = @"
using System;
public static class Vice64RomSwapHelper {
    public static void Swap16(byte[] data) {
        int len = data.Length & ~1;
        for (int i = 0; i < len; i += 2) {
            byte t = data[i];
            data[i] = data[i + 1];
            data[i + 1] = t;
        }
    }
    public static void Swap32(byte[] data) {
        int len = data.Length & ~3;
        for (int i = 0; i < len; i += 4) {
            byte b0 = data[i];
            byte b1 = data[i + 1];
            data[i]     = data[i + 3];
            data[i + 1] = data[i + 2];
            data[i + 2] = b1;
            data[i + 3] = b0;
        }
    }
}
"@
            Add-Type -TypeDefinition $cs -Language CSharp -ErrorAction Stop
        }
        $script:RomHelperLoaded = $true
        return $true
    } catch {
        return $false
    }
}

# ---------------------------------------------------------------------------
# Console & UI Helpers
# ---------------------------------------------------------------------------
function Test-IsInteractiveConsole {
    try {
        return (-not [Console]::IsInputRedirected) -and (-not [Console]::IsOutputRedirected)
    } catch {
        return $false
    }
}

function Clear-ScreenSafe {
    if (Test-IsInteractiveConsole) {
        try { Clear-Host } catch {}
    }
}

function Read-PromptLine {
    param([string]$PromptText)
    Write-Host -NoNewline $PromptText -ForegroundColor White
    try {
        return [Console]::ReadLine()
    } catch {
        return $null
    }
}

function Wait-ForEnter {
    param([string]$Message = 'Press Enter to continue...')
    if (-not (Test-IsInteractiveConsole)) { return }
    Write-Host ''
    $null = Read-PromptLine "  $Message"
}

function Show-Banner {
    Clear-ScreenSafe
    try { $Host.UI.RawUI.WindowTitle = "Vice64 $VICE64_VERSION - 1-Click Installer for VODKA 0.7.7+" } catch {}
    Write-Host ''
    Write-Host '  ======================================================================' -ForegroundColor Red
    Write-Host '   __      __  _____   _____   ______     __    _  _' -ForegroundColor Yellow
    Write-Host '   \ \    / / |_   _| / ____| |  ____|   / /   | || |' -ForegroundColor Yellow
    Write-Host '    \ \  / /    | |  | |      | |__     / /_   | || |_' -ForegroundColor Yellow
    Write-Host '     \ \/ /     | |  | |      |  __|   |  _ \  |__   _|' -ForegroundColor Yellow
    Write-Host '      \  /     _| |_ | |____  | |____  | (_) |    | |' -ForegroundColor Yellow
    Write-Host '       \/     |_____| \_____| |______|  \___/     |_|' -ForegroundColor Yellow
    Write-Host ''
    Write-Host "      Vice64 v$VICE64_VERSION  -  Super Mario 64 & Peach for GTA VI (VODKA 0.7.7+)" -ForegroundColor White
    Write-Host '         1-Click Installer (no unsigned .exe, safe VISE coexistence)' -ForegroundColor Gray
    Write-Host '  ======================================================================' -ForegroundColor Red
    Write-Host "  Bundle folder: $BundleDir" -ForegroundColor DarkGray
    Write-Host ''
}

function Write-Info {
    param([string]$Text)
    Write-Host "  [*] $Text" -ForegroundColor Cyan
}

function Write-Ok {
    param([string]$Text)
    Write-Host "  [OK] $Text" -ForegroundColor Green
}

function Write-Warn {
    param([string]$Text)
    Write-Host "  [!] $Text" -ForegroundColor Yellow
}

function Write-Err {
    param([string]$Text)
    Write-Host "  [ERROR] $Text" -ForegroundColor Red
}

# ---------------------------------------------------------------------------
# Path, JSON & File Helpers
# ---------------------------------------------------------------------------
function Get-JsonProp {
    param(
        [object]$Obj,
        [string]$Name,
        [object]$Default = $null
    )
    if ($null -eq $Obj) { return $Default }
    $prop = $Obj.PSObject.Properties[$Name]
    if ($null -eq $prop) { return $Default }
    return $prop.Value
}

function Normalize-DirPath {
    param([string]$Path)
    if ([string]::IsNullOrWhiteSpace($Path)) { return '' }
    try {
        $full = [System.IO.Path]::GetFullPath($Path)
        $trimmed = $full.TrimEnd('\')
        if ($trimmed -match '^[A-Za-z]:$') {
            return ($trimmed + '\')
        }
        return $trimmed
    } catch {
        return ''
    }
}

function Ensure-Directory {
    param([Parameter(Mandatory = $true)][string]$DirPath)
    if (-not [System.IO.Directory]::Exists($DirPath)) {
        [void][System.IO.Directory]::CreateDirectory($DirPath)
    }
}

function Copy-FileLiteral {
    param(
        [Parameter(Mandatory = $true)][string]$Source,
        [Parameter(Mandatory = $true)][string]$Destination,
        [bool]$Overwrite = $true
    )
    $parent = [System.IO.Path]::GetDirectoryName($Destination)
    if (-not [string]::IsNullOrWhiteSpace($parent)) {
        Ensure-Directory -DirPath $parent
    }
    [System.IO.File]::Copy($Source, $Destination, $Overwrite)
}

function Sanitize-UserPath {
    param([string]$Raw)
    if ([string]::IsNullOrWhiteSpace($Raw)) { return '' }
    $p = $Raw.Trim()
    if ($p.StartsWith('& ')) {
        $p = $p.Substring(2).Trim()
    }
    while ($p.Length -ge 2 -and (
        ($p.StartsWith('"') -and $p.EndsWith('"')) -or
        ($p.StartsWith("'") -and $p.EndsWith("'"))
    )) {
        $p = $p.Substring(1, $p.Length - 2).Trim()
    }
    return $p.Trim('"', "'").Trim()
}

function Get-BytesSha256Upper {
    param([Parameter(Mandatory = $true)][byte[]]$Bytes)
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $hashBytes = $sha.ComputeHash($Bytes)
        return ([System.BitConverter]::ToString($hashBytes)).Replace('-', '').ToUpperInvariant()
    } finally {
        $sha.Dispose()
    }
}

function Get-FileSha256Upper {
    param([Parameter(Mandatory = $true)][string]$LiteralPath)
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $fs = [System.IO.File]::OpenRead($LiteralPath)
        try {
            $hashBytes = $sha.ComputeHash($fs)
            return ([System.BitConverter]::ToString($hashBytes)).Replace('-', '').ToUpperInvariant()
        } finally {
            $fs.Dispose()
        }
    } finally {
        $sha.Dispose()
    }
}

function Test-LooksLikeTempZip {
    return ($BundleDir -match '\\Temp[0-9A-Za-z_]*_.*\.zip(\\|$)')
}

function Test-PayloadReady {
    $req = @(
        'payload\vice64\plugins\Vice64.asi',
        'payload\vice64\mods\vise_bootstrap.dll',
        'payload\vice64\plugins\Vice64\sm64.dll'
    )
    foreach ($rel in $req) {
        if (-not [System.IO.File]::Exists((Join-Path $BundleDir $rel))) {
            return $false
        }
    }
    return $true
}

function Show-MissingPayloadMessage {
    Write-Err 'Vice64 payload files not found next to Install-Vice64.cmd (missing payload\vice64\plugins\Vice64.asi)!'
    Write-Host ''
    if (Test-LooksLikeTempZip) {
        Write-Host '  You likely ran Install-Vice64.cmd directly from inside the ZIP archive.' -ForegroundColor Yellow
    } else {
        Write-Host '  Did you open Install-Vice64.cmd directly from inside the ZIP,' -ForegroundColor Yellow
        Write-Host '  or move Install-Vice64.cmd without the "payload" folder?' -ForegroundColor Yellow
    }
    Write-Host '  -> Right-click the ZIP -> "Extract All...",' -ForegroundColor Yellow
    Write-Host '     open the extracted folder, then double-click Install-Vice64.cmd.' -ForegroundColor Yellow
}

function Get-PluginsDirFromViseIni {
    param([Parameter(Mandatory = $true)][string]$VodkaDir)
    $defaultDir = 'plugins'
    $iniPath = Join-Path $VodkaDir 'vise.ini'
    if (-not [System.IO.File]::Exists($iniPath)) {
        return $defaultDir
    }
    try {
        $lines = [System.IO.File]::ReadAllLines($iniPath, [System.Text.Encoding]::UTF8)
        foreach ($rawLine in $lines) {
            $line = $rawLine.Trim()
            if ([string]::IsNullOrWhiteSpace($line)) { continue }
            if ($line.StartsWith('#') -or $line.StartsWith(';') -or $line.StartsWith('[')) { continue }
            if ($line -match '^(?i)plugins_dir\s*=\s*(.+)$') {
                $val = $Matches[1].Trim()
                # Strip inline comment if not quoted
                if (-not ($val.StartsWith('"') -or $val.StartsWith("'"))) {
                    $hashIdx = $val.IndexOf('#')
                    if ($hashIdx -ge 0) { $val = $val.Substring(0, $hashIdx).Trim() }
                    $semiIdx = $val.IndexOf(';')
                    if ($semiIdx -ge 0) { $val = $val.Substring(0, $semiIdx).Trim() }
                }
                $val = $val.Trim('"', "'").Trim().TrimEnd('\', '/')
                if (-not [string]::IsNullOrWhiteSpace($val) -and ($val -notmatch '\.\.') -and (-not [System.IO.Path]::IsPathRooted($val))) {
                    return ($val -replace '/', '\')
                }
            }
        }
    } catch {}
    return $defaultDir
}

# ---------------------------------------------------------------------------
# Process & VODKA Folder Detection (Priority Order 1 -> 5)
# ---------------------------------------------------------------------------
function Get-RunningVodkaProcesses {
    $results = [System.Collections.Generic.List[object]]::new()
    try {
        $procs = @(Get-Process -Name 'vodka' -ErrorAction SilentlyContinue)
        foreach ($proc in $procs) {
            $exePath = ''
            try { $exePath = $proc.Path } catch {}
            if ([string]::IsNullOrWhiteSpace($exePath)) {
                try {
                    $cim = Get-CimInstance -ClassName Win32_Process -Filter "ProcessId=$($proc.Id)" -ErrorAction SilentlyContinue
                    if ($null -ne $cim -and -not [string]::IsNullOrWhiteSpace($cim.ExecutablePath)) {
                        $exePath = $cim.ExecutablePath
                    }
                } catch {}
            }
            $results.Add([PSCustomObject]@{
                Name    = 'vodka.exe'
                Pid     = $proc.Id
                ExePath = $exePath
            })
        }
    } catch {}
    return @($results)
}

function Wait-ForVodkaClosed {
    param([bool]$Interactive = $true)
    while ($true) {
        $running = @(Get-RunningVodkaProcesses)
        if ($running.Count -eq 0) {
            return $true
        }
        $info = ($running | ForEach-Object { "$($_.Name) (PID $($_.Pid))" }) -join ', '
        Write-Host ''
        Write-Warn "VODKA is currently running: $info"
        Write-Host '      Please close the game (vodka.exe) before continuing to avoid locked files.' -ForegroundColor Yellow
        if (-not $Interactive) {
            return $false
        }
        $ans = Read-PromptLine '  Press Enter after closing vodka.exe (or type C to cancel): '
        if ($null -eq $ans -or $ans.Trim() -ieq 'c' -or $ans.Trim() -ieq 'cancel') {
            return $false
        }
    }
}

function Find-VodkaCandidates {
    $seen = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    $list = [System.Collections.Generic.List[object]]::new()

    $tryAdd = {
        param([string]$Dir, [string]$Source)
        $norm = Normalize-DirPath $Dir
        if ([string]::IsNullOrWhiteSpace($norm)) { return }
        if (-not [System.IO.Directory]::Exists($norm)) { return }
        if (-not [System.IO.File]::Exists((Join-Path $norm 'vodka.exe'))) { return }
        if ($seen.Add($norm)) {
            $list.Add([PSCustomObject]@{
                DirPath         = $norm
                Source          = $Source
                ViseInstalled   = [System.IO.File]::Exists((Join-Path $norm 'vise_core.dll'))
                Vice64Installed = [System.IO.File]::Exists((Join-Path $norm $MANIFEST_NAME))
            })
        }
    }

    # Priority 1: %APPDATA%\app.skuza.vodka\launcher-config.json -> paths.larpExe parent dir
    if (-not [string]::IsNullOrWhiteSpace($env:APPDATA)) {
        $cfgPath = Join-Path $env:APPDATA 'app.skuza.vodka\launcher-config.json'
        if ([System.IO.File]::Exists($cfgPath)) {
            try {
                $cfgRaw = [System.IO.File]::ReadAllText($cfgPath, [System.Text.Encoding]::UTF8)
                $cfgObj = $cfgRaw | ConvertFrom-Json
                $pathsObj = Get-JsonProp $cfgObj 'paths' $null
                $larpExe = Get-JsonProp $pathsObj 'larpExe' ''
                if (-not [string]::IsNullOrWhiteSpace($larpExe)) {
                    $parentDir = Split-Path -Parent $larpExe
                    & $tryAdd $parentDir 'launcher-config.json'
                }
            } catch {}
        }
    }

    # Priority 2: %LOCALAPPDATA%\VODKA (default VODKA Setup install)
    if (-not [string]::IsNullOrWhiteSpace($env:LOCALAPPDATA)) {
        & $tryAdd (Join-Path $env:LOCALAPPDATA 'VODKA') 'Default VODKA install'
    }

    # Priority 3: Running vodka-launcher.exe path
    try {
        $launchers = @(Get-Process -Name 'vodka-launcher' -ErrorAction SilentlyContinue)
        foreach ($lp in $launchers) {
            $lExe = ''
            try { $lExe = $lp.Path } catch {}
            if ([string]::IsNullOrWhiteSpace($lExe)) {
                try {
                    $cim = Get-CimInstance -ClassName Win32_Process -Filter "ProcessId=$($lp.Id)" -ErrorAction SilentlyContinue
                    if ($null -ne $cim -and -not [string]::IsNullOrWhiteSpace($cim.ExecutablePath)) {
                        $lExe = $cim.ExecutablePath
                    }
                } catch {}
            }
            if (-not [string]::IsNullOrWhiteSpace($lExe)) {
                $lDir = Split-Path -Parent $lExe
                & $tryAdd $lDir 'Running vodka-launcher.exe'
                & $tryAdd (Join-Path $lDir 'app') 'vodka-launcher.exe\app'
            }
        }
    } catch {}

    return @($list)
}

function Show-FolderBrowserDialog {
    param([string]$Description = 'Select your VODKA folder (containing vodka.exe)')
    try {
        Add-Type -AssemblyName System.Windows.Forms -ErrorAction Stop
        $owner = New-Object System.Windows.Forms.Form
        $owner.TopMost = $true
        $owner.StartPosition = [System.Windows.Forms.FormStartPosition]::CenterScreen
        $owner.Opacity = 0
        $owner.ShowInTaskbar = $false

        $dlg = New-Object System.Windows.Forms.FolderBrowserDialog
        $dlg.Description = $Description
        $dlg.ShowNewFolderButton = $false
        try {
            $res = $dlg.ShowDialog($owner)
            if ($res -eq [System.Windows.Forms.DialogResult]::OK -and -not [string]::IsNullOrWhiteSpace($dlg.SelectedPath)) {
                return $dlg.SelectedPath
            }
        } finally {
            $dlg.Dispose()
            $owner.Dispose()
        }
    } catch {
        Write-Warn 'Folder dialog unavailable in this session. Paste or drag-and-drop the folder path.'
    }
    return ''
}

function Show-RomFileDialog {
    try {
        Add-Type -AssemblyName System.Windows.Forms -ErrorAction Stop
        $owner = New-Object System.Windows.Forms.Form
        $owner.TopMost = $true
        $owner.StartPosition = [System.Windows.Forms.FormStartPosition]::CenterScreen
        $owner.Opacity = 0
        $owner.ShowInTaskbar = $false

        $dlg = New-Object System.Windows.Forms.OpenFileDialog
        $dlg.Title = 'Select your Super Mario 64 (US) ROM - .z64 / .v64 / .n64'
        $dlg.Filter = 'Nintendo 64 ROM (*.z64;*.v64;*.n64)|*.z64;*.v64;*.n64|All files (*.*)|*.*'
        $dlg.CheckFileExists = $true
        try {
            $res = $dlg.ShowDialog($owner)
            if ($res -eq [System.Windows.Forms.DialogResult]::OK -and -not [string]::IsNullOrWhiteSpace($dlg.FileName)) {
                return $dlg.FileName
            }
        } finally {
            $dlg.Dispose()
            $owner.Dispose()
        }
    } catch {
        Write-Warn 'File picker unavailable. Paste or drag-and-drop your ROM path.'
    }
    return ''
}

function Resolve-VodkaDirectoryInput {
    param(
        [Parameter(Mandatory = $true)][string]$RawPath,
        [bool]$AllowMissingExeConfirm = $false
    )
    $cleaned = Sanitize-UserPath $RawPath
    if ([string]::IsNullOrWhiteSpace($cleaned)) {
        Write-Err 'Empty path.'
        return ''
    }
    if ([System.IO.File]::Exists($cleaned)) {
        $cleaned = Split-Path -Parent $cleaned
    }
    $norm = Normalize-DirPath $cleaned
    if ([string]::IsNullOrWhiteSpace($norm) -or -not [System.IO.Directory]::Exists($norm)) {
        Write-Err "Folder does not exist: $RawPath"
        return ''
    }

    # Auto-redirect <root> -> <root>\app if vodka.exe is inside app\
    if (-not [System.IO.File]::Exists((Join-Path $norm 'vodka.exe'))) {
        $appSub = Join-Path $norm 'app'
        if ([System.IO.File]::Exists((Join-Path $appSub 'vodka.exe'))) {
            $norm = Normalize-DirPath $appSub
            Write-Info "Detected app\ subfolder -> using $norm"
        }
    }

    if ([System.IO.File]::Exists((Join-Path $norm 'vodka.exe'))) {
        Write-Ok "Verified VODKA folder: $norm"
        return $norm
    }

    if ([System.IO.File]::Exists((Join-Path $norm $MANIFEST_NAME))) {
        Write-Ok "Detected Vice64 installation in: $norm"
        return $norm
    }

    if ($AllowMissingExeConfirm) {
        Write-Warn "vodka.exe was not found in: $norm"
        $ans = Read-PromptLine '  Continue with this folder anyway? [y/N]: '
        if ($null -ne $ans -and $ans.Trim() -match '^[Yy]') {
            return $norm
        }
        return ''
    }

    Write-Warn "vodka.exe not found in '$norm' (continuing via explicit path)."
    return $norm
}

function Select-VodkaFolderInteractive {
    param([string]$Mode = 'install')

    Write-Info 'Auto-detecting your VODKA installation...'
    $candidates = @(Find-VodkaCandidates)

    while ($true) {
        Write-Host ''
        if ($candidates.Count -gt 0) {
            Write-Host '  Detected VODKA folder(s):' -ForegroundColor White
            for ($i = 0; $i -lt $candidates.Count; $i++) {
                $c = $candidates[$i]
                $tags = [System.Collections.Generic.List[string]]::new()
                $tags.Add($c.Source)
                if ($c.ViseInstalled)   { $tags.Add('VISE present') }
                if ($c.Vice64Installed) { $tags.Add('Vice64 installed') }
                $tagStr = "[$($tags -join ' | ')]"
                $col = if ($c.Vice64Installed) { 'Green' } else { 'Cyan' }
                Write-Host ("    [{0}] {1}  " -f ($i + 1), $c.DirPath) -NoNewline -ForegroundColor White
                Write-Host $tagStr -ForegroundColor $col
            }
            Write-Host ''
            Write-Host '  Press Enter to select [1], type a number, [B] to browse,' -ForegroundColor Gray
            Write-Host '  paste/drag a folder path, or type [0] to cancel.' -ForegroundColor Gray
        } else {
            Write-Warn 'No VODKA folder detected automatically.'
            Write-Host ''
            Write-Host '  Type [B] to open the folder browser, paste/drag your VODKA folder,' -ForegroundColor Gray
            Write-Host '  or type [0] to cancel.' -ForegroundColor Gray
        }
        Write-Host ''

        $prompt = if ($candidates.Count -gt 0) { '  VODKA folder [Enter = 1] > ' } else { '  VODKA folder [B = browse] > ' }
        $raw = Read-PromptLine $prompt
        if ($null -eq $raw) { return '' }
        $trimmed = $raw.Trim()

        if ($trimmed -eq '0' -or $trimmed -ieq 'q' -or $trimmed -ieq 'cancel') {
            return ''
        }

        $chosen = ''
        if ([string]::IsNullOrWhiteSpace($trimmed)) {
            if ($candidates.Count -gt 0) {
                $chosen = $candidates[0].DirPath
            } else {
                $chosen = Show-FolderBrowserDialog
                if ([string]::IsNullOrWhiteSpace($chosen)) { continue }
            }
        } elseif ($trimmed -ieq 'b' -or $trimmed -ieq 'browse') {
            $chosen = Show-FolderBrowserDialog
            if ([string]::IsNullOrWhiteSpace($chosen)) { continue }
        } elseif ($trimmed -match '^\d+$') {
            $idx = [int]$trimmed - 1
            if ($idx -ge 0 -and $idx -lt $candidates.Count) {
                $chosen = $candidates[$idx].DirPath
            } else {
                Write-Warn "Invalid choice '$trimmed'. Enter 1..$($candidates.Count) or paste a path."
                continue
            }
        } else {
            $chosen = $trimmed
        }

        $resolved = Resolve-VodkaDirectoryInput -RawPath $chosen -AllowMissingExeConfirm $true
        if (-not [string]::IsNullOrWhiteSpace($resolved)) {
            return $resolved
        }
    }
}

# ---------------------------------------------------------------------------
# Smart SM64 US ROM Validation, Auto-Byteswap & Onboarding
# ---------------------------------------------------------------------------
function Test-InstalledRomValid {
    param([Parameter(Mandatory = $true)][string]$RomDestPath)
    if (-not [System.IO.File]::Exists($RomDestPath)) { return $false }
    try {
        $fi = [System.IO.FileInfo]::new($RomDestPath)
        if ($fi.Length -ne $ROM_EXPECTED_SIZE) { return $false }
        $hash = Get-FileSha256Upper -LiteralPath $RomDestPath
        return ($hash -ceq $ROM_EXPECTED_SHA256)
    } catch {
        return $false
    }
}

function Import-Sm64Rom {
    param(
        [Parameter(Mandatory = $true)][string]$SourcePath,
        [Parameter(Mandatory = $true)][string]$DestPath,
        [switch]$QuietOnMismatch
    )

    $cleaned = Sanitize-UserPath $SourcePath
    if ([string]::IsNullOrWhiteSpace($cleaned) -or -not [System.IO.File]::Exists($cleaned)) {
        if (-not $QuietOnMismatch) {
            Write-Err "ROM file not found: $SourcePath"
        }
        return $false
    }

    $fi = [System.IO.FileInfo]::new($cleaned)
    if ($fi.Length -ne $ROM_EXPECTED_SIZE) {
        if (-not $QuietOnMismatch) {
            Write-Err ("Invalid size: {0:N0} bytes (expected: {1:N0} bytes = 8 MB)." -f $fi.Length, $ROM_EXPECTED_SIZE)
        }
        return $false
    }

    $bytes = [System.IO.File]::ReadAllBytes($cleaned)
    $b0 = $bytes[0]; $b1 = $bytes[1]; $b2 = $bytes[2]; $b3 = $bytes[3]
    $format = ''

    if ($b0 -eq 0x80 -and $b1 -eq 0x37 -and $b2 -eq 0x12 -and $b3 -eq 0x40) {
        $format = '.z64 (native Big-Endian)'
    } elseif ($b0 -eq 0x37 -and $b1 -eq 0x80 -and $b2 -eq 0x40 -and $b3 -eq 0x12) {
        $format = '.v64 (Byte-Swapped -> auto-converting to .z64)'
        Write-Info "Detected $format..."
        if (Initialize-RomSwapHelper) {
            [Vice64RomSwapHelper]::Swap16($bytes)
        } else {
            for ($i = 0; $i -lt $bytes.Length; $i += 2) {
                $t = $bytes[$i]; $bytes[$i] = $bytes[$i + 1]; $bytes[$i + 1] = $t
            }
        }
    } elseif ($b0 -eq 0x40 -and $b1 -eq 0x12 -and $b2 -eq 0x37 -and $b3 -eq 0x80) {
        $format = '.n64 (Little-Endian -> auto-converting to .z64)'
        Write-Info "Detected $format..."
        if (Initialize-RomSwapHelper) {
            [Vice64RomSwapHelper]::Swap32($bytes)
        } else {
            for ($i = 0; $i -lt $bytes.Length; $i += 4) {
                $t0 = $bytes[$i]; $t1 = $bytes[$i + 1]
                $bytes[$i]     = $bytes[$i + 3]
                $bytes[$i + 1] = $bytes[$i + 2]
                $bytes[$i + 2] = $t1
                $bytes[$i + 3] = $t0
            }
        }
    } else {
        if (-not $QuietOnMismatch) {
            $hdrHex = ('{0:X2} {1:X2} {2:X2} {3:X2}' -f $b0, $b1, $b2, $b3)
            Write-Err "Unrecognized N64 header ($hdrHex). Expected: 80 37 12 40 (.z64), 37 80 40 12 (.v64), or 40 12 37 80 (.n64)."
        }
        return $false
    }

    $sha = Get-BytesSha256Upper -Bytes $bytes
    if ($sha -cne $ROM_EXPECTED_SHA256) {
        if (-not $QuietOnMismatch) {
            Write-Err 'This ROM does not match Super Mario 64 (USA).'
            Write-Host "      Computed SHA-256: $sha" -ForegroundColor DarkGray
            Write-Host "      Expected SHA-256: $ROM_EXPECTED_SHA256" -ForegroundColor DarkGray
            Write-Host '      Note: EUR/PAL, JP, Shindou, or ROM hacks are not supported.' -ForegroundColor Yellow
        }
        return $false
    }

    $destFull = [System.IO.Path]::GetFullPath($DestPath)
    $srcFull  = [System.IO.Path]::GetFullPath($cleaned)
    Ensure-Directory -DirPath ([System.IO.Path]::GetDirectoryName($destFull))

    if (-not ($destFull -ieq $srcFull -and $b0 -eq 0x80)) {
        [System.IO.File]::WriteAllBytes($destFull, $bytes)
    }

    Write-Ok "Verified Super Mario 64 (US) ROM ($format) -> $destFull"
    return $true
}

function Invoke-RomOnboarding {
    param(
        [Parameter(Mandatory = $true)][string]$RomDestPath,
        [string]$ExplicitRomPath = '',
        [bool]$Interactive = $true
    )

    Write-Host ''
    Write-Host '  --- ROM Setup: Super Mario 64 (US) ---' -ForegroundColor White

    # 1. Explicit -RomPath CLI argument
    if (-not [string]::IsNullOrWhiteSpace($ExplicitRomPath)) {
        if (Import-Sm64Rom -SourcePath $ExplicitRomPath -DestPath $RomDestPath) {
            return 'installed'
        }
        return 'failed'
    }

    # 2. Already installed & valid
    if (Test-InstalledRomValid -RomDestPath $RomDestPath) {
        Write-Ok "Valid ROM already installed (US SHA-256 OK): $RomDestPath"
        return 'already_ok'
    }

    # 3. Auto-detect a ROM dropped next to Install-Vice64.cmd
    try {
        $adjacentFiles = @(Get-ChildItem -LiteralPath $BundleDir -File -ErrorAction SilentlyContinue | Where-Object {
            $_.Length -eq $ROM_EXPECTED_SIZE -and $_.Extension -match '^\.(z64|v64|n64)$'
        })
        foreach ($cand in $adjacentFiles) {
            Write-Info "Detected ROM next to Install-Vice64.cmd: $($cand.Name)"
            if (Import-Sm64Rom -SourcePath $cand.FullName -DestPath $RomDestPath -QuietOnMismatch) {
                return 'installed'
            } else {
                Write-Warn "Skipped '$($cand.Name)' (not a valid Super Mario 64 US ROM)."
            }
        }
    } catch {}

    if (-not $Interactive) {
        Write-Warn 'Super Mario 64 (US) ROM not provided. Copy your baserom.us.z64 to:'
        Write-Host "      $RomDestPath" -ForegroundColor Yellow
        return 'skipped'
    }

    # 4. Interactive selection (File Picker, drag-and-drop / paste, or skip)
    Write-Host ''
    Write-Host '  Vice64 does not bundle any Nintendo ROM (copyright compliance).' -ForegroundColor Gray
    Write-Host '  Select your own legally obtained copy of Super Mario 64 (US).' -ForegroundColor Gray
    Write-Host '  Accepted formats: .z64, .v64, .n64 (auto-converted to .z64 + SHA-256 verified).' -ForegroundColor Cyan
    Write-Host ''

    while ($true) {
        Write-Host '    [B] Open file picker (recommended)' -ForegroundColor Green
        Write-Host '    [S] Skip for now (copy baserom.us.z64 manually later)' -ForegroundColor Yellow
        Write-Host '    Or drag-and-drop / paste your ROM path below.' -ForegroundColor Gray
        Write-Host ''

        $ans = Read-PromptLine '  SM64 US ROM [B / path / S] > '
        if ($null -eq $ans) { return 'skipped' }
        $t = $ans.Trim()

        if ([string]::IsNullOrWhiteSpace($t) -or $t -ieq 'b' -or $t -ieq 'browse') {
            $picked = Show-RomFileDialog
            if ([string]::IsNullOrWhiteSpace($picked)) {
                Write-Info 'No file selected.'
                continue
            }
            if (Import-Sm64Rom -SourcePath $picked -DestPath $RomDestPath) {
                return 'installed'
            }
            Write-Host ''
            continue
        }

        if ($t -ieq 's' -or $t -ieq 'skip') {
            Write-Warn 'ROM step skipped. Before playing, copy your US ROM here:'
            Write-Host "      $RomDestPath" -ForegroundColor Yellow
            return 'skipped'
        }

        if (Import-Sm64Rom -SourcePath $t -DestPath $RomDestPath) {
            return 'installed'
        }
        Write-Host ''
    }
}

# ---------------------------------------------------------------------------
# Core Install / Upgrade Implementation
# ---------------------------------------------------------------------------
function Invoke-InstallCore {
    param(
        [Parameter(Mandatory = $true)][string]$VodkaDir,
        [string]$ExplicitRomPath = '',
        [bool]$Interactive = $true
    )

    if (-not (Test-PayloadReady)) {
        Show-MissingPayloadMessage
        return 2
    }

    if (-not (Wait-ForVodkaClosed -Interactive $Interactive)) {
        Write-Err 'vodka.exe is still running. Close it and re-run the installer.'
        return 3
    }

    Write-Host ''
    Write-Info "Installing Vice64 v$VICE64_VERSION into: $VodkaDir"

    $vice64Files   = [System.Collections.Generic.List[string]]::new()
    $viseCoreFiles = [System.Collections.Generic.List[string]]::new()
    $viseInstalledByVice64 = $false
    $hasXinputBackup = $false

    try {
        # Check existing Vice64 manifest (for clean upgrades)
        $manifestPath = Join-Path $VodkaDir $MANIFEST_NAME
        $prevManifest = $null
        if ([System.IO.File]::Exists($manifestPath)) {
            try {
                $prevManifest = [System.IO.File]::ReadAllText($manifestPath, [System.Text.Encoding]::UTF8) | ConvertFrom-Json
            } catch {}
        }

        # -------------------------------------------------------------------
        # 1. Safe VISE 0.4.0 Coexistence
        # -------------------------------------------------------------------
        $viseCorePayloadDir = Join-Path $BundleDir 'payload\vise-core'
        $targetViseCore     = Join-Path $VodkaDir 'vise_core.dll'
        $targetXinput       = Join-Path $VodkaDir 'xinput1_4.dll'
        $xinputBak          = Join-Path $VodkaDir 'xinput1_4.dll.pre-vise.bak'
        $targetViseIni      = Join-Path $VodkaDir 'vise.ini'
        $viseManifestExists = [System.IO.File]::Exists((Join-Path $VodkaDir $VISE_MANIFEST_NAME))

        if (-not [System.IO.File]::Exists($targetViseCore)) {
            Write-Info 'VISE not detected -> installing minimal VISE 0.4.0 core...'

            # Backup pre-existing non-VISE xinput1_4.dll once
            $srcXinput = Join-Path $viseCorePayloadDir 'xinput1_4.dll'
            if ([System.IO.File]::Exists($targetXinput) -and -not [System.IO.File]::Exists($xinputBak)) {
                if ([System.IO.File]::Exists($srcXinput)) {
                    $srcHash = Get-FileSha256Upper -LiteralPath $srcXinput
                    $dstHash = Get-FileSha256Upper -LiteralPath $targetXinput
                    if ($srcHash -cne $dstHash) {
                        Copy-FileLiteral -Source $targetXinput -Destination $xinputBak -Overwrite $false
                        Write-Ok 'Backed up existing xinput1_4.dll -> xinput1_4.dll.pre-vise.bak'
                    }
                }
            }

            foreach ($f in @('vise_core.dll', 'xinput1_4.dll')) {
                $src = Join-Path $viseCorePayloadDir $f
                $dst = Join-Path $VodkaDir $f
                if ([System.IO.File]::Exists($src)) {
                    Copy-FileLiteral -Source $src -Destination $dst -Overwrite $true
                    $viseCoreFiles.Add($f)
                    Write-Ok "Installed $f"
                }
            }

            if (-not [System.IO.File]::Exists($targetViseIni)) {
                $srcIni = Join-Path $viseCorePayloadDir 'vise.ini'
                if ([System.IO.File]::Exists($srcIni)) {
                    Copy-FileLiteral -Source $srcIni -Destination $targetViseIni -Overwrite $false
                } else {
                    $defaultIni = "[vise]`ntick_hz = 60`nlog_level = info`nenable_luau_watch = true`n"
                    [System.IO.File]::WriteAllText($targetViseIni, $defaultIni, $UTF8_NO_BOM)
                }
                $viseCoreFiles.Add('vise.ini')
                Write-Ok 'Created vise.ini'
            } else {
                Write-Ok 'Preserved existing vise.ini'
            }

            foreach ($prof in @('profiles\1.0.2.1.json', 'profiles\natives.1.0.2.1.json')) {
                $src = Join-Path $viseCorePayloadDir $prof
                $dst = Join-Path $VodkaDir $prof
                if ([System.IO.File]::Exists($src)) {
                    Copy-FileLiteral -Source $src -Destination $dst -Overwrite $true
                    $viseCoreFiles.Add(($prof -replace '\\', '/'))
                }
            }
            Write-Ok 'Installed GTA VI 1.0.2.1 profiles (profiles\)'
            $viseInstalledByVice64 = $true
        } else {
            Write-Ok 'VISE already present -> kept vise_core.dll, xinput1_4.dll, and vise.ini untouched!'

            # Preserve ownership flag on Vice64 upgrade ONLY if standalone VISE did not take over.
            if ($null -ne $prevManifest -and (-not $viseManifestExists)) {
                $prevOwned = [bool](Get-JsonProp $prevManifest 'vise_installed_by_vice64' $false)
                if ($prevOwned) {
                    $viseInstalledByVice64 = $true
                    $prevCore = Get-JsonProp $prevManifest 'vise_core_files' @()
                    foreach ($cf in @($prevCore)) {
                        if (-not [string]::IsNullOrWhiteSpace($cf)) {
                            $viseCoreFiles.Add(($cf -replace '\\', '/'))
                        }
                    }
                }
            }

            # Copy ONLY missing profile files required by Vice64
            foreach ($prof in @('profiles\1.0.2.1.json', 'profiles\natives.1.0.2.1.json')) {
                $src = Join-Path $viseCorePayloadDir $prof
                $dst = Join-Path $VodkaDir $prof
                if ([System.IO.File]::Exists($src) -and -not [System.IO.File]::Exists($dst)) {
                    Copy-FileLiteral -Source $src -Destination $dst -Overwrite $false
                    if ($viseInstalledByVice64) {
                        $viseCoreFiles.Add(($prof -replace '\\', '/'))
                    }
                    Write-Ok "Added missing profile: $prof"
                }
            }
        }
        $hasXinputBackup = [System.IO.File]::Exists($xinputBak)

        # Parse plugins_dir from vise.ini (default: plugins)
        $pluginsDirRel = Get-PluginsDirFromViseIni -VodkaDir $VodkaDir
        $pluginsDirNormSlash = $pluginsDirRel -replace '\\', '/'
        $pluginsDirAbs = Join-Path $VodkaDir $pluginsDirRel
        Ensure-Directory -DirPath $pluginsDirAbs
        Ensure-Directory -DirPath (Join-Path $pluginsDirAbs 'Vice64')
        Ensure-Directory -DirPath (Join-Path $VodkaDir 'mods')

        # -------------------------------------------------------------------
        # 2. Install Vice64 Payload
        # -------------------------------------------------------------------
        $v64Payload = Join-Path $BundleDir 'payload\vice64'

        # 2a. mods\vise_bootstrap.dll (+ remove legacy mods\vise_bootstrap.asi)
        $srcBoot = Join-Path $v64Payload 'mods\vise_bootstrap.dll'
        $dstBoot = Join-Path $VodkaDir 'mods\vise_bootstrap.dll'
        Copy-FileLiteral -Source $srcBoot -Destination $dstBoot -Overwrite $true
        $vice64Files.Add('mods/vise_bootstrap.dll')
        Write-Ok 'Installed mods\vise_bootstrap.dll'

        $legacyBootAsi = Join-Path $VodkaDir 'mods\vise_bootstrap.asi'
        if ([System.IO.File]::Exists($legacyBootAsi)) {
            try {
                [System.IO.File]::Delete($legacyBootAsi)
                Write-Ok 'Removed legacy mods\vise_bootstrap.asi (prevents duplicate loading in VODKA)'
            } catch {
                Write-Warn "Could not remove legacy mods\vise_bootstrap.asi: $($_.Exception.Message)"
            }
        }

        # 2b. <plugins_dir>\Vice64.asi
        $srcAsi = Join-Path $v64Payload 'plugins\Vice64.asi'
        $dstAsi = Join-Path $pluginsDirAbs 'Vice64.asi'
        Copy-FileLiteral -Source $srcAsi -Destination $dstAsi -Overwrite $true
        $vice64Files.Add("$pluginsDirNormSlash/Vice64.asi")
        Write-Ok "Installed $pluginsDirRel\Vice64.asi"

        # 2c. <plugins_dir>\Vice64\sm64.dll
        $srcSm64 = Join-Path $v64Payload 'plugins\Vice64\sm64.dll'
        $dstSm64 = Join-Path $pluginsDirAbs 'Vice64\sm64.dll'
        Copy-FileLiteral -Source $srcSm64 -Destination $dstSm64 -Overwrite $true
        $vice64Files.Add("$pluginsDirNormSlash/Vice64/sm64.dll")
        Write-Ok "Installed $pluginsDirRel\Vice64\sm64.dll"

        # 2d. tune.cfg (preserve existing!) + tune.cfg.default (always updated)
        $srcTuneDef = Join-Path $v64Payload 'plugins\Vice64\tune.cfg.default'
        $srcTune    = Join-Path $v64Payload 'plugins\Vice64\tune.cfg'
        if (-not [System.IO.File]::Exists($srcTuneDef) -and [System.IO.File]::Exists($srcTune)) {
            $srcTuneDef = $srcTune
        }
        if (-not [System.IO.File]::Exists($srcTune) -and [System.IO.File]::Exists($srcTuneDef)) {
            $srcTune = $srcTuneDef
        }

        $dstTune    = Join-Path $pluginsDirAbs 'Vice64\tune.cfg'
        $dstTuneDef = Join-Path $pluginsDirAbs 'Vice64\tune.cfg.default'

        if ([System.IO.File]::Exists($srcTuneDef)) {
            Copy-FileLiteral -Source $srcTuneDef -Destination $dstTuneDef -Overwrite $true
            $vice64Files.Add("$pluginsDirNormSlash/Vice64/tune.cfg.default")
        }

        $tuneStatus = 'created'
        if ([System.IO.File]::Exists($dstTune)) {
            $tuneStatus = 'existing kept (your personal settings were preserved)'
            Write-Ok "Preserved your existing $pluginsDirRel\Vice64\tune.cfg (reference updated in tune.cfg.default)"
        } elseif ([System.IO.File]::Exists($srcTune)) {
            Copy-FileLiteral -Source $srcTune -Destination $dstTune -Overwrite $false
            Write-Ok "Created $pluginsDirRel\Vice64\tune.cfg (live config)"
        }
        if ([System.IO.File]::Exists($dstTune)) {
            $vice64Files.Add("$pluginsDirNormSlash/Vice64/tune.cfg")
        }

        # -------------------------------------------------------------------
        # 3. Write .vice64-install-manifest.json (UTF-8 no BOM)
        # -------------------------------------------------------------------
        $uniqueV64  = @($vice64Files | Select-Object -Unique | Sort-Object)
        $uniqueCore = @($viseCoreFiles | Select-Object -Unique | Sort-Object)

        $manifestObj = [ordered]@{
            schema                    = 'vice64.installer_manifest.v1'
            version                   = $VICE64_VERSION
            installed_at_utc          = [DateTime]::UtcNow.ToString('o')
            plugins_dir               = $pluginsDirNormSlash
            vise_installed_by_vice64  = $viseInstalledByVice64
            backed_up_existing_xinput = $hasXinputBackup
            installed_files           = $uniqueV64
            vise_core_files           = $uniqueCore
        }
        $manifestJson = ($manifestObj | ConvertTo-Json -Depth 4) + "`n"
        [System.IO.File]::WriteAllText($manifestPath, $manifestJson, $UTF8_NO_BOM)
        Write-Ok "Wrote manifest: $MANIFEST_NAME"

        # -------------------------------------------------------------------
        # 4. Smart SM64 US ROM Onboarding
        # -------------------------------------------------------------------
        $romDestPath = Join-Path $pluginsDirAbs "Vice64\$ROM_FILENAME"
        $romStatus = Invoke-RomOnboarding -RomDestPath $romDestPath -ExplicitRomPath $ExplicitRomPath -Interactive $Interactive
        if ($romStatus -eq 'failed' -and -not $Interactive) {
            return 5
        }

        # -------------------------------------------------------------------
        # 5. Summary Banner
        # -------------------------------------------------------------------
        Write-Host ''
        Write-Host '  ======================================================================' -ForegroundColor Green
        Write-Host "   VICE64 v$VICE64_VERSION INSTALLED SUCCESSFULLY!" -ForegroundColor Green
        Write-Host '  ======================================================================' -ForegroundColor Green
        Write-Host "  VODKA folder  : $VodkaDir" -ForegroundColor White
        Write-Host "  Plugin        : $pluginsDirRel\Vice64.asi" -ForegroundColor White
        Write-Host "  Bootstrap     : mods\vise_bootstrap.dll" -ForegroundColor White
        Write-Host "  Config        : $pluginsDirRel\Vice64\tune.cfg ($tuneStatus)" -ForegroundColor White
        if ($romStatus -eq 'installed' -or $romStatus -eq 'already_ok') {
            Write-Host "  SM64 (US) ROM : [OK] Ready ($pluginsDirRel\Vice64\$ROM_FILENAME)" -ForegroundColor Green
        } else {
            Write-Host "  SM64 (US) ROM : [COPY NEEDED] $romDestPath" -ForegroundColor Yellow
        }
        Write-Host ''
        Write-Host '  How to play:' -ForegroundColor Cyan
        Write-Host '    1. Launch GTA VI normally via the VODKA Launcher (or CLI).' -ForegroundColor Gray
        Write-Host '    2. In-game, press F3 (keyboard) or hold R3 + D-Pad Left (controller)' -ForegroundColor Gray
        Write-Host '       to toggle Mario (Jason) & Princess Peach (Lucia)!' -ForegroundColor Gray
        Write-Host '    3. See README.txt for all controls (including R2 Bowser-Spin) and tune.cfg.' -ForegroundColor Gray
        Write-Host ''
        return 0
    } catch [System.UnauthorizedAccessException] {
        Write-Host ''
        Write-Err "Access denied while writing to '$VodkaDir'."
        Write-Host '      Try right-clicking Install-Vice64.cmd -> "Run as administrator".' -ForegroundColor Yellow
        return 1
    } catch [System.IO.IOException] {
        Write-Host ''
        Write-Err "Copy failed (file locked by vodka.exe?): $($_.Exception.Message)"
        Write-Host '      Close VODKA completely and re-run Install-Vice64.cmd.' -ForegroundColor Yellow
        return 3
    } catch {
        Write-Host ''
        Write-Err "Installation failed: $($_.Exception.Message)"
        return 1
    }
}

# ---------------------------------------------------------------------------
# Core Clean Uninstall Implementation
# ---------------------------------------------------------------------------
function Invoke-UninstallCore {
    param(
        [Parameter(Mandatory = $true)][string]$VodkaDir,
        [bool]$Interactive = $true,
        [bool]$DeleteRomNonInteractive = $false
    )

    if (-not (Wait-ForVodkaClosed -Interactive $Interactive)) {
        Write-Err 'vodka.exe is still running. Close it before uninstalling.'
        return 3
    }

    $manifestPath = Join-Path $VodkaDir $MANIFEST_NAME
    $hasManifest = [System.IO.File]::Exists($manifestPath)
    $pluginsDirRel = Get-PluginsDirFromViseIni -VodkaDir $VodkaDir
    $viseOwnedByVice64 = $false
    $filesToRemove = [System.Collections.Generic.List[string]]::new()
    $viseCoreCandidates = [System.Collections.Generic.List[string]]::new()

    if ($hasManifest) {
        try {
            $mData = [System.IO.File]::ReadAllText($manifestPath, [System.Text.Encoding]::UTF8) | ConvertFrom-Json
            $mPlugins = Get-JsonProp $mData 'plugins_dir' ''
            if (-not [string]::IsNullOrWhiteSpace($mPlugins)) {
                $pluginsDirRel = ($mPlugins -replace '/', '\')
            }
            $viseOwnedByVice64 = [bool](Get-JsonProp $mData 'vise_installed_by_vice64' $false)
            foreach ($f in @(Get-JsonProp $mData 'installed_files' @())) {
                if (-not [string]::IsNullOrWhiteSpace($f)) {
                    $filesToRemove.Add(($f -replace '\\', '/'))
                }
            }
            foreach ($cf in @(Get-JsonProp $mData 'vise_core_files' @())) {
                if (-not [string]::IsNullOrWhiteSpace($cf)) {
                    $viseCoreCandidates.Add(($cf -replace '\\', '/'))
                }
            }
        } catch {
            Write-Warn "Could not read $MANIFEST_NAME; falling back to default Vice64 file list."
        }
    } else {
        # Fallback if manifest was deleted manually: only known Vice64 files (never touch VISE core!)
        $pSlash = $pluginsDirRel -replace '\\', '/'
        foreach ($f in @(
            'mods/vise_bootstrap.dll',
            'mods/vise_bootstrap.asi',
            "$pSlash/Vice64.asi",
            "$pSlash/Vice64/sm64.dll",
            "$pSlash/Vice64/tune.cfg.default"
        )) {
            $filesToRemove.Add($f)
        }
    }

    # Filter to existing, safe relative paths (never .exe, never traversal, never baserom.us.z64 automatically)
    $existingV64 = [System.Collections.Generic.List[string]]::new()
    foreach ($rel in @($filesToRemove | Select-Object -Unique | Sort-Object)) {
        $n = $rel -replace '\\', '/'
        if ($n -match '\.\.' -or [System.IO.Path]::IsPathRooted($n)) { continue }
        if ($n -match '\.exe$') { continue }
        if ($n -match '(?i)baserom\.us\.z64$') { continue }
        $full = Join-Path $VodkaDir ($n -replace '/', '\')
        if ([System.IO.File]::Exists($full)) {
            $existingV64.Add($n)
        }
    }

    $romPath = Join-Path (Join-Path $VodkaDir $pluginsDirRel) "Vice64\$ROM_FILENAME"
    $hasRom  = [System.IO.File]::Exists($romPath)

    if ($existingV64.Count -eq 0 -and -not $hasManifest -and -not $hasRom) {
        Write-Host ''
        Write-Warn "No Vice64 installation found in: $VodkaDir"
        return 4
    }

    # Check if VISE core is eligible for removal:
    # ONLY if vise_installed_by_vice64 == true AND no standalone VISE manifest AND no other .asi plugins!
    $pluginsDirAbs = Join-Path $VodkaDir $pluginsDirRel
    $otherAsi = @()
    if ([System.IO.Directory]::Exists($pluginsDirAbs)) {
        try {
            $otherAsi = @(Get-ChildItem -LiteralPath $pluginsDirAbs -Filter '*.asi' -File -ErrorAction SilentlyContinue | Where-Object {
                $_.Name -ine 'Vice64.asi'
            } | Select-Object -ExpandProperty Name)
        } catch {}
    }

    $hasStandaloneVise = [System.IO.File]::Exists((Join-Path $VodkaDir $VISE_MANIFEST_NAME))
    $canRemoveViseCore = $viseOwnedByVice64 -and (-not $hasStandaloneVise) -and ($otherAsi.Count -eq 0)

    $existingViseCore = [System.Collections.Generic.List[string]]::new()
    if ($canRemoveViseCore) {
        if ($viseCoreCandidates.Count -eq 0) {
            foreach ($df in @('vise_core.dll', 'xinput1_4.dll', 'vise.ini', 'profiles/1.0.2.1.json', 'profiles/natives.1.0.2.1.json')) {
                $viseCoreCandidates.Add($df)
            }
        }
        foreach ($rel in @($viseCoreCandidates | Select-Object -Unique | Sort-Object)) {
            $n = $rel -replace '\\', '/'
            if ($n -match '\.\.' -or [System.IO.Path]::IsPathRooted($n) -or $n -match '\.exe$') { continue }
            $full = Join-Path $VodkaDir ($n -replace '/', '\')
            if ([System.IO.File]::Exists($full)) {
                $existingViseCore.Add($n)
            }
        }
    }

    Write-Host ''
    Write-Host "  Target folder: $VodkaDir" -ForegroundColor White
    Write-Host "  Vice64 files to remove ($($existingV64.Count)):" -ForegroundColor Yellow
    foreach ($rel in $existingV64) {
        Write-Host "    - $rel" -ForegroundColor DarkGray
    }

    if ($canRemoveViseCore -and $existingViseCore.Count -gt 0) {
        Write-Host '  VISE core installed by Vice64 (no other .asi plugins detected) -> will also be removed:' -ForegroundColor Yellow
        foreach ($rel in $existingViseCore) {
            Write-Host "    - $rel" -ForegroundColor DarkGray
        }
    } elseif ($viseOwnedByVice64 -and $otherAsi.Count -gt 0) {
        Write-Info "Keeping VISE core because other .asi plugins are present: $($otherAsi -join ', ')"
    } else {
        Write-Info 'Keeping VISE core intact (installed independently of Vice64).'
    }

    $deleteRom = $DeleteRomNonInteractive
    if ($Interactive) {
        Write-Host ''
        $confirm = Read-PromptLine '  Confirm uninstalling Vice64? [y/N]: '
        if ($null -eq $confirm -or $confirm.Trim() -notmatch '^[Yy]') {
            Write-Info 'Uninstall canceled.'
            return 0
        }
        if ($hasRom) {
            $keepAns = Read-PromptLine "  Keep your $ROM_FILENAME ROM? [Y/n] (Enter = keep): "
            if ($null -ne $keepAns -and $keepAns.Trim() -match '^[Nn]') {
                $deleteRom = $true
            } else {
                $deleteRom = $false
            }
        }
    }

    $removedCount = 0
    try {
        foreach ($rel in $existingV64) {
            $full = Join-Path $VodkaDir ($rel -replace '/', '\')
            if ([System.IO.File]::Exists($full)) {
                [System.IO.File]::Delete($full)
                $removedCount++
            }
        }

        if ($hasRom -and $deleteRom) {
            [System.IO.File]::Delete($romPath)
            $removedCount++
            Write-Ok "Deleted ROM: $pluginsDirRel\Vice64\$ROM_FILENAME"
        } elseif ($hasRom) {
            Write-Ok "Preserved ROM: $pluginsDirRel\Vice64\$ROM_FILENAME"
        }

        if ($canRemoveViseCore) {
            foreach ($rel in $existingViseCore) {
                $full = Join-Path $VodkaDir ($rel -replace '/', '\')
                if ([System.IO.File]::Exists($full)) {
                    [System.IO.File]::Delete($full)
                    $removedCount++
                }
            }
            $xinputBak = Join-Path $VodkaDir 'xinput1_4.dll.pre-vise.bak'
            $targetXinput = Join-Path $VodkaDir 'xinput1_4.dll'
            if ([System.IO.File]::Exists($xinputBak)) {
                if ([System.IO.File]::Exists($targetXinput)) {
                    [System.IO.File]::Delete($targetXinput)
                }
                [System.IO.File]::Move($xinputBak, $targetXinput)
                Write-Ok 'Restored original xinput1_4.dll from xinput1_4.dll.pre-vise.bak'
            }
        }

        if ($hasManifest -and [System.IO.File]::Exists($manifestPath)) {
            [System.IO.File]::Delete($manifestPath)
        }

        # Prune empty directories only (never touch folders with user files)
        $dirsToPrune = @(
            (Join-Path $pluginsDirRel 'Vice64'),
            $pluginsDirRel,
            'mods',
            'profiles'
        )
        foreach ($d in $dirsToPrune) {
            $fullDir = Join-Path $VodkaDir $d
            if ([System.IO.Directory]::Exists($fullDir)) {
                $children = @(Get-ChildItem -LiteralPath $fullDir -Force -ErrorAction SilentlyContinue)
                if ($children.Count -eq 0) {
                    [System.IO.Directory]::Delete($fullDir, $false)
                }
            }
        }

        Write-Host ''
        Write-Host '  ======================================================================' -ForegroundColor Green
        Write-Host "   VICE64 UNINSTALLED CLEANLY! ($removedCount file(s) removed)" -ForegroundColor Green
        Write-Host '  ======================================================================' -ForegroundColor Green
        Write-Host '  vodka.exe, your GTA VI saves, and your other mods were untouched.' -ForegroundColor Gray
        return 0
    } catch {
        Write-Host ''
        Write-Err "Error during uninstall: $($_.Exception.Message)"
        return 1
    }
}

# ---------------------------------------------------------------------------
# CLI Usage & Argument Parsing
# ---------------------------------------------------------------------------
function Show-CliUsage {
    Write-Host "Vice64 v$VICE64_VERSION - Command-line usage (CLI):" -ForegroundColor Cyan
    Write-Host '  Install-Vice64.cmd                                       Interactive 1-Click menu'
    Write-Host '  Install-Vice64.cmd /install [-VodkaDir "<dir>"] [-RomPath "<rom>"] [-Yes]'
    Write-Host '  Install-Vice64.cmd /uninstall [-VodkaDir "<dir>"] [-DeleteRom] [-Yes]'
    Write-Host '  Install-Vice64.cmd /help                                 Show this help'
    Write-Host ''
    Write-Host 'Exit codes: 0=OK, 1=Error, 2=Missing payload, 3=vodka.exe running, 4=Nothing to uninstall, 5=Invalid ROM'
}

$mode = 'menu'
$argVodkaDir = ''
$argRomPath  = ''
$argNonInteractive = $false
$argDeleteRom = $false
$argDragDrop = $false

$i = 0
while ($i -lt $CliArgs.Count) {
    $tok = $CliArgs[$i].Trim()
    $low = $tok.ToLowerInvariant()
    switch -Regex ($low) {
        '^(/|\-\-?)install$' {
            $mode = 'install'
        }
        '^(/|\-\-?)uninstall$' {
            $mode = 'uninstall'
        }
        '^(/(\?|help)|\-\-?help|\-h)$' {
            Show-CliUsage
            exit 0
        }
        '^(/|\-\-?)vodkadir$' {
            if (($i + 1) -lt $CliArgs.Count) {
                $i++
                $argVodkaDir = $CliArgs[$i]
            } else {
                Write-Err 'Missing -VodkaDir value.'
                exit 1
            }
        }
        '^(/|\-\-?)rompath$' {
            if (($i + 1) -lt $CliArgs.Count) {
                $i++
                $argRomPath = $CliArgs[$i]
            } else {
                Write-Err 'Missing -RomPath value.'
                exit 1
            }
        }
        '^(/y|\-\-?yes|/silent|\-\-?silent|\-\-?noninteractive)$' {
            $argNonInteractive = $true
        }
        '^(/|\-\-?)deleterom$' {
            $argDeleteRom = $true
        }
        '^(/|\-\-?)keeprom$' {
            $argDeleteRom = $false
        }
        default {
            if ($tok.StartsWith('/') -or $tok.StartsWith('-')) {
                Write-Err "Unknown argument: $tok"
                Show-CliUsage
                exit 1
            }
            if ([string]::IsNullOrWhiteSpace($argVodkaDir)) {
                $argVodkaDir = $tok
                if ($mode -eq 'menu') {
                    $mode = 'install'
                    $argDragDrop = $true
                }
            }
        }
    }
    $i++
}

# ---------------------------------------------------------------------------
# Entry Point: Direct CLI Modes vs Interactive Menu
# ---------------------------------------------------------------------------
$isConsoleInteractive = Test-IsInteractiveConsole

if ($mode -eq 'install') {
    $runInteractive = $isConsoleInteractive -and (-not $argNonInteractive) -and ([string]::IsNullOrWhiteSpace($argVodkaDir) -or $argDragDrop)
    if ($runInteractive) {
        Show-Banner
        Write-Host '  --- Install / Update Vice64 ---' -ForegroundColor White
        if (-not (Test-PayloadReady)) {
            Show-MissingPayloadMessage
            Wait-ForEnter
            exit 2
        }
        $targetDir = if (-not [string]::IsNullOrWhiteSpace($argVodkaDir)) {
            Resolve-VodkaDirectoryInput -RawPath $argVodkaDir -AllowMissingExeConfirm $true
        } else {
            Select-VodkaFolderInteractive -Mode 'install'
        }
        if ([string]::IsNullOrWhiteSpace($targetDir)) {
            Write-Info 'Installation canceled.'
            Wait-ForEnter
            exit 0
        }
        $code = Invoke-InstallCore -VodkaDir $targetDir -ExplicitRomPath $argRomPath -Interactive $true
        Wait-ForEnter
        exit $code
    } else {
        if (-not (Test-PayloadReady)) {
            Show-MissingPayloadMessage
            exit 2
        }
        $targetDir = ''
        if (-not [string]::IsNullOrWhiteSpace($argVodkaDir)) {
            $targetDir = Resolve-VodkaDirectoryInput -RawPath $argVodkaDir -AllowMissingExeConfirm $false
        } else {
            $autoCands = @(Find-VodkaCandidates)
            if ($autoCands.Count -gt 0) {
                $targetDir = $autoCands[0].DirPath
                Write-Ok "Auto-detected VODKA folder: $targetDir"
            }
        }
        if ([string]::IsNullOrWhiteSpace($targetDir)) {
            Write-Err 'Could not determine VODKA folder. Pass -VodkaDir "<path>".'
            exit 1
        }
        $code = Invoke-InstallCore -VodkaDir $targetDir -ExplicitRomPath $argRomPath -Interactive $false
        exit $code
    }
}

if ($mode -eq 'uninstall') {
    $runInteractive = $isConsoleInteractive -and (-not $argNonInteractive)
    if ($runInteractive) {
        Show-Banner
        Write-Host '  --- Clean Uninstall Vice64 ---' -ForegroundColor White
        $targetDir = ''
        if (-not [string]::IsNullOrWhiteSpace($argVodkaDir)) {
            $targetDir = Resolve-VodkaDirectoryInput -RawPath $argVodkaDir -AllowMissingExeConfirm $true
        } else {
            $targetDir = Select-VodkaFolderInteractive -Mode 'uninstall'
        }
        if ([string]::IsNullOrWhiteSpace($targetDir)) {
            Write-Info 'Uninstall canceled.'
            Wait-ForEnter
            exit 0
        }
        $code = Invoke-UninstallCore -VodkaDir $targetDir -Interactive $true -DeleteRomNonInteractive $argDeleteRom
        Wait-ForEnter
        exit $code
    } else {
        $targetDir = ''
        if (-not [string]::IsNullOrWhiteSpace($argVodkaDir)) {
            $targetDir = Resolve-VodkaDirectoryInput -RawPath $argVodkaDir -AllowMissingExeConfirm $false
        } else {
            $autoCands = @(Find-VodkaCandidates)
            if ($autoCands.Count -gt 0) {
                $targetDir = $autoCands[0].DirPath
            }
        }
        if ([string]::IsNullOrWhiteSpace($targetDir)) {
            Write-Err 'Could not determine VODKA folder. Pass -VodkaDir "<path>".'
            exit 1
        }
        $code = Invoke-UninstallCore -VodkaDir $targetDir -Interactive $false -DeleteRomNonInteractive $argDeleteRom
        exit $code
    }
}

# ---------------------------------------------------------------------------
# Interactive Main Menu Loop (Double-Click Default)
# ---------------------------------------------------------------------------
while ($true) {
    Show-Banner

    if (-not (Test-PayloadReady)) {
        Write-Warn 'payload\vice64 files not found next to Install-Vice64.cmd!'
        Write-Host '      Extract the ENTIRE ZIP archive before choosing [1] Install.' -ForegroundColor Yellow
        Write-Host ''
    }

    Write-Host '  What would you like to do?' -ForegroundColor White
    Write-Host ''
    Write-Host "    [1] Install / Update Vice64 v$VICE64_VERSION  (1-Click VODKA 0.7.7+)" -ForegroundColor Green
    Write-Host '    [2] Configure / Verify SM64 US ROM (.z64 / .v64 / .n64)' -ForegroundColor Cyan
    Write-Host '    [3] Clean Uninstall Vice64 (keeps VODKA, saves & ROM)' -ForegroundColor Yellow
    Write-Host '    [0] Exit' -ForegroundColor DarkGray
    Write-Host ''

    $choice = Read-PromptLine '  Your choice [1-3, 0 to exit]: '
    if ($null -eq $choice) { break }
    $c = $choice.Trim()

    switch ($c) {
        '1' {
            Show-Banner
            Write-Host "  --- Install / Update Vice64 v$VICE64_VERSION ---" -ForegroundColor White
            if (-not (Test-PayloadReady)) {
                Show-MissingPayloadMessage
                Wait-ForEnter
                break
            }
            $dir = Select-VodkaFolderInteractive -Mode 'install'
            if (-not [string]::IsNullOrWhiteSpace($dir)) {
                $null = Invoke-InstallCore -VodkaDir $dir -Interactive $true
            } else {
                Write-Info 'Installation canceled.'
            }
            Wait-ForEnter
        }
        '2' {
            Show-Banner
            Write-Host '  --- Configure / Verify SM64 (US) ROM ---' -ForegroundColor White
            $dir = Select-VodkaFolderInteractive -Mode 'install'
            if (-not [string]::IsNullOrWhiteSpace($dir)) {
                $pRel = Get-PluginsDirFromViseIni -VodkaDir $dir
                $romDst = Join-Path (Join-Path $dir $pRel) "Vice64\$ROM_FILENAME"
                $null = Invoke-RomOnboarding -RomDestPath $romDst -Interactive $true
            } else {
                Write-Info 'Operation canceled.'
            }
            Wait-ForEnter
        }
        '3' {
            Show-Banner
            Write-Host '  --- Clean Uninstall Vice64 ---' -ForegroundColor White
            $dir = Select-VodkaFolderInteractive -Mode 'uninstall'
            if (-not [string]::IsNullOrWhiteSpace($dir)) {
                $null = Invoke-UninstallCore -VodkaDir $dir -Interactive $true
            } else {
                Write-Info 'Uninstall canceled.'
            }
            Wait-ForEnter
        }
        '0' { break }
        'q' { break }
        'Q' { break }
        default {
            Write-Warn "Unknown option '$c'. Enter 1, 2, 3, or 0."
            Start-Sleep -Milliseconds 800
        }
    }

    if ($c -in @('0', 'q', 'Q')) { break }
}
exit 0
