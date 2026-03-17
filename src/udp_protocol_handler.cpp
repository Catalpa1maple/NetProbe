#include "netprobe/core/interfaces.hpp"
#include "netprobe/core/types.hpp"

namespace netprobe::core {

// Placeholder implementation - will be implemented in later tasks
class UdpProtocolHandler : public IProtocolHandler {
public:
    expected<void, NetworkError> initialize() override {
        return {};
    }
    
    expected<void, NetworkError> shutdown() override {
        return {};
    }
    
    bool isActive() const override {
        return false;
    }
    
    expected<size_t, NetworkError> send(
        const std::span<const std::byte>& data,
        const NetworkEndpoint& endpoint) override {
        return 0;
    }
    
    expected<NetworkMessage, NetworkError> receive(
        std::chrono::milliseconds timeout) override {
        return unexpected(NetworkError{
            .code = NetworkErrorCode::PROTOCOL_ERROR,
            .message = "Not implemented",
            .systemErrorCode = std::nullopt
        });
    }
};

} // namespace netprobe::core