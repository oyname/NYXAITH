set(VULKAN_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/VulkanDevice.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/VulkanEnumeration.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/VulkanConverters.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/VulkanCommandList.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/VulkanSwapchain.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/VulkanGpuTimeline.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/VKShaderReflector.cpp
)

# ---------------------------------------------------------------------------
# Probe availability — never use REQUIRED so that a machine without the
# Vulkan SDK falls through to stubs instead of aborting cmake.
# ---------------------------------------------------------------------------
set(_krom_vulkan_available OFF)
if(KROM_BUILD_VULKAN)
    find_package(Vulkan QUIET)
    if(Vulkan_FOUND)
        # Distribution packages can be older than VK_EXT_mesh_shader (added in 1.3.226).
        set(_vulkan_core "${Vulkan_INCLUDE_DIR}/vulkan/vulkan_core.h")
        set(_mesh_shader "")
        if(EXISTS "${_vulkan_core}")
            file(STRINGS "${_vulkan_core}" _mesh_shader REGEX "^#define VK_EXT_mesh_shader 1")
        endif()
        if(NOT _mesh_shader)
            message(FATAL_ERROR "The Vulkan headers in ${Vulkan_INCLUDE_DIR} are too old. Version 1.3.226 or newer "
                "is required (VK_EXT_mesh_shader). Set VULKAN_SDK in a fresh build directory or pass "
                "-DVulkan_INCLUDE_DIR=<Vulkan-Headers>/include.")
        endif()
        set(_krom_vulkan_available ON)
    else()
        message(STATUS "  Vulkan addon: disabled (Vulkan SDK not found; set VULKAN_SDK or install vulkan-dev)")
    endif()
endif()

if(APPLE AND KROM_BUILD_VULKAN AND (NOT _krom_vulkan_available OR NOT GLFW_INCLUDE_DIR OR NOT GLFW_LIBRARY))
    message(FATAL_ERROR "macOS requires the Vulkan SDK with MoltenVK and GLFW. No stub editor.")
endif()
if(_krom_vulkan_available)
    add_library(engine_vulkan STATIC ${VULKAN_SOURCES})
    target_include_directories(engine_vulkan
        PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
                $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
    )
    target_link_libraries(engine_vulkan PUBLIC
        engine_renderer_backend_layer
        engine_shader_layer
        engine_renderer_runtime_layer
        Vulkan::Vulkan
    )
    target_compile_definitions(engine_vulkan PUBLIC KROM_VULKAN_BACKEND)
    if(APPLE)
        # VK_KHR_portability_subset is declared in vulkan_beta.h.
        target_compile_definitions(engine_vulkan PRIVATE VK_ENABLE_BETA_EXTENSIONS)
    endif()
    if(GLFW_INCLUDE_DIR AND GLFW_LIBRARY)
        target_include_directories(engine_vulkan PRIVATE ${GLFW_INCLUDE_DIR})
        target_link_libraries(engine_vulkan PRIVATE ${GLFW_LIBRARY})
        target_compile_definitions(engine_vulkan PRIVATE KROM_VULKAN_HAS_GLFW=1)
    else()
        target_compile_definitions(engine_vulkan PRIVATE KROM_VULKAN_HAS_GLFW=0)
    endif()
    message(STATUS "  Vulkan addon: ENABLED")
else()
    add_library(engine_vulkan STATIC ${CMAKE_CURRENT_SOURCE_DIR}/VulkanStubs.cpp)
    target_include_directories(engine_vulkan
        PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
                $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
    )
    target_link_libraries(engine_vulkan PUBLIC engine_renderer_backend_layer)
    message(STATUS "  Vulkan addon: stubs only")
endif()
