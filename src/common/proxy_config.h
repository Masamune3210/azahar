// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <optional>
#include <string>
#include "common/common_types.h"

namespace Common {

// A single HTTP forward proxy for both HTTP and HTTPS (CONNECT). Host-side configuration
// is intentionally not serialized into guest save states.
struct ProxyConfig {
    std::string host;
    u16 port = 8080;
    std::string username;
    std::string password;

    bool HasAuthentication() const {
        return !username.empty();
    }
};

struct StoredProxySettings {
    bool enabled = false;
    ProxyConfig config;
};

bool IsValidProxyConfig(const ProxyConfig& config);

// Persistent frontend settings, distinct from the process environment override.
// Copies are returned to keep concurrent HTTP worker requests independent of UI edits.
StoredProxySettings GetStoredProxySettings();
bool SetStoredProxySettings(StoredProxySettings settings);

// An explicitly configured environment proxy takes precedence over frontend settings.
bool HasHttpProxyEnvironmentOverride();
std::optional<ProxyConfig> GetHttpProxy();

} // namespace Common
