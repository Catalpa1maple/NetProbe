#pragma once

#include "netprobe/core/interfaces.hpp"
#include <memory>
#include <mutex>
#include <fstream>
#include <vector>
#include <string>
#include <chrono>

namespace netprobe {

/**
 * @brief Output destination for log messages
 */
enum class LogDestination {
    CONSOLE,  ///< Write to stdout (INFO and below) / stderr (WARN and above)
    FILE,     ///< Write to a file
    SYSLOG    ///< Write to the system log (POSIX only)
};

/**
 * @brief Configuration for a single log output sink
 */
struct LogSinkConfig {
    LogDestination destination{LogDestination::CONSOLE};
    std::string filePath;  ///< Only used when destination == FILE
    core::ILogger::Level minLevel{core::ILogger::Level::TRACE};
};

/**
 * @brief Concrete Logger implementation supporting multiple output destinations.
 *
 * Produces structured log lines in the format:
 *   [YYYY-MM-DD HH:MM:SS.mmm] [LEVEL] [context] message
 *
 * Thread-safe: all public methods are protected by an internal mutex.
 */
class Logger : public core::ILogger {
public:
    /**
     * @brief Construct a Logger with an optional context tag.
     * @param context  Short string identifying the component (e.g. "Server")
     */
    explicit Logger(std::string context = "");

    ~Logger() override;

    // ILogger interface
    void log(Level level, const std::string& message) override;
    void setLevel(Level level) override;
    Level getLevel() const override;

    /**
     * @brief Add an output sink.
     * @param config  Sink configuration (destination, optional file path, min level)
     * @return true on success; false if a FILE sink could not open its path
     */
    bool addSink(const LogSinkConfig& config);

    /**
     * @brief Remove all sinks (useful for reconfiguration in tests).
     */
    void clearSinks();

    /**
     * @brief Set the context tag used in every log line.
     */
    void setContext(const std::string& context);

private:
    struct Sink {
        LogDestination destination;
        std::ofstream fileStream;
        core::ILogger::Level minLevel;
    };

    std::string formatMessage(Level level, const std::string& message) const;
    static std::string levelToString(Level level);
    static std::string currentTimestamp();

    mutable std::mutex mutex_;
    Level currentLevel_{Level::INFO};
    std::string context_;
    std::vector<std::unique_ptr<Sink>> sinks_;
};

} // namespace netprobe
