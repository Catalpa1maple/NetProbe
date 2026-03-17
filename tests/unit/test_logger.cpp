#include <gtest/gtest.h>
#include "netprobe/logger.hpp"
#include "netprobe/core/interfaces.hpp"

#include <sstream>
#include <fstream>
#include <filesystem>
#include <string>
#include <regex>

namespace netprobe::test {

using Level = core::ILogger::Level;

// ---------------------------------------------------------------------------
// Helper: capture stdout / stderr during a block
// ---------------------------------------------------------------------------
struct CaptureStreams {
    std::streambuf* oldCout{nullptr};
    std::streambuf* oldCerr{nullptr};
    std::ostringstream outBuf;
    std::ostringstream errBuf;

    void start() {
        oldCout = std::cout.rdbuf(outBuf.rdbuf());
        oldCerr = std::cerr.rdbuf(errBuf.rdbuf());
    }
    void stop() {
        if (oldCout) std::cout.rdbuf(oldCout);
        if (oldCerr) std::cerr.rdbuf(oldCerr);
    }
    ~CaptureStreams() { stop(); }
};

// ---------------------------------------------------------------------------
// Severity level tests
// ---------------------------------------------------------------------------

TEST(LoggerLevelTest, DefaultLevelIsInfo) {
    Logger logger;
    EXPECT_EQ(logger.getLevel(), Level::INFO);
}

TEST(LoggerLevelTest, SetAndGetLevel) {
    Logger logger;
    logger.setLevel(Level::DEBUG);
    EXPECT_EQ(logger.getLevel(), Level::DEBUG);

    logger.setLevel(Level::ERROR);
    EXPECT_EQ(logger.getLevel(), Level::ERROR);
}

TEST(LoggerLevelTest, MessagesAboveMinLevelAreLogged) {
    Logger logger;
    logger.setLevel(Level::WARN);
    logger.addSink({LogDestination::CONSOLE});

    CaptureStreams cap;
    cap.start();
    logger.warn("this should appear");
    logger.error("this too");
    cap.stop();

    EXPECT_NE(cap.errBuf.str().find("this should appear"), std::string::npos);
    EXPECT_NE(cap.errBuf.str().find("this too"), std::string::npos);
}

TEST(LoggerLevelTest, MessagesBelowMinLevelAreFiltered) {
    Logger logger;
    logger.setLevel(Level::WARN);
    logger.addSink({LogDestination::CONSOLE});

    CaptureStreams cap;
    cap.start();
    logger.debug("should be filtered");
    logger.info("also filtered");
    cap.stop();

    EXPECT_EQ(cap.outBuf.str().find("should be filtered"), std::string::npos);
    EXPECT_EQ(cap.outBuf.str().find("also filtered"), std::string::npos);
}

TEST(LoggerLevelTest, AllSixLevelsWork) {
    Logger logger;
    logger.setLevel(Level::TRACE);
    logger.addSink({LogDestination::CONSOLE});

    CaptureStreams cap;
    cap.start();
    logger.trace("t");
    logger.debug("d");
    logger.info("i");
    logger.warn("w");
    logger.error("e");
    logger.fatal("f");
    cap.stop();

    const std::string out = cap.outBuf.str() + cap.errBuf.str();
    EXPECT_NE(out.find("TRACE"), std::string::npos);
    EXPECT_NE(out.find("DEBUG"), std::string::npos);
    EXPECT_NE(out.find("INFO"),  std::string::npos);
    EXPECT_NE(out.find("WARN"),  std::string::npos);
    EXPECT_NE(out.find("ERROR"), std::string::npos);
    EXPECT_NE(out.find("FATAL"), std::string::npos);
}

// ---------------------------------------------------------------------------
// Console output routing
// ---------------------------------------------------------------------------

TEST(LoggerConsoleTest, InfoGoesToStdout) {
    Logger logger;
    logger.setLevel(Level::TRACE);
    logger.addSink({LogDestination::CONSOLE});

    CaptureStreams cap;
    cap.start();
    logger.info("stdout message");
    cap.stop();

    EXPECT_NE(cap.outBuf.str().find("stdout message"), std::string::npos);
    EXPECT_EQ(cap.errBuf.str().find("stdout message"), std::string::npos);
}

TEST(LoggerConsoleTest, WarnAndAboveGoToStderr) {
    Logger logger;
    logger.setLevel(Level::TRACE);
    logger.addSink({LogDestination::CONSOLE});

    CaptureStreams cap;
    cap.start();
    logger.warn("stderr warn");
    logger.error("stderr error");
    cap.stop();

    EXPECT_NE(cap.errBuf.str().find("stderr warn"),  std::string::npos);
    EXPECT_NE(cap.errBuf.str().find("stderr error"), std::string::npos);
    EXPECT_EQ(cap.outBuf.str().find("stderr warn"),  std::string::npos);
}

// ---------------------------------------------------------------------------
// File output
// ---------------------------------------------------------------------------

class LoggerFileTest : public ::testing::Test {
protected:
    std::filesystem::path tmpFile_;

