#include "netprobe/configuration_manager.hpp"
#include "netprobe/core/types.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_set>

namespace netprobe {

using namespace core;

// ---------------------------------------------------------------------------
// Static data
// ---------------------------------------------------------------------------

const std::unordered_set<std::string> ConfigurationManager::kSafeRuntimeKeys = {
    "log_level",
    "interval",
};

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

namespace {

/// Trim leading/trailing whitespace from a string.
std::string trim(const std::string& s) {
    const auto begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    const auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

/// Convert a string to lower-case.
std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

/// Return true if the string looks like an integer (optional leading '-').
bool looksLikeInt(const std::string& s) {
    if (s.empty()) return false;
    size_t start = (s[0] == '-') ? 1 : 0;
    if (start == s.size()) return false;
    return std::all_of(s.begin() + start, s.end(),
                       [](unsigned char c) { return std::isdigit(c); });
}

/// Return true if the string looks like a floating-point number.
bool looksLikeDouble(const std::string& s) {
    if (s.empty()) return false;
    bool hasDot = false;
    size_t start = (s[0] == '-') ? 1 : 0;
    if (start == s.size()) return false;
    for (size_t i = start; i < s.size(); ++i) {
        if (s[i] == '.') {
            if (hasDot) return false;
            hasDot = true;
        } else if (!std::isdigit(static_cast<unsigned char>(s[i]))) {
            return false;
        }
    }
    return hasDot;
}

// ---------------------------------------------------------------------------
// Minimal hand-rolled JSON parser
// ---------------------------------------------------------------------------

struct JsonParser {
    const std::string& src;
    size_t pos{0};

    void skipWs() {
        while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos])))
            ++pos;
    }

    char peek() const { return pos < src.size() ? src[pos] : '\0'; }
    char consume() { return src[pos++]; }

    bool expect(char c) {
        skipWs();
        if (peek() == c) { consume(); return true; }
        return false;
    }

    // Parse a JSON string (returns content without quotes).
    expected<std::string, ConfigError> parseString() {
        skipWs();
        if (peek() != '"')
            return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                          "Expected '\"'", std::nullopt});
        consume(); // opening "
        std::string result;
        while (pos < src.size() && src[pos] != '"') {
            if (src[pos] == '\\') {
                ++pos;
                if (pos >= src.size())
                    return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                                  "Unexpected end of string escape",
                                                  std::nullopt});
                switch (src[pos]) {
                    case '"':  result += '"';  break;
                    case '\\': result += '\\'; break;
                    case '/':  result += '/';  break;
                    case 'n':  result += '\n'; break;
                    case 'r':  result += '\r'; break;
                    case 't':  result += '\t'; break;
                    default:   result += src[pos]; break;
                }
            } else {
                result += src[pos];
            }
            ++pos;
        }
        if (pos >= src.size())
            return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                          "Unterminated string", std::nullopt});
        consume(); // closing "
        return result;
    }

    // Parse a JSON value and return it as a ConfigValue.
    expected<ConfigValue, ConfigError> parseValue() {
        skipWs();
        char c = peek();

        if (c == '"') {
            auto s = parseString();
            if (!s) return unexpected(s.error());
            return ConfigValue{s.value()};
        }

        if (c == 't') {
            if (src.substr(pos, 4) == "true") { pos += 4; return ConfigValue{true}; }
            return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                          "Invalid token", std::nullopt});
        }
        if (c == 'f') {
            if (src.substr(pos, 5) == "false") { pos += 5; return ConfigValue{false}; }
            return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                          "Invalid token", std::nullopt});
        }
        if (c == 'n') {
            if (src.substr(pos, 4) == "null") { pos += 4; return ConfigValue{std::string{}}; }
            return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                          "Invalid token", std::nullopt});
        }

        // Number
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            std::string num;
            if (c == '-') { num += consume(); }
            while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos])))
                num += consume();
            bool isFloat = false;
            if (pos < src.size() && src[pos] == '.') {
                isFloat = true;
                num += consume();
                while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos])))
                    num += consume();
            }
            // exponent
            if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
                isFloat = true;
                num += consume();
                if (pos < src.size() && (src[pos] == '+' || src[pos] == '-'))
                    num += consume();
                while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos])))
                    num += consume();
            }
            try {
                if (isFloat) return ConfigValue{std::stod(num)};
                return ConfigValue{static_cast<int64_t>(std::stoll(num))};
            } catch (...) {
                return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                              "Invalid number: " + num, std::nullopt});
            }
        }

        // Array of strings -> std::vector<std::string>
        if (c == '[') {
            consume();
            std::vector<std::string> arr;
            skipWs();
            if (peek() == ']') { consume(); return ConfigValue{arr}; }
            while (true) {
                auto elem = parseValue();
                if (!elem) return unexpected(elem.error());
                if (auto* s = std::get_if<std::string>(&elem.value()))
                    arr.push_back(*s);
                else
                    arr.push_back(""); // non-string array elements stored as empty
                skipWs();
                if (peek() == ']') { consume(); break; }
                if (!expect(','))
                    return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                                  "Expected ',' in array", std::nullopt});
            }
            return ConfigValue{arr};
        }

        return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                      std::string("Unexpected character: ") + c,
                                      std::nullopt});
    }

    // Parse a flat JSON object into a map (nested objects are skipped).
    expected<std::map<std::string, ConfigValue>, ConfigError> parseObject() {
        skipWs();
        if (!expect('{'))
            return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                          "Expected '{'", std::nullopt});
        std::map<std::string, ConfigValue> result;
        skipWs();
        if (peek() == '}') { consume(); return result; }

        while (true) {
            auto key = parseString();
            if (!key) return unexpected(key.error());
            if (!expect(':'))
                return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                              "Expected ':'", std::nullopt});
            skipWs();
            // Skip nested objects
            if (peek() == '{') {
                int depth = 1;
                consume();
                while (pos < src.size() && depth > 0) {
                    char ch = consume();
                    if (ch == '{') ++depth;
                    else if (ch == '}') --depth;
                    else if (ch == '"') {
                        // skip string
                        while (pos < src.size() && src[pos] != '"') {
                            if (src[pos] == '\\') ++pos;
                            ++pos;
                        }
                        if (pos < src.size()) ++pos;
                    }
                }
            } else {
                auto val = parseValue();
                if (!val) return unexpected(val.error());
                result[key.value()] = val.value();
            }
            skipWs();
            if (peek() == '}') { consume(); break; }
            if (!expect(','))
                return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                              "Expected ',' in object", std::nullopt});
        }
        return result;
    }
};

} // anonymous namespace

