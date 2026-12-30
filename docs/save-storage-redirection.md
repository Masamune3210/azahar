# SD save storage redirection

## Purpose

Separate application save archives and SD extdata from installed SD title content, allowing the host to back up only saves after emulator shutdown. Preserve application saves when uninstalling through guest System Settings, consistently with frontend uninstallation.

## Current implementation

- `AM::DeleteUserProgram` delegates to the existing content-only `UninstallProgram` helper, while retaining the existing media and title-category checks. Its result is now propagated rather than reporting success after a failed deletion. This is intentionally independent of directory redirection; uninstall retention is currently unconditional.
- `FileUtil::UserPath::SDMCSaveDataDir` is empty by default. `ResolveSDSaveDataRoot` selects the configured root only for the active SDMC path. Arbitrary alternate roots supplied by callers retain their existing meaning.
- `ArchiveSource_SDSaveData` resolves its save container through this helper, covering normal and other-save-data factories, archive format metadata, and callers of `GetSaveDataPathFor`.
- `GetExtDataContainerPath` resolves non-shared SD extdata through the same helper, covering normal/BOSS extdata, enumeration, deletion, and callers of `GetExtDataPathFromId`. Shared NAND extdata is unchanged.
- Qt's existing restart-required directory selector exposes **SD application saves and extdata**. Its default is an empty override (shown as Default (SDMC)); the directory override key is `sdmc_saves` in `user-directories.json`. Existing directory validation rejects inaccessible custom paths at startup. Installed content and other ordinary SDMC paths retain the primary backing root.
- SD save formatting now reports failures creating the directory or writing its metadata.
- Raw SDMC and SDMCWriteOnly file/directory operations use a component-wise overlay resolver when the configured save root differs. Exact save and extdata paths use only the save root; ordinary paths use only the primary root. Ancestor queries can see the union of both directory trees, with stale primary save entries and unrelated redirected-root entries filtered. Guest-visible parents may be materialized in the appropriate host tree only when already present in the logical view.
- Mixed-ancestor recursive/non-recursive deletion and rename, and cross-domain rename, are deliberately rejected instead of performing a partial destructive operation. Same-domain save deletion/rename and ordinary content operations remain available.
- Redirected CST save states record a versioned storage-root SHA-256 fingerprint in the existing reserved header space. File and buffer loaders reject mismatched roots or untagged states while redirection is active, before deserializing. The 256-byte CST header size is unchanged; ordinary unredirected states retain legacy behavior.

## Existing saves / migration

Qt now schedules verified, non-destructive migration on restart when the SD save root changes. The pending record in `user-directories.json` retains the old effective root and override, so it survives interruption. The selected destination must not overlap the effective SDMC or NAND roots; existing custom roots must be available. Before startup opens archives, the user can confirm migration, postpone it, or discard the pending move and restore the previous override without deleting either copy. A conflicting destination or failed copy blocks startup rather than silently starting with empty or stale archives. Game boot is also blocked in the current session after scheduling. The native copy stages complete archives, confirms SHA-256 fingerprints, skips identical copies, preserves empty directories and leaves the original data untouched. Close any other running Azahar instances before confirming migration; this is not a multi-process transactional filesystem or a guarantee against power-loss races.

The branch also retains an offline utility, `scripts/migrate_sd_saves.py`, with Python 3.10+ and no additional dependencies. It defaults to a dry run; `--apply` is an explicit opt-in. Close Azahar before either operation. Example (PowerShell, from the repository root; both roots must already exist):

```powershell
py .\scripts\migrate_sd_saves.py "F:\Emulation\Azahar\sdmc" "F:\Emulation\Azahar\saves"
py .\scripts\migrate_sd_saves.py "F:\Emulation\Azahar\sdmc" "F:\Emulation\Azahar\saves" --apply
```

Source and destination may also be two custom roots or the previous custom root and original SDMC. The utility preflights every archive, rejects differing or linked/reparse-point destinations, compares complete archive trees by SHA-256, stages verified copies on the destination filesystem, and publishes whole directories. It leaves source data untouched and skips identical archives on rerun. If publishing is interrupted, completed verified copies may remain; rerun with both roots offline. Do not delete the source archives before runtime verification. The utility does not change the emulator configuration or automatically resolve conflicts. Native migration will skip identical archives previously copied by the utility.

