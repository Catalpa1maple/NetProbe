#include "netprobe/logger.hpp"

#include <iostream>
#include <sstream>
#include <iomanip>
#include <ctime>
#include <array>

// Syslog is only available on POSIX systems
#if defined(__unix__) || defined(__APPLE__)
#  include <syslog.h>
#  define NETPROBE_HAS_SYSLOG 1
#else
#  define NETPROBE_HAS_SYSLOG 0
#endif

namespace netprobe {

// ---------------------------------------------------------------------------
// Construction / destruction
// ---------------------------------------------------------------------------

Logger::Logger(std::string context)
    : context_(std::move(context))
{
}

Logger::~Logger() = default;

// ---------------------------------------------------------------------------
// ILogger interface
// ---------------------------------------------------------------------------

void Logger::setLevel(Level level) {
    std::lock_guard<std::mutex> lock(mutex_);
    currentLevel_ = level;
}

core::ILogger::Level Logger::getLevel() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return currentLevel_;
}

void Logger::log(Level level, const std::string& message) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (level < currentLevel_) {
        return;
    }

    const std::string formatted = formatMessage(level, message);

    for (auto& sink : sinks_) {
        if (level < sink->minLevel) {
            continue;
        }

        switch (sink->destination) {
            case LogDestination::CONSOLE:
                if (level >= Level::WARN) {
                    std::cerr << formatted << '\n';
                } else {
                    std::cout << formatted << '\n';
                }
                break;

            case LogDestination::FILE:
                if (sink->fileStream.is_open()) {
                    sink->fileStream << formatted << '\n';
                    sink->fileStream.flush();
                }
                break;

            case LogDestination::SYSLOG:
#if NETPROBE_HAS_SYSLOG
                {
                    int priority = LOG_INFO;
                    switch (level) {
                        case Level::TRACE: priority = LOG_DEBUG;   break;
                        case Level::DEBUG: priority = LOG_DEBUG;   break;
                        case Level::INFO:  priority = LOG_INFO;    break;
                        case Level::WARN:  priority = LOG_WARNING; break;
                        case Level::ERROR: priority = LOG_ERR;     break;
                        case Level::FATAL: priority = LOG_CRIT;    break;
                    }
                    ::syslog(priority, "%s", formatted.c_str());
                }
#endif
                break;
        }
    }

    // If no sinks are configured, fall back to stdout/stderr so the logger
    // is always usable out of the box.
    if (sinks_.empty()) {
        if (level >= Level::WARN) {
            std::cerr << formatted << '\n';
        } else {
            std::cout << formatted << '\n';
        }
    }
}

// ---------------------------------------------------------------------------
// Sink management
// ---------------------------------------------------------------------------

bool Logger::addSink(const LogSinkConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);

    auto sink = std::make_unique<Sink>();
    sink->destination = config.destination;
    sink->minLevel    = config.minLevel;

    if (config.destination == LogDestination::FILE) {
        sink->fileStream.open(config.filePath, std::ios::app);
        if (!sink->fileStream.is_open()) {
            return false;
        }
    }

#if NETPROBE_HAS_SYSLOG
    if (config.destination == LogDestination::SYSLOG) {
        // openlog with the context as the ident (pointer must remain valid)
        // We use nullptr so the program name is used automatically.
        ::openlog(nullptr, LOG_PID | LOG_CONS, LOG_USER);
    }
#endif

    sinks_.push_back(std::move(sink));
    return true;
}

void Logger::clearSinks() {
    std::lock_guard<std::mutex> lock(mutex_);
    sinks_.clear();
}

void Logger::setContext(const std::string& context) {
    std::lock_guard<std::mutex> lock(mutex_);
    context_ = context;
}

// ---------------------------------------------------------------------------
// Formatting helpers
// ---------------------------------------------------------------------------

std::string Logger::currentTimestamp() {
    using namespace std::chrono;

    const auto now       = system_clock::now();
    const auto now_t     = system_clock::to_time_t(now);
    const auto ms        = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;

    std::tm tm_buf{};
#if defined(_WIN32)
    localtime_s(&tm_buf, &now_t);
#else
    localtime_r(&now_t, &tm_buf);
#endif

    std::ostringstream oss;
    oss << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S")
        << '.' << std::setfill('0') << std::setw(3) << ms.count();
    return oss.str();
}

std::string Logger::levelToString(Level level) {
    switch (level) {
        case Level::TRACE: return "TRACE";
        case Level::DEBUG: return "DEBUG";
        case Level::INFO:  return "INFO ";
        case Level::WARN:  return "WARN ";
        case Level::ERROR: return "ERROR";
        case Level::FATAL: return "FATAL";
    }
    return "?????";
}

std::string Logger::formatMessage(Level level, const std::string& message) const {
    std::ostringstream oss;
    oss << '[' << currentTimestamp() << ']'
        << " [" << levelToString(level) << ']';

    if (!context_.empty()) {
        oss << " [" << context_ << ']';
    }

    oss << ' ' << message;
    return oss.str();
}

} // namespace netprobe
