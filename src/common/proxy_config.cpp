// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <string_view>
#include "common/logging/log.h"
#include "common/proxy_config.h"

namespace Common {
namespace {

std::string GetEnvironment(const char* name) {
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string{};
}

bool HasControlCharacter(std::string_view value) {
    return std::any_of(value.begin(), value.end(), [](unsigned char ch) {
        return ch < 0x20 || ch == 0x7f;
    });
}

std::optional<ProxyConfig> ReadProxyConfig() {
    const auto host = GetEnvironment("AZAHAR_PROXY_HOST");
    if (host.empty()) {
        return std::nullopt;
    }

    const auto port_text = GetEnvironment("AZAHAR_PROXY_PORT");
    const auto username = GetEnvironment("AZAHAR_PROXY_USERNAME");
    const auto password = GetEnvironment("AZAHAR_PROXY_PASSWORD");
    unsigned int port = 8080;
    if (!port_text.empty()) {
        const auto end = port_text.data() + port_text.size();
        const auto parsed = std::from_chars(port_text.data(), end, port);
        if (parsed.ec != std::errc{} || parsed.ptr != end || port == 0 || port > 65535) {
            LOG_ERROR(Common, "Invalid AZAHAR_PROXY_PORT; proxy disabled");
            return std::nullopt;
        }
    }

    // Match the AC IPC buffer capacities, leaving one byte for the terminator.
    // Accept a bare hostname or IPv4 address rather than a URL with embedded credentials.
    if (host.size() >= 0x100 || host.find_first_of(" :/@?#") != std::string_view::npos ||
        username.size() >= 0x20 || password.size() >= 0x20 ||
        username.find(':') != std::string_view::npos ||
        (username.empty() && !password.empty()) || HasControlCharacter(host) ||
        HasControlCharacter(username) || HasControlCharacter(password)) {
        LOG_ERROR(Common, "Invalid AZAHAR proxy configuration; proxy disabled");
        return std::nullopt;
    }

    return ProxyConfig{host, static_cast<u16>(port), username, password};
}

} // namespace

const std::optional<ProxyConfig>& GetHttpProxy() {
    static const auto proxy = ReadProxyConfig();
    return proxy;
}

} // namespace Common
