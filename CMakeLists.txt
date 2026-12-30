cmake_minimum_required(VERSION 3.24)
project(Imagine VERSION 0.49.0 LANGUAGES CXX)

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
    # -O1 : essais plus rapides, piles d'appels encore lisibles
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g -O1)
    add_link_options(-fsanitize=address,undefined)
endif()

# ---------------------------------------------------------------- cœur : C++ pur, sans Qt
# Pixels en tuiles, calques, modes de fusion, sélection, pinceau, historique, format de fichier.
find_package(ZLIB REQUIRED) # compression des tuiles du format .imagine
find_package(JPEG REQUIRED) # JPEG et bandes ou tuiles des TIFF compressés en JPEG
find_package(Threads REQUIRED)
find_path(HEIF_INCLUDE_DIR libheif/heif.h REQUIRED)
find_library(HEIF_LIBRARY NAMES heif libheif REQUIRED)
find_path(OPENJPEG_INCLUDE_DIR openjpeg.h PATH_SUFFIXES openjpeg-2.6 openjpeg-2.5 openjpeg-2.4 REQUIRED)
find_library(OPENJPEG_LIBRARY NAMES openjp2 libopenjp2 REQUIRED)
find_path(JXL_INCLUDE_DIR jxl/decode.h REQUIRED)
find_library(JXL_LIBRARY NAMES jxl libjxl REQUIRED)
find_library(JXL_THREADS_LIBRARY NAMES jxl_threads libjxl_threads REQUIRED)
find_path(LIBRAW_INCLUDE_DIR libraw/libraw.h REQUIRED)
find_library(LIBRAW_LIBRARY NAMES raw_r raw libraw_r libraw REQUIRED)
# ---------------------------------------------------------------- LittleCMS (profils ICC)
# Celle du système à partir de la 2.16 (textes UTF-8), sinon ses sources, construites ici
include(FetchContent)
find_path(LCMS2_INCLUDE lcms2.h)
find_library(LCMS2_LIBRARY NAMES lcms2)
set(LCMS2_VERSION 0)
if(LCMS2_INCLUDE)
    file(STRINGS ${LCMS2_INCLUDE}/lcms2.h LCMS2_VERSION REGEX "define LCMS_VERSION")
    string(REGEX REPLACE ".*LCMS_VERSION[ \t]+([0-9]+).*" "\\1" LCMS2_VERSION "${LCMS2_VERSION}")
endif()
add_library(imagine_lcms INTERFACE)
if(LCMS2_LIBRARY AND LCMS2_VERSION GREATER_EQUAL 2160)
    target_include_directories(imagine_lcms SYSTEM INTERFACE ${LCMS2_INCLUDE})
    target_link_libraries(imagine_lcms INTERFACE ${LCMS2_LIBRARY})
