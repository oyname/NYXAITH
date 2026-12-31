#include "addons/manager/Packages.hpp"
#include <iostream>

using namespace engine::renderer::addons::editor::packages;
using engine::WriteTextFileAtomically;

int main(int argc,char** argv) try {
    auto root=fs::temp_directory_path()/("package-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    require(fs::create_directory(root),"test directory");
    struct Cleanup { fs::path path; ~Cleanup(){ std::error_code ec; fs::remove_all(path,ec); } } cleanup{root};
    auto bin=fs::absolute(argv[0]).parent_path();
    Store s{root/"user",bin};
    s.load();
    for(auto& [id,issue]:s.diagnostics) std::cerr<<id<<" "<<issue<<"\n";
    require(s.offered.size()==2,"builtins");
    auto src=root/"user source";
    auto file=src/"addon.manifest";
    auto program=src/"Test.kas";
    auto reject=[&](auto fn) {
        auto before=s.contents();
        try { fn(); } catch(const std::exception& e) {
            require(before==s.contents(),"no rollback");
            std::cout<<"Rejected: "<<e.what()<<"\n";
            return;
        }
        throw std::runtime_error("unexpected acceptance");
    };
    auto manifestAt=[&](std::string api,std::string platforms,std::string deps,std::string ver="1.0.0"){
        require(WriteTextFileAtomically(file,"test|Test|"+ver+"|Hello|Script|"+api+"|"+platforms+"|"+deps+"|Test\n"),"manifest");
    };
    auto bad=[&]{reject([&]{ s.install(src,true); });};
    WriteTextFileAtomically(program,"toggle grid\nmessage {objects}");
    manifestAt("2","*","-"); bad();
    manifestAt("1","Other","-"); bad();
    manifestAt("1","*","missing"); bad();
    manifestAt("1","*","test"); bad();
    manifestAt("1","*","scene_meter,helper");
    auto helper=src/"dependencies/helper";
    WriteTextFileAtomically(helper/"addon.manifest","helper|Helper|1.0.0|Test|Script|1|*|-|Help");
    WriteTextFileAtomically(helper/"Help.kas","open profiler");
    reject([&]{s.install(src,false);});
    s.install(src,true);
    require(s.installed.size()==3 && s.run(s.installed.at("test")).grid,"dependency");
    require(s.run(s.installed.at("scene_meter"),8,4).message.find("50%")!=std::string::npos,"native ABI");
    reject([&]{s.remove("helper");});
    reject([&]{s.change("scene_meter",false,"title");});
    s.change("test",false,"neuer Titel");
    Store next{root/"user",bin};
    next.load();
    require(!next.installed.at("test").enabled && next.installed.at("test").setting=="neuer Titel","restart");
    s.change("test",true,"Titel");
    reject([&]{next.remove("test");});
    manifestAt("1","*","helper","1.1.0");
    WriteTextFileAtomically(program,"toggle grid\nunrecognized");
    reject([&]{s.install(src,true,"test");});
    WriteTextFileAtomically(program,"toggle overlay");
    s.install(src,true,"test");
    require(s.run(s.installed.at("test")).overlay,"upgrade");
    auto newer=s.installed.at("test").payload.parent_path();
    s.undo();
    require(fs::is_directory(newer),"undo slot retained");
    s.change("test",true,"saved");
    require(!fs::exists(newer),"unreferenced version removed");
    require(s.run(s.installed.at("test")).grid,"recover old version");
    WriteTextFileAtomically(s.installed.at("test").payload,"message new");
    require(s.changed(),"watch installed files");
    s.load();
    require(!s.installed.at("test").issue.empty(),"tamper detection");
    auto modified=s.installed.at("test").payload;
    auto foreign=s.installed.at("helper").payload.parent_path()/"user.txt";
    WriteTextFileAtomically(foreign,"leave me alone");
    auto nativeDir=s.installed.at("scene_meter").payload.parent_path();
    s.remove("test"); s.remove("helper"); s.remove("scene_meter");
    require(fs::is_directory(nativeDir),"retain uninstall for undo");
    s.install(bin/"Addons/ViewTools",true);
    require(!fs::exists(nativeDir) && fs::exists(modified) && fs::exists(foreign),"only clean owned unmodified slots");
    s.remove("view_tools");
    require(fs::exists(program) && s.installed.empty(),"uninstall without deleting sources");
    auto native=bin/"Addons/SceneMeter";
    fs::copy_file(native/fileName(s.offered.at("scene_meter").info),src/fileName(s.offered.at("scene_meter").info));
    WriteTextFileAtomically(file,"fake|Fake|1.0.0|Test|Native|1|*|-|SceneMeter"); bad();
    WriteTextFileAtomically(src/fileName(s.offered.at("scene_meter").info),"broken"); bad();
    std::cout<<"PASS native, script, trust, dependencies, activation, restart, concurrent edit, upgrade, rollback, removal\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n"; return 1;
}