// ---------------------------------------------------------------------------
// ConfigurationManager
// ---------------------------------------------------------------------------

ConfigurationManager::ConfigurationManager() {
    // Register built-in defaults
    defaults_["host"]             = std::string{"localhost"};
    defaults_["port"]             = int64_t{8080};
    defaults_["mode"]             = std::string{"send"};
    defaults_["log_level"]        = std::string{"info"};
    defaults_["packet_size"]      = int64_t{1024};
    defaults_["interval"]         = int64_t{1000};
    defaults_["max_connections"]  = int64_t{1000};
    defaults_["thread_pool_size"] = int64_t{static_cast<int64_t>(
                                        std::max(1u, std::thread::hardware_concurrency()))};
    defaults_["persistent_connection"] = bool{false};
    defaults_["buffer_size"]      = int64_t{8192};
}

// ---------------------------------------------------------------------------

void ConfigurationManager::setDefault(const std::string& key, const ConfigValue& value) {
    defaults_[key] = value;
}

// ---------------------------------------------------------------------------

bool ConfigurationManager::hasKey(const std::string& key) const {
    return cmdlineConfig_.count(key) || envConfig_.count(key) ||
           fileConfig_.count(key)    || defaults_.count(key);
}

// ---------------------------------------------------------------------------

std::vector<std::string> ConfigurationManager::keys() const {
    std::map<std::string, bool> seen;
    for (auto& [k, _] : defaults_)    seen[k] = true;
    for (auto& [k, _] : fileConfig_)  seen[k] = true;
    for (auto& [k, _] : envConfig_)   seen[k] = true;
    for (auto& [k, _] : cmdlineConfig_) seen[k] = true;
    std::vector<std::string> result;
    result.reserve(seen.size());
    for (auto& [k, _] : seen) result.push_back(k);
    return result;
}

