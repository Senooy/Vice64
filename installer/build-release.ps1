#Requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Version = '0.9.0',
    [string]$AsiPath = '',
    [string]$OutputRoot = '',
    [string]$ViseBundleDir = '',
    [switch]$SkipBootstrapBuild
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$UTF8_NO_BOM = [System.Text.UTF8Encoding]::new($false)

$InstallerDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$Vice64Dir    = Split-Path -Parent $InstallerDir
$WorkDir      = Split-Path -Parent $Vice64Dir
$RootDir      = Split-Path -Parent $WorkDir

if ([string]::IsNullOrWhiteSpace($OutputRoot)) {
    $OutputRoot = Join-Path $Vice64Dir 'release'
}
if ([string]::IsNullOrWhiteSpace($ViseBundleDir)) {
    $ViseBundleDir = Join-Path $WorkDir 'vise\VISE-Runner-Bundle-0.4.0-windows-x64'
}

$StageName = "Vice64-$Version-VODKA"
$StageDir  = Join-Path $OutputRoot $StageName
$ZipPath   = Join-Path $OutputRoot "$StageName.zip"

function Write-Step {
    param([string]$Msg)
    Write-Host "[*] $Msg" -ForegroundColor Cyan
}

function Write-Ok {
    param([string]$Msg)
    Write-Host "[OK] $Msg" -ForegroundColor Green
}

function Ensure-Dir {
    param([string]$Path)
    if (-not [System.IO.Directory]::Exists($Path)) {
        [void][System.IO.Directory]::CreateDirectory($Path)
    }
}

function Copy-FileChecked {
    param(
        [Parameter(Mandatory = $true)][string]$Src,
        [Parameter(Mandatory = $true)][string]$Dst
    )
    if (-not [System.IO.File]::Exists($Src)) {
        throw "Required source file missing: $Src"
    }
    $parent = [System.IO.Path]::GetDirectoryName($Dst)
    if (-not [string]::IsNullOrWhiteSpace($parent)) {
        Ensure-Dir -Path $parent
    }
    [System.IO.File]::Copy($Src, $Dst, $true)
}

function Get-FileSha256Lower {
    param([Parameter(Mandatory = $true)][string]$Path)
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $fs = [System.IO.File]::OpenRead($Path)
        try {
            $bytes = $sha.ComputeHash($fs)
            return ([System.BitConverter]::ToString($bytes)).Replace('-', '').ToLowerInvariant()
        } finally {
            $fs.Dispose()
        }
    } finally {
        $sha.Dispose()
    }
}

function Find-VcVars64 {
    $vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
    if ([System.IO.File]::Exists($vswhere)) {
        $instPath = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null | Select-Object -First 1)
        if (-not [string]::IsNullOrWhiteSpace($instPath)) {
            $vc = Join-Path $instPath 'VC\Auxiliary\Build\vcvars64.bat'
            if ([System.IO.File]::Exists($vc)) {
                return $vc
            }
        }
    }
    $candidates = @(
        'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat',
        'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat',
        'C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat',
        'C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat',
        'C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
    )
    foreach ($c in $candidates) {
        if ([System.IO.File]::Exists($c)) {
            return $c
        }
    }
    throw 'Could not locate Visual Studio vcvars64.bat to compile vise_bootstrap.cpp.'
}

function Resolve-Vice64Asi {
    param([string]$Explicit)
    if (-not [string]::IsNullOrWhiteSpace($Explicit)) {
        if (-not [System.IO.File]::Exists($Explicit)) {
            throw "Explicit -AsiPath not found: $Explicit"
        }
        return [System.IO.Path]::GetFullPath($Explicit)
    }

    $candidates = @(
        (Join-Path $Vice64Dir 'build\Release\Vice64.asi'),
        (Join-Path $Vice64Dir 'build\Vice64.asi'),
        (Join-Path $Vice64Dir 'Vice64Native.asi'),
        (Join-Path $RootDir   'outputs\Vice64\Vice64.asi')
    )

    $existing = [System.Collections.Generic.List[System.IO.FileInfo]]::new()
    foreach ($p in $candidates) {
        if ([System.IO.File]::Exists($p)) {
            $existing.Add([System.IO.FileInfo]::new($p))
        }
    }

    if ($existing.Count -eq 0) {
        throw "Could not find compiled Vice64.asi in any expected location. Pass -AsiPath '<path>'."
    }

    $newest = $existing | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
    return $newest.FullName
}

function Resolve-FirstExisting {
    param([string[]]$Paths, [string]$Label)
    foreach ($p in $Paths) {
        if ([System.IO.File]::Exists($p)) {
            return $p
        }
    }
    throw "Required $Label not found in: $($Paths -join ', ')"
}

# ---------------------------------------------------------------------------
# 1. Compile vise_bootstrap.cpp -> vise_bootstrap.dll
# ---------------------------------------------------------------------------
$BootstrapSrc = Join-Path $Vice64Dir 'vise_bootstrap.cpp'
$BootstrapDll = Join-Path $Vice64Dir 'vise_bootstrap.dll'

