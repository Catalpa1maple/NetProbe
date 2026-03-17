#pragma once

#include <gmock/gmock.h>
#include "netprobe/core/interfaces.hpp"
#include "netprobe/core/types.hpp"

namespace netprobe::core::test {

// Type aliases to avoid comma issues in MOCK_METHOD
using ExpectedVoidNetworkError = expected<void, NetworkError>;
using ExpectedSizeNetworkError = expected<size_t, NetworkError>;
using ExpectedNetworkMessage = expected<NetworkMessage, NetworkError>;
using ExpectedVoidMetricsError = expected<void, MetricsError>;

// Mock implementations for testing
class MockProtocolHandler : public IProtocolHandler {
public:
    MOCK_METHOD(ExpectedVoidNetworkError, initialize, (), (override));
    MOCK_METHOD(ExpectedVoidNetworkError, shutdown, (), (override));
    MOCK_METHOD(bool, isActive, (), (const, override));
    MOCK_METHOD(ExpectedSizeNetworkError, send, 
                (const std::span<const std::byte>&, const NetworkEndpoint&), (override));
    MOCK_METHOD(ExpectedNetworkMessage, receive, 
                (std::chrono::milliseconds), (override));
};

class MockLogger : public ILogger {
public:
    MOCK_METHOD(void, log, (Level, const std::string&), (override));
    MOCK_METHOD(void, setLevel, (Level), (override));
    MOCK_METHOD(Level, getLevel, (), (const, override));
};

class MockMetricsCollector : public IMetricsCollector {
public:
    MOCK_METHOD(void, recordLatency, (std::chrono::microseconds), (override));
    MOCK_METHOD(void, recordThroughput, (size_t, std::chrono::milliseconds), (override));
    MOCK_METHOD(void, recordError, (const std::string&), (override));
    MOCK_METHOD(MetricsSnapshot, getSnapshot, (), (const, override));
    MOCK_METHOD(ExpectedVoidMetricsError, exportToFile, 
                (const std::filesystem::path&, MetricsFormat), (const, override));
};

} // namespace netprobe::core::test