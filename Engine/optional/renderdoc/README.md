# RenderDoc

Install this source extension from **Tools → Add-ons → Engine and development**. Provide a local `renderdoc_app.h` and, if required, set `RENDERDOC_ROOT` before starting the editor.

Launch the newly built executable through RenderDoc. Its path is recorded in the build directory's editor target `.path` file. Under **Debugging → RenderDoc**, request the next GPU frame. Check that the session capture counter increases. The extension queries an existing session without loading a DLL from the search path.
