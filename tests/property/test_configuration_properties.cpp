/**
 * Property 14: Configuration Source Priority
 * Validates: Requirements 9.1, 9.2, 9.4, 9.5
 *
 * For any configuration parameter specified in multiple sources (command line,
 * config file, environment variables), the highest priority source should take
 * precedence according to the defined hierarchy:
 *   command line > environment variables > config file > defaults
 */

#include <gtest/gtest.h>
#include <rapidcheck.h>

#include "netprobe/configuration_manager.hpp"
#include "netprobe/core/types.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace netprobe::test {

using namespace core;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// Write a temporary JSON config file with a single key/value pair.
static std::filesystem::path writeTempJson(const std::string& key,
                                           const std::string& value) {
    auto path = std::filesystem::temp_directory_path() /
                ("netprobe_prop_cfg_" +
                 std::to_string(
                     std::chrono::steady_clock::now().time_since_epoch().count()) +
                 ".json");
    std::ofstream f(path);
    f << "{\"" << key << "\":\"" << value << "\"}";
    return path;
}

/// RAII guard that sets/unsets an environment variable.
struct EnvGuard {
    std::string name;
    EnvGuard(const std::string& n, const std::string& v) : name(n) {
#ifdef _WIN32
        _putenv_s(n.c_str(), v.c_str());
#else
        setenv(n.c_str(), v.c_str(), 1);
#endif
    }
    ~EnvGuard() {
#ifdef _WIN32
        _putenv_s(name.c_str(), "");
#else
        unsetenv(name.c_str());
#endif
    }
};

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
// Property 14a: Command line always wins over all other sources
// Validates: Requirements 9.1, 9.2, 9.4, 9.5
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.1, 9.2, 9.4, 9.5**
 *
 * For any value provided on the command line, that value must be returned
 * regardless of what is set in the config file, environment variables, or
 * defaults.
 */
TEST(ConfigurationProperties, CommandLineWinsOverAllOtherSources) {
    rc::check("command line always wins over all other sources", []() {
        // Generate distinct values for each source so we can tell them apart.
        // Use simple alphabetic suffixes to avoid JSON/shell escaping issues.
        const auto cmdVal  = *rc::gen::nonEmpty(rc::gen::string<std::string>());
        const auto envVal  = *rc::gen::nonEmpty(rc::gen::string<std::string>());
        const auto fileVal = *rc::gen::nonEmpty(rc::gen::string<std::string>());

        // We test with the "host" key (string type, always present in defaults).
        const std::string key    = "host";
        const std::string envVar = "NETPROBE_HOST";

        // Set up file config
        auto path = writeTempJson(key, fileVal);

        // Set up env var
        EnvGuard envGuard(envVar, envVal);

        ConfigurationManager cfg;
        cfg.loadFromFile(path);
        std::filesystem::remove(path);

        // Load command line (also triggers env loading)
        ArgvBuilder args({"prog", "--" + key + "=" + cmdVal});
        cfg.loadFromCommandLine(args.argc(), args.argv());

        auto result = cfg.getValue<std::string>(key);
        RC_ASSERT(result.has_value());
        RC_ASSERT(result.value() == cmdVal);
    });
}

// ---------------------------------------------------------------------------
// Property 14b: Environment variables win over file config and defaults
// Validates: Requirements 9.4, 9.5
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.4, 9.5**
 *
 * For any value provided via environment variable, that value must be returned
 * when no command-line argument overrides it, regardless of what is in the
 * config file or defaults.
 */
TEST(ConfigurationProperties, EnvVarWinsOverFileAndDefaults) {
    rc::check("environment variables win over file config and defaults", []() {
        const auto envVal  = *rc::gen::nonEmpty(rc::gen::string<std::string>());
        const auto fileVal = *rc::gen::nonEmpty(rc::gen::string<std::string>());

        const std::string key    = "host";
        const std::string envVar = "NETPROBE_HOST";

        auto path = writeTempJson(key, fileVal);
        EnvGuard envGuard(envVar, envVal);

        ConfigurationManager cfg;
        cfg.loadFromFile(path);
        std::filesystem::remove(path);

        // No command-line override — only env and file
        ArgvBuilder args({"prog"});
        cfg.loadFromCommandLine(args.argc(), args.argv());

        auto result = cfg.getValue<std::string>(key);
        RC_ASSERT(result.has_value());
        RC_ASSERT(result.value() == envVal);
    });
}

