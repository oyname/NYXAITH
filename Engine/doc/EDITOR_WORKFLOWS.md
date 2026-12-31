# Editor workflows

## Material

Drag a .mat onto a triangle in the Scene view. Hover changes only the draw list.
Release to assign its zero-based submesh slot, hold Shift for the whole object or press Esc to cancel.
Hierarchy drops replace the whole object. MCP material_assign accepts an optional integer slot.
All targets must have that slot. Undo restores local overrides.

## Assets

In **Assets**, right-click a file and choose **Find references / dependencies**. Choose a file with the same extension in **Replace references**, review the affected files and select **Apply replacement**. The scan starts from
scene JSON, .kscene files and live components. Missing and possibly unused paths are
hints. C++ and dynamic paths cannot be resolved reliably. A changed file invalidates the plan.
Open controller and layout editors can block writes. Save and close them first.
Material edits stay dirty. Undo restores the previous bytes, including pre-existing
references to the destination.

## Prefab overrides

In the scene hierarchy, select a linked prefab instance or one of its children. Outside Prefab Mode, expand **Prefab overrides** below the prefab name in the Inspector. A star
marks the selected entity. Blue bars highlight common overridden fields in the Inspector, red bars flag conflicts. Apply writes the source, Revert edits the bound instance.
The panel skips root placement, detached children and nested instances. Conflicting
source edits block the affected field and the group action. Undo checks the file first.
Other instances inherit on the next prefab synchronization.

## Optional rendering

Click the layers icon next to **2D** in the viewport toolbar. Under **Overlays**, enable **Render on demand (experimental)** to reduce GPU work while the scene is idle.
Realtime keeps drawing while the scene is dynamic or temporal effects are enabled.
Interactive redraws through a 350 ms settling interval. Idle retains the scene target,
runs UI and presentation and refreshes at least twice per second. CPU extraction
still runs. This experimental option is off by default and applies to the current session.

MCP render_settings_set / render_settings_get use onDemand. editor_status reports
viewActivity, reuseSceneTarget and realtimeReason. Reset disables the experiment.

## Camera and commands

Open the layers menu next to **2D**, enable **Preview** and select a scene camera. The separate **Camera Preview** window follows the selection until pinned. **Go to camera** copies
a perspective pose and lens to the editor without roll. Store three session views
in the viewport menu and return to the previous view. Scene alignment and main
camera changes enter the undo stack. Navigation has its own Back action.

Add-ons can include addons/editor/EditorCommands.hpp and use EditorActions(ctx)
for Material, Patch, MainCamera, LookThrough, AlignToView, Navigate, Back, Undo,
Redo, Id and Resolve. Construct it per frame. Use Id/Resolve across history replay.

## Graphs

Hover a material or animation controller canvas and press Home to frame the nodes.
Middle drag pans, the wheel zooms around the pointer and Alt disables snapping.

## Scene exchange

1. Both editors open copies of the same saved scene with matching entity GUIDs.
   Under Scene → Scene exchange, enter the absolute path of an existing shared folder.
2. Capture the baseline before editing. Export changes creates a new .kpatch file.
3. On the other machine list patches, select a file and review the field changes.
   Apply is one undo step. Save the scene normally. Capture a new baseline for the next round.

Independent fields merge. Changed target fields, duplicate GUIDs or missing objects block
the import. This is asynchronous exchange for existing objects, limited to name, transform,
active/visible flags, light color/range/intensity/shadows, camera FOV and clear color.
No scripts, structural changes, resources or accounts are transferred. Maximum file size 4 MiB.

## Verification

With an existing Windows Release configuration in out/build, run these commands
one at a time in a Visual Studio developer shell. The second runs the focused
asset, viewport, prefab and editor command suites. It does not evaluate GPU images.

    cmake --build out/build --target krom_tests krom_editor_vulkan krom_editor_dx11 -j4
    out\build\bin\krom_tests.exe --editor-workflows

Run the following checks separately on DirectX 11 and Vulkan, first with onDemand
disabled and then enabled. Match settings, resolution, camera path and timing.

* In a static Scene view, inspect editor_status after the settling interval. Check
  that the UI remains responsive in Idle. Change a light without moving it and
  verify immediate redraw. Check periodic redraw separately from reuse.
* During Play and with GI or temporal effects enabled, verify Realtime. With GI,
  use large, evenly lit walls and floors. Compare sequences at rest, during slow
  travel, just after stopping and with moving objects. Record prior artifacts and
  check for flicker, migrating blotches, brightness jumps and unstable reflections.
  Keep the feature off by default until the sequences pass on both backends.
