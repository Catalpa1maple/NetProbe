#pragma once

#include <string>
#include <vector>
#include <map>
#include <chrono>
#include <variant>
#include <optional>
#include <functional>
#include <compare>
#include <thread>
#include "expected.hpp"

namespace netprobe::core {

// Error types
enum class NetworkErrorCode {
    CONNECTION_FAILED,
    TIMEOUT,
    INVALID_ADDRESS,
    SOCKET_ERROR,
    PROTOCOL_ERROR,
    PERMISSION_DENIED,
    RESOURCE_EXHAUSTED
};

enum class SystemErrorCode {
    MEMORY_ALLOCATION_FAILED,
    THREAD_CREATION_FAILED,
    FILE_SYSTEM_ERROR,
    PERMISSION_ERROR
};

struct SystemError {
    SystemErrorCode code;
    std::string message;
    std::optional<int> systemErrorCode;
};

struct NetworkError {
    NetworkErrorCode code;
    std::string message;
    std::optional<int> systemErrorCode;
    
    static NetworkError fromSystemError(int errorCode);
    static NetworkError fromException(const std::exception& e);
};

// Client and server error types (alias NetworkError for now, extensible later)
using ClientError = NetworkError;
using ServerError = NetworkError;

enum class ConfigErrorCode {
    FILE_NOT_FOUND,
    PARSE_ERROR,
    VALIDATION_FAILED,
    MISSING_REQUIRED_FIELD,
    INVALID_VALUE_TYPE,
    INVALID_VALUE_RANGE
};

struct ConfigError {
    ConfigErrorCode code;
    std::string message;
    std::optional<std::string> fieldName;
};

enum class MetricsErrorCode {
    EXPORT_FAILED,
    INVALID_FORMAT,
    FILE_WRITE_ERROR
};

struct MetricsError {
    MetricsErrorCode code;
    std::string message;
};

// Network data structures
struct NetworkEndpoint {
    std::string address;
    uint16_t port;
    
    static expected<NetworkEndpoint, NetworkError> fromString(
        const std::string& endpointStr);
    std::string toString() const;
    
    bool operator==(const NetworkEndpoint& other) const = default;
    auto operator<=>(const NetworkEndpoint& other) const = default;
};

struct NetworkMessage {
    std::vector<std::byte> data;
    NetworkEndpoint source;
    std::chrono::system_clock::time_point timestamp;
    
    size_t size() const { return data.size(); }
};

// Configuration types
using ConfigValue = std::variant<
    std::string,
    int64_t,
    double,
    bool,
    std::vector<std::string>
>;

// Metrics data structures
struct LatencyMetrics {
    std::chrono::microseconds min{std::chrono::microseconds::max()};
    std::chrono::microseconds max{std::chrono::microseconds::zero()};
    std::chrono::microseconds average{std::chrono::microseconds::zero()};
    std::chrono::microseconds p95{std::chrono::microseconds::zero()};
    std::chrono::microseconds p99{std::chrono::microseconds::zero()};
    size_t sampleCount{0};
};

struct ThroughputMetrics {
    double bytesPerSecond{0.0};
    double packetsPerSecond{0.0};
    size_t totalBytes{0};
    size_t totalPackets{0};
};

struct MetricsSnapshot {
    LatencyMetrics latency;
    ThroughputMetrics throughput;
    std::map<std::string, size_t> errorCounts;
    std::chrono::system_clock::time_point timestamp;
};

enum class MetricsFormat {
    JSON,
    CSV,
    XML
};

// Configuration structures
struct ClientConfig {
    NetworkEndpoint target;
    std::chrono::milliseconds interval{1000};
    size_t packetSize{1024};
    size_t maxPackets{0}; // 0 = unlimited
    std::chrono::seconds duration{0}; // 0 = unlimited
    bool persistentConnection{false};
};

struct ServerConfig {
    NetworkEndpoint bindAddress;
    size_t maxConnections{1000};
    size_t threadPoolSize{std::thread::hardware_concurrency()};
    std::chrono::seconds connectionTimeout{30};
    size_t bufferSize{8192};
};

// Thread pool statistics
struct ThreadPoolStats {
    size_t activeThreads{0};
    size_t queuedTasks{0};
    size_t completedTasks{0};
    std::chrono::microseconds averageTaskTime{0};
};

// Server runtime statistics
struct ServerStats {
    size_t activeConnections{0};
    size_t totalConnectionsAccepted{0};
    size_t totalConnectionsRejected{0};
    ThreadPoolStats threadPool;
    std::chrono::system_clock::time_point startTime;
};

// Configuration validator: returns nullopt on success, or an error message
using ConfigValidator = std::function<std::optional<std::string>(
    const std::string& key, const ConfigValue& value)>;

// Forward declaration for connection abstraction (implemented in later tasks)
class IConnection;

} // namespace netprobe::core