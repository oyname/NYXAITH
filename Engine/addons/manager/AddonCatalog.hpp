#pragma once
#include "core/PathUtf8.hpp"
#ifdef KROM_EDITOR_HAS_IMGUI
#include "addons/editor/EditorLocalization.hpp"
#endif
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace engine::renderer::addons::editor::catalog {
namespace fs = std::filesystem;
// Headless contract tests and build probes have no editor language service.
inline const char* notice(const char* key) {
#ifdef KROM_EDITOR_HAS_IMGUI
    return Translate(key);
#else
    return key;
#endif
}
inline const char* profileName(int index) {
    return index == 1 ? notice("addons.game") : index == 0 ? "Editor" : "Export";
}
#ifdef _WIN32
inline constexpr auto platformName = "Windows";
#elif defined(__APPLE__)
inline constexpr auto platformName = "Darwin";
#else
inline constexpr auto platformName = "Linux";
#endif

inline std::string read(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), {});
}

inline std::vector<std::string> split(const std::string& line, char separator) {
    std::vector<std::string> result;
    std::istringstream input(line);
    for (std::string value; std::getline(input, value, separator); ) {
        if (!value.empty() && value.back() == '\r') value.pop_back();
        result.push_back(value);
    }
    return result;
}

inline bool contains(const std::string& list, const std::string& id) {
    return ("," + list + ",").find("," + id + ",") != std::string::npos;
}

struct Item {
    std::string id, name, version, description, kind, api, platforms, dependencies, registration;
    std::string path, problem;
    std::array<fs::file_time_type, 2> observed{};
    static auto stamps(const fs::path& dir) {
        std::error_code ec;
        return std::array{fs::last_write_time(dir / "addon.manifest", ec),
                          fs::last_write_time(dir / "CMakeLists.txt", ec)};
    }
    bool changedExternally() const {
        return !path.empty() && !builtin && !removed && observed != stamps(PathFromUtf8(path));
    }
    bool built{}, installed{}, builtin{}, available{}, legacy{}, removed{};
    std::array<bool, 3> plan{};
    bool editable(int index) const {
        if (kind == "Editor" && index != 0) return false;
        if (!builtin) return true;
        if (contains("audio,physics,sprite2d,editor2d,gtao,ssr,ddgi", id)) return true;
        return index != 0 && contains("particles,ui,scene_bvh,shadow,hiz,contact_shadow,probes,surface_cache,radiance_cascades", id);
    }
    std::string mask() const {
        std::string bits;
        for (bool enabled : plan) bits += enabled ? '1' : '0';
        return bits;
    }
};

inline bool parse(std::string text, Item& out) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    auto fields = split(text, '|');
    if (text.size() > 4096 || text.find_first_of(";\r\n") != std::string::npos ||
        text.find("$<") != std::string::npos || text.ends_with('|') || fields.size() != 9 ||
        std::any_of(fields.begin(), fields.end(), [](const auto& s) { return s.empty(); })) return false;
    const auto& id = fields[0];
    const auto& kind = fields[4];
    const auto& registration = fields[8];
    if (id.front() < 'a' || id.front() > 'z' || id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_.-") != std::string::npos ||
        !contains("Editor,Runtime,Scene,Render,Backend,Native,Script", kind) || kind.find(',') != std::string::npos ||
        registration.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != std::string::npos) return false;
    out = {id, fields[1], fields[2], fields[3], kind, fields[5], fields[6], fields[7], registration};
    if (out.api != "1") out.problem = "API " + out.api + notice("addons.notice.api");
    else if (!contains(out.platforms, "*") && !contains(out.platforms, platformName)) out.problem = notice("addons.notice.platform") + out.platforms;
    return true;
}

