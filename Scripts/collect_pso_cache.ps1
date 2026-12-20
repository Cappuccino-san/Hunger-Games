<#
.SYNOPSIS
    Runs a repeatable DX12 PSO collection pass (-logPSO) across L_ArenaRuntime covering all 5 biomes,
    all 5 Cornucopia archetypes, tributes, weapons, and all 5 Gamemaker hazards using the cooked Win64
    standalone binary (required by UE 5.9 !WITH_EDITOR FPipelineFileCacheManager), then expands/compiles
    the recorded .rec.upipelinecache files + cooked stable shader keys (.scl.csv) into
    Build/Windows/PipelineCaches/Cornucopia_PCD3D_SM6.spc.
#>
[CmdletBinding()]
param(
    [string]$Seeds = "1001,1002,1003,1004,1005",

    [ValidateSet("Tier_A_SoftwareLumen", "Tier_B_NonRT")]
    [string]$RenderTier = "Tier_A_SoftwareLumen",

    [int]$TourSecondsPerSeed = 18,

    [int]$ResX = 1280,

    [int]$ResY = 720,

    [string]$ExecutablePath = "",

    [switch]$SkipCollection,

    [switch]$CleanCollected,

    [string]$EngineRoot = "",

    [int]$TimeoutSecondsPerSeed = 180
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$UProjectPath = Join-Path $RepoRoot "Cornucopia.uproject"
$RepoCollectedDir = Join-Path $RepoRoot "Saved\CollectedPSOs"
$StagedRoot = Join-Path $RepoRoot "Saved\StagedBuilds\Windows"
$StagedCollectedDir = Join-Path $StagedRoot "Cornucopia\Saved\CollectedPSOs"
$OutputDir = Join-Path $RepoRoot "Build\Windows\PipelineCaches"
$OutputSpcPath = Join-Path $OutputDir "Cornucopia_PCD3D_SM6.spc"
$ReportJsonPath = Join-Path $RepoRoot "Saved\Profiling\pso_collection_summary.json"

function Resolve-EngineRoot {
    param([string]$ExplicitEngine)
    $CandidateRoots = @($ExplicitEngine, $env:UE5_ROOT, "D:\SN850X\UE_5.9")
    $RegPath = "HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9"
    if (Test-Path $RegPath) {
        $CandidateRoots += (Get-ItemProperty $RegPath).InstalledDirectory
    }
    foreach ($Root in $CandidateRoots) {
        if ($Root -and (Test-Path (Join-Path $Root "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"))) {
            return $Root
        }
    }
    throw "Unreal Engine 5.9 not found. Pass -EngineRoot <Path> or set `$env:UE5_ROOT."
}

$ResolvedEngineRoot = Resolve-EngineRoot -ExplicitEngine $EngineRoot
$EditorCmdExe = Join-Path $ResolvedEngineRoot "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"

$TargetExe = if ($ExecutablePath -and (Test-Path $ExecutablePath)) {
    $ExecutablePath
}
else {
    Join-Path $StagedRoot "Cornucopia.exe"
}

if ((-not $SkipCollection) -and (-not (Test-Path $TargetExe))) {
    Write-Host "[PSOCollect] Cooked binary not found at $TargetExe; invoking package_local.ps1 -Configuration Development..." -ForegroundColor Yellow
    & pwsh -File (Join-Path $PSScriptRoot "package_local.ps1") -Configuration Development -EngineRoot $ResolvedEngineRoot
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path $TargetExe)) {
        throw "Failed to build cooked standalone binary for PSO collection."
    }
}

New-Item -ItemType Directory -Force -Path $RepoCollectedDir | Out-Null
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
New-Item -ItemType Directory -Force -Path (Split-Path $ReportJsonPath -Parent) | Out-Null

