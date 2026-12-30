// Copyright 2014-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>
#include "common/archives.h"
#include "common/error.h"
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/file_sys/archive_sdmc.h"
#include "core/file_sys/disk_archive.h"
#include "core/file_sys/errors.h"
#include "core/file_sys/path_parser.h"
#include "core/hle/service/fs/archive.h"

SERIALIZE_EXPORT_IMPL(FileSys::SDMCArchive)
SERIALIZE_EXPORT_IMPL(FileSys::ArchiveFactory_SDMC)

namespace FileSys {

namespace {

using Components = std::vector<std::string>;
using HostStatus = PathParser::HostStatus;

enum class SDPathKind { Ordinary, Ancestor, Save };

bool IsHexId(std::string_view value) {
    return value.size() == 8 && std::all_of(value.begin(), value.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
               (c >= 'A' && c <= 'F');
    });
}

char LowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

char UpperAscii(char c) {
    return c >= 'a' && c <= 'z' ? static_cast<char>(c - ('a' - 'A')) : c;
}

bool EqualsAscii(std::string_view lhs, std::string_view rhs) {
    return lhs.size() == rhs.size() &&
           std::equal(lhs.begin(), lhs.end(), rhs.begin(),
                      [](char a, char b) { return LowerAscii(a) == LowerAscii(b); });
}

// Only the active console's save namespace is overlaid. Other SD directories
// (including installed title content) are ordinary primary-root paths.
SDPathKind Classify(const Components& parts) {
    if (parts.empty())
        return SDPathKind::Ancestor;
    if (parts[0] != "Nintendo 3DS")
        return SDPathKind::Ordinary;
    if (parts.size() == 1)
        return SDPathKind::Ancestor;
    if (parts[1] != SYSTEM_ID)
        return SDPathKind::Ordinary;
    if (parts.size() == 2)
        return SDPathKind::Ancestor;
    if (parts[2] != SDCARD_ID)
        return SDPathKind::Ordinary;
    if (parts.size() == 3)
        return SDPathKind::Ancestor;
    if (parts[3] == "extdata")
        return SDPathKind::Save;
    if (parts[3] != "title")
        return SDPathKind::Ordinary;
    if (parts.size() == 4)
        return SDPathKind::Ancestor;
    if (!IsHexId(parts[4]))
        return SDPathKind::Ordinary;
    if (parts.size() == 5)
        return SDPathKind::Ancestor;
    if (!IsHexId(parts[5]))
        return SDPathKind::Ordinary;
    if (parts.size() == 6)
        return SDPathKind::Ancestor;
    return parts[6] == "data" ? SDPathKind::Save : SDPathKind::Ordinary;
}

// Match the spelling used by the archive factories on case-sensitive hosts.
// Do not alter arbitrary user files or directories inside save archives.
void AppendComponent(Components& parts, std::string component) {
    const auto depth = parts.size();
    const auto kind = Classify(parts);
    if (kind == SDPathKind::Ancestor) {
        if (depth == 0 && EqualsAscii(component, "Nintendo 3DS"))
            component = "Nintendo 3DS";
        else if (depth == 1 && EqualsAscii(component, SYSTEM_ID))
            component = SYSTEM_ID;
        else if (depth == 2 && EqualsAscii(component, SDCARD_ID))
            component = SDCARD_ID;
        else if (depth == 3 && EqualsAscii(component, "title"))
            component = "title";
        else if (depth == 3 && EqualsAscii(component, "extdata"))
            component = "extdata";
        else if ((depth == 4 || depth == 5) && IsHexId(component))
            std::transform(component.begin(), component.end(), component.begin(), LowerAscii);
        else if (depth == 6 && EqualsAscii(component, "data"))
            component = "data";
    } else if (kind == SDPathKind::Save && (depth == 4 || depth == 5) &&
               parts[3] == "extdata" && IsHexId(component)) {
        std::transform(component.begin(), component.end(), component.begin(), UpperAscii);
    }
    parts.push_back(std::move(component));
}

std::string HostPath(std::string_view root, const Components& parts) {
    std::string result(root);
    for (const auto& part : parts) {
        if (!result.empty() && result.back() != '/')
            result += '/';
        result += part;
    }
    return result;
}

struct SDResolvedPath {
    std::string host_path;
    HostStatus status = PathParser::InvalidMountPoint;
    SDPathKind kind = SDPathKind::Ordinary;
    Components parts;
    bool overlay = false;
};

HostStatus InspectHostPath(const std::string& path) {
    if (FileUtil::IsDirectory(path))
        return PathParser::DirectoryFound;
    if (FileUtil::Exists(path))
        return PathParser::FileFound;
    return PathParser::NotFound;
}

SDResolvedPath ResolveSDPath(const PathParser& parser, const std::string& primary_root) {
    const std::string save_root(FileUtil::ResolveSDSaveDataRoot(primary_root));
    if (save_root == primary_root) {
        return {parser.BuildHostPath(primary_root), parser.GetHostStatus(primary_root),
                SDPathKind::Ordinary, {}, false};
    }

    SDResolvedPath result;
    result.overlay = true;
    if (!FileUtil::IsDirectory(primary_root) || !FileUtil::IsDirectory(save_root))
        return result;

    const auto inspect = [&] {
        result.kind = Classify(result.parts);
        result.host_path = HostPath(
            result.kind == SDPathKind::Save ? save_root : primary_root, result.parts);
        result.status = InspectHostPath(result.host_path);
        // An ancestor can be virtual when only the save-side skeleton exists.
        // File collisions on the primary side remain files, not directories.
        if (result.kind == SDPathKind::Ancestor && result.status == PathParser::NotFound &&
            FileUtil::IsDirectory(HostPath(save_root, result.parts))) {
            result.status = PathParser::DirectoryFound;
        }
    };

    inspect();
    const auto& parts = parser.GetComponents();
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (result.status != PathParser::DirectoryFound) {
            result.status = result.status == PathParser::FileFound ? PathParser::FileInPath
                                                                  : PathParser::PathNotFound;
            return result;
        }
        if (parts[i] == "..") {
            // The path parser has already rejected traversal above the root.
            // The preceding component still had to exist as a directory.
            result.parts.pop_back();
        } else {
            if (parts[i].find('\0') != std::string::npos) {
                result.status = PathParser::PathNotFound;
                return result;
            }
#ifdef _WIN32
            // Win32 strips these suffixes, which would otherwise allow an alias
            // to bypass the logical save namespace classification.
            if (parts[i].back() == '.' || parts[i].back() == ' ') {
                result.status = PathParser::PathNotFound;
                return result;
            }
#endif
            AppendComponent(result.parts, parts[i]);
        }
        inspect();
    }
    return result;
}

