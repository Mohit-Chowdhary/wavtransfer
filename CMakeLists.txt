cmake_minimum_required(VERSION 3.24)
project(wavtransfer VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(WT_BUILD_TESTS "Build unit and end-to-end tests" ON)
option(WT_BUILD_CLI "Build the wtx command-line tool" ON)
option(WT_BUILD_SIM "Build the channel simulator and wt-bench" ON)
option(WT_WERROR "Treat warnings as errors in our own code" ON)

# Applies the project warning policy to one of OUR targets (never third_party).
function(wt_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
        if(WT_WERROR)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
        if(WT_WERROR)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

# MinGW: link the runtime statically so executables don't pick up a mismatched
# libstdc++/libgcc DLL from PATH (fails with 0xc0000139 otherwise).
if(MINGW)
    add_link_options(-static)
endif()

add_subdirectory(third_party)
add_subdirectory(core)

if(WT_BUILD_SIM OR WT_BUILD_TESTS)
    add_subdirectory(sim)
endif()

if(WT_BUILD_CLI AND NOT EMSCRIPTEN)
    add_subdirectory(cli)
endif()

if(EMSCRIPTEN)
    add_subdirectory(web/engine)
endif()

if(WT_BUILD_TESTS AND NOT EMSCRIPTEN)
    enable_testing()
    add_subdirectory(core/tests)
endif()
