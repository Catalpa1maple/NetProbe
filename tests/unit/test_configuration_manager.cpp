#include <gtest/gtest.h>
#include "netprobe/configuration_manager.hpp"
#include "netprobe/core/types.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace netprobe::test {

using namespace core;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// Write a temporary JSON file and return its path.
static std::filesystem::path writeTempJson(const std::string& content) {
    auto path = std::filesystem::temp_directory_path() /
                ("netprobe_test_" + std::to_string(
                    std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
    std::ofstream f(path);
    f << content;
    return path;
}

/// Build a null-terminated argv array from a vector of strings.
struct ArgvBuilder {
    std::vector<std::string> storage;
    std::vector<char*> ptrs;

    explicit ArgvBuilder(std::vector<std::string> args) : storage(std::move(args)) {
        for (auto& s : storage) ptrs.push_back(s.data());
        ptrs.push_back(nullptr);
    }

    int argc() const { return static_cast<int>(storage.size()); }
    char** argv() { return ptrs.data(); }
};

// ---------------------------------------------------------------------------
// Fixture
// ---------------------------------------------------------------------------

class ConfigurationManagerTest : public ::testing::Test {
protected:
    ConfigurationManager cfg;
};

// ---------------------------------------------------------------------------
// Default values
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, DefaultHostIsLocalhost) {
    auto result = cfg.getValue<std::string>("host");
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), "localhost");
}

TEST_F(ConfigurationManagerTest, DefaultPortIs8080) {
    auto result = cfg.getValue<int64_t>("port");
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), 8080);
}

TEST_F(ConfigurationManagerTest, DefaultModeIsSend) {
    auto result = cfg.getValue<std::string>("mode");
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), "send");
}

TEST_F(ConfigurationManagerTest, DefaultPacketSizeIs1024) {
    auto result = cfg.getValue<int64_t>("packet_size");
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), 1024);
}

TEST_F(ConfigurationManagerTest, MissingKeyReturnsError) {
    auto result = cfg.getValue<std::string>("nonexistent_key");
    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error().code, ConfigErrorCode::MISSING_REQUIRED_FIELD);
}

// ---------------------------------------------------------------------------
// setDefault
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, SetDefaultOverridesBuiltIn) {
    cfg.setDefault("port", int64_t{9090});
    auto result = cfg.getValue<int64_t>("port");
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), 9090);
}

TEST_F(ConfigurationManagerTest, SetDefaultAddsNewKey) {
    cfg.setDefault("custom_key", std::string{"custom_value"});
    auto result = cfg.getValue<std::string>("custom_key");
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), "custom_value");
}

// ---------------------------------------------------------------------------
// Command-line parsing
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, CmdlineKeyEqualsValue) {
    ArgvBuilder args({"prog", "--host=192.168.1.1"});
    auto r = cfg.loadFromCommandLine(args.argc(), args.argv());
    ASSERT_TRUE(r.has_value());
    auto host = cfg.getValue<std::string>("host");
    ASSERT_TRUE(host.has_value());
    EXPECT_EQ(host.value(), "192.168.1.1");
}

TEST_F(ConfigurationManagerTest, CmdlineKeySpaceValue) {
    ArgvBuilder args({"prog", "--host", "10.0.0.1"});
    auto r = cfg.loadFromCommandLine(args.argc(), args.argv());
    ASSERT_TRUE(r.has_value());
    auto host = cfg.getValue<std::string>("host");
    ASSERT_TRUE(host.has_value());
    EXPECT_EQ(host.value(), "10.0.0.1");
}

TEST_F(ConfigurationManagerTest, CmdlineIntegerCoercion) {
    ArgvBuilder args({"prog", "--port=9999"});
    auto r = cfg.loadFromCommandLine(args.argc(), args.argv());
    ASSERT_TRUE(r.has_value());
    auto port = cfg.getValue<int64_t>("port");
    ASSERT_TRUE(port.has_value());
    EXPECT_EQ(port.value(), 9999);
}

TEST_F(ConfigurationManagerTest, CmdlineBooleanFlag) {
    ArgvBuilder args({"prog", "--persistent_connection"});
    auto r = cfg.loadFromCommandLine(args.argc(), args.argv());
    ASSERT_TRUE(r.has_value());
    auto flag = cfg.getValue<bool>("persistent_connection");
    ASSERT_TRUE(flag.has_value());
    EXPECT_TRUE(flag.value());
}

