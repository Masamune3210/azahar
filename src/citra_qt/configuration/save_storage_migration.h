// Licensed under GPLv3 or any later version.
// See LICENSE.txt.

#pragma once

#include <filesystem>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QString>
#include <QTemporaryDir>

namespace SaveStorage {
namespace fs = std::filesystem;

inline fs::path NativePath(const QString& value) {
#ifdef Q_OS_WIN
    return fs::path(value.toStdWString());
#else
    return fs::path(value.toStdString());
#endif
}

inline QString DisplayPath(const fs::path& value) {
#ifdef Q_OS_WIN
    return QString::fromStdWString(value.native());
#else
    return QString::fromStdString(value.native());
#endif
}

// Keep this purely lexical. Windows virtual filesystems (e.g. rclone/WinFsp)
// can support normal file I/O but reject final-path/canonicalization queries.
// Different mount aliases of the same storage must not be used as separate roots.
inline QString NormalizePath(const QString& value) {
    return QDir::cleanPath(QDir::fromNativeSeparators(value));
}

inline bool RootsOverlap(const QString& first, const QString& second) {
    const auto a = NormalizePath(first);
    const auto b = NormalizePath(second);
    const auto contains = [](const QString& parent, const QString& child) {
        // Conservatively reject case aliases even on a case-sensitive filesystem.
        return child.compare(parent, Qt::CaseInsensitive) == 0 ||
               child.startsWith(parent.endsWith(QLatin1Char('/')) ? parent : parent + QLatin1Char('/'),
                                Qt::CaseInsensitive);
    };
    return contains(a, b) || contains(b, a);
}

inline bool ValidateRoots(const QString& save, const QString& sdmc, const QString& nand,
                          QString& error) {
    if (save.isEmpty())
        return true;
    try {
        if (!QFileInfo(save).isAbsolute() || !QFileInfo(save).isDir()) {
            error = QObject::tr("The save storage directory is missing: %1").arg(save);
            return false;
        }
        if (RootsOverlap(save, sdmc) || RootsOverlap(save, nand)) {
            error = QObject::tr("The save directory must be separate from the SDMC and NAND "
                                "directories, and must not contain or be contained by either.");
            return false;
        }
    } catch (const std::exception& exception) {
        error = QString::fromUtf8(exception.what());
        return false;
    }
    return true;
}

enum class EntryKind { Missing, File, Directory };

inline EntryKind Kind(const fs::path& path) {
    const auto type = fs::symlink_status(path);
    if (type.type() == fs::file_type::not_found)
        return EntryKind::Missing;
    const QFileInfo info(DisplayPath(path));
    if (fs::is_symlink(type) || info.isSymLink()
#ifdef Q_OS_WIN
        || info.isJunction()
#endif
    ) {
        throw std::runtime_error("Linked save archive entry: " + DisplayPath(path).toStdString());
    }
    if (fs::is_directory(type))
        return EntryKind::Directory;
    if (fs::is_regular_file(type))
        return EntryKind::File;
    throw std::runtime_error("Unsupported save archive entry: " + DisplayPath(path).toStdString());
}

inline void RequireDirectory(const fs::path& path) {
    if (Kind(path) != EntryKind::Directory)
        throw std::runtime_error("Expected directory: " + DisplayPath(path).toStdString());
}

inline bool IsHexName(const fs::path& path, qsizetype length) {
    const auto name = DisplayPath(path.filename());
    if (name.size() != length)
        return false;
    for (const auto c : name) {
        const auto u = c.unicode();
        if (!((u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') ||
              (u >= 'A' && u <= 'F')))
            return false;
    }
    return true;
}

inline std::vector<fs::path> HexDirectories(const fs::path& parent, qsizetype length) {
    std::vector<fs::path> result;
    if (Kind(parent) == EntryKind::Missing)
        return result;
    RequireDirectory(parent);
    for (const auto& child : fs::directory_iterator(parent)) {
        if (IsHexName(child.path(), length)) {
            RequireDirectory(child.path());
            result.push_back(child.path());
        }
    }
    return result;
}

inline std::vector<fs::path> FindSDArchives(const fs::path& root) {
    std::vector<fs::path> result;
    for (const auto& id0 : HexDirectories(root / "Nintendo 3DS", 32)) {
        for (const auto& id1 : HexDirectories(id0, 32)) {
            for (const auto& high : HexDirectories(id1 / "title", 8)) {
                for (const auto& low : HexDirectories(high, 8)) {
                    const auto data = low / "data";
                    if (Kind(data) != EntryKind::Missing) {
                        RequireDirectory(data);
                        result.push_back(data.lexically_relative(root));
                    }
                }
            }
            for (const auto& high : HexDirectories(id1 / "extdata", 8)) {
                for (const auto& low : HexDirectories(high, 8))
                    result.push_back(low.lexically_relative(root));
            }
        }
    }
    return result;
}

// Empty hash represents a directory; file hashes are always 32 bytes.
using Manifest = std::map<fs::path, QByteArray>;

inline Manifest Fingerprint(const fs::path& root) {
    RequireDirectory(root);
    Manifest result;
    const auto visit = [&](const auto& self, const fs::path& directory) -> void {
        for (const auto& child : fs::directory_iterator(directory)) {
            const auto path = child.path();
            const auto relative = path.lexically_relative(root);
            switch (Kind(path)) {
            case EntryKind::Directory:
                result.emplace(relative, QByteArray{});
                self(self, path);
                break;
            case EntryKind::File: {
                QFile file(DisplayPath(path));
                QCryptographicHash hash(QCryptographicHash::Sha256);
                if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file) ||
                    file.error() != QFileDevice::NoError) {
                    throw std::runtime_error("Could not hash save file: " +
                                             DisplayPath(path).toStdString());
                }
                result.emplace(relative, hash.result());
                break;
            }
            case EntryKind::Missing:
                throw std::runtime_error("Save archive changed during migration");
            }
        }
    };
    visit(visit, root);
    return result;
}

