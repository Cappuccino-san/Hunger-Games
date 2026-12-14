<#
.SYNOPSIS
    Runs deterministic headless (-NullRHI) soak & uniqueness tests across Standard 24 and 50th Quarter Quell 48 modes.
#>
[CmdletBinding()]
param(
    [string[]]$Seeds = @(),

    [ValidateSet("Standard24", "QuarterQuell48")]
    [string]$Mode = "Standard24",

    [switch]$DualModeSoak,

    [int]$DeterminismVerifySeed = 0,

    [string]$ExecutablePath = "",

    [string]$EngineRoot = "",

    [int]$PerMatchTimeoutSeconds = 300
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$UProjectPath = Join-Path $RepoRoot "Cornucopia.uproject"
$TelemetryDir = Join-Path $RepoRoot "Saved\Telemetry"
New-Item -ItemType Directory -Force -Path $TelemetryDir | Out-Null

function Resolve-TargetBinary {
    param([string]$ExplicitExe, [string]$ExplicitEngine)
    if ($ExplicitExe -and (Test-Path $ExplicitExe)) {
        return @{ Binary = $ExplicitExe; IsEditor = $false }
    }
    $StagedExe = Join-Path $RepoRoot "Saved\StagedBuilds\Windows\Cornucopia.exe"
    if (Test-Path $StagedExe) {
        return @{ Binary = $StagedExe; IsEditor = $false }
    }
    $CandidateRoots = @($ExplicitEngine, $env:UE5_ROOT)
    $RegPath = "HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.6"
    if (Test-Path $RegPath) {
        $CandidateRoots += (Get-ItemProperty $RegPath).InstalledDirectory
    }
    foreach ($Root in $CandidateRoots) {
        if ($Root) {
            $EditorCmd = Join-Path $Root "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
            if (Test-Path $EditorCmd) {
                return @{ Binary = $EditorCmd; IsEditor = $true }
            }
        }
    }
    throw "Neither packaged Cornucopia.exe nor UE 5.6 UnrealEditor-Cmd.exe found. Pass -ExecutablePath or -EngineRoot."
}

$Runner = Resolve-TargetBinary -ExplicitExe $ExecutablePath -ExplicitEngine $EngineRoot

$Runs = @()
if ($DualModeSoak) {
    foreach ($S in @(2001, 2002, 2003, 2004, 2005)) {
        $Runs += @{ Mode = "Standard24"; Seed = $S; Suffix = "" }
    }
    foreach ($S in @(3001, 3002, 3003, 3004, 3005)) {
        $Runs += @{ Mode = "QuarterQuell48"; Seed = $S; Suffix = "" }
    }
}
else {
    $ParsedSeeds = @()
    foreach ($Entry in $Seeds) {
        foreach ($Part in ($Entry -split ',')) {
            $Trimmed = $Part.Trim()
            if ($Trimmed -ne "") {
                $ParsedSeeds += [int]$Trimmed
            }
        }
    }
    if ($ParsedSeeds.Count -eq 0) {
        $ParsedSeeds = @(1001)
    }
    foreach ($S in $ParsedSeeds) {
        $Runs += @{ Mode = $Mode; Seed = $S; Suffix = "" }
    }
}

if ($DeterminismVerifySeed -gt 0) {
    $Runs += @{ Mode = $Mode; Seed = $DeterminismVerifySeed; Suffix = "_determinism_check" }
}

foreach ($Run in $Runs) {
    $RunMode = $Run.Mode
    $RunSeed = $Run.Seed
    $RunSuffix = $Run.Suffix
    $ExpectedJson = Join-Path $TelemetryDir ("match_{0}_{1}{2}.json" -f $RunMode, $RunSeed, $RunSuffix)
    $PackagedJson = if (-not $Runner.IsEditor) {
        Join-Path (Split-Path $Runner.Binary -Parent) ("Cornucopia\Saved\Telemetry\match_{0}_{1}{2}.json" -f $RunMode, $RunSeed, $RunSuffix)
    } else { "" }
    if (Test-Path $ExpectedJson) {
        Remove-Item -Path $ExpectedJson -Force
    }
    if ($PackagedJson -and (Test-Path $PackagedJson)) {
        Remove-Item -Path $PackagedJson -Force
    }

    Write-Host "[Soak] Running Mode=$RunMode Seed=$RunSeed Suffix='$RunSuffix'..." -ForegroundColor Cyan

    $ArgsList = @()
    if ($Runner.IsEditor) {
        $ArgsList += "`"$UProjectPath`""
        $ArgsList += "/Game/Cornucopia/Maps/L_ArenaRuntime"
        $ArgsList += "-game"
    }
    $ArgsList += @(
        "-NullRHI",
        "-unattended",
        "-nop4",
        "-nosplash",
        "-nosound",
        "-nopause",
        "-AutoSoakAllBots",
        "-MatchMode=$RunMode",
        "-MatchSeed=$RunSeed",
        "-FixedSeed",
        "-TimeScale=8.0",
        "-log"
    )
    if ($RunSuffix -ne "") {
        $ArgsList += "-TelemetrySuffix=$RunSuffix"
    }

    $Proc = Start-Process -FilePath $Runner.Binary -ArgumentList $ArgsList -PassThru -NoNewWindow
    $Finished = $Proc.WaitForExit($PerMatchTimeoutSeconds * 1000)
    if (-not $Finished) {
        $Proc.Kill($true)
        throw "Match timed out after ${PerMatchTimeoutSeconds}s (Mode=$RunMode Seed=$RunSeed)."
    }
    if ($Proc.ExitCode -ne 0) {
        throw "Match process exited with non-zero code $($Proc.ExitCode) (Mode=$RunMode Seed=$RunSeed)."
    }
    if ((-not (Test-Path $ExpectedJson)) -and $PackagedJson -and (Test-Path $PackagedJson)) {
        Copy-Item -Path $PackagedJson -Destination $ExpectedJson -Force
    }
    if (-not (Test-Path $ExpectedJson)) {
        throw "Expected telemetry JSON was not emitted: $ExpectedJson"
    }
}

Write-Host "[Soak] All $($Runs.Count) headless runs completed cleanly." -ForegroundColor Green
