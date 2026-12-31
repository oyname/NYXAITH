#pragma once
#include "renderer/ShaderToolPaths.hpp"
#include <windows.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <wrl/client.h>

namespace engine::renderer::dxil
{
template <class T> Microsoft::WRL::ComPtr<T> Create(REFCLSID cls)
{
    // Keep the module loaded for the lifetime of all COM objects, including
    // reflections created by shader workers. Use KROM's configured tool directory.
    static const HMODULE module = []() -> HMODULE {
        auto tool = FindShaderTool(ShaderTool::Dxc).path;
        if (tool.empty())
            return nullptr;
        auto dll = std::filesystem::absolute(tool.parent_path() / "dxcompiler.dll");
        return LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    }();
    Microsoft::WRL::ComPtr<T> result;
    if (module)
    {
        auto create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(module, "DxcCreateInstance"));
        if (create)
            create(cls, IID_PPV_ARGS(&result));
    }
    return result;
}
inline Microsoft::WRL::ComPtr<ID3D12ShaderReflection> Reflect(const void* data, size_t size)
{
    auto utils = Create<IDxcUtils>(CLSID_DxcUtils);
    Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
    DxcBuffer buffer{data, size, 0};
    if (utils && data && size)
        utils->CreateReflection(&buffer, IID_PPV_ARGS(&reflection));
    return reflection;
}
} // namespace engine::renderer::dxil