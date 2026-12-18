<#
.SYNOPSIS
    Builds CornucopiaEditor C++ changes, re-imports all 48 Blender Tribute skeletal meshes (with 3D eyes & fixed hands)
    and all 19 weapon/ammo/trap static meshes (including horizontal SM_AMMO_Arrow quiver) into UE 5.9.
#>
[CmdletBinding()]
param(
    [switch]$LaunchGame,
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"

$RepoRoot  = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$UProject  = Join-Path $RepoRoot "Cornucopia.uproject"
$UE5Root   = if ($env:UE5_ROOT) { $env:UE5_ROOT } else { "D:\SN850X\UE_5.9" }
$BuildBat  = Join-Path $UE5Root "Engine\Build\BatchFiles\Build.bat"
$EditorCmd = Join-Path $UE5Root "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$EditorGui = Join-Path $UE5Root "Engine\Binaries\Win64\UnrealEditor.exe"

if (-not (Test-Path $EditorCmd)) {
    throw "UnrealEditor-Cmd.exe not found at $EditorCmd"
}

if (-not $SkipBuild) {
    Write-Host "`n[1/3] Building CornucopiaEditor C++ (unique eye colors, snug wrist tokens, no red enemy shirts) ..." -ForegroundColor Cyan
    & $BuildBat CornucopiaEditor Win64 Development $UProject -WaitMutex -FromMsBuild
    if ($LASTEXITCODE -ne 0) {
        throw "C++ build failed with exit code $LASTEXITCODE"
    }
}

Write-Host "`n[2/3] Importing all 48 Tribute skeletal meshes (with Mat_EyeWhite & Mat_EyeIris) into /Game/Cornucopia/Character/Tributes/ ..." -ForegroundColor Cyan
$TributeScript = Join-Path $RepoRoot "Scripts\ue_editor\import_blender_tributes.py"
& $EditorCmd $UProject -run=pythonscript "-script=$TributeScript" -unattended -nop4 -nosplash -NullRHI
if ($LASTEXITCODE -ne 0) {
    throw "Tribute import failed with exit code $LASTEXITCODE"
}

Write-Host "`n[3/3] Importing all 19 weapons & horizontal SM_AMMO_Arrow quiver into /Game/Cornucopia/Weapons/ ..." -ForegroundColor Cyan
$WeaponScript = Join-Path $RepoRoot "Scripts\ue_editor\import_blender_weapons.py"
& $EditorCmd $UProject -run=pythonscript "-script=$WeaponScript" -unattended -nop4 -nosplash -NullRHI
if ($LASTEXITCODE -ne 0) {
    throw "Weapon import failed with exit code $LASTEXITCODE"
}

Write-Host "`n=== Build & Import Complete — Verified .uasset Timestamps ===" -ForegroundColor Green
$Tributes = Get-ChildItem (Join-Path $RepoRoot "Content\Cornucopia\Character\Tributes\*.uasset") | Sort-Object LastWriteTime -Descending
Write-Host ("Tribute .uassets: {0} (newest: {1} @ {2})" -f $Tributes.Count, $Tributes[0].Name, $Tributes[0].LastWriteTime)
$Arrow = Get-Item (Join-Path $RepoRoot "Content\Cornucopia\Weapons\SM_AMMO_Arrow.uasset")
Write-Host ("Arrow Quiver:     {0} @ {1} ({2} bytes)" -f $Arrow.Name, $Arrow.LastWriteTime, $Arrow.Length)

if ($LaunchGame) {
    Write-Host "`nLaunching Cornucopia..." -ForegroundColor Cyan
    & $EditorGui $UProject -game -ResX=1920 -ResY=1080 -windowed
}
