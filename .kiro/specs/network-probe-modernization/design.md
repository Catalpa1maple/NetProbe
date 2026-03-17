# Design Document: Network Probe Modernization

## Overview

This design transforms a legacy C++ network probing tool into a production-ready application using modern C++17/20 practices. The modernization focuses on creating a modular, cross-platform architecture that maintains all existing functionality while adding comprehensive error handling, logging, testing, and performance monitoring capabilities.

The design employs RAII principles, smart pointers, and modern C++ idioms to ensure memory safety and thread safety. The architecture separates concerns through well-defined interfaces and uses industry-standard patterns for network programming, configuration management, and build systems.

## Architecture

### High-Level Architecture

The system follows a layered architecture with clear separation of concerns:

```mermaid
graph TB
    subgraph "Application Layer"
        CLI[Command Line Interface]
        Config[Configuration Manager]
    end
    
    subgraph "Core Layer"
        Client[Network Client Module]
        Server[Network Server Module]
        Metrics[Metrics Collector]
        Logger[Logging System]
    end
    
    subgraph "Infrastructure Layer"
        TCP[TCP Protocol Handler]
        UDP[UDP Protocol Handler]
        ThreadPool[Thread Pool Manager]
        Timer[Timer System]
    end
    
    subgraph "Platform Layer"
        Socket[Socket Abstraction]
        FileSystem[File System Abstraction]
        Threading[Threading Abstraction]
    end
    
    CLI --> Config
    CLI --> Client
    CLI --> Server
    Client --> TCP
    Client --> UDP
    Client --> Metrics
    Server --> TCP
    Server --> UDP
    Server --> ThreadPool
    Server --> Metrics
    TCP --> Socket
    UDP --> Socket
    ThreadPool --> Threading
    Metrics --> Logger
    Logger --> FileSystem
```

### Design Principles

1. **RAII (Resource Acquisition Is Initialization)**: All resources are managed through object lifetimes
2. **Single Responsibility**: Each class has one clear purpose
3. **Dependency Injection**: Dependencies are injected rather than created internally
4. **Interface Segregation**: Small, focused interfaces rather than large monolithic ones
5. **Cross-Platform Abstraction**: Platform-specific code is isolated behind common interfaces

## Components and Interfaces

### Core Interfaces

```cpp
// Base interface for all network operations
class INetworkHandler {
public:
    virtual ~INetworkHandler() = default;
    virtual std::expected<void, NetworkError> initialize() = 0;
    virtual std::expected<void, NetworkError> shutdown() = 0;
    virtual bool isActive() const = 0;
};

// Protocol-specific handlers
class IProtocolHandler : public INetworkHandler {
public:
    virtual std::expected<size_t, NetworkError> send(
        const std::span<const std::byte>& data,
        const NetworkEndpoint& endpoint) = 0;
    virtual std::expected<NetworkMessage, NetworkError> receive(
        std::chrono::milliseconds timeout) = 0;
};

// Configuration management interface
class IConfigurationManager {
public:
    virtual ~IConfigurationManager() = default;
    virtual std::expected<void, ConfigError> loadFromFile(
        const std::filesystem::path& configPath) = 0;
    virtual std::expected<void, ConfigError> loadFromCommandLine(
        int argc, char* argv[]) = 0;
    virtual std::expected<void, ConfigError> validate() const = 0;
    
    template<typename T>
    std::expected<T, ConfigError> getValue(const std::string& key) const;
};

// Metrics collection interface
class IMetricsCollector {
public:
    virtual ~IMetricsCollector() = default;
    virtual void recordLatency(std::chrono::microseconds latency) = 0;
    virtual void recordThroughput(size_t bytes, std::chrono::milliseconds duration) = 0;
    virtual void recordError(const std::string& errorType) = 0;
    virtual MetricsSnapshot getSnapshot() const = 0;
    virtual std::expected<void, MetricsError> exportToFile(
        const std::filesystem::path& outputPath, 
        MetricsFormat format) const = 0;
};
```

### Network Client Module

The client module handles all outbound network operations with support for multiple modes:

