#pragma once

/**
 * @brief Convenience umbrella header for the netprobe core layer.
 *
 * Including this single header provides access to:
 *  - expected<T,E> / unexpected<E>  (expected.hpp)
 *  - All error codes and data structures (types.hpp)
 *  - All abstract interfaces (interfaces.hpp)
 */

#include "expected.hpp"
#include "types.hpp"
#include "interfaces.hpp"
