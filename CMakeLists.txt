cmake_minimum_required(VERSION 3.20)
project(NebulaScope LANGUAGES CXX)

# ---- project-wide settings -------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)            # for Q_OBJECT classes (StretchModel, widgets)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
if(MSVC)
    # MSVC's <cmath> hides M_PI behind _USE_MATH_DEFINES.
    add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
endif()

# ---- dependencies ----------------------------------------------------------
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Concurrent Network)
# Translations (optional): lupdate/lrelease live in Qt's tools package. When
# absent we still build — just English-only — so a bare Qt runtime suffices.
find_package(Qt6 QUIET COMPONENTS LinguistTools)

# FITS: CFITSIO (C lib) + CCfits (C++ wrapper).
# Resolve CFITSIO to actual link items in ${CFITSIO_LINK_LIBS} (+ include dirs in
# ${CFITSIO_INC_DIRS}). Prefer pkg-config FULL PATHS (so no -L search dir is
# needed), then a vcpkg/CMake config package, then a manual find_library. This
# works on Linux, macOS/Homebrew, and MSVC/vcpkg alike.
find_package(PkgConfig QUIET)
set(CFITSIO_LINK_LIBS "")
set(CFITSIO_INC_DIRS "")
if(PkgConfig_FOUND)
    pkg_check_modules(PC_CFITSIO QUIET cfitsio)
    if(PC_CFITSIO_FOUND)
        if(PC_CFITSIO_LINK_LIBRARIES)
            set(CFITSIO_LINK_LIBS ${PC_CFITSIO_LINK_LIBRARIES})    # absolute paths
        else()
            set(CFITSIO_LINK_LIBS ${PC_CFITSIO_LIBRARIES})         # bare names ...
            link_directories(${PC_CFITSIO_LIBRARY_DIRS})           # ... + their dir
        endif()
        set(CFITSIO_INC_DIRS ${PC_CFITSIO_INCLUDE_DIRS})
    endif()
endif()
if(NOT CFITSIO_LINK_LIBS)
    find_package(CFITSIO CONFIG QUIET)                             # vcpkg config
    if(TARGET CFITSIO::CFITSIO)
        set(CFITSIO_LINK_LIBS CFITSIO::CFITSIO)
    elseif(TARGET cfitsio)
        set(CFITSIO_LINK_LIBS cfitsio)
    endif()
endif()
if(NOT CFITSIO_LINK_LIBS)
    find_path(CFITSIO_INCLUDE_DIR NAMES fitsio.h PATH_SUFFIXES cfitsio
        HINTS /opt/homebrew/include /usr/local/include)
    find_library(CFITSIO_LIB NAMES cfitsio libcfitsio
        HINTS /opt/homebrew/lib /usr/local/lib)
    if(NOT CFITSIO_INCLUDE_DIR OR NOT CFITSIO_LIB)
        message(FATAL_ERROR "CFITSIO not found. Install it (brew/apt/vcpkg) or pass "
                            "-DCFITSIO_INCLUDE_DIR=... -DCFITSIO_LIB=...")
    endif()
    set(CFITSIO_LINK_LIBS ${CFITSIO_LIB})
    set(CFITSIO_INC_DIRS ${CFITSIO_INCLUDE_DIR})
endif()
if(NOT CFITSIO_LINK_LIBS)
    message(FATAL_ERROR "CFITSIO could not be resolved to a link library.")
endif()
message(STATUS "CFITSIO link: ${CFITSIO_LINK_LIBS}")

find_path(CCFITS_INCLUDE_DIR NAMES CCfits/CCfits)
find_library(CCFITS_LIB NAMES CCfits)
if(NOT CCFITS_INCLUDE_DIR OR NOT CCFITS_LIB)
    message(FATAL_ERROR "CCfits not found. macOS: brew install ccfits cfitsio (configure "
                        "with -DCMAKE_PREFIX_PATH=/opt/homebrew). Linux: apt install libccfits-dev. "
                        "Windows: build CCfits, or pass -DCCFITS_INCLUDE_DIR=... -DCCFITS_LIB=...")
endif()