```cpp
class NetworkClient {
public:
    enum class Mode { SEND, RECV, RESPONSE };
    
    NetworkClient(
        std::unique_ptr<IProtocolHandler> protocolHandler,
        std::shared_ptr<IMetricsCollector> metricsCollector,
        std::shared_ptr<ILogger> logger);
    
    std::expected<void, ClientError> initialize(const ClientConfig& config);
    std::expected<void, ClientError> run(Mode mode);
    std::expected<void, ClientError> shutdown();
    
private:
    std::expected<void, ClientError> runSendMode();
    std::expected<void, ClientError> runReceiveMode();
    std::expected<void, ClientError> runResponseMode();
    
    std::unique_ptr<IProtocolHandler> protocolHandler_;
    std::shared_ptr<IMetricsCollector> metricsCollector_;
    std::shared_ptr<ILogger> logger_;
    ClientConfig config_;
    std::atomic<bool> shouldStop_{false};
};
```

### Network Server Module

The server module manages concurrent connections using a modern thread pool:

```cpp
class NetworkServer {
public:
    NetworkServer(
        std::unique_ptr<IProtocolHandler> protocolHandler,
        std::unique_ptr<IThreadPool> threadPool,
        std::shared_ptr<IMetricsCollector> metricsCollector,
        std::shared_ptr<ILogger> logger);
    
    std::expected<void, ServerError> initialize(const ServerConfig& config);
    std::expected<void, ServerError> start();
    std::expected<void, ServerError> stop();
    
    ServerStats getStats() const;
    
private:
    void acceptLoop();
    void handleConnection(std::unique_ptr<IConnection> connection);
    
    std::unique_ptr<IProtocolHandler> protocolHandler_;
    std::unique_ptr<IThreadPool> threadPool_;
    std::shared_ptr<IMetricsCollector> metricsCollector_;
    std::shared_ptr<ILogger> logger_;
    ServerConfig config_;
    std::atomic<bool> isRunning_{false};
    std::jthread acceptThread_;
};
```

### Thread Pool Implementation

Modern thread pool using C++20 features:

```cpp
class ThreadPool : public IThreadPool {
public:
    explicit ThreadPool(size_t initialThreads = std::thread::hardware_concurrency());
    ~ThreadPool();
    
    template<typename F, typename... Args>
    auto submit(F&& f, Args&&... args) 
        -> std::future<std::invoke_result_t<F, Args...>>;
    
    void resize(size_t newSize);
    size_t size() const;
    ThreadPoolStats getStats() const;
    
private:
    void workerLoop();
    
    std::vector<std::jthread> workers_;
    std::queue<std::packaged_task<void()>> tasks_;
    std::mutex tasksMutex_;
    std::condition_variable condition_;
    std::atomic<bool> stop_{false};
    mutable std::shared_mutex statsMutex_;
    ThreadPoolStats stats_;
};
```

### Protocol Handlers

Separate implementations for TCP and UDP with common interface:

```cpp
class TcpProtocolHandler : public IProtocolHandler {
public:
    explicit TcpProtocolHandler(std::shared_ptr<ILogger> logger);
    
    std::expected<void, NetworkError> initialize() override;
    std::expected<void, NetworkError> shutdown() override;
    std::expected<size_t, NetworkError> send(
        const std::span<const std::byte>& data,
        const NetworkEndpoint& endpoint) override;
    std::expected<NetworkMessage, NetworkError> receive(
        std::chrono::milliseconds timeout) override;
    
    // TCP-specific methods
    std::expected<void, NetworkError> bind(const NetworkEndpoint& endpoint);
    std::expected<void, NetworkError> listen(int backlog = SOMAXCONN);
    std::expected<std::unique_ptr<IConnection>, NetworkError> accept();
    
private:
    std::shared_ptr<ILogger> logger_;
    SocketHandle socket_;
    bool isInitialized_{false};
};

class UdpProtocolHandler : public IProtocolHandler {
public:
    explicit UdpProtocolHandler(std::shared_ptr<ILogger> logger);
    
    std::expected<void, NetworkError> initialize() override;
    std::expected<void, NetworkError> shutdown() override;
    std::expected<size_t, NetworkError> send(
        const std::span<const std::byte>& data,
        const NetworkEndpoint& endpoint) override;
    std::expected<NetworkMessage, NetworkError> receive(
        std::chrono::milliseconds timeout) override;
    
    std::expected<void, NetworkError> bind(const NetworkEndpoint& endpoint);
    
private:
    std::shared_ptr<ILogger> logger_;
    SocketHandle socket_;
    bool isInitialized_{false};
};
```

