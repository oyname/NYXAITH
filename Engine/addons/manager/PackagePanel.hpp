#pragma once
#include "addons/editor/EditorLocalization.hpp"
#include "Packages.hpp"
#include "addons/editor/EditorCommands.hpp"
#include "app/editor/EnginePaths.hpp"
#include "platform/NativeFileDialog.hpp"
#include <imgui.h>

namespace engine::renderer::addons::editor::packages {
// Do not substitute catalog text for a user-supplied manifest with the same ID.
inline const char* moduleText(const catalog::Item& item, bool bundled, bool description = false) {
    const auto& original = description ? item.description : item.name;
    if (!bundled) return original.c_str();
    const auto key = "module." + item.id + (description ? ".description" : ".name");
    const auto* translated = Translate(key.c_str());
    return translated == key.c_str() ? original.c_str() : translated;
}

struct Panel {
    bool bundled(const Package& p) const {
        return p.source.parent_path() == store.bin / "Addons";
    }
    Store store;
    bool loaded{}, trust{};
    std::array<char,2048> path{};
    std::array<char,128> value{};
    std::string editing, status;
    double nextCheck{};

    void load(const Catalog& data) {
        store.root=engine::app::GetEnginePaths().userDataDir/"Addons";
        store.bin=engine::app::CurrentExecutablePath().parent_path();
        for (auto& [id,item] : data.compiled)
            if (item.built && item.problem.empty()) store.modules.insert(id);
        store.load();
        loaded=true; trust=false; editing.clear();
    }
    void execute(const Package& p, EditorFrameContext& ctx) {
        unsigned count=0, selected=0;
        auto& state=ctx.state;
        ctx.world.ForEachAlive([&](EntityID id){
            if (IsEditorRuntimeEntity(ctx,id)) return;
            ++count;
            auto& all=state.multiSelection;
            if (id==state.selectedEntity || std::find(all.begin(),all.end(),id)!=all.end()) ++selected;
        });
        auto a=store.run(p,count,selected);
        if (a.grid) state.snap.showGrid=!state.snap.showGrid;
        if (a.overlay) state.showPerfOverlay=!state.showPerfOverlay;
        if (a.profiler) state.showProfiler=true;
        auto replace=[&](std::string key,std::string val){
            size_t pos=0;
            while ((pos=a.message.find(key,pos))!=std::string::npos) {
                a.message.replace(pos,key.size(),val);
                pos+=val.size();
            }
        };
        replace("{grid}",state.snap.showGrid?Translate("addons.grid_on"):Translate("addons.grid_off"));
        replace("{objects}",std::to_string(count));
        replace("{selected}",std::to_string(selected));
        replace("{objects_label}",Translate("addons.objects_label"));
        replace("{selected_label}",Translate("addons.selected_label"));
        replace("{grid_label}",Translate("addons.grid_label"));
        replace("{setting}",p.setting);
        status=std::string(moduleText(p.info, bundled(p)))+"  |  "+(a.message.empty()?Translate("addons.executed"):a.message);
    }
    void draw(EditorFrameContext& ctx,const Catalog& catalog,bool busy) {
        if (!loaded) load(catalog);
        if (ImGui::GetTime()>=nextCheck) {
            nextCheck=ImGui::GetTime()+1;
            try {
                if (store.changed()) { load(catalog); status=Translate("addons.reloaded"); }
            } catch(const std::exception& e){ status=e.what(); store.locked=true; }
        }
        ImGui::TextDisabled(Translate("addons.intro"));
        ImGui::SetNextItemWidth(-180);
        if (ImGui::InputTextWithHint("##source",Translate("addons.package_path"),path.data(),path.size())) trust=false;
        if (platform::dialog::IsAvailable()) {
            ImGui::SameLine();
            if (ImGui::Button(Translate("addons.browse"))) {
                auto src=platform::dialog::BrowseForFolder("Add-on");
                if (!src.empty() && src.size()<path.size()) {
                    std::snprintf(path.data(),path.size(),"%s",src.c_str()); trust=false;
                }
            }
        }
        ImGui::Checkbox(Translate("addons.trust"), &trust);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(Translate("addons.native"));
        std::function<void()> pending;
        ImGui::SameLine();
        ImGui::BeginDisabled(!path[0] || !trust || busy || store.locked);
        if (ImGui::Button(Translate("addons.install_check"))) pending=[&]{store.install(PathFromUtf8(path.data()),trust); status=Translate("addons.installed");};
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button(Translate("addons.reload"))) pending=[&]{load(catalog); status=Translate("addons.checked");};
        ImGui::SameLine();
        ImGui::BeginDisabled(store.snapshot.empty() || store.locked || busy);
        if (ImGui::Button(Translate("addons.undo"))) pending=[&]{store.undo(); status=Translate("addons.restored");};
        ImGui::EndDisabled();
        if (busy) ImGui::TextDisabled(Translate("addons.busy"));
        ImGui::Separator();
        ImGui::TextWrapped("%s",status.empty()?Translate("addons.ready"):status.c_str());
        ImGui::Separator();
        ImGui::BeginDisabled(busy || store.locked);
        ImGui::Text(Translate("addons.installed_title"));
        auto remove=[&](const std::string& id) {
            if (ImGui::Button(Translate("addons.uninstall"))) pending=[&,id]{store.remove(id);status=id+Translate("addons.removed");};
        };
        int broken=0;
        for (const auto& [id,p] : store.installed) {
            if (!p.issue.empty()) { ++broken; continue; }
            ImGui::PushID(id.c_str());
            bool enabled=p.enabled;
            if (ImGui::Checkbox(Translate("addons.active"),&enabled)) pending=[&,id,enabled]{
                store.change(id,enabled,store.installed.at(id).setting);
                status=id+(enabled?Translate("addons.enabled"):Translate("addons.disabled"));
            };
            ImGui::SameLine();
            ImGui::Text("%s  %s  [%s]",moduleText(p.info, bundled(p)),p.info.version.c_str(),p.info.kind.c_str());
            ImGui::TextDisabled("%s",moduleText(p.info, bundled(p), true));
            ImGui::BeginDisabled(!enabled);
            if (ImGui::Button(Translate("addons.run"))) pending=[&,id]{execute(store.installed.at(id),ctx);};
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button(Translate("addons.settings"))) {
                editing=editing==id ? "" : id;
                std::snprintf(value.data(),value.size(),"%s",p.setting.c_str());
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!trust);
            if (ImGui::Button(Translate("addons.update"))) pending=[&,id]{
                store.install(path[0]?PathFromUtf8(path.data()):store.installed.at(id).source,trust,id);
                status=id+Translate("addons.updated");
            };
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip(Translate("addons.update_tip"),PathToUtf8(p.source).c_str());
            ImGui::SameLine(); remove(id);
            if (editing==id) {
                ImGui::SetNextItemWidth(240);
                ImGui::InputText(Translate("addons.label"),value.data(),value.size());
                ImGui::SameLine();
                if (ImGui::Button(Translate("addons.save"))) pending=[&,id]{
                    store.change(id,store.installed.at(id).enabled,value.data()); status=Translate("addons.saved");
                };
                ImGui::TextDisabled(Translate("addons.api"),p.info.api.c_str(),p.info.dependencies.c_str(),PathToUtf8(p.source).c_str());
            }
            ImGui::Separator();
            ImGui::PopID();
        }
        if (store.installed.size()==size_t(broken)) ImGui::TextDisabled(Translate("addons.empty"));
        if (!store.offered.empty()) ImGui::Text(Translate("addons.verified"));
        for (auto& [id,p] : store.offered) {
            ImGui::PushID(id.c_str());
            if (ImGui::Button(Translate("addons.install"))) pending=[&,id]{
                store.install(store.offered.at(id).source,true,{},id); status=id+Translate("addons.added");
            };
            ImGui::SameLine();
            ImGui::Text("%s  %s  [%s]  %s",moduleText(p.info, bundled(p)),p.info.version.c_str(),p.info.kind.c_str(),moduleText(p.info, bundled(p), true));
            ImGui::PopID();
        }
        ImGui::EndDisabled();
        if ((broken || !store.diagnostics.empty()) && ImGui::CollapsingHeader(Translate("addons.diagnostics"))) {
            for (auto& [id,reason] : store.diagnostics) ImGui::TextWrapped("%s: %s",id.c_str(),reason.c_str());
            for (auto& [id,p] : store.installed) if (!p.issue.empty()) {
                ImGui::PushID(id.c_str());
                ImGui::BeginDisabled(busy || store.locked);
                remove(id);
                ImGui::EndDisabled();
                ImGui::SameLine(); ImGui::TextWrapped("%s: %s",id.c_str(),p.issue.c_str());
                ImGui::PopID();
            }
        }
        if (pending) {
            try { pending(); path[0]=0; editing.clear(); }
            catch(const std::exception& e) { status=std::string(Translate("addons.error"))+e.what(); load(catalog); }
            trust=false;
        }
    }
};
}
