#include "addons/editor/EditorSystemTrash.hpp"

#include "core/PathUtf8.hpp"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace engine::renderer::addons::editor {
namespace fs = std::filesystem;

#ifdef _WIN32

bool MoveToSystemTrash(const fs::path& path, std::string& error)
{
    std::wstring from = fs::absolute(path).make_preferred().native();
    from.push_back(L'\0'); // the list of names ends with an empty name
    SHFILEOPSTRUCTW operation{};
    operation.wFunc = FO_DELETE;
    operation.pFrom = from.c_str();
    // WANTNUKEWARNING: Windows asks before it deletes something the bin cannot hold.
    operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_WANTNUKEWARNING;
    const int result = SHFileOperationW(&operation);
    if (result == 0 && !operation.fAnyOperationsAborted)
        return true;
    error = "SHFileOperation " + std::to_string(result);
    return false;
}

#else

namespace {

fs::path HomeFolder()
{
    const char* home = std::getenv("HOME");
    return home && *home ? PathFromUtf8(home) : fs::path{};
}

#ifndef __APPLE__
// https://specifications.freedesktop.org/trash-spec: the path is stored like a URL.
std::string EncodePath(const std::string& path)
{
    std::string out;
    for (const unsigned char c : path)
    {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                           c == '/' || c == '-' || c == '_' || c == '.' || c == '~';
        if (plain)
        {
            out += static_cast<char>(c);
            continue;
        }
        char code[4];
        std::snprintf(code, sizeof(code), "%%%02X", static_cast<unsigned>(c));
        out += code;
    }
    return out;
}
#endif

} // namespace

bool MoveToSystemTrash(const fs::path& path, std::string& error)
{
    std::error_code ec;
    const fs::path source = fs::absolute(path, ec).lexically_normal();
    if (ec || !source.has_filename() || !fs::exists(fs::symlink_status(source, ec)))
    {
        error = "not found";
        return false;
    }
#ifdef __APPLE__
    const fs::path files = HomeFolder() / ".Trash";
#else
    const char* data = std::getenv("XDG_DATA_HOME");
    const fs::path trash = (data && *data == '/' ? PathFromUtf8(data) : HomeFolder() / ".local/share") / "Trash";
    const fs::path files = trash / "files";
    const fs::path info = trash / "info";
    fs::create_directories(info, ec);
#endif
    if (!files.is_absolute())
    {
        error = "no home folder";
        return false;
    }
    if (!ec)
        fs::create_directories(files, ec);
    if (ec)
    {
        error = ec.message();
        return false;
    }

    const std::string base = PathToUtf8(source.filename());
    for (int index = 1; index < 10000; ++index)
    {
        const std::string name = index == 1 ? base : base + "." + std::to_string(index);
        const fs::path target = files / PathFromUtf8(name);
#ifndef __APPLE__
        // Creating the info file claims the name, also against other programs.
        const fs::path note = info / PathFromUtf8(name + ".trashinfo");
        const int file = ::open(note.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (file < 0)
        {
            if (errno == EEXIST)
                continue;
            error = std::generic_category().message(errno);
            return false;
        }
        const std::time_t now = std::time(nullptr);
        std::tm local{};
        localtime_r(&now, &local);
        char date[32]{};
        std::strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &local);
        const std::string text = "[Trash Info]\nPath=" + EncodePath(PathToUtf8(source)) +
                                 "\nDeletionDate=" + date + "\n";
        const bool written = ::write(file, text.data(), text.size()) == static_cast<ssize_t>(text.size());
        ::close(file);
        if (!written)
        {
            fs::remove(note, ec);
            error = "write failed";
            return false;
        }
#endif
        const bool taken = fs::exists(fs::symlink_status(target, ec));
        ec.clear();
        if (!taken)
            fs::rename(source, target, ec);
        if (!taken && !ec)
            return true;
#ifndef __APPLE__
        std::error_code ignored;
        fs::remove(note, ignored);
#endif
        if (!taken)
        {
            error = ec.message(); // for example a project on another drive
            return false;
        }
    }
    error = "no free name";
    return false;
}

#endif

} // namespace engine::renderer::addons::editor
