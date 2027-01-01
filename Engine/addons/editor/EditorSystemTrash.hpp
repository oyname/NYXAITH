#pragma once

#include <filesystem>
#include <string>

namespace engine::renderer::addons::editor {

// Moves a file or folder to the trash of the desktop (Recycle Bin on Windows), from
// where the user can restore it. Never deletes for good: if the trash cannot take
// it, nothing changes and error says why.
[[nodiscard]] bool MoveToSystemTrash(const std::filesystem::path& path, std::string& error);

} // namespace engine::renderer::addons::editor