TEST_F(ConfigurationManagerTest, CmdlineMultipleArgs) {
    ArgvBuilder args({"prog", "--host=myhost", "--port=1234", "--mode=recv"});
    auto r = cfg.loadFromCommandLine(args.argc(), args.argv());
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(cfg.getValue<std::string>("host").value(), "myhost");
    EXPECT_EQ(cfg.getValue<int64_t>("port").value(), 1234);
    EXPECT_EQ(cfg.getValue<std::string>("mode").value(), "recv");
}

// ---------------------------------------------------------------------------
// JSON file loading
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, LoadJsonFile) {
    auto path = writeTempJson(R"({"host":"filehost","port":7777,"mode":"server"})");
    auto r = cfg.loadFromFile(path);
    std::filesystem::remove(path);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(cfg.getValue<std::string>("host").value(), "filehost");
    EXPECT_EQ(cfg.getValue<int64_t>("port").value(), 7777);
    EXPECT_EQ(cfg.getValue<std::string>("mode").value(), "server");
}

TEST_F(ConfigurationManagerTest, LoadJsonFileBooleanValue) {
    auto path = writeTempJson(R"({"persistent_connection":true})");
    auto r = cfg.loadFromFile(path);
    std::filesystem::remove(path);
    ASSERT_TRUE(r.has_value());
    auto flag = cfg.getValue<bool>("persistent_connection");
    ASSERT_TRUE(flag.has_value());
    EXPECT_TRUE(flag.value());
}

TEST_F(ConfigurationManagerTest, LoadNonExistentFileReturnsError) {
    auto r = cfg.loadFromFile("/tmp/does_not_exist_netprobe_xyz.json");
    EXPECT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, ConfigErrorCode::FILE_NOT_FOUND);
}

TEST_F(ConfigurationManagerTest, LoadMalformedJsonReturnsError) {
    auto path = writeTempJson("{bad json}");
    auto r = cfg.loadFromFile(path);
    std::filesystem::remove(path);
    EXPECT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, ConfigErrorCode::PARSE_ERROR);
}

// ---------------------------------------------------------------------------
// Priority hierarchy: cmdline > env > file > defaults
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, CmdlineOverridesFile) {
    auto path = writeTempJson(R"({"host":"filehost"})");
    cfg.loadFromFile(path);
    std::filesystem::remove(path);

    ArgvBuilder args({"prog", "--host=cmdhost"});
    cfg.loadFromCommandLine(args.argc(), args.argv());

    EXPECT_EQ(cfg.getValue<std::string>("host").value(), "cmdhost");
}

