#include "addons/editor/EditorLocalization.hpp"
#include "../offline_common/DxJob.hpp"
#include "../offline_common/Editor.hpp"
#include "addons/dx12/DX12Device.hpp"
#include "addons/editor/EditorExtension.hpp"
#include "FsrShader.hpp"

namespace engine::renderer::addons::editor {
namespace {
using namespace engine::offline;
Image upscale(ID3D12Device* device, const Image& input) {
    if (!device || !input.valid() || input.width > 2048 || input.height > 2048)
        throw std::invalid_argument(Translate("offline.fsr_bad"));
    gpu::Job job(device);
    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[2].Constants.Num32BitValues = 4;
    auto root = job.root(params,3);
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root.Get();
    desc.CS = {fsrShader, sizeof(fsrShader)};
    gpu::ComPtr<ID3D12PipelineState> pipeline;
    gpu::check(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)), "FSR EASU");
    std::vector<float> display = input.rgb;
    for (auto& f : display) f = std::pow(f/(1.f+f), 1.f/2.2f);
    auto src = job.upload(display.data(),display.size()*sizeof(float));
    Image output{input.width*2,input.height*2,std::vector<float>(input.rgb.size()*4)};
    auto bytes = output.rgb.size()*sizeof(float);
    auto dst = job.buffer(bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const unsigned size[]{input.width,input.height,output.width,output.height};
    job.cmd->SetComputeRootSignature(root.Get());
    job.cmd->SetPipelineState(pipeline.Get());
    job.cmd->SetComputeRootShaderResourceView(0,src->GetGPUVirtualAddress());
    job.cmd->SetComputeRootUnorderedAccessView(1,dst->GetGPUVirtualAddress());
    job.cmd->SetComputeRoot32BitConstants(2,4,size,0);
    job.cmd->Dispatch((output.width+7)/8,(output.height+7)/8,1);
    job.read(dst.Get(),output.rgb.data(),bytes);
    // Undo the preview transfer curve so the common export only applies it once.
    for (auto& f : output.rgb) {
        float linear = std::pow(f,2.2f);
        f = linear / std::max(1.e-6f,1.f-linear);
    }
    if (!output.valid()) throw std::runtime_error(Translate("offline.fsr_out"));
    return output;
}
class Fsr final : public IEditorExtension {
    bool open{};
    gpu::ComPtr<ID3D12Device> device;
    std::shared_ptr<const Image> result;
    std::string message;
public:
    const char* Name() const override { return "fsr"; }
    void AppendWindowEntries(std::vector<EditorWindowEntry>& entries) override {
        if (!device) return;
        entries.push_back({"window.fsr", "FSR 1.0", nullptr, &open, EditorWindowMenu::Rendering, true});
    }
    void SubmitView(const EditorViewSubmit& view) override {
        if (auto* dx = dynamic_cast<dx12::DX12Device*>(view.device)) device = dx->native;
        else device.Reset();
    }
    void OnDeviceShutdown() noexcept override { device.Reset(); }
    void DrawWindows(EditorFrameContext&) override {
        if (!open) return;
        engine::offline::sizeToolWindow();
        if (ImGui::Begin("FSR 1.0", &open)) {
            if (!device) ImGui::TextDisabled(Translate("offline.dx12"));
            else if (!latest) ImGui::TextWrapped(Translate("offline.need"));
            else if (ImGui::Button(Translate("offline.scale"))) {
                result.reset();
                try { result = std::make_shared<Image>(upscale(device.Get(), *latest)); message.clear(); }
                catch (const std::exception& e) { message = e.what(); }
            }
            saveButton(result,message);
            ImGui::TextWrapped("%s",message.c_str());
        }
        ImGui::End();
    }
};
}
void RegisterFsr() { RegisterEditorExtension(std::make_unique<Fsr>()); }
}
