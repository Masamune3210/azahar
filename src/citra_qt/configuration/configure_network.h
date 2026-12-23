// Copyright 2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <memory>
#include <QWidget>

namespace Common {
struct StoredProxySettings;
}

namespace Ui {
class ConfigureWeb;
}

class ConfigureWeb : public QWidget {
    Q_OBJECT

public:
    explicit ConfigureWeb(QWidget* parent = nullptr);
    ~ConfigureWeb() override;

    void ApplyConfiguration();
    bool ValidateProxyConfiguration();
    void RetranslateUI();
    void SetConfiguration();

private:
    Common::StoredProxySettings GetProxySettings() const;
    std::unique_ptr<Ui::ConfigureWeb> ui;
};