### Configuration Management

Hierarchical configuration system supporting multiple sources:

```cpp
class ConfigurationManager : public IConfigurationManager {
public:
    ConfigurationManager();
    
    std::expected<void, ConfigError> loadFromFile(
        const std::filesystem::path& configPath) override;
    std::expected<void, ConfigError> loadFromCommandLine(
        int argc, char* argv[]) override;
    std::expected<void, ConfigError> validate() const override;
    
    template<typename T>
    std::expected<T, ConfigError> getValue(const std::string& key) const;
    
    void setDefault(const std::string& key, const ConfigValue& value);
    
private:
    std::map<std::string, ConfigValue> config_;
    std::map<std::string, ConfigValue> defaults_;
    std::vector<ConfigValidator> validators_;
    
    std::expected<void, ConfigError> parseJsonFile(
        const std::filesystem::path& path);
    std::expected<void, ConfigError> parseCommandLine(int argc, char* argv[]);
};
```

## Data Models

### Core Data Structures

```cpp
// Network endpoint representation
struct NetworkEndpoint {
    std::string address;
    uint16_t port;
    
    static std::expected<NetworkEndpoint, ParseError> fromString(
        const std::string& endpointStr);
    std::string toString() const;
    
    bool operator==(const NetworkEndpoint& other) const = default;
    auto operator<=>(const NetworkEndpoint& other) const = default;
};

// Network message with metadata
struct NetworkMessage {
    std::vector<std::byte> data;
    NetworkEndpoint source;
    std::chrono::system_clock::time_point timestamp;
    size_t size() const { return data.size(); }
};

// Configuration value variant
using ConfigValue = std::variant<
    std::string, 
    int64_t, 
    double, 
    bool, 
    std::vector<std::string>
>;

// Error types using modern error handling
enum class NetworkErrorCode {
    CONNECTION_FAILED,
    TIMEOUT,
    INVALID_ADDRESS,
    SOCKET_ERROR,
    PROTOCOL_ERROR
};

struct NetworkError {
    NetworkErrorCode code;
    std::string message;
    std::optional<int> systemErrorCode;
    
    static NetworkError fromSystemError(int errorCode);
    static NetworkError fromException(const std::exception& e);
};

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
```

### Memory Management Strategy

All dynamic memory is managed through RAII and smart pointers:

- **std::unique_ptr**: For exclusive ownership (protocol handlers, connections)
- **std::shared_ptr**: For shared resources (loggers, metrics collectors)
- **std::weak_ptr**: For breaking circular dependencies
- **Custom deleters**: For platform-specific resource cleanup
- **Stack allocation**: Preferred for short-lived objects
- **std::vector**: For dynamic arrays instead of raw arrays

## Correctness Properties

*A property is a characteristic or behavior that should hold true across all valid executions of a system—essentially, a formal statement about what the system should do. Properties serve as the bridge between human-readable specifications and machine-verifiable correctness guarantees.*

Based on the prework analysis, the following properties validate the functional requirements of the modernized network probe system:

### Property 1: Client Mode Operations
*For any* valid client configuration and network target, the client module should successfully execute the specified operation mode (SEND, RECV, or RESPONSE) and complete without errors when network conditions are normal.
**Validates: Requirements 3.1, 3.2, 3.3**

### Property 2: Protocol Support Universality  
*For any* client operation mode and valid configuration, both TCP and UDP protocols should be supported and function correctly with equivalent behavior patterns.
**Validates: Requirements 3.4**

### Property 3: Packet Size Configuration Flexibility
*For any* packet size between 1 byte and 64KB, the client module should successfully create and transmit packets of the specified size without corruption or truncation.
**Validates: Requirements 3.5**

### Property 4: Transmission Rate Accuracy
*For any* configured transmission rate and timing interval, the actual transmission timing should be within 5% of the specified rate under normal system load conditions.
**Validates: Requirements 3.6**

