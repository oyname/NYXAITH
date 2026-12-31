# Source list migrated from KROM 0.9. This target builds the core implementation.
if(MSVC)
    add_compile_options(/W4 /permissive- /Zc:__cplusplus /utf-8 /wd4100 /wd4201)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
    add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
endif()
add_library(engine_core STATIC
    # Core
    src/core/Logger.cpp
    src/core/LogFile.cpp
    src/core/ComponentTypeRegistry.cpp
    src/core/InternedString.cpp
    src/core/ModuleSystem.cpp
    # ECS
    src/ecs/Archetype.cpp
    src/ecs/World.cpp
    # Scene
    src/scene/Scene.cpp
    src/scene/TransformSystem.cpp
    src/scene/BoundsSystem.cpp
    # Jobs
    src/jobs/JobSystem.cpp
    # Serialization
    src/serialization/SceneSerializer.cpp
    # Collision
    src/collision/SceneQueries.cpp
    src/collision/MeshBvh.cpp
    src/collision/SceneBvh.cpp
    src/collision/WideBvh.cpp
    src/collision/SkinnedBvh.cpp
    # Platform
    src/platform/Window.cpp
    src/platform/DynamicModule.cpp
    src/platform/StdFilesystem.cpp
    src/platform/AssetPackages.cpp
    # Nativer Datei-Dialog: Win32-Impl auf Windows, Stub (gibt "" zurueck) auf Linux/macOS.
    # Fuer Linux: NativeFileDialog_Stub.cpp durch eine GTK- oder zenity-Implementierung ersetzen.
    # Fuer macOS: NativeFileDialog_Stub.cpp durch eine NSOpenPanel-Implementierung (.mm) ersetzen.
    $<IF:$<BOOL:${WIN32}>,src/platform/NativeFileDialog_Win32.cpp,src/platform/NativeFileDialog_Stub.cpp>)

if(WIN32)
    enable_language(C)
    target_sources(engine_core PRIVATE third_party/zstd/zstddeclib.c)
    if(MSVC)
        set_source_files_properties(third_party/zstd/zstddeclib.c PROPERTIES COMPILE_OPTIONS "/W0")
    endif()
endif()

target_include_directories(engine_core
    PUBLIC
        $<BUILD_INTERFACE:${KROM_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party
        ${KROM_SOURCE_DIR}/src/renderer  # internal headers (FloatConvert.hpp, …)
)

target_link_libraries(engine_core PUBLIC Threads::Threads)

target_link_libraries(engine_core PRIVATE ${CMAKE_DL_LIBS})
if(WIN32)
    target_link_libraries(engine_core PRIVATE Ole32)
endif()