bool EnsureSDParent(const SDResolvedPath& path) {
    if (!path.overlay)
        return true;
    const auto separator = path.host_path.find_last_of('/');
    if (separator == std::string::npos)
        return false;
    // The guest-visible parent was checked by ResolveSDPath. Materialize only
    // its backing skeleton, never missing guest-visible intermediate folders.
    return FileUtil::CreateFullPath(path.host_path.substr(0, separator + 1));
}

bool IsReservedAncestor(const SDResolvedPath& path) {
    return path.overlay && path.kind == SDPathKind::Ancestor;
}

bool CanRenameSDPath(const SDResolvedPath& source, const SDResolvedPath& destination) {
    if (!source.overlay)
        return true;
    return !IsReservedAncestor(source) && !IsReservedAncestor(destination) &&
           source.kind == destination.kind &&
           (source.status == PathParser::DirectoryFound || source.status == PathParser::FileFound) &&
           (destination.status == PathParser::NotFound ||
            destination.status == PathParser::DirectoryFound ||
            destination.status == PathParser::FileFound) &&
           EnsureSDParent(destination);
}

// Produce the directory snapshot used by DiskDirectory without exposing stale
// primary-side save entries or unrelated files in the dedicated save root.
bool ListSDAncestor(const std::string& primary_root, const SDResolvedPath& path,
                    std::vector<FileUtil::FSTEntry>& entries) {
    const std::string save_root(FileUtil::ResolveSDSaveDataRoot(primary_root));
    const auto scan = [&](const std::string& root, bool redirected) {
        const auto directory = HostPath(root, path.parts);
        if (!FileUtil::IsDirectory(directory))
            return true;
        return FileUtil::ForeachDirectoryEntry(
            nullptr, directory,
            [&](u64*, const std::string&, const std::string& name) {
                auto child = path.parts;
                AppendComponent(child, name);
                const auto kind = Classify(child);
                const auto physical = directory + (directory.back() == '/' ? "" : "/") + name;
                const bool is_directory = FileUtil::IsDirectory(physical);
                if ((!redirected && kind == SDPathKind::Save) ||
                    (redirected && (kind == SDPathKind::Ordinary ||
                                    (kind == SDPathKind::Ancestor && !is_directory)))) {
                    return true;
                }
                const auto& key = child.back();
                if (std::any_of(entries.begin(), entries.end(), [&](const auto& entry) {
                    return entry.virtualName == key;
                })) {
                    return true;
                }
                FileUtil::FSTEntry entry{};
                entry.isDirectory = is_directory;
                entry.size = is_directory ? 0 : FileUtil::GetSize(physical);
                entry.physicalName = physical;
                entry.virtualName = key;
                entries.push_back(std::move(entry));
                return true;
            });
    };
    return scan(primary_root, false) && scan(save_root, true);
}

} // namespace