inline EntryKind DestinationKind(const fs::path& root, const fs::path& relative,
                                 bool create_parents = false) {
    auto current = root;
    for (const auto& part : relative.parent_path()) {
        current /= part;
        const auto kind = Kind(current);
        if (kind == EntryKind::Missing) {
            if (!create_parents)
                return EntryKind::Missing;
            if (!fs::create_directory(current))
                throw std::runtime_error("Could not create save archive parent");
        } else if (kind != EntryKind::Directory) {
            throw std::runtime_error("Invalid save archive parent: " +
                                     DisplayPath(current).toStdString());
        }
    }
    return Kind(root / relative);
}

inline bool MigrateSDArchives(const QString& source_path, const QString& destination_path,
                              bool source_required, QString& error) {
    try {
        if (!QFileInfo(source_path).isAbsolute() || !QFileInfo(destination_path).isAbsolute() ||
            RootsOverlap(source_path, destination_path)) {
            throw std::runtime_error("Save migration requires separate, non-nested absolute roots");
        }
        const auto source = NativePath(NormalizePath(source_path));
        const auto destination = NativePath(NormalizePath(destination_path));
        // A never-initialized default SDMC may not exist yet. A previously
        // existing source must not disappear silently.
        if (Kind(source) == EntryKind::Missing && !source_required)
            return true;
        RequireDirectory(source);
        if (Kind(destination) == EntryKind::Missing)
            fs::create_directories(destination);
        RequireDirectory(destination);

        std::vector<std::pair<fs::path, Manifest>> plan;
        std::map<QString, fs::path> seen;
        for (const auto& relative : FindSDArchives(source)) {
            const auto key = DisplayPath(relative).toCaseFolded();
            if (!seen.emplace(key, relative).second)
                throw std::runtime_error("Case-insensitive save archive path collision");
            auto manifest = Fingerprint(source / relative);
            const auto kind = DestinationKind(destination, relative);
            if (kind == EntryKind::Missing) {
                plan.emplace_back(relative, std::move(manifest));
            } else if (kind != EntryKind::Directory ||
                       Fingerprint(destination / relative) != manifest) {
                throw std::runtime_error("Destination contains a different save archive: " +
                                         DisplayPath(relative).toStdString());
            }
        }
        if (plan.empty())
            return true;

        QTemporaryDir staging(QDir(DisplayPath(destination)).filePath(
            QStringLiteral(".azahar-save-migration-XXXXXX")));
        if (!staging.isValid())
            throw std::runtime_error("Could not create save migration staging directory");
        const auto stage = NativePath(staging.path());
        for (std::size_t i = 0; i < plan.size(); ++i) {
            const auto& [relative, expected] = plan[i];
            const auto staged = stage / std::to_string(i);
            fs::copy(source / relative, staged,
                     fs::copy_options::recursive | fs::copy_options::copy_symlinks);
            if (Fingerprint(staged) != expected || Fingerprint(source / relative) != expected)
                throw std::runtime_error("Save source changed or staged copy failed verification");
        }
        // Only publish after all archives have been staged and verified. A
        // later failure leaves completed archives, which are identical on retry.
        for (std::size_t i = 0; i < plan.size(); ++i) {
            const auto& [relative, expected] = plan[i];
            if (DestinationKind(destination, relative, true) != EntryKind::Missing)
                throw std::runtime_error("Save destination changed during migration");
            fs::rename(stage / std::to_string(i), destination / relative);
            if (Fingerprint(destination / relative) != expected)
                throw std::runtime_error("Published save archive failed verification");
        }
        return true;
    } catch (const std::exception& exception) {
        error = QString::fromUtf8(exception.what());
        return false;
    }
}


