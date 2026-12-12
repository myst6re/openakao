cmake_minimum_required(VERSION 3.25)

option(USE_STATIC_MSVC_RUNTIME "Use static MSVC runtime (/MT)" OFF)

if(USE_STATIC_MSVC_RUNTIME AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

project(openakao LANGUAGES C CXX VERSION 1.0.0)

option(BUILD_SHARED_LIBS "Is Dynamic" OFF)
option(OPENAKAO_EXTERNAL_ZLIB "Use the zlib found by find_package (OFF: download zlib and build it into openakao)" ON)

set(HE_SHARED_OBJECT ON CACHE BOOL "" FORCE)

if(NOT DEFINED CMAKE_POSITION_INDEPENDENT_CODE)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

if(NOT DEFINED CMAKE_C_VISIBILITY_PRESET)
    set(CMAKE_C_VISIBILITY_PRESET hidden)
endif()
if(NOT DEFINED CMAKE_CXX_VISIBILITY_PRESET)
    set(CMAKE_CXX_VISIBILITY_PRESET hidden)
endif()
if(NOT DEFINED CMAKE_VISIBILITY_INLINES_HIDDEN)
    set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
endif()

add_subdirectory("highly_experimental")

if(OPENAKAO_EXTERNAL_ZLIB)
    find_package(ZLIB REQUIRED)
else()
    include(FetchContent)

    FetchContent_Declare(
        zlib
        GIT_REPOSITORY https://github.com/madler/zlib
        GIT_TAG        v1.3.2
        SOURCE_SUBDIR  do-not-add-zlib-project
    )
    FetchContent_MakeAvailable(zlib)

    # openakao only calls crc32() and uncompress()
    add_library(openakao_zlib OBJECT
        "${zlib_SOURCE_DIR}/adler32.c"
        "${zlib_SOURCE_DIR}/crc32.c"
        "${zlib_SOURCE_DIR}/inffast.c"
        "${zlib_SOURCE_DIR}/inflate.c"
        "${zlib_SOURCE_DIR}/inftrees.c"
        "${zlib_SOURCE_DIR}/uncompr.c"
        "${zlib_SOURCE_DIR}/zutil.c"
    )
    target_include_directories(openakao_zlib SYSTEM BEFORE PUBLIC "${zlib_SOURCE_DIR}")
    target_compile_definitions(openakao_zlib PUBLIC Z_PREFIX)
    if(MSVC)
        target_compile_definitions(openakao_zlib PRIVATE _CRT_SECURE_NO_DEPRECATE _CRT_NONSTDC_NO_DEPRECATE)
    endif()
endif()

add_library(openakao)
add_library(openakao::openakao ALIAS openakao)

set_target_properties(openakao PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
)
if(WIN32 AND BUILD_SHARED_LIBS)
    enable_language(RC)
    configure_file(cmake/openakao.rc.in "${CMAKE_CURRENT_BINARY_DIR}/openakao.rc" @ONLY)
    target_sources(openakao PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/openakao.rc")
endif()

target_sources(openakao
    PRIVATE
        src/akao_container.cpp
        src/akao_driver.cpp
        src/ff7/ff7_driver.cpp
        src/ff7/ff7_tables.cpp
        src/ff8/ff8_driver.cpp
        src/ff8/ff8_tables.cpp
        src/libspu.cpp
        src/libspu_tables.cpp
        src/openakao.cpp
        src/openakao_c.cpp
        src/spu_bus.cpp
        $<TARGET_OBJECTS:highly_experimental>
)

target_sources(openakao
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/openakao/openakao.h
            include/openakao/openakao_c.h
)

target_include_directories(openakao
    PRIVATE
        src
        $<TARGET_PROPERTY:highly_experimental,INTERFACE_INCLUDE_DIRECTORIES>
)

target_compile_features(openakao PUBLIC cxx_std_11)

if(OPENAKAO_EXTERNAL_ZLIB)
    target_link_libraries(openakao PRIVATE $<BUILD_INTERFACE:ZLIB::ZLIB>)
    if(BUILD_SHARED_LIBS)
        set(OPENAKAO_NEEDS_ZLIB OFF)
    else()
        set(OPENAKAO_NEEDS_ZLIB ON)
        target_link_libraries(openakao INTERFACE $<INSTALL_INTERFACE:ZLIB::ZLIB>)
    endif()
else()
    # Objects only: linking the object library would add its objects a
    # second time, so its headers and definitions are taken by hand
    target_sources(openakao PRIVATE $<TARGET_OBJECTS:openakao_zlib>)
    target_include_directories(openakao SYSTEM PRIVATE $<TARGET_PROPERTY:openakao_zlib,INTERFACE_INCLUDE_DIRECTORIES>)
    target_compile_definitions(openakao PRIVATE $<TARGET_PROPERTY:openakao_zlib,INTERFACE_COMPILE_DEFINITIONS>)
    set(OPENAKAO_NEEDS_ZLIB OFF)
endif()

# EMU_CALL is __fastcall with MSVC when WIN32 is defined (emuconfig.h): the
# code including the Highly Experimental headers must define it as HE does
if(WIN32)
    target_compile_definitions(openakao
        PRIVATE
            WIN32
            _WINDOWS
            UNICODE
            _UNICODE
    )
endif()

if(BUILD_SHARED_LIBS)
    target_compile_definitions(openakao
        PRIVATE
            OPENAKAO_EXPORTS
        INTERFACE
            OPENAKAO_IMPORTS
    )
endif()

if(MSVC)
    target_compile_options(openakao
        PRIVATE
            /W3
    )
else()
    # The drivers compute as the game: signed integers wrap around on overflow
    target_compile_options(openakao
        PRIVATE
            -fwrapv
    )
endif()

# Installation

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

install(TARGETS openakao
    EXPORT openakaoTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    FILE_SET HEADERS DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(EXPORT openakaoTargets
    FILE openakaoTargets.cmake
    NAMESPACE openakao::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/openakao
)

install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR})

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/openakaoConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/openakaoConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/openakaoConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/openakao
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/openakaoConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/openakaoConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/openakao
)
