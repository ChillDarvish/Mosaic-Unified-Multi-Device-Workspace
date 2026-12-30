cmake_minimum_required(VERSION 3.24)

project(Mosaic VERSION 0.1.0 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "Mosaic's initial Host prototype currently targets Windows only.")
endif()

include(CTest)

add_library(mosaic-shared STATIC
    src/shared/protocol.cpp
    src/shared/layout.cpp
    src/shared/transport.cpp
)

target_compile_features(mosaic-shared PUBLIC cxx_std_20)
target_compile_definitions(mosaic-shared PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(mosaic-shared PUBLIC ws2_32)

target_include_directories(mosaic-shared PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/shared
)

add_executable(mosaic-host WIN32
    src/host/main.cpp
    src/host/d3d11_renderer.cpp
    src/host/windows_graphics_capture.cpp
    src/host/network_server.cpp
)

target_compile_features(mosaic-host PRIVATE cxx_std_20)

add_executable(mosaic-agent
    src/agent/main.cpp
    src/host/windows_graphics_capture.cpp
)
target_compile_features(mosaic-agent PRIVATE cxx_std_20)
target_include_directories(mosaic-agent PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/host
)
target_compile_definitions(mosaic-agent PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)
target_link_libraries(mosaic-agent PRIVATE
    mosaic-shared
    d3d11
    dxgi
    windowsapp
    windowscodecs
    ole32
)

target_compile_definitions(mosaic-host PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

target_link_libraries(mosaic-host PRIVATE
    mosaic-shared
    d3d11
    dxgi
    d3dcompiler
    windowsapp
    windowscodecs
    ole32
)

if(BUILD_TESTING)
    add_executable(mosaic-protocol-tests
        tests/protocol_tests.cpp
    )
    target_compile_features(mosaic-protocol-tests PRIVATE cxx_std_20)
    target_link_libraries(mosaic-protocol-tests PRIVATE mosaic-shared)
    add_test(NAME mosaic-protocol-tests COMMAND mosaic-protocol-tests)

    add_executable(mosaic-transport-tests
        tests/transport_tests.cpp
    )
    target_compile_features(mosaic-transport-tests PRIVATE cxx_std_20)
    target_link_libraries(mosaic-transport-tests PRIVATE mosaic-shared)
    add_test(NAME mosaic-transport-tests COMMAND mosaic-transport-tests)

    add_executable(mosaic-layout-tests
        tests/layout_tests.cpp
    )
    target_compile_features(mosaic-layout-tests PRIVATE cxx_std_20)
    target_link_libraries(mosaic-layout-tests PRIVATE mosaic-shared)
    add_test(NAME mosaic-layout-tests COMMAND mosaic-layout-tests)
endif()

if(MSVC)
    foreach(target mosaic-host mosaic-agent mosaic-shared)
        target_compile_options(${target} PRIVATE
            /W4
            /permissive-
            /EHsc
            /Zc:preprocessor
        )
    endforeach()

    if(BUILD_TESTING)
        foreach(target mosaic-protocol-tests mosaic-layout-tests mosaic-transport-tests)
            target_compile_options(${target} PRIVATE
                /W4
                /permissive-
                /EHsc
                /Zc:preprocessor
            )
        endforeach()
    endif()
endif()
