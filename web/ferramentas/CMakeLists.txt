# Compila só as ferramentas usadas durante o build (lemon, re2c e zipdir) para
# a máquina que compila. O build web importa o resultado com IMPORT_EXECUTABLES.
cmake_minimum_required( VERSION 3.16 )
project( RazeFerramentas C CXX )

set( RAIZ ${CMAKE_CURRENT_SOURCE_DIR}/../.. )
set( BZIP2_INCLUDE_DIR ${RAIZ}/libraries/bzip2 )
set( BZIP2_LIBRARIES bz2 )
set( LZMA_INCLUDE_DIR ${RAIZ}/libraries/lzma/C )

macro( make_release_only )
endmacro()
macro( use_fast_math )
endmacro()

add_subdirectory( ${RAIZ}/libraries/bzip2 bzip2 )
add_subdirectory( ${RAIZ}/libraries/lzma lzma )
add_subdirectory( ${RAIZ}/libraries/miniz miniz )
add_subdirectory( ${RAIZ}/tools tools )
export( TARGETS ${CROSS_EXPORTS} FILE ${CMAKE_BINARY_DIR}/ImportExecutables.cmake )
