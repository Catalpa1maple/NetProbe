/**
 * Property 10: Logging Configuration and Output
 * Validates: Requirements 7.1, 7.5, 7.6
 *
 * For any configured logging severity level and output destination, only messages
 * at or above the specified severity should appear in the designated output
 * location with proper formatting.
 */

#include <gtest/gtest.h>
#include <rapidcheck.h>

#include "netprobe/logger.hpp"
#include "netprobe/core/interfaces.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace netprobe::test {

using Level = core::ILogger::Level;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// All six severity levels in ascending order.
static const std::vector<Level> kAllLevels = {
    Level::TRACE, Level::DEBUG, Level::INFO,
    Level::WARN,  Level::ERROR, Level::FATAL
};

static const std::vector<std::string> kLevelStrings = {
    "TRACE", "DEBUG", "INFO", "WARN", "ERROR", "FATAL"
};

/// Redirect stdout/stderr into string buffers for the duration of the scope.
struct CaptureStreams {
    std::streambuf* oldCout{nullptr};
    std::streambuf* oldCerr{nullptr};
    std::ostringstream outBuf;
    std::ostringstream errBuf;

    CaptureStreams() {
        oldCout = std::cout.rdbuf(outBuf.rdbuf());
        oldCerr = std::cerr.rdbuf(errBuf.rdbuf());
    }
    ~CaptureStreams() {
        std::cout.rdbuf(oldCout);
        std::cerr.rdbuf(oldCerr);
    }
    std::string all() const { return outBuf.str() + errBuf.str(); }
};

/// Read the full contents of a file into a string.
static std::string readFile(const std::filesystem::path& p) {
    std::ifstream in(p);
    return {std::istreambuf_iterator<char>(in), {}};
}

/// Generate a unique temp file path (removed on destruction).
struct TempFile {
    std::filesystem::path path;
    TempFile() {
        auto ns = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
               ("netprobe_prop_log_" + std::to_string(ns) + ".log");
        std::filesystem::remove(path);
    }
    ~TempFile() { std::filesystem::remove(path); }
};


// ---------------------------------------------------------------------------
// Property 10a: Messages below the configured level are filtered out
// Validates: Requirements 7.1 (configurable severity levels)
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 7.1**
 *
 * For any logger level L and any message level M where M < L,
 * the message must NOT appear in the console output.
 */
TEST(LoggingProperties, MessagesBelowConfiguredLevelAreFiltered) {
    rc::check("messages below configured level are filtered", []() {
        // Logger level index in [1, 5] — always has at least one level below it
        const auto loggerLevelIdx =
            *rc::gen::inRange<std::size_t>(1, kAllLevels.size());
        const Level loggerLevel = kAllLevels[loggerLevelIdx];

        // Message level strictly below the logger level
        const auto msgLevelIdx =
            *rc::gen::inRange<std::size_t>(0, loggerLevelIdx);
        const Level msgLevel = kAllLevels[msgLevelIdx];

        const auto marker =
            *rc::gen::nonEmpty(rc::gen::string<std::string>());

        Logger logger;
        logger.setLevel(loggerLevel);
        logger.addSink({LogDestination::CONSOLE});

        CaptureStreams cap;
        logger.log(msgLevel, marker);

        RC_ASSERT(cap.all().find(marker) == std::string::npos);
    });
}

// ---------------------------------------------------------------------------
// Property 10b: Messages at or above the configured level appear in output
// Validates: Requirements 7.1
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 7.1**
 *
 * For any logger level L and any message level M where M >= L,
 * the message MUST appear in the console output.
 */
TEST(LoggingProperties, MessagesAtOrAboveConfiguredLevelAppearInOutput) {
    rc::check("messages at or above configured level appear in output", []() {
        // Logger level index in [0, 4] — always has at least one level at/above
        const auto loggerLevelIdx =
            *rc::gen::inRange<std::size_t>(0, kAllLevels.size() - 1);
        const Level loggerLevel = kAllLevels[loggerLevelIdx];

        // Message level >= logger level
        const auto msgLevelIdx =
            *rc::gen::inRange<std::size_t>(loggerLevelIdx, kAllLevels.size());
        const Level msgLevel = kAllLevels[msgLevelIdx];

        const auto marker =
            *rc::gen::nonEmpty(rc::gen::string<std::string>());

        Logger logger;
        logger.setLevel(loggerLevel);
        logger.addSink({LogDestination::CONSOLE});

        CaptureStreams cap;
        logger.log(msgLevel, marker);

        RC_ASSERT(cap.all().find(marker) != std::string::npos);
    });
}