The custom root replaces the SDMC prefix, retaining the existing hierarchy and IDs:

- `Nintendo 3DS/<ID0>/<ID1>/title/<title-high>/<title-low>/data/` (including `00000001.metadata`).
- `Nintendo 3DS/<ID0>/<ID1>/extdata/` (including user and boss data, metadata, icons).

Do **not** copy installed `content/` directories, title databases, tickets, or other SD files. Keep originals until the new implementation has been verified. Changing the setting back schedules the same verified copy in the reverse direction; if the original retained data has diverged, migration stops until the user reconciles the copies offline. Discarding a pending migration restores the previous configured root, not a merged archive.

## Follow-up / known limitations

1. Raw SDMC overlay implemented in archive_sdmc.cpp, with validated components exposed by PathParser and a snapshot-entry DiskDirectory constructor. Remaining: test namespace casing, directory enumeration of redirected-only title parents, relative components (including nonexistent/file intermediate parents before '..'), fresh save creation, stale-primary shadowing, and write-only operations. FAT/host-specific aliases such as Windows short filenames are not modeled; don't assume complete FAT namespace equivalence. Mixed ancestor deletion or rename and cross-root moves remain intentionally unsupported. Qt startup and game boot now validate the configured save root against active media roots, including manually edited directory overrides. Default media paths can be restored even when their directories do not yet exist. No automatic merge of divergent saves or destructive migration.
2. Verified game-list context menu enablement and open-folder actions in game_list.cpp and citra_qt.cpp already call GetSaveDataPathFor/GetExtDataPathFromId. Corrected extdata ID casing to match actual archive names, and extdata format now reports directory/metadata/icon write failures and uses the corrected shared path for icons. DefaultSecureValueBackend and ArchiveBackend save secure-value methods are currently stubs, so there is no additional persistent secure-value store to migrate. AM title info derives installed size from content metadata (the existing save-size TODO remains). Guest explicit delete/format and bundle installs still need runtime regression coverage.
3. Native restart-time migration and the offline utility are committed. The Qt configuration UI warns about restart, conflict behavior, and source retention; the folder action opens the effective SDMC root when no override is set. Qt-enabled Catch2 tests cover copying only archives, identical reruns, divergent destination conflicts, nested roots, and missing sources. Test cancellation, disabling and moving an override on a disposable profile.
4. ArchiveSource_SDSaveData, ArchiveFactory_ExtSaveData, SaveDataArchive, and SDMCArchive serialize mount_point directly, and open file paths are serialized too. New redirected states are protected by a pre-deserialization CST header check; this does not relocate paths. Legacy untagged states are rejected under active redirection. Do not load untagged states made with earlier experimental redirected builds after disabling redirection; their old storage root cannot be identified from the header. Test the file and buffer loaders with unchanged, changed and disabled overrides.
5. Uninstall retention is independent of redirection; explicit guest deletion/format should retain its original meaning. Decide whether to expose an independent uninstall-retention setting. NAND save handling (including NAND system/account saves, shared extdata and TWL-specific data) is intentionally excluded: raw NAND access has separate archive backends and these data have different portability semantics. Treat any NAND redirection as separately opt-in work.
6. Test a fresh save, existing migrated save, other-save archive, SD user/BOSS extdata creation/enumeration/deletion, frontend and System Settings uninstall/reinstall, explicit format, DLC/update uninstall, and failed writes. Confirm Default-path behavior remains unchanged (normal 3DS legacy layout).

## Verification

Source edits re-read from the feature branch and matched against intended changes. Synthetic migration regression cases are committed in scripts/test_migrate_sd_saves.py (dry run, copy/exclusions, idempotence, conflict preflight, nested roots, symlink rejection). Raw SDMC overlay, CST compatibility check, native startup migration, cancellation and native test registration have been reviewed against the feature branch. No builds, emulator runs, or migration tests performed. Source review is not proof of build or runtime correctness. Existing paths are the defaults; the new setting is experimental and opt-in until the remaining audit and runtime verification are complete.
