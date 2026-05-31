# Emscripten build for pa_compiler WASM module (implemented in /green).
cmake_minimum_required(VERSION 3.16)
project(pa_compiler_wasm CXX C)

if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "wasm/ must be configured with emcmake (Emscripten toolchain)")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(nanopb STATIC
  ../lib/proto_automations/third_party/nanopb/pb_common.c
  ../lib/proto_automations/third_party/nanopb/pb_decode.c
  ../lib/proto_automations/third_party/nanopb/pb_encode.c
)
target_include_directories(nanopb PUBLIC ../lib/proto_automations/third_party/nanopb)
target_compile_definitions(nanopb PUBLIC PB_FIELD_32BIT PB_ENABLE_MALLOC)

add_library(pa_compiler_spec STATIC
  ../lib/proto_automations/generated/automation_spec.pb.c
)
target_include_directories(pa_compiler_spec PUBLIC ../lib/proto_automations/generated)
target_link_libraries(pa_compiler_spec PUBLIC nanopb)
target_compile_definitions(pa_compiler_spec PUBLIC PB_FIELD_32BIT PB_ENABLE_MALLOC)

add_library(rapidyaml STATIC
  ../lib/proto_automations/third_party/rapidyaml/ryml_all.cpp
)
target_include_directories(rapidyaml PUBLIC ../lib/proto_automations/third_party/rapidyaml)
target_compile_definitions(rapidyaml PUBLIC RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS)
target_compile_options(rapidyaml PRIVATE -w)

add_library(pa_compiler_core STATIC
  ../lib/proto_automations/compiler/src/descriptor_bundle.cpp
  ../lib/proto_automations/compiler/src/yaml_io.cpp
  ../lib/proto_automations/compiler/src/compile.cpp
  ../lib/proto_automations/compiler/src/decompile.cpp
)
target_include_directories(pa_compiler_core PUBLIC
  ../lib/proto_automations/compiler/include
)
target_link_libraries(pa_compiler_core PUBLIC pa_compiler_spec rapidyaml)

add_executable(pa_compiler_wasm
  src/pa_wasm.cpp
)
target_include_directories(pa_compiler_wasm PRIVATE include)
target_link_libraries(pa_compiler_wasm PRIVATE pa_compiler_core)

set(PA_WASM_DIST "${CMAKE_CURRENT_SOURCE_DIR}/dist")
file(MAKE_DIRECTORY "${PA_WASM_DIST}")

set_target_properties(pa_compiler_wasm PROPERTIES
  OUTPUT_NAME "pa_compiler"
  RUNTIME_OUTPUT_DIRECTORY "${PA_WASM_DIST}"
  LINK_FLAGS "\
    -fexceptions \
    -s MODULARIZE=1 \
    -s EXPORT_NAME=createPaCompilerModule \
    -s DISABLE_EXCEPTION_CATCHING=0 \
    -s EXPORTED_FUNCTIONS=['_pa_compile','_pa_decompile','_pa_free_output','_malloc','_free'] \
    -s EXPORTED_RUNTIME_METHODS=['ccall','cwrap','UTF8ToString','lengthBytesUTF8','stringToUTF8'] \
    -s ALLOW_MEMORY_GROWTH=1 \
    -s FORCE_FILESYSTEM=0 \
  "
)
target_compile_options(pa_compiler_wasm PRIVATE -fexceptions)
target_compile_options(pa_compiler_core PRIVATE -fexceptions)
target_compile_options(rapidyaml PRIVATE -fexceptions)
