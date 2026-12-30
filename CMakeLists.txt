cmake_minimum_required(VERSION 3.24)

project(Mosaic VERSION 0.1.0 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "Mosaic's initial Host prototype currently targets Windows only.")
endif()

add_executable(mosaic-host WIN32
    src/host/main.cpp
    src/host/d3d11_renderer.cpp
    src/host/windows_graphics_capture.cpp
)

target_compile_features(mosaic-host PRIVATE cxx_std_20)

target_compile_definitions(mosaic-host PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
)

target_link_libraries(mosaic-host PRIVATE
    d3d11
    dxgi
    d3dcompiler
    windowsapp
)

if(MSVC)
    target_compile_options(mosaic-host PRIVATE
        /W4
        /permissive-
        /EHsc
        /Zc:preprocessor
    )
endif()
