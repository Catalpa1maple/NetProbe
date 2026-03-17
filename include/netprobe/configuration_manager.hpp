#pragma once

#include "netprobe/core/interfaces.hpp"
#include "netprobe/core/types.hpp"
#include <functional>
#include <map>
#include <string>
#include <filesystem>
#include <unordered_set>
#include <vector>

namespace netprobe {

/**
 * @brief Concrete ConfigurationManager supporting multiple input sources.
 *
 * Priority hierarchy (highest to lowest):
 *   1. Command-line arguments  (--key=value or --key value)
 *   2. Environment variables   (NETPROBE_<KEY> where KEY is upper-cased)
 *   3. JSON configuration file
 *   4. Built-in defaults
 *
 * Supported environment variable mappings:
 *   NETPROBE_HOST  -> "host"
 *   NETPROBE_PORT  -> "port"
 *   NETPROBE_MODE  -> "mode"
 *   NETPROBE_LOG_LEVEL -> "log_level"
 *   NETPROBE_PACKET_SIZE -> "packet_size"
 *   NETPROBE_INTERVAL -> "interval"
 *   NETPROBE_MAX_CONNECTIONS -> "max_connections"
 *   NETPROBE_THREAD_POOL_SIZE -> "thread_pool_size"
 *   NETPROBE_CONFIG_FILE -> "config_file"
 */
class ConfigurationManager : public core::IConfigurationManager {
public:
    /// Signature for custom validator callbacks.
    /// Receives the full merged config map; returns nullopt on success or an
    /// error describing the problem.
    using ConfigValidator = std::function<
        std::optional<core::ConfigError>(const std::map<std::string, core::ConfigValue>&)>;

    ConfigurationManager();

    /**
     * @brief Load configuration from a JSON file.
     * @param configPath Path to the JSON configuration file.
     * @return Success or ConfigError.
     */
    core::expected<void, core::ConfigError> loadFromFile(
        const std::filesystem::path& configPath) override;

    /**
     * @brief Parse command-line arguments.
     *
     * Supported formats:
     *   --key=value
     *   --key value
     *   --flag          (boolean true)
     *
     * @param argc Argument count.
     * @param argv Argument values.
     * @return Success or ConfigError.
     */
    core::expected<void, core::ConfigError> loadFromCommandLine(
        int argc, char* argv[]) override;

    /**
     * @brief Validate the merged configuration.
     *
     * Checks built-in rules (host non-empty, interval/max_connections/buffer_size
     * positive, log_level in allowed set, etc.) and then runs any registered
     * custom validators.
     *
     * @return Success or ConfigError with a specific, actionable message.
     */
    core::expected<void, core::ConfigError> validate() const override;

    /**
     * @brief Update a safe parameter at runtime without reloading the full config.
     *
     * Only the following keys are considered safe for runtime updates:
     *   log_level, interval
     *
     * Attempting to update any other key returns an error.
     *
     * @param key   Configuration key to update.
     * @param value New value.
     * @return Success or ConfigError.
     */
    core::expected<void, core::ConfigError> setRuntimeValue(
        const std::string& key, const core::ConfigValue& value);

    /**
     * @brief Register a custom validator that runs during validate().
     *
     * Validators are called in registration order after the built-in checks.
     * The first failing validator short-circuits the rest.
     *
     * @param validator Callable matching the ConfigValidator signature.
     */
    void addValidator(ConfigValidator validator);

    /**
     * @brief Set a default value for a key.
     * @param key   Configuration key.
     * @param value Default value.
     */
    void setDefault(const std::string& key, const core::ConfigValue& value);

    /**
     * @brief Check whether a key is present in any source.
     */
    bool hasKey(const std::string& key) const;

    /**
     * @brief Return all keys present across all sources.
     */
    std::vector<std::string> keys() const;

protected:
    core::expected<core::ConfigValue, core::ConfigError> getRawValue(
        const std::string& key) const override;

private:
    // Ordered from lowest to highest priority (index 0 = defaults, 3 = cmdline)
    std::map<std::string, core::ConfigValue> defaults_;
    std::map<std::string, core::ConfigValue> fileConfig_;
    std::map<std::string, core::ConfigValue> envConfig_;
    std::map<std::string, core::ConfigValue> cmdlineConfig_;
    /// Runtime overrides (highest priority, only for safe keys).
    std::map<std::string, core::ConfigValue> runtimeConfig_;

    /// User-registered validators run after built-in checks.
    std::vector<ConfigValidator> validators_;

    /// Keys that may be changed at runtime.
    static const std::unordered_set<std::string> kSafeRuntimeKeys;

    /// Load environment variable overrides into envConfig_.
    void loadEnvironmentVariables();

    /// Parse a single JSON file into a flat key->value map.
    core::expected<void, core::ConfigError> parseJsonFile(
        const std::filesystem::path& path);

    /// Parse a single --key=value or --key value token pair.
    static core::expected<std::pair<std::string, core::ConfigValue>, core::ConfigError>
    parseArgument(const std::string& arg, const std::string* nextArg, bool& consumed);

    /// Attempt to coerce a string into the most appropriate ConfigValue type.
    static core::ConfigValue coerceString(const std::string& s);

    /// Build a merged snapshot of all config layers (for custom validators).
    std::map<std::string, core::ConfigValue> mergedSnapshot() const;
};

} // namespace netprobe
