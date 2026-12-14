#Requires -Version 5.1
<#
.SYNOPSIS
    April CAD Windows orchestration script.

.DESCRIPTION
    Builds the Release target (optional), runs cmake --install as the single
    release staging step, optionally signs CPack's staging files, and invokes
    CPack for ZIP and NSIS64 packages.

    User-facing output is English; comments are Chinese (project convention).
    Idempotent: only the staging directory inside -OutDir is removed.

.PARAMETER BuildDir
    CMake build directory. Default: auto-detect (repo\build or build-*).

.PARAMETER OutDir
    Output directory. Default: <repo>\dist.

.PARAMETER Version
    Package version. Default: project VERSION from CMakeLists.txt.

.PARAMETER Triplet
    vcpkg triplet, used for logging/validation only. Default: x64-windows.

.PARAMETER Arch
    Target architecture: x64 or x86. Default: x64.

.PARAMETER QtDir
    Qt installation prefix (contains bin\windeployqt.exe). Default: auto-detect.

.PARAMETER SkipBuild
    Reuse existing build artifacts instead of running cmake --build.

.PARAMETER Configuration
    CMake configuration. Default: Release.

.PARAMETER Jobs
    Parallel build jobs (0 = CMake default).

.PARAMETER SignThumbprint
    Certificate thumbprint for signtool. Defaults to $env:APR_WIN_SIGN_THUMBPRINT.
    When neither is present, binaries are not signed and a warning is printed.

.PARAMETER MakeInstaller
    Also generate an NSIS installer (requires makensis).

.NOTES
    Signing credentials can come from environment variables so CI never stores
    secrets in the repository:
      APR_WIN_SIGN_THUMBPRINT   certificate thumbprint in the Windows cert store
      APR_WIN_SIGN_PFX          path to a PFX file (alternative to thumbprint)
      APR_WIN_SIGN_PASSWORD     PFX password
      APR_WIN_SIGN_TIMESTAMP    RFC 3161 timestamp URL override
    Missing credentials only produce a warning; packaging continues.

.EXAMPLE
    .\package-windows.ps1 -SkipBuild -OutDir dist

.EXAMPLE
    .\package-windows.ps1 -Version 2.0.0 -Triplet x64-windows -MakeInstaller