class SDMCDelayGenerator : public DelayGenerator {
public:
    u64 GetReadDelayNs(std::size_t length) override {
        // This is the delay measured on O3DS and O2DS with
        // https://gist.github.com/B3n30/ac40eac20603f519ff106107f4ac9182
        // from the results the average of each length was taken.
        static constexpr u64 slope(183);
        static constexpr u64 offset(524879);
        static constexpr u64 minimum(631826);
        u64 IPCDelayNanoseconds = std::max<u64>(static_cast<u64>(length) * slope + offset, minimum);
        return IPCDelayNanoseconds;
    }

    u64 GetOpenDelayNs() override {
        // This is the delay measured on O3DS and O2DS with
        // https://gist.github.com/FearlessTobi/c37e143c314789251f98f2c45cd706d2
        // from the results the average of each length was taken.
        static constexpr u64 IPCDelayNanoseconds(269082);
        return IPCDelayNanoseconds;
    }

    SERIALIZE_DELAY_GENERATOR
};

ResultVal<std::unique_ptr<FileBackend>> SDMCArchive::OpenFile(const Path& path, const Mode& mode,
                                                              u32 attributes) {
    Mode modified_mode;
    modified_mode.hex = mode.hex;

    // SDMC archive always opens a file with at least read permission
    modified_mode.read_flag.Assign(1);

    return OpenFileBase(path, modified_mode);
}

ResultVal<std::unique_ptr<FileBackend>> SDMCArchive::OpenFileBase(const Path& path,
                                                                  const Mode& mode) const {
    LOG_DEBUG(Service_FS, "called path={} mode={:01X}", path.DebugStr(), mode.hex);

    const PathParser path_parser(path);

    if (!path_parser.IsValid()) {
        LOG_ERROR(Service_FS, "Invalid path {}", path.DebugStr());
        return ResultInvalidPath;
    }

    if (mode.hex == 0) {
        LOG_ERROR(Service_FS, "Empty open mode");
        return ResultInvalidOpenFlags;
    }

    if (mode.create_flag && !mode.write_flag) {
        LOG_ERROR(Service_FS, "Create flag set but write flag not set");
        return ResultInvalidOpenFlags;
    }

    const auto resolved = ResolveSDPath(path_parser, mount_point);
    const auto& full_path = resolved.host_path;

    switch (resolved.status) {
    case PathParser::InvalidMountPoint:
        LOG_CRITICAL(Service_FS, "(unreachable) Invalid mount point {}", mount_point);
        return ResultNotFound;
    case PathParser::PathNotFound:
    case PathParser::FileInPath:
        LOG_DEBUG(Service_FS, "Path not found {}", full_path);
        return ResultNotFound;
    case PathParser::DirectoryFound:
        LOG_DEBUG(Service_FS, "{} is not a file", full_path);
        return ResultUnexpectedFileOrDirectorySdmc;
    case PathParser::NotFound:
        if (!mode.create_flag) {
            LOG_DEBUG(Service_FS, "Non-existing file {} can't be open without mode create.",
                      full_path);
            return ResultNotFound;
        } else {
            // Create the file
            if (IsReservedAncestor(resolved) || !EnsureSDParent(resolved) ||
                !FileUtil::CreateEmptyFile(full_path)) {
                return ResultNotFound;
            }
        }
        break;
    case PathParser::FileFound:
        break; // Expected 'success' case
    }

    FileUtil::IOFile file(full_path, mode.write_flag ? "r+b" : "rb");
    if (!file.IsOpen()) {
        LOG_CRITICAL(Service_FS, "Error opening {}: {}", full_path, Common::GetLastErrorMsg());
        return ResultNotFound;
    }

    std::unique_ptr<DelayGenerator> delay_generator = std::make_unique<SDMCDelayGenerator>();
    return std::make_unique<DiskFile>(std::move(file), mode, std::move(delay_generator));
}

