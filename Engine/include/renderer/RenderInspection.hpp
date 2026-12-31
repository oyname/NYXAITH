#pragma once
#include "renderer/GpuPassProfiler.hpp"
#include "renderer/GpuMemorySource.hpp"
#include "rendergraph/RenderGraph.hpp"
#include <algorithm>
#include <deque>
#include <fstream>
#include <filesystem>
#include <map>

namespace engine::renderer::diagnostics {

struct Pass {
    uint32_t index{}, submission{};
    std::string name;
    QueueType declared{}, actual{};
    float cpuMs{};
    size_t barriers{};
    std::vector<uint32_t> predecessors;
    std::vector<rendergraph::RGResourceAccess> accesses;
    std::vector<uint32_t> keepAlive;
};
struct View {
    std::vector<Pass> passes;
    std::vector<rendergraph::RGResourceDesc> resources;
    void append(const rendergraph::CompiledPassEntry& step, const rendergraph::RGPass& pass,
                QueueType actual, float cpuMs) {
        passes.push_back({step.passIndex, step.submissionId, step.debugName, step.declaredQueue, actual,
                          cpuMs, step.beginTransitions.size() + step.endTransitions.size(),
                          pass.dependencies, pass.accesses, pass.keepAlive});
    }
};
struct Frame {
    uint64_t id{};
    LocalMemory memory;
    std::vector<View> views;
};

// The editor's UI and execution stage run on the render thread. A request
// covers one following frame, including offscreen views before presentation.
class Inspector {
    std::deque<Frame> history;
    bool requested{};
public:
    void request() { requested = true; }
    View* beginView(IDevice& device, uint64_t id, const rendergraph::RenderGraph& graph, bool endFrame) {
        if (!requested) return nullptr;
        if (endFrame) requested = false;
        if (history.empty() || history.back().id != id) {
            if (history.size() >= GpuPassProfiler::kMaxPendingFrames + 1) history.pop_front();
            auto& current = history.emplace_back();
            current.id = id;
            if (const auto* source = dynamic_cast<const MemorySource*>(&device)) current.memory = source->QueryLocalMemory();
            if (!current.memory.capacity) current.memory.capacity = device.GetAdapterInfo().dedicatedVRAM;
        }
        auto& view = history.back().views.emplace_back();
        view.resources = graph.GetResources();
        return &view;
    }
    const Frame* find(uint64_t id) const {
        for (auto& frame : history) if (frame.id == id) return &frame;
        return nullptr;
    }
    void reset() { history.clear(); requested = false; }
};
inline Inspector& inspector() {
    static thread_local Inspector state;
    return state;
}

// Save every completed sample, even when several timestamp frames arrive
// together. Keep the disk out of the measured interval.
class PassCapture {
    struct Sample { uint64_t frame; size_t pass; double ms; };
    std::vector<Sample> samples;
    std::map<std::string, size_t> ids;
    uint64_t first{}, last{};
    bool enabled{}, overflow{};
    static constexpr size_t limit = 512 * 1024;
public:
    void begin(uint64_t firstFrame) {
        samples.clear();
        samples.reserve(128 * 1024);
        ids.clear();
        first = firstFrame;
        last = 0;
        overflow = false;
        enabled = true;
    }
    void collect(const GpuPassFrameSample& frame) {
        if (!enabled || frame.frameId < first || (!samples.empty() && frame.frameId <= last)) return;
        last = frame.frameId;
        for (const auto& [name, ms] : frame.passes) {
            if (samples.size() == limit) { overflow = true; enabled = false; return; }
            auto it = ids.find(name);
            if (it == ids.end()) it = ids.emplace(name, ids.size()).first;
            samples.push_back({frame.frameId, it->second, ms});
        }
    }
    bool finish(const std::filesystem::path& file) {
        enabled = false;
        if (overflow || samples.empty() || std::filesystem::exists(file)) return false;
        std::vector<std::string> names(ids.size());
        for (const auto& [name, index] : ids) {
            names[index] = name;
            for (auto& c : names[index]) if (c == '\t' || c == '\r' || c == '\n') c = ' ';
        }
        std::ofstream out(file);
        out << "gpu_frame\tpass\tms\n";
        out.precision(10);
        for (const auto& row : samples)
            out << row.frame << '\t' << names[row.pass] << '\t' << row.ms << '\n';
        out.close();
        return bool(out);
    }
};
inline PassCapture& capture() {
    static thread_local PassCapture state;
    return state;
}
} // namespace engine::renderer::diagnostics