if ($CleanCollected) {
    foreach ($Dir in @($RepoCollectedDir, $StagedCollectedDir)) {
        if (Test-Path $Dir) {
            Get-ChildItem -Path $Dir -Filter "*.rec.upipelinecache" -ErrorAction SilentlyContinue | Remove-Item -Force
        }
    }
}

$ParsedSeeds = @($Seeds -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne "" } | ForEach-Object { [int]$_ })
if ($ParsedSeeds.Count -eq 0) {
    throw "No valid seeds provided in -Seeds."
}

Write-Host "[PSOCollect] EngineRoot   : $ResolvedEngineRoot" -ForegroundColor Cyan
Write-Host "[PSOCollect] TargetExe    : $TargetExe" -ForegroundColor Cyan
Write-Host "[PSOCollect] Seeds        : $($ParsedSeeds -join ', ')" -ForegroundColor Cyan
Write-Host "[PSOCollect] RenderTier   : $RenderTier | Res=${ResX}x${ResY} | Tour=${TourSecondsPerSeed}s/seed" -ForegroundColor Cyan

$SeedResults = @()

if (-not $SkipCollection) {
    foreach ($Seed in $ParsedSeeds) {
        $Mode = if (($Seed % 2) -eq 1) { "QuarterQuell48" } else { "Standard24" }
        Write-Host ""
        Write-Host "[PSOCollect] === Collecting PSOs: Seed=$Seed Mode=$Mode Tier=$RenderTier ===" -ForegroundColor Yellow

        $ArgsList = @(
            "-d3d12",
            "-logPSO",
            "-CollectPSOCache",
            "-PSOTourDuration=$TourSecondsPerSeed",
            "-MatchMode=$Mode",
            "-MatchSeed=$Seed",
            "-RenderTier=$RenderTier",
            "-ResX=$ResX",
            "-ResY=$ResY",
            "-windowed",
            "-unattended",
            "-nop4",
            "-nosplash",
            "-nopause",
            "-log"
        )

        $Sw = [System.Diagnostics.Stopwatch]::StartNew()
        $Proc = Start-Process -FilePath $TargetExe -ArgumentList $ArgsList -PassThru
        while (-not $Proc.HasExited) {
            if ($Sw.Elapsed.TotalSeconds -gt $TimeoutSecondsPerSeed) {
                $Proc.Kill($true)
                throw "PSO collection run timed out after ${TimeoutSecondsPerSeed}s (Seed=$Seed)."
            }
            Start-Sleep -Milliseconds 500
        }
        $Sw.Stop()
        $Proc.WaitForExit()

        $SeedResults += [PSCustomObject]@{
            Seed       = $Seed
            Mode       = $Mode
            ExitCode   = $Proc.ExitCode
            ElapsedSec = [math]::Round($Sw.Elapsed.TotalSeconds, 1)
        }
        Write-Host "[PSOCollect] Seed=$Seed finished in $([math]::Round($Sw.Elapsed.TotalSeconds, 1))s (ExitCode=$($Proc.ExitCode))" -ForegroundColor DarkGreen
        Start-Sleep -Seconds 2
    }
}

# Gather recorded .rec.upipelinecache files from packaged Saved/CollectedPSOs, repo Saved/CollectedPSOs, and LocalAppData
$SearchDirs = @(
    $StagedCollectedDir,
    $RepoCollectedDir,
    (Join-Path $env:LOCALAPPDATA "Cornucopia\Saved\CollectedPSOs")
)
foreach ($Dir in $SearchDirs) {
    if ($Dir -ne $RepoCollectedDir -and (Test-Path $Dir)) {
        Get-ChildItem -Path $Dir -Filter "*.rec.upipelinecache" -Recurse -ErrorAction SilentlyContinue | ForEach-Object {
            Copy-Item -Path $_.FullName -Destination (Join-Path $RepoCollectedDir $_.Name) -Force
        }
    }
}

