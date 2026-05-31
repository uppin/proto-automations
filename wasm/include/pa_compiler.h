#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Returns nullptr on success; non-null error string on failure (must be freed with pa_free_output).
// On success, *out is malloc'd; caller must free with pa_free_output.
const char* pa_compile(const uint8_t* descset, size_t descset_len,
                         const char*    yaml,     size_t yaml_len,
                         uint8_t**      out,      size_t* out_len);

const char* pa_decompile(const uint8_t* descset, size_t descset_len,
                         const uint8_t* spec,    size_t spec_len,
                         char**         out,     size_t* out_len);

// Free any pointer allocated by pa_compile / pa_decompile (including error strings).
void pa_free_output(void* ptr);

#ifdef __cplusplus
}
#endif
