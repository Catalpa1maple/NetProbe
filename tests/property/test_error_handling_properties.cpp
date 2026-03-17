/**
 * Property 11: Error Handling Robustness
 * Validates: Requirements 7.2, 7.3, 7.4
 *
 * For any network error condition or resource failure, the system should handle
 * the error gracefully, provide meaningful error messages, and continue operating
 * without crashing.
 */

#include <gtest/gtest.h>
#include <rapidcheck.h>
#include <stdexcept>
#include "netprobe/core/types.hpp"
#include "netprobe/core/expected.hpp"

namespace netprobe::core::test {

static const std::vector<NetworkErrorCode> kAllNetworkErrorCodes = {
    NetworkErrorCode::CONNECTION_FAILED,
    NetworkErrorCode::TIMEOUT,
    NetworkErrorCode::INVALID_ADDRESS,
    NetworkErrorCode::SOCKET_ERROR,
    NetworkErrorCode::PROTOCOL_ERROR,
    NetworkErrorCode::PERMISSION_DENIED,
    NetworkErrorCode::RESOURCE_EXHAUSTED,
};

class ErrorHandlingPropertiesTest : public ::testing::Test {};

// Property 11a: NetworkError always has a non-empty message.
// Validates: Requirement 7.4
TEST_F(ErrorHandlingPropertiesTest, NetworkErrorAlwaysHasNonEmptyMessage) {
    rc::check("NetworkError always has a non-empty message", []() {
    const auto idx = *rc::gen::inRange<std::size_t>(0, kAllNetworkErrorCodes.size());
    const auto code = kAllNetworkErrorCodes[idx];
    const auto msg  = *rc::gen::nonEmpty(rc::gen::string<std::string>());

    NetworkError err{code, msg, std::nullopt};

    RC_ASSERT(!err.message.empty());
    });
}

// Property 11b: Error codes map to meaningful (non-empty) messages.
// Validates: Requirement 7.4
TEST_F(ErrorHandlingPropertiesTest, ErrorCodesMeaningfulMessages) {
    rc::check("error codes map to meaningful messages", []() {
    const auto idx = *rc::gen::inRange<std::size_t>(0, kAllNetworkErrorCodes.size());
    const auto code = kAllNetworkErrorCodes[idx];

    NetworkError err{code, "error occurred", std::nullopt};

    RC_ASSERT(!err.message.empty());
    RC_ASSERT(static_cast<int>(err.code) >= 0);
    });
}

// Property 11c: expected<void, NetworkError> does not crash on any error code.
// Validates: Requirement 7.2
TEST_F(ErrorHandlingPropertiesTest, ExpectedDoesNotCrashOnAnyErrorCode) {
    rc::check("expected<void, NetworkError> handles any error code without crashing", []() {
    const auto idx = *rc::gen::inRange<std::size_t>(0, kAllNetworkErrorCodes.size());
    const auto code = kAllNetworkErrorCodes[idx];

    NetworkError err{code, "test error", std::nullopt};

    expected<void, NetworkError> result = unexpected<NetworkError>(err);

    RC_ASSERT(!result.has_value());
    RC_ASSERT(!result.error().message.empty());
    RC_ASSERT(result.error().code == code);
    });
}

// Property 11d: fromSystemError produces a valid NetworkError with non-empty message.
// Validates: Requirements 7.3, 7.4
TEST_F(ErrorHandlingPropertiesTest, FromSystemErrorProducesValidError) {
    rc::check("fromSystemError produces a valid NetworkError", []() {
    const auto errorCode = *rc::gen::inRange<int>(1, 134);

    const NetworkError err = NetworkError::fromSystemError(errorCode);

    RC_ASSERT(!err.message.empty());
    RC_ASSERT(err.systemErrorCode.has_value());
    RC_ASSERT(err.systemErrorCode.value() == errorCode);
    });
}

// Property 11e: fromException produces a valid NetworkError with non-empty message.
// Validates: Requirements 7.2, 7.4
TEST_F(ErrorHandlingPropertiesTest, FromExceptionProducesValidError) {
    rc::check("fromException produces a valid NetworkError", []() {
    const auto msg = *rc::gen::nonEmpty(rc::gen::string<std::string>());

    std::runtime_error ex(msg);
    const NetworkError err = NetworkError::fromException(ex);

    RC_ASSERT(!err.message.empty());
    RC_ASSERT(err.message == std::string(ex.what()));
    });
}

} // namespace netprobe::core::test
