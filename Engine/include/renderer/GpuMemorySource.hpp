#pragma once
#include <cstdint>

namespace engine::renderer::diagnostics {
// Optional native backend query. Dedicated capacity alone is not a budget.
struct LocalMemory {
    uint64_t capacity{}, usage{}, budget{};
};
struct MemorySource {
    virtual LocalMemory QueryLocalMemory() const = 0;
protected:
    ~MemorySource() = default;
};

} // namespace engine::renderer::diagnostics
