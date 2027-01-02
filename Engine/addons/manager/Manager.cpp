#include "Rebuild.hpp"
#include "PackagePanel.hpp"
#include "addons/editor/EditorPreferences.hpp"
#include "addons/editor/EditorLocalization.hpp"
#include "addons/editor/EditorExtension.hpp"
#include "addons/editor/EditorFeature.hpp"
#include "addons/editor/EditorIcons.hpp"
#include "app/editor/AddonBuild.hpp"
#include "app/editor/EnginePaths.hpp"
#include <imgui.h>
#include "platform/NativeFileDialog.hpp"
#include <future>

namespace engine::renderer::addons::editor {
const char* KromEditorBuildTarget();
const char* KromAddonCatalog();
const char* KromAddonSelection();

namespace {
using namespace catalog;
namespace build = engine::app::build;
const auto binary = PathFromUtf8(KROM_BUILD_DIR);
std::string activity(const Item& item, const EditorFrameContext& ctx, bool* unsupported = nullptr) {
    auto unavailable = [unsupported](const char* key) {
        if (unsupported) *unsupported = true;
        return Translate(key);
    };
    if (!item.built) return item.kind == "Backend" ? Translate("addons.other") : Translate("addons.absent");
    if (item.kind == "Backend" && item.builtin) return Translate("addons.device");
    if (!item.registration.empty() && item.registration != "-") {
        for (const auto& extension : EditorExtensions())
            if (extension->Name() == item.registration) return Translate("addons.registered");
        return unavailable("addons.missing");
    }
    const auto& id = item.id;
    if (id == "editor") return Translate("addons.active");
    if (id == "mcp") {
        if (!GetEditorPreferences().mcpServer) return Translate("addons.server_off");
        if (ctx.assistantUnavailable && ctx.assistantUnavailable()=="assistant.mcp_off") return unavailable("addons.unavailable");
        return Translate("addons.configured");
    }
    if (id == "ai_agent") return ctx.state.showAssistant ? Translate("addons.window_open") : Translate("addons.window_closed");
    if (id == "animation") return ctx.state.animationWindowOpen ? Translate("addons.preview_open") : Translate("addons.preview_closed");
    if (id == "ui") return ctx.state.uiWindowOpen ? Translate("addons.ui_open") : Translate("addons.ui_closed");
    if (id == "sprite2d") return ctx.state.viewport2D ? Translate("addons.2d") : Translate("addons.3d");
    if (id == "gameplay" || id == "script") return ctx.playActive ? Translate("addons.play") : Translate("addons.stopped");
    if ((id == "physics" || id == "audio") && !ctx.playActive) return Translate("addons.stopped");
    if (id == "surface_cache" && (!ctx.surfaceCacheAvailable || !ctx.state.surfaceCacheEnabled)) return Translate("addons.gi");
    if (id == "ssr" && !ctx.state.ssrEnabled) return Translate("addons.ssr");
    if (id == "gtao" && (!ctx.gtaoAvailable || !ctx.state.gtaoSettings.enabled)) return Translate("addons.gtao");
    if (id == "hiz" && !ctx.hizAvailable) return unavailable("addons.unavailable");
    if (id == "contact_shadow" && !ctx.contactShadowAvailable) return unavailable("addons.unavailable");
    if (ctx.renderStats) {
        if (id == "shadow" && ctx.renderStats->shadowDraws) return Translate("addons.shadow");
        if (id == "mesh_renderer" && ctx.renderStats->visibleProxyCount) return Translate("addons.objects");
    }
    static const std::map<std::string, std::string> prefixes{
        {"surface_cache","SurfaceCache"}, {"gtao","Gtao"}, {"ssr","Ssr"}, {"radiance_cascades","RadianceCascades"},
        {"forward","MainOpaquePass"}, {"hiz","HiZ"}, {"contact_shadow","ContactShadow"}, {"ddgi","DDGI"},
        {"particles","Particle"}, {"outline","Outline"}, {"shadow","Shadow"}, {"scene_bvh","SceneBvh"}};
    if (auto match = prefixes.find(id); match != prefixes.end()) {
        if (!ctx.gpuPassTimings.enabled) return Translate("addons.gpu");
        for (const auto& pass : ctx.gpuPassTimings.lastFrame.passes)
            if (pass.first.starts_with(match->second)) return "GPU #" + std::to_string(ctx.gpuPassTimings.lastFrame.frameId);
        return Translate("addons.pass");
    }
    return Translate("addons.loaded");
}

class AddonManager final : public IEditorExtension {
    bool open{}, trusted{}, stale{}, externalBuild{};
    const bool sdk = engine::app::GetEnginePaths().sdk;
    std::string target, previous, baseline, status, submitted;
    std::array<char, 2048> path{};
    ImGuiTextFilter filter;
    Catalog data;
    packages::Panel packages;
    bool development{}, diagnose{};

