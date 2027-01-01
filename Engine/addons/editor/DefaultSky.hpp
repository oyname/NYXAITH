#pragma once
// The sky that ships with the editor (editor/sky.hdr). Scenes refer to it with a
// fixed path in a hidden folder of the project. The editor reads its own file; the
// copy below Assets exists only for builds, which load every file from there.

#include "core/PathUtf8.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace engine::renderer::addons::editor {

inline constexpr const char* kDefaultSkyPath = ".krom/sky.hdr";

inline constexpr float kDefaultSkyIntensity = 0.2f;   // light of the sky in a new scene

[[nodiscard]] inline bool IsDefaultSky(std::string_view assetPath) noexcept
{
    return assetPath == kDefaultSkyPath;
}

// The file behind the sky path of a scene.
[[nodiscard]] inline std::filesystem::path SkyFile(const std::string& assetPath,
                                                   const std::filesystem::path& assetRoot,
                                                   const std::filesystem::path& editorDir)
{
    return IsDefaultSky(assetPath) ? editorDir / "sky.hdr" : assetRoot / PathFromUtf8(assetPath);
}

// A new scene file. A 3D scene starts with the default sky as background and light.
[[nodiscard]] inline std::string NewSceneJson(bool withSky)
{
    if (!withSky)
        return "{\"entities\":[]}\n";
    return std::string("{\"entities\":[],\"environment\":{\"texturePath\":\"") + kDefaultSkyPath +
           "\",\"enableIBL\":true,\"showSkybox\":true,\"iblIntensity\":0.2}}\n";
}

// Files and folders with a leading dot belong to the engine or the system, not to the user.
[[nodiscard]] inline bool IsHiddenAsset(const std::filesystem::path& path)
{
    return PathToUtf8(path.filename()).starts_with('.');
}

// Same for everything inside such a folder. The path is relative to the asset root.
[[nodiscard]] inline bool IsInHiddenAssetFolder(const std::filesystem::path& relative)
{
    return std::any_of(relative.begin(), relative.end(), [](const auto& part) {
        const std::string name = PathToUtf8(part);
        return name.starts_with('.') && name != "." && name != "..";
    });
}

// Before a build: puts the sky where the game looks for it, or removes an unused copy.
// false: a scene needs the sky, but it could not be copied.
[[nodiscard]] inline bool StageDefaultSky(const std::filesystem::path& assetRoot,
                                          const std::filesystem::path& editorDir)
{
    namespace fs = std::filesystem;
    const auto read = [](const fs::path& file) {
        std::ifstream in(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    std::error_code ec;
    bool used = false;
    for (fs::directory_iterator it(assetRoot / "Scenes", ec), end; !ec && it != end && !used; it.increment(ec))
        used = it->path().extension() == ".json" &&
               read(it->path()).find('"' + std::string(kDefaultSkyPath) + '"') != std::string::npos;

    const fs::path target = assetRoot / PathFromUtf8(kDefaultSkyPath);
    ec.clear();
    if (!used)
    {
        fs::remove(target, ec);
        fs::remove(target.parent_path(), ec); // only when empty
        return true;
    }
    const std::string sky = read(editorDir / "sky.hdr");
    if (sky.empty())
        return false;
    if (read(target) == sky)
        return true;
    fs::create_directories(target.parent_path(), ec);
    if (ec)
        return false;
    fs::copy_file(editorDir / "sky.hdr", target, fs::copy_options::overwrite_existing, ec);
    return !ec;
}

} // namespace engine::renderer::addons::editor
