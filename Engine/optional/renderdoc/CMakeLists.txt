find_path(RENDERDOC_INCLUDE_DIR renderdoc_app.h HINTS ENV RENDERDOC_ROOT
          PATHS "$ENV{ProgramFiles}/RenderDoc" PATH_SUFFIXES include)
if(NOT RENDERDOC_INCLUDE_DIR)
    message(FATAL_ERROR "RenderDoc requires renderdoc_app.h. Set RENDERDOC_ROOT to the SDK folder.")
endif()
add_library(editor_renderdoc STATIC Capture.cpp)
target_include_directories(editor_renderdoc PRIVATE "${RENDERDOC_INCLUDE_DIR}")
target_link_libraries(editor_renderdoc PRIVATE engine_editor engine_core ${CMAKE_DL_LIBS})
krom_editor_extension(editor_renderdoc RegisterRenderDoc)
