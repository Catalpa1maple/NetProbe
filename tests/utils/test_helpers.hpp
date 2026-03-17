#pragma once

#include "netprobe/core/types.hpp"
#include <string>

namespace netprobe::core::test {

// Test helper functions
NetworkEndpoint createTestEndpoint(const std::string& address = "127.0.0.1", uint16_t port = 8080);
ClientConfig createTestClientConfig();
ServerConfig createTestServerConfig();

} // namespace netprobe::core::test