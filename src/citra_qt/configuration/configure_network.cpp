// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <QIcon>
#include <QMessageBox>
#include <QtConcurrent/QtConcurrentRun>
#include "citra_qt/configuration/configure_network.h"
#include "citra_qt/uisettings.h"
#include "common/proxy_config.h"
#include "ui_configure_network.h"

ConfigureWeb::ConfigureWeb(QWidget* parent)
    : QWidget(parent), ui(std::make_unique<Ui::ConfigureWeb>()) {
    ui->setupUi(this);

#ifndef ENABLE_DISCORD_RPC
    ui->discord_group->setEnabled(false);
#endif
#ifndef ENABLE_WEB_SERVICE
    ui->web_api_url_lineedit->setEnabled(false);
    ui->token_lineedit->setEnabled(false);
#endif
    SetConfiguration();
}

ConfigureWeb::~ConfigureWeb() = default;

void ConfigureWeb::SetConfiguration() {

    ui->web_api_url_lineedit->setText(
        QString::fromStdString(Settings::values.web_api_url.GetValue()));
    ui->token_lineedit->setText(QString::fromStdString(Settings::values.network_token.GetValue()));

    const auto proxy = Common::GetStoredProxySettings();
    ui->http_proxy_group->setChecked(proxy.enabled);
    ui->proxy_host->setText(QString::fromStdString(proxy.config.host));
    ui->proxy_port->setValue(proxy.config.port == 0 ? 8080 : proxy.config.port);
    ui->proxy_username->setText(QString::fromStdString(proxy.config.username));
    ui->proxy_password->setText(QString::fromStdString(proxy.config.password));
    ui->proxy_override_label->setVisible(Common::HasHttpProxyEnvironmentOverride());

#ifdef ENABLE_DISCORD_RPC
    ui->toggle_discordrpc->setChecked(UISettings::values.enable_discord_presence.GetValue());
#endif
}

void ConfigureWeb::ApplyConfiguration() {
#ifdef ENABLE_DISCORD_RPC
    UISettings::values.enable_discord_presence = ui->toggle_discordrpc->isChecked();
#endif

    Settings::values.web_api_url = ui->web_api_url_lineedit->text().toStdString();
    Settings::values.network_token = ui->token_lineedit->text().toStdString();
    if (ValidateProxyConfiguration()) {
        Common::SetStoredProxySettings(GetProxySettings());
    }
}

Common::StoredProxySettings ConfigureWeb::GetProxySettings() const {
    return {ui->http_proxy_group->isChecked(),
            {ui->proxy_host->text().trimmed().toStdString(),
             static_cast<u16>(ui->proxy_port->value()), ui->proxy_username->text().toStdString(),
             ui->proxy_password->text().toStdString()}};
}

bool ConfigureWeb::ValidateProxyConfiguration() {
    const auto proxy = GetProxySettings();
    if (!proxy.enabled || Common::IsValidProxyConfig(proxy.config)) {
        return true;
    }
    QMessageBox::warning(this, tr("Invalid proxy settings"),
                         tr("Enter a hostname or IPv4 address without a scheme or port. "
                            "The username and password must each fit in 31 UTF-8 bytes; "
                            "a password requires a username, and usernames cannot contain a colon."));
    return false;
}

void ConfigureWeb::RetranslateUI() {
    ui->retranslateUi(this);
}
