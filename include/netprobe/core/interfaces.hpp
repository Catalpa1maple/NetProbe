#pragma once

#include <memory>
#include <span>
#include <chrono>
#include <string>
#include <filesystem>
#include <future>
#include <functional>
#include <type_traits>
#include "expected.hpp"
#include "types.hpp"

namespace netprobe::core {

/**
 * @brief Base interface for all network operations
 */
class INetworkHandler {
public:
    virtual ~INetworkHandler() = default;
    
    /**
     * @brief Initialize the network handler
     * @return Success or error information
     */
    virtual expected<void, NetworkError> initialize() = 0;
    
    /**
     * @brief Shutdown the network handler gracefully
     * @return Success or error information
     */
    virtual expected<void, NetworkError> shutdown() = 0;
    
    /**
     * @brief Check if the handler is currently active
     * @return True if active, false otherwise
     */
    virtual bool isActive() const = 0;
};

/**
 * @brief Protocol-specific network handler interface
 */
class IProtocolHandler : public INetworkHandler {
public:
    /**
     * @brief Send data to a network endpoint
     * @param data Data to send
     * @param endpoint Target endpoint
     * @return Number of bytes sent or error
     */
    virtual expected<size_t, NetworkError> send(
        const std::span<const std::byte>& data,
        const NetworkEndpoint& endpoint) = 0;
    
    /**
     * @brief Receive data from the network
     * @param timeout Maximum time to wait for data
     * @return Received message or error
     */
    virtual expected<NetworkMessage, NetworkError> receive(
        std::chrono::milliseconds timeout) = 0;
};

/**
 * @brief Configuration management interface
 */
class IConfigurationManager {
public:
    virtual ~IConfigurationManager() = default;
    
    /**
     * @brief Load configuration from file
     * @param configPath Path to configuration file
     * @return Success or error information
     */
    virtual expected<void, ConfigError> loadFromFile(
        const std::filesystem::path& configPath) = 0;
    
    /**
     * @brief Load configuration from command line arguments
     * @param argc Argument count
     * @param argv Argument values
     * @return Success or error information
     */
    virtual expected<void, ConfigError> loadFromCommandLine(
        int argc, char* argv[]) = 0;
    
    /**
     * @brief Validate current configuration
     * @return Success or error information
     */
    virtual expected<void, ConfigError> validate() const = 0;
    
    /**
     * @brief Get a typed configuration value by key
     * @param key Configuration key
     * @return Typed value or error information
     */
    template<typename T>
    expected<T, ConfigError> getValue(const std::string& key) const {
        auto result = getRawValue(key);
        if (!result) {
            return unexpected(result.error());
        }
        if (auto* val = std::get_if<T>(&result.value())) {
            return *val;
        }
        return unexpected(ConfigError{
            .code = ConfigErrorCode::INVALID_VALUE_TYPE,
            .message = "Type mismatch for key: " + key,
            .fieldName = key
        });
    }

protected:
    /**
     * @brief Get raw configuration value by key (implemented by subclasses)
     * @param key Configuration key
     * @return Raw ConfigValue variant or error
     */
    virtual expected<ConfigValue, ConfigError> getRawValue(
        const std::string& key) const = 0;
};

/**
 * @brief Metrics collection interface
 */
class IMetricsCollector {
public:
    virtual ~IMetricsCollector() = default;
    
    /**
     * @brief Record latency measurement
     * @param latency Measured latency
     */
    virtual void recordLatency(std::chrono::microseconds latency) = 0;
    
    /**
     * @brief Record throughput measurement
     * @param bytes Number of bytes transferred
     * @param duration Time taken for transfer
     */
    virtual void recordThroughput(size_t bytes, std::chrono::milliseconds duration) = 0;
    
    /**
     * @brief Record error occurrence
     * @param errorType Type of error that occurred
     */
    virtual void recordError(const std::string& errorType) = 0;
    
    /**
     * @brief Get current metrics snapshot
     * @return Current metrics data
     */
    virtual MetricsSnapshot getSnapshot() const = 0;
    
    /**
     * @brief Export metrics to file
     * @param outputPath Output file path
     * @param format Export format
     * @return Success or error information
     */
    virtual expected<void, MetricsError> exportToFile(
        const std::filesystem::path& outputPath,
        MetricsFormat format) const = 0;
};

/**
 * @brief Logging interface
 */
class ILogger {
public:
    enum class Level {
        TRACE = 0,
        DEBUG = 1,
        INFO = 2,
        WARN = 3,
        ERROR = 4,
        FATAL = 5
    };
    
    virtual ~ILogger() = default;
    
    /**
     * @brief Log a message at specified level
     * @param level Log level
     * @param message Message to log
     */
    virtual void log(Level level, const std::string& message) = 0;
    
    /**
     * @brief Set minimum log level
     * @param level Minimum level to log
     */
    virtual void setLevel(Level level) = 0;
    
    /**
     * @brief Get current log level
     * @return Current minimum log level
     */
    virtual Level getLevel() const = 0;
    
    // Convenience methods
    void trace(const std::string& message) { log(Level::TRACE, message); }
    void debug(const std::string& message) { log(Level::DEBUG, message); }
    void info(const std::string& message) { log(Level::INFO, message); }
    void warn(const std::string& message) { log(Level::WARN, message); }
    void error(const std::string& message) { log(Level::ERROR, message); }
    void fatal(const std::string& message) { log(Level::FATAL, message); }
};

/**
 * @brief Thread pool interface
 */
class IThreadPool {
public:
    virtual ~IThreadPool() = default;
    
    /**
     * @brief Submit a callable task to the thread pool
     * @param f Callable to execute
     * @param args Arguments to forward to the callable
     * @return Future holding the result of the callable
     */
    template<typename F, typename... Args>
    auto submit(F&& f, Args&&... args)
        -> std::future<std::invoke_result_t<F, Args...>> {
        using ReturnType = std::invoke_result_t<F, Args...>;
        auto task = std::make_shared<std::packaged_task<ReturnType()>>(
            std::bind(std::forward<F>(f), std::forward<Args>(args)...));
        std::future<ReturnType> result = task->get_future();
        enqueue([task]() { (*task)(); });
        return result;
    }
    
    /**
     * @brief Resize the thread pool
     * @param newSize New number of threads
     */
    virtual void resize(size_t newSize) = 0;
    
    /**
     * @brief Get current thread pool size
     * @return Number of threads in pool
     */
    virtual size_t size() const = 0;
    
    /**
     * @brief Check if thread pool is running
     * @return True if running, false otherwise
     */
    virtual bool isRunning() const = 0;
    
    /**
     * @brief Stop the thread pool gracefully
     */
    virtual void stop() = 0;
    
    /**
     * @brief Get thread pool statistics
     * @return Current statistics snapshot
     */
    virtual ThreadPoolStats getStats() const = 0;

protected:
    /**
     * @brief Enqueue a type-erased task (implemented by subclasses)
     * @param task Task to enqueue
     */
    virtual void enqueue(std::function<void()> task) = 0;
};

} // namespace netprobe::core