// ---------------------------------------------------------------------------

expected<ConfigValue, ConfigError> ConfigurationManager::getRawValue(
    const std::string& key) const {
    // Priority: runtime > cmdline > env > file > defaults
    if (auto it = runtimeConfig_.find(key); it != runtimeConfig_.end())
        return it->second;
    if (auto it = cmdlineConfig_.find(key); it != cmdlineConfig_.end())
        return it->second;
    if (auto it = envConfig_.find(key); it != envConfig_.end())
        return it->second;
    if (auto it = fileConfig_.find(key); it != fileConfig_.end())
        return it->second;
    if (auto it = defaults_.find(key); it != defaults_.end())
        return it->second;
    return unexpected(ConfigError{
        ConfigErrorCode::MISSING_REQUIRED_FIELD,
        "Key not found: " + key,
        key
    });
}

// ---------------------------------------------------------------------------

expected<void, ConfigError> ConfigurationManager::loadFromFile(
    const std::filesystem::path& configPath) {
    return parseJsonFile(configPath);
}

// ---------------------------------------------------------------------------

expected<void, ConfigError> ConfigurationManager::parseJsonFile(
    const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) {
        return unexpected(ConfigError{
            ConfigErrorCode::FILE_NOT_FOUND,
            "Configuration file not found: " + path.string(),
            std::nullopt
        });
    }

    std::ifstream file(path);
    if (!file.is_open()) {
        return unexpected(ConfigError{
            ConfigErrorCode::FILE_NOT_FOUND,
            "Cannot open configuration file: " + path.string(),
            std::nullopt
        });
    }

    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();

    JsonParser parser{content};
    auto result = parser.parseObject();
    if (!result) return unexpected(result.error());

    for (auto& [k, v] : result.value())
        fileConfig_[k] = v;

    return {};
}

// ---------------------------------------------------------------------------

void ConfigurationManager::loadEnvironmentVariables() {
    // Map of NETPROBE_<SUFFIX> -> config key
    static const std::pair<const char*, const char*> envMap[] = {
        {"NETPROBE_HOST",             "host"},
        {"NETPROBE_PORT",             "port"},
        {"NETPROBE_MODE",             "mode"},
        {"NETPROBE_LOG_LEVEL",        "log_level"},
        {"NETPROBE_PACKET_SIZE",      "packet_size"},
        {"NETPROBE_INTERVAL",         "interval"},
        {"NETPROBE_MAX_CONNECTIONS",  "max_connections"},
        {"NETPROBE_THREAD_POOL_SIZE", "thread_pool_size"},
        {"NETPROBE_CONFIG_FILE",      "config_file"},
        {"NETPROBE_PERSISTENT_CONNECTION", "persistent_connection"},
        {"NETPROBE_BUFFER_SIZE",      "buffer_size"},
    };

    for (auto& [envVar, key] : envMap) {
        const char* val = std::getenv(envVar);
        if (val != nullptr) {
            envConfig_[key] = coerceString(val);
        }
    }
}

// ---------------------------------------------------------------------------

ConfigValue ConfigurationManager::coerceString(const std::string& s) {
    const std::string lower = toLower(trim(s));
    if (lower == "true")  return bool{true};
    if (lower == "false") return bool{false};
    if (looksLikeInt(s)) {
        try { return int64_t{std::stoll(s)}; } catch (...) {}
    }
    if (looksLikeDouble(s)) {
        try { return double{std::stod(s)}; } catch (...) {}
    }
    return std::string{s};
}

// ---------------------------------------------------------------------------

