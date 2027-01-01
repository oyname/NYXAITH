#pragma once
#include "nyx.h"

class ProbeMotion final : public engine::script::ComponentScript
{
public:
    int scene = 0;
    void OnUpdate(engine::script::IScriptContext& ctx) override;
private:
    bool switching = false;
};
