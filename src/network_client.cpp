#include "netprobe/core/interfaces.hpp"
#include "netprobe/core/types.hpp"

namespace netprobe::core {

// Placeholder implementation - will be implemented in later tasks
class NetworkClient {
public:
    enum class Mode { SEND, RECV, RESPONSE };
    
    // Placeholder methods
    expected<void, NetworkError> initialize() {
        return {};
    }
    
    expected<void, NetworkError> run(Mode mode) {
        // Placeholder implementation
        return {};
    }
};

} // namespace netprobe::core