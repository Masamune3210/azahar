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

No automatic migration is implemented yet. Do not enable the override for existing saves without first backing them up and copying their full save directories while Azahar is closed. The custom root replaces the SDMC prefix, retaining the existing hierarchy and IDs:

- `Nintendo 3DS/<ID0>/<ID1>/title/<title-high>/<title-low>/data/` (including `00000001.metadata`).
- `Nintendo 3DS/<ID0>/<ID1>/extdata/` (including user and boss data, metadata, icons).

Do **not** copy installed `content/` directories, title databases, tickets, or other SD files. Keep originals until the new implementation has been verified. Changing the setting back reselects the original root; it does not merge divergent copies.

## Follow-up / known limitations

1. Audit direct SDMC archive paths (all file, directory, enumeration, rename and recursive-delete operations); raw paths currently still refer to the original SD tree. Do not enable for workloads requiring transparent raw Nintendo 3DS directory access yet.
2. Audit frontend path consumers that may construct paths manually instead of using the shared helpers. Check guest save management, secure values, installed-title and extdata sizes, bundle CIAs, and independent explicit delete/format requests.
3. Add a transactional, conflict-aware migration workflow. Test disabling and moving an override; never silently select a different save when configured storage is unavailable.
4. Review archive serialization and open file handles; existing save states may contain physical source paths and must not be assumed portable across storage changes.
5. Decide whether to add an independent retention setting, and how explicit guest save deletion should interact with it. NAND system saves, shared NAND extdata, and TWL-specific save handling are intentionally outside this initial scope.
6. Test a fresh save, existing migrated save, other-save archive, SD user/BOSS extdata creation/enumeration/deletion, frontend and System Settings uninstall/reinstall, explicit format, DLC/update uninstall, and failed writes. Confirm Default-path behavior remains unchanged (normal 3DS legacy layout).

## Verification

Source edits re-read from the feature branch and matched against intended changes. No builds or emulator runs performed. Existing paths are the defaults; the new setting is experimental and opt-in until the remaining audit and runtime verification are complete.