### Property 5: TCP Connection Persistence
*For any* TCP client configuration with persistence enabled, subsequent operations should reuse existing connections rather than creating new ones, until explicitly closed or connection fails.
**Validates: Requirements 3.7**

### Property 6: Concurrent Connection Handling
*For any* number of concurrent connections up to the configured maximum, the server module should handle all connections simultaneously without blocking or dropping valid requests.
**Validates: Requirements 4.1, 4.2**

### Property 7: Dynamic Thread Scaling
*For any* server load pattern, the thread pool should scale the number of active threads appropriately, increasing under high load and decreasing during idle periods within configured bounds.
**Validates: Requirements 4.4**

### Property 8: Connection Limit Enforcement
*For any* configured maximum connection limit, the server should reject new connections once the limit is reached and accept new connections when existing ones are closed.
**Validates: Requirements 4.6**

### Property 9: Graceful Resource Cleanup
*For any* connection lifecycle (normal close, timeout, or error), all associated resources should be properly cleaned up without memory leaks or dangling references.
**Validates: Requirements 4.5, 11.5**

### Property 10: Logging Configuration and Output
*For any* configured logging severity level and output destination, only messages at or above the specified severity should appear in the designated output location with proper formatting.
**Validates: Requirements 7.1, 7.5, 7.6**

### Property 11: Error Handling Robustness
*For any* network error condition or resource failure, the system should handle the error gracefully, provide meaningful error messages, and continue operating without crashing.
**Validates: Requirements 7.2, 7.3, 7.4**

### Property 12: Metrics Collection Accuracy
*For any* network operation performed, the metrics collector should accurately record timing, throughput, and error statistics with microsecond precision for timing measurements.
**Validates: Requirements 8.1, 8.2, 8.3, 8.4**

### Property 13: Metrics Export Consistency
*For any* collected metrics data, exporting to different formats (JSON, CSV) should preserve all data accuracy and completeness with format-appropriate structure.
**Validates: Requirements 8.6**

### Property 14: Configuration Source Priority
*For any* configuration parameter specified in multiple sources (command line, config file, environment variables), the highest priority source should take precedence according to the defined hierarchy: command line > environment variables > config file > defaults.
**Validates: Requirements 9.1, 9.2, 9.4, 9.5**

### Property 15: Configuration Validation Completeness
*For any* invalid configuration value or missing required parameter, the configuration manager should detect the issue and provide a specific, actionable error message before system initialization.
**Validates: Requirements 9.3**

### Property 16: Runtime Configuration Safety
*For any* runtime configuration change, only safe parameters should be modifiable, and changes should take effect without disrupting ongoing operations or causing system instability.
**Validates: Requirements 9.6**

### Property 17: Memory Leak Prevention
*For any* sequence of operations including normal execution, error conditions, and shutdown scenarios, the system should not exhibit memory leaks as measured by memory profiling tools.
**Validates: Requirements 11.1**

### Property 18: Input Validation Security
*For any* user-provided input (configuration values, network data, command line arguments), the system should validate inputs and reject malicious or malformed data without buffer overflows or security vulnerabilities.
**Validates: Requirements 11.6**

## Error Handling

The system implements comprehensive error handling using modern C++ error handling patterns:

### Error Handling Strategy

1. **std::expected<T, E>**: Primary error handling mechanism for recoverable errors
2. **Exceptions**: Reserved for truly exceptional circumstances (programming errors, system failures)
3. **Error Codes**: Structured error information with context
4. **Logging Integration**: All errors are logged with appropriate severity levels

### Error Categories

```cpp
// Network-related errors
enum class NetworkErrorCode {
    CONNECTION_FAILED,
    TIMEOUT,
    INVALID_ADDRESS,
    SOCKET_ERROR,
    PROTOCOL_ERROR,
    PERMISSION_DENIED,
    RESOURCE_EXHAUSTED
};

// Configuration errors
enum class ConfigErrorCode {
    FILE_NOT_FOUND,
    PARSE_ERROR,
    VALIDATION_FAILED,
    MISSING_REQUIRED_FIELD,
    INVALID_VALUE_TYPE,
    INVALID_VALUE_RANGE
};

// System errors
enum class SystemErrorCode {
    MEMORY_ALLOCATION_FAILED,
    THREAD_CREATION_FAILED,
    FILE_SYSTEM_ERROR,
    PERMISSION_ERROR
};
```

