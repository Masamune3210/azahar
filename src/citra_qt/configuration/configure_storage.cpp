// Copyright 2021-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QUrl>
#include "citra_qt/configuration/config.h"
#include "citra_qt/configuration/configure_storage.h"
#include "common/file_util.h"
#include "common/settings.h"
#include "ui_configure_storage.h"

ConfigureStorage::ConfigureStorage(bool is_powered_on_, QWidget* parent)
    : QWidget(parent), ui(std::make_unique<Ui::ConfigureStorage>()), is_powered_on{is_powered_on_} {
    ui->setupUi(this);
    directories = QtConfig::GetConfiguredDirectories();
    for (const auto& info : QtConfig::directories) {
        ui->directory_type->addItem(tr(info.label));
    }
    SetConfiguration();

    connect(ui->directory_type, &QComboBox::currentIndexChanged, this,
            [this](int) { UpdateDirectoryDisplay(); });
    connect(ui->open_config_dir, &QPushButton::clicked, this, [this]() {
        const QString directory = directories.at(ui->directory_type->currentIndex());
        QDesktopServices::openUrl(QUrl::fromLocalFile(
            directory.isEmpty()
                ? QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir))
                : directory));
    });
    connect(ui->change_config_dir, &QPushButton::clicked, this, [this]() {
        const int index = ui->directory_type->currentIndex();
        const QString path = QFileDialog::getExistingDirectory(
            this, tr("Select Directory"),
            directories.at(index).isEmpty()
                ? QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir))
                : directories.at(index),
            QFileDialog::ShowDirsOnly);
        if (!path.isEmpty()) {
            directories[index] = QDir::cleanPath(path);
            UpdateDirectoryDisplay();
        }
    });
    connect(ui->default_config_dir, &QPushButton::clicked, this, [this]() {
        const int index = ui->directory_type->currentIndex();
        directories[index] = QString::fromStdString(FileUtil::GetDefaultUserPath(
            QtConfig::directories.at(static_cast<std::size_t>(index)).path));
        UpdateDirectoryDisplay();
    });

    connect(ui->open_nand_dir, &QPushButton::clicked, []() {
        QString path = QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir));
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });

    connect(ui->change_nand_dir, &QPushButton::clicked, this, [this]() {
        ui->change_nand_dir->setEnabled(false);
        const QString dir_path = QFileDialog::getExistingDirectory(
            this, tr("Select NAND Directory"),
            QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir)),
            QFileDialog::ShowDirsOnly);
        if (!dir_path.isEmpty()) {
            FileUtil::UpdateUserPath(FileUtil::UserPath::NANDDir, dir_path.toStdString());
            SetConfiguration();
        }
        ui->change_nand_dir->setEnabled(true);
    });

    connect(ui->open_sdmc_dir, &QPushButton::clicked, []() {
        QString path = QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir));
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });

    connect(ui->change_sdmc_dir, &QPushButton::clicked, this, [this]() {
        ui->change_sdmc_dir->setEnabled(false);
        const QString dir_path = QFileDialog::getExistingDirectory(
            this, tr("Select SDMC Directory"),
            QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir)),
            QFileDialog::ShowDirsOnly);
        if (!dir_path.isEmpty()) {
            FileUtil::UpdateUserPath(FileUtil::UserPath::SDMCDir, dir_path.toStdString());
            SetConfiguration();
        }
        ui->change_sdmc_dir->setEnabled(true);
    });

    connect(ui->toggle_virtual_sd, &QCheckBox::clicked, this, [this]() {
        ApplyConfiguration();
        SetConfiguration();
    });
    connect(ui->toggle_custom_storage, &QCheckBox::clicked, this, [this]() {
        ApplyConfiguration();
        SetConfiguration();
    });
}

ConfigureStorage::~ConfigureStorage() = default;