#>
[CmdletBinding()]
param(
    [string]$BuildDir,
    [string]$OutDir,
    [string]$Version,
    [string]$Triplet = "x64-windows",
    [ValidateSet("x64", "x86")]
    [string]$Arch = "x64",
    [string]$QtDir,
    [switch]$SkipBuild,
    [ValidateSet("Release", "RelWithDebInfo", "MinSizeRel")]
    [string]$Configuration = "Release",
    [int]$Jobs = 0,
    [string]$SignThumbprint,
    [string]$TimestampUrl = "http://timestamp.digicert.com",
    [switch]$MakeInstaller
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

# 环境变量作为凭据入口，命令行参数优先；仓库内不保存任何密钥。
if (-not $SignThumbprint) { $SignThumbprint = $env:APR_WIN_SIGN_THUMBPRINT }
$SignPfxPath = $env:APR_WIN_SIGN_PFX
$SignPfxPassword = $env:APR_WIN_SIGN_PASSWORD
if ($env:APR_WIN_SIGN_TIMESTAMP) { $TimestampUrl = $env:APR_WIN_SIGN_TIMESTAMP }

# ----------------------------------------------------------------------------
# 静态配置 / 日志
# ----------------------------------------------------------------------------
$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$RepoRoot = (Resolve-Path (Join-Path $ScriptDir "..\..")).Path
$ConfPath = Join-Path $ScriptDir "package.conf"

function Read-PackageConf {
    param([string]$Path)

    if (-not (Test-Path $Path)) {
        throw "Missing shared config: $Path"
    }

    $values = @{}
    foreach ($line in Get-Content -LiteralPath $Path) {
        $trimmed = $line.Trim()
        if ($trimmed -eq "" -or $trimmed.StartsWith("#")) { continue }
        $parts = $trimmed.Split("=", 2)
        if ($parts.Length -eq 2) {
            $values[$parts[0].Trim()] = $parts[1].Trim()
        }
    }
    return $values
}

function Write-Step { param([string]$Message) Write-Host "[STEP] $Message" -ForegroundColor Cyan }
function Write-Info { param([string]$Message) Write-Host "[INFO] $Message" -ForegroundColor Green }
function Write-Warn { param([string]$Message) Write-Host "[WARN] $Message" -ForegroundColor Yellow }
function Stop-Package {
    param([string]$Message)
    Write-Host "[ERROR] $Message" -ForegroundColor Red
    exit 1
}

# Windows PowerShell 5.1 没有 $IsWindows，PowerShell 7+ 才有；PS 5.1 只可能运行在 Windows。
$onWindows = $true
if ($PSVersionTable.PSVersion.Major -ge 6) { $onWindows = $IsWindows }
if (-not $onWindows) { Stop-Package "This script must run on Windows." }

$conf = Read-PackageConf $ConfPath
$AppName = $conf["APP_NAME"]
$ExeName = $conf["EXE_NAME"]
$DefaultVersion = $conf["DEFAULT_VERSION"]
if (-not $AppName -or -not $ExeName) { Stop-Package "APP_NAME/EXE_NAME missing in $ConfPath" }

# ----------------------------------------------------------------------------
# 路径 / 版本
# ----------------------------------------------------------------------------
function Resolve-RepoPath {
    param([string]$Path)
    if ([IO.Path]::IsPathRooted($Path)) { return [IO.Path]::GetFullPath($Path) }
    return [IO.Path]::GetFullPath((Join-Path $RepoRoot $Path))
}

function Find-BuildDir {
    param([string]$Explicit)

    if ($Explicit) {
        $resolved = Resolve-RepoPath $Explicit
        if (-not (Test-Path $resolved)) { Stop-Package "Build directory does not exist: $resolved" }
        return $resolved
    }

    $candidates = @(Join-Path $RepoRoot "build")
    $candidates += @(Get-ChildItem -Path $RepoRoot -Directory -Filter "build-*" -ErrorAction SilentlyContinue |
        ForEach-Object { $_.FullName })

    foreach ($candidate in $candidates) {
        if (Test-Path (Join-Path $candidate "CMakeCache.txt")) { return $candidate }
    }
    Stop-Package "No CMake build directory found. Pass -BuildDir <path>."
}

function Get-RepoVersion {
    $cmakeLists = Join-Path $RepoRoot "CMakeLists.txt"
    if (Test-Path $cmakeLists) {
        $match = Select-String -LiteralPath $cmakeLists -Pattern 'VERSION ([0-9]+\.[0-9]+\.[0-9]+)' |
            Select-Object -First 1
        if ($match) { return $match.Matches[0].Groups[1].Value }
    }
    return $DefaultVersion
}

function Read-CacheValue {
    param([string]$Root, [string]$Key)

    $cache = Join-Path $Root "CMakeCache.txt"
    if (-not (Test-Path $cache)) { return $null }
    $line = Select-String -LiteralPath $cache -Pattern "^$([regex]::Escape($Key)):.*=(.*)$" |
        Select-Object -First 1
    if ($line) { return $line.Matches[0].Groups[1].Value }
    return $null
}

function Resolve-QtDir {
    param([string]$Explicit, [string]$Root)

    if ($Explicit) {
        $resolved = Resolve-RepoPath $Explicit
        if (-not (Test-Path $resolved)) { Stop-Package "Qt directory does not exist: $resolved" }
        return $resolved
    }

    foreach ($candidate in @($env:QT_DIR, $env:QTDIR)) {
        if ($candidate -and (Test-Path $candidate)) { return (Resolve-Path $candidate).Path }
    }

    $fromCache = Read-CacheValue $Root "Qt_INSTALL_DIR"
    if ($fromCache -and (Test-Path $fromCache)) { return $fromCache }

    $roots = @("C:\Qt", "$env:USERPROFILE\Qt")
    foreach ($root in $roots) {
        if (-not (Test-Path $root)) { continue }
        $versions = @(Get-ChildItem -Path $root -Directory -ErrorAction SilentlyContinue |
            Where-Object { $_.Name -match '^6\.' } | Sort-Object Name -Descending)
        foreach ($ver in $versions) {
            $kits = @(Get-ChildItem -Path $ver.FullName -Directory -ErrorAction SilentlyContinue |
                Where-Object { $_.Name -like "*_64" -or $_.Name -like "msvc*" } |
                Sort-Object Name -Descending)
            foreach ($kit in $kits) {
                if (Test-Path (Join-Path $kit.FullName "bin\windeployqt.exe")) {
                    return $kit.FullName
                }
            }
        }
    }

    return $null
}

function Remove-Safe {
    param([string]$Target, [string]$AllowedRoot)

    $fullTarget = [IO.Path]::GetFullPath($Target)
    $fullRoot = [IO.Path]::GetFullPath($AllowedRoot).TrimEnd('\')
    if (-not $fullTarget.StartsWith($fullRoot + "\")) {
        Stop-Package "Refusing to remove path outside output directory: $fullTarget"
    }
    if (Test-Path $fullTarget) { Remove-Item -LiteralPath $fullTarget -Recurse -Force }
}

$BuildRoot = Find-BuildDir $BuildDir
$VersionToUse = if ($Version) { $Version } else { Get-RepoVersion }
$OutRoot = if ($OutDir) { Resolve-RepoPath $OutDir } else { Join-Path $RepoRoot "dist" }
New-Item -ItemType Directory -Path $OutRoot -Force | Out-Null

Write-Info "Repository : $RepoRoot"
Write-Info "Build dir  : $BuildRoot"
Write-Info "Version    : $VersionToUse"
Write-Info "Triplet    : $Triplet"
Write-Info "Arch       : $Arch"

# ----------------------------------------------------------------------------
# 1. 构建
# ----------------------------------------------------------------------------
if ($SkipBuild) {
    Write-Info "Skipping build (-SkipBuild)"
} else {
    $cmake = Get-Command cmake -ErrorAction SilentlyContinue
    if (-not $cmake) { Stop-Package "cmake not found in PATH. Install CMake 4.3+ or use -SkipBuild." }

    Write-Step "Building $Configuration target: $ExeName"
    if (-not (Test-Path (Join-Path $BuildRoot "CMakeCache.txt"))) {
        # 未配置的新目录使用当前 CMake 默认生成器，避免把 VS2022 写死到 VS2026 等环境。
        & cmake -S $RepoRoot -B $BuildRoot -A $Arch `
            "-DCMAKE_BUILD_TYPE=$Configuration"
        if ($LASTEXITCODE -ne 0) { Stop-Package "CMake configure failed." }
    }

    $buildArgs = @("--build", $BuildRoot, "--config", $Configuration, "--target", $ExeName)
    if ($Jobs -gt 0) { $buildArgs += @("--parallel", "$Jobs") }
    & cmake @buildArgs
    if ($LASTEXITCODE -ne 0) {
        Stop-Package "Build failed. Ensure Qt, vcpkg dependencies and enabled submodules are available, or use -SkipBuild."
    }
}

$BaseName = "$ExeName-$VersionToUse-win64"
$WorkDir = Join-Path $OutRoot "windows"
$StageDir = Join-Path $WorkDir "install"

Write-Info "Output     : $OutRoot"

# ----------------------------------------------------------------------------
# 2. 统一安装树：CPack 和签名都只消费 cmake --install 的结果
# ----------------------------------------------------------------------------
Write-Step "Installing release runtime with CMake"
Remove-Safe $WorkDir $OutRoot
New-Item -ItemType Directory -Path $StageDir -Force | Out-Null
& cmake --install $BuildRoot --config $Configuration --component Runtime --prefix $StageDir
if ($LASTEXITCODE -ne 0) { Stop-Package "cmake --install failed (exit code $LASTEXITCODE)." }
$StagedExe = Join-Path $StageDir "bin\$ExeName.exe"
if (-not (Test-Path -LiteralPath $StagedExe)) { Stop-Package "Installed application not found: $StagedExe" }

# ----------------------------------------------------------------------------
# 3. 可选签名
# ----------------------------------------------------------------------------
function Find-MakeNsis {
    $cmd = Get-Command makensis.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    # 安装器通常不会把 NSIS 加入 PATH，补充检查两个标准目录。
    $candidates = @(
        (Join-Path $env:ProgramFiles "NSIS\makensis.exe"),
        (Join-Path ([Environment]::GetEnvironmentVariable("ProgramFiles(x86)")) "NSIS\makensis.exe")
    )
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path -LiteralPath $candidate)) {
            return $candidate
        }
    }
    return $null
}

function Find-SignTool {
    $cmd = Get-Command signtool.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $kitsRoot = "${env:ProgramFiles(x86)}\Windows Kits\10\bin"
    if (Test-Path $kitsRoot) {
        $candidate = Get-ChildItem -Path $kitsRoot -Recurse -Filter "signtool.exe" -ErrorAction SilentlyContinue |
            Where-Object { $_.FullName -match '\\x64\\' } |
            Sort-Object FullName -Descending |
            Select-Object -First 1
        if ($candidate) { return $candidate.FullName }
    }
    return $null
}

$signScriptPath = $null
if ($SignThumbprint -or $SignPfxPath) {
    $signtool = Find-SignTool
    if (-not $signtool) {
        Stop-Package "signtool.exe not found. Install the Windows SDK or run without signing credentials."
    }

    $aprSignArgs = @()
    if ($SignThumbprint) {
        $aprSignArgs += @("/sha1", $SignThumbprint)
        Write-Step "Configuring signature (thumbprint: $SignThumbprint)"
    } else {
        if (-not (Test-Path -LiteralPath $SignPfxPath)) {
            Stop-Package "PFX file not found: $SignPfxPath"
        }
        $aprSignArgs += @("/f", $SignPfxPath)
        if ($SignPfxPassword) { $aprSignArgs += @("/p", $SignPfxPassword) }
        Write-Step "Configuring signature (PFX: $SignPfxPath)"
    }

    # CPack 会重新安装到自己的临时目录，因此签名必须挂在预构建钩子中。
    $signTemplate = Get-Content -LiteralPath (Join-Path $RepoRoot "CMake\SignWindows.cmake.in") -Raw
    $signArgText = ($aprSignArgs | ForEach-Object { $_.Replace("\", "/") }) -join ";"
    $signScript = $signTemplate.Replace("@APR_SIGNTOOL@", $signtool.Replace("\", "/")).
        Replace("@APR_TIMESTAMP_URL@", $TimestampUrl).
        Replace("@APR_SIGN_ARGS@", $signArgText)
    $signScriptPath = Join-Path $BuildRoot "SignWindows.cmake"
    Set-Content -LiteralPath $signScriptPath -Value $signScript -Encoding UTF8
} else {
    Write-Warn "Code signing skipped (no thumbprint or PFX supplied)."
}

# ----------------------------------------------------------------------------
# 4. CPack：ZIP 始终生成，NSIS 仅在显式要求且工具可用时生成
# ----------------------------------------------------------------------------
$generators = @("ZIP")
if ($MakeInstaller) {
    $makensis = Find-MakeNsis
    if (-not $makensis) {
        Write-Warn "makensis.exe not found; generating ZIP only. Install NSIS to produce the installer."
    } else {
        # CPack 通过 PATH 调用 makensis；标准安装目录默认不在 PATH 中。
        $env:PATH = (Split-Path -Parent $makensis) + [IO.Path]::PathSeparator + $env:PATH
        $generators += "NSIS64"
    }
}
$generatorList = $generators -join ";"
Write-Step "Running CPack: $generatorList"
$cpackArgs = @("--config", (Join-Path $BuildRoot "CPackConfig.cmake"), "-C", $Configuration,
    "-G", $generatorList, "-B", $OutRoot)
if ($signScriptPath) {
    $cpackArgs += @("-D", "CPACK_PRE_BUILD_SCRIPTS=$signScriptPath")
}
& cpack @cpackArgs
if ($LASTEXITCODE -ne 0) { Stop-Package "CPack failed (exit code $LASTEXITCODE)." }

$ZipPath = Join-Path $OutRoot "$BaseName.zip"
$installerPath = Join-Path $OutRoot "$BaseName.exe"

# ----------------------------------------------------------------------------
# 5. 结果
# ----------------------------------------------------------------------------
Write-Info "Windows package completed"
Write-Host ("  {0,-12} {1}" -f "Install:", $StageDir)
Write-Host ("  {0,-12} {1}" -f "Archive:", $ZipPath)
if ($generators -contains "NSIS64") {
    Write-Host ("  {0,-12} {1}" -f "Installer:", $installerPath)
}
