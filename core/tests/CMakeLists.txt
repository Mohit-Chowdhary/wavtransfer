# One doctest executable per area, so modules can be tested independently:
#   ctest -R codec   |  cmake --build --preset dev --target wt-tests-codec
# Each test dir is globbed: drop test_*.cpp files into the right folder.

set(WT_TEST_MAIN ${CMAKE_CURRENT_SOURCE_DIR}/test_main.cpp)

# wt_add_test_dir(<name> <dir> <libs...>)
function(wt_add_test_dir name dir)
    file(GLOB srcs CONFIGURE_DEPENDS ${dir}/*.cpp)
    add_executable(wt-tests-${name} ${WT_TEST_MAIN} ${srcs})
    target_include_directories(wt-tests-${name} PRIVATE ${PROJECT_SOURCE_DIR}/core/src)
    target_link_libraries(wt-tests-${name} PRIVATE doctest ${ARGN})
    wt_set_warnings(wt-tests-${name})
    add_test(NAME ${name} COMMAND wt-tests-${name})
endfunction()

wt_add_test_dir(base    ${CMAKE_CURRENT_SOURCE_DIR}/base    wtcore)
wt_add_test_dir(codec   ${CMAKE_CURRENT_SOURCE_DIR}/codec   wt_codec)
wt_add_test_dir(framing ${CMAKE_CURRENT_SOURCE_DIR}/framing wt_framing)
wt_add_test_dir(phy     ${CMAKE_CURRENT_SOURCE_DIR}/phy     wt_phy)
wt_add_test_dir(e2e     ${CMAKE_CURRENT_SOURCE_DIR}/e2e     wtcore wtsim)
wt_add_test_dir(robust  ${CMAKE_CURRENT_SOURCE_DIR}/robust  wtcore wtsim wt_framing wt_phy)
wt_add_test_dir(sim     ${PROJECT_SOURCE_DIR}/sim/tests     wtsim)
if(TARGET wtx_lib)
    wt_add_test_dir(cli ${PROJECT_SOURCE_DIR}/cli/tests     wtx_lib)
endif()
if(TARGET wt-tests-cli)
    target_compile_definitions(wt-tests-cli PRIVATE WT_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/core/tests/fixtures")
endif()
