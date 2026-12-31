#include <EditorAddon.h>
#include <cstdio>

static int measure(const EditorInputV1* state, char* result, uint32_t capacity) {
    if (!state || state->api != 1 || state->size < sizeof(EditorInputV1)) return 1;
    unsigned percentage = state->objects ? unsigned(100ull * state->selected / state->objects) : 0;
    int length = std::snprintf(result, capacity,
        "message %s | %u {objects_label} | %u {selected_label} (%u%%)", state->setting, state->objects,
        state->selected, percentage);
    return length < 0 || uint32_t(length) >= capacity;
}
extern "C" EDITOR_EXPORT const EditorPluginV1* EditorAddonV1() {
    static const EditorPluginV1 descriptor{1, sizeof(EditorPluginV1), "scene_meter", "1.0.0", measure};
    return &descriptor;
}