Result SDMCArchive::DeleteFile(const Path& path) const {
    const PathParser path_parser(path);

    if (!path_parser.IsValid()) {
        LOG_ERROR(Service_FS, "Invalid path {}", path.DebugStr());
        return ResultInvalidPath;
    }

    const auto resolved = ResolveSDPath(path_parser, mount_point);
    const auto& full_path = resolved.host_path;

    switch (resolved.status) {
    case PathParser::InvalidMountPoint:
        LOG_CRITICAL(Service_FS, "(unreachable) Invalid mount point {}", mount_point);
        return ResultNotFound;
    case PathParser::PathNotFound:
    case PathParser::FileInPath:
    case PathParser::NotFound:
        LOG_DEBUG(Service_FS, "{} not found", full_path);
        return ResultNotFound;
    case PathParser::DirectoryFound:
        LOG_ERROR(Service_FS, "{} is not a file", full_path);
        return ResultUnexpectedFileOrDirectorySdmc;
    case PathParser::FileFound:
        break; // Expected 'success' case
    }

    if (FileUtil::Delete(full_path)) {
        return ResultSuccess;
    }

    LOG_CRITICAL(Service_FS, "(unreachable) Unknown error deleting {}", full_path);
    return ResultNotFound;
}

Result SDMCArchive::RenameFile(const Path& src_path, const Path& dest_path) const {
    const PathParser path_parser_src(src_path);

    // TODO: Verify these return codes with HW
    if (!path_parser_src.IsValid()) {
        LOG_ERROR(Service_FS, "Invalid src path {}", src_path.DebugStr());
        return ResultInvalidPath;
    }

    const PathParser path_parser_dest(dest_path);

    if (!path_parser_dest.IsValid()) {
        LOG_ERROR(Service_FS, "Invalid dest path {}", dest_path.DebugStr());
        return ResultInvalidPath;
    }

    const auto source = ResolveSDPath(path_parser_src, mount_point);
    const auto destination = ResolveSDPath(path_parser_dest, mount_point);
    if (!CanRenameSDPath(source, destination))
        return ResultCommandNotAllowed;

    if (FileUtil::Rename(source.host_path, destination.host_path)) {
        return ResultSuccess;
    }

    // TODO(yuriks): This code probably isn't right, it'll return a Status even if the file didn't
    // exist or similar. Verify.
    return Result(ErrorDescription::NoData, ErrorModule::FS, // TODO: verify description
                  ErrorSummary::NothingHappened, ErrorLevel::Status);
}

template <typename T>
static Result DeleteDirectoryHelper(const Path& path, const std::string& mount_point, T deleter) {
    const PathParser path_parser(path);

    if (!path_parser.IsValid()) {
        LOG_ERROR(Service_FS, "Invalid path {}", path.DebugStr());
        return ResultInvalidPath;
    }

    if (path_parser.IsRootDirectory())
        return ResultInvalidOpenFlags;

    const auto resolved = ResolveSDPath(path_parser, mount_point);
    const auto& full_path = resolved.host_path;

    switch (resolved.status) {
    case PathParser::InvalidMountPoint:
        LOG_CRITICAL(Service_FS, "(unreachable) Invalid mount point {}", mount_point);
        return ResultNotFound;
    case PathParser::PathNotFound:
    case PathParser::NotFound:
        LOG_ERROR(Service_FS, "Path not found {}", full_path);
        return ResultNotFound;
    case PathParser::FileInPath:
    case PathParser::FileFound:
        LOG_ERROR(Service_FS, "Unexpected file in path {}", full_path);
        return ResultUnexpectedFileOrDirectorySdmc;
    case PathParser::DirectoryFound:
        break; // Expected 'success' case
    }

    // Do not partially delete a mixed namespace and silently discard one side.
    if (IsReservedAncestor(resolved))
        return ResultCommandNotAllowed;

    if (deleter(full_path)) {
        return ResultSuccess;
    }

    LOG_ERROR(Service_FS, "Directory not empty {}", full_path);
    return ResultUnexpectedFileOrDirectorySdmc;
}

