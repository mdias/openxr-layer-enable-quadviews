cmake_minimum_required(VERSION 3.20)

project(openxr-enable-quadviews
    VERSION 0.1.0
    DESCRIPTION "OpenXR implicit API layer that forces quad views"
    LANGUAGES CXX)

include(GNUInstallDirs)

# Single source of truth. Flows into the generated layer_config.h and into both
# copies of the JSON manifest.
set(LAYER_NAME "XR_APILAYER_MDIAS_enable_quadviews")
# Revision of the layer implementation, bumped independently of PROJECT_VERSION.
# The loader compares this between duplicate manifests, so it must be >= 1.
set(LAYER_IMPLEMENTATION_VERSION "1")
set(LAYER_ENV_ENABLE "XR_APILAYER_ENABLE_QUADVIEWS_ENABLE")
set(LAYER_ENV_DISABLE "XR_APILAYER_ENABLE_QUADVIEWS_DISABLE")
set(LAYER_ENV_LOG_FILE "XR_APILAYER_ENABLE_QUADVIEWS_LOG_FILE")

# Headers only. A layer must never link the loader: the loader is what dlopens
# us, and linking it back in invites duplicate symbols and recursion.
find_package(OpenXR REQUIRED)

configure_file(src/layer_config.h.in
    "${CMAKE_CURRENT_BINARY_DIR}/generated/layer_config.h"
    @ONLY)

add_library(${LAYER_NAME} SHARED
    src/layer.cpp
    src/log.cpp)

target_sources(${LAYER_NAME} PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/generated/layer_config.h")

target_include_directories(${LAYER_NAME} PRIVATE
    src
    "${CMAKE_CURRENT_BINARY_DIR}/generated")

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

set(LAYER_FILE_NAME "${CMAKE_SHARED_LIBRARY_PREFIX}${LAYER_NAME}${CMAKE_SHARED_LIBRARY_SUFFIX}")

# Build-tree manifests, both pointing at the freshly built library so the layer
# can be exercised without installing anything.
set(LAYER_LIBRARY_PATH "$<TARGET_FILE:${LAYER_NAME}>")
configure_file(manifest/api_layer.json.in
    "${CMAKE_CURRENT_BINARY_DIR}/${LAYER_NAME}.json.gen"
    @ONLY)

# 1. Flat copy, for explicit activation:
#      XR_API_LAYER_PATH=<build> XR_ENABLE_API_LAYERS=<name>
file(GENERATE
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${LAYER_NAME}.json"
    INPUT "${CMAKE_CURRENT_BINARY_DIR}/${LAYER_NAME}.json.gen")

# 2. A private XDG tree, for testing the layer as a genuine *implicit* layer:
#      XDG_DATA_HOME=<build>/xdg
#    XR_API_LAYER_PATH cannot do this job -- the loader deliberately disables
#    that override for implicit discovery (FindManifestFiles sets an empty
#    override_env_var for MANIFEST_TYPE_IMPLICIT_API_LAYER), so that an
#    environment variable cannot inject auto-activating layers. XDG_DATA_HOME is
#    honoured, which keeps this test self-contained instead of touching $HOME.
set(LAYER_XDG_IMPLICIT_DIR
    "${CMAKE_CURRENT_BINARY_DIR}/xdg/openxr/1/api_layers/implicit.d")
file(GENERATE
    OUTPUT "${LAYER_XDG_IMPLICIT_DIR}/${LAYER_NAME}.json"
    INPUT "${CMAKE_CURRENT_BINARY_DIR}/${LAYER_NAME}.json.gen")

install(TARGETS ${LAYER_NAME}
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}")

# The install-tree manifest has to be generated at *install* time, not configure
# time. Its library_path must be absolute so the loader resolves it from any
# manifest directory, but CMAKE_INSTALL_FULL_LIBDIR is fixed when the project is
# configured -- so `cmake --install --prefix X` would otherwise emit a manifest
# still pointing into the configure-time prefix, naming a library that is not
# there. Resolving CMAKE_INSTALL_PREFIX here keeps both spellings correct.
install(CODE "
set(LAYER_TEMPLATE \"${CMAKE_CURRENT_SOURCE_DIR}/manifest/api_layer.json.in\")
set(LAYER_NAME \"${LAYER_NAME}\")
set(LAYER_FILE_NAME \"${LAYER_FILE_NAME}\")
set(LAYER_IMPLEMENTATION_VERSION \"${LAYER_IMPLEMENTATION_VERSION}\")
set(LAYER_ENV_ENABLE \"${LAYER_ENV_ENABLE}\")
set(LAYER_ENV_DISABLE \"${LAYER_ENV_DISABLE}\")
set(LAYER_RELATIVE_LIBDIR \"${CMAKE_INSTALL_LIBDIR}\")
set(LAYER_RELATIVE_DATADIR \"${CMAKE_INSTALL_DATADIR}\")
")
install(CODE [[
    # GNUInstallDirs permits either spelling for these.
    if(IS_ABSOLUTE "${LAYER_RELATIVE_LIBDIR}")
        set(_libdir "${LAYER_RELATIVE_LIBDIR}")
    else()
        set(_libdir "${CMAKE_INSTALL_PREFIX}/${LAYER_RELATIVE_LIBDIR}")
    endif()
    if(IS_ABSOLUTE "${LAYER_RELATIVE_DATADIR}")
        set(_datadir "${LAYER_RELATIVE_DATADIR}")
    else()
        set(_datadir "${CMAKE_INSTALL_PREFIX}/${LAYER_RELATIVE_DATADIR}")
    endif()

    set(LAYER_LIBRARY_PATH "${_libdir}/${LAYER_FILE_NAME}")

    # With a prefix of $HOME/.local this lands in
    # ~/.local/share/openxr/1/api_layers/implicit.d/, exactly where the loader
    # looks under XDG_DATA_HOME.
    set(_manifest "${_datadir}/openxr/1/api_layers/implicit.d/${LAYER_NAME}.json")
    message(STATUS "Installing: ${_manifest}")
    configure_file("${LAYER_TEMPLATE}" "${_manifest}" @ONLY)
]])

message(STATUS "Layer:       ${LAYER_NAME}")
message(STATUS "Enable with: ${LAYER_ENV_ENABLE}=1")
message(STATUS "Test as implicit layer, without installing:")
message(STATUS "  XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/xdg ${LAYER_ENV_ENABLE}=1 <app>")
