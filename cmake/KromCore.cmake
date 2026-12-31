# This hook is loaded by the original KROM project, in its own source scope.
# Defer packaging until the original CMake file has declared all KROM targets.
function(krom_package_core)
    set(package "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    set(KROM_SOURCE_DIR "${PROJECT_SOURCE_DIR}")
    option(KROM_CORE_CHECKS "Run original KROM checks on the shared library" ON)
    if(NOT TARGET engine_core)
        message(FATAL_ERROR "KROM has no engine_core target")
    endif()

    # Use the actual object files from KROM's own target, including its platform choices.
    add_library(KromCore SHARED $<TARGET_OBJECTS:engine_core>)
    set_target_properties(KromCore PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON LINKER_LANGUAGE CXX)
    set_property(TARGET KromCore PROPERTY INTERFACE_COMPILE_FEATURES cxx_std_20)
    target_include_directories(KromCore PUBLIC "$<BUILD_INTERFACE:${KROM_SOURCE_DIR}/include>" "$<INSTALL_INTERFACE:include>")
    target_link_libraries(KromCore PUBLIC Threads::Threads PRIVATE ${CMAKE_DL_LIBS})
    if(WIN32)
        target_link_libraries(KromCore PRIVATE Ole32)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_options(KromCore PRIVATE "LINKER:--no-undefined")
    endif()

    if(KROM_CORE_CHECKS)
        include("${package}/checks/CMakeLists.txt")
    endif()
    install(TARGETS KromCore EXPORT KromCoreTargets RUNTIME DESTINATION bin LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
    install(EXPORT KromCoreTargets NAMESPACE Krom:: DESTINATION lib/cmake/KromCore)
    install(FILES "${package}/cmake/KromCoreConfig.cmake" DESTINATION lib/cmake/KromCore)
    foreach(folder IN ITEMS core events jobs ecs platform scene collision serialization)
        install(DIRECTORY "${KROM_SOURCE_DIR}/include/${folder}" DESTINATION include
            FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h" PATTERN "*.inl")
    endforeach()
    install(FILES "${KROM_SOURCE_DIR}/LICENSE" DESTINATION .)
    if(WIN32)
        install(FILES "${KROM_SOURCE_DIR}/licenses/Zstandard.txt" DESTINATION licenses)
    endif()
endfunction()
cmake_language(DEFER CALL krom_package_core)

