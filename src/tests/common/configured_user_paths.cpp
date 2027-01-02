// Copyright 2027 Azahar Emulator Project
// Licensed under GPLv2 or any later version.
// Refer to the misc/licenses/gplv2.txt file included.

#include <stdexcept>
#include <string>
#include "common/file_util.h"
#ifdef ENABLE_QT
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSettings>
#include <QString>
#include "common/settings.h"
#endif

namespace Tests {
#ifdef ENABLE_QT
namespace {

void ApplyDirectoryOverride(FileUtil::UserPath user_path, const QString& path,
                            bool allow_empty = false) {
    if (path.isEmpty()) {
        if (allow_empty) {
            return;
        }
        throw std::runtime_error("Configured user directory is empty");
    }
    const QFileInfo info(path);
    if (!info.isAbsolute() || !info.isDir()) {
        throw std::runtime_error("Configured user directory is unavailable: " + path.toStdString());
    }
    FileUtil::UpdateUserPath(user_path, path.toStdString());
}

QString GetConfiguredConfigDirectory() {
    const QString user_directory =
        QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::UserDir));
    const QString settings_path = user_directory + QStringLiteral("user-directories.json");
    if (QFileInfo::exists(settings_path)) {
        QFile file(settings_path);
        if (!file.open(QIODevice::ReadOnly)) {
            throw std::runtime_error("Unable to read user-directories.json");
        }
        QJsonParseError parse_error;
        const auto document = QJsonDocument::fromJson(file.readAll(), &parse_error);
        if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
            throw std::runtime_error("Unable to parse user-directories.json");
        }
        const auto config = document.object().value(QStringLiteral("config"));
        if (!config.isUndefined() && !config.isString()) {
            throw std::runtime_error("Invalid configuration directory setting");
        }
        if (config.isString()) {
            ApplyDirectoryOverride(FileUtil::UserPath::ConfigDir, config.toString());
        }
    } else {
        const QString legacy_path = user_directory + QStringLiteral("config-directory.txt");
        if (QFileInfo::exists(legacy_path)) {
            QFile file(legacy_path);
            if (!file.open(QIODevice::ReadOnly)) {
                throw std::runtime_error("Unable to read config-directory.txt");
            }
            ApplyDirectoryOverride(FileUtil::UserPath::ConfigDir,
                                   QString::fromUtf8(file.readAll()).trimmed());
        }
    }
    return QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::ConfigDir));
}

void ApplyConfiguredStorageDirectories(const QString& config_directory) {
    QSettings settings(config_directory + QStringLiteral("qt-config.ini"), QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("Data Storage"));
    const QString custom_storage_key =
        QString::fromStdString(Settings::values.use_custom_storage.GetLabel());
    const bool use_custom_storage =
        settings.value(custom_storage_key + QStringLiteral("/default"), false).toBool()
            ? Settings::values.use_custom_storage.GetDefault()
            : settings.value(custom_storage_key, Settings::values.use_custom_storage.GetDefault())
                  .toBool();
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        throw std::runtime_error("Unable to read configured storage directories");
    }
    if (!use_custom_storage) {
        return;
    }

    const auto read_path = [&settings](const QString& key) {
        return settings.value(key + QStringLiteral("/default"), false).toBool()
                   ? QString{}
                   : settings.value(key, QString{}).toString();
    };
    ApplyDirectoryOverride(FileUtil::UserPath::SDMCDir, read_path(QStringLiteral("sdmc_directory")),
                           true);
    ApplyDirectoryOverride(FileUtil::UserPath::NANDDir, read_path(QStringLiteral("nand_directory")),
                           true);
}

} // namespace
#endif

void InitializeConfiguredUserPaths() {
    static_cast<void>(FileUtil::GetUserPath(FileUtil::UserPath::UserDir));
    FileUtil::ResetUserPath(FileUtil::UserPath::ConfigDir);
    FileUtil::ResetUserPath(FileUtil::UserPath::SDMCDir);
    FileUtil::ResetUserPath(FileUtil::UserPath::NANDDir);

#ifdef ENABLE_QT
    const auto config_directory = GetConfiguredConfigDirectory();
    ApplyConfiguredStorageDirectories(config_directory);
#endif
}
} // namespace Tests
