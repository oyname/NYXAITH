#pragma once
#include "AddonCatalog.hpp"
#include "core/AtomicTextFile.hpp"

namespace engine::renderer::addons::editor::catalog {
// Keep the previous launcher path for rollback if registration fails after linking.
struct SelectionTransaction {
    fs::path file, pointer;
    std::string previous, requested, startPath;
    bool pending = false;

    bool begin() {
        std::error_code ec;
        startPath = read(pointer);
        if (startPath.empty() || !fs::is_regular_file(file, ec) || read(file) != previous) return false;
        pending = WriteTextFileAtomically(file, requested);
        return pending;
    }
    bool commit() {
        if (!pending || read(file) != requested) return false;
        pending = false;
        return true;
    }
    bool rollback() {
        if (!pending) return false;
        pending = false;
        std::error_code ec;
        // Never undo a concurrent user's edit, including removal.
        if (!fs::is_regular_file(file, ec) || read(file) != requested) return false;
        return WriteTextFileAtomically(file, previous) && WriteTextFileAtomically(pointer, startPath);
    }
    ~SelectionTransaction() {
        if (pending) {
            try { rollback(); } catch (...) {}
        }
    }
};
} // namespace engine::renderer::addons::editor::catalog