Result SDMCArchive::DeleteDirectory(const Path& path) const {
    return DeleteDirectoryHelper(path, mount_point, FileUtil::DeleteDir);
}

Result SDMCArchive::DeleteDirectoryRecursively(const Path& path) const {
    return DeleteDirectoryHelper(
        path, mount_point, [](const std::string& p) { return FileUtil::DeleteDirRecursively(p); });
}

Result SDMCArchive::CreateFile(const FileSys::Path& path, u64 size, u32 attributes) const {
    const PathParser path_parser(path);

    if (!path_parser.IsValid()) {
        LOG_ERROR(Service_FS, "Invalid path {}", path.DebugStr());
        return ResultInvalidPath;
    }

    const auto resolved = ResolveSDPath(path_parser, mount_point);
    const auto& full_path = resolved.host_path;

    switch (resolved.status) {
    case PathParser::InvalidMountPoint:
        LOG_CRITICAL(Service_FS, "(unreachable) Invalid mount point {}", mount_point);
        return ResultNotFound;
    case PathParser::PathNotFound:
    case PathParser::FileInPath:
        LOG_ERROR(Service_FS, "Path not found {}", full_path);
        return ResultNotFound;
    case PathParser::DirectoryFound:
        LOG_ERROR(Service_FS, "{} already exists", full_path);
        return ResultUnexpectedFileOrDirectorySdmc;
    case PathParser::FileFound:
        LOG_ERROR(Service_FS, "{} already exists", full_path);
        return ResultAlreadyExists;
    case PathParser::NotFound:
        break; // Expected 'success' case
    }

    if (IsReservedAncestor(resolved) || !EnsureSDParent(resolved))
        return ResultCommandNotAllowed;

    if (size == 0) {
        return FileUtil::CreateEmptyFile(full_path) ? ResultSuccess : ResultUnknown;
    }

    FileUtil::IOFile file(full_path, "wb");
    // Creates a sparse file (or a normal file on filesystems without the concept of sparse files)
    // We do this by seeking to the right size, then writing a single null byte.
    if (file.Seek(size - 1, SEEK_SET) && file.WriteBytes("", 1) == 1) {
        return ResultSuccess;
    }

    LOG_ERROR(Service_FS, "Too large file");
    return Result(ErrorDescription::TooLarge, ErrorModule::FS, ErrorSummary::OutOfResource,
                  ErrorLevel::Info);
}

Result SDMCArchive::CreateDirectory(const Path& path, u32 attributes) const {
    const PathParser path_parser(path);

    if (!path_parser.IsValid()) {
        LOG_ERROR(Service_FS, "Invalid path {}", path.DebugStr());
        return ResultInvalidPath;
    }

    const auto resolved = ResolveSDPath(path_parser, mount_point);
    const auto& full_path = resolved.host_path;

    switch (resolved.status) {
    case PathParser::InvalidMountPoint:
        LOG_CRITICAL(Service_FS, "(unreachable) Invalid mount point {}", mount_point);
        return ResultNotFound;
    case PathParser::PathNotFound:
    case PathParser::FileInPath:
        LOG_ERROR(Service_FS, "Path not found {}", full_path);
        return ResultNotFound;
    case PathParser::DirectoryFound:
    case PathParser::FileFound:
        LOG_DEBUG(Service_FS, "{} already exists", full_path);
        return ResultAlreadyExists;
    case PathParser::NotFound:
        break; // Expected 'success' case
    }

    if (EnsureSDParent(resolved) && FileUtil::CreateDir(full_path)) {
        return ResultSuccess;
    }

    LOG_CRITICAL(Service_FS, "(unreachable) Unknown error creating {}", mount_point);
    return Result(ErrorDescription::NoData, ErrorModule::FS, ErrorSummary::Canceled,
                  ErrorLevel::Status);
}