void ConfigureStorage::UpdateDirectoryDisplay() {
    const int directory_index = ui->directory_type->currentIndex();
    const QString directory = directories.at(directory_index);
    ui->config_dir_path->setText(directory.isEmpty() ? tr("Default (SDMC)")
                                                   : QDir::cleanPath(directory));
    const QString effective_directory =
        directory.isEmpty()
            ? QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir))
            : directory;
    ui->open_config_dir->setEnabled(QFileInfo(effective_directory).isDir());
}

void ConfigureStorage::SetConfiguration() {
    UpdateDirectoryDisplay();
    ui->nand_group->setVisible(Settings::values.use_custom_storage.GetValue());
    QString nand_path = QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir));
    ui->nand_dir_path->setText(nand_path);
    ui->open_nand_dir->setEnabled(!nand_path.isEmpty());

    ui->sdmc_group->setVisible(Settings::values.use_virtual_sd &&
                               Settings::values.use_custom_storage);
    QString sdmc_path = QString::fromStdString(FileUtil::GetUserPath(FileUtil::UserPath::SDMCDir));
    ui->sdmc_dir_path->setText(sdmc_path);
    ui->open_sdmc_dir->setEnabled(!sdmc_path.isEmpty());

    ui->toggle_virtual_sd->setChecked(Settings::values.use_virtual_sd.GetValue());
    ui->toggle_custom_storage->setChecked(Settings::values.use_custom_storage.GetValue());
    ui->toggle_compress_cia->setChecked(Settings::values.compress_cia_installs.GetValue());
    ui->async_fs_operations->setChecked(Settings::values.async_fs_operations.GetValue());

    ui->storage_group->setEnabled(!is_powered_on);
}

void ConfigureStorage::ApplyConfiguration() {
    Settings::values.use_virtual_sd = ui->toggle_virtual_sd->isChecked();
    Settings::values.use_custom_storage = ui->toggle_custom_storage->isChecked();
    Settings::values.compress_cia_installs = ui->toggle_compress_cia->isChecked();
    Settings::values.async_fs_operations = ui->async_fs_operations->isChecked();

    if (!Settings::values.use_custom_storage) {
        FileUtil::UpdateUserPath(FileUtil::UserPath::NANDDir,
                                 GetDefaultUserPath(FileUtil::UserPath::NANDDir));
        FileUtil::UpdateUserPath(FileUtil::UserPath::SDMCDir,
                                 GetDefaultUserPath(FileUtil::UserPath::SDMCDir));
    }
}

bool ConfigureStorage::ApplyDirectories() {
    const auto previous_directories = QtConfig::GetConfiguredDirectories();
    if (previous_directories == directories) {
        return true;
    }

    for (std::size_t i = 0; i < QtConfig::directories.size(); ++i) {
        if (QtConfig::directories[i].path != FileUtil::UserPath::SDMCSaveDataDir) {
            continue;
        }
        const auto index = static_cast<qsizetype>(i);
        if (previous_directories.at(index) == directories.at(index)) {
            break;
        }
        if (is_powered_on) {
            QMessageBox::critical(this, tr("Save Storage"),
                                  tr("Stop emulation before changing the save directory."));
            return false;
        }
        if (QMessageBox::question(
                this, tr("Change Save Storage"),
                tr("Existing saves and extdata are not moved automatically. Before starting a "
                   "game after restarting Azahar, close Azahar and copy the complete save "
                   "archives to the new location. Never overwrite a different save. "
                   "The active save location remains unchanged until restart. Continue?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            return false;
        }
        break;
    }

    if (QMessageBox::question(
            this, tr("Change User Data Directories"),
            tr("The selected directories will be used after restarting Azahar. Files are not "
               "copied or moved, and changes made in this session remain in the current "
               "directories. Continue?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return false;
    }
    QString error;
    if (!QtConfig::SetConfiguredDirectories(directories, error)) {
        QMessageBox::critical(this, tr("User Data Directories"), error);
        return false;
    }
    return true;
}

void ConfigureStorage::RetranslateUI() {
    ui->retranslateUi(this);
    for (std::size_t i = 0; i < QtConfig::directories.size(); ++i) {
        ui->directory_type->setItemText(static_cast<int>(i), tr(QtConfig::directories[i].label));
    }
}
