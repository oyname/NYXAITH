#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <cstring>
#include <stdexcept>
#include <string>

namespace engine::offline::gpu {
using Microsoft::WRL::ComPtr;
inline void check(HRESULT hr, const char* op) {
    if (FAILED(hr)) throw std::runtime_error(std::string(op) + " HRESULT " + std::to_string(long(hr)));
}
using Resource = ComPtr<ID3D12Resource>;
struct Job {
    ID3D12Device* device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    explicit Job(ID3D12Device* d) : device(d) {
        D3D12_COMMAND_QUEUE_DESC desc{};
        desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        check(d->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)), "queue");
        check(d->CreateCommandAllocator(desc.Type, IID_PPV_ARGS(&allocator)), "allocator");
        check(d->CreateCommandList(0, desc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&cmd)), "commands");
    }
    Resource buffer(UINT64 size, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state,
                    const void* initial = nullptr) const {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = type;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = desc.SampleDesc.Count = 1;
        desc.DepthOrArraySize = desc.MipLevels = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (type == D3D12_HEAP_TYPE_DEFAULT) desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        Resource result;
        check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                              IID_PPV_ARGS(&result)), "buffer");
        if (initial) {
            void* ptr{};
            D3D12_RANGE empty{};
            check(result->Map(0, &empty, &ptr), "upload");
            std::memcpy(ptr, initial, size_t(size));
            result->Unmap(0, nullptr);
        }
        return result;
    }
    Resource upload(const void* ptr, size_t bytes) const {
        return buffer(bytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, ptr);
    }
    void barrier(ID3D12Resource* resource) const {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        b.UAV.pResource = resource;
        cmd->ResourceBarrier(1,&b);
    }
    ComPtr<ID3D12RootSignature> root(const D3D12_ROOT_PARAMETER* parameters, UINT count) const {
        D3D12_ROOT_SIGNATURE_DESC desc{count, parameters, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> blob;
        check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr), "signature");
        ComPtr<ID3D12RootSignature> signature;
        check(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                          IID_PPV_ARGS(&signature)), "root");
        return signature;
    }
    void read(ID3D12Resource* output, void* dest, size_t bytes) const {
        auto copy = buffer(bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {output,0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};
        cmd->ResourceBarrier(1,&b);
        cmd->CopyBufferRegion(copy.Get(),0,output,0,bytes);
        check(cmd->Close(), "close");
        ComPtr<ID3D12Fence> fence;
        check(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)), "fence");
        ID3D12CommandList* commands[] = {cmd.Get()};
        queue->ExecuteCommandLists(1,commands);
        check(queue->Signal(fence.Get(),1), "signal");
        check(fence->SetEventOnCompletion(1, nullptr), "wait");
        check(device->GetDeviceRemovedReason(), "device");
        void* ptr{};
        D3D12_RANGE mapped{0,bytes};
        check(copy->Map(0,&mapped,&ptr), "readback");
        std::memcpy(dest, ptr, bytes);
        D3D12_RANGE empty{};
        copy->Unmap(0,&empty);
    }
};
}
