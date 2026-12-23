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
    u16 port;
    std::string username;
    std::string password;

    bool HasAuthentication() const {
        return !username.empty();
    }
};

// Read once, on first use, from the emulator's explicit environment settings.
const std::optional<ProxyConfig>& GetHttpProxy();

} // namespace Common