expected<std::pair<std::string, ConfigValue>, ConfigError>
ConfigurationManager::parseArgument(const std::string& arg,
                                    const std::string* nextArg,
                                    bool& consumed) {
    consumed = false;
    if (arg.size() < 2 || arg[0] != '-' || arg[1] != '-')
        return unexpected(ConfigError{ConfigErrorCode::PARSE_ERROR,
                                      "Not a flag: " + arg, std::nullopt});

    const std::string body = arg.substr(2); // strip leading "--"
    auto eqPos = body.find('=');
    if (eqPos != std::string::npos) {
        // --key=value
        std::string key = body.substr(0, eqPos);
        std::string val = body.substr(eqPos + 1);
        return std::make_pair(key, coerceString(val));
    }

    // --key value  OR  --flag (boolean)
    if (nextArg && !nextArg->empty() && (*nextArg)[0] != '-') {
        consumed = true;
        return std::make_pair(body, coerceString(*nextArg));
    }

    // Boolean flag
    return std::make_pair(body, ConfigValue{true});
}

// ---------------------------------------------------------------------------

expected<void, ConfigError> ConfigurationManager::loadFromCommandLine(
    int argc, char* argv[]) {
    // Load env vars at the same time (idempotent)
    loadEnvironmentVariables();

    // argv[0] is the program name – skip it
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg.size() < 2 || arg[0] != '-') continue; // positional – skip

        std::string nextArgStr;
        bool hasNext = (i + 1 < argc);
        if (hasNext) nextArgStr = argv[i + 1];

        bool consumed = false;
        auto result = parseArgument(arg,
                                    hasNext ? &nextArgStr : nullptr,
                                    consumed);
        if (!result) {
            // Non-flag arguments are silently skipped
            continue;
        }
        cmdlineConfig_[result.value().first] = result.value().second;
        if (consumed) ++i;
    }
    return {};
}

// ---------------------------------------------------------------------------