struct VerifiedArchive {
    fs::path relative;
    Manifest manifest;
};

// Verify the final published archives, including identical archives from a
// previous attempt. Keep the exact manifests for the optional cleanup step.
inline bool VerifySDArchives(const QString& source_path, const QString& destination_path,
                             bool source_required, std::vector<VerifiedArchive>& verified,
                             QString& error) {
    verified.clear();
    try {
        if (!QFileInfo(source_path).isAbsolute() || !QFileInfo(destination_path).isAbsolute() ||
            RootsOverlap(source_path, destination_path)) {
            throw std::runtime_error("Save verification requires separate absolute roots");
        }
        const auto source = NativePath(NormalizePath(source_path));
        const auto destination = NativePath(NormalizePath(destination_path));
        if (Kind(source) == EntryKind::Missing && !source_required)
            return true;
        RequireDirectory(source);
        RequireDirectory(destination);
        for (const auto& relative : FindSDArchives(source)) {
            auto manifest = Fingerprint(source / relative);
            if (DestinationKind(destination, relative) != EntryKind::Directory ||
                Fingerprint(destination / relative) != manifest) {
                throw std::runtime_error("Save archive verification failed: " +
                                         DisplayPath(relative).toStdString());
            }
            verified.push_back({relative, std::move(manifest)});
        }
        return true;
    } catch (const std::exception& exception) {
        verified.clear();
        error = QString::fromUtf8(exception.what());
        return false;
    }
}

// Only call after the destination has become the committed save location.
// Recheck all approved archives before deleting anything. Temporarily rename
// each original within its own parent, then recheck the destination at its
// final path before removing the renamed directory. This also catches ordinary
// mount aliases without canonicalizing paths. Never delete installed content.
inline bool DeleteVerifiedSDArchives(const QString& source_path, const QString& destination_path,
                                    const std::vector<VerifiedArchive>& verified,
                                    std::size_t& removed, QString& error) {
    removed = 0;
    try {
        if (!QFileInfo(source_path).isAbsolute() || !QFileInfo(destination_path).isAbsolute() ||
            RootsOverlap(source_path, destination_path)) {
            throw std::runtime_error("Save cleanup requires separate absolute roots");
        }
        const auto source = NativePath(NormalizePath(source_path));
        const auto destination = NativePath(NormalizePath(destination_path));
        RequireDirectory(source);
        RequireDirectory(destination);
        const auto check = [&](const VerifiedArchive& archive) {
            if (DestinationKind(source, archive.relative) != EntryKind::Directory ||
                DestinationKind(destination, archive.relative) != EntryKind::Directory ||
                Fingerprint(source / archive.relative) != archive.manifest ||
                Fingerprint(destination / archive.relative) != archive.manifest) {
                throw std::runtime_error("Save archive changed since verification: " +
                                         DisplayPath(archive.relative).toStdString());
            }
        };
        for (const auto& archive : verified)
            check(archive);

        for (const auto& archive : verified) {
            check(archive);
            const auto original = source / archive.relative;
            const auto target = destination / archive.relative;
            QTemporaryDir staging(QDir(DisplayPath(original.parent_path())).filePath(
                QStringLiteral(".azahar-save-cleanup-XXXXXX")));
            if (!staging.isValid())
                throw std::runtime_error("Could not create save cleanup staging directory");
            const auto stage = NativePath(staging.path());
            const auto staged = stage / "archive";
            // Never allow QTemporaryDir to delete an original on an error.
            staging.setAutoRemove(false);
            try {
                fs::rename(original, staged);
            } catch (...) {
                std::error_code ignored;
                fs::remove(stage, ignored);
                throw;
            }
            try {
                if (Fingerprint(staged) != archive.manifest ||
                    DestinationKind(destination, archive.relative) != EntryKind::Directory ||
                    Fingerprint(target) != archive.manifest) {
                    throw std::runtime_error("Destination did not survive original archive rename");
                }
            } catch (...) {
                try {
                    if (Kind(original) != EntryKind::Missing)
                        throw std::runtime_error("Original archive path is occupied");
                    fs::rename(staged, original);
                    fs::remove(stage);
                } catch (...) {
                    throw std::runtime_error("Could not restore staged original; inspect " +
                                             DisplayPath(stage).toStdString());
                }
                throw;
            }
            // After this point the verified destination is the active copy.
            // If deletion fails, leave any staged remainder and report it.
            try {
                fs::remove_all(staged);
                fs::remove(stage);
            } catch (...) {
                throw std::runtime_error("Cleanup incomplete; inspect " +
                                         DisplayPath(stage).toStdString());
            }
            ++removed;
        }
        return true;
    } catch (const std::exception& exception) {
        error = QString::fromUtf8(exception.what());
        return false;
    }
}

} // namespace SaveStorage
