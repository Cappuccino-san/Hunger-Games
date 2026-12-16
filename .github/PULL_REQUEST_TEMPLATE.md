## Summary

<!-- Briefly describe what this PR does and why. -->

## Changes

- 

## Verification & Tests

- [ ] `clang-format --dry-run --Werror` passes on all modified C++ files
- [ ] `python Scripts/validate_schemas.py --tables-dir Data/Tables --check-manifest Content/External/MANIFEST.json` passes
- [ ] `CornucopiaEditor Win64 Development` builds cleanly
- [ ] Verified in-game / headless automation suite

## Checklist

- [ ] Commits follow Conventional Commits (`feat`, `fix`, `chore`, `docs`)
- [ ] Binary assets (`.uasset`, `.umap`, `.wav`, `.spc`) are tracked via Git LFS
- [ ] No secrets, `.env` files, or local build artifacts (`Binaries/`, `Intermediate/`, `Saved/`) staged
