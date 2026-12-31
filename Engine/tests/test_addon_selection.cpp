#include "addons/manager/Rebuild.hpp"
#include <cstdio>
#include <stdexcept>

using namespace engine::renderer::addons::editor::catalog;
using engine::WriteTextFileAtomically;

void check(bool ok, const char* text) {
    if (!ok) throw std::runtime_error(text);
}

// Only invoked by test_addon_editor.py with a fresh, isolated selection.
int integration(const fs::path& binary, const std::string& target) {
    auto selection = binary / "catalog-test/selection.txt";
    auto sample = selection.parent_path() / "External example";
    auto pointer = binary / (target + ".path");
    auto original = read(pointer);
    check(!original.empty() && fs::is_regular_file(selection) && read(selection).empty(), "isolated editor build required");
    Catalog catalog;
    catalog.loadBinary("1|builtin|editor|Editor|0.9|Tools|Editor|1|*|-|-\n");
    check(catalog.add(sample, true) && catalog.validate().empty(), "install from folder");
    auto requested = catalog.serialize();
    check(WriteTextFileAtomically(sample / "Probe.cpp", "#error intentional_catalog_failure\n"), "break fixture");
    auto failed = rebuild(binary, selection, target, "", requested, {"catalog.example"});
    if (failed.ok || failed.message.find("intentional_catalog_failure") == std::string::npos)
        throw std::runtime_error(failed.message);
    check(read(selection).empty() && read(pointer) == original, "compiler error rollback");
    auto launch = [&](std::string expected) {
        auto executable = engine::PathFromUtf8(read(pointer));
        return build::RunProcess({executable, {"--check-addons", expected}, executable.parent_path(), {}}).Succeeded();
    };
    check(launch("krom.addons") && !launch("catalog.example"), "previous build still usable");
    check(WriteTextFileAtomically(sample / "Probe.cpp", read(sample / "Probe.cpp.in")), "repair fixture");
    auto result = rebuild(binary, selection, target, "", requested, {"catalog.example"});
    if (!result.ok) throw std::runtime_error(result.message);
    check(read(selection) == requested && original != read(pointer) && launch("catalog.example"), "restart");
    std::puts("Compiler failure, rollback, external editor registration and restart passed");
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 4 && std::string_view(argv[1]) == "--integration") {
        try { return integration(engine::PathFromUtf8(argv[2]), argv[3]); }
        catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
    }
    auto root = fs::current_path() / ("addon-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(root)) return 1;
    int result = 0;
    try {
        const auto file = root / "UserAddons.txt";
        const auto pointer = root / "editor.path";
        check(WriteTextFileAtomically(file, "old") && WriteTextFileAtomically(pointer, "editor"), "setup");
        {
            SelectionTransaction change{file, pointer, "old", "new"};
            check(change.begin(), "apply");
            check(WriteTextFileAtomically(pointer, "failed"), "broken candidate");
            check(change.rollback() && read(file) == "old" && read(pointer) == "editor", "restore both files");
        }
        {
            SelectionTransaction change{file, pointer, "old", "new"};
            check(change.begin() && WriteTextFileAtomically(file, "edited"), "concurrent edit");
            check(!change.commit() && !change.rollback() && read(file) == "edited", "preserve third-party edit");
            check(!change.begin(), "stale snapshot");
        }
        {
            SelectionTransaction change{file, pointer, "edited", "verified"};
            check(change.begin() && change.commit() && read(file) == "verified", "successful build");
        }
        Catalog data;
        data.loadBinary("1|builtin|editor|Editor|0.9|Tools|Editor|1|*|-|-\n"
                        "1|builtin|camera|Camera|0.9|Scene cameras|Scene|1|*|-|-\n"
                        "0|builtin|dx11|DX11|0.9|Display|Backend|1|Windows|-|-\n");
        check(data.items.size() == 3 && !data.find("dx11")->built && data.validate().empty(), "binary status");
        auto external = root / "External example";
        check(WriteTextFileAtomically(external / "CMakeLists.txt", "message(FATAL_ERROR \"must not run\")"), "fixture");
        check(WriteTextFileAtomically(external / "addon.manifest",
              "demo|Example|1|Demo|Editor|1|*|missing|demo"), "manifest");
        data.discover(root);
        check(data.find("demo") && !data.find("demo")->installed && data.validate().empty(), "passive discovery");
        auto demo = data.add(external, true);
        check(demo && data.validate().find("missing") != std::string::npos, "missing dependency");
        demo->dependencies = "camera";
        check(data.validate().empty() && data.serialize().starts_with("100|"), "editor only");
        demo->plan[1] = true;
        check(!data.validate().empty(), "editor tool rejected in game");
        demo->removed = true;
        check(data.serialize().empty(), "unlink without removing sources");
        check(fs::exists(external / "CMakeLists.txt"), "preserve sources");
        Item watched;
        watched.path = engine::PathToGenericUtf8(external);
        watched.observed = Item::stamps(external);
        check(!watched.changedExternally(), "unchanged manifest");
        fs::rename(external / "addon.manifest", external / "saved.manifest");
        check(watched.changedExternally(), "removed manifest");
        fs::rename(external / "saved.manifest", external / "addon.manifest");
        Catalog reloaded;
        reloaded.loadBinary("1|builtin|editor|Editor|0.9|Tools|Editor|1|*|-|-\n"
                            "1|external|demo|Example|1|Demo|Editor|1|*|missing|demo\n");
        auto* detected = reloaded.add(external, true);
        check(detected && !reloaded.editorDiffers(), "matching compiled external add-on");
        detected->version = "2";
        check(reloaded.editorDiffers(), "external version changed");
        detected->version = "1";
        detected->plan[0] = false;
        check(reloaded.editorDiffers(), "external selection needs a new build");
        Item item;
        check(!parse("invalid", item) && parse("demo|Demo|1|Text|Scene|9|*|-|-", item) && !item.problem.empty(),
              "invalid manifest and API");
        std::puts("Catalog and selection transaction passed");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        result = 1;
    }
    fs::remove_all(root);
    return result;
}
