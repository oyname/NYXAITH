#include "platform/NativeFileDialog.hpp"

// Linux: the file dialogs of the desktop through kdialog (KDE) or zenity (GNOME and
// others). Neither is a build or link dependency; without them IsAvailable() is false
// and the editor keeps its text fields. The program is started directly, without a
// shell, so paths and titles need no quoting. The call blocks like the Win32 dialog.

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace engine::platform::dialog {
namespace {

struct Tool
{
    std::string path;
    bool kde = false;
};

std::string FindProgram(std::string_view name)
{
    const char* value = std::getenv("PATH");
    std::string_view rest = value ? value : "/usr/local/bin:/usr/bin:/bin";
    while (!rest.empty())
    {
        const size_t end = rest.find(':');
        const std::string_view folder = rest.substr(0, end);
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1u);
        if (folder.empty())
            continue;
        std::string path = std::string(folder) + "/" + std::string(name);
        if (::access(path.c_str(), X_OK) == 0)
            return path;
    }
    return {};
}

bool HasValue(const char* name)
{
    const char* value = std::getenv(name);
    return value && *value;
}

Tool FindTool()
{
    if (!HasValue("DISPLAY") && !HasValue("WAYLAND_DISPLAY"))
        return {};
    const Tool kdialog{FindProgram("kdialog"), true};
    const Tool zenity{FindProgram("zenity"), false};
    const char* desktop = std::getenv("XDG_CURRENT_DESKTOP");
    const bool kde = desktop && std::string_view(desktop).find("KDE") != std::string_view::npos;
    const Tool& first = kde ? kdialog : zenity;
    return first.path.empty() ? (kde ? zenity : kdialog) : first;
}

// First line-terminated output of the program, empty if it was cancelled or failed.
std::string Run(std::vector<std::string> arguments)
{
    int channel[2] = {-1, -1};
    if (::pipe2(channel, O_CLOEXEC) != 0)
        return {};
    std::vector<char*> argv;
    argv.reserve(arguments.size() + 1u);
    for (std::string& argument : arguments)
        argv.push_back(argument.data());
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    ::posix_spawn_file_actions_init(&actions);
    ::posix_spawn_file_actions_adddup2(&actions, channel[1], STDOUT_FILENO);
    pid_t pid = -1;
    const int error = ::posix_spawn(&pid, argv[0], &actions, nullptr, argv.data(), environ);
    ::posix_spawn_file_actions_destroy(&actions);
    ::close(channel[1]);

    std::string output;
    if (error == 0)
    {
        char buffer[4096];
        for (;;)
        {
            const ssize_t count = ::read(channel[0], buffer, sizeof(buffer));
            if (count > 0)
                output.append(buffer, static_cast<size_t>(count));
            else if (count == 0 || errno != EINTR)
                break;
        }
    }
    ::close(channel[0]);
    if (error != 0)
        return {};

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0)
        if (errno != EINTR)
            return {};
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return {};
    while (!output.empty() && (output.back() == '\n' || output.back() == '\r'))
        output.pop_back();
    return output;
}

// "*.hlsl;*.glsl" -> "*.hlsl *.glsl", "*.*" -> "*"
std::string Patterns(const char* pattern)
{
    std::string result = pattern ? pattern : "";
    for (char& c : result)
        if (c == ';')
            c = ' ';
    return result.empty() || result == "*.*" ? "*" : result;
}

// The label without a trailing "(...)": both programs give brackets and '|' a meaning.
std::string Label(const char* label)
{
    std::string result = label ? label : "";
    result.resize(std::min(result.find_first_of("(|\n"), result.size()));
    while (!result.empty() && result.back() == ' ')
        result.pop_back();
    return result;
}

std::string StartFolder(const char* folder)
{
    if (folder && *folder && ::access(folder, R_OK | X_OK) == 0)
        return folder;
    const char* home = std::getenv("HOME");
    return home && *home ? home : "/";
}

} // namespace

std::string BrowseForFile(const char* title, const FileFilter* filters, int filterCount,
                          const char* /*defaultFilename*/, NativeWindowHandle /*parentWindow*/,
                          const char* initialFolder)
{
    const Tool tool = FindTool();
    if (tool.path.empty())
        return {};
    std::vector<std::string> arguments{tool.path};
    if (title && *title)
        arguments.insert(arguments.end(), {"--title", title});
    const std::string folder = StartFolder(initialFolder);
    if (tool.kde)
    {
        std::string list;
        for (int i = 0; filters && i < filterCount; ++i)
            list += (i ? "\n" : "") + Label(filters[i].label) + " (" + Patterns(filters[i].pattern) + ")";
        arguments.insert(arguments.end(), {"--getopenfilename", folder});
        if (!list.empty())
            arguments.push_back(list);
    }
    else
    {
        arguments.insert(arguments.end(), {"--file-selection", "--filename=" + folder + "/"});
        for (int i = 0; filters && i < filterCount; ++i)
            arguments.push_back("--file-filter=" + Label(filters[i].label) + " | " + Patterns(filters[i].pattern));
    }
    return Run(std::move(arguments));
}

std::string BrowseForFolder(const char* title, NativeWindowHandle /*parentWindow*/)
{
    const Tool tool = FindTool();
    if (tool.path.empty())
        return {};
    std::vector<std::string> arguments{tool.path};
    if (title && *title)
        arguments.insert(arguments.end(), {"--title", title});
    const std::string folder = StartFolder(nullptr);
    if (tool.kde)
        arguments.insert(arguments.end(), {"--getexistingdirectory", folder});
    else
        arguments.insert(arguments.end(), {"--file-selection", "--directory", "--filename=" + folder + "/"});
    return Run(std::move(arguments));
}

bool IsAvailable() noexcept
{
    // Asked every frame by some panels.
    static const bool available = !FindTool().path.empty();
    return available;
}

} // namespace engine::platform::dialog
