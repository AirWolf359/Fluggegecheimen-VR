cmake_minimum_required(VERSION 3.23)

project(
    Fluggegecheimen
    VERSION 0.8.1  # of the VR port: the only place where it is set. See docs/CHANGELOG.md for how it is counted.
    DESCRIPTION "Procedural 3D mesh destruction and tree felling SKSE64 plugin for Skyrim SE/AE/VR"
    LANGUAGES CXX RC
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_TESTS "Build standalone C++23 geometry and rules unit tests" ON)
option(FLUGGEGECHEIMEN_BUILD_PLUGIN "Build Fluggegecheimen SKSE DLL plugin" ON)
# One DLL serves either SE/AE or VR, never both (see src/Engine/Addresses.h)
option(FLUGGEGECHEIMEN_VR "Build for Skyrim VR 1.4.15 instead of SE 1.5.97 / AE 1.6.1170" OFF)

set(COMMONLIB_SSE_FOLDER "" CACHE PATH "Path to MIT CommonLibSSE-NG")
# Set COMMONLIB_SSE_FOLDER to a CommonLibSSE-NG v4.39.3 checkout; DEPLOY_DIR_* (optional) to MO2 mod folders
set(DEPLOY_DIR_SE "" CACHE PATH "Skyrim SE 1.5.97 MO2 deploy directory")
set(DEPLOY_DIR_AE "" CACHE PATH "Skyrim AE 1.6.1170 MO2 deploy directory")
set(DEPLOY_DIR_VR "" CACHE PATH "Skyrim VR MO2 deploy directory")

set(FLUGGEGECHEIMEN_BASE_VERSION "1.3.0")  # the original release this port is based on
# Which build this is, such as pr5.11; empty for the finished version. GitHub Actions sets both.
set(FLUGGEGECHEIMEN_BUILD_LABEL "local" CACHE STRING "Added to the version number, empty for a finished version")
set(FLUGGEGECHEIMEN_COMMIT "" CACHE STRING "Commit shown in the log")
set(FULL_VERSION "${PROJECT_VERSION}")
if(FLUGGEGECHEIMEN_BUILD_LABEL)
    string(APPEND FULL_VERSION "-${FLUGGEGECHEIMEN_BUILD_LABEL}")
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Version.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/include/Version.h"
    @ONLY
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
    @ONLY
)

# ---------------------------------------------------------------------------
# Pure C++23 Geometry + Rules Static Library (shared by Plugin & Unit Tests)
# ---------------------------------------------------------------------------
set(CORE_SOURCES
    src/Geometry/PlaneSlicer.cpp
    src/Geometry/FracturePlanner.cpp
    src/Geometry/BranchSplitter.cpp
    src/Geometry/MeshDent.cpp
    src/ThirdParty/IFol/Analysis.cpp
    src/ThirdParty/IFol/Alpha.cpp
    src/Config/Config.cpp
    src/Destruction/ObjectClassifier.cpp
)

set(CORE_HEADERS
    src/Geometry/Math3D.h
    src/Geometry/RawMesh.h
    src/Geometry/PlaneSlicer.h
    src/Geometry/FracturePlanner.h
    src/Geometry/BranchSplitter.h
    src/ThirdParty/IFol/Analysis.h
    src/ThirdParty/IFol/Alpha.h
    src/Config/Config.h
    src/Destruction/ObjectClassifier.h
)

add_library(FluggegecheimenCore STATIC ${CORE_SOURCES} ${CORE_HEADERS})
target_include_directories(FluggegecheimenCore PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_BINARY_DIR}/include"
)
if(MSVC)
    target_compile_options(FluggegecheimenCore PUBLIC /utf-8 /EHsc /permissive- /W4 /wd4100 /wd4201)
endif()

# ---------------------------------------------------------------------------
# Standalone C++23 Unit Tests
# ---------------------------------------------------------------------------
if(BUILD_TESTS)
    add_executable(FluggegecheimenTests tests/test_main.cpp)
    target_link_libraries(FluggegecheimenTests PRIVATE FluggegecheimenCore)
    target_include_directories(FluggegecheimenTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_BINARY_DIR}/include"
    )
    if(MSVC)
        target_compile_options(FluggegecheimenTests PRIVATE /utf-8 /EHsc /permissive- /W4)
    endif()
    enable_testing()
    add_test(NAME FluggegecheimenUnitTests COMMAND FluggegecheimenTests)
endif()

