cmake_minimum_required(VERSION 3.20)

project(openxr-enable-quadviews
    VERSION 0.1.0
    DESCRIPTION "OpenXR implicit API layer that forces quad views"
    LANGUAGES CXX)

include(GNUInstallDirs)

# Needed here for the target name, the library filename and the manifest paths.
# The C++ copy is src/layer_config.h, which is also where the environment
# variable names live now. Note that manifest/api_layer.json spells out the
# resulting library filename, lib${LAYER_NAME}.so, so the two have to agree.
set(LAYER_NAME "XR_APILAYER_MDIAS_enable_quadviews")

# Headers only. A layer must never link the loader: the loader is what dlopens
# us, and linking it back in invites duplicate symbols and recursion.
find_package(OpenXR REQUIRED)

add_library(${LAYER_NAME} SHARED
    src/config.cpp
    src/layer.cpp
    src/log.cpp
    src/quadviews.cpp
    src/state.cpp)

target_include_directories(${LAYER_NAME} PRIVATE src)

target_link_libraries(${LAYER_NAME} PRIVATE OpenXR::headers)

target_compile_features(${LAYER_NAME} PRIVATE cxx_std_17)
target_compile_options(${LAYER_NAME} PRIVATE -Wall -Wextra)

set_target_properties(${LAYER_NAME} PROPERTIES
    OUTPUT_NAME "${LAYER_NAME}"
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)

# Export xrNegotiateLoaderApiLayerInterface and nothing else.
set(LAYER_VERSION_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/src/layer.map")
target_link_options(${LAYER_NAME} PRIVATE
    "-Wl,--version-script=${LAYER_VERSION_SCRIPT}")
set_property(TARGET ${LAYER_NAME} APPEND PROPERTY LINK_DEPENDS "${LAYER_VERSION_SCRIPT}")

# Build-tree manifests, so the layer can be exercised without installing
# anything. They are verbatim copies: the manifest names the library by filename
# only, which the loader hands to dlopen, so runs from the build tree need
# LD_LIBRARY_PATH=<build> to point the dynamic linker at it.
#
# 1. Flat copy, for explicit activation:
#      XR_API_LAYER_PATH=<build> XR_ENABLE_API_LAYERS=<name>
configure_file(manifest/api_layer.json
    "${CMAKE_CURRENT_BINARY_DIR}/${LAYER_NAME}.json" COPYONLY)

# 2. A private XDG tree, for testing the layer as a genuine *implicit* layer:
#      XDG_DATA_HOME=<build>/xdg
#    XR_API_LAYER_PATH cannot do this job -- the loader deliberately disables
#    that override for implicit discovery (FindManifestFiles sets an empty
#    override_env_var for MANIFEST_TYPE_IMPLICIT_API_LAYER), so that an
#    environment variable cannot inject auto-activating layers. XDG_DATA_HOME is
#    honoured, which keeps this test self-contained instead of touching $HOME.
set(LAYER_XDG_IMPLICIT_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/xdg/openxr/1/api_layers/implicit.d")
configure_file(manifest/api_layer.json
    "${LAYER_XDG_IMPLICIT_DIR}/${LAYER_NAME}.json" COPYONLY)

# A quad-view-aware test client: enables XR_VARJO_quad_views and then asks about
# PRIMARY_STEREO anyway. This is the only target here that links the loader; the
# layer itself must never do so. Never installed.
option(BUILD_TESTING_CLIENT "Build the quad-view-aware test client" ON)
if(BUILD_TESTING_CLIENT)
    add_executable(quadviews_aware_app tests/aware_app.cpp)
    target_link_libraries(quadviews_aware_app PRIVATE OpenXR::openxr_loader)
    target_compile_features(quadviews_aware_app PRIVATE cxx_std_17)
    target_compile_options(quadviews_aware_app PRIVATE -Wall -Wextra)
endif()

install(TARGETS ${LAYER_NAME}
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}")

# The manifest embeds no path, so it is prefix-agnostic and installs verbatim --
# `cmake --install --prefix X` is correct by construction. With a prefix of
# $HOME/.local this lands in ~/.local/share/openxr/1/api_layers/implicit.d/,
# exactly where the loader looks under XDG_DATA_HOME. The catch is the other
# half: the library has to end up somewhere the dynamic linker searches, since
# the loader resolves the bare filename through dlopen. /usr works out of the
# box; other prefixes need LD_LIBRARY_PATH or an ld.so.conf.d entry.
install(FILES manifest/api_layer.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/openxr/1/api_layers/implicit.d"
    RENAME "${LAYER_NAME}.json")

message(STATUS "Layer:       ${LAYER_NAME}")
message(STATUS "Enable with: XR_QUADVIEWSLAYER_ENABLE=1")
message(STATUS "Test as implicit layer, without installing:")
message(STATUS "  LD_LIBRARY_PATH=${CMAKE_CURRENT_BINARY_DIR}\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH} XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/xdg XR_QUADVIEWSLAYER_ENABLE=1 <app>")
