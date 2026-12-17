# WASM build of the core (web-engine.md). Only configured with the Emscripten toolchain.
add_executable(wtcore_wasm bindings/bindings.cpp)
target_link_libraries(wtcore_wasm PRIVATE wtcore)
wt_set_warnings(wtcore_wasm)
set_target_properties(wtcore_wasm PROPERTIES OUTPUT_NAME wtcore SUFFIX ".js")
target_link_options(wtcore_wasm PRIVATE
    -lembind
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    -sEXPORT_NAME=createWtModule
    -sENVIRONMENT=web,worker,node
    -sALLOW_MEMORY_GROWTH=1
    -sSINGLE_FILE=1)
# C++ exceptions are not caught in WASM (they abort). The TS layer validates inputs before calling.
