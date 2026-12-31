#pragma once
#include "renderer/IDevice.hpp"
namespace engine::renderer::addons::editor::ImGuiKromRenderer
{
bool Init(IDevice&);
void Render(ICommandList&);
void Shutdown();
} // namespace engine::renderer::addons::editor::ImGuiKromRenderer