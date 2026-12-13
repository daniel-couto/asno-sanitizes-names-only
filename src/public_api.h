#pragma once
#include <stddef.h>
#include <stdint.h>
#if defined(_WIN32) && defined(ASNO_CORE_EXPORTS)
#define ASNO_API __declspec(dllexport)
#elif defined(_WIN32)
#define ASNO_API __declspec(dllimport)
#else
#define ASNO_API
#endif
#ifdef __cplusplus
extern "C" {
#endif
typedef struct asno_buffer_v1 {
    char* data;
    size_t size;
} asno_buffer_v1;
ASNO_API uint32_t asno_api_version(void);
/* Pure name transformation only. Never opens, renames, quarantines or deletes selected files.
   names_json: [{"name":"...","directory":false}]. Empty profile selects builtin.
   Output is owned by ASNO and must be released with asno_release_buffer_v1.
   Returns 0 on success, 1 on validated/input error, 2 on allocation/internal error. */
ASNO_API int asno_transform_v1(const char* names_json, size_t names_size, const char* profile_json,
                               size_t profile_size, asno_buffer_v1* output);
ASNO_API void asno_release_buffer_v1(asno_buffer_v1* buffer);
/* Pure profile operations: {"operation":"describe|configure|validate|presets",
   "profile":{...},"options":{...}}. No journal, registry or filesystem access. */
ASNO_API int asno_profile_v1(const char* request_json, size_t request_size, asno_buffer_v1* output);
#ifdef __cplusplus
}
#endif