    std::string unavailable(const Item& item,const EditorFrameContext& ctx) const {
        if (!item.problem.empty()) return item.problem;
        if (item.legacy) return Translate("addons.manifest");
        if (item.id=="ai_agent") {
            if (!ctx.assistantUnavailable) return Translate("addons.assistant");
            auto reason=ctx.assistantUnavailable();
            if (!reason.empty()) return Translate(reason.c_str());
        }
        if (item.built && item.id=="gtao" && !ctx.gtaoAvailable) return Translate("addons.gtao_na");
        if (item.built && item.id=="surface_cache" && !ctx.surfaceCacheAvailable) return Translate("addons.cache_na");
        if (!item.built) return item.kind=="Backend" ? Translate("addons.backend") : Translate("addons.untested");
        for (auto dep : split(item.dependencies,',')) {
            if (dep=="-") continue;
            auto it=data.compiled.find(dep);
            if (it==data.compiled.end() || !it->second.built || !it->second.problem.empty()) return Translate("addons.requires")+dep;
        }
        bool unsupported = false;
        const auto active = activity(item, ctx, &unsupported);
        if (unsupported) return active;
        if (item.id=="dxr" || item.id=="renderdoc" || item.id=="fsr" || item.id=="oidn") {
            std::vector<EditorWindowEntry> windows;
            for (auto& ext : EditorExtensions()) if (item.registration==ext->Name()) ext->AppendWindowEntries(windows);
            if (windows.empty()) return Translate("addons.runtime");
        }
        return {};
    }
    std::future<Outcome> task;
    fs::path ready;
    double nextCheck{};