// ---------------------------------------------------------------------------
// Property 14c: File config wins over defaults
// Validates: Requirements 9.2, 9.5
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.2, 9.5**
 *
 * For any value provided in the config file, that value must be returned when
 * neither command-line arguments nor environment variables override it.
 */
TEST(ConfigurationProperties, FileConfigWinsOverDefaults) {
    rc::check("file config wins over defaults", []() {
        const auto fileVal = *rc::gen::nonEmpty(rc::gen::string<std::string>());

        const std::string key    = "host";
        const std::string envVar = "NETPROBE_HOST";

        // Ensure env var is not set
        EnvGuard envGuard(envVar, "");  // set to empty so coercion gives ""
        // Actually unset it properly
#ifdef _WIN32
        _putenv_s(envVar.c_str(), "");
#else
        unsetenv(envVar.c_str());
#endif

        auto path = writeTempJson(key, fileVal);

        ConfigurationManager cfg;
        cfg.loadFromFile(path);
        std::filesystem::remove(path);

        // No command-line override, no env var
        ArgvBuilder args({"prog"});
        cfg.loadFromCommandLine(args.argc(), args.argv());

        auto result = cfg.getValue<std::string>(key);
        RC_ASSERT(result.has_value());
        RC_ASSERT(result.value() == fileVal);
    });
}

// ---------------------------------------------------------------------------
// Property 14d: Defaults are used when no other source provides a value
// Validates: Requirements 9.5
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.5**
 *
 * For any key that has a built-in default, the default value must be returned
 * when no command-line argument, environment variable, or file config provides
 * a value for that key.
 */
TEST(ConfigurationProperties, DefaultsUsedWhenNoOtherSourcePresent) {
    rc::check("defaults are used when no other source provides a value", []() {
        // Pick one of the known default keys and its expected default value.
        // We use a fixed set to keep the test deterministic and avoid
        // needing to know all defaults generically.
        struct DefaultEntry {
            std::string key;
            std::string envVar;
            std::string defaultStr; // string representation for comparison
        };
        static const std::vector<DefaultEntry> kDefaults = {
            {"host",             "NETPROBE_HOST",             "localhost"},
            {"mode",             "NETPROBE_MODE",             "send"},
            {"log_level",        "NETPROBE_LOG_LEVEL",        "info"},
        };

        const auto idx = *rc::gen::inRange<std::size_t>(0, kDefaults.size());
        const auto& entry = kDefaults[idx];

        // Ensure env var is cleared
#ifdef _WIN32
        _putenv_s(entry.envVar.c_str(), "");
#else
        unsetenv(entry.envVar.c_str());
#endif

        ConfigurationManager cfg;
        // No file, no cmdline args
        ArgvBuilder args({"prog"});
        cfg.loadFromCommandLine(args.argc(), args.argv());

        auto result = cfg.getValue<std::string>(entry.key);
        RC_ASSERT(result.has_value());
        RC_ASSERT(result.value() == entry.defaultStr);
    });
}

// ---------------------------------------------------------------------------
// Property 14e: Priority is total — all four levels are strictly ordered
// Validates: Requirements 9.1, 9.2, 9.4, 9.5
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.1, 9.2, 9.4, 9.5**
 *
 * When all four sources provide different values for the same key, the result
 * must equal the command-line value (highest priority). When the command-line
 * value is removed, the env var value wins. When the env var is also removed,
 * the file value wins. This validates the complete priority chain.
 */
