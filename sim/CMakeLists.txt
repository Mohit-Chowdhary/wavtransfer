add_library(wtsim STATIC src/channel.cpp)
target_include_directories(wtsim PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
wt_set_warnings(wtsim)

if(NOT EMSCRIPTEN)
    add_executable(wt-bench bench/main.cpp)
    target_link_libraries(wt-bench PRIVATE wtcore wtsim)
    wt_set_warnings(wt-bench)
endif()
