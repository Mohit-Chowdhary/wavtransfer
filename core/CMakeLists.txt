# One static library per module so the dependency rules in docs/specs/architecture.md section 3
# are enforced by the linker, and each module can be built/tested on its own:
#   wt_codec  <- wt_framing
#   wt_phy    (kissfft)
#   wtcore    = api.cpp + wt_framing + wt_phy     (the only thing consumers link)
# Sources are globbed per module directory: add files freely inside your module's folder.

set(WT_CORE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/src)

function(wt_add_module name)
    file(GLOB_RECURSE srcs CONFIGURE_DEPENDS ${WT_CORE_SRC}/${name}/*.cpp)
    add_library(wt_${name} STATIC ${srcs})
    target_include_directories(wt_${name}
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
        PUBLIC ${WT_CORE_SRC}) # modules include each other as "codec/codec.hpp"
    wt_set_warnings(wt_${name})
endfunction()

wt_add_module(codec)
wt_add_module(framing)
target_link_libraries(wt_framing PUBLIC wt_codec)
wt_add_module(phy)
target_link_libraries(wt_phy PRIVATE kissfft)

add_library(wtcore STATIC src/api.cpp)
target_include_directories(wtcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include PRIVATE ${WT_CORE_SRC})
target_link_libraries(wtcore PRIVATE wt_framing wt_phy)
wt_set_warnings(wtcore)