struct Catalog {
    std::vector<Item> items;
    std::string error;
    std::map<std::string, Item> compiled;
    std::set<std::string> overrides;
    void loadBinary(const std::string& inventory) {
        for (auto line : split(inventory, '\n')) {
            Item entry;
            auto sep = line.find('|', 2);
            if (sep == std::string::npos || !parse(line.substr(sep + 1), entry)) {
                error = notice("addons.notice.embedded");
                continue;
            }
            entry.built = line[0] == '1';
            entry.builtin = line.substr(2, sep - 2) == "builtin";
            entry.installed = entry.available = true;
            bool runtime = entry.kind != "Editor" && entry.built;
            entry.plan = {entry.built, runtime, runtime};
            compiled[entry.id] = entry;
            if (entry.builtin) items.push_back(entry);
        }
    }
    Item* find(const std::string& id) {
        for (auto& item : items) if (!item.removed && item.id == id) return &item;
        return nullptr;
    }
    Item* add(const fs::path& dir, bool install, std::string bits = {}) {
        std::error_code ec;
        auto path = PathToGenericUtf8(dir);
        for (auto& item : items) {
            if (item.builtin || (item.path != path && !fs::equivalent(dir, PathFromUtf8(item.path), ec))) continue;
            if (install && (!item.installed || item.removed)) {
                item.installed = true;
                item.removed = false;
                item.plan[0] = true;
                return &item;
            }
            return nullptr;
        }
        Item entry;
        auto manifest = dir / "addon.manifest";
        bool present = fs::is_regular_file(dir / "CMakeLists.txt", ec);
        if (!fs::exists(manifest, ec) && !ec) {
            entry.legacy = true;
            entry.description = notice("addons.notice.legacy");
            entry.kind = "Legacy";
        } else if (fs::file_size(manifest, ec) > 4098 || ec || !parse(read(manifest), entry)) {
            entry.problem = notice("addons.notice.manifest");
        }
        if (entry.id.empty()) {
            entry.name = PathToUtf8(dir.filename());
            entry.id = path;
        }
        if (entry.kind=="Native" || entry.kind=="Script") entry.problem=notice("addons.notice.package");
        if (!present) entry.problem = notice("addons.notice.cmake");
        entry.available = present;
        entry.installed = install;
        entry.path = path;
        entry.observed = Item::stamps(dir);
        auto binary = compiled.find(entry.id);
        entry.built = binary != compiled.end() && !binary->second.builtin;
        if (bits.empty()) bits = install ? "100" : "000";
        for (int i = 0; i < 3; ++i) entry.plan[i] = bits[i] == '1';
        items.push_back(std::move(entry));
        return &items.back();
    }
    void loadSelection(const std::string& selection) {
        for (auto line : split(selection, '\n')) {
            if (line.empty()) continue;
            std::string bits = "111";
            if (line.size() > 4 && line[3] == '|' && line.substr(0, 3).find_first_not_of("01") == std::string::npos) {
                bits = line.substr(0, 3);
                line.erase(0, 4);
                if (line.starts_with(':')) {
                    auto id = line.substr(1);
                    auto* item = find(id);
                    if (!item || !item->builtin || !overrides.insert(id).second)
                        error = notice("addons.notice.flag") + id;
                    else for (int i = 0; i < 3; ++i) item->plan[i] = bits[i] == '1';
                    continue;
                }
            }
            if (!PathFromUtf8(line).is_absolute() || line.find_first_of(";|") != std::string::npos ||
                !add(PathFromUtf8(line), true, bits)) error = notice("addons.notice.path") + line;
        }
    }
    void includeDetachedModules() {
        for (const auto& [id, entry] : compiled) {
            if (entry.builtin || find(id)) continue;
            auto& row = items.emplace_back(entry);
            row.installed = false;
            row.available = false;
            row.plan = {};
            row.problem = notice("addons.notice.detached");
        }
    }
    void discover(const fs::path& folder) {
        std::error_code ec;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            if (PathToGenericUtf8(it->path()).find_first_of(";|\r\n") == std::string::npos &&
                fs::is_regular_file(it->path() / "CMakeLists.txt", ec)) add(it->path(), false);
            ec.clear();
        }
    }
    bool editorDiffers() const {
        for (const auto& item : items) {
            if (item.legacy) continue; // no registration identity to compare
            if (item.built != (item.installed && !item.removed && item.plan[0])) return true;
            if (item.built && !item.builtin) {
                const auto& original = compiled.at(item.id);
                if (original.version != item.version || original.registration != item.registration ||
                    original.dependencies != item.dependencies) return true;
            }
        }
        return false;
    }
    std::string serialize() const {
        std::string result;
        for (const auto& item : items) {
            if (!item.installed || item.removed) continue;
            if (item.builtin && !overrides.contains(item.id)) continue;
            result += item.mask() + "|" + (item.builtin ? ":" + item.id : item.path) + "\n";
        }
        return result;
    }
    std::string validate() const {
        if (!error.empty()) return error;
        for (int i = 0; i < 3; ++i) {
            std::string prefix = std::string(profileName(i)) + " / ";
            std::map<std::string, const Item*> selected;
            for (const auto& item : items) {
                if (item.removed || !item.installed || !item.plan[i]) continue;
                if (!item.problem.empty()) return prefix + item.name + ": " + item.problem;
                if (i && item.kind == "Editor") return prefix + item.name + notice("addons.notice.editor");
                if ((!item.builtin && compiled.contains(item.id) && compiled.at(item.id).builtin) ||
                    !selected.emplace(item.id, &item).second) return prefix + notice("addons.notice.duplicate") + item.id;
            }
            std::set<std::string> done, visiting;
            auto visit = [&](auto& self, const Item& item) -> std::string {
                if (done.contains(item.id)) return {};
                if (!visiting.insert(item.id).second) return prefix + notice("addons.notice.circular") + item.id;
                for (auto& dep : split(item.dependencies, ',')) {
                    if (dep == "-") continue;
                    if (!selected.contains(dep)) return prefix + item.name + notice("addons.notice.needs") + dep;
                    if (auto message = self(self, *selected.at(dep)); !message.empty()) return message;
                }
                visiting.erase(item.id);
                done.insert(item.id);
                return {};
            };
            for (const auto& [id, item] : selected)
                if (auto message = visit(visit, *item); !message.empty()) return message;
        }
        return {};
    }
};
} // namespace engine::renderer::addons::editor::catalog
