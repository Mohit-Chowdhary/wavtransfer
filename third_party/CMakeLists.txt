# Vendored third-party code. Never edited; never gets our warning flags.

add_library(kissfft STATIC kissfft/kiss_fft.c)
target_include_directories(kissfft SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/kissfft)

add_library(doctest INTERFACE)
target_include_directories(doctest SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/doctest)
