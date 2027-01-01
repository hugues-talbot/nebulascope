# Targets for NebulaScope. Project setup + dependency discovery live in the
# top-level CMakeLists.txt; the variables it defines are visible here.

# ---- core + io + render (no widgets) --------------------------------------
add_library(astro_core STATIC
    core/Convert.cpp
    core/ImageStats.cpp
    core/Stretch.cpp
    core/SexCatalog.cpp
    core/Ds9Regions.cpp
    core/Preferences.cpp
    core/Colormap.cpp
    core/Debayer.cpp
    core/ColorTransport.cpp
    core/PsfMeasure.cpp
    core/Deconvolve.cpp
    core/StarRemove.cpp
    core/GaiaQuery.cpp
    core/SimbadQuery.cpp
    core/ImageCache.cpp
    core/Transform.cpp
    core/ChannelCombine.cpp
    core/Wcs.cpp
    io/ImageReader.cpp
    io/FitsReader.cpp
    io/XisfReader.cpp
    io/QtImageReader.cpp
    io/ImageWriter.cpp
    io/FitsWriter.cpp
    io/XisfWriter.cpp
    io/TiffWriter.cpp
    render/StretchModel.cpp
    render/DisplayRenderer.cpp
)
target_include_directories(astro_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}            # so #include "core/..." / "io/..." resolve
    ${CFITSIO_INC_DIRS}
    ${CCFITS_INCLUDE_DIR}
    ${XISF_INCLUDE_DIR}
)
target_link_libraries(astro_core PUBLIC
    Qt6::Core Qt6::Gui Qt6::Network
    ${CCFITS_LIB} ${CFITSIO_LINK_LIBS}
    ${XISF_LIB}
    # ${ZLIB_LIB} ${LZ4_LIB} ${PUGIXML_LIB}   # if libXISF is static
)

# ---- application (widgets + ui) -------------------------------------------
set(CMAKE_AUTORCC ON)

# Platform executable icons (macOS .icns via ./icon/make_icns.sh, Windows .ico via app.rc).
# If absent we still build (just without a custom icon).
set(APP_ICON_MACOS ${CMAKE_SOURCE_DIR}/icon/NebulaScope.icns)
set(APP_ICON_WIN   ${CMAKE_SOURCE_DIR}/icon/NebulaScope.ico)
set(APP_ICON_SOURCES "")
if(APPLE AND EXISTS ${APP_ICON_MACOS})
    set(APP_ICON_SOURCES ${APP_ICON_MACOS})
elseif(WIN32 AND EXISTS ${APP_ICON_WIN})
    set(APP_ICON_SOURCES app/app.rc)
endif()

add_executable(nebulascope
    app/main.cpp
    app/BuildInfo.cpp
    app/app.qrc
    ui/ImageView.cpp
    ui/HistogramView.cpp
    ui/HistogramPanel.cpp
    ui/ColorBar.cpp
    ui/InfoPanel.cpp
    ui/AnnotationLayer.cpp
    ui/CombineDialog.cpp
    ui/StarCombineDialog.cpp
    ui/MainWindow.cpp
    ui/RotateDialog.cpp
    ui/ViewGrid.cpp
    ui/ScriptRunner.cpp
    ui/PreferencesDialog.cpp
    ${APP_ICON_SOURCES}
)

