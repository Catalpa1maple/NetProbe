#include "netprobe/core/types.hpp"
#include <sstream>
#include <system_error>

namespace netprobe::core {

// NetworkError implementations
NetworkError NetworkError::fromSystemError(int errorCode) {
    std::error_code ec(errorCode, std::system_category());
    return NetworkError{
        .code = NetworkErrorCode::SOCKET_ERROR,
        .message = ec.message(),
        .systemErrorCode = errorCode
    };
}

NetworkError NetworkError::fromException(const std::exception& e) {
    return NetworkError{
        .code = NetworkErrorCode::PROTOCOL_ERROR,
        .message = e.what(),
        .systemErrorCode = std::nullopt
    };
}

// NetworkEndpoint implementations
expected<NetworkEndpoint, NetworkError> NetworkEndpoint::fromString(
    const std::string& endpointStr) {
    
    auto colonPos = endpointStr.find_last_of(':');
    if (colonPos == std::string::npos) {
        return unexpected(NetworkError{
            .code = NetworkErrorCode::INVALID_ADDRESS,
            .message = "Invalid endpoint format: missing port",
            .systemErrorCode = std::nullopt
        });
    }
    
    std::string address = endpointStr.substr(0, colonPos);
    std::string portStr = endpointStr.substr(colonPos + 1);
    
    try {
        int port = std::stoi(portStr);
        if (port < 1 || port > 65535) {
            return unexpected(NetworkError{
                .code = NetworkErrorCode::INVALID_ADDRESS,
                .message = "Port number out of range: " + portStr,
                .systemErrorCode = std::nullopt
            });
        }
        
        return NetworkEndpoint{
            .address = address,
            .port = static_cast<uint16_t>(port)
        };
    } catch (const std::exception& e) {
        return unexpected(NetworkError{
            .code = NetworkErrorCode::INVALID_ADDRESS,
            .message = "Invalid port number: " + portStr,
            .systemErrorCode = std::nullopt
        });
    }
}

std::string NetworkEndpoint::toString() const {
    return address + ":" + std::to_string(port);
}

} // namespace netprobe::core