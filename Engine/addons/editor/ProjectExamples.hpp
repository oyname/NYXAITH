#pragma once

#include <filesystem>
#include <fstream>
#include <utility>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace engine::project_examples {
namespace fs = std::filesystem;

inline fs::path Root(const fs::path& editor)
{
    return editor.parent_path().parent_path() / "Examples";
}

inline bool Linked(const fs::path& path)
{
#ifdef _WIN32
    const auto flags = GetFileAttributesW(path.c_str());
    return flags == INVALID_FILE_ATTRIBUTES || (flags & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return fs::is_symlink(path);
#endif
}

inline std::vector<std::string> Available(const fs::path& editor)
{
    std::vector<std::string> names;
    if (!editor.is_absolute()) return names;
    const auto projects = Root(editor) / "projects";
    try
    {
        if (Linked(Root(editor)) || Linked(projects)) return names;
        for (auto name : {"DemoProject", "WebGallery", "WebOrbit", "WebBounce"})
        {
            const auto dir = projects / name;
            const auto file = dir / "krom-project.json";
            if (fs::is_regular_file(file) && !Linked(dir) && !Linked(file) &&
                fs::is_directory(dir / "Assets") && !Linked(dir / "Assets"))
                names.emplace_back(name);
        }
    }
    catch (const fs::filesystem_error&) {}
    return names;
}

inline bool Inside(const fs::path& path, const fs::path& base)
{
    if (!fs::exists(base)) return false;
    for (auto p = fs::weakly_canonical(fs::absolute(path)); ; p = p.parent_path())
    {
        if (fs::exists(p) && fs::equivalent(p, base)) return true;
        if (p == p.root_path()) return false;
    }
}

// Follow only copies made by a previous click on this template. Manual
// projects and incomplete copies occupy their names but are never reused.
inline std::pair<fs::path, bool> WorkingCopy(const fs::path& parent, const std::string& name)
{
    for (unsigned index = 1; index <= 10000; ++index)
    {
        const auto dir = parent / (name + "Copy" + (index == 1 ? "" : std::to_string(index)));
        if (!fs::exists(fs::symlink_status(dir))) return {dir, false};
        if (Linked(dir) || !fs::is_directory(dir)) continue;
        const auto manifest = dir / "krom-project.json";
        const auto marker = dir / "editor/example-source.txt";
        if (!fs::is_regular_file(manifest) || Linked(manifest) || Linked(dir / "editor") ||
            !fs::is_regular_file(marker) || Linked(marker)) continue;
        std::string origin;
        std::ifstream in(marker);
        if (std::getline(in, origin) && origin == name) return {dir, true};
    }
    throw std::runtime_error("No free example project name");
}

// New projects stay out of the engine, its examples and other projects.
inline bool CanHoldProjects(const fs::path& editor, const fs::path& parent)
{
    if (!editor.is_absolute() || !parent.is_absolute() ||
        Inside(parent, Root(editor)) || Inside(parent, editor.parent_path())) return false;
    for (auto p = fs::weakly_canonical(parent); ; p = p.parent_path())
    {
        if (fs::exists(p / "krom-project.json")) return false;
        if (p == p.root_path()) return true;
    }
}

// Claim a fresh directory, even if a second editor is creating the same project.
inline bool Reserve(const fs::path& editor, const fs::path& target)
{
    if (!target.is_absolute() || target.filename().empty() ||
        !CanHoldProjects(editor, target.parent_path())) return false;
    fs::create_directories(target.parent_path());
    return fs::create_directory(target);
}

// Only copy project inputs. Never follow links or import caches and editor state.
inline void CopyInputs(const fs::path& source, const fs::path& target)
{
    for (const auto& entry : fs::recursive_directory_iterator(source / "Assets"))
    {
        const auto dest = target / entry.path().lexically_relative(source);
        if (Linked(entry.path())) throw std::runtime_error("Linked example asset");
        if (entry.is_directory()) fs::create_directory(dest);
        else if (entry.is_regular_file()) fs::copy_file(entry.path(), dest);
        else throw std::runtime_error("Unsupported example asset");
    }
    const auto bindings = source / "generated" / "ScriptBindings.cpp";
    if (fs::exists(bindings))
    {
        if (Linked(source / "generated") || Linked(bindings) || !fs::is_regular_file(bindings))
            throw std::runtime_error("Invalid example bindings");
        fs::create_directory(target / "generated");
        fs::copy_file(bindings, target / "generated" / "ScriptBindings.cpp");
    }
}
} // namespace engine::project_examples
