<#
.SYNOPSIS
    Builds, cooks, and packages Project Cornucopia as a local Windows 11 standalone .exe via RunUAT.
#>
[CmdletBinding()]
param(
    [ValidateSet("Development", "Test", "Shipping")]
    [string]$Configuration = "Development",

    [string]$EngineRoot = "",

    [string]$ArchiveRoot = "",

    [switch]$Clean,

    [switch]$CollectPSO
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$UProjectPath = Join-Path $RepoRoot "Cornucopia.uproject"
$StagedDir = Join-Path $RepoRoot "Saved\StagedBuilds"
$ConfigArchiveDir = if ($ArchiveRoot) {
    $ArchiveRoot
}
else {
    Join-Path $StagedDir "Win64_$Configuration"
}

function Resolve-UE5Root {
    param([string]$ExplicitRoot)
    if ($ExplicitRoot -and (Test-Path (Join-Path $ExplicitRoot "Engine\Build\BatchFiles\RunUAT.bat"))) {
        return $ExplicitRoot
    }
    if ($env:UE5_ROOT -and (Test-Path (Join-Path $env:UE5_ROOT "Engine\Build\BatchFiles\RunUAT.bat"))) {
        return $env:UE5_ROOT
    }
    $RegPath = "HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.6"
    if (Test-Path $RegPath) {
        $InstalledDir = (Get-ItemProperty $RegPath).InstalledDirectory
        if ($InstalledDir -and (Test-Path (Join-Path $InstalledDir "Engine\Build\BatchFiles\RunUAT.bat"))) {
            return $InstalledDir
        }
    }
    throw "Unreal Engine 5.6 RunUAT.bat not found. Pass -EngineRoot <Path> or set `$env:UE5_ROOT."
}

$ResolvedEngineRoot = Resolve-UE5Root -ExplicitRoot $EngineRoot
$RunUAT = Join-Path $ResolvedEngineRoot "Engine\Build\BatchFiles\RunUAT.bat"

Write-Host "[Cornucopia] EngineRoot   : $ResolvedEngineRoot" -ForegroundColor Cyan
Write-Host "[Cornucopia] Configuration: $Configuration" -ForegroundColor Cyan
Write-Host "[Cornucopia] Project      : $UProjectPath" -ForegroundColor Cyan

$BundledPsoPath = Join-Path $RepoRoot "Build\Windows\PipelineCaches\Cornucopia_PCD3D_SM6.spc"
if (Test-Path $BundledPsoPath) {
    $PsoBytes = (Get-Item $BundledPsoPath).Length
    Write-Host "[Cornucopia] Bundled PSO  : $BundledPsoPath ($PsoBytes bytes)" -ForegroundColor Cyan
}
else {
    Write-Warning "[Cornucopia] Bundled PSO cache not found at $BundledPsoPath (run Scripts/collect_pso_cache.ps1 first)."
}

# Pre-flight CSV schema validation
python (Join-Path $PSScriptRoot "validate_schemas.py") --tables-dir (Join-Path $RepoRoot "Data\Tables")
if ($LASTEXITCODE -ne 0) {
    throw "Schema validation failed. Aborting package."
}

$UatArgs = @(
    "BuildCookRun",
    "-project=`"$UProjectPath`"",
    "-noP4",
    "-platform=Win64",
    "-clientconfig=$Configuration",
    "-serverconfig=$Configuration",
    "-cook",
    "-build",
    "-stage",
    "-pak",
    "-iostore",
    "-compressed",
    "-prereqs",
    "-archive",
    "-archivedirectory=`"$ConfigArchiveDir`"",
    "-utf8output",
    "-unattended",
    "-nullrhi"
)

if ($Clean) {
    $UatArgs += "-clean"
}

if ($CollectPSO) {
    $UatArgs += "-logPSO"
}

Write-Host "[Cornucopia] ArchiveDir   : $ConfigArchiveDir" -ForegroundColor Cyan
Write-Host "[Cornucopia] Invoking RunUAT BuildCookRun..." -ForegroundColor Yellow
& $RunUAT @UatArgs
if ($LASTEXITCODE -ne 0) {
    throw "RunUAT BuildCookRun failed with exit code $LASTEXITCODE."
}

$ExePath = Join-Path $StagedDir "Windows\Cornucopia.exe"
$ArchivedExePath = Join-Path $ConfigArchiveDir "Cornucopia.exe"
if (-not (Test-Path $ExePath)) {
    throw "Expected packaged executable not found at $ExePath"
}
if (-not (Test-Path $ArchivedExePath)) {
    throw "Expected archived executable not found at $ArchivedExePath"
}

Write-Host "[Cornucopia] Standalone build succeeded: $ExePath" -ForegroundColor Green
Write-Host "[Cornucopia] Archived ($Configuration) : $ArchivedExePath" -ForegroundColor Green
