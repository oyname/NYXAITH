#pragma once

namespace engine::app::build {
// Owned by the editor's UI thread, like the play and script build guards.
inline bool addonBuildActive = false;
}