$RecFiles = @(Get-ChildItem -Path $RepoCollectedDir -Filter "*.rec.upipelinecache" -Recurse -ErrorAction SilentlyContinue)
if ($RecFiles.Count -eq 0) {
    throw "No recorded *.rec.upipelinecache files found in $($SearchDirs -join ', ')."
}
Write-Host "[PSOCollect] Found $($RecFiles.Count) recorded .rec.upipelinecache file(s) in $RepoCollectedDir" -ForegroundColor Green

# Locate cooked shader stable keys (*.shk in UE 5.3+, fallback *.scl.csv) produced by RunUAT BuildCookRun / cook
$StableKeyFiles = @(Get-ChildItem -Path (Join-Path $RepoRoot "Saved\Cooked\Windows") -Filter "*PCD3D_SM6*.shk" -Recurse -ErrorAction SilentlyContinue)
if ($StableKeyFiles.Count -eq 0) {
    $StableKeyFiles = @(Get-ChildItem -Path (Join-Path $RepoRoot "Saved\Cooked\Windows") -Filter "*.shk" -Recurse -ErrorAction SilentlyContinue)
}
if ($StableKeyFiles.Count -eq 0) {
    $StableKeyFiles = @(Get-ChildItem -Path (Join-Path $RepoRoot "Saved\Cooked\Windows") -Filter "*.scl.csv" -Recurse -ErrorAction SilentlyContinue)
}
if ($StableKeyFiles.Count -eq 0) {
    throw "No cooked *.shk / *.scl.csv stable shader key files found under Saved\Cooked\Windows (ensure [DevOptions.Shaders] NeedsShaderStableKeys=True)."
}

Write-Host "[PSOCollect] Expanding $($RecFiles.Count) .rec.upipelinecache + $($StableKeyFiles.Count) stable key file(s) -> $OutputSpcPath" -ForegroundColor Yellow
$RecGlob = Join-Path $RepoCollectedDir "*.rec.upipelinecache"
$KeyExt = if ($StableKeyFiles[0].Name.EndsWith(".shk")) { "*PCD3D_SM6*.shk" } else { "*.scl.csv" }
$SclGlob = Join-Path (Split-Path $StableKeyFiles[0].FullName -Parent) $KeyExt
$ExpandArgs = @(
    "`"$UProjectPath`"",
    "-run=ShaderPipelineCacheTools",
    "expand",
    "`"$RecGlob`"",
    "`"$SclGlob`"",
    "`"$OutputSpcPath`"",
    "-unattended",
    "-nop4",
    "-nullrhi",
    "-utf8output"
)
& $EditorCmdExe @ExpandArgs
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $OutputSpcPath) -or ((Get-Item $OutputSpcPath).Length -le 0)) {
    throw "ShaderPipelineCacheTools expand failed (ExitCode=$LASTEXITCODE) or produced empty $OutputSpcPath."
}

$ExpandedSpcBytes = (Get-Item $OutputSpcPath).Length
Write-Host "[PSOCollect] Expanded bundled PSO cache: $OutputSpcPath ($ExpandedSpcBytes bytes)" -ForegroundColor Green

$Summary = [PSCustomObject]@{
    TimestampUtc    = (Get-Date).ToUniversalTime().ToString("o")
    RenderTier      = $RenderTier
    TargetExe       = $TargetExe
    Seeds           = $SeedResults
    RecordedFiles   = @($RecFiles | ForEach-Object { @{ Name = $_.Name; Bytes = $_.Length } })
    StableKeyFiles  = @($StableKeyFiles | ForEach-Object { @{ Name = $_.Name; Bytes = $_.Length } })
    OutputSpcPath   = $OutputSpcPath
    ExpandSucceeded = $true
    OutputSpcBytes  = $ExpandedSpcBytes
}
$Summary | ConvertTo-Json -Depth 5 | Set-Content -Path $ReportJsonPath -Encoding UTF8
Write-Host "[PSOCollect] Summary written to $ReportJsonPath" -ForegroundColor Cyan
