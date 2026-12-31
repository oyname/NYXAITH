#pragma once
#include "SelectionTransaction.hpp"
#include "app/editor/BuildTools.hpp"

namespace engine::renderer::addons::editor::catalog {
namespace build = engine::app::build;

struct Outcome { bool ok{}; std::string message; fs::path executable; };

inline Outcome rebuild(const fs::path& binary, const fs::path& selection,
                       std::string target, std::string old, std::string requested, std::vector<std::string> expected) {
    const auto pointer = binary / (target + ".path");
    const auto tools = build::GetBuildTools(build::HostCompilerVersion());
    if (!tools.Succeeded()) return {false, tools.errorKey + " " + tools.detail};
    SelectionTransaction change{selection, pointer, old, requested};
    if (!change.begin()) return {false, notice("addons.notice.reload")};
    std::string log;
    try {
        auto run = [&](const build::ProcessCommand& cmd) {
            const auto result = build::RunProcess(cmd, [&](const std::string& line) {
                log += line;
                if (log.size() > 20000) log.erase(0, log.size() - 20000);
            });
            log += result.error;
            return result.Succeeded();
        };
        if (run({tools.tools.cmake, {"--build", PathToUtf8(binary), "--target", target, "--parallel", "4"},
                 binary, tools.tools.environment})) {
            auto file = PathFromUtf8(catalog::read(binary / (target + ".candidate")));
            expected.insert(expected.begin(), "--check-addons");
            if (fs::is_regular_file(file) && run({file, expected, file.parent_path(), {}}) &&
                catalog::read(selection) == requested && WriteTextFileAtomically(pointer, PathToGenericUtf8(file)) &&
                change.commit())
                return {true, notice("addons.notice.ready"), file};
            log += notice("addons.notice.registration");
        }
    } catch (const std::exception& e) { log += e.what(); }
    const bool restored = change.rollback();
    return {false, std::string(restored ? notice("addons.notice.restored")
                                         : notice("addons.notice.failed")) + log};
}

} // namespace engine::renderer::addons::editor::catalog
