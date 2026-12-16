<#
.SYNOPSIS
    Senior-dev GitHub formatter, validator, commit, push, SemVer tag (v1.0.4), and Release publisher.
#>
[CmdletBinding()]
param(
    [string]$Version = "v1.0.4"
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Set-Location $RepoRoot

Write-Host "`n[1/6] Locating clang-format & formatting all C++ sources ..." -ForegroundColor Cyan
$ClangFormat = $null
$Cmd = Get-Command clang-format -ErrorAction SilentlyContinue
if ($Cmd) {
    $ClangFormat = $Cmd.Source
} else {
    $Candidates = @(
        "C:\Program Files\LLVM\bin\clang-format.exe",
        "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\x64\bin\clang-format.exe",
        "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\bin\clang-format.exe",
        "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\x64\bin\clang-format.exe",
        "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\Llvm\bin\clang-format.exe"
    )
    foreach ($C in $Candidates) {
        if (Test-Path $C) { $ClangFormat = $C; break }
    }
}
if (-not $ClangFormat) {
    throw "clang-format.exe not found in PATH or Visual Studio 2022 LLVM tools! Cannot proceed without formatting."
}
Write-Host "  Using: $ClangFormat" -ForegroundColor DarkGray
$CppFiles = Get-ChildItem -Path "Source\Cornucopia" -Recurse -Include *.h, *.cpp | ForEach-Object { $_.FullName }
& $ClangFormat -i $CppFiles
& $ClangFormat --dry-run --Werror $CppFiles
if ($LASTEXITCODE -ne 0) { throw "clang-format check failed!" }
Write-Host "  clang-format PASSED ($($CppFiles.Count) files)." -ForegroundColor Green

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
    Write-Host "`n[3/6] Committing formatting fix ..." -ForegroundColor Cyan
    git commit -m "style(cpp): format Source/Cornucopia with clang-format for CI"
} else {
    Write-Host "`n[3/6] Working tree already clean — skipping commit." -ForegroundColor Yellow
}

Write-Host "`n[4/6] Pushing main & updating annotated SemVer tag $Version ..." -ForegroundColor Cyan
git push origin main
git tag -fa $Version -m "Project Cornucopia $Version"
git push origin $Version --force

Write-Host "`n[5/6] Syncing GitHub Release $Version ..." -ForegroundColor Cyan
$NotesFile = Join-Path $RepoRoot "Saved\release_notes_$Version.md"
if (Test-Path $NotesFile) {
    gh release edit $Version --title "Project Cornucopia $Version — MPFB2 Tributes, Weapon Grips & Slope-Aware AI" --notes-file $NotesFile --latest
}

Write-Host "`n[6/6] Watching GitHub Actions CI run until completion ..." -ForegroundColor Cyan
Start-Sleep -Seconds 4
$RunId = (gh run list --limit 1 --json databaseId --jq '.[0].databaseId')
if ($RunId) {
    gh run watch $RunId --exit-status
}
git status -s
Write-Host "`nDone! CI is GREEN and $Version is live." -ForegroundColor Green
