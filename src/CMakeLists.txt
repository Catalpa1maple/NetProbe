# Source files for the core library
set(CORE_SOURCES
    # Core infrastructure
    common.cpp
    
    # Network components
    network_client.cpp
    network_server.cpp
    
    # Protocol handlers
    tcp_protocol_handler.cpp
    udp_protocol_handler.cpp
    
    # Infrastructure components
    thread_pool.cpp
    configuration_manager.cpp
    metrics_collector.cpp
    logger.cpp
)

# Create the core library
add_library(netprobe_core STATIC ${CORE_SOURCES})

# Link libraries
target_link_libraries(netprobe_core
    PUBLIC
        Threads::Threads
        OpenSSL::SSL
        OpenSSL::Crypto
)

# Platform-specific libraries
if(WIN32)
    target_link_libraries(netprobe_core PUBLIC ws2_32 wsock32)
elseif(UNIX)
    target_link_libraries(netprobe_core PUBLIC dl)
endif()

# Set target properties
set_target_properties(netprobe_core PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

# Include directories
target_include_directories(netprobe_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/../include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)

# Compiler definitions
target_compile_definitions(netprobe_core
    PRIVATE
        $<$<CONFIG:Debug>:DEBUG_BUILD>
        $<$<CONFIG:Release>:RELEASE_BUILD>
)

# Client executable
add_executable(netprobe_client net_probe_client.cpp)
target_link_libraries(netprobe_client PRIVATE netprobe_core)

# Server executable
add_executable(netprobe_server net_probe_server.cpp)
target_link_libraries(netprobe_server PRIVATE netprobe_core)

# Set executable properties
set_target_properties(netprobe_client netprobe_server PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)

# Install targets
install(TARGETS netprobe_core netprobe_client netprobe_server
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)