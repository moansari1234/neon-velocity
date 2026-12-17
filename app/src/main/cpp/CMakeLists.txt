cmake_minimum_required(VERSION 3.22.1)
project(neonvelocity LANGUAGES C CXX)

include(FetchContent)
include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Third-party dependencies via FetchContent (GLM, nlohmann/json, KissFFT, ImGui)
# ---------------------------------------------------------------------------
set(GLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG 1.0.1
    GIT_SHALLOW TRUE
)

set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)

set(KISSFFT_DATATYPE "float" CACHE STRING "" FORCE)
set(KISSFFT_STATIC ON CACHE BOOL "" FORCE)
set(KISSFFT_TEST OFF CACHE BOOL "" FORCE)
set(KISSFFT_TOOLS OFF CACHE BOOL "" FORCE)
set(KISSFFT_PKGCONFIG OFF CACHE BOOL "" FORCE)
set(KISSFFT_OPENMP OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    kissfft
    GIT_REPOSITORY https://github.com/mborgerding/kissfft.git
    GIT_TAG 131.2.0
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(glm nlohmann_json kissfft)

# ---------------------------------------------------------------------------
# Third-party C decoder implementation (stb_vorbis compiled cleanly as C)
# ---------------------------------------------------------------------------
add_library(neonvelocity_vorbis STATIC
    third_party/stb_vorbis.c
)
set_source_files_properties(third_party/stb_vorbis.c PROPERTIES LANGUAGE C)
if(MSVC)
    target_compile_options(neonvelocity_vorbis PRIVATE /w)
else()
    target_compile_options(neonvelocity_vorbis PRIVATE -w)
endif()

# ---------------------------------------------------------------------------
# Platform-independent core C++20 library (shared by Android & Desktop tests)
# ---------------------------------------------------------------------------
add_library(neonvelocity_core STATIC
    audio/AudioDecoder.cpp
    audio/AudioEngine.cpp
    audio/BeatMap.cpp
    audio/FFTProcessor.cpp
    audio/LiveBeatPredictor.cpp
    audio/OfflineBeatAnalyzer.cpp
    audio/SynthTrackGenerator.cpp
    gameplay/Catalog.cpp
    gameplay/RaceSession.cpp
    gameplay/TrackGenerator.cpp
    gameplay/VehicleController.cpp
    progression/ProgressionSystem.cpp
    progression/SaveManager.cpp
    render/Camera.cpp
    render/ParticleSystem.cpp
    render/ProceduralMeshBuilder.cpp
    render/meshes/MapMeshesA.cpp
    render/meshes/MapMeshesB.cpp
    render/meshes/VehicleMeshes.cpp
)

target_include_directories(neonvelocity_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(neonvelocity_core
    PUBLIC
        glm::glm
        nlohmann_json::nlohmann_json
        kissfft::kissfft
        neonvelocity_vorbis
)

if(ANDROID)
    find_package(oboe REQUIRED CONFIG)
    target_link_libraries(neonvelocity_core
        PUBLIC
            oboe::oboe
            log
    )
endif()

target_compile_features(neonvelocity_core PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(neonvelocity_core PRIVATE /W4)
else()
    target_compile_options(neonvelocity_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# Android GameActivity + OpenGL ES 3.0 + Dear ImGui native shared library
# ---------------------------------------------------------------------------
if(ANDROID)
    find_package(game-activity REQUIRED CONFIG)

    FetchContent_Declare(
        imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG v1.91.8
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(imgui)

    add_library(imgui_gles3 STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    )

    target_include_directories(imgui_gles3
        PUBLIC
            ${imgui_SOURCE_DIR}
            ${imgui_SOURCE_DIR}/backends
    )

    target_compile_definitions(imgui_gles3
        PUBLIC
            IMGUI_IMPL_OPENGL_ES3
    )

    target_compile_features(imgui_gles3 PUBLIC cxx_std_20)

    add_library(neonvelocity SHARED
        core/Engine.cpp
        core/InputManager.cpp
        jni/AndroidBridge.cpp
        render/Mesh.cpp
        render/PostProcess.cpp
        render/Shader.cpp
        render/Renderer.cpp
        ui/UIManager.cpp
        ui/screens/TitleScreen.cpp
        ui/screens/MainMenuScreen.cpp
        ui/screens/MusicHubScreen.cpp
        ui/screens/GarageScreen.cpp
        ui/screens/MapModeScreen.cpp
        ui/screens/SettingsScreen.cpp
        ui/screens/HudScreen.cpp
        ui/screens/PauseScreen.cpp
        ui/screens/ResultsScreen.cpp
    )

    target_include_directories(neonvelocity
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
    )

    target_compile_features(neonvelocity PRIVATE cxx_std_20)
    target_compile_options(neonvelocity PRIVATE -Wall -Wextra -fno-exceptions)
    target_link_options(neonvelocity PRIVATE
        "-Wl,-u,Java_com_google_androidgamesdk_GameActivity_initializeNativeCode"
    )

    target_link_libraries(neonvelocity
        PRIVATE
            neonvelocity_core
            imgui_gles3
            game-activity::game-activity_static
            GLESv3
            EGL
            android
            log
    )
endif()
