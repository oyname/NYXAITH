#pragma once
#include "AddonCatalog.hpp"
#include "app/editor/BuildProcess.hpp"
#include "core/AtomicTextFile.hpp"
#include <stdexcept>

namespace engine::renderer::addons::editor::packages {
using namespace catalog;

struct Action {
    bool grid{}, overlay{}, profiler{};
    std::string message;
};
struct Package {
    Item info;
    fs::path source, payload;
    std::string slot, setting = notice("addons.notice.scene"), issue;
    bool enabled{};
    std::array<fs::file_time_type,3> observed{};
    auto stamps() const {
        std::error_code ec;
        return std::array{fs::last_write_time(payload,ec),fs::last_write_time(payload.parent_path()/"addon.manifest",ec),
                          fs::last_write_time(payload.parent_path()/"approved.bin",ec)};
    }
};
using List = std::map<std::string, Package>;
inline void require(bool ok, const std::string& reason) {
    if (!ok) throw std::runtime_error(reason);
}
inline bool field(const std::string& s) {
    return s.find('|') == s.npos && std::none_of(s.begin(),s.end(),[](unsigned char c){ return c < 32; });
}
inline std::array<int,3> version(std::string value) {
    auto parts = split(value,'.');
    require(parts.size()==3 && !value.ends_with('.'),notice("addons.notice.version_format"));
    std::array<int,3> result{};
    for (int i=0;i<3;i++) {
        const auto& s = parts[i];
        require(!s.empty() && s.size()<=8 && s.find_first_not_of("0123456789")==s.npos,notice("addons.notice.version_invalid"));
        result[i]=std::stoi(s);
    }
    return result;
}
inline std::string bounded(const fs::path& file, size_t limit) {
    std::error_code ec;
    auto size = fs::file_size(file,ec);
    require(!ec && size && size <= limit && fs::is_regular_file(fs::symlink_status(file)),
            notice("addons.notice.file_invalid")+PathToUtf8(file.filename()));
    auto bytes = read(file);
    require(bytes.size()==size,notice("addons.notice.read"));
    return bytes;
}
inline Item manifest(const fs::path& dir) {
    Item info;
    auto text = bounded(dir/"addon.manifest",4098);
    require(text.find('\0')==text.npos && parse(text,info) && (info.kind=="Native" || info.kind=="Script"),
            notice("addons.notice.invalid"));
    require(info.problem.empty(),info.problem);
    require(info.registration.find_first_of(".-")==std::string::npos && info.registration.size()<=80 &&
            info.id.size()<=80 && !info.dependencies.ends_with(','),notice("addons.notice.name"));
    version(info.version);
    return info;
}
inline fs::path fileName(const Item& info) {
#ifdef _WIN32
    const char* ext = ".dll";
#elif defined(__APPLE__)
    const char* ext = ".dylib";
#else
    const char* ext = ".so";
#endif
    return info.registration + (info.kind=="Script" ? ".kas" : ext);
}

struct Store {
    fs::path root, bin;
    std::set<std::string> modules;
    List installed, offered;
    std::map<std::string,std::string> diagnostics;
    std::string snapshot, previous;
    bool locked{};
    fs::path index() const { return root/"packages.txt"; }

