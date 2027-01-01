#pragma once

#include "addons/editor/EditorPreferences.hpp"
#include "addons/editor/ProjectExamples.hpp"
#include "core/AtomicTextFile.hpp"
#include "core/PathUtf8.hpp"
#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

namespace engine::renderer::addons::editor {

inline bool RememberProjectListFolder(const std::string& folder)
{
    const auto directory = EditorPreferencesDirectory();
    return !directory.empty() && WriteTextFileAtomically(directory / "project-list-folder.txt", folder);
}

// Project files opened last, newest first. The start screen shows them next to the
// projects of the chosen folder.
inline std::vector<std::string> ReadRecentProjects()
{
    std::vector<std::string> recent;
    const auto directory = EditorPreferencesDirectory();
    if (!directory.empty())
    {
        std::ifstream in(directory / "recent-projects.txt", std::ios::binary);
        for (std::string line; std::getline(in, line);)
            if (!line.empty()) recent.push_back(line);
    }
    // Written by editors without this list.
    const auto& last = GetEditorPreferences().lastProject;
    if (!last.empty() && std::find(recent.begin(), recent.end(), last) == recent.end())
        recent.insert(recent.begin(), last);
    return recent;
}

inline void AddRecentProject(std::vector<std::string>& recent, const std::string& projectFile)
{
    constexpr size_t kMaxRecentProjects = 10u;
    std::erase(recent, projectFile);
    recent.insert(recent.begin(), projectFile);
    if (recent.size() > kMaxRecentProjects)
        recent.resize(kMaxRecentProjects);
}

inline bool SaveRecentProjects(const std::vector<std::string>& recent)
{
    std::string text;
    for (const auto& project : recent)
        text += project + "\n";
    const auto directory = EditorPreferencesDirectory();
    return !directory.empty() && WriteTextFileAtomically(directory / "recent-projects.txt", text);
}

inline std::string RestoreProjectListFolder(const std::filesystem::path& fallback,
                                            const std::filesystem::path& editorDir)
{
    const auto directory = EditorPreferencesDirectory();
    if (!directory.empty())
    {
        std::ifstream in(directory / "project-list-folder.txt", std::ios::binary);
        std::string saved;
        if (std::getline(in, saved) && !saved.empty())
        {
            std::error_code ec;
            const auto path = PathFromUtf8(saved);
            if (path.is_absolute() && std::filesystem::is_directory(path, ec)) return saved;
            return PathToUtf8(fallback);
        }
    }

    // Older versions remembered only the working copy. Recover the list
    // from its origin until the user explicitly chooses a folder.
    const auto last = PathFromUtf8(GetEditorPreferences().lastProject);
    if (last.is_absolute())
    {
        std::ifstream origin(last.parent_path() / "editor/example-source.txt");
        std::string name;
        if (std::getline(origin, name))
        {
            const auto names = project_examples::Available(editorDir);
            if (std::find(names.begin(), names.end(), name) != names.end())
                return PathToUtf8((project_examples::Root(editorDir) / "projects").make_preferred());
        }
    }
    return PathToUtf8(fallback);
}

} // namespace engine::renderer::addons::editor
