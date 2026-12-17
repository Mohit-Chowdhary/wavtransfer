# Vendored third-party code. Never edited; never gets our warning flags.

add_library(kissfft STATIC kissfft/kiss_fft.c)
target_include_directories(kissfft SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/kissfft)

add_library(doctest INTERFACE)
target_include_directories(doctest SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/doctest)

# miniaudio: audio device I/O for the CLI only (architecture.md rule 4). Backends are loaded at run
# time, so building needs no ALSA/Pulse headers.
add_library(miniaudio STATIC miniaudio/miniaudio.c)
target_include_directories(miniaudio SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/miniaudio)
find_package(Threads REQUIRED)
target_link_libraries(miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX AND NOT APPLE)
    target_link_libraries(miniaudio PUBLIC m)
endif()