TEST(ConfigurationProperties, PriorityChainIsStrictlyOrdered) {
    rc::check("priority chain is strictly ordered across all four levels", []() {
        // Generate four distinct non-empty strings
        auto gen4 = rc::gen::tuple(
            rc::gen::nonEmpty(rc::gen::string<std::string>()),
            rc::gen::nonEmpty(rc::gen::string<std::string>()),
            rc::gen::nonEmpty(rc::gen::string<std::string>()),
            rc::gen::nonEmpty(rc::gen::string<std::string>()));
        auto [cmdVal, envVal, fileVal, defaultVal] = *gen4;

        // Ensure all four values are distinct so we can tell them apart
        RC_PRE(cmdVal != envVal && cmdVal != fileVal && cmdVal != defaultVal &&
               envVal != fileVal && envVal != defaultVal &&
               fileVal != defaultVal);

        const std::string key    = "host";
        const std::string envVar = "NETPROBE_HOST";

        // --- Level 1: cmdline wins over everything ---
        {
            auto path = writeTempJson(key, fileVal);
            EnvGuard envGuard(envVar, envVal);

            ConfigurationManager cfg;
            cfg.setDefault(key, ConfigValue{defaultVal});
            cfg.loadFromFile(path);
            std::filesystem::remove(path);

            ArgvBuilder args({"prog", "--" + key + "=" + cmdVal});
            cfg.loadFromCommandLine(args.argc(), args.argv());

            auto result = cfg.getValue<std::string>(key);
            RC_ASSERT(result.has_value());
            RC_ASSERT(result.value() == cmdVal);
        }

        // --- Level 2: env wins over file and defaults (no cmdline) ---
        {
            auto path = writeTempJson(key, fileVal);
            EnvGuard envGuard(envVar, envVal);

            ConfigurationManager cfg;
            cfg.setDefault(key, ConfigValue{defaultVal});
            cfg.loadFromFile(path);
            std::filesystem::remove(path);

            ArgvBuilder args({"prog"});  // no cmdline override
            cfg.loadFromCommandLine(args.argc(), args.argv());

            auto result = cfg.getValue<std::string>(key);
            RC_ASSERT(result.has_value());
            RC_ASSERT(result.value() == envVal);
        }

        // --- Level 3: file wins over defaults (no cmdline, no env) ---
        {
#ifdef _WIN32
            _putenv_s(envVar.c_str(), "");
#else
            unsetenv(envVar.c_str());
#endif
            auto path = writeTempJson(key, fileVal);

            ConfigurationManager cfg;
            cfg.setDefault(key, ConfigValue{defaultVal});
            cfg.loadFromFile(path);
            std::filesystem::remove(path);

            ArgvBuilder args({"prog"});
            cfg.loadFromCommandLine(args.argc(), args.argv());

            auto result = cfg.getValue<std::string>(key);
            RC_ASSERT(result.has_value());
            RC_ASSERT(result.value() == fileVal);
        }

        // --- Level 4: default used when nothing else is set ---
        {
#ifdef _WIN32
            _putenv_s(envVar.c_str(), "");
#else
            unsetenv(envVar.c_str());
#endif
            ConfigurationManager cfg;
            cfg.setDefault(key, ConfigValue{defaultVal});

            ArgvBuilder args({"prog"});
            cfg.loadFromCommandLine(args.argc(), args.argv());

            auto result = cfg.getValue<std::string>(key);
            RC_ASSERT(result.has_value());
            RC_ASSERT(result.value() == defaultVal);
        }
    });
}

} // namespace netprobe::test

// ===========================================================================
// Property 15: Configuration Validation Completeness
// Validates: Requirements 9.3
//
// For any invalid configuration value or missing required parameter, the
// configuration manager should detect the issue and provide a specific,
// actionable error message before system initialization.
// ===========================================================================