Result SDMCArchive::RenameDirectory(const Path& src_path, const Path& dest_path) const {
    const PathParser path_parser_src(src_path);

    // TODO: Verify these return codes with HW
    if (!path_parser_src.IsValid()) {
        LOG_ERROR(Service_FS, "Invalid src path {}", src_path.DebugStr());
        return ResultInvalidPath;
    }

    const PathParser path_parser_dest(dest_path);

    if (!path_parser_dest.IsValid()) {
        LOG_ERROR(Service_FS, "Invalid dest path {}", dest_path.DebugStr());
        return ResultInvalidPath;
    }

    const auto source = ResolveSDPath(path_parser_src, mount_point);
    const auto destination = ResolveSDPath(path_parser_dest, mount_point);
    if (!CanRenameSDPath(source, destination))
        return ResultCommandNotAllowed;

    if (FileUtil::Rename(source.host_path, destination.host_path)) {
        return ResultSuccess;
    }

    // TODO(yuriks): This code probably isn't right, it'll return a Status even if the file didn't
    // exist or similar. Verify.
    return Result(ErrorDescription::NoData, ErrorModule::FS, // TODO: verify description
                  ErrorSummary::NothingHappened, ErrorLevel::Status);
}

ResultVal<std::unique_ptr<DirectoryBackend>> SDMCArchive::OpenDirectory(const Path& path) {
    const PathParser path_parser(path);

    if (!path_parser.IsValid()) {
        LOG_ERROR(Service_FS, "Invalid path {}", path.DebugStr());
        return ResultInvalidPath;
    }

    const auto resolved = ResolveSDPath(path_parser, mount_point);
    const auto& full_path = resolved.host_path;

    switch (resolved.status) {
    case PathParser::InvalidMountPoint:
        LOG_CRITICAL(Service_FS, "(unreachable) Invalid mount point {}", mount_point);
        return ResultNotFound;
    case PathParser::PathNotFound:
    case PathParser::NotFound:
    case PathParser::FileFound:
        LOG_DEBUG(Service_FS, "{} not found", full_path);
        return ResultNotFound;
    case PathParser::FileInPath:
        LOG_DEBUG(Service_FS, "Unexpected file in path {}", full_path);
        return ResultUnexpectedFileOrDirectorySdmc;
    case PathParser::DirectoryFound:
        break; // Expected 'success' case
    }

    if (IsReservedAncestor(resolved)) {
        std::vector<FileUtil::FSTEntry> entries;
        if (!ListSDAncestor(mount_point, resolved, entries))
            return ResultUnknown;
        return std::make_unique<DiskDirectory>(std::move(entries));
    }
    return std::make_unique<DiskDirectory>(full_path);
}

u64 SDMCArchive::GetFreeBytes() const {
    // TODO: Stubbed to return 1GiB
    return 1024 * 1024 * 1024;
}

ArchiveFactory_SDMC::ArchiveFactory_SDMC(const std::string& sdmc_directory)
    : sdmc_directory(sdmc_directory) {

    LOG_DEBUG(Service_FS, "Directory {} set as SDMC.", sdmc_directory);
}

bool ArchiveFactory_SDMC::Initialize() {
    if (!Settings::values.use_virtual_sd) {
        LOG_WARNING(Service_FS, "SDMC disabled by config.");
        return false;
    }

    if (!FileUtil::CreateFullPath(sdmc_directory)) {
        LOG_ERROR(Service_FS, "Unable to create SDMC path.");
        return false;
    }

    return true;
}

ResultVal<std::unique_ptr<ArchiveBackend>> ArchiveFactory_SDMC::Open(const Path& path,
                                                                     u64 program_id) {
    std::unique_ptr<DelayGenerator> delay_generator = std::make_unique<SDMCDelayGenerator>();
    return std::make_unique<SDMCArchive>(sdmc_directory, std::move(delay_generator));
}

Result ArchiveFactory_SDMC::Format(const Path& path, const FileSys::ArchiveFormatInfo& format_info,
                                   u64 program_id, u32 directory_buckets, u32 file_buckets) {
    // This is kind of an undesirable operation, so let's just ignore it. :)
    return ResultSuccess;
}

ResultVal<ArchiveFormatInfo> ArchiveFactory_SDMC::GetFormatInfo(const Path& path,
                                                                u64 program_id) const {
    // TODO(Subv): Implement
    LOG_ERROR(Service_FS, "Unimplemented GetFormatInfo archive {}", GetName());
    return ResultUnknown;
}
} // namespace FileSys

SERIALIZE_EXPORT_IMPL(FileSys::SDMCDelayGenerator)
