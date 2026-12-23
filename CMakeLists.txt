cmake_minimum_required(VERSION 3.14)
project(HttpClient VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Options
option(HTTPCLIENT_BUILD_EXAMPLES "Build HttpClient example programs" OFF)
option(HTTPCLIENT_BUILD_TESTS "Build HttpClient tests" OFF)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Dependencies
find_package(CURL 8.10.0 REQUIRED)
find_package(Threads REQUIRED)

# HttpClient library
add_library(HttpClient
    src/HttpClient.cpp
)
add_library(HttpClient::HttpClient ALIAS HttpClient)

set_target_properties(HttpClient PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
)
target_compile_features(HttpClient PUBLIC cxx_std_17)
target_include_directories(HttpClient
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_definitions(HttpClient PUBLIC NOMINMAX)
if(BUILD_SHARED_LIBS)
    target_compile_definitions(HttpClient PRIVATE HTTPCLIENT_EXPORTS)
else()
    target_compile_definitions(HttpClient PUBLIC HTTPCLIENT_STATIC_DEFINE)
endif()
target_link_libraries(HttpClient
    PUBLIC
        CURL::libcurl
        Threads::Threads
)

install(TARGETS HttpClient
    EXPORT HttpClientTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(EXPORT HttpClientTargets
    FILE HttpClientTargets.cmake
    NAMESPACE HttpClient::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/HttpClient
)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/HttpClientConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/HttpClientConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/HttpClient
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/HttpClientConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/HttpClientConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/HttpClientConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/HttpClient
)

if(HTTPCLIENT_BUILD_EXAMPLES)
    add_executable(example examples/example.cpp)
    target_link_libraries(example PRIVATE HttpClient)
endif()

if(HTTPCLIENT_BUILD_TESTS)
    enable_testing()

    add_executable(throughput_tracker_test tests/ThroughputTrackerTest.cpp)
    target_link_libraries(throughput_tracker_test PRIVATE HttpClient)
    add_test(NAME throughput_tracker_test COMMAND throughput_tracker_test)
    set_tests_properties(throughput_tracker_test PROPERTIES TIMEOUT 15)

    add_executable(connection_settings_test tests/ConnectionSettingsTest.cpp)
    target_link_libraries(connection_settings_test PRIVATE HttpClient)
    add_test(NAME connection_settings_test COMMAND connection_settings_test)
    set_tests_properties(connection_settings_test PROPERTIES TIMEOUT 15)

    if(UNIX)
        add_executable(response_headers_test tests/ResponseHeadersTest.cpp)
        target_link_libraries(response_headers_test PRIVATE HttpClient)
        add_test(NAME response_headers_test COMMAND response_headers_test)
        set_tests_properties(response_headers_test PROPERTIES TIMEOUT 15)
    endif()
endif()