expected<void, ConfigError> ConfigurationManager::validate() const {
    // --- host: must be non-empty ---
    auto hostResult = getRawValue("host");
    if (hostResult) {
        if (auto* h = std::get_if<std::string>(&hostResult.value())) {
            if (trim(*h).empty()) {
                return unexpected(ConfigError{
                    ConfigErrorCode::INVALID_VALUE_RANGE,
                    "Field 'host' must not be empty",
                    std::string{"host"}
                });
            }
        }
    }

    // --- port: 1-65535 ---
    auto portResult = getRawValue("port");
    if (portResult) {
        if (auto* p = std::get_if<int64_t>(&portResult.value())) {
            if (*p < 1 || *p > 65535) {
                return unexpected(ConfigError{
                    ConfigErrorCode::INVALID_VALUE_RANGE,
                    "Field 'port' must be between 1 and 65535, got: " + std::to_string(*p),
                    std::string{"port"}
                });
            }
        }
    }

    // --- interval: must be positive ---
    auto intervalResult = getRawValue("interval");
    if (intervalResult) {
        if (auto* iv = std::get_if<int64_t>(&intervalResult.value())) {
            if (*iv <= 0) {
                return unexpected(ConfigError{
                    ConfigErrorCode::INVALID_VALUE_RANGE,
                    "Field 'interval' must be a positive integer (milliseconds), got: " +
                        std::to_string(*iv),
                    std::string{"interval"}
                });
            }
        }
    }

    // --- max_connections: must be positive ---
    auto maxConnResult = getRawValue("max_connections");
    if (maxConnResult) {
        if (auto* mc = std::get_if<int64_t>(&maxConnResult.value())) {
            if (*mc <= 0) {
                return unexpected(ConfigError{
                    ConfigErrorCode::INVALID_VALUE_RANGE,
                    "Field 'max_connections' must be a positive integer, got: " +
                        std::to_string(*mc),
                    std::string{"max_connections"}
                });
            }
        }
    }

    // --- buffer_size: must be positive ---
    auto bufResult = getRawValue("buffer_size");
    if (bufResult) {
        if (auto* bs = std::get_if<int64_t>(&bufResult.value())) {
            if (*bs <= 0) {
                return unexpected(ConfigError{
                    ConfigErrorCode::INVALID_VALUE_RANGE,
                    "Field 'buffer_size' must be a positive integer (bytes), got: " +
                        std::to_string(*bs),
                    std::string{"buffer_size"}
                });
            }
        }
    }

    // --- packet_size: 1 byte to 64 KB ---
    auto psResult = getRawValue("packet_size");
    if (psResult) {
        if (auto* p = std::get_if<int64_t>(&psResult.value())) {
            if (*p < 1 || *p > 65536) {
                return unexpected(ConfigError{
                    ConfigErrorCode::INVALID_VALUE_RANGE,
                    "Field 'packet_size' must be between 1 and 65536 bytes, got: " +
                        std::to_string(*p),
                    std::string{"packet_size"}
                });
            }
        }
    }

    // --- mode: send | recv | response | server ---
    auto modeResult = getRawValue("mode");
    if (modeResult) {
        if (auto* m = std::get_if<std::string>(&modeResult.value())) {
            const std::string lower = toLower(*m);
            if (lower != "send" && lower != "recv" && lower != "response" &&
                lower != "server") {
                return unexpected(ConfigError{
                    ConfigErrorCode::INVALID_VALUE_RANGE,
                    "Field 'mode' must be one of: send, recv, response, server. Got: '" +
                        *m + "'",
                    std::string{"mode"}
                });
            }
        }
    }

    // --- log_level: trace | debug | info | warn | error | fatal ---
    auto logResult = getRawValue("log_level");
    if (logResult) {
        if (auto* lv = std::get_if<std::string>(&logResult.value())) {
            const std::string lower = toLower(*lv);
            static const std::unordered_set<std::string> validLevels{
                "trace", "debug", "info", "warn", "error", "fatal"};
            if (validLevels.find(lower) == validLevels.end()) {
                return unexpected(ConfigError{
                    ConfigErrorCode::INVALID_VALUE_RANGE,
                    "Field 'log_level' must be one of: trace, debug, info, warn, error, "
                    "fatal. Got: '" + *lv + "'",
                    std::string{"log_level"}
                });
            }
        }
    }

    // --- thread_pool_size: >= 1 ---
    auto tpsResult = getRawValue("thread_pool_size");
    if (tpsResult) {
        if (auto* t = std::get_if<int64_t>(&tpsResult.value())) {
            if (*t < 1) {
                return unexpected(ConfigError{
                    ConfigErrorCode::INVALID_VALUE_RANGE,
                    "Field 'thread_pool_size' must be >= 1, got: " + std::to_string(*t),
                    std::string{"thread_pool_size"}
                });
            }
        }
    }

    // --- Custom validators ---
    if (!validators_.empty()) {
        auto snapshot = mergedSnapshot();
        for (const auto& validator : validators_) {
            auto err = validator(snapshot);
            if (err.has_value()) {
                return unexpected(std::move(*err));
            }
        }
    }

    return {};
}

// ---------------------------------------------------------------------------

expected<void, ConfigError> ConfigurationManager::setRuntimeValue(
    const std::string& key, const ConfigValue& value) {
    if (kSafeRuntimeKeys.find(key) == kSafeRuntimeKeys.end()) {
        return unexpected(ConfigError{
            ConfigErrorCode::VALIDATION_FAILED,
            "Field '" + key + "' cannot be changed at runtime. "
            "Safe runtime keys are: log_level, interval",
            key
        });
    }
    runtimeConfig_[key] = value;
    return {};
}

// ---------------------------------------------------------------------------

void ConfigurationManager::addValidator(ConfigValidator validator) {
    validators_.push_back(std::move(validator));
}

// ---------------------------------------------------------------------------

std::map<std::string, ConfigValue> ConfigurationManager::mergedSnapshot() const {
    // Build merged view in priority order (lowest first, higher overwrites)
    std::map<std::string, ConfigValue> snapshot;
    for (auto& [k, v] : defaults_)      snapshot[k] = v;
    for (auto& [k, v] : fileConfig_)    snapshot[k] = v;
    for (auto& [k, v] : envConfig_)     snapshot[k] = v;
    for (auto& [k, v] : cmdlineConfig_) snapshot[k] = v;
    for (auto& [k, v] : runtimeConfig_) snapshot[k] = v;
    return snapshot;
}

} // namespace netprobe
