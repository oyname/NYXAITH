#pragma once
#include <stdint.h>
#ifdef _WIN32
# define EDITOR_EXPORT __declspec(dllexport)
#else
# define EDITOR_EXPORT __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
extern "C" {
#endif
/* All strings are UTF-8. Input is valid for this call only. Return zero on
   success and write a NUL-terminated editor program to the supplied buffer. */
typedef struct EditorInputV1 {
    uint32_t api, size, objects, selected;
    const char* setting;
} EditorInputV1;
typedef int (*EditorExecuteV1)(const EditorInputV1*, char*, uint32_t);
typedef struct EditorPluginV1 {
    uint32_t api, size;
    const char* id;
    const char* version;
    EditorExecuteV1 execute;
} EditorPluginV1;
typedef const EditorPluginV1* (*EditorGetV1)(void);
#ifndef EDITOR_HOST
EDITOR_EXPORT const EditorPluginV1* EditorAddonV1(void);
#endif
#ifdef __cplusplus
}
#endif