    bool changedExternally() const {
        if (previous != catalog::read(PathFromUtf8(KromAddonSelection()))) return true;
        for (const auto& item : data.items)
            if (item.changedExternally()) return true;
        return false;
    }
    void edited() {
        ready.clear();
        trusted = false;
        status.clear();
    }
    void reload() {
        data = {};
        data.loadBinary(KromAddonCatalog());
        if (!sdk) {
            previous = catalog::read(PathFromUtf8(KromAddonSelection()));
            data.loadSelection(previous);
            data.discover(PathFromUtf8(KROM_SOURCE_DIR) / "optional");
            std::erase_if(data.items,[&](auto& i){
                return !i.installed && data.compiled.contains(i.id) && data.compiled.at(i.id).builtin;
            });
            data.discover(PathFromUtf8(KROM_SOURCE_DIR) / "UserAddons");
        }
        data.includeDetachedModules();
        baseline = data.serialize();
        externalBuild = !sdk && (stale || data.editorDiffers());
        stale = false;
        edited();
    }
    void add(const std::string& text) {
        std::error_code ec;
        auto dir = fs::canonical(PathFromUtf8(text), ec);
        if (!ec && dir.filename() == "CMakeLists.txt") dir = dir.parent_path();
        auto name = PathToGenericUtf8(dir);
        if (ec || name.empty() || name.find_first_of(";|\n\r") != std::string::npos ||
            !fs::is_regular_file(dir / "CMakeLists.txt", ec)) {
            status = Translate("addons.choose");
            return;
        }
        auto* added=data.add(dir, true);
        if (!added) { status = "Dieses Add-on steht bereits in der Liste."; return; }
        diagnose=!added->built || !added->problem.empty();
        path[0] = 0;
        filter.Clear();
        edited();
        status = Translate("addons.queued");
    }
    void drawTable(const EditorFrameContext& ctx) {
        const auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY |
                           ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp;
        if (!ImGui::BeginTable("catalog", 9, flags, ImVec2(0, std::max(155.f, ImGui::GetContentRegionAvail().y - (sdk ? 52.f : 175.f))))) return;
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Add-on", 0, 1.65f);
        ImGui::TableSetupColumn(Translate("addons.type"), 0, .8f);
        ImGui::TableSetupColumn(Translate("addons.origin"), 0, 1.35f);
        ImGui::TableSetupColumn("Build", 0, .54f);
        ImGui::TableSetupColumn(Translate("addons.state"), 0, 1.7f);
        for (int i = 0; i < 3; ++i) ImGui::TableSetupColumn(profileName(i), ImGuiTableColumnFlags_WidthFixed, 52.f);
        ImGui::TableSetupColumn(Translate("addons.change"), 0, 1.25f);
        ImGui::TableHeadersRow();
        int index = 0;
        for (auto& item : data.items) {
            ++index;
            const auto* display = packages::moduleText(item, item.builtin);
            if (item.removed || !filter.PassFilter((display + std::string(" ") + item.name + " " + item.id + " " + item.kind + " " + item.path).c_str())) continue;
            auto reason=unavailable(item,ctx);
            if (diagnose!=!reason.empty()) continue;
            ImGui::PushID(index);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(display);
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(420);
                ImGui::Text("%s  %s  [%s]", display, item.version.c_str(), item.id.c_str());
                ImGui::TextUnformatted(packages::moduleText(item, item.builtin, true));
                ImGui::Text(Translate("addons.platform"), item.api.c_str(), item.platforms.c_str());
                ImGui::Text(Translate("addons.needs"), item.dependencies.c_str());
                ImGui::TextUnformatted(item.builtin ? Translate("addons.bundled") : item.path.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
            ImGui::TableNextColumn(); ImGui::TextUnformatted(item.kind.c_str());
            ImGui::TableNextColumn();
            if (!reason.empty()) ImGui::TextWrapped("%s", reason.c_str());
            else ImGui::TextUnformatted(item.legacy ? Translate("addons.unknown") : item.builtin ? Translate("addons.builtin") : Translate("addons.folder_ok"));
            ImGui::TableNextColumn(); ImGui::TextUnformatted(item.built ? Translate("addons.yes") : "–");
            ImGui::TableNextColumn(); ImGui::TextUnformatted(activity(item, ctx).c_str());
            for (int i = 0; i < 3; ++i) {
                ImGui::TableNextColumn();
                ImGui::PushID(i);
                if (item.editable(i) && item.installed && !sdk && (!diagnose || item.builtin || !item.plan[0])) {
                    if (ImGui::Checkbox("##enable", &item.plan[i])) {
                        if (item.builtin) data.overrides.insert(item.id);
                        edited();
                    }
                } else {
                    ImGui::TextDisabled("%s", item.plan[i] ? Translate("addons.fixed") : "–");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", sdk ? Translate("addons.binary") :
                        item.kind == "Backend" ? Translate("addons.separate") : item.plan[i] ? Translate("addons.host") : Translate("addons.not_selected"));
                }
                ImGui::PopID();
            }
            ImGui::TableNextColumn();
            if (!item.builtin && !item.path.empty() && !sdk && item.installed) {
                if (ImGui::SmallButton(Translate("addons.remove"))) {
                    item.removed = true;
                    edited();
                }
            }
            if (!sdk && item.built != item.plan[0]) ImGui::TextUnformatted(Translate("addons.restart"));
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
public:
    explicit AddonManager(const char* editorTarget) : target(editorTarget) { reload(); }
    const char* Name() const override { return "krom.addons"; }
    void AppendWindowEntries(std::vector<EditorWindowEntry>& entries) override {
        entries.push_back({"window.addons", "Add-ons", ICON_LC_PUZZLE, &open});
    }
    void DrawWindows(EditorFrameContext& ctx) override {
        using namespace std::chrono_literals;
        if (task.valid() && task.wait_for(0s) == std::future_status::ready) {
            try {
                auto result = task.get();
                status = result.message;
                ready = result.executable;
                if (result.ok) { previous = baseline = submitted; trusted = externalBuild = false; }
            } catch (const std::exception& e) { status = e.what(); }
            build::addonBuildActive = false;
        }
        if (!open) { packages.loaded=false; return; }
        const auto work=ImGui::GetMainViewport()->WorkSize;
        ImGui::SetNextWindowSize({std::min(1100.f,work.x-40),std::min(735.f,work.y-56)}, ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Add-ons###KromAddons", &open)) { ImGui::End(); return; }
        if (ImGui::RadioButton(Translate("addons.packages"),!development)) development=false;
        ImGui::SameLine();
        if (ImGui::RadioButton(Translate("addons.development"),development)) development=true;
        ImGui::Separator();
        if (!development) {
            packages.draw(ctx,data,task.valid() || ctx.playActive || ctx.runtimeBuildActive || ctx.scriptBuildActive);
            ImGui::End();
            return;
        }
        if (!sdk && !task.valid() && ImGui::GetTime() >= nextCheck) {
            nextCheck = ImGui::GetTime() + 1;
            stale = changedExternally();
            if (stale) { trusted = false; ready.clear(); }
        }
        filter.Draw(Translate("addons.search"), 240);
        ImGui::SameLine();
        ImGui::Checkbox(Translate("addons.pending"),&diagnose);
        ImGui::SameLine();
        ImGui::TextDisabled(Translate("addons.more"));
        ImGui::BeginDisabled(task.valid());
        drawTable(ctx);
        if (sdk) {
            ImGui::TextWrapped(Translate("addons.sdk"));
            ImGui::EndDisabled(); ImGui::End(); return;
        }
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputTextWithHint("##path", Translate("addons.paste"), path.data(), path.size(),
                                      ImGuiInputTextFlags_EnterReturnsTrue)) add(path.data());
        if (platform::dialog::IsAvailable()) {
            if (ImGui::Button(Translate("addons.from"))) {
                auto dir = platform::dialog::BrowseForFolder("Add-on");
                if (!dir.empty()) add(dir);
            }
            ImGui::SameLine();
        }
        if (ImGui::Button(Translate("addons.add"))) add(path.data());
        ImGui::SameLine();
        if (ImGui::Button(Translate("addons.reload"))) reload();
        const auto requested = data.serialize();
        const auto error = data.validate();
        const bool changed = requested != baseline || externalBuild;
        if (externalBuild) ImGui::TextWrapped(Translate("addons.external"));
        if (stale) ImGui::TextWrapped(Translate("addons.stale"));
        if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
        if (changed) {
            ImGui::TextWrapped(Translate("addons.warning"));
            ImGui::Checkbox(Translate("addons.trusted"), &trusted);
        }
        bool blocked = ctx.playActive || ctx.runtimeBuildActive || ctx.scriptBuildActive;
        if (blocked) ImGui::TextDisabled(Translate("addons.blocked"));
        ImGui::BeginDisabled(!changed || !trusted || blocked || stale || !error.empty());
        if (ImGui::Button(Translate("addons.build"))) {
            if (changedExternally()) {
                stale = true;
                trusted = false;
                ready.clear();
                ImGui::EndDisabled();
                ImGui::EndDisabled();
                ImGui::End();
                return;
            }
            std::vector<std::string> expected;
            for (const auto& item : data.items)
                if (item.installed && !item.removed && item.plan[0] && !item.registration.empty() && item.registration != "-")
                    expected.push_back(item.registration);
            status = Translate("addons.building");
            ready.clear();
            submitted = requested;
            task = std::async(std::launch::async, rebuild, binary, PathFromUtf8(KromAddonSelection()),
                              target, previous, requested, std::move(expected));
            build::addonBuildActive = true;
        }
        ImGui::EndDisabled();
        if (!ready.empty() && !blocked && ImGui::Button(Translate("addons.launch"))) {
            build::ProcessCommand cmd;
            cmd.executable = ready;
            cmd.workingDirectory = ready.parent_path();
            const auto result = build::LaunchProcess(cmd);
            status = result.Succeeded() ? Translate("addons.launched") : result.error;
        }
        ImGui::EndDisabled();
        if (!status.empty()) ImGui::TextWrapped("%s", status.c_str());
        ImGui::End();
    }
};
}
void RegisterAddonManager() {
    RegisterEditorExtension(std::make_unique<AddonManager>(KromEditorBuildTarget()));
}
}
