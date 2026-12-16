<#
.SYNOPSIS
    Senior-dev GitHub commit, push, metadata sync, SemVer tag (v1.0.4), and Release publisher.
#>
[CmdletBinding()]
param(
    [string]$Version = "v1.0.4"
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $RepoRoot

Write-Host "`n[1/6] Formatting C++ sources (clang-format) & validating schemas ..." -ForegroundColor Cyan
$CppFiles = Get-ChildItem -Path "Source\Cornucopia" -Recurse -Include *.h, *.cpp | ForEach-Object { $_.FullName }
if (Get-Command clang-format -ErrorAction SilentlyContinue) {
    & clang-format -i $CppFiles
    & clang-format --dry-run --Werror $CppFiles
    if ($LASTEXITCODE -ne 0) { throw "clang-format check failed!" }
    Write-Host "  clang-format PASSED." -ForegroundColor Green
} else {
    Write-Warning "clang-format not found in PATH — verify CI style check after push."
}

& python Scripts\validate_schemas.py --tables-dir Data\Tables --check-manifest Content\External\MANIFEST.json
if ($LASTEXITCODE -ne 0) { throw "Schema validation failed!" }

Write-Host "`n[2/6] Staging changes & verifying Git hygiene ..." -ForegroundColor Cyan
git add -A
$StagedExternal = git diff --cached --name-only -- Content/External/ | Where-Object { $_ -ne "Content/External/MANIFEST.json" }
if ($StagedExternal) {
    throw "Refusing to commit ignored external assets: $($StagedExternal -join ', ')"
}
$StagedSecrets = git diff --cached --name-only | Where-Object { $_ -match '(^|/)\.env($|\.)' }
if ($StagedSecrets) {
    throw "Refusing to commit secret/env files: $($StagedSecrets -join ', ')"
}

$Changes = git status --short
if ($Changes) {
    Write-Host "`n[3/6] Committing with Conventional Commit ..." -ForegroundColor Cyan
    git commit -m "feat(characters,weapons,ai,release): $Version MPFB2 tributes, weapon grips, arrow projectile & slope-aware AI"
} else {
    Write-Host "`n[3/6] Working tree already clean — skipping commit." -ForegroundColor Yellow
}

Write-Host "`n[4/6] Pushing main & annotated SemVer tag $Version ..." -ForegroundColor Cyan
git push origin main
$ExistingTag = git tag -l $Version
if (-not $ExistingTag) {
    git tag -a $Version -m "Project Cornucopia $Version"
}
git push origin $Version

Write-Host "`n[5/6] Syncing GitHub About description, topics & publishing Release $Version ..." -ForegroundColor Cyan
gh repo edit `
    --description "Deterministic 24/48-tribute Hunger Games survival arena in Unreal Engine 5.6 (C++20, GAS, 3-tier AI LOD, Blender MPFB2 pipeline, DX12 PSO cache)." `
    --add-topic "unreal-engine-5,cpp20,hunger-games,survival-game,procedural-generation,gameplay-ability-system,blender-pipeline,ai-behavior,gamedev,git-lfs"

$NotesFile = Join-Path $RepoRoot "Saved\release_notes_$Version.md"
if (-not (Test-Path $NotesFile)) {
    throw "Release notes file not found at $NotesFile"
}

$ReleaseExists = $true
try { gh release view $Version 2>&1 | Out-Null } catch { $ReleaseExists = $false }
if ($LASTEXITCODE -ne 0) { $ReleaseExists = $false }

if ($ReleaseExists) {
    gh release edit $Version --title "Project Cornucopia $Version — MPFB2 Tributes, Weapon Grips & Slope-Aware AI" --notes-file $NotesFile --latest
} else {
    gh release create $Version --title "Project Cornucopia $Version — MPFB2 Tributes, Weapon Grips & Slope-Aware AI" --notes-file $NotesFile --latest
}

Write-Host "`n[6/6] Final verification ..." -ForegroundColor Cyan
git status -s
gh release view $Version --json tagName,name,url,isLatest
gh run list --limit 3
Write-Host "`nDone! Release $Version is live on GitHub." -ForegroundColor Green
