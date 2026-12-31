#include "Trace.hpp"
#include <iostream>
#include <chrono>

int main() {
    using namespace engine;
    using namespace engine::offline;
    auto mesh = std::make_shared<collision::MeshBvh>();
    if (!mesh->Build({-100,-100,-2, 100,-100,-2, 0,100,-2}, {0,1,2})) return 1;
    collision::SceneBvh scene;
    collision::SceneBvhInstanceDesc instance;
    instance.key = 1;
    instance.blas = mesh;
    scene.Update({instance});
    State state;
    Settings s{16, 8, 8, 1, {1,1,1}};
    Surface red{{.5f,.25f,0},{}};
    auto black = trace(scene, {red}, {}, {}, s, state);
    if (!black.valid() || state.rows != 8 || black.rgb[0] != 0) return 2;
    s.bounces = 2;
    auto bounced = trace(scene, {red}, {}, {}, s, state);
    if (!bounced.valid() || bounced.rgb[0] != .5f || bounced.rgb[1] != .25f || bounced.rgb[2] != 0) return 3;
    auto direct = trace(scene, {red}, {{{0,0,1},{1,1,1},0,true}}, {}, s, state);
    if (!direct.valid() || direct.rgb[0] <= bounced.rgb[0]) return 4;
    if (trace(scene, {red}, {}, {}, s, state).rgb != bounced.rgb) return 5;
    namespace fs = std::filesystem;
    auto folder = fs::current_path() / ("offline-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(folder)) return 7;
    auto first = save(direct,folder);
    auto second = save(bounced,folder);
    if (first == second || fs::file_size(first / "linear.pfm") <= direct.rgb.size()*sizeof(float) ||
        fs::file_size(second / "preview.ppm") <= bounced.rgb.size()) return 8;
    for (auto path : {first,second}) {
        fs::remove(path / "preview.ppm");
        fs::remove(path / "linear.pfm");
        fs::remove(path);
    }
    fs::remove(folder);
    state.stop = true;
    if (trace(scene, {red}, {}, {}, s, state).valid()) return 6;
    std::cout << "PASS deterministic diffuse bounce, direct light and cancellation\n";
}