// ---------------------------------------------------------------------------
// Property 10c: Log output always contains a timestamp in the expected format
// Validates: Requirements 7.6 (log all significant events with timestamps)
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 7.6**
 *
 * For any message logged at any level, the formatted output must contain a
 * timestamp matching [YYYY-MM-DD HH:MM:SS.mmm].
 */
TEST(LoggingProperties, LogOutputAlwaysContainsTimestamp) {
    rc::check("log output always contains a timestamp", []() {
        const auto levelIdx =
            *rc::gen::inRange<std::size_t>(0, kAllLevels.size());
        const Level level = kAllLevels[levelIdx];

        const auto msg =
            *rc::gen::nonEmpty(rc::gen::string<std::string>());

        TempFile tmp;
        Logger logger;
        logger.setLevel(Level::TRACE);
        logger.addSink({LogDestination::FILE, tmp.path.string()});

        logger.log(level, msg);

        const std::string content = readFile(tmp.path);
        RC_ASSERT(!content.empty());

        // [YYYY-MM-DD HH:MM:SS.mmm]
        static const std::regex tsPattern(
            R"(\[\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\])");
        RC_ASSERT(std::regex_search(content, tsPattern));
    });
}

// ---------------------------------------------------------------------------
// Property 10d: Log output always contains the level string
// Validates: Requirements 7.1 (structured logging with severity levels)
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 7.1**
 *
 * For any message logged at any level, the formatted output must contain
 * the string representation of that level.
 */
TEST(LoggingProperties, LogOutputAlwaysContainsLevelString) {
    rc::check("log output always contains the level string", []() {
        const auto levelIdx =
            *rc::gen::inRange<std::size_t>(0, kAllLevels.size());
        const Level level = kAllLevels[levelIdx];
        const std::string& expectedLevelStr = kLevelStrings[levelIdx];

        const auto msg =
            *rc::gen::nonEmpty(rc::gen::string<std::string>());

        TempFile tmp;
        Logger logger;
        logger.setLevel(Level::TRACE);
        logger.addSink({LogDestination::FILE, tmp.path.string()});

        logger.log(level, msg);

        const std::string content = readFile(tmp.path);
        RC_ASSERT(!content.empty());
        RC_ASSERT(content.find(expectedLevelStr) != std::string::npos);
    });
}

// ---------------------------------------------------------------------------
// Property 10e: Per-sink minimum level filtering works correctly
// Validates: Requirements 7.5 (multiple output destinations)
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 7.5**
 *
 * For two sinks with different minimum levels (sinkLevelA < sinkLevelB),
 * a message at level M where sinkLevelA <= M < sinkLevelB must appear only
 * in the first sink and not in the second.
 */
TEST(LoggingProperties, PerSinkMinLevelFilteringWorksCorrectly) {
    rc::check("per-sink minimum level filtering works correctly", []() {
        // sinkA index in [0, 4], sinkB index in (sinkA, 5]
        const auto sinkAIdx =
            *rc::gen::inRange<std::size_t>(0, kAllLevels.size() - 1);
        const auto sinkBIdx =
            *rc::gen::inRange<std::size_t>(sinkAIdx + 1, kAllLevels.size());

        const Level sinkLevelA = kAllLevels[sinkAIdx];
        const Level sinkLevelB = kAllLevels[sinkBIdx];

        // Message level in [sinkAIdx, sinkBIdx) — visible to A but not B
        const auto msgIdx =
            *rc::gen::inRange<std::size_t>(sinkAIdx, sinkBIdx);
        const Level msgLevel = kAllLevels[msgIdx];

        const auto marker =
            *rc::gen::nonEmpty(rc::gen::string<std::string>());

        TempFile tmpA, tmpB;

        Logger logger;
        logger.setLevel(Level::TRACE);  // global filter: pass everything
        logger.addSink({LogDestination::FILE, tmpA.path.string(), sinkLevelA});
        logger.addSink({LogDestination::FILE, tmpB.path.string(), sinkLevelB});

        logger.log(msgLevel, marker);

        const std::string contentA = readFile(tmpA.path);
        const std::string contentB = readFile(tmpB.path);

        // Must appear in sink A
        RC_ASSERT(contentA.find(marker) != std::string::npos);
        // Must NOT appear in sink B
        RC_ASSERT(contentB.find(marker) == std::string::npos);
    });
}

} // namespace netprobe::test
