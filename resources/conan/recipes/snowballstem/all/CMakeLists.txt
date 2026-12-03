cmake_minimum_required(VERSION 3.20)
project(snowballstem LANGUAGES C)

include(GNUInstallDirs)

if(NOT CMAKE_C_STANDARD)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_STANDARD_REQUIRED ON)
endif()

# Sources of the upstream libstemmer_c release tarball. It ships the
# generated stemmers (src_c/), modules.h and libstemmer.c, plus mkinc.mak
# which lists all sources that make up libstemmer.
set(SNOWBALL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/src")

file(READ "${SNOWBALL_ROOT}/mkinc.mak" SNOWBALL_MKINC)
string(REGEX MATCHALL "[A-Za-z0-9_./-]+\\.c" SNOWBALL_SOURCES "${SNOWBALL_MKINC}")
list(TRANSFORM SNOWBALL_SOURCES PREPEND "${SNOWBALL_ROOT}/")

if(NOT SNOWBALL_SOURCES)
    message(FATAL_ERROR "No sources found in ${SNOWBALL_ROOT}/mkinc.mak")
endif()
foreach(source IN LISTS SNOWBALL_SOURCES)
    if(NOT EXISTS "${source}")
        message(FATAL_ERROR "Source listed in mkinc.mak not found: ${source}")
    endif()
endforeach()

add_library(stemmer ${SNOWBALL_SOURCES})

target_include_directories(stemmer PRIVATE
    "${SNOWBALL_ROOT}/include"
    "${SNOWBALL_ROOT}/runtime"
    "${SNOWBALL_ROOT}/libstemmer")

set_target_properties(stemmer PROPERTIES
    OUTPUT_NAME stemmer
    WINDOWS_EXPORT_ALL_SYMBOLS ON)

if(MSVC)
    target_compile_definitions(stemmer PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

install(TARGETS stemmer
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES "${SNOWBALL_ROOT}/include/libstemmer.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