namespace netprobe::test {

// ---------------------------------------------------------------------------
// Helpers for Property 15
// ---------------------------------------------------------------------------

/// Build a ConfigurationManager with a single cmdline override for `key`.
static ConfigurationManager makeConfigWithInt(const std::string& key, int64_t value) {
    ConfigurationManager cfg;
    // Inject via cmdline: --key=<value>
    std::string arg = "--" + key + "=" + std::to_string(value);
    std::vector<std::string> storage = {"prog", arg};
    std::vector<char*> ptrs;
    for (auto& s : storage) ptrs.push_back(s.data());
    ptrs.push_back(nullptr);
    cfg.loadFromCommandLine(static_cast<int>(storage.size()), ptrs.data());
    return cfg;
}

static ConfigurationManager makeConfigWithString(const std::string& key,
                                                  const std::string& value) {
    ConfigurationManager cfg;
    std::string arg = "--" + key + "=" + value;
    std::vector<std::string> storage = {"prog", arg};
    std::vector<char*> ptrs;
    for (auto& s : storage) ptrs.push_back(s.data());
    ptrs.push_back(nullptr);
    cfg.loadFromCommandLine(static_cast<int>(storage.size()), ptrs.data());
    return cfg;
}

// ---------------------------------------------------------------------------
// Property 15a: Invalid port values always fail validation with INVALID_VALUE_RANGE
// Validates: Requirements 9.3
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.3**
 *
 * For any port value outside [1, 65535], validation must fail with
 * INVALID_VALUE_RANGE and the error message must mention "port".
 */
TEST(ConfigurationValidationProperties, InvalidPortAlwaysFailsValidation) {
    rc::check("port outside [1,65535] always fails validation", []() {
        // Generate a port that is definitely out of range
        const auto port = *rc::gen::oneOf(
            rc::gen::map(rc::gen::inRange<int64_t>(-10000, 1),
                         [](int64_t v) { return v; }),          // < 1
            rc::gen::map(rc::gen::inRange<int64_t>(65536, 70000),
                         [](int64_t v) { return v; })           // > 65535
        );

        auto cfg = makeConfigWithInt("port", port);
        auto result = cfg.validate();

        RC_ASSERT(!result.has_value());
        RC_ASSERT(result.error().code == ConfigErrorCode::INVALID_VALUE_RANGE);
        // Error message must mention the field name
        RC_ASSERT(result.error().message.find("port") != std::string::npos);
    });
}

// ---------------------------------------------------------------------------
// Property 15b: Valid port values always pass validation
// Validates: Requirements 9.3
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.3**
 *
 * For any port value within [1, 65535], validation must succeed (assuming all
 * other fields are at their valid defaults).
 */
TEST(ConfigurationValidationProperties, ValidPortAlwaysPassesValidation) {
    rc::check("port in [1,65535] always passes validation", []() {
        const auto port = *rc::gen::inRange<int64_t>(1, 65536); // [1, 65535]

        auto cfg = makeConfigWithInt("port", port);
        auto result = cfg.validate();

        RC_ASSERT(result.has_value());
    });
}

// ---------------------------------------------------------------------------
// Property 15c: Invalid packet_size values always fail validation
// Validates: Requirements 9.3
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.3**
 *
 * For any packet_size outside [1, 65536], validation must fail and the error
 * message must mention "packet_size".
 */
TEST(ConfigurationValidationProperties, InvalidPacketSizeAlwaysFailsValidation) {
    rc::check("packet_size outside [1,65536] always fails validation", []() {
        const auto size = *rc::gen::oneOf(
            rc::gen::map(rc::gen::inRange<int64_t>(-10000, 1),
                         [](int64_t v) { return v; }),           // < 1
            rc::gen::map(rc::gen::inRange<int64_t>(65537, 70000),
                         [](int64_t v) { return v; })            // > 65536
        );

        auto cfg = makeConfigWithInt("packet_size", size);
        auto result = cfg.validate();

        RC_ASSERT(!result.has_value());
        RC_ASSERT(result.error().message.find("packet_size") != std::string::npos);
    });
}

// ---------------------------------------------------------------------------
// Property 15d: Invalid mode strings always fail validation
// Validates: Requirements 9.3
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.3**
 *
 * For any mode string that is not one of {send, recv, response, server},
 * validation must fail and the error message must mention "mode".
 */
TEST(ConfigurationValidationProperties, InvalidModeAlwaysFailsValidation) {
    rc::check("invalid mode string always fails validation", []() {
        // Generate a string that is not a valid mode
        const auto mode = *rc::gen::suchThat(
            rc::gen::nonEmpty(rc::gen::string<std::string>()),
            [](const std::string& s) {
                const std::string lower = [&] {
                    std::string r = s;
                    std::transform(r.begin(), r.end(), r.begin(),
                                   [](unsigned char c) { return std::tolower(c); });
                    return r;
                }();
                return lower != "send" && lower != "recv" &&
                       lower != "response" && lower != "server";
            });

        auto cfg = makeConfigWithString("mode", mode);
        auto result = cfg.validate();

        RC_ASSERT(!result.has_value());
        RC_ASSERT(result.error().message.find("mode") != std::string::npos);
    });
}

// ---------------------------------------------------------------------------
// Property 15e: Invalid log_level strings always fail validation
// Validates: Requirements 9.3
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.3**
 *
 * For any log_level string that is not one of {trace, debug, info, warn,
 * error, fatal}, validation must fail and the error message must mention
 * "log_level".
 */
TEST(ConfigurationValidationProperties, InvalidLogLevelAlwaysFailsValidation) {
    rc::check("invalid log_level string always fails validation", []() {
        const auto level = *rc::gen::suchThat(
            rc::gen::nonEmpty(rc::gen::string<std::string>()),
            [](const std::string& s) {
                const std::string lower = [&] {
                    std::string r = s;
                    std::transform(r.begin(), r.end(), r.begin(),
                                   [](unsigned char c) { return std::tolower(c); });
                    return r;
                }();
                return lower != "trace" && lower != "debug" && lower != "info" &&
                       lower != "warn"  && lower != "error" && lower != "fatal";
            });

        auto cfg = makeConfigWithString("log_level", level);
        auto result = cfg.validate();

        RC_ASSERT(!result.has_value());
        RC_ASSERT(result.error().message.find("log_level") != std::string::npos);
    });
}

// ---------------------------------------------------------------------------
// Property 15f: A fully valid configuration always passes validation
// Validates: Requirements 9.3
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.3**
 *
 * For any combination of valid field values, validation must succeed.
 */
TEST(ConfigurationValidationProperties, ValidConfigurationAlwaysPassesValidation) {
    rc::check("valid configuration always passes validation", []() {
        // Generate valid values for each field
        const auto port       = *rc::gen::inRange<int64_t>(1, 65536);
        const auto packetSize = *rc::gen::inRange<int64_t>(1, 65537);
        static const std::vector<std::string> kModes   = {"send", "recv", "response", "server"};
        static const std::vector<std::string> kLevels  = {"trace", "debug", "info", "warn", "error", "fatal"};
        const auto mode       = *rc::gen::elementOf(kModes);
        const auto logLevel   = *rc::gen::elementOf(kLevels);

        ConfigurationManager cfg;
        // Inject all valid values via cmdline
        std::vector<std::string> storage = {
            "prog",
            "--port=" + std::to_string(port),
            "--packet_size=" + std::to_string(packetSize),
            "--mode=" + mode,
            "--log_level=" + logLevel,
        };
        std::vector<char*> ptrs;
        for (auto& s : storage) ptrs.push_back(s.data());
        ptrs.push_back(nullptr);
        cfg.loadFromCommandLine(static_cast<int>(storage.size()), ptrs.data());

        auto result = cfg.validate();
        RC_ASSERT(result.has_value());
    });
}

// ---------------------------------------------------------------------------
// Property 15g: Error messages always contain the field name
// Validates: Requirements 9.3
// ---------------------------------------------------------------------------

/**
 * **Validates: Requirements 9.3**
 *
 * For any validation failure, the error message must contain the name of the
 * offending field so the user knows exactly what to fix.
 */
TEST(ConfigurationValidationProperties, ErrorMessagesAlwaysContainFieldName) {
    rc::check("validation error messages always contain the field name", []() {
        // Pick one of the fields we know can be made invalid
        struct InvalidCase {
            std::string field;
            std::string value; // string form of an invalid value
        };
        static const std::vector<InvalidCase> kCases = {
            {"port",        "0"},
            {"port",        "65536"},
            {"packet_size", "0"},
            {"packet_size", "65537"},
            {"mode",        "invalid_mode_xyz"},
            {"log_level",   "invalid_level_xyz"},
        };

        const auto idx = *rc::gen::inRange<std::size_t>(0, kCases.size());
        const auto& c = kCases[idx];

        auto cfg = makeConfigWithString(c.field, c.value);
        auto result = cfg.validate();

        // Must fail
        RC_ASSERT(!result.has_value());
        // Message must mention the field
        RC_ASSERT(result.error().message.find(c.field) != std::string::npos);
        // fieldName optional must be set and match
        RC_ASSERT(result.error().fieldName.has_value());
        RC_ASSERT(result.error().fieldName.value() == c.field);
    });
}

} // namespace netprobe::test