### Error Recovery Patterns

1. **Retry with Exponential Backoff**: For transient network errors
2. **Circuit Breaker**: For persistent service failures
3. **Graceful Degradation**: Continue with reduced functionality when possible
4. **Resource Cleanup**: Ensure proper cleanup in all error paths

### Error Propagation

```cpp
// Example error handling pattern
std::expected<void, NetworkError> NetworkClient::sendPacket(
    const std::span<const std::byte>& data) {
    
    auto result = protocolHandler_->send(data, config_.target);
    if (!result) {
        logger_->error("Failed to send packet: {}", result.error().message);
        metricsCollector_->recordError("send_failure");
        return std::unexpected(result.error());
    }
    
    metricsCollector_->recordSuccess("packet_sent");
    return {};
}
```

## Testing Strategy

The testing strategy employs a dual approach combining unit tests for specific scenarios and property-based tests for comprehensive validation:

### Unit Testing Framework

- **Framework**: Google Test (gtest) for C++ unit testing
- **Mocking**: Google Mock (gmock) for dependency mocking
- **Coverage**: Minimum 80% code coverage requirement
- **Integration**: Automated execution in CMake build system

### Property-Based Testing Framework

- **Framework**: RapidCheck for C++ property-based testing
- **Configuration**: Minimum 100 iterations per property test
- **Randomization**: Comprehensive input generation for robust testing
- **Integration**: Each property test references its design document property

### Test Organization

```cpp
// Unit test example
TEST(NetworkClientTest, SendModeTransmitsPackets) {
    auto mockHandler = std::make_unique<MockProtocolHandler>();
    auto mockMetrics = std::make_shared<MockMetricsCollector>();
    auto mockLogger = std::make_shared<MockLogger>();
    
    EXPECT_CALL(*mockHandler, send(_, _))
        .WillOnce(Return(std::expected<size_t, NetworkError>(1024)));
    
    NetworkClient client(std::move(mockHandler), mockMetrics, mockLogger);
    ClientConfig config{.target = {"127.0.0.1", 8080}};
    
    ASSERT_TRUE(client.initialize(config));
    EXPECT_TRUE(client.run(NetworkClient::Mode::SEND));
}

// Property-based test example
TEST(NetworkClientProperties, PacketSizeFlexibility) {
    // Feature: network-probe-modernization, Property 3: Packet Size Configuration Flexibility
    rc::check("packet sizes from 1 to 64KB work correctly", [](size_t packetSize) {
        RC_PRE(packetSize >= 1 && packetSize <= 65536);
        
        auto client = createTestClient();
        ClientConfig config{.packetSize = packetSize};
        
        RC_ASSERT(client.initialize(config));
        RC_ASSERT(client.run(NetworkClient::Mode::SEND));
        
        auto metrics = client.getMetrics();
        RC_ASSERT(metrics.averagePacketSize == packetSize);
    });
}
```

### Test Categories

1. **Unit Tests**: Component isolation and specific behavior validation
   - Individual class functionality
   - Error condition handling
   - Edge case scenarios
   - Mock-based dependency testing

2. **Property Tests**: Universal behavior validation
   - Configuration flexibility across all valid inputs
   - Protocol behavior consistency
   - Resource management correctness
   - Performance characteristics

3. **Integration Tests**: Component interaction validation
   - End-to-end network operations
   - Multi-threaded scenarios
   - Cross-platform compatibility
   - Performance benchmarks

4. **System Tests**: Full system validation
   - Real network environment testing
   - Load testing and stress testing
   - Memory leak detection
   - Security vulnerability scanning

### Continuous Integration

- **Build Verification**: All tests must pass before merge
- **Performance Regression**: Automated performance benchmarking
- **Memory Analysis**: Valgrind integration for leak detection
- **Static Analysis**: Clang-tidy and cppcheck integration
- **Cross-Platform**: Testing on Linux, macOS, and Windows

The testing strategy ensures comprehensive validation of both specific behaviors and universal properties, providing confidence in the system's correctness and robustness across all supported scenarios.