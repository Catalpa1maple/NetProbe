# Testing configuration
include(FetchContent)

# Fetch Google Test
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
    GIT_SHALLOW TRUE
)

# Fetch RapidCheck for property-based testing
FetchContent_Declare(
    rapidcheck
    GIT_REPOSITORY https://github.com/emil-e/rapidcheck.git
    GIT_TAG master
    GIT_SHALLOW TRUE
)

# Make dependencies available
FetchContent_MakeAvailable(googletest rapidcheck)

# Prevent overriding the parent project's compiler/linker settings on Windows
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)

# Test source files
set(TEST_SOURCES
    # Unit tests
    unit/test_configuration_manager.cpp
    unit/test_thread_pool.cpp
    unit/test_network_client.cpp
    unit/test_network_server.cpp
    unit/test_protocol_handlers.cpp
    unit/test_metrics_collector.cpp
    unit/test_logger.cpp
    
    # Property-based tests
    property/test_client_properties.cpp
    property/test_server_properties.cpp
    property/test_configuration_properties.cpp
    property/test_metrics_properties.cpp
    property/test_error_handling_properties.cpp
    property/test_logging_properties.cpp
    
    # Integration tests
    integration/test_end_to_end.cpp
    integration/test_cross_platform.cpp
    
    # Test utilities
    utils/test_helpers.cpp
    utils/mock_objects.cpp
)

# Create test executable
add_executable(netprobe_tests ${TEST_SOURCES})

# Link test dependencies
target_link_libraries(netprobe_tests
    PRIVATE
        netprobe_core
        gtest
        gtest_main
        gmock
        gmock_main
        rapidcheck
)

# Include directories for tests
target_include_directories(netprobe_tests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/utils
        ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

# Set test properties
set_target_properties(netprobe_tests PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)

# Compiler definitions for tests
target_compile_definitions(netprobe_tests
    PRIVATE
        TESTING_BUILD
        $<$<CONFIG:Debug>:DEBUG_BUILD>
)

# Discover and register tests
include(GoogleTest)
gtest_discover_tests(netprobe_tests
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)

# Custom test targets
add_custom_target(run_unit_tests
    COMMAND netprobe_tests --gtest_filter="*Unit*"
    DEPENDS netprobe_tests
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    COMMENT "Running unit tests"
)

add_custom_target(run_property_tests
    COMMAND netprobe_tests --gtest_filter="*Property*"
    DEPENDS netprobe_tests
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    COMMENT "Running property-based tests"
)

add_custom_target(run_integration_tests
    COMMAND netprobe_tests --gtest_filter="*Integration*"
    DEPENDS netprobe_tests
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    COMMENT "Running integration tests"
)

# Coverage target (if available)
if(CMAKE_BUILD_TYPE STREQUAL "Debug" AND NOT WIN32)
    find_program(GCOV_PATH gcov)
    find_program(LCOV_PATH lcov)
    find_program(GENHTML_PATH genhtml)
    
    if(GCOV_PATH AND LCOV_PATH AND GENHTML_PATH)
        add_custom_target(coverage
            COMMAND ${LCOV_PATH} --directory . --capture --output-file coverage.info
            COMMAND ${LCOV_PATH} --remove coverage.info '/usr/*' --output-file coverage.info
            COMMAND ${LCOV_PATH} --list coverage.info
            COMMAND ${GENHTML_PATH} -o coverage coverage.info
            WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
            COMMENT "Generating code coverage report"
        )
        
        add_dependencies(coverage netprobe_tests)
    endif()
endif()

# Benchmark target (optional)
add_custom_target(benchmark
    COMMAND netprobe_tests --gtest_filter="*Benchmark*"
    DEPENDS netprobe_tests
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    COMMENT "Running benchmark tests"
)