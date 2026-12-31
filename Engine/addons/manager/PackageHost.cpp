#define EDITOR_HOST
#include "EditorAddon.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
# define NOMINMAX
# include <windows.h>
# include <string>
#else
# include <dlfcn.h>
#endif

// One short-lived process per native invocation. A failed DLL may not corrupt
// editor state. Native packages still run with the user's permissions.
#ifdef _WIN32
int wmain(int argc, wchar_t** args) {
    if (argc != 7) return 2;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    auto module = LoadLibraryExW(args[1],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return 3;
    auto get = reinterpret_cast<EditorGetV1>(GetProcAddress(module,"EditorAddonV1"));
    std::array<std::string,7> strings;
    const char* argv[7]{};
    for (int i=2;i<argc;++i) {
        int n = WideCharToMultiByte(CP_UTF8,0,args[i],-1,nullptr,0,nullptr,nullptr);
        if (!n) return 4;
        strings[i].resize(n);
        WideCharToMultiByte(CP_UTF8,0,args[i],-1,strings[i].data(),n,nullptr,nullptr);
        argv[i] = strings[i].c_str();
    }
#else
int main(int argc, char** argv) {
    if (argc != 7) return 2;
    auto module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!module) return 3;
    auto get = reinterpret_cast<EditorGetV1>(dlsym(module,"EditorAddonV1"));
#endif
    const auto* plugin = get ? get() : nullptr;
    if (!plugin || plugin->api != 1 || plugin->size < sizeof(EditorPluginV1) || !plugin->execute ||
        !plugin->id || !plugin->version || std::strcmp(plugin->id,argv[2]) || std::strcmp(plugin->version,argv[3]))
        return 5;
    EditorInputV1 input{1,sizeof(EditorInputV1),uint32_t(std::strtoul(argv[4],nullptr,10)),
                         uint32_t(std::strtoul(argv[5],nullptr,10)),argv[6]};
    std::array<char,4097> result{};
    if (plugin->execute(&input,result.data(),4096) != 0 || !result[0] || result[4095]) return 6;
    std::fputs(result.data(),stdout);
    return 0;
}
