#include "Trace.hpp"
#include <dxgi1_4.h>
#include <iostream>

int main() try {
    using namespace engine::offline;
    gpu::ComPtr<IDXGIFactory1> factory;
    gpu::check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "DXGI");
    for (unsigned i=0; ; ++i) {
        gpu::ComPtr<IDXGIAdapter1> adapter;
        auto hr = factory->EnumAdapters1(i,&adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        gpu::check(hr,"adapter");
        DXGI_ADAPTER_DESC1 desc{};
        gpu::check(adapter->GetDesc1(&desc),"description");
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        gpu::ComPtr<ID3D12Device> device;
        if (FAILED(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device)))) continue;
        const auto tier = gpu::tier(device.Get());
        std::wcout << desc.Description << L" DXR tier=" << int(tier) << std::endl;
        if (!tier) continue;
        auto image = gpu::render(device.Get(),{{-1,-1,-2},{1,-1,-2},{0,1,-2}},{},64,64);
        if (image.rgb[0]!=0 || image.rgb[(32*64+32)*3+2] < .6f) return 1;
        auto shadowed = gpu::render(device.Get(),{{-1,-1,-2},{1,-1,-2},{0,1,-2},
            {.1f,.3f,-1},{1,.3f,-1},{.45f,1.4f,-1}},{},64,64);
        auto blue = shadowed.rgb[(32*64+32)*3+2];
        if (blue<.09f || blue>.11f) return 2;
        std::wcout << L"PASS DXR miss, closest hit and secondary shadow ray" << std::endl;
        return 0;
    }
    std::cerr << "SKIP no DXR adapter\n";
    return 77;
} catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 3;
}