if(APPLE)
    # Window colour-space tagging (sRGB contents on wide-gamut panels) and
    # the native save panel with accessory-view options.
    enable_language(OBJCXX)
    target_sources(nebulascope PRIVATE app/MacWindowColor.mm app/MacSavePanel.mm)
    target_link_libraries(nebulascope PRIVATE "-framework AppKit")
    # Build NebulaScope.app with a proper Info.plist (+ dock icon if present).
    if(EXISTS ${APP_ICON_MACOS})
        set_source_files_properties(${APP_ICON_MACOS} PROPERTIES
            MACOSX_PACKAGE_LOCATION "Resources")
        set_target_properties(nebulascope PROPERTIES
            MACOSX_BUNDLE_ICON_FILE "NebulaScope.icns")
    endif()
    set_target_properties(nebulascope PROPERTIES
        MACOSX_BUNDLE TRUE
        OUTPUT_NAME "NebulaScope"
        MACOSX_BUNDLE_EXECUTABLE_NAME "NebulaScope"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/app/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "NebulaScope"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.nebulascope.app"
        MACOSX_BUNDLE_BUNDLE_VERSION "1.0"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0")
endif()

target_link_libraries(nebulascope PRIVATE
    astro_core
    Qt6::Widgets
    Qt6::Concurrent
    Qt6::Network
)

# Build provenance: regenerate GitVersion.h on every build (write-if-changed,
# so only BuildInfo.cpp ever recompiles, and only when the commit changes).
add_custom_target(nsgitversion
    COMMAND ${CMAKE_COMMAND}
        -DOUT=${CMAKE_BINARY_DIR}/generated/GitVersion.h
        -DSRC_DIR=${CMAKE_SOURCE_DIR}
        -P ${CMAKE_SOURCE_DIR}/cmake/GitVersion.cmake
    BYPRODUCTS ${CMAKE_BINARY_DIR}/generated/GitVersion.h
    COMMENT "Refreshing git build id")
add_dependencies(nebulascope nsgitversion)
target_include_directories(nebulascope PRIVATE ${CMAKE_BINARY_DIR}/generated)

# ---- translations -----------------------------------------------------------
# .ts sources live in src/i18n/ (versioned; refresh with the update_translations
# target after adding tr() strings). lrelease compiles them into .qm files that
# are embedded under :/i18n and loaded in main.cpp. English is the source
# language, so only non-English catalogs exist here.
if(Qt6LinguistTools_FOUND)
    qt_add_translations(nebulascope
        TS_FILES ${CMAKE_CURRENT_SOURCE_DIR}/i18n/nebulascope_fr.ts
                 ${CMAKE_CURRENT_SOURCE_DIR}/i18n/nebulascope_it.ts
        RESOURCE_PREFIX "/i18n"
        LUPDATE_OPTIONS -no-obsolete
    )
else()
    message(STATUS "Qt6 LinguistTools not found - building without translations")
endif()

# ---- tests (ctest) ----------------------------------------------------------
# Framework-free unit tests for the core math and IO round-trips.
# Run with:  ctest --test-dir build --output-on-failure
if(BUILD_TESTING)
    foreach(t core io wcs catalog combine colormap debayer psf deconv starremove gaia simbad ds9reg)
        add_executable(test_${t} ${CMAKE_SOURCE_DIR}/tests/test_${t}.cpp)
        target_include_directories(test_${t} PRIVATE ${CMAKE_SOURCE_DIR}/tests)
        target_compile_definitions(test_${t} PRIVATE
            NS_TESTDATA_DIR="${CMAKE_SOURCE_DIR}/tests/testdata")
        target_link_libraries(test_${t} PRIVATE astro_core)
        add_test(NAME ${t} COMMAND test_${t})
    endforeach()

    # The annotation layer and the drawing tools of the view, without the
    # rest of the application: where an annotation is drawn in the scene and
    # what a mouse pick reports (the half pixel between pixel coordinates and
    # Qt's scene coordinates). Widgets, so it runs on the offscreen platform.
    add_executable(test_annotations
        ${CMAKE_SOURCE_DIR}/tests/test_annotations.cpp
        ui/AnnotationLayer.cpp
        ui/ImageView.cpp)
    target_include_directories(test_annotations PRIVATE ${CMAKE_SOURCE_DIR}/tests)
    target_link_libraries(test_annotations PRIVATE astro_core Qt6::Widgets)
    add_test(NAME annotations COMMAND test_annotations)
    set_tests_properties(annotations PROPERTIES
                         ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                         TIMEOUT 60)

    # End-to-end smoke test: the real app runs tests/smoke.nsc headless.
    # cwd = repo root (the script opens tests/testdata/… and writes its
    # smoke_* outputs there, gitignored); exit code = script failure count.
    add_test(NAME smoke
             COMMAND $<TARGET_FILE:nebulascope> --run ${CMAKE_SOURCE_DIR}/tests/smoke.nsc
             WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    set_tests_properties(smoke PROPERTIES
                         ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                         TIMEOUT 300)

    # A scripted run must leave the user's settings alone (main.cpp gives it
    # a private settings directory). HOME decides where Qt puts them on Unix
    # only, so the check would pass vacuously elsewhere.
    if(UNIX)
        add_test(NAME settings_isolation
                 COMMAND ${CMAKE_COMMAND}
                         -DAPP=$<TARGET_FILE:nebulascope>
                         -DSRC=${CMAKE_SOURCE_DIR}
                         -DWORK=${CMAKE_BINARY_DIR}/settings_isolation
                         -P ${CMAKE_SOURCE_DIR}/tests/settings_isolation.cmake)
        set_tests_properties(settings_isolation PROPERTIES TIMEOUT 120)
    endif()

    # Sidecar conformance: the display block rendered by NebulaScope and by
    # the standalone reference (tools/render_sidecar.py, no NebulaScope code)
    # must agree pixel-for-pixel. Needs python3 + numpy; skipped otherwise.
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        # Every catalog in src/i18n translates every string, with the same
        # placeholders as the English source (a missing %1 loses a value).
        add_test(NAME translations_complete
                 COMMAND ${Python3_EXECUTABLE}
                         ${CMAKE_SOURCE_DIR}/tests/check_translations.py
                         ${CMAKE_SOURCE_DIR}/src/i18n)
        execute_process(COMMAND ${Python3_EXECUTABLE} -c "import numpy"
                        RESULT_VARIABLE _np_rc OUTPUT_QUIET ERROR_QUIET)
        if(_np_rc EQUAL 0)
            add_test(NAME sidecar_conformance
                     COMMAND ${Python3_EXECUTABLE}
                             ${CMAKE_SOURCE_DIR}/tests/conformance/check_sidecar.py
                             $<TARGET_FILE:nebulascope>
                     WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
            set_tests_properties(sidecar_conformance PROPERTIES TIMEOUT 300)
        else()
            message(STATUS "numpy not found - sidecar conformance test disabled")
        endif()
    endif()
endif()
