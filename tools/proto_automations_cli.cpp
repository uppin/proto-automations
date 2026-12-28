// proto_automations_compile / proto_automations_decompile: the host CLI around the compiler library.
// PA_CLI_DECOMPILE selects the direction at build time.
#include "proto_automations/compiler/compile.hpp"
#include "proto_automations/compiler/decompile.hpp"
#include "proto_automations/compiler/descriptor_bundle.hpp"
#include "proto_automations/compiler/error.hpp"
#include "proto_automations/compiler/yaml_io.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

using namespace proto_automations::compiler;

#ifdef PA_CLI_DECOMPILE
static const char* kName  = "proto_automations_decompile";
static const char* kUsage = "--descriptor-set <path> [--in <pb>] [--out <yaml>]";
#else
static const char* kName  = "proto_automations_compile";
static const char* kUsage = "--descriptor-set <path> [--in <yaml>] [--out <pb>]";
#endif

static std::string read_all(std::istream& in) {
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static std::string read_input(const std::string& path) {
    if (path.empty()) return read_all(std::cin);
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot read " + path);
    return read_all(f);
}

static void write_output(const std::string& path, const std::string& data) {
    if (path.empty()) {
        std::cout.write(data.data(), static_cast<std::streamsize>(data.size()));
        std::cout.flush();
        return;
    }
    std::ofstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot write " + path);
    f.write(data.data(), static_cast<std::streamsize>(data.size()));
}

static std::string describe(const CompileError& e) {
    std::string msg = e.what();
    if (e.line > 0) {
        msg += " (line " + std::to_string(e.line);
        if (e.column > 0) msg += ", column " + std::to_string(e.column);
        msg += ")";
    }
    return msg;
}

int main(int argc, char** argv) {
    std::string descset_path, in_path, out_path;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        std::string*      dst = arg == "--descriptor-set" ? &descset_path
                              : arg == "--in"             ? &in_path
                              : arg == "--out"            ? &out_path
                                                          : nullptr;
        if (!dst || i + 1 >= argc) {
            std::fprintf(stderr, "usage: %s %s\n", kName, kUsage);
            return 2;
        }
        *dst = argv[++i];
    }
    if (descset_path.empty()) {
        std::fprintf(stderr, "%s: --descriptor-set is required\nusage: %s %s\n", kName, kName, kUsage);
        return 2;
    }

    try {
        const std::string descset = read_input(descset_path);
        const auto        bundle  = DescriptorBundle::from_bytes(
            reinterpret_cast<const uint8_t*>(descset.data()), descset.size());
        const std::string input = read_input(in_path);
#ifdef PA_CLI_DECOMPILE
        const DecompileResult r = decompile(reinterpret_cast<const uint8_t*>(input.data()), input.size(), bundle);
        if (!r.error.empty()) {
            std::fprintf(stderr, "%s: %s\n", kName, r.error.c_str());
            return 1;
        }
        write_output(out_path, r.yaml);
#else
        const CompileResult r = compile(parse_yaml(input), bundle);
        if (!r.error.empty()) {
            std::fprintf(stderr, "%s: %s\n", kName, r.error.c_str());
            return 1;
        }
        write_output(out_path, std::string(r.bytes.begin(), r.bytes.end()));
#endif
    } catch (const CompileError& e) {
        std::fprintf(stderr, "%s: %s\n", kName, describe(e).c_str());
        return 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s: %s\n", kName, e.what());
        return 1;
    }
    return 0;
}
