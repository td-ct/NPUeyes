cmake_minimum_required(VERSION 3.21)

project(NPUeyes VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(NPE_BUILD_TESTS "Build the portable core tests" ON)
option(NPE_WITH_OPENVINO "Build the Windows OpenVINO application" ${WIN32})

add_library(npe_core STATIC
    core/src/actions.cpp
    core/src/calibration.cpp
    core/src/dependency_catalog.cpp
    core/src/download.cpp
    core/src/filter.cpp
    core/src/gaze.cpp
    core/src/geometry.cpp
    core/src/gestures.cpp
    core/src/json.cpp
    core/src/landmarks.cpp
    core/src/mimic.cpp
    core/src/profile.cpp
    core/src/sha256.cpp
)

target_include_directories(npe_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core/include)

if(MSVC)
    target_compile_options(npe_core PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(npe_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(NPE_WITH_OPENVINO AND NOT WIN32)
    message(FATAL_ERROR "NPE_WITH_OPENVINO is only available on Windows")
endif()

if(WIN32 AND NPE_WITH_OPENVINO)
    find_package(OpenVINO REQUIRED COMPONENTS Runtime)

    add_executable(NPUeyes
        apps/win32/app.cpp
        apps/win32/camera.cpp
        apps/win32/downloader.cpp
        apps/win32/engine.cpp
        apps/win32/input.cpp
        apps/win32/light.cpp
        apps/win32/main.cpp
        apps/win32/overlay.cpp
        apps/win32/preview.cpp
        apps/win32/process.cpp
        apps/win32/runtime.cpp
        apps/win32/security.cpp
        apps/win32/setup.cpp
        apps/win32/text.cpp
    )

    target_include_directories(NPUeyes PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/apps/win32)
    target_compile_definitions(NPUeyes PRIVATE UNICODE _UNICODE)
    target_link_libraries(NPUeyes PRIVATE
        npe_core
        openvino::runtime
        mf
        mfplat
        mfreadwrite
        mfuuid
        advapi32
        crypt32
        gdi32
        ole32
        shell32
        user32
        winhttp
        wintrust
    )

    if(MSVC)
        target_compile_options(NPUeyes PRIVATE /W4 /permissive- /EHsc)
        target_link_options(NPUeyes PRIVATE
            "$<$<CONFIG:Debug>:/DELAYLOAD:openvinod.dll>"
            "$<$<NOT:$<CONFIG:Debug>>:/DELAYLOAD:openvino.dll>"
        )
        target_link_libraries(NPUeyes PRIVATE delayimp)
    endif()

    add_custom_command(TARGET NPUeyes POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/config $<TARGET_FILE_DIR:NPUeyes>/config
    )

    install(TARGETS NPUeyes RUNTIME DESTINATION .)
    install(DIRECTORY config DESTINATION .)
endif()

include(CTest)
if(BUILD_TESTING AND NPE_BUILD_TESTS)
    add_subdirectory(tests)
endif()
