if(NOT WIN32 OR NOT KROM_BUILD_DX12)
    message(FATAL_ERROR "FSR offline upscaling requires a Windows DX12 editor build")
endif()
find_path(FSR_INCLUDE_DIR ffx_fsr1.h HINTS ENV FSR_ROOT PATH_SUFFIXES ffx-fsr)
if(NOT FSR_INCLUDE_DIR OR NOT EXISTS "${FSR_INCLUDE_DIR}/ffx_a.h")
    message(FATAL_ERROR "Set FSR_ROOT to a local AMD FSR 1 SDK with ffx_a.h and ffx_fsr1.h")
endif()
find_program(FSR_DXC dxc HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)
set(shader "${CMAKE_CURRENT_BINARY_DIR}/FsrShader.hpp")
add_custom_command(OUTPUT "${shader}"
    COMMAND "${FSR_DXC}" -T cs_6_0 -E main -HV 2018 -O3 -Fh "${shader}" -Vn fsrShader
            -I "${FSR_INCLUDE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/Upscale.hlsl"
    DEPENDS Upscale.hlsl "${FSR_INCLUDE_DIR}/ffx_fsr1.h" "${FSR_INCLUDE_DIR}/ffx_a.h" VERBATIM)
add_library(editor_fsr STATIC Fsr.cpp "${shader}")
target_include_directories(editor_fsr PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(editor_fsr PRIVATE engine_editor engine_core d3d12)
krom_editor_extension(editor_fsr RegisterFsr)