TEST_F(ConfigurationManagerTest, CmdlineOverridesDefault) {
    ArgvBuilder args({"prog", "--port=5555"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    EXPECT_EQ(cfg.getValue<int64_t>("port").value(), 5555);
}

TEST_F(ConfigurationManagerTest, FileOverridesDefault) {
    auto path = writeTempJson(R"({"port":6666})");
    cfg.loadFromFile(path);
    std::filesystem::remove(path);
    EXPECT_EQ(cfg.getValue<int64_t>("port").value(), 6666);
}

// ---------------------------------------------------------------------------
// Environment variable overrides
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, EnvVarOverridesDefault) {
#ifdef _WIN32
    _putenv_s("NETPROBE_HOST", "envhost");
#else
    setenv("NETPROBE_HOST", "envhost", 1);
#endif
    ArgvBuilder args({"prog"});
    cfg.loadFromCommandLine(args.argc(), args.argv()); // triggers env loading
    auto host = cfg.getValue<std::string>("host");
    ASSERT_TRUE(host.has_value());
    EXPECT_EQ(host.value(), "envhost");
#ifdef _WIN32
    _putenv_s("NETPROBE_HOST", "");
#else
    unsetenv("NETPROBE_HOST");
#endif
}

TEST_F(ConfigurationManagerTest, EnvVarOverridesFile) {
#ifdef _WIN32
    _putenv_s("NETPROBE_PORT", "4444");
#else
    setenv("NETPROBE_PORT", "4444", 1);
#endif
    auto path = writeTempJson(R"({"port":3333})");
    cfg.loadFromFile(path);
    std::filesystem::remove(path);

    ArgvBuilder args({"prog"});
    cfg.loadFromCommandLine(args.argc(), args.argv());

    auto port = cfg.getValue<int64_t>("port");
    ASSERT_TRUE(port.has_value());
    EXPECT_EQ(port.value(), 4444);
#ifdef _WIN32
    _putenv_s("NETPROBE_PORT", "");
#else
    unsetenv("NETPROBE_PORT");
#endif
}

TEST_F(ConfigurationManagerTest, CmdlineOverridesEnvVar) {
#ifdef _WIN32
    _putenv_s("NETPROBE_HOST", "envhost");
#else
    setenv("NETPROBE_HOST", "envhost", 1);
#endif
    ArgvBuilder args({"prog", "--host=cmdhost"});
    cfg.loadFromCommandLine(args.argc(), args.argv());

    EXPECT_EQ(cfg.getValue<std::string>("host").value(), "cmdhost");
#ifdef _WIN32
    _putenv_s("NETPROBE_HOST", "");
#else
    unsetenv("NETPROBE_HOST");
#endif
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, ValidateDefaultsPass) {
    auto r = cfg.validate();
    EXPECT_TRUE(r.has_value());
}

TEST_F(ConfigurationManagerTest, ValidateInvalidPortFails) {
    ArgvBuilder args({"prog", "--port=99999"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, ConfigErrorCode::INVALID_VALUE_RANGE);
}

TEST_F(ConfigurationManagerTest, ValidateZeroPortFails) {
    ArgvBuilder args({"prog", "--port=0"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
}

TEST_F(ConfigurationManagerTest, ValidateInvalidModeFails) {
    ArgvBuilder args({"prog", "--mode=invalid_mode"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, ConfigErrorCode::INVALID_VALUE_RANGE);
}

TEST_F(ConfigurationManagerTest, ValidatePacketSizeZeroFails) {
    ArgvBuilder args({"prog", "--packet_size=0"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
}

TEST_F(ConfigurationManagerTest, ValidatePacketSizeTooLargeFails) {
    ArgvBuilder args({"prog", "--packet_size=65537"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
}

// ---------------------------------------------------------------------------
// Enhanced validation: host, interval, max_connections, buffer_size, log_level
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, ValidateEmptyHostFails) {
    ArgvBuilder args({"prog", "--host="});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
    ASSERT_TRUE(r.error().fieldName.has_value());
    EXPECT_EQ(r.error().fieldName.value(), "host");
}

TEST_F(ConfigurationManagerTest, ValidateZeroIntervalFails) {
    ArgvBuilder args({"prog", "--interval=0"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, ConfigErrorCode::INVALID_VALUE_RANGE);
    ASSERT_TRUE(r.error().fieldName.has_value());
    EXPECT_EQ(r.error().fieldName.value(), "interval");
}

TEST_F(ConfigurationManagerTest, ValidateNegativeIntervalFails) {
    ArgvBuilder args({"prog", "--interval=-100"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, ConfigErrorCode::INVALID_VALUE_RANGE);
}

TEST_F(ConfigurationManagerTest, ValidateZeroMaxConnectionsFails) {
    ArgvBuilder args({"prog", "--max_connections=0"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
    ASSERT_TRUE(r.error().fieldName.has_value());
    EXPECT_EQ(r.error().fieldName.value(), "max_connections");
}

TEST_F(ConfigurationManagerTest, ValidateNegativeMaxConnectionsFails) {
    ArgvBuilder args({"prog", "--max_connections=-5"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
}

TEST_F(ConfigurationManagerTest, ValidateZeroBufferSizeFails) {
    ArgvBuilder args({"prog", "--buffer_size=0"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
    ASSERT_TRUE(r.error().fieldName.has_value());
    EXPECT_EQ(r.error().fieldName.value(), "buffer_size");
}

TEST_F(ConfigurationManagerTest, ValidateInvalidLogLevelFails) {
    ArgvBuilder args({"prog", "--log_level=verbose"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, ConfigErrorCode::INVALID_VALUE_RANGE);
    ASSERT_TRUE(r.error().fieldName.has_value());
    EXPECT_EQ(r.error().fieldName.value(), "log_level");
}

TEST_F(ConfigurationManagerTest, ValidateAllValidLogLevelsPass) {
    for (const auto& level : {"trace", "debug", "info", "warn", "error", "fatal"}) {
        ConfigurationManager localCfg;
        ArgvBuilder args({"prog", std::string("--log_level=") + level});
        localCfg.loadFromCommandLine(args.argc(), args.argv());
        auto r = localCfg.validate();
        EXPECT_TRUE(r.has_value()) << "Expected log_level='" << level << "' to pass";
    }
}

TEST_F(ConfigurationManagerTest, ValidateErrorMessageContainsFieldName) {
    ArgvBuilder args({"prog", "--interval=-1"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    auto r = cfg.validate();
    ASSERT_FALSE(r.has_value());
    EXPECT_NE(r.error().message.find("interval"), std::string::npos);
}

// ---------------------------------------------------------------------------
// setRuntimeValue
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, SetRuntimeValueLogLevelSucceeds) {
    auto r = cfg.setRuntimeValue("log_level", std::string{"debug"});
    ASSERT_TRUE(r.has_value());
    auto val = cfg.getValue<std::string>("log_level");
    ASSERT_TRUE(val.has_value());
    EXPECT_EQ(val.value(), "debug");
}

TEST_F(ConfigurationManagerTest, SetRuntimeValueIntervalSucceeds) {
    auto r = cfg.setRuntimeValue("interval", int64_t{500});
    ASSERT_TRUE(r.has_value());
    auto val = cfg.getValue<int64_t>("interval");
    ASSERT_TRUE(val.has_value());
    EXPECT_EQ(val.value(), 500);
}

TEST_F(ConfigurationManagerTest, SetRuntimeValueUnsafeKeyFails) {
    auto r = cfg.setRuntimeValue("host", std::string{"newhost"});
    EXPECT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, ConfigErrorCode::VALIDATION_FAILED);
}

TEST_F(ConfigurationManagerTest, SetRuntimeValuePortFails) {
    auto r = cfg.setRuntimeValue("port", int64_t{9090});
    EXPECT_FALSE(r.has_value());
}

TEST_F(ConfigurationManagerTest, RuntimeValueOverridesCmdline) {
    ArgvBuilder args({"prog", "--log_level=warn"});
    cfg.loadFromCommandLine(args.argc(), args.argv());
    cfg.setRuntimeValue("log_level", std::string{"error"});
    auto val = cfg.getValue<std::string>("log_level");
    ASSERT_TRUE(val.has_value());
    EXPECT_EQ(val.value(), "error");
}

// ---------------------------------------------------------------------------
// addValidator (custom validators)
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, CustomValidatorCalledDuringValidate) {
    bool called = false;
    cfg.addValidator([&called](const std::map<std::string, core::ConfigValue>&) 
            -> std::optional<core::ConfigError> {
        called = true;
        return std::nullopt; // pass
    });
    auto r = cfg.validate();
    EXPECT_TRUE(r.has_value());
    EXPECT_TRUE(called);
}

TEST_F(ConfigurationManagerTest, CustomValidatorCanFailValidation) {
    cfg.addValidator([](const std::map<std::string, core::ConfigValue>&)
            -> std::optional<core::ConfigError> {
        return core::ConfigError{
            core::ConfigErrorCode::VALIDATION_FAILED,
            "custom rule violated",
            std::string{"custom_field"}
        };
    });
    auto r = cfg.validate();
    EXPECT_FALSE(r.has_value());
    EXPECT_EQ(r.error().code, core::ConfigErrorCode::VALIDATION_FAILED);
    EXPECT_EQ(r.error().message, "custom rule violated");
}

TEST_F(ConfigurationManagerTest, CustomValidatorReceivesMergedConfig) {
    ArgvBuilder args({"prog", "--host=myhost"});
    cfg.loadFromCommandLine(args.argc(), args.argv());

    std::string capturedHost;
    cfg.addValidator([&capturedHost](const std::map<std::string, core::ConfigValue>& snap)
            -> std::optional<core::ConfigError> {
        if (auto it = snap.find("host"); it != snap.end()) {
            if (auto* s = std::get_if<std::string>(&it->second))
                capturedHost = *s;
        }
        return std::nullopt;
    });
    cfg.validate();
    EXPECT_EQ(capturedHost, "myhost");
}

// ---------------------------------------------------------------------------
// hasKey / keys
// ---------------------------------------------------------------------------

TEST_F(ConfigurationManagerTest, HasKeyForDefaultKey) {
    EXPECT_TRUE(cfg.hasKey("host"));
    EXPECT_FALSE(cfg.hasKey("nonexistent"));
}

TEST_F(ConfigurationManagerTest, KeysContainsAllSources) {
    cfg.setDefault("extra_default", std::string{"x"});
    auto path = writeTempJson(R"({"file_key":"fv"})");
    cfg.loadFromFile(path);
    std::filesystem::remove(path);

    ArgvBuilder args({"prog", "--cmd_key=cv"});
    cfg.loadFromCommandLine(args.argc(), args.argv());

    auto ks = cfg.keys();
    auto contains = [&](const std::string& k) {
        return std::find(ks.begin(), ks.end(), k) != ks.end();
    };
    EXPECT_TRUE(contains("host"));
    EXPECT_TRUE(contains("extra_default"));
    EXPECT_TRUE(contains("file_key"));
    EXPECT_TRUE(contains("cmd_key"));
}

} // namespace netprobe::test
