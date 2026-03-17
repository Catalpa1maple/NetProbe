#include "test_helpers.hpp"
#include "netprobe/core/types.hpp"

namespace netprobe::core::test {

// Test helper implementations
NetworkEndpoint createTestEndpoint(const std::string& address, uint16_t port) {
    return NetworkEndpoint{.address = address, .port = port};
}

ClientConfig createTestClientConfig() {
    return ClientConfig{
        .target = createTestEndpoint("127.0.0.1", 8080),
        .interval = std::chrono::milliseconds(100),
        .packetSize = 1024,
        .maxPackets = 10,
        .duration = std::chrono::seconds(5),
        .persistentConnection = false
    };
}

ServerConfig createTestServerConfig() {
    return ServerConfig{
        .bindAddress = createTestEndpoint("127.0.0.1", 8080),
        .maxConnections = 100,
        .threadPoolSize = 4,
        .connectionTimeout = std::chrono::seconds(30),
        .bufferSize = 4096
    };
}

} // namespace netprobe::core::test