else()
    FetchContent_Declare(lcms
        GIT_REPOSITORY https://github.com/mm2/Little-CMS.git
        GIT_TAG        lcms2.17
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  do-not-build
    )
    FetchContent_MakeAvailable(lcms)
    enable_language(C)
    file(GLOB LCMS_SOURCES ${lcms_SOURCE_DIR}/src/*.c)
    add_library(lcms_static STATIC EXCLUDE_FROM_ALL ${LCMS_SOURCES})
    target_include_directories(lcms_static SYSTEM PUBLIC ${lcms_SOURCE_DIR}/include)
    target_link_libraries(imagine_lcms INTERFACE lcms_static)
endif()
# Profils ICC intégrés (resources/icc) : mis en tableaux C++ à la construction
file(GLOB IMAGINE_ICC CONFIGURE_DEPENDS resources/icc/*.icc)
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/iccdata.cpp
    COMMAND ${CMAKE_COMMAND} -DENTREE=${CMAKE_SOURCE_DIR}/resources/icc -DSORTIE=${CMAKE_BINARY_DIR}/iccdata.cpp
            -P ${CMAKE_SOURCE_DIR}/cmake/embed-icc.cmake
    DEPENDS ${IMAGINE_ICC} cmake/embed-icc.cmake VERBATIM)
# Réponses mesurées de Vibrance (resources/tables), de même
set(IMAGINE_TABLES ${CMAKE_SOURCE_DIR}/resources/tables/vibrance_modern.bin ${CMAKE_SOURCE_DIR}/resources/tables/temperature_tint.bin)
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/vibrancedata.cpp
    COMMAND ${CMAKE_COMMAND} -DENTREE=${CMAKE_SOURCE_DIR}/resources/tables -DSORTIE=${CMAKE_BINARY_DIR}/vibrancedata.cpp
            -P ${CMAKE_SOURCE_DIR}/cmake/embed-tables.cmake
    DEPENDS ${IMAGINE_TABLES} cmake/embed-tables.cmake VERBATIM)

# ---------------------------------------------------------------- WAMR (modules externes WebAssembly)
FetchContent_Declare(wamr
    GIT_REPOSITORY https://github.com/bytecodealliance/wasm-micro-runtime.git
    GIT_TAG        WAMR-2.4.6
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  do-not-build # seules les sources servent : cmake/wamr les construit
)
FetchContent_MakeAvailable(wamr)
set(WAMR_SOURCE ${wamr_SOURCE_DIR})
add_subdirectory(cmake/wamr ${CMAKE_BINARY_DIR}/wamr EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------- PDFium (lecture des PDF)
# Bibliothèque partagée toute faite (construire PDFium demande les outils de Chromium) ; version et empreintes fixées.
option(IMAGINE_PDF "Lire les fichiers PDF (PDFium)" ON)
set(IMAGINE_HAS_PDFIUM OFF)
if(IMAGINE_PDF)
    set(PDFIUM_SYSTEM "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")
    if(PDFIUM_SYSTEM MATCHES "^Linux-(x86_64|AMD64)$")
        set(PDFIUM_PLATFORM linux-x64)
        set(PDFIUM_HASH d9a0530e58ba813240eb699ad47c1c699e4dd6f967941b4a76ca1e9e61f38d89)
    elseif(PDFIUM_SYSTEM MATCHES "^Linux-(aarch64|arm64)$")
        set(PDFIUM_PLATFORM linux-arm64)
        set(PDFIUM_HASH f45c3e58b3d1a478533ac19fd8a508e19c6bb847a98de6b320c0e51b14628971)
    elseif(PDFIUM_SYSTEM MATCHES "^Windows-(x86_64|AMD64)$")
        set(PDFIUM_PLATFORM win-x64)
        set(PDFIUM_HASH 6b24b1d1247e2471ef90042546ec8500bffc3d6948b03c367bc148e87dd45489)
    endif()
    if(PDFIUM_PLATFORM)
        FetchContent_Declare(pdfium
            URL https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F8206/pdfium-${PDFIUM_PLATFORM}.tgz
            URL_HASH SHA256=${PDFIUM_HASH}
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
            SOURCE_SUBDIR do-not-build
        )
        FetchContent_MakeAvailable(pdfium)
        # Chargée à l'exécution, pas liée (voir src/core/pdfimport.cpp) : seuls les en-têtes servent ici
        if(WIN32)
            set(PDFIUM_LIBRARY ${pdfium_SOURCE_DIR}/bin/pdfium.dll)
        else()
            set(PDFIUM_LIBRARY ${pdfium_SOURCE_DIR}/lib/libpdfium.so)
        endif()
        set(IMAGINE_HAS_PDFIUM ON)
    else()
        message(STATUS "PDFium : pas de bibliothèque pour ${PDFIUM_SYSTEM}, la lecture des PDF est absente")
    endif()
endif()

add_library(imagine_core STATIC
    src/core/types.h
    src/core/psd/psd.h src/core/psd/psddata.h src/core/psd/psdmap.h src/core/psd/psdio.h src/core/psd/psdfile.h src/core/psd/descriptor.h
    src/core/psd/psdstyle.h src/core/psd/psdpixels.h src/core/psd/psdplanes.h src/core/psd/psdplanes.cpp src/core/psd/asl.h
    src/core/psd/psdfile.cpp src/core/psd/descriptor.cpp src/core/psd/psdstyle.cpp src/core/psd/psdadjust.cpp
    src/core/psd/psdvector.cpp src/core/psd/psdpixels.cpp src/core/psd/psdimport.cpp src/core/psd/psdexport.cpp
    src/core/psd/psdframe.cpp src/core/psd/psdextra.cpp src/core/psd/enginedata.cpp src/core/psd/psdtext.cpp src/core/psd/psdbasicstyle.h src/core/psd/psdbasicstyle.cpp src/core/psd/psdtextpath.h src/core/psd/psdtextpath.cpp src/core/psd/psdsmart.cpp src/core/psd/psdfilters.cpp src/core/psd/asl.cpp src/core/psd/grd.h src/core/psd/grd.cpp src/core/psd/shc.h src/core/psd/shc.cpp src/core/psd/csh.h src/core/psd/csh.cpp src/core/psd/atn.h src/core/psd/atn.cpp src/core/psd/codepage.h src/core/psd/codepage.cpp src/core/psd/vogk.h src/core/psd/vogk.cpp
    src/core/color.h src/core/color.cpp src/core/iccdata.h ${CMAKE_BINARY_DIR}/iccdata.cpp
    src/core/translate.h src/core/translate.cpp
    src/core/tilebuffer.h src/core/tilebuffer.cpp
    src/core/nativepixels.h src/core/nativepixels.cpp src/core/filestream.h
    src/core/pixelkinds.h
    src/core/paintnative.h src/core/paintnative.cpp
    src/core/readout.h src/core/readout.cpp
    src/core/heiffile.h src/core/heiffile.cpp
    src/core/jp2file.h src/core/jp2file.cpp
    src/core/jxlfile.h src/core/jxlfile.cpp
    src/core/imagefile.h src/core/imagefile.cpp src/core/tifffile.cpp src/core/tifflayers.cpp src/core/tifflayers.h src/core/hdrfile.cpp
    src/core/jpegpixels.h src/core/jpegpixels.cpp
    src/core/blend.h      src/core/blend.cpp src/core/paintnetblend.h
    src/core/blendnative.h src/core/blendnative.cpp
    src/core/layer.h
    src/core/mask.h       src/core/mask.cpp
    src/core/selectmodify.h src/core/selectmodify.cpp
    src/core/selectioncoverage.h
    src/core/adjust.h src/core/adjust.cpp
    src/core/acv.h src/core/acv.cpp
    src/core/adobepresets.h src/core/adobepresets.cpp
    src/core/alv.h src/core/alv.cpp
    src/core/hdt.h src/core/hdt.cpp
    src/core/adjustnative.h src/core/adjustnative.cpp
    src/core/vibrancetables.h src/core/vibrancetables.cpp ${CMAKE_BINARY_DIR}/vibrancedata.cpp
    src/core/clarity.h src/core/clarity.cpp
    src/core/document.h   src/core/document.cpp src/core/textmetadata.h
    src/core/compositenative.cpp
    src/core/brush.h      src/core/brush.cpp
    src/core/responsecurve.h src/core/responsecurve.cpp
    src/core/brushtexture.h src/core/brushtexture.cpp
    src/core/brushtip.h   src/core/brushtip.cpp
    src/core/proceduraltips.h src/core/proceduraltips.cpp
    src/core/brushcursor.h src/core/brushcursor.cpp
    src/core/pencilrim.h
    src/core/smoothing.h src/core/smoothing.cpp
    src/core/brushpresets.h src/core/brushpresets.cpp
    src/core/psd/presetfolders.h src/core/psd/presetfolders.cpp src/core/psd/abr.h src/core/psd/abr.cpp
    src/core/symmetry.h src/core/symmetry.cpp
    src/core/liquify.h src/core/liquify.cpp
    src/core/proof.h src/core/proof.cpp
    src/core/colormanage.h src/core/colormanage.cpp
    src/core/paperimage.h src/core/paperimage.cpp
    src/core/colormode.h src/core/colormode.cpp
    src/core/quantize.h src/core/quantize.cpp
    src/core/numexpr.h src/core/numexpr.cpp
    src/core/lens.h src/core/lens.cpp
    src/core/exif.h src/core/exif.cpp
    src/core/gps.h src/core/gps.cpp
    src/core/xmp.h src/core/xmp.cpp
    src/core/fill.h       src/core/fill.cpp
    src/core/outlinefill.h src/core/outlinefill.cpp
    src/core/stack.h      src/core/stack.cpp
    src/core/pathexport.h src/core/pathexport.cpp
    src/core/lutexport.h  src/core/lutexport.cpp
    src/core/lutfile.h src/core/lutfile.cpp
    src/core/filllayer.h  src/core/filllayer.cpp
    src/core/exactinks.h
    src/core/livegradient.h src/core/livegradient.cpp
    src/core/effects.h    src/core/effects.cpp
    src/core/stylepresets.h src/core/stylepresets.cpp
    src/core/channels.h src/core/channels.cpp
    src/core/movepixels.h src/core/movepixels.cpp
    src/core/matting.h src/core/matting.cpp
    src/core/applyimage.h src/core/applyimage.cpp
    src/core/colorrange.h src/core/colorrange.cpp
    src/core/filter.h     src/core/filter.cpp
    src/core/filterlayer.h src/core/filterlayer.cpp
    src/core/frequency.h  src/core/frequency.cpp
    src/core/filtergallery.h src/core/filtergallery.cpp
    src/core/cutout.h src/core/cutout.cpp
    src/core/puppet.h src/core/puppet.cpp
    src/core/perspectivewarp.h src/core/perspectivewarp.cpp
    src/core/json.h       src/core/json.cpp
    src/core/number.h
    src/core/plugin.h     src/core/plugin.cpp
    src/core/filterfactory.h src/core/filterfactory.cpp
    src/core/frame.h src/core/frame.cpp
    src/core/smartobject.h src/core/smartobject.cpp
    src/core/smartadjustment.h src/core/smartadjustment.cpp
    src/core/smartwarp.h src/core/smartwarp.cpp
    src/core/mockup.h src/core/mockup.cpp
    src/core/displacelink.h src/core/displacelink.cpp src/core/depthlink.h src/core/depthlink.cpp src/core/livelink.h src/core/livelink.cpp
    src/core/dynamicmask.h src/core/dynamicmask.cpp
    src/core/propertylink.h src/core/propertylink.cpp
    src/core/blendcurves.h src/core/blendcurves.cpp
    src/core/pdfexport.h src/core/pdfexport.cpp
    src/core/pdfwriter.h src/core/pdfwriter.cpp src/core/pdfsyntax.h
    src/core/pdfx.h src/core/pdfx.cpp
    src/core/pdfimport.h src/core/pdfimport.cpp
    src/core/layercomps.h src/core/layercomps.cpp
    src/core/textstyles.h src/core/textstyles.cpp
    src/core/actions.h src/core/actions.cpp
    src/core/swatchfile.h src/core/swatchfile.cpp
    src/core/artboard.h src/core/artboard.cpp
    src/core/retouch.h    src/core/retouch.cpp
    src/core/retouchkernels.h src/core/retouchnative.cpp
    src/core/pixelsource.h src/core/pixelsource.cpp
    src/core/heal.h       src/core/heal.cpp
    src/core/inpaint.h    src/core/inpaint.cpp
    src/core/nonlocal.h   src/core/nonlocal.cpp
    src/core/contentfill.h src/core/contentfill.cpp
    src/core/matchfont.h  src/core/matchfont.cpp
    src/core/variables.h  src/core/variables.cpp
    src/core/histogram.h  src/core/histogram.cpp
    src/core/gradientpresets.h src/core/gradientpresets.cpp src/core/gradientbake.h src/core/gradientbake.cpp
    src/core/gradientmask.h src/core/gradientmask.cpp
    src/core/pattern.h    src/core/pattern.cpp
    src/core/scriptedpattern.h    src/core/scriptedpattern.cpp
    src/core/maxflow.h    src/core/maxflow.cpp
    src/core/quickselect.h src/core/quickselect.cpp
    src/core/refineedge.h src/core/refineedge.cpp
    src/core/trap.h src/core/trap.cpp
    src/core/magnetic.h src/core/magnetic.cpp
    src/core/outlinedraft.h src/core/outlinedraft.cpp
    src/core/arthistory.h src/core/arthistory.cpp
    src/core/selectbrush.h src/core/selectbrush.cpp
    src/core/mixer.h src/core/mixer.cpp
    src/core/perspective.h src/core/perspective.cpp
    src/core/projection.h src/core/projection.cpp
    src/core/scaleaxes.h  src/core/scaleaxes.cpp
    src/core/warp.h src/core/warp.cpp
    src/core/cropframe.h src/core/cropframe.cpp
    src/core/scancrop.h src/core/scancrop.cpp
    src/core/silentpath.h src/core/silentpath.cpp
    src/core/panorama.h src/core/panorama.cpp
    src/core/direct.h src/core/direct.cpp
    src/core/focusstack.h src/core/focusstack.cpp
    src/core/autoalign.h src/core/autoalign.cpp
    src/core/seamcarve.h src/core/seamcarve.cpp
    src/core/gif.h src/core/gif.cpp
    src/core/webexport.h src/core/webexport.cpp
    src/core/hdrmerge.h src/core/hdrmerge.cpp
    src/core/wideangle.h src/core/wideangle.cpp
    src/core/vanishing.h src/core/vanishing.cpp
    src/core/cameraraw.h src/core/cameraraw.cpp src/core/rawtone.h src/core/rawtone.cpp src/core/camerasettings.h src/core/camerasettings.cpp src/core/developlayer.h src/core/developlayer.cpp src/core/rawfile.h src/core/rawfile.cpp src/core/dngopcodes.h src/core/dngopcodes.cpp src/core/rawpreview.cpp src/core/cameralook.h src/core/cameralook.cpp
    src/core/rastercodecs.h src/core/rastercodecs.cpp src/core/rastersci.cpp src/core/rasterdds.cpp src/core/rasterdpx.cpp
    src/core/printlayout.h src/core/printlayout.cpp
    src/core/pngtext.h src/core/pngtext.cpp
    src/core/layercss.h src/core/layercss.cpp
    src/core/layersvg.h src/core/layersvg.cpp
    src/core/toolbarpreset.h src/core/toolbarpreset.cpp
    src/core/renderart.h src/core/renderart.cpp
    src/core/path.h src/core/path.cpp src/core/pathoutline.h src/core/pathoutline.cpp src/core/pathcurves.cpp src/core/pathtrace.cpp src/core/pathcorners.h src/core/pathcorners.cpp
    src/core/pathsymmetry.h src/core/pathsymmetry.cpp
    src/core/shapes.h src/core/shapes.cpp src/core/liveshape.h src/core/liveshape.cpp
    src/core/stroke.h src/core/stroke.cpp
    src/core/shapelibrary.h src/core/shapelibrary.cpp
    src/core/textblock.h src/core/textblock.cpp
    src/core/textlayer.h src/core/textlayer.cpp
    src/core/textpath.h src/core/textpath.cpp
    src/core/objectselect.h src/core/objectselect.cpp
    src/core/slices.h src/core/slices.cpp
    src/core/zip.h src/core/zip.cpp
    src/core/xcf.h src/core/xcf.cpp
    src/core/pdn.h src/core/pdn.cpp
    src/core/zstd.h src/core/zstd.cpp
    src/core/affinity.h src/core/affinity.cpp src/core/affinityfile.h src/core/affinityfile.cpp
    src/core/affinitymodel.h src/core/affinitymodel.cpp src/core/affinityshapes.cpp
    src/core/postscript.h src/core/postscript.cpp
    src/core/postscriptvm.h src/core/postscriptvm.cpp src/core/postscriptops.cpp src/core/postscriptsource.cpp
    src/core/postscriptgfx.h src/core/postscriptgfx.cpp src/core/postscriptpaint.cpp
    src/core/postscriptpdf.h src/core/postscriptpdf.cpp
    src/core/postscriptfax.h src/core/postscriptfax.cpp
    src/core/postscriptfont.h src/core/postscriptfont.cpp src/core/postscriptglyph.cpp src/core/postscriptnames.cpp
    src/core/align.h src/core/align.cpp
    src/core/guides.h src/core/guides.cpp
    src/core/geometry.h   src/core/geometry.cpp
    src/core/measure.h    src/core/measure.cpp
    src/core/history.h    src/core/history.cpp
    src/core/storedhistory.h
    src/core/drives.h src/core/drives.cpp
    src/core/tilescratch.h src/core/tilescratch.cpp
    src/core/memory.h     src/core/memory.cpp
    src/core/video.h src/core/video.cpp
    src/core/layermask.h  src/core/layermask.cpp
    src/core/transform.h  src/core/transform.cpp
    src/core/fileformat.h src/core/fileformat.cpp
    src/core/copyfile.h src/core/copyfile.cpp
    src/core/parallel.h src/core/parallel.cpp src/core/eachtile.h
    src/core/pyramid.h    src/core/pyramid.cpp
)
target_include_directories(imagine_core PUBLIC src)
target_include_directories(imagine_core SYSTEM PRIVATE ${LIBRAW_INCLUDE_DIR} ${HEIF_INCLUDE_DIR} ${OPENJPEG_INCLUDE_DIR} ${JXL_INCLUDE_DIR})
target_link_libraries(imagine_core PRIVATE ${LIBRAW_LIBRARY} ${HEIF_LIBRARY} ${OPENJPEG_LIBRARY} ${JXL_LIBRARY} ${JXL_THREADS_LIBRARY} JPEG::JPEG ZLIB::ZLIB imagine_lcms imagine_wamr PUBLIC Threads::Threads)
if(NOT MSVC)
    target_compile_options(imagine_core PRIVATE -Wall -Wextra)
endif()

if(IMAGINE_HAS_PDFIUM)
    include(GNUInstallDirs)
    file(RELATIVE_PATH IMAGINE_LIB_FROM_BIN ${CMAKE_INSTALL_FULL_BINDIR} ${CMAKE_INSTALL_FULL_LIBDIR}/imagine)
    target_compile_definitions(imagine_core PRIVATE IMAGINE_PDFIUM IMAGINE_PDFIUM_DIR="${IMAGINE_LIB_FROM_BIN}")
    target_include_directories(imagine_core SYSTEM PRIVATE ${pdfium_SOURCE_DIR}/include)
    target_link_libraries(imagine_core PRIVATE ${CMAKE_DL_LIBS})
    add_custom_command(TARGET imagine_core POST_BUILD # à côté des programmes
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PDFIUM_LIBRARY} ${CMAKE_BINARY_DIR})
endif()

if(IMAGINE_BUILD_TESTS)
    enable_testing()
    add_executable(core_test tests/core_test.cpp)
    target_link_libraries(core_test PRIVATE imagine_core imagine_lcms)
    if(NOT MSVC) # un fichier très long : optimisé, il demande quatre minutes au compilateur, dix avec IMAGINE_SANITIZE
        target_compile_options(core_test PRIVATE -O0)
    endif()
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
    # Profil ICC de l'écran, demandé à colord (qtbase ; sans lui, « Automatique » reste en sRVB)
    find_package(Qt6 QUIET COMPONENTS DBus)
endif()
qt_standard_project_setup()
find_package(harfbuzz CONFIG QUIET)
if(NOT TARGET harfbuzz::harfbuzz)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(HARFBUZZ REQUIRED IMPORTED_TARGET harfbuzz>=7.0)
    add_library(harfbuzz::harfbuzz ALIAS PkgConfig::HARFBUZZ)
endif()

# ---------------------------------------------------------------- Qt Advanced Docking System (LGPL 2.1)
include(FetchContent)
set(QT_VERSION_MAJOR 6)
set(BUILD_STATIC ON CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
# Relancer aussi les correctifs sur les arbres de compilation où ADS est déjà téléchargé.
set(qtads_patch "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch-qtads.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${qtads_patch}")
file(SHA256 "${qtads_patch}" qtads_patch_hash)
FetchContent_Declare(qtads
    GIT_REPOSITORY https://github.com/githubuser0xFFFF/Qt-Advanced-Docking-System.git
    GIT_TAG        v5.1.1
    GIT_SHALLOW    TRUE
    SYSTEM
    EXCLUDE_FROM_ALL
    PATCH_COMMAND ${CMAKE_COMMAND} -DPATCH_VERSION=${qtads_patch_hash} -P "${qtads_patch}"
)
FetchContent_MakeAvailable(qtads)
target_compile_options(qtadvanceddocking-qt6 PRIVATE -w)

# ---------------------------------------------------------------- interface (partagée avec les tests)
# Le lecteur et le codeur WebP restent disponibles sans le module facultatif qtimageformats.
find_path(WEBP_INCLUDE_DIR webp/decode.h REQUIRED)
find_library(WEBP_LIBRARY NAMES webp libwebp REQUIRED)
find_library(WEBPDEMUX_LIBRARY NAMES webpdemux libwebpdemux REQUIRED)
find_library(WEBPMUX_LIBRARY NAMES webpmux libwebpmux REQUIRED)
qt_add_plugin(imagine_webp STATIC CLASS_NAME ImagineWebpPlugin PLUGIN_TYPE imageformats)
target_sources(imagine_webp PRIVATE src/ui/webpplugin.cpp src/ui/webpformat.h src/ui/webp.json)
target_include_directories(imagine_webp SYSTEM PRIVATE ${WEBP_INCLUDE_DIR})
target_link_libraries(imagine_webp PRIVATE Qt6::Gui imagine_core ${WEBPDEMUX_LIBRARY} ${WEBPMUX_LIBRARY} ${WEBP_LIBRARY})

add_library(imagine_ui STATIC
    src/ui/startfolder.h  src/ui/startfolder.cpp
    src/ui/theme.h        src/ui/theme.cpp
    src/ui/screenfit.h    src/ui/screenfit.cpp
    src/ui/titlebar.h     src/ui/titlebar.cpp
    src/ui/colordialogs.h src/ui/colordialogs.cpp src/ui/colorcommands.cpp
    src/ui/panelicons.h   src/ui/panelicons.cpp src/ui/panelcolumns.cpp src/ui/screenmodes.cpp src/ui/floatingoptions.cpp
    src/ui/curvepresets.h src/ui/curvepresets.cpp
    src/ui/tonalpresetrow.h src/ui/adjustmentpresets.h src/ui/adjustmentpresets.cpp
    src/ui/hdrpresets.h src/ui/hdrpresets.cpp
    src/ui/adjustdialogs.h src/ui/adjustdialogs.cpp src/ui/curveeditor.h src/ui/curveeditor.cpp src/ui/adjusticon.h src/ui/imagepick.h src/ui/imagepick.cpp src/ui/sampletools.h
    src/ui/filterdialogs.h src/ui/filterdialogs.cpp src/ui/blurgallery.cpp src/ui/lightingdialog.cpp
    src/ui/pluginpreview.h src/ui/pluginpreview.cpp src/ui/filterpane.h src/ui/filterpane.cpp src/ui/livepreview.h src/ui/livepreview.cpp
    src/ui/fullwindow.h src/ui/fullwindow.cpp
    src/ui/renderdialogs.h src/ui/renderdialogs.cpp
    src/ui/recordedstate.h
    src/ui/liquifydialog.h src/ui/liquifydialog.cpp
    src/ui/selectmaskdialog.h src/ui/selectmaskdialog.cpp src/ui/focusareadialog.cpp
    src/ui/contentawarefilldialog.h src/ui/contentawarefilldialog.cpp
    src/ui/scriptedfilldialog.h src/ui/scriptedfilldialog.cpp
    src/ui/matchfontdialog.h src/ui/matchfontdialog.cpp
    src/ui/similarfonts.h src/ui/similarfonts.cpp
    src/ui/documentfonts.h src/ui/documentfonts.cpp
    src/ui/variablesdialogs.h src/ui/variablesdialogs.cpp
    src/ui/lensdialog.h src/ui/lensdialog.cpp
    src/ui/wideangledialog.h src/ui/wideangledialog.cpp
    src/ui/vanishingdialog.h src/ui/vanishingdialog.cpp
    src/ui/lensprofile.h src/ui/lensprofile.cpp
    src/ui/lensfun.h src/ui/lensfun.cpp
    src/ui/lenssearch.h src/ui/lenssearch.cpp
    src/ui/rawopen.h src/ui/rawopen.cpp src/ui/rawseries.h src/ui/rawseries.cpp
    src/ui/rawbytes.h src/ui/rawbytes.cpp
    src/ui/camerarawdialog.h src/ui/camerarawdialog.cpp src/ui/camerarawview.h src/ui/camerarawview.cpp
    src/ui/lensbatch.h src/ui/lensbatch.cpp
    src/ui/exportdialog.h src/ui/exportdialog.cpp src/ui/exportpreview.h src/ui/exportsvg.h src/ui/exportsvg.cpp
    src/ui/printdialog.h src/ui/printdialog.cpp
    src/ui/artboardexport.h src/ui/artboardexport.cpp
    src/ui/fileexport.h src/ui/fileexport.cpp
    src/ui/pdfsave.h src/ui/pdfsave.cpp
    src/ui/psdfiles.h src/ui/psdfiles.cpp
    src/ui/orafile.h src/ui/orafile.cpp
    src/ui/krafile.h src/ui/krafile.cpp
    src/ui/affinityfile.h src/ui/affinityfile.cpp
    src/ui/layercompspanel.h src/ui/layercompspanel.cpp
    src/ui/actionrecorder.h src/ui/actionrecorder.cpp
    src/ui/actionspanel.h src/ui/actionspanel.cpp
    src/ui/batchdialog.h src/ui/batchdialog.cpp
    src/ui/documentio.h src/ui/documentio.cpp
    src/ui/smartlink.h src/ui/smartobjects.cpp src/ui/smartfilters.cpp src/ui/developlayer.h src/ui/developlayer.cpp
    src/ui/updater.h src/ui/updater.cpp
    src/ui/filtergallery.h src/ui/filtergallery.cpp
    src/ui/samerows.h src/ui/textstylespanel.h src/ui/textstylespanel.cpp
    src/ui/fileinfodialog.h src/ui/fileinfodialog.cpp
    src/ui/findreplace.h src/ui/findreplace.cpp
    src/ui/spellcheck.h src/ui/spellcheck.cpp
    src/ui/spellingdialog.h src/ui/spellingdialog.cpp
    src/ui/searchpanel.h src/ui/searchpanel.cpp
    src/ui/imageprocessor.h src/ui/imageprocessor.cpp
    src/ui/colorpicker.h src/ui/colorpicker.cpp
    src/ui/toolcolor.h src/ui/toolcolor.cpp
    src/ui/contactsheet.h src/ui/contactsheet.cpp
    src/ui/aligndialogs.h src/ui/aligndialogs.cpp
    src/ui/toolbardialog.h src/ui/toolbardialog.cpp
    src/ui/colormenu.h src/ui/colormenu.cpp
    src/ui/docksizes.h src/ui/docksizes.cpp
    src/ui/documentarea.h src/ui/documentarea.cpp
    src/ui/homescreen.h   src/ui/homescreen.cpp
    src/ui/aboutdialog.h  src/ui/aboutdialog.cpp
    src/ui/diagnostics.h src/ui/diagnostics.cpp src/ui/crashcapture.h src/ui/crashcapture.cpp
    src/ui/characterpanel.h src/ui/characterpanel.cpp
    src/ui/typefields.h src/ui/typefields.cpp
    src/ui/opentype.h src/ui/opentype.cpp
    src/ui/paragraphpanel.h src/ui/paragraphpanel.cpp
    src/ui/warptextdialog.h src/ui/warptextdialog.cpp
    src/ui/glyphspanel.h src/ui/glyphspanel.cpp
    src/ui/measurementlogstore.h src/ui/measurementlogstore.cpp
    src/ui/measurementlogpanel.h src/ui/measurementlogpanel.cpp
    src/ui/angledial.h src/ui/angledial.cpp
    src/ui/tipellipse.h src/ui/tipellipse.cpp
    src/ui/propertiespanel.h src/ui/propertiespanel.cpp
    src/ui/analysisdialogs.h src/ui/analysisdialogs.cpp
    src/ui/toolstate.h    src/ui/toolstate.cpp
    src/ui/icons.h        src/ui/icons.cpp
    src/ui/colorwell.h    src/ui/colorwell.cpp
    src/ui/colorhud.h     src/ui/colorhud.cpp
    src/ui/paintcursors.h src/ui/paintcursors.cpp
    src/ui/brushpreview.cpp
    src/ui/canvasbrushpreview.cpp
    src/ui/canvasgestures.cpp
    src/ui/canvasdigits.cpp
    src/ui/canvasreadout.cpp
    src/ui/canvasgradient.cpp
    src/ui/canvasobjectfinder.cpp
    src/ui/canvascontentmove.cpp
    src/ui/blendcombo.h   src/ui/blendcombo.cpp
    src/ui/toolbox.h      src/ui/toolbox.cpp
    src/ui/toolflyout.cpp
    src/ui/optionsbar.h   src/ui/optionsbar.cpp
    src/ui/brushpicker.cpp
    src/ui/typetaskbar.h src/ui/typetaskbar.cpp src/ui/contexttaskbar.h src/ui/contexttaskbar.cpp src/ui/glyphalternates.h src/ui/glyphalternates.cpp
    src/ui/colorpanel.h   src/ui/colorpanel.cpp
    src/ui/swatchespanel.h src/ui/swatchespanel.cpp
    src/ui/session.h      src/ui/session.cpp
    src/ui/escapewatch.h
    src/ui/livelinks.h    src/ui/livelinks.cpp
    src/ui/diskwatch.h    src/ui/diskwatch.cpp
    src/ui/imageio.h      src/ui/imageio.cpp
    src/ui/dicom.h        src/ui/dicom.cpp
    src/ui/jpegreader.h   src/ui/jpegreader.cpp
    src/ui/pngreader.h    src/ui/pngreader.cpp
    src/ui/filebands.h    src/ui/filebands.cpp
    src/ui/recovery.h     src/ui/recovery.cpp
    src/ui/scratchdisk.h  src/ui/scratchdisk.cpp
    src/ui/memoryusage.h  src/ui/memoryusage.cpp
    src/ui/scratchtable.h  src/ui/scratchtable.cpp
    src/ui/jpegwriter.h   src/ui/jpegwriter.cpp
    src/ui/glview.h       src/ui/glview.cpp
    src/ui/imagedialogs.h src/ui/imagedialogs.cpp
    src/ui/preferences.h src/ui/preferences.cpp
    src/ui/saveformats.h src/ui/saveformats.cpp
    src/ui/saveoptions.h src/ui/saveoptions.cpp
    src/ui/pdfoptions.h src/ui/pdfoptions.cpp
    src/ui/i18n.h src/ui/i18n.cpp
    src/ui/shortcutsdialog.h src/ui/shortcutsdialog.cpp
    src/ui/taskspacekeys.h src/ui/taskspacekeys.cpp
    src/ui/panelcommands.h src/ui/panelcommands.cpp
    src/ui/appfolders.h src/ui/appfolders.cpp
    src/ui/singleinstance.h src/ui/singleinstance.cpp src/ui/launchkeys.h src/ui/launchkeys.cpp src/ui/kys.h src/ui/kys.cpp src/ui/kysmatch.cpp src/ui/kysreview.cpp src/ui/toolcatalog.h
    src/ui/canvaswidget.h src/ui/canvaswidget.cpp
    src/ui/layerspanel.h  src/ui/layerspanel.cpp src/ui/layerpaneloptions.cpp src/ui/layercolors.h
    src/ui/newdocdialog.h src/ui/newdocdialog.cpp
    src/ui/colorrangedialog.h src/ui/colorrangedialog.cpp src/ui/selectionpreview.h
    src/ui/historypanel.h src/ui/historypanel.cpp src/ui/deletekey.h
    src/ui/brushsettingspanel.h src/ui/brushsettingspanel.cpp
    src/ui/brushespanel.h src/ui/brushespanel.cpp
    src/ui/flickpan.h src/ui/newbrushdialog.h src/ui/newbrushdialog.cpp
    src/ui/clonesourcepanel.h src/ui/clonesourcepanel.cpp
    src/ui/toolsettings.h src/ui/toolsettings.cpp
    src/ui/dashdialog.h src/ui/dashdialog.cpp
    src/ui/popupresize.h src/ui/popupresize.cpp
    src/ui/toolpresets.h src/ui/toolpresets.cpp src/ui/toolpresetfile.cpp src/ui/presetnames.h
    src/ui/scaledslider.h src/ui/scaledslider.cpp
    src/ui/valuescrub.h src/ui/valuescrub.cpp
    src/ui/fieldcalc.h src/ui/fieldcalc.cpp
    src/ui/menukeys.h src/ui/menukeys.cpp
    src/ui/modifierkeyspanel.h src/ui/modifierkeyspanel.cpp
    src/ui/infopanel.h src/ui/infopanel.cpp
    src/ui/pathspanel.h src/ui/pathspanel.cpp
    src/ui/pathdialogs.h src/ui/pathdialogs.cpp
    src/ui/pathstroke.cpp
    src/ui/notespanel.h src/ui/notespanel.cpp
    src/ui/footage.h src/ui/footage.cpp src/ui/videolayers.cpp
    src/ui/timelinepanel.h src/ui/timelinepanel.cpp
    src/ui/navigatorpanel.h src/ui/navigatorpanel.cpp
    src/ui/histogrampanel.h src/ui/histogrampanel.cpp
    src/ui/gradienttaskbar.h src/ui/gradienttaskbar.cpp
    src/ui/gradientpicker.h src/ui/gradientpicker.cpp src/ui/gradienteditor.h src/ui/gradienteditor.cpp
    src/ui/contourlibrary.h src/ui/contourlibrary.cpp
    src/ui/presetguard.h src/ui/presetguard.cpp
    src/ui/patternpicker.h src/ui/patternpicker.cpp src/ui/patternlibrary.cpp
    src/ui/shapepicker.h src/ui/shapepicker.cpp
    src/ui/presetpanel.h src/ui/presetpanel.cpp
    src/ui/presetimport.h src/ui/presetimport.cpp
    src/ui/presetmanager.h src/ui/presetmanager.cpp
    src/ui/scriptevents.cpp
    src/ui/savewebdialog.h src/ui/savewebdialog.cpp
    src/ui/mergehdr.h src/ui/mergehdr.cpp
    src/ui/textrender.h src/ui/textrender.cpp
    src/ui/hyphenation.h src/ui/hyphenation.cpp
    src/ui/canvastext.cpp
    src/ui/canvasslices.cpp
    src/ui/canvasartboard.cpp src/ui/canvasframe.cpp src/ui/canvasguides.cpp src/ui/canvasshapebox.cpp src/ui/canvascompare.cpp src/ui/canvastextpath.cpp src/ui/canvaspuppet.cpp src/ui/canvasperspective.cpp src/ui/canvasperspectivecrop.cpp
    src/ui/slicedialogs.h src/ui/slicedialogs.cpp
    src/ui/guidedialogs.h src/ui/guidedialogs.cpp
    src/ui/propertylinkdialog.h src/ui/propertylinkdialog.cpp
    src/ui/layerstyledialog.h src/ui/layerstyledialog.cpp
    src/ui/stylepicker.h src/ui/stylepicker.cpp
    src/ui/channelspanel.h src/ui/channelspanel.cpp
    src/ui/channeldialogs.h src/ui/channeldialogs.cpp
    src/ui/calculationspreview.h src/ui/calculationspreview.cpp
    src/ui/mainwindow.h src/ui/mainwindow_p.h src/ui/mainwindowmenus_p.h src/ui/mainwindowaspects_p.h
    src/ui/monitorprofile.h src/ui/monitorprofile.cpp
    src/ui/mainwindow.cpp src/ui/mainwindowcommands.cpp src/ui/mainwindowmenus.cpp
    src/ui/mainwindowtools.cpp src/ui/mainwindowdocuments.cpp src/ui/mainwindowfiles.cpp src/ui/latesave.cpp
    src/ui/mainwindowedit.cpp src/ui/clipsvg.h src/ui/clipsvg.cpp src/ui/svgguard.cpp src/ui/mainwindowimage.cpp src/ui/mainwindowbatch.cpp
    src/ui/mainwindowfilters.cpp src/ui/mainwindowactions.cpp src/ui/mainwindowstates.cpp src/ui/mainwindowcontext.cpp
)
target_include_directories(imagine_ui PUBLIC src/ui)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_path(IMAGINE_UNWIND_INCLUDE libunwind.h)
    find_library(IMAGINE_UNWIND_LIB unwind)
    if(IMAGINE_UNWIND_INCLUDE AND IMAGINE_UNWIND_LIB)
        target_compile_definitions(imagine_ui PRIVATE IMAGINE_UNWIND)
        target_include_directories(imagine_ui PRIVATE ${IMAGINE_UNWIND_INCLUDE})
        target_link_libraries(imagine_ui PRIVATE ${IMAGINE_UNWIND_LIB})
    endif()
elseif(WIN32)
    target_link_libraries(imagine_ui PRIVATE psapi)
endif()
set(IMAGINE_REVISION "" CACHE STRING "Révision de la construction pour les rapports de plantage")
if(IMAGINE_REVISION MATCHES "^[0-9a-fA-F]+$")
    target_compile_definitions(imagine_ui PRIVATE IMAGINE_REVISION="${IMAGINE_REVISION}")
endif()
target_link_libraries(imagine_ui PRIVATE ZLIB::ZLIB JPEG::JPEG harfbuzz::harfbuzz imagine_webp)
if(UNIX AND NOT APPLE AND TARGET Qt6::GuiPrivate)
    # QX11Info pour les pipettes sur un bureau X11 sans compositeur.
    target_link_libraries(imagine_ui PRIVATE Qt6::GuiPrivate)
endif()
if(TARGET Qt6::DBus)
    target_link_libraries(imagine_ui PUBLIC Qt6::DBus)
    target_compile_definitions(imagine_ui PUBLIC IMAGINE_COLORD)
endif()
target_link_libraries(imagine_ui PUBLIC imagine_core Qt6::Widgets Qt6::Svg Qt6::OpenGL Qt6::OpenGLWidgets Qt6::PrintSupport Qt6::Network ads::qtadvanceddocking-qt6)
# Icônes Lucide (licence ISC, licenses/LICENSE-lucide.txt)
file(GLOB IMAGINE_ICONS CONFIGURE_DEPENDS resources/icons/*.svg)
qt_add_resources(imagine_ui "icons" PREFIX "/icons" BASE resources/icons FILES ${IMAGINE_ICONS})
# Traduction anglaise de l'interface (les sources sont en français) : ressource :/i18n/imagine_en.qm
qt_add_translations(imagine_ui TS_FILES translations/imagine_en.ts RESOURCE_PREFIX "/i18n" LUPDATE_OPTIONS -source-language fr_FR -locations none)
# Les autres langues : texte anglais, traduction (tools/gen_languages.py)
file(GLOB IMAGINE_LANGUAGES CONFIGURE_DEPENDS translations/languages/*.tsv)
qt_add_resources(imagine_ui "languages" PREFIX "/languages" BASE translations/languages FILES ${IMAGINE_LANGUAGES})
# Icône de l'application (papillon) : tailles tirées de resources/imagine.png
set(IMAGINE_ICON_SIZES 16 32 48 64 128 256 512)
list(TRANSFORM IMAGINE_ICON_SIZES PREPEND resources/app/imagine- OUTPUT_VARIABLE IMAGINE_APP_ICONS)
list(TRANSFORM IMAGINE_APP_ICONS APPEND .png)
qt_add_resources(imagine_ui "appicon" PREFIX "/app" BASE resources/app FILES ${IMAGINE_APP_ICONS})
# Dictionnaires d'Édition › Orthographe (PhotoCraft) : anglais SCOWL 50 (licenses/LICENSE-scowl.txt) et allemand d'après
# Morphy (CC BY-SA 4.0, licenses/LICENSE-de-morphy.txt), gardés compressés par gzip
qt_add_resources(imagine_ui "dict" PREFIX "/dict" BASE resources/dict OPTIONS -no-compress FILES
    resources/dict/en_US-scowl-50.txt.gz resources/dict/de_DE-morphy-1.2.4.txt.gz)
# Césure (Paragraphe › Césure) : motifs TeX de hyph-utf8, dictionnaire Moby et motifs anglais de craft-i18n (voir NOTICE)
qt_add_resources(imagine_ui "hyphenation" PREFIX "/hyphenation" BASE resources/hyphenation FILES
    resources/hyphenation/en.dic resources/hyphenation/en.pat resources/hyphenation/de.pat resources/hyphenation/fr.pat
    resources/hyphenation/it.pat resources/hyphenation/pl.pat resources/hyphenation/pt.pat)
# Textes de licence montrés dans Aide › À propos d'Imagine › Licences
file(GLOB IMAGINE_LICENSES CONFIGURE_DEPENDS licenses/*.txt)
qt_add_resources(imagine_ui "legal" PREFIX "/legal" BASE . FILES NOTICE LICENSE-MIT LICENSE-APACHE ${IMAGINE_LICENSES})
# Flèches et croix des listes, champs et onglets, en couleur fixe pour les feuilles de style (icônes Lucide)
qt_add_resources(imagine_ui "theme" PREFIX "/theme" BASE resources/theme FILES
    resources/theme/chevron-down.svg resources/theme/chevron-up.svg resources/theme/minus.svg resources/theme/x.svg resources/theme/x-hover.svg)
if(NOT MSVC)
    target_compile_options(imagine_ui PRIVATE -Wall -Wextra)
endif()

# La ligne de commande (src/cli) et le pilotage externe (src/remote), que la fenêtre, imagine-cli et les essais partagent
add_library(imagine_remote STATIC src/cli/args.h src/cli/args.cpp src/cli/commandhints.h src/cli/commandhints.cpp src/cli/files.h src/cli/files.cpp src/cli/info.h src/cli/info.cpp
                                  src/cli/namedparams.h src/cli/namedparams.cpp src/cli/player.h src/cli/player.cpp src/cli/run.cpp src/cli/batch.cpp src/cli/tasks.h
                                  src/remote/security.h src/remote/security.cpp src/remote/workspace.h src/remote/workspace.cpp src/remote/policy.h src/remote/policy.cpp
                                  src/remote/wire.h src/remote/wire.cpp src/remote/desk.h src/remote/desk.cpp src/remote/access.h src/remote/access.cpp
                                  src/remote/appcontrol.h src/remote/appcontrol.cpp src/remote/commands.h src/remote/serve.cpp src/remote/mcp.cpp
                                  src/remote/script.h src/remote/script.cpp)
target_include_directories(imagine_remote PUBLIC src src/cli)
target_link_libraries(imagine_remote PUBLIC imagine_ui)
if(NOT MSVC)
    target_compile_options(imagine_remote PRIVATE -Wall -Wextra)
endif()

if(WIN32)
    qt_add_executable(imagine WIN32 src/main.cpp resources/imagine.rc) # icône du programme (imagine.ico)
else()
    qt_add_executable(imagine src/main.cpp)
endif()
target_link_libraries(imagine PRIVATE imagine_remote)
target_compile_definitions(imagine PRIVATE IMAGINE_VERSION="${PROJECT_VERSION}")

# La ligne de commande, sans écran : un programme de console, aussi sous Windows
qt_add_executable(imagine-cli src/cli/main.cpp)
target_link_libraries(imagine-cli PRIVATE imagine_remote)
target_compile_definitions(imagine-cli PRIVATE IMAGINE_VERSION="${PROJECT_VERSION}")
if(NOT MSVC)
    target_compile_options(imagine-cli PRIVATE -Wall -Wextra)
endif()
# Les complétions et les pages de manuel d'imagine-cli, écrites d'après sa ligne de commande
add_executable(imagine-cli-docs src/cli/docs.cpp)
target_link_libraries(imagine-cli-docs PRIVATE imagine_remote)
target_compile_definitions(imagine-cli-docs PRIVATE IMAGINE_VERSION="${PROJECT_VERSION}")
if(UNIX AND NOT APPLE AND NOT CMAKE_CROSSCOMPILING)
    set(IMAGINE_CLI_DOCS_DIR ${CMAKE_CURRENT_BINARY_DIR}/cli-docs)
    add_custom_command(OUTPUT ${IMAGINE_CLI_DOCS_DIR}/imagine-cli.1 COMMAND imagine-cli-docs ${IMAGINE_CLI_DOCS_DIR} DEPENDS imagine-cli-docs VERBATIM)
    add_custom_target(imagine-cli-docs-files ALL DEPENDS ${IMAGINE_CLI_DOCS_DIR}/imagine-cli.1)
endif()

if(IMAGINE_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(measure_gallery EXCLUDE_FROM_ALL tools/measure_gallery.cpp)
    target_link_libraries(measure_gallery PRIVATE imagine_core Qt6::Gui)
    file(GLOB IMAGINE_UI_TESTS CONFIGURE_DEPENDS tests/ui/*.cpp tests/ui/*.h)
    add_executable(ui_test ${IMAGINE_UI_TESTS})
    target_include_directories(ui_test PRIVATE tests)
    if(NOT MSVC) # des fichiers très longs : optimisés, ils demandent plusieurs minutes au compilateur
        target_compile_options(ui_test PRIVATE -O0)
    endif()
    target_link_libraries(ui_test PRIVATE imagine_remote imagine_lcms Qt6::Test)
    target_compile_definitions(ui_test PRIVATE IMAGINE_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
                                              IMAGINE_VERSION="${PROJECT_VERSION}" IMAGINE_CLI="$<TARGET_FILE:imagine-cli>" IMAGINE_CLI_DOCS="$<TARGET_FILE:imagine-cli-docs>" IMAGINE_PROGRAM="$<TARGET_FILE:imagine>")
    if(TARGET Qt6::GuiPrivate) # stylet simulé au niveau de la plateforme (tabletPen)
        target_link_libraries(ui_test PRIVATE Qt6::GuiPrivate)
        target_compile_definitions(ui_test PRIVATE IMAGINE_TEST_QPA)
    endif()
    add_dependencies(ui_test imagine-cli imagine-cli-docs imagine) # essais de la ligne de commande et du pilotage externe
    add_test(NAME ui COMMAND ui_test)
    set_tests_properties(ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# ---------------------------------------------------------------- installation (Linux)
include(GNUInstallDirs)
set(IMAGINE_APP_ID io.github.antidote1911.Imagine)
if(IMAGINE_HAS_PDFIUM AND UNIX AND NOT APPLE)
    install(FILES ${PDFIUM_LIBRARY} DESTINATION ${CMAKE_INSTALL_LIBDIR}/imagine PERMISSIONS
            OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endif()
install(TARGETS imagine imagine-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
    if(IMAGINE_CLI_DOCS_DIR)
        install(DIRECTORY ${IMAGINE_CLI_DOCS_DIR}/ DESTINATION ${CMAKE_INSTALL_MANDIR}/man1 FILES_MATCHING PATTERN "*.1")
        install(FILES ${IMAGINE_CLI_DOCS_DIR}/imagine-cli.bash DESTINATION ${CMAKE_INSTALL_DATADIR}/bash-completion/completions RENAME imagine-cli)
        install(FILES ${IMAGINE_CLI_DOCS_DIR}/_imagine-cli DESTINATION ${CMAKE_INSTALL_DATADIR}/zsh/site-functions)
        install(FILES ${IMAGINE_CLI_DOCS_DIR}/imagine-cli.fish DESTINATION ${CMAKE_INSTALL_DATADIR}/fish/vendor_completions.d)
    endif()
    install(FILES packaging/linux/${IMAGINE_APP_ID}.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/linux/${IMAGINE_APP_ID}.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    install(FILES packaging/linux/${IMAGINE_APP_ID}.mime.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages
            RENAME ${IMAGINE_APP_ID}.xml)
    foreach(size 16 32 48 64 128 256 512)
        install(FILES resources/app/imagine-${size}.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
                RENAME ${IMAGINE_APP_ID}.png)
    endforeach()
    install(FILES LICENSE-MIT LICENSE-APACHE NOTICE licenses/LICENSE-LGPL-2.1.txt licenses/LICENSE-LGPL-3.0.txt licenses/LICENSE-GPL-3.0.txt licenses/LICENSE-harfbuzz.txt licenses/LICENSE-lucide.txt licenses/LICENSE-wamr.txt licenses/LICENSE-pdfium.txt licenses/LICENSE-lcms2.txt licenses/LICENSE-libjpeg-turbo.txt licenses/README-ijg.txt licenses/LICENSE-libwebp.txt licenses/LICENSE-aom.txt licenses/PATENTS-aom.txt
            licenses/LICENSE-libjxl.txt licenses/PATENTS-libjxl.txt licenses/LICENSE-openjpeg.txt licenses/LICENSE-bcdec.txt
            DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/imagine)
endif()