    Action run(const Package& p, unsigned objects=0, unsigned selected=0) const {
        auto body = bounded(p.payload,p.info.kind=="Script" ? 4096 : 32*1024*1024);
        if (!p.slot.empty()) {
            auto dir = root/p.slot;
            require(bounded(dir/"approved.bin",33*1024*1024)==bounded(dir/"addon.manifest",4098)+'\0'+body,
                    notice("addons.notice.reinstall"));
        }
        if (p.info.kind=="Native") {
            auto host = bin/"krom_addon_host";
#ifdef _WIN32
            host += ".exe";
#endif
            using namespace engine::app::build;
            body.clear();
            auto result = RunProcess({host,{PathToUtf8(p.payload),p.info.id,p.info.version,
                std::to_string(objects),std::to_string(selected),p.setting},bin,{}},
                [&](const std::string& part){ if (body.size()<=4096) body+=part; },nullptr,std::chrono::seconds(5));
            require(result.Succeeded(), notice("addons.notice.module")+
                    std::to_string(result.exitCode)+") "+result.error);
        }
        require(body.size()<=4096 && body.find('\0')==body.npos,notice("addons.notice.output"));
        Action a;
        for (auto line : split(body,'\n')) {
            if (line.empty() || line[0]=='#') continue;
            if (line=="toggle grid") a.grid=!a.grid;
            else if (line=="toggle overlay") a.overlay=!a.overlay;
            else if (line=="open profiler") a.profiler=true;
            else if (line.starts_with("message ") && line.size()>8) a.message=line.substr(8);
            else throw std::runtime_error(notice("addons.notice.command")+line);
        }
        require(a.grid || a.overlay || a.profiler || !a.message.empty(),notice("addons.notice.action"));
        return a;
    }
    void check(Package& p, const std::string& id) const {
        auto dir = p.slot.empty() ? p.source : root/p.slot;
        p.info=manifest(dir);
        require(p.info.id==id && !modules.contains(id),notice("addons.notice.id"));
        p.payload=dir/fileName(p.info);
        p.observed=p.stamps();
        run(p);
        p.issue.clear();
    }
    static void validate(List& list, const std::set<std::string>& modules) {
        std::set<std::string> visiting, checked;
        auto visit = [&](auto& self, const std::string& id)->bool {
            auto& p=list.at(id);
            if (!p.issue.empty()) return false;
            if (checked.contains(id)) return true;
            if (!visiting.insert(id).second) return false;
            for (auto dep : split(p.info.dependencies,',')) {
                if (dep=="-" || modules.contains(dep)) continue;
                if (!list.contains(dep) || !self(self,dep) || (p.enabled && !list.at(dep).enabled)) {
                    p.issue=notice("addons.notice.dependency")+dep+notice("addons.notice.dependency_state");
                    return false;
                }
            }
            visiting.erase(id);
            checked.insert(id);
            return true;
        };
        for (auto& [id,p] : list) visit(visit,id);
    }
    List decode(const std::string& text) const {
        List rows;
        for (auto line : split(text,'\n')) {
            auto f=split(line,'|');
            require(f.size()==5 && !f[0].empty() && !rows.contains(f[0]) &&
                    (f[1]=="0" || f[1]=="1") && !f[2].empty() && f[2].find_first_not_of("0123456789")==f[2].npos &&
                    field(f[3]) && f[3].size()<=127 && field(f[4]),notice("addons.notice.index"));
            auto& p=rows[f[0]];
            p.enabled=f[1]=="1"; p.slot=f[2]; p.setting=f[3]; p.source=PathFromUtf8(f[4]);
            try { check(p,f[0]); } catch(const std::exception& e){ p.issue=e.what(); }
        }
        validate(rows,modules);
        return rows;
    }
    std::string contents() const {
        if (!fs::exists(index())) return {};
        return bounded(index(),1024*1024);
    }
    bool changed() const {
        if (contents()!=snapshot) return true;
        for (auto list : {&installed,&offered})
            for (const auto& [id,p] : *list)
                if (p.issue.empty() && p.stamps()!=p.observed) return true;
        return false;
    }
    void load() {
        diagnostics.clear(); offered.clear(); installed.clear(); previous.clear();
        locked=true;
        try {
            require(root.is_absolute(),notice("addons.notice.user_dir"));
            snapshot=contents();
            auto cut=snapshot.find("---\n");
            require(snapshot.empty() || cut==0 || (cut!=snapshot.npos && snapshot[cut-1]=='\n'),notice("addons.notice.corrupt"));
            installed=decode(snapshot.substr(0,cut));
            if (cut!=snapshot.npos) previous=snapshot.substr(cut+4);
            locked=false;
        } catch(const std::exception& e){ diagnostics["packages.txt"]=e.what(); }
        // Only the two distributed packages are part of the trusted installation.
        for (auto [id,name] : {std::pair{"scene_meter","SceneMeter"}, {"view_tools","ViewTools"}}) {
            if (installed.contains(id)) continue;
            Package p;
            p.source=bin/"Addons"/name;
            try {
                check(p,id);
                require(p.info.dependencies=="-",notice("addons.notice.deps"));
                offered[id]=p;
            } catch(const std::exception& e){ diagnostics[id]=e.what(); }
        }
    }
    static std::string encode(const List& rows) {
        std::string text;
        for (auto& [id,p] : rows) {
            auto path=PathToGenericUtf8(p.source);
            require(field(path) && field(p.setting) && p.setting.size()<=127,notice("addons.notice.character"));
            text+=id+"|"+(p.enabled?"1":"0")+"|"+p.slot+"|"+p.setting+"|"+path+"\n";
        }
        return text;
    }
    // Only retire a slot we referenced ourselves. Never sweep the directory:
    // other files, modified packages and older installations belong to the user.
    void retire(const std::string& slot,const std::string& id) const noexcept {
        try {
            if (slot.empty() || slot.find_first_not_of("0123456789")!=slot.npos) return;
            const auto dir=root/slot;
            if (!fs::is_directory(fs::symlink_status(dir)) || fs::canonical(dir)!=fs::canonical(root)/slot) return;
            auto info=manifest(dir);
            if (info.id!=id || bounded(dir/"managed.txt",256)!="editor-package-v1|"+slot+"|"+id) return;
            auto meta=dir/"addon.manifest", body=dir/fileName(info), receipt=dir/"approved.bin";
            std::set<fs::path> expected{meta,body,receipt,dir/"managed.txt"};
            for (auto& f : fs::directory_iterator(dir))
                if (!expected.erase(f.path()) || !fs::is_regular_file(f.symlink_status()) || fs::hard_link_count(f.path())!=1) return;
            if (!expected.empty() || bounded(receipt,33*1024*1024)!=bounded(meta,4098)+'\0'+bounded(body,32*1024*1024)) return;
            for (auto file : {body,meta,receipt,dir/"managed.txt"}) fs::remove(file);
            fs::remove(dir); // Only succeeds when empty.
        } catch (...) { /* On any doubt preserve the files. */ }
    }
    void save(List rows) {
        validate(rows,modules);
        for (auto& [id,p] : rows)
            require(p.issue.empty() || (installed.contains(id) && installed.at(id).issue==p.issue),id+": "+p.issue);
        auto next=encode(rows)+"---\n"+encode(installed);
        require(!locked && next.size()<=1024*1024 && !changed(),notice("addons.notice.locked"));
        std::set<std::string> keep;
        for (auto list : {&installed,&rows})
            for (const auto& [id,p] : *list) keep.insert(p.slot);
        auto expired=split(previous,'\n');
        require(WriteTextFileAtomically(index(),next),notice("addons.notice.save"));
        load();
        if (locked || snapshot!=next) return;
        for (auto& line : expired) {
            auto f=split(line,'|');
            if (f.size()==5 && !keep.contains(f[2])) retire(f[2],f[0]);
        }
    }
    void undo() { require(!snapshot.empty(),notice("addons.notice.previous")); save(decode(previous)); }
    void remove(const std::string& id) {
        auto rows=installed;
        rows.erase(id);
        save(rows);
    }
    void change(const std::string& id,bool enabled,const std::string& setting) {
        auto rows=installed;
        auto& p=rows.at(id);
        p.enabled=enabled; p.setting=setting;
        check(p,id);
        save(rows);
    }
    void install(fs::path source, bool trusted, std::string update={}, std::string bundled={}) {
        require(root.is_absolute() && !locked,notice("addons.notice.storage"));
        require(trusted,notice("addons.notice.trust"));
        auto rows=installed;
        require(fs::is_directory(source),notice("addons.notice.missing"));
        auto dir=fs::canonical(source);
        std::set<std::string> visiting;
        std::map<std::string,std::string> staged;
        try {
            auto enable=[&](auto& self,const std::string& id)->void {
                auto& dep=rows.at(id);
                require(dep.issue.empty(),id+": "+dep.issue);
                if (dep.enabled) return;
                dep.enabled=true;
                for (auto sub : split(dep.info.dependencies,',')) if (rows.contains(sub)) self(self,sub);
            };
            auto add=[&](auto& self, const fs::path& folder, std::string expected, bool main)->void {
                auto info=manifest(folder);
                auto id=info.id;
                require(expected.empty() || expected==id,notice("addons.notice.wrong")+id);
                require(!modules.contains(id) && visiting.insert(id).second && visiting.size()<=64,notice("addons.notice.cycle")+id);
                if (rows.contains(id)) {
                    require(main && update==id,notice("addons.notice.update"));
                    auto& old=rows.at(id);
                    require(!old.issue.empty() || (info.kind==old.info.kind && version(info.version)>version(old.info.version)),
                            notice("addons.notice.newer"));
                }
                for (auto dep : split(info.dependencies,',')) {
                    if (dep=="-" || modules.contains(dep)) continue;
                    require(!dep.empty() && dep.at(0)>='a' && dep.at(0)<='z' &&
                            dep.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.-")==dep.npos &&
                            !dep.ends_with('.') && !visiting.contains(dep),notice("addons.notice.cycle_dep")+dep);
                    if (rows.contains(dep)) enable(enable,dep);
                    else if (offered.contains(dep)) self(self,offered.at(dep).source,dep,false);
                    else {
                        auto child=dir/"dependencies"/dep;
                        require(fs::is_directory(child) && fs::canonical(child)==child,notice("addons.notice.missing_dep")+dep);
                        self(self,child,dep,false);
                    }
                }
                fs::create_directories(root);
                auto slot=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
                auto dst=root/slot;
                require(fs::create_directory(dst),notice("addons.notice.locked_dir"));
                staged.emplace(slot,id);
                auto meta=bounded(folder/"addon.manifest",4098), body=bounded(folder/fileName(info),32*1024*1024);
                require(WriteTextFileAtomically(dst/"addon.manifest",meta) &&
                        WriteTextFileAtomically(dst/fileName(info),body) &&
                        WriteTextFileAtomically(dst/"approved.bin",meta+'\0'+body) &&
                        WriteTextFileAtomically(dst/"managed.txt","editor-package-v1|"+slot+"|"+id),notice("addons.notice.copy"));
                bool fresh=!rows.contains(id);
                auto& p=rows[id];
                p.slot=slot; p.source=folder;
                if (fresh) p.enabled=true;
                check(p,id);
                require(p.info.version==info.version && p.info.dependencies==info.dependencies && p.info.kind==info.kind,
                        notice("addons.notice.changed"));
                visiting.erase(id);
            };
            add(add,dir,update.empty()?bundled:update,true);
            save(rows);
        } catch(...) {
            for (const auto& [slot,id] : staged) retire(slot,id);
            throw;
        }
    }
};
}