# ---------------------------------------------------------------------------
# SKSE64 Plugin DLL (CommonLibSSE-NG v4.39.3: SE 1.5.97 + AE 1.6.1170, or VR 1.4.15)
# ---------------------------------------------------------------------------
if(FLUGGEGECHEIMEN_BUILD_PLUGIN)
    if(FLUGGEGECHEIMEN_VR)
        set(ENABLE_SKYRIM_SE OFF CACHE BOOL "" FORCE)
        set(ENABLE_SKYRIM_AE OFF CACHE BOOL "" FORCE)
        set(ENABLE_SKYRIM_VR ON CACHE BOOL "" FORCE)
    else()
        set(ENABLE_SKYRIM_SE ON CACHE BOOL "" FORCE)
        set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
        set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
    endif()
    set(SKSE_SUPPORT_XBYAK ON CACHE BOOL "" FORCE)

    # Save and restore BUILD_TESTS around CommonLibSSE-NG so its Catch2 tests aren't triggered
    set(_saved_build_tests ${BUILD_TESTS})
    set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory("${COMMONLIB_SSE_FOLDER}" "${CMAKE_CURRENT_BINARY_DIR}/_deps/clib-build" EXCLUDE_FROM_ALL)
    include("${COMMONLIB_SSE_FOLDER}/cmake/CommonLibSSE.cmake")
    set(BUILD_TESTS ${_saved_build_tests} CACHE BOOL "" FORCE)

    find_package(spdlog CONFIG REQUIRED)
    find_package(imgui CONFIG REQUIRED)

    set(PLUGIN_SOURCES
        src/Plugin.cpp
        src/Debug/FreezeWatch.cpp
        src/Destruction/PersistenceStore.cpp
        src/Destruction/HitDetector.cpp
        src/Destruction/DestructionController.cpp
        src/Destruction/BreakHighlighter.cpp
        src/Engine/MeshExtractor.cpp
        src/Engine/RuntimeMeshBuilder.cpp
        src/Engine/GroundDents.cpp
        src/Physics/HavokBridge.cpp
        src/Physics/ShardManager.cpp
        src/UI/Dx11ImGuiBackend.cpp
        src/UI/SettingsOverlay.cpp
        "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
    )

    set(PLUGIN_HEADERS
        include/PCH.h
        src/Plugin.h
        src/Destruction/PersistenceStore.h
        src/Destruction/HitDetector.h
        src/Destruction/VRSwingTracker.h
        src/Destruction/DestructionController.h
        src/Engine/Addresses.h
        src/Engine/MeshExtractor.h
        src/Engine/RuntimeMeshBuilder.h
        src/Physics/HavokBridge.h
        src/Physics/ShardManager.h
        src/UI/Dx11ImGuiBackend.h
        src/UI/SettingsOverlay.h
    )

    add_commonlibsse_plugin(${PROJECT_NAME}
        NAME "${PROJECT_NAME}"
        AUTHOR "Alhimik"
        VERSION "${PROJECT_VERSION}"
        USE_ADDRESS_LIBRARY
        SOURCES ${PLUGIN_SOURCES} ${PLUGIN_HEADERS}
    )

    target_include_directories(${PROJECT_NAME} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_BINARY_DIR}/include"
    )

    target_link_libraries(${PROJECT_NAME} PRIVATE
        FluggegecheimenCore
        spdlog::spdlog
        imgui::imgui
        d3d11.lib
        dxgi.lib
        d3dcompiler.lib
    )

    target_precompile_headers(${PROJECT_NAME} PRIVATE include/PCH.h)
    set_source_files_properties(src/Debug/FreezeWatch.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    if(MSVC)
        target_compile_options(${PROJECT_NAME} PRIVATE
            /utf-8
            /EHsc
            /permissive-
            /Zc:preprocessor
            /bigobj
            /wd4100
            /wd4201
            /wd4324
        )
    endif()

    if(FLUGGEGECHEIMEN_VR)
        set(INI_SRC "${CMAKE_CURRENT_SOURCE_DIR}/Data/VR/Fluggegecheimen.ini")
        set(_deploy_dirs "${DEPLOY_DIR_VR}")
    else()
        set(INI_SRC "${CMAKE_CURRENT_SOURCE_DIR}/Data/SKSE/Plugins/Fluggegecheimen.ini")
        set(_deploy_dirs "${DEPLOY_DIR_AE}" "${DEPLOY_DIR_SE}")
    endif()
    set(OVR_SRC "${CMAKE_CURRENT_SOURCE_DIR}/Data/SKSE/Plugins/Fluggegecheimen_overrides.json")

    foreach(_dir IN LISTS _deploy_dirs)
        get_filename_component(_mod_root "${_dir}/../.." ABSOLUTE)
        if(_dir AND (EXISTS "${_mod_root}/.." OR EXISTS "${_dir}"))
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${_dir}"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${_dir}/Fluggegecheimen.dll"
                COMMAND "${CMAKE_COMMAND}" -DSRC="${INI_SRC}" -DDST="${_dir}/Fluggegecheimen.ini" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CopyIfMissing.cmake"
                COMMAND "${CMAKE_COMMAND}" -DSRC="${OVR_SRC}" -DDST="${_dir}/Fluggegecheimen_overrides.json" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CopyIfMissing.cmake"
                COMMENT "Deploying Fluggegecheimen to ${_dir}"
            )
        endif()
    endforeach()
endif()