# XISF: libXISF ships no CMake package config, so locate it directly. Works for
# a shared lib (.dylib/.so/.dll) or a static .a/.lib. Override if it landed
# somewhere unusual:
#   -DXISF_INCLUDE_DIR=/path/include  -DXISF_LIB=/path/to/XISF{.dylib,.so,.lib}
find_path(XISF_INCLUDE_DIR NAMES libxisf.h
    HINTS /opt/homebrew/include /usr/local/include)
find_library(XISF_LIB NAMES XISF xisf libXISF
    HINTS /opt/homebrew/lib /usr/local/lib)
if(NOT XISF_INCLUDE_DIR OR NOT XISF_LIB)
    message(FATAL_ERROR "libXISF not found. Build it from "
                        "https://gitea.nouspiro.space/nou/libXISF into your prefix, "
                        "or pass -DXISF_INCLUDE_DIR=... and -DXISF_LIB=...")
endif()
message(STATUS "libXISF: ${XISF_LIB}  (headers: ${XISF_INCLUDE_DIR})")

# PixInsight 1.9.6 writes compressed XISF blocks as subblocks, some of them
# stored uncompressed (XISF specification, Revision 2). libXISF reads those
# from 0.2.18 on; an older one fails with "ZSTD decompression failed". The
# library header carries no version, so read it from the pkg-config file
# installed next to the library, when there is one.
set(XISF_MIN_VERSION 0.2.18)
get_filename_component(_xisf_libdir "${XISF_LIB}" DIRECTORY)
if(EXISTS "${_xisf_libdir}/pkgconfig/libxisf.pc")
    file(STRINGS "${_xisf_libdir}/pkgconfig/libxisf.pc" _xisf_ver_line REGEX "^Version:")
    string(REGEX REPLACE "^Version:[ \t]*" "" XISF_VERSION "${_xisf_ver_line}")
    if(XISF_VERSION AND XISF_VERSION VERSION_LESS XISF_MIN_VERSION)
        message(WARNING "libXISF ${XISF_VERSION} is older than ${XISF_MIN_VERSION}: "
                        "XISF files written by PixInsight 1.9.6 and later will not open, "
                        "and the io test will fail. Update libXISF from "
                        "https://gitea.nouspiro.space/nou/libXISF")
    else()
        message(STATUS "libXISF version: ${XISF_VERSION}")
    endif()
endif()

# If libXISF was built STATIC, its compression deps aren't pulled in
# transitively. Uncomment any the linker reports as undefined symbols and add
# them to astro_core in src/CMakeLists.txt:
# find_library(ZLIB_LIB z)
# find_library(LZ4_LIB lz4)
# find_library(PUGIXML_LIB pugixml)

include(CTest)                      # defines BUILD_TESTING (default ON)
add_subdirectory(src)

# ---- Linux install + .deb packaging (cpack -G DEB) --------------------------
if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    install(TARGETS nebulascope RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    # Bundle libXISF (not packaged by Debian/Ubuntu) as a private library.
    get_filename_component(XISF_LIB_REAL "${XISF_LIB}" REALPATH)
    file(GLOB XISF_LIB_FILES "${XISF_LIB_REAL}" "${XISF_LIB}*")
    install(FILES ${XISF_LIB_FILES} DESTINATION ${CMAKE_INSTALL_LIBDIR}/nebulascope)
    set_target_properties(nebulascope PROPERTIES
        INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}/nebulascope")
    install(FILES packaging/nebulascope.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    foreach(_sz 16 32 128 256 512)
        install(FILES icon/NebulaScope.iconset/icon_${_sz}x${_sz}.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${_sz}x${_sz}/apps
                RENAME nebulascope.png)
    endforeach()
    install(FILES icon/NebulaScope.iconset/icon_32x32-2x.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/64x64/apps
            RENAME nebulascope.png)
    install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/nebulascope)

    set(CPACK_GENERATOR DEB)
    set(CPACK_PACKAGE_NAME "nebulascope")
    set(CPACK_PACKAGE_VERSION "0.98.1")           # keep in step with src/app/AppInfo.h
    set(CPACK_PACKAGE_CONTACT "Hugues Talbot")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
        "Astronomical image inspector (FITS/XISF) with precise histogram control")
    set(CPACK_DEBIAN_PACKAGE_SECTION "science")
    # Let dpkg-shlibdeps compute Qt/cfitsio/ccfits dependencies for the exact
    # distro release this .deb is built on (avoids the libcfitsio10-vs-t64 mess).
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    include(CPack)
endif()