    void SetUp() override {
        tmpFile_ = std::filesystem::temp_directory_path() / "netprobe_test_logger.log";
        std::filesystem::remove(tmpFile_);
    }
    void TearDown() override {
        std::filesystem::remove(tmpFile_);
    }
};

TEST_F(LoggerFileTest, WritesToFile) {
    Logger logger;
    logger.setLevel(Level::TRACE);
    bool ok = logger.addSink({LogDestination::FILE, tmpFile_.string()});
    ASSERT_TRUE(ok) << "Failed to open log file: " << tmpFile_;

    logger.info("file log entry");

    // Read back
    std::ifstream in(tmpFile_);
    ASSERT_TRUE(in.is_open());
    std::string content((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("file log entry"), std::string::npos);
}

TEST_F(LoggerFileTest, FileContainsTimestampAndLevel) {
    Logger logger;
    logger.setLevel(Level::TRACE);
    logger.addSink({LogDestination::FILE, tmpFile_.string()});

    logger.warn("check format");

    std::ifstream in(tmpFile_);
    std::string content((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());

    // Expect timestamp pattern [YYYY-MM-DD HH:MM:SS.mmm]
    std::regex tsPattern(R"(\[\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\])");
    EXPECT_TRUE(std::regex_search(content, tsPattern)) << "No timestamp found in: " << content;
    EXPECT_NE(content.find("WARN"), std::string::npos);
    EXPECT_NE(content.find("check format"), std::string::npos);
}

TEST_F(LoggerFileTest, InvalidFilePathReturnsFalse) {
    Logger logger;
    bool ok = logger.addSink({LogDestination::FILE, "/nonexistent_dir/bad.log"});
    EXPECT_FALSE(ok);
}

// ---------------------------------------------------------------------------
// Structured logging: context and timestamps
// ---------------------------------------------------------------------------

TEST(LoggerStructuredTest, ContextAppearsInOutput) {
    Logger logger("MyComponent");
    logger.setLevel(Level::TRACE);
    logger.addSink({LogDestination::CONSOLE});

    CaptureStreams cap;
    cap.start();
    logger.info("context test");
    cap.stop();

    EXPECT_NE(cap.outBuf.str().find("MyComponent"), std::string::npos);
}

TEST(LoggerStructuredTest, TimestampAppearsInOutput) {
    Logger logger;
    logger.setLevel(Level::TRACE);
    logger.addSink({LogDestination::CONSOLE});

    CaptureStreams cap;
    cap.start();
    logger.info("ts test");
    cap.stop();

    std::regex tsPattern(R"(\[\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\])");
    EXPECT_TRUE(std::regex_search(cap.outBuf.str(), tsPattern))
        << "No timestamp in: " << cap.outBuf.str();
}

TEST(LoggerStructuredTest, SetContextUpdatesOutput) {
    Logger logger("OldCtx");
    logger.setLevel(Level::TRACE);
    logger.addSink({LogDestination::CONSOLE});

    logger.setContext("NewCtx");

    CaptureStreams cap;
    cap.start();
    logger.info("ctx update");
    cap.stop();

    EXPECT_NE(cap.outBuf.str().find("NewCtx"), std::string::npos);
    EXPECT_EQ(cap.outBuf.str().find("OldCtx"), std::string::npos);
}

// ---------------------------------------------------------------------------
// Multiple sinks
// ---------------------------------------------------------------------------

TEST(LoggerMultiSinkTest, MessageGoesToBothConsolAndFile) {
    const auto tmpFile = std::filesystem::temp_directory_path() / "netprobe_multi_sink.log";
    std::filesystem::remove(tmpFile);

    Logger logger;
    logger.setLevel(Level::TRACE);
    logger.addSink({LogDestination::CONSOLE});
    logger.addSink({LogDestination::FILE, tmpFile.string()});

    CaptureStreams cap;
    cap.start();
    logger.info("multi sink");
    cap.stop();

    // Console
    EXPECT_NE(cap.outBuf.str().find("multi sink"), std::string::npos);

    // File
    std::ifstream in(tmpFile);
    std::string content((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("multi sink"), std::string::npos);

    std::filesystem::remove(tmpFile);
}

TEST(LoggerMultiSinkTest, SinkMinLevelFiltersIndependently) {
    const auto tmpFile = std::filesystem::temp_directory_path() / "netprobe_sink_level.log";
    std::filesystem::remove(tmpFile);

    Logger logger;
    logger.setLevel(Level::TRACE);

    // Console shows everything
    logger.addSink({LogDestination::CONSOLE, "", Level::TRACE});
    // File only shows ERROR+
    logger.addSink({LogDestination::FILE, tmpFile.string(), Level::ERROR});

    CaptureStreams cap;
    cap.start();
    logger.info("info msg");
    logger.error("error msg");
    cap.stop();

    // Console has both
    EXPECT_NE(cap.outBuf.str().find("info msg"),  std::string::npos);
    EXPECT_NE(cap.errBuf.str().find("error msg"), std::string::npos);

    // File only has error
    std::ifstream in(tmpFile);
    std::string content((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
    EXPECT_EQ(content.find("info msg"),  std::string::npos);
    EXPECT_NE(content.find("error msg"), std::string::npos);

    std::filesystem::remove(tmpFile);
}

TEST(LoggerMultiSinkTest, ClearSinksRemovesAll) {
    Logger logger;
    logger.setLevel(Level::TRACE);
    logger.addSink({LogDestination::CONSOLE});
    logger.clearSinks();

    // After clearing, fallback to stdout/stderr still works (no crash)
    CaptureStreams cap;
    cap.start();
    logger.info("after clear");
    cap.stop();

    // The fallback path should still emit something
    EXPECT_NE(cap.outBuf.str().find("after clear"), std::string::npos);
}

// ---------------------------------------------------------------------------
// ILogger interface usability via base pointer
// ---------------------------------------------------------------------------

TEST(LoggerInterfaceTest, UsableViaILoggerPointer) {
    auto logger = std::make_shared<Logger>();
    logger->setLevel(Level::TRACE);
    logger->addSink({LogDestination::CONSOLE});

    core::ILogger* iface = logger.get();

    CaptureStreams cap;
    cap.start();
    iface->info("via interface");
    cap.stop();

    EXPECT_NE(cap.outBuf.str().find("via interface"), std::string::npos);
}

} // namespace netprobe::test
