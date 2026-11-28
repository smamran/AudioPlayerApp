cmake_minimum_required(VERSION 3.15)
project(AudioPlayerApp LANGUAGES C CXX VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif ()

# -------------------------------------------------------------
# FAAD2 (libfaad) FetchContent configuration
# -------------------------------------------------------------
include(FetchContent)

set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    faad2
    GIT_REPOSITORY https://github.com/knik0/faad2.git
    GIT_TAG        2.11.1
)

FetchContent_MakeAvailable(faad2)

# -------------------------------------------------------------
# Application Target (Native Win32 + WASAPI + Decoders)
# -------------------------------------------------------------
add_executable(AudioPlayerApp WIN32
    src/Main.cpp
    src/MainWindow.cpp
    src/AudioEngine.cpp
    lib/AudioDecoder.cpp
    lib/stb_vorbis.c
    res/app.rc
)

set_target_properties(AudioPlayerApp PROPERTIES
    OUTPUT_NAME "Audio Player"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Release"
)

target_include_directories(AudioPlayerApp PRIVATE
    src
    lib
    res
    ${faad2_SOURCE_DIR}/include
)

target_compile_definitions(AudioPlayerApp PRIVATE
    UNICODE
    _UNICODE
)

target_compile_options(AudioPlayerApp PRIVATE
    $<$<CONFIG:Release>:-Os -ffunction-sections -fdata-sections>
)

target_link_options(AudioPlayerApp PRIVATE
    -municode
    -static
    $<$<CONFIG:Release>:-Wl,--gc-sections -s>
)

target_link_libraries(AudioPlayerApp PRIVATE
    faad
    mfplat
    mfreadwrite
    mfuuid
    ole32
    shell32
    comdlg32
    gdiplus
    gdi32
    user32
    uuid
)
