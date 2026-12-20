<#
.SYNOPSIS
    Captures repeatable Unreal Insights (.utrace) + per-frame CSV/JSON + hardware GPU VRAM profiles
    for Standard24 and QuarterQuell48 across Tier_A_SoftwareLumen and Tier_B_NonRT at 1080p.
#>
[CmdletBinding()]
param(
    [ValidateSet("Standard24", "QuarterQuell48", "Both")]
    [string]$Mode = "QuarterQuell48",

    [ValidateSet("Tier_A_SoftwareLumen", "Tier_B_NonRT", "Both")]
    [string]$RenderTier = "Both",

    [int]$Seed = 1001,

    [int]$WarmupSeconds = 4,

    [int]$DurationSeconds = 30,

    [int]$FirestormDelaySeconds = 16,

    [int]$ResX = 1920,

    [int]$ResY = 1080,

    [switch]$UseEditorGame,

    [bool]$ExportInsightsTimers = $true,

    [string]$ExecutablePath = "",

    [string]$EngineRoot = "",

    [int]$TimeoutSeconds = 240
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$UProjectPath = Join-Path $RepoRoot "Cornucopia.uproject"
$ProfilingDir = Join-Path $RepoRoot "Saved\Profiling"
New-Item -ItemType Directory -Force -Path $ProfilingDir | Out-Null

function Resolve-EngineRoot {
    param([string]$ExplicitEngine)
    $CandidateRoots = @($ExplicitEngine, $env:UE5_ROOT, "D:\SN850X\UE_5.9")
    $RegPath = "HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.9"
    if (Test-Path $RegPath) {
        $CandidateRoots += (Get-ItemProperty $RegPath).InstalledDirectory
    }
    foreach ($Root in $CandidateRoots) {
        if ($Root -and (Test-Path (Join-Path $Root "Engine\Binaries\Win64\UnrealEditor.exe"))) {
            return $Root
        }
    }
    return ""
}

function Resolve-TargetBinary {
    param([string]$ExplicitExe, [string]$ResolvedEngine, [bool]$ForceEditor)
    if ($ExplicitExe -and (Test-Path $ExplicitExe)) {
        return @{ Binary = $ExplicitExe; IsEditor = $false; Label = "ExplicitExe" }
    }
    $StagedExe = Join-Path $RepoRoot "Saved\StagedBuilds\Windows\Cornucopia.exe"
    if ((-not $ForceEditor) -and (Test-Path $StagedExe)) {
        return @{ Binary = $StagedExe; IsEditor = $false; Label = "PackagedExe" }
    }
    if ($ResolvedEngine) {
        $EditorExe = Join-Path $ResolvedEngine "Engine\Binaries\Win64\UnrealEditor.exe"
        if (Test-Path $EditorExe) {
            return @{ Binary = $EditorExe; IsEditor = $true; Label = "UnrealEditor-Game" }
        }
    }
    throw "Neither packaged Cornucopia.exe nor UE 5.9 UnrealEditor.exe found. Pass -ExecutablePath or -EngineRoot."
}

$ResolvedEngineRoot = Resolve-EngineRoot -ExplicitEngine $EngineRoot
$Runner = Resolve-TargetBinary -ExplicitExe $ExecutablePath -ResolvedEngine $ResolvedEngineRoot -ForceEditor:$UseEditorGame
if (-not $Runner.IsEditor) {
    $PackagedProfDir = Join-Path (Split-Path $Runner.Binary -Parent) "Cornucopia\Saved\Profiling"
    if (Test-Path (Join-Path (Split-Path $Runner.Binary -Parent) "Cornucopia")) {
        $ProfilingDir = $PackagedProfDir
        New-Item -ItemType Directory -Force -Path $ProfilingDir | Out-Null
    }
}
$InsightsExe = if ($ResolvedEngineRoot) { Join-Path $ResolvedEngineRoot "Engine\Binaries\Win64\UnrealInsights.exe" } else { "" }
$HasNvidiaSmi = $null -ne (Get-Command "nvidia-smi" -ErrorAction SilentlyContinue)

Write-Host "[PerfProfile] Runner       : $($Runner.Label) -> $($Runner.Binary)" -ForegroundColor Cyan
Write-Host "[PerfProfile] Resolution   : ${ResX}x${ResY} | Seed=$Seed | Warmup=${WarmupSeconds}s | Duration=${DurationSeconds}s | FirestormAt=${FirestormDelaySeconds}s" -ForegroundColor Cyan
Write-Host "[PerfProfile] nvidia-smi   : $HasNvidiaSmi | UnrealInsights: $(Test-Path $InsightsExe)" -ForegroundColor Cyan

$ModesToRun = if ($Mode -eq "Both") { @("Standard24", "QuarterQuell48") } else { @($Mode) }
$TiersToRun = if ($RenderTier -eq "Both") { @("Tier_A_SoftwareLumen", "Tier_B_NonRT") } else { @($RenderTier) }

$Results = @()

foreach ($RunMode in $ModesToRun) {
    foreach ($RunTier in $TiersToRun) {
        $ModeShort = if ($RunMode -eq "QuarterQuell48") { "qq48" } else { "std24" }
        $TierShort = if ($RunTier -eq "Tier_B_NonRT") { "tierB" } else { "tierA" }
        $Prefix = "${ModeShort}_${TierShort}_${Seed}"

        $UtracePath = Join-Path $ProfilingDir "${Prefix}.utrace"
        $SummaryJsonPath = Join-Path $ProfilingDir "${Prefix}_summary.json"
        $FramesCsvPath = Join-Path $ProfilingDir "${Prefix}_frames.csv"
        $GpuVramCsvPath = Join-Path $ProfilingDir "${Prefix}_gpu_vram.csv"
        $TimersCsvPath = Join-Path $ProfilingDir "${Prefix}_insights_stats.csv"

        foreach ($OldFile in @($UtracePath, $SummaryJsonPath, $FramesCsvPath, $GpuVramCsvPath, $TimersCsvPath)) {
            if (Test-Path $OldFile) {
                Remove-Item -Path $OldFile -Force
            }
        }

        Write-Host ""
        Write-Host "[PerfProfile] === Running $Prefix ($RunMode | $RunTier) ===" -ForegroundColor Yellow

        $ArgsList = @()
        if ($Runner.IsEditor) {
            $ArgsList += "`"$UProjectPath`""
            $ArgsList += "/Game/Cornucopia/Maps/L_ArenaRuntime"
            $ArgsList += "-game"
        }
        $ArgsList += @(
            "-MatchMode=$RunMode",
            "-MatchSeed=$Seed",
            "-AutoSpectateBloodbath",
            "-RenderTier=$RunTier",
            "-ProfilePrefix=$Prefix",
            "-ProfileWarmup=$WarmupSeconds",
            "-ProfileDuration=$DurationSeconds",
            "-ProfileFirestormDelay=$FirestormDelaySeconds",
            "-ResX=$ResX",
            "-ResY=$ResY",
            "-windowed",
            "-unattended",
            "-nop4",
            "-nosplash",
            "-nopause",
            "-trace=cpu,gpu,frame,ai,bookmark",
            "-tracefile=`"$UtracePath`"",
            "-log"
        )

        $Proc = Start-Process -FilePath $Runner.Binary -ArgumentList $ArgsList -PassThru
        $GpuRows = New-Object System.Collections.Generic.List[string]
        $GpuRows.Add("ElapsedSec,MemUsedMB,MemTotalMB,GpuUtilPct,TempC")
        $PeakVramMB = 0.0
        $SumGpuUtil = 0.0
        $GpuSamples = 0
        $Stopwatch = [System.Diagnostics.Stopwatch]::StartNew()

        while (-not $Proc.HasExited) {
            if ($Stopwatch.Elapsed.TotalSeconds -gt $TimeoutSeconds) {
                $Proc.Kill($true)
                throw "Profiling run timed out after ${TimeoutSeconds}s ($Prefix)."
            }
            if ($HasNvidiaSmi) {
                try {
                    $SmiLine = (& nvidia-smi --query-gpu=memory.used,memory.total,utilization.gpu,temperature.gpu --format=csv,noheader,nounits 2>$null | Select-Object -First 1)
                    if ($SmiLine) {
                        $Parts = $SmiLine -split ','
                        if ($Parts.Count -ge 4) {
                            $MemUsed = [double]($Parts[0].Trim())
                            $MemTotal = [double]($Parts[1].Trim())
                            $GpuUtil = [double]($Parts[2].Trim())
                            $TempC = [double]($Parts[3].Trim())
                            if ($MemUsed -gt $PeakVramMB) { $PeakVramMB = $MemUsed }
                            $SumGpuUtil += $GpuUtil
                            $GpuSamples++
                            $Elapsed = [math]::Round($Stopwatch.Elapsed.TotalSeconds, 2)
                            $GpuRows.Add("$Elapsed,$MemUsed,$MemTotal,$GpuUtil,$TempC")
                        }
                    }
                }
                catch {
                    # Ignore transient nvidia-smi poll hiccups
                }
            }
            Start-Sleep -Milliseconds 500
        }

        $Stopwatch.Stop()
        $Proc.WaitForExit()
        $ExitCode = $Proc.ExitCode
        if ($HasNvidiaSmi) {
            $GpuRows | Set-Content -Path $GpuVramCsvPath -Encoding UTF8
        }
        if ($ExitCode -ne 0) {
            if (Test-Path $SummaryJsonPath) {
                Write-Warning "Profiling run $Prefix exited with code $ExitCode during post-capture engine shutdown (summary JSON & trace were exported cleanly)."
            }
            else {
                throw "Profiling run $Prefix exited with non-zero exit code $ExitCode before exporting $SummaryJsonPath."
            }
        }

        if (-not (Test-Path $SummaryJsonPath)) {
            throw "Expected summary JSON not found: $SummaryJsonPath"
        }
        if (-not (Test-Path $UtracePath)) {
            Write-Warning "Unreal Insights trace file not found at $UtracePath"
        }

        # Merge hardware nvidia-smi peak VRAM into summary JSON
        $SummaryObj = Get-Content -Path $SummaryJsonPath -Raw | ConvertFrom-Json
        $AvgGpuUtil = if ($GpuSamples -gt 0) { [math]::Round($SumGpuUtil / $GpuSamples, 1) } else { 0.0 }
        $SummaryObj | Add-Member -NotePropertyName "HardwarePeakVramMB" -NotePropertyValue ([math]::Round($PeakVramMB, 1)) -Force
        $SummaryObj | Add-Member -NotePropertyName "HardwareAvgGpuUtilPct" -NotePropertyValue $AvgGpuUtil -Force
        $SummaryObj | Add-Member -NotePropertyName "RunnerLabel" -NotePropertyValue $Runner.Label -Force
        $SummaryObj | Add-Member -NotePropertyName "UtraceFileBytes" -NotePropertyValue ($(if (Test-Path $UtracePath) { (Get-Item $UtracePath).Length } else { 0 })) -Force
        $SummaryObj.Gate2Checks | Add-Member -NotePropertyName "PassHardwareVramLe7168MB" -NotePropertyValue ($PeakVramMB -le 7168.0) -Force
        $SummaryObj | ConvertTo-Json -Depth 6 | Set-Content -Path $SummaryJsonPath -Encoding UTF8

        # Optionally extract full CPU/GPU timer statistics directly from the .utrace via UnrealInsights headless export
        if ($ExportInsightsTimers -and (Test-Path $InsightsExe) -and (Test-Path $UtracePath)) {
            Write-Host "[PerfProfile] Exporting Unreal Insights timer statistics from $UtracePath..." -ForegroundColor DarkCyan
            $InsightsArgs = @(
                "-OpenTraceFile=`"$UtracePath`"",
                "-NoUI",
                "-AutoQuit",
                "-ExecOnAnalysisCompleteCmd=`"TimingInsights.ExportTimerStatistics $TimersCsvPath -threads=GameThread,RenderThread,GPU`""
            )
            $InsightsProc = Start-Process -FilePath $InsightsExe -ArgumentList $InsightsArgs -PassThru -Wait
            if ($InsightsProc.ExitCode -eq 0 -and (Test-Path $TimersCsvPath)) {
                Write-Host "[PerfProfile] Exported Unreal Insights timer statistics -> $TimersCsvPath" -ForegroundColor DarkGreen
            }
            else {
                Write-Warning "UnrealInsights headless timer export did not produce $TimersCsvPath (ExitCode=$($InsightsProc.ExitCode))."
            }
        }

        $Results += [PSCustomObject]@{
            Prefix      = $Prefix
            Mode        = $SummaryObj.MatchMode
            Tier        = $SummaryObj.RenderTier
            AvgMs       = [math]::Round($SummaryObj.AvgFrameMs, 2)
            AvgFPS      = [math]::Round($SummaryObj.AvgFPS, 1)
            Low1PctFPS  = [math]::Round($SummaryObj.OnePercentLowFPS, 1)
            GTMs        = [math]::Round($SummaryObj.AvgGameThreadMs, 2)
            RTMs        = [math]::Round($SummaryObj.AvgRenderThreadMs, 2)
            GPUMs       = [math]::Round($SummaryObj.AvgGPUMs, 2)
            PeakDraws   = $SummaryObj.PeakDrawCalls
            PeakVramMB  = [math]::Round($PeakVramMB, 0)
            Hitches33ms = $SummaryObj.PostLoadHitchesOver33ms
            AITiers     = "$($SummaryObj.PeakTier0Bots)/$($SummaryObj.PeakTier1Bots)/$($SummaryObj.PeakTier2Bots)"
            AudioPeak   = $SummaryObj.PeakAudioVoices
            UtraceMB    = [math]::Round($SummaryObj.UtraceFileBytes / 1MB, 1)
        }

        # Allow DX12 driver & UnrealTraceServer to flush cleanly before launching the next capture
        Start-Sleep -Seconds 3
    }
}

Write-Host ""
Write-Host "================ GATE 2 PROFILING BASELINE SUMMARY ================" -ForegroundColor Green
$Results | Format-Table -AutoSize
