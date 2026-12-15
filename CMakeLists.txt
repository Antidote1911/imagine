cmake_minimum_required(VERSION 3.24)
project(Imagine VERSION 0.7.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(IMAGINE_BUILD_GUI "Construire l'interface Qt 6" ON)
option(IMAGINE_BUILD_TESTS "Construire les tests" ON)
option(IMAGINE_SANITIZE "Compiler avec AddressSanitizer et UndefinedBehaviorSanitizer" OFF)
if(IMAGINE_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
endif()

# ---------------------------------------------------------------- cœur : C++ pur, sans Qt
# Pixels en tuiles, calques, modes de fusion, sélection, pinceau, historique, format de fichier.
find_package(ZLIB REQUIRED) # compression des tuiles du format .imagine
find_package(Threads REQUIRED)
# ---------------------------------------------------------------- WAMR (modules externes WebAssembly)
include(FetchContent)
FetchContent_Declare(wamr
    GIT_REPOSITORY https://github.com/bytecodealliance/wasm-micro-runtime.git
    GIT_TAG        WAMR-2.4.6
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  do-not-build # seules les sources servent : cmake/wamr les construit
)
FetchContent_MakeAvailable(wamr)
set(WAMR_SOURCE ${wamr_SOURCE_DIR})
add_subdirectory(cmake/wamr ${CMAKE_BINARY_DIR}/wamr EXCLUDE_FROM_ALL)

add_library(imagine_core STATIC
    src/core/types.h
    src/core/translate.h src/core/translate.cpp
    src/core/tilebuffer.h src/core/tilebuffer.cpp
    src/core/blend.h      src/core/blend.cpp
    src/core/layer.h
    src/core/mask.h       src/core/mask.cpp
    src/core/selectmodify.h src/core/selectmodify.cpp
    src/core/adjust.h src/core/adjust.cpp
    src/core/document.h   src/core/document.cpp
    src/core/brush.h      src/core/brush.cpp
    src/core/smoothing.h src/core/smoothing.cpp
    src/core/brushpresets.h src/core/brushpresets.cpp
    src/core/symmetry.h src/core/symmetry.cpp
    src/core/liquify.h src/core/liquify.cpp
    src/core/proof.h src/core/proof.cpp
    src/core/lens.h src/core/lens.cpp
    src/core/exif.h src/core/exif.cpp
    src/core/fill.h       src/core/fill.cpp
    src/core/stack.h      src/core/stack.cpp
    src/core/pathexport.h src/core/pathexport.cpp
    src/core/lutexport.h  src/core/lutexport.cpp
    src/core/filllayer.h  src/core/filllayer.cpp
    src/core/effects.h    src/core/effects.cpp
    src/core/stylepresets.h src/core/stylepresets.cpp
    src/core/channels.h src/core/channels.cpp
    src/core/movepixels.h src/core/movepixels.cpp
    src/core/matting.h src/core/matting.cpp
    src/core/applyimage.h src/core/applyimage.cpp
    src/core/colorrange.h src/core/colorrange.cpp
    src/core/filter.h     src/core/filter.cpp
    src/core/filtergallery.h src/core/filtergallery.cpp
    src/core/puppet.h src/core/puppet.cpp
    src/core/perspectivewarp.h src/core/perspectivewarp.cpp
    src/core/json.h       src/core/json.cpp
    src/core/plugin.h     src/core/plugin.cpp
    src/core/filterfactory.h src/core/filterfactory.cpp
    src/core/frame.h src/core/frame.cpp
    src/core/smartobject.h src/core/smartobject.cpp
    src/core/pdfexport.h src/core/pdfexport.cpp
    src/core/layercomps.h src/core/layercomps.cpp
    src/core/textstyles.h src/core/textstyles.cpp
    src/core/actions.h src/core/actions.cpp
    src/core/artboard.h src/core/artboard.cpp
    src/core/retouch.h    src/core/retouch.cpp
    src/core/heal.h       src/core/heal.cpp
    src/core/inpaint.h    src/core/inpaint.cpp
    src/core/histogram.h  src/core/histogram.cpp
    src/core/gradientpresets.h src/core/gradientpresets.cpp src/core/gradientbake.h src/core/gradientbake.cpp
    src/core/pattern.h    src/core/pattern.cpp
    src/core/maxflow.h    src/core/maxflow.cpp
    src/core/quickselect.h src/core/quickselect.cpp
    src/core/magnetic.h src/core/magnetic.cpp
    src/core/arthistory.h src/core/arthistory.cpp
    src/core/selectbrush.h src/core/selectbrush.cpp
    src/core/mixer.h src/core/mixer.cpp
    src/core/perspective.h src/core/perspective.cpp
    src/core/warp.h src/core/warp.cpp
    src/core/scancrop.h src/core/scancrop.cpp
    src/core/seamcarve.h src/core/seamcarve.cpp
    src/core/gif.h src/core/gif.cpp
    src/core/printlayout.h src/core/printlayout.cpp
    src/core/pngtext.h src/core/pngtext.cpp
    src/core/layercss.h src/core/layercss.cpp
    src/core/renderart.h src/core/renderart.cpp
    src/core/path.h src/core/path.cpp src/core/pathtrace.cpp
    src/core/shapes.h src/core/shapes.cpp
    src/core/stroke.h src/core/stroke.cpp
    src/core/shapelibrary.h src/core/shapelibrary.cpp
    src/core/textlayer.h src/core/textlayer.cpp
    src/core/objectselect.h src/core/objectselect.cpp
    src/core/slices.h src/core/slices.cpp
    src/core/align.h src/core/align.cpp
    src/core/guides.h src/core/guides.cpp
    src/core/geometry.h   src/core/geometry.cpp
    src/core/measure.h    src/core/measure.cpp
    src/core/history.h    src/core/history.cpp
    src/core/layermask.h  src/core/layermask.cpp
    src/core/transform.h  src/core/transform.cpp
    src/core/fileformat.h src/core/fileformat.cpp
    src/core/parallel.h
    src/core/pyramid.h    src/core/pyramid.cpp
)
target_include_directories(imagine_core PUBLIC src)
target_link_libraries(imagine_core PRIVATE ZLIB::ZLIB imagine_wamr PUBLIC Threads::Threads)
if(NOT MSVC)
    target_compile_options(imagine_core PRIVATE -Wall -Wextra)
endif()

if(IMAGINE_BUILD_TESTS)
    enable_testing()
    add_executable(core_test tests/core_test.cpp)
    target_link_libraries(core_test PRIVATE imagine_core)
    target_compile_definitions(core_test PRIVATE IMAGINE_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    add_test(NAME core COMMAND core_test)
endif()

if(NOT IMAGINE_BUILD_GUI)
    return()
endif()

# ---------------------------------------------------------------- Qt
set(QT_NO_PRIVATE_MODULE_WARNING ON) # ADS utilise Qt6::GuiPrivate sous Linux
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg OpenGL OpenGLWidgets PrintSupport Network LinguistTools)
if(UNIX AND NOT APPLE)
    # Demandé par ADS sous Linux ; paquet séparé depuis Qt 6.9 (avant, Qt6::GuiPrivate vient avec Qt6::Gui)
    find_package(Qt6 QUIET COMPONENTS GuiPrivate)
endif()
qt_standard_project_setup()

# ---------------------------------------------------------------- Qt Advanced Docking System (LGPL 2.1)
include(FetchContent)
set(QT_VERSION_MAJOR 6)
set(BUILD_STATIC ON CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
FetchContent_Declare(qtads
    GIT_REPOSITORY https://github.com/githubuser0xFFFF/Qt-Advanced-Docking-System.git
    GIT_TAG        v5.1.1
    GIT_SHALLOW    TRUE
    SYSTEM
    EXCLUDE_FROM_ALL
    # Fenêtres flottantes sans parent (fenêtres natives orphelines avec Qt 6.12) : voir le script
    PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch-qtads.cmake
)
FetchContent_MakeAvailable(qtads)
target_compile_options(qtadvanceddocking-qt6 PRIVATE -w)

# ---------------------------------------------------------------- interface (partagée avec les tests)
add_library(imagine_ui STATIC
    src/ui/theme.h        src/ui/theme.cpp
    src/ui/titlebar.h     src/ui/titlebar.cpp
    src/ui/panelicons.h   src/ui/panelicons.cpp
    src/ui/adjustdialogs.h src/ui/adjustdialogs.cpp src/ui/adjusticon.h src/ui/imagepick.h src/ui/imagepick.cpp
    src/ui/filterdialogs.h src/ui/filterdialogs.cpp
    src/ui/pluginpreview.h src/ui/pluginpreview.cpp
    src/ui/renderdialogs.h src/ui/renderdialogs.cpp
    src/ui/liquifydialog.h src/ui/liquifydialog.cpp
    src/ui/lensdialog.h src/ui/lensdialog.cpp
    src/ui/lensbatch.h src/ui/lensbatch.cpp
    src/ui/exportdialog.h src/ui/exportdialog.cpp
    src/ui/printdialog.h src/ui/printdialog.cpp
    src/ui/artboardexport.h src/ui/artboardexport.cpp
    src/ui/layercompspanel.h src/ui/layercompspanel.cpp
    src/ui/actionspanel.h src/ui/actionspanel.cpp
    src/ui/batchdialog.h src/ui/batchdialog.cpp
    src/ui/smartlink.h src/ui/smartobjects.cpp src/ui/smartfilters.cpp
    src/ui/updater.h src/ui/updater.cpp
    src/ui/filtergallery.h src/ui/filtergallery.cpp
    src/ui/textstylespanel.h src/ui/textstylespanel.cpp
    src/ui/fileinfodialog.h src/ui/fileinfodialog.cpp
    src/ui/findreplace.h src/ui/findreplace.cpp
    src/ui/searchdialog.h src/ui/searchdialog.cpp
    src/ui/imageprocessor.h src/ui/imageprocessor.cpp
    src/ui/colorpicker.h src/ui/colorpicker.cpp
    src/ui/contactsheet.h src/ui/contactsheet.cpp
    src/ui/toolbardialog.h src/ui/toolbardialog.cpp
    src/ui/colormenu.h src/ui/colormenu.cpp
    src/ui/documentarea.h src/ui/documentarea.cpp
    src/ui/characterpanel.h src/ui/characterpanel.cpp
    src/ui/paragraphpanel.h src/ui/paragraphpanel.cpp
    src/ui/warptextdialog.h src/ui/warptextdialog.cpp
    src/ui/glyphspanel.h src/ui/glyphspanel.cpp
    src/ui/measurementlogpanel.h src/ui/measurementlogpanel.cpp
    src/ui/propertiespanel.h src/ui/propertiespanel.cpp
    src/ui/analysisdialogs.h src/ui/analysisdialogs.cpp
    src/ui/toolstate.h    src/ui/toolstate.cpp
    src/ui/icons.h        src/ui/icons.cpp
    src/ui/colorwell.h    src/ui/colorwell.cpp
    src/ui/blendcombo.h   src/ui/blendcombo.cpp
    src/ui/toolbox.h      src/ui/toolbox.cpp
    src/ui/optionsbar.h   src/ui/optionsbar.cpp
    src/ui/typetaskbar.h src/ui/typetaskbar.cpp
    src/ui/colorpanel.h   src/ui/colorpanel.cpp
    src/ui/session.h      src/ui/session.cpp
    src/ui/glview.h       src/ui/glview.cpp
    src/ui/imagedialogs.h src/ui/imagedialogs.cpp
    src/ui/preferences.h src/ui/preferences.cpp
    src/ui/i18n.h src/ui/i18n.cpp
    src/ui/shortcutsdialog.h src/ui/shortcutsdialog.cpp
    src/ui/canvaswidget.h src/ui/canvaswidget.cpp
    src/ui/layerspanel.h  src/ui/layerspanel.cpp src/ui/layercolors.h
    src/ui/newdocdialog.h src/ui/newdocdialog.cpp
    src/ui/colorrangedialog.h src/ui/colorrangedialog.cpp
    src/ui/historypanel.h src/ui/historypanel.cpp
    src/ui/brushsettingspanel.h src/ui/brushsettingspanel.cpp
    src/ui/brushespanel.h src/ui/brushespanel.cpp
    src/ui/clonesourcepanel.h src/ui/clonesourcepanel.cpp
    src/ui/toolsettings.h src/ui/toolsettings.cpp
    src/ui/toolpresets.h src/ui/toolpresets.cpp
    src/ui/modifierkeyspanel.h src/ui/modifierkeyspanel.cpp
    src/ui/infopanel.h src/ui/infopanel.cpp
    src/ui/pathspanel.h src/ui/pathspanel.cpp
    src/ui/pathdialogs.h src/ui/pathdialogs.cpp
    src/ui/notespanel.h src/ui/notespanel.cpp
    src/ui/navigatorpanel.h src/ui/navigatorpanel.cpp
    src/ui/histogrampanel.h src/ui/histogrampanel.cpp
    src/ui/gradientpicker.h src/ui/gradientpicker.cpp src/ui/gradienteditor.h src/ui/gradienteditor.cpp
    src/ui/patternpicker.h src/ui/patternpicker.cpp
    src/ui/shapepicker.h src/ui/shapepicker.cpp
    src/ui/textrender.h src/ui/textrender.cpp
    src/ui/canvastext.cpp
    src/ui/canvasslices.cpp
    src/ui/canvasguides.cpp src/ui/canvaspuppet.cpp src/ui/canvasperspective.cpp
    src/ui/slicedialogs.h src/ui/slicedialogs.cpp
    src/ui/guidedialogs.h src/ui/guidedialogs.cpp
    src/ui/layerstyledialog.h src/ui/layerstyledialog.cpp
    src/ui/stylepicker.h src/ui/stylepicker.cpp
    src/ui/channelspanel.h src/ui/channelspanel.cpp
    src/ui/channeldialogs.h src/ui/channeldialogs.cpp
    src/ui/mainwindow.h   src/ui/mainwindow.cpp
)
target_include_directories(imagine_ui PUBLIC src/ui)
target_link_libraries(imagine_ui PUBLIC imagine_core Qt6::Widgets Qt6::Svg Qt6::OpenGL Qt6::OpenGLWidgets Qt6::PrintSupport Qt6::Network ads::qtadvanceddocking-qt6)
# Icônes Lucide (licence ISC, licenses/LICENSE-lucide.txt)
file(GLOB IMAGINE_ICONS CONFIGURE_DEPENDS resources/icons/*.svg)
qt_add_resources(imagine_ui "icons" PREFIX "/icons" BASE resources/icons FILES ${IMAGINE_ICONS})
# Traduction anglaise de l'interface (les sources sont en français) : ressource :/i18n/imagine_en.qm
qt_add_translations(imagine_ui TS_FILES translations/imagine_en.ts RESOURCE_PREFIX "/i18n" LUPDATE_OPTIONS -source-language fr_FR -locations none)
# Icône de l'application (papillon) : tailles tirées de resources/imagine.png
set(IMAGINE_ICON_SIZES 16 32 48 64 128 256 512)
list(TRANSFORM IMAGINE_ICON_SIZES PREPEND resources/app/imagine- OUTPUT_VARIABLE IMAGINE_APP_ICONS)
list(TRANSFORM IMAGINE_APP_ICONS APPEND .png)
qt_add_resources(imagine_ui "appicon" PREFIX "/app" BASE resources/app FILES ${IMAGINE_APP_ICONS})
# Flèches et croix des listes, champs et onglets, en couleur fixe pour les feuilles de style (icônes Lucide)
qt_add_resources(imagine_ui "theme" PREFIX "/theme" BASE resources/theme FILES
    resources/theme/chevron-down.svg resources/theme/chevron-up.svg resources/theme/x.svg resources/theme/x-hover.svg)
if(NOT MSVC)
    target_compile_options(imagine_ui PRIVATE -Wall -Wextra)
endif()

if(WIN32)
    qt_add_executable(imagine WIN32 src/main.cpp resources/imagine.rc) # icône du programme (imagine.ico)
else()
    qt_add_executable(imagine src/main.cpp)
endif()
target_link_libraries(imagine PRIVATE imagine_ui)
target_compile_definitions(imagine PRIVATE IMAGINE_VERSION="${PROJECT_VERSION}")

if(IMAGINE_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(ui_test tests/ui_test.cpp)
    target_link_libraries(ui_test PRIVATE imagine_ui Qt6::Test)
    target_compile_definitions(ui_test PRIVATE IMAGINE_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    add_test(NAME ui COMMAND ui_test)
    set_tests_properties(ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# ---------------------------------------------------------------- installation (Linux)
include(GNUInstallDirs)
set(IMAGINE_APP_ID io.github.antidote1911.Imagine)
install(TARGETS imagine RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
    install(FILES packaging/linux/${IMAGINE_APP_ID}.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/linux/${IMAGINE_APP_ID}.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    install(FILES packaging/linux/${IMAGINE_APP_ID}.mime.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages
            RENAME ${IMAGINE_APP_ID}.xml)
    foreach(size 16 32 48 64 128 256 512)
        install(FILES resources/app/imagine-${size}.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
                RENAME ${IMAGINE_APP_ID}.png)
    endforeach()
    install(FILES LICENSE-MIT LICENSE-APACHE NOTICE licenses/LICENSE-lucide.txt licenses/LICENSE-wamr.txt
            DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/imagine)
endif()