if (-not $SkipBootstrapBuild) {
    Write-Step "Compiling vise_bootstrap.cpp -> vise_bootstrap.dll..."
    if (-not [System.IO.File]::Exists($BootstrapSrc)) {
        throw "Missing $BootstrapSrc"
    }
    $vcvars = Find-VcVars64
    $tmpBuild = Join-Path ([System.IO.Path]::GetTempPath()) ("v64_boot_" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
    Ensure-Dir -Path $tmpBuild
    try {
        $objFile = Join-Path $tmpBuild 'vise_bootstrap.obj'
        $cmdLine = "call `"$vcvars`" >nul && cl /nologo /std:c++20 /utf-8 /EHsc /O2 /MT /arch:AVX2 /W4 /LD `"$BootstrapSrc`" /Fo:`"$objFile`" /Fe:`"$BootstrapDll`" /link /IMPLIB:`"$tmpBuild\vise_bootstrap.lib`" /PDB:`"$tmpBuild\vise_bootstrap.pdb`" kernel32.lib"
        & cmd.exe /c $cmdLine
        if ($LASTEXITCODE -ne 0) {
            throw "cl.exe failed while compiling vise_bootstrap.cpp (exit code $LASTEXITCODE)."
        }
    } finally {
        if ([System.IO.Directory]::Exists($tmpBuild)) {
            Remove-Item -LiteralPath $tmpBuild -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
    Write-Ok "Compiled $BootstrapDll"
} else {
    if (-not [System.IO.File]::Exists($BootstrapDll)) {
        throw "-SkipBootstrapBuild specified, but $BootstrapDll does not exist."
    }
    Write-Ok "Using existing $BootstrapDll"
}

# ---------------------------------------------------------------------------
# 2. Resolve All Release Payload Inputs
# ---------------------------------------------------------------------------
$ResolvedAsi = Resolve-Vice64Asi -Explicit $AsiPath
Write-Ok "Using Vice64.asi   : $ResolvedAsi"

$ResolvedSm64 = Resolve-FirstExisting -Label 'sm64.dll' -Paths @(
    (Join-Path $Vice64Dir 'Vice64\sm64.dll'),
    (Join-Path $WorkDir   'sm64\sm64.dll')
)
Write-Ok "Using sm64.dll     : $ResolvedSm64"

$ResolvedTune = Resolve-FirstExisting -Label 'tune.cfg' -Paths @(
    (Join-Path $Vice64Dir 'tune.cfg'),
    (Join-Path $RootDir   'outputs\Vice64\tune.cfg')
)
Write-Ok "Using tune.cfg     : $ResolvedTune"

$ResolvedLibSm64Lic = Resolve-FirstExisting -Label 'LICENSE-libsm64.md' -Paths @(
    (Join-Path $Vice64Dir 'licenses\LICENSE-libsm64.md'),
    (Join-Path $WorkDir   'sm64\LICENSE.md')
)
$ResolvedViseLic = Resolve-FirstExisting -Label 'VISE MIT license' -Paths @(
    (Join-Path $Vice64Dir    'licenses\LICENSE-VISE-MIT.txt'),
    (Join-Path $ViseBundleDir 'licenses\VISE.txt')
)

# ---------------------------------------------------------------------------
# 3. Assemble Clean Staging Folder (NEVER bundle baserom.us.z64!)
# ---------------------------------------------------------------------------
Write-Step "Assembling release folder: $StageDir"
Ensure-Dir -Path $OutputRoot
if ([System.IO.Directory]::Exists($StageDir)) {
    Remove-Item -LiteralPath $StageDir -Recurse -Force
}
Ensure-Dir -Path $StageDir

# Root installer files & README
Copy-FileChecked -Src (Join-Path $InstallerDir 'Install-Vice64.cmd')   -Dst (Join-Path $StageDir 'Install-Vice64.cmd')
Copy-FileChecked -Src (Join-Path $InstallerDir 'Uninstall-Vice64.cmd') -Dst (Join-Path $StageDir 'Uninstall-Vice64.cmd')
Copy-FileChecked -Src (Join-Path $InstallerDir 'README.txt')           -Dst (Join-Path $StageDir 'README.txt')

# Licenses
Copy-FileChecked -Src $ResolvedLibSm64Lic -Dst (Join-Path $StageDir 'licenses\LICENSE-libsm64.md')
Copy-FileChecked -Src $ResolvedViseLic    -Dst (Join-Path $StageDir 'licenses\LICENSE-VISE-MIT.txt')

# Vice64 payload
Copy-FileChecked -Src $BootstrapDll -Dst (Join-Path $StageDir 'payload\vice64\mods\vise_bootstrap.dll')
Copy-FileChecked -Src $ResolvedAsi  -Dst (Join-Path $StageDir 'payload\vice64\plugins\Vice64.asi')
Copy-FileChecked -Src $ResolvedSm64 -Dst (Join-Path $StageDir 'payload\vice64\plugins\Vice64\sm64.dll')
Copy-FileChecked -Src $ResolvedTune -Dst (Join-Path $StageDir 'payload\vice64\plugins\Vice64\tune.cfg')
Copy-FileChecked -Src $ResolvedTune -Dst (Join-Path $StageDir 'payload\vice64\plugins\Vice64\tune.cfg.default')

# Minimal VISE 0.4.0 core payload (for users without VISE pre-installed)
foreach ($rel in @(
    'vise_core.dll',
    'xinput1_4.dll',
    'vise.ini',
    'profiles\1.0.2.1.json',
    'profiles\natives.1.0.2.1.json'
)) {
    Copy-FileChecked -Src (Join-Path $ViseBundleDir $rel) -Dst (Join-Path $StageDir (Join-Path 'payload\vise-core' $rel))
}

# Strict anti-ROM safety check
$forbidden = @(Get-ChildItem -LiteralPath $StageDir -Recurse -File | Where-Object {
    $_.Extension -match '^\.(z64|v64|n64)$' -or $_.Name -match '(?i)baserom'
})
if ($forbidden.Count -gt 0) {
    $names = ($forbidden | ForEach-Object { $_.FullName }) -join ', '
    throw "SAFETY ABORT: ROM file(s) detected in release staging directory: $names"
}
Write-Ok 'Verified release contains zero Nintendo ROM files.'

# ---------------------------------------------------------------------------
# 4. Generate SHA256SUMS.txt
# ---------------------------------------------------------------------------
Write-Step 'Generating SHA256SUMS.txt...'
$allFiles = @(Get-ChildItem -LiteralPath $StageDir -Recurse -File | Where-Object {
    $_.Name -ine 'SHA256SUMS.txt'
} | Sort-Object { $_.FullName.Substring($StageDir.Length).TrimStart('\') })

$sumLines = [System.Collections.Generic.List[string]]::new()
foreach ($f in $allFiles) {
    $relPosix = ($f.FullName.Substring($StageDir.Length).TrimStart('\')) -replace '\\', '/'
    $hash = Get-FileSha256Lower -Path $f.FullName
    $sumLines.Add("$hash  $relPosix")
}
$shaPath = Join-Path $StageDir 'SHA256SUMS.txt'
[System.IO.File]::WriteAllText($shaPath, (($sumLines -join "`n") + "`n"), $UTF8_NO_BOM)
Write-Ok "Wrote SHA256SUMS.txt ($($sumLines.Count) files)"

# ---------------------------------------------------------------------------
# 5. Create Release ZIP Archive
# ---------------------------------------------------------------------------
Write-Step "Creating ZIP archive: $ZipPath"
if ([System.IO.File]::Exists($ZipPath)) {
    [System.IO.File]::Delete($ZipPath)
}
Compress-Archive -LiteralPath $StageDir -DestinationPath $ZipPath -CompressionLevel Optimal -Force

$zipInfo = [System.IO.FileInfo]::new($ZipPath)
$zipSha  = Get-FileSha256Lower -Path $ZipPath

# Also emit direct auto-updater assets in OutputRoot (Vice64.asi, sm64.dll, tune.cfg.default)
# and list all release asset checksums in top-level SHA256SUMS.txt so Vice64's built-in
# WinHTTP/BCrypt auto-updater can verify & stage updates with zero external dependencies.
$directAsi  = Join-Path $OutputRoot 'Vice64.asi'
$directSm64 = Join-Path $OutputRoot 'sm64.dll'
$directTune = Join-Path $OutputRoot 'tune.cfg.default'
Copy-FileChecked -Src $ResolvedAsi  -Dst $directAsi
Copy-FileChecked -Src $ResolvedSm64 -Dst $directSm64
Copy-FileChecked -Src $ResolvedTune -Dst $directTune

$asiSha  = Get-FileSha256Lower -Path $directAsi
$sm64Sha = Get-FileSha256Lower -Path $directSm64
$tuneSha = Get-FileSha256Lower -Path $directTune

$topSums = @(
    "$zipSha  $StageName.zip",
    "$asiSha  Vice64.asi",
    "$sm64Sha  sm64.dll",
    "$tuneSha  tune.cfg.default"
)
$zipShaFile = Join-Path $OutputRoot 'SHA256SUMS.txt'
[System.IO.File]::WriteAllText($zipShaFile, (($topSums -join "`n") + "`n"), $UTF8_NO_BOM)

Write-Host ''
Write-Host '======================================================================' -ForegroundColor Green
Write-Host " Vice64 v$Version Release Package Ready!" -ForegroundColor Green
Write-Host '======================================================================' -ForegroundColor Green
Write-Host " Folder  : $StageDir"
Write-Host (" ZIP     : {0} ({1:N2} MB)" -f $ZipPath, ($zipInfo.Length / 1MB))
Write-Host " ZIP SHA : $zipSha"
Write-Host " ASI SHA : $asiSha"
Write-Host " Checksum: $zipShaFile"
Write-Host ''
