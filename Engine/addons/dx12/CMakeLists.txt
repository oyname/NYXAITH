if(KROM_BUILD_DX12 AND WIN32)
    find_path(KROM_DXC_INCLUDE dxcapi.h HINTS "$ENV{DXC_INCLUDE_DIR}" "$ENV{VULKAN_SDK}/Include/dxc" PATH_SUFFIXES dxc REQUIRED)
    add_library(engine_dx12 STATIC DX12Device.cpp DX12Resources.cpp DX12Pipeline.cpp DX12CommandList.cpp)
    target_include_directories(engine_dx12 PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
        PRIVATE "${CMAKE_SOURCE_DIR}/src/renderer" "${KROM_DXC_INCLUDE}")
    target_link_libraries(engine_dx12 PUBLIC engine_renderer_backend_layer engine_shader_layer
        engine_renderer_runtime_layer d3d12 dxgi dxguid)
    target_compile_definitions(engine_dx12 PUBLIC KROM_DX12_BACKEND)
    set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/renderer/ShaderConstantBufferReflection.cpp"
        TARGET_DIRECTORY engine_shader_layer APPEND PROPERTY INCLUDE_DIRECTORIES "${KROM_DXC_INCLUDE}")
    set_property(SOURCE "${CMAKE_SOURCE_DIR}/src/renderer/ShaderConstantBufferReflection.cpp"
        TARGET_DIRECTORY engine_shader_layer APPEND PROPERTY COMPILE_DEFINITIONS KROM_DXIL_REFLECTION=1)
    message(STATUS "  DX12 addon: native D3D12 / DXIL")
endif()