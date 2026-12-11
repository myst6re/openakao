cmake_minimum_required(VERSION 3.16)
project(vlc_openakao C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Only used when openakao was built with an external zlib
# (OPENAKAO_EXTERNAL_ZLIB=ON, static openakao). With the bundled zlib
# (OPENAKAO_EXTERNAL_ZLIB=OFF), openakao contains it: nothing to find.
# The plugin is the end product: on Windows, prefer a static zlib so that it
# has no extra DLL to ship (FindZLIB, CMake >= 3.24). On Linux and macOS the
# system zlib is shared and always available (and distribution libz.a files
# are usually not built with -fPIC, so they cannot go into a plugin).
# With vcpkg, the triplet decides instead.
if(WIN32)
    set(ZLIB_USE_STATIC_LIBS ON)
endif()

find_package(openakao REQUIRED)

# Création de la cible du plugin
add_library(openakao_plugin MODULE src/vlc_openakao_plugin.c)

# Convention de nommage obligatoire pour VLC sur tous les OS (lib<nom>_plugin)
set_target_properties(openakao_plugin PROPERTIES
    PREFIX "lib"
    C_VISIBILITY_PRESET hidden
)

target_compile_definitions(openakao_plugin PRIVATE
    __PLUGIN__
    MODULE_STRING="openakao"
)

target_include_directories(openakao_plugin
    PRIVATE
        $<BUILD_INTERFACE:$<TARGET_PROPERTY:openakao::openakao,INTERFACE_INCLUDE_DIRECTORIES>>
)

# 1. Tentative de détection via pkg-config (Linux, macOS, ou MSYS2 configuré)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(VLC_PLUGIN QUIET IMPORTED_TARGET vlc-plugin)
endif()

# 2. Choix de la méthode de liaison
if(TARGET PkgConfig::VLC_PLUGIN)
    message(STATUS "VLC SDK trouvé via pkg-config")
    target_link_libraries(openakao_plugin PRIVATE PkgConfig::VLC_PLUGIN openakao::openakao)
else()
    message(STATUS "pkg-config ou vlc-plugin introuvable, utilisation de VLC_SDK_DIR")
    
    # Chemin par défaut sous Windows (surchargeable via -DVLC_SDK_DIR=...)
    set(VLC_SDK_DIR "C:/Program Files/VideoLAN/VLC/sdk" CACHE PATH "Chemin vers le dossier sdk de VLC")

    if(NOT EXISTS "${VLC_SDK_DIR}/include/vlc/plugins/vlc_common.h")
        message(FATAL_ERROR "SDK VLC introuvable dans '${VLC_SDK_DIR}'. Spécifiez le chemin avec -DVLC_SDK_DIR=...")
    endif()

    if(WIN32)
        target_compile_definitions(openakao_plugin PRIVATE _WIN32_WINNT=0x0601)
    endif()

    target_include_directories(openakao_plugin PRIVATE
        "${VLC_SDK_DIR}/include"
        "${VLC_SDK_DIR}/include/vlc/plugins"
    )

    # A VLC module only links libvlccore. Use the full path of its import
    # library: with the -static link option below, MinGW's -lvlccore would
    # only accept libvlccore.a or vlccore.lib, not libvlccore.dll.a.
    find_library(VLCCORE_LIBRARY
        NAMES vlccore libvlccore
        PATHS "${VLC_SDK_DIR}/lib"
        NO_DEFAULT_PATH
    )
    if(NOT VLCCORE_LIBRARY)
        message(FATAL_ERROR "libvlccore introuvable dans '${VLC_SDK_DIR}/lib'. Spécifiez-la avec -DVLCCORE_LIBRARY=...")
    endif()

    target_link_libraries(openakao_plugin PRIVATE
        "${VLCCORE_LIBRARY}"
        openakao::openakao
    )
endif()

if(MINGW)
    target_link_options(openakao_plugin PRIVATE -static
        -static-libgcc
        -static-libstdc++)
endif()
