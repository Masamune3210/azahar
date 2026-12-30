# SD save storage redirection

## Purpose

Separate application save archives and SD extdata from installed SD title content, allowing the host to back up only saves after emulator shutdown. Preserve application saves when uninstalling through guest System Settings, consistently with frontend uninstallation.

## Current implementation

- `AM::DeleteUserProgram` delegates to the existing content-only `UninstallProgram` helper, while retaining the existing media and title-category checks. Its result is now propagated rather than reporting success after a failed deletion. This is intentionally independent of directory redirection; uninstall retention is currently unconditional.
- `FileUtil::UserPath::SDMCSaveDataDir` is empty by default. `ResolveSDSaveDataRoot` selects the configured root only for the active SDMC path. Arbitrary alternate roots supplied by callers retain their existing meaning.
- `ArchiveSource_SDSaveData` resolves its save container through this helper, covering normal and other-save-data factories, archive format metadata, and callers of `GetSaveDataPathFor`.
- `GetExtDataContainerPath` resolves non-shared SD extdata through the same helper, covering normal/BOSS extdata, enumeration, deletion, and callers of `GetExtDataPathFromId`. Shared NAND extdata is unchanged.
- Qt's existing restart-required directory selector exposes **SD application saves and extdata**. Its default is an empty override (shown as Default (SDMC)); the directory override key is `sdmc_saves` in `user-directories.json`. Existing directory validation rejects inaccessible custom paths at startup. The ordinary SDMC path is not redirected.
- SD save formatting now reports failures creating the directory or writing its metadata.

## Existing saves / migration

Automatic in-emulator migration is not implemented yet. The branch now includes an offline utility, `scripts/migrate_sd_saves.py`, with Python 3.10+ and no additional dependencies. It defaults to a dry run; `--apply` is an explicit opt-in. Close Azahar before either operation. Example (PowerShell, from the repository root; both roots must already exist):

```powershell
py .\scripts\migrate_sd_saves.py "F:\Emulation\Azahar\sdmc" "F:\Emulation\Azahar\saves"
py .\scripts\migrate_sd_saves.py "F:\Emulation\Azahar\sdmc" "F:\Emulation\Azahar\saves" --apply
```

Source and destination may also be two custom roots or the previous custom root and original SDMC. The utility preflights every archive, rejects differing or linked/reparse-point destinations, compares complete archive trees by SHA-256, stages verified copies on the destination filesystem, and publishes whole directories. It leaves source data untouched and skips identical archives on rerun. If publishing is interrupted, completed verified copies may remain; rerun with both roots offline. Do not delete the source archives before runtime verification. The utility does not change the emulator configuration or automatically resolve conflicts.

The custom root replaces the SDMC prefix, retaining the existing hierarchy and IDs:

- `Nintendo 3DS/<ID0>/<ID1>/title/<title-high>/<title-low>/data/` (including `00000001.metadata`).
- `Nintendo 3DS/<ID0>/<ID1>/extdata/` (including user and boss data, metadata, icons).

Do **not** copy installed `content/` directories, title databases, tickets, or other SD files. Keep originals until the new implementation has been verified. Changing the setting back reselects the original root; it does not merge divergent copies.

## Follow-up / known limitations

1. Implement coherent raw SDMC path overlay. Audit confirms every SDMCArchive file/directory operation uses its original mount_point and PathParser; the write-only archive also inherits that backing path. Route exact save subtrees only after valid component parsing and preserve existing relative-path semantics. Ancestor directory enumeration must merge the non-save SD tree and redirected save tree, filter stale original save entries, and define cross-root rename/recursive-delete behavior. A simple replacement of the mount point would break content access. Raw paths currently still refer to the original SD tree. Do not enable for workloads requiring transparent raw Nintendo 3DS directory access yet.
2. Verified game-list context menu enablement and open-folder actions in game_list.cpp and citra_qt.cpp already call GetSaveDataPathFor/GetExtDataPathFromId. Corrected extdata ID casing to match actual archive names, and extdata format now reports directory/metadata/icon write failures and uses the corrected shared path for icons. Audit remaining guest save management, secure values, installed-title and extdata sizes, bundle CIAs, and independent explicit delete/format requests.
3. Offline migration utility and synthetic regression tests are committed. Qt displays an explicit offline migration warning before a save-root change and opens the effective SDMC root when no override is set. Native restart-time migration and conflict resolution remain optional follow-ups; test disabling and moving an override.
4. ArchiveSource_SDSaveData, ArchiveFactory_ExtSaveData, SaveDataArchive, and SDMCArchive serialize mount_point directly. Do not load save states made under another save-root configuration until relocation or incompatibility detection has been implemented; open file handles also require review.
5. Decide whether to add an independent retention setting, and how explicit guest save deletion should interact with it. NAND system saves, shared NAND extdata, and TWL-specific save handling are intentionally outside this initial scope.
6. Test a fresh save, existing migrated save, other-save archive, SD user/BOSS extdata creation/enumeration/deletion, frontend and System Settings uninstall/reinstall, explicit format, DLC/update uninstall, and failed writes. Confirm Default-path behavior remains unchanged (normal 3DS legacy layout).

## Verification

Source edits re-read from the feature branch and matched against intended changes. Synthetic migration regression cases are committed in scripts/test_migrate_sd_saves.py (dry run, copy/exclusions, idempotence, conflict preflight, nested roots, symlink rejection). No builds, emulator runs, or migration tests performed. Existing paths are the defaults; the new setting is experimental and opt-in until the remaining audit and runtime verification are complete.
