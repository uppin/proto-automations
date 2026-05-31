#include "pa_compiler.h"

#include "proto_automations/compiler/compile.hpp"
#include "proto_automations/compiler/decompile.hpp"
#include "proto_automations/compiler/descriptor_bundle.hpp"
#include "proto_automations/compiler/error.hpp"
#include "proto_automations/compiler/yaml_io.hpp"

#include <cstdlib>
#include <cstring>
#include <string>

using namespace proto_automations::compiler;

static char* dup_cstr(const char* msg) {
    if (!msg) return nullptr;
    const size_t n = std::strlen(msg);
    char*        p = static_cast<char*>(std::malloc(n + 1));
    if (p) std::memcpy(p, msg, n + 1);
    return p;
}

static char* dup_cstr(const std::string& msg) {
    return dup_cstr(msg.c_str());
}

static void clear_out(uint8_t** out, size_t* out_len) {
    if (out) *out = nullptr;
    if (out_len) *out_len = 0;
}

static void clear_out(char** out, size_t* out_len) {
    if (out) *out = nullptr;
    if (out_len) *out_len = 0;
}

static const char* error_from_exception(const CompileError& e) {
    std::string msg = e.what();
    if (e.line > 0) {
        msg += " (line " + std::to_string(e.line);
        if (e.column > 0) {
            msg += ", column " + std::to_string(e.column);
        }
        msg += ")";
    }
    return dup_cstr(msg);
}

const char* pa_compile(const uint8_t* descset, size_t descset_len,
                       const char* yaml, size_t yaml_len,
                       uint8_t** out, size_t* out_len) {
    clear_out(out, out_len);

    if (!descset || descset_len == 0) {
        return dup_cstr("descriptor set is empty or missing");
    }
    if (!yaml) {
        return dup_cstr("yaml input is required");
    }

    try {
        const DescriptorBundle bundle = DescriptorBundle::from_bytes(descset, descset_len);
        const SpecSource       spec   = parse_yaml(std::string(yaml, yaml_len));
        const CompileResult    result = compile(spec, bundle);

        if (!result.error.empty()) {
            return dup_cstr(result.error);
        }
        if (result.bytes.empty()) {
            return dup_cstr("compile produced empty output");
        }

        uint8_t* bytes = static_cast<uint8_t*>(std::malloc(result.bytes.size()));
        if (!bytes) {
            return dup_cstr("out of memory");
        }
        std::memcpy(bytes, result.bytes.data(), result.bytes.size());
        if (out) *out = bytes;
        if (out_len) *out_len = result.bytes.size();
        return nullptr;
    } catch (const CompileError& e) {
        return error_from_exception(e);
    } catch (const std::exception& e) {
        return dup_cstr(e.what());
    } catch (...) {
        return dup_cstr("unknown error during compile");
    }
}

const char* pa_decompile(const uint8_t* descset, size_t descset_len,
                         const uint8_t* spec, size_t spec_len,
                         char** out, size_t* out_len) {
    clear_out(out, out_len);

    if (!descset || descset_len == 0) {
        return dup_cstr("descriptor set is empty or missing");
    }
    if (!spec || spec_len == 0) {
        return dup_cstr("spec bytes are empty or missing");
    }

    try {
        const DescriptorBundle bundle = DescriptorBundle::from_bytes(descset, descset_len);
        const DecompileResult  result = decompile(spec, spec_len, bundle);

        if (!result.error.empty()) {
            return dup_cstr(result.error);
        }
        if (result.yaml.empty()) {
            return dup_cstr("decompile produced empty output");
        }

        char* text = static_cast<char*>(std::malloc(result.yaml.size() + 1));
        if (!text) {
            return dup_cstr("out of memory");
        }
        std::memcpy(text, result.yaml.data(), result.yaml.size());
        text[result.yaml.size()] = '\0';
        if (out) *out = text;
        if (out_len) *out_len = result.yaml.size();
        return nullptr;
    } catch (const CompileError& e) {
        return error_from_exception(e);
    } catch (const std::exception& e) {
        return dup_cstr(e.what());
    } catch (...) {
        return dup_cstr("unknown error during decompile");
    }
}

void pa_free_output(void* ptr) {
    std::free(ptr);
}
