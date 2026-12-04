# Prefer the package configuration exported by current Slang releases.
find_package(slang CONFIG QUIET NO_MODULE)
if(TARGET slang::slang)
    if(NOT TARGET Slang::Slang)
        add_library(Slang::Slang ALIAS slang::slang)
    endif()
    set(Slang_FOUND TRUE)
    if(DEFINED SLANG_EXECUTABLE)
        set(Slang_COMPILER "${SLANG_EXECUTABLE}")
        get_filename_component(_Slang_BIN_DIR "${SLANG_EXECUTABLE}" DIRECTORY)
        find_file(Slang_GLSLANG_DLL_RELEASE NAMES slang-glslang.dll
            HINTS "${_Slang_BIN_DIR}" NO_DEFAULT_PATH)
        set(Slang_GLSLANG_DLL_DEBUG "${Slang_GLSLANG_DLL_RELEASE}")
    endif()
    return()
endif()

if(TARGET Slang::Slang)
    set(Slang_FOUND TRUE)
    return()
endif()

if(WIN32)
    set(Slang_BUILD_CONFIG "windows-x64")
elseif(LINUX)
    set(Slang_BUILD_CONFIG "linux-x64")
elseif(APPLE)
    set(Slang_BUILD_CONFIG "macosx-aarch64")
endif()

set(_Slang_ROOT_HINTS)
if(DEFINED Slang_ROOT)
    list(APPEND _Slang_ROOT_HINTS "${Slang_ROOT}")
endif()

find_path(Slang_INCLUDE_DIR NAMES slang.h
    HINTS ${_Slang_ROOT_HINTS}
    PATH_SUFFIXES include
    DOC "Path to Slang headers")

# The unrelated S-Lang terminal library also installs slang.h and libslang.so,
# but shader Slang is the only one providing slang-com-ptr.h.
find_path(Slang_COM_PTR_HEADER NAMES slang-com-ptr.h
    HINTS ${_Slang_ROOT_HINTS} "${Slang_INCLUDE_DIR}"
    PATH_SUFFIXES include
    DOC "Path to slang-com-ptr.h")

if(Slang_INCLUDE_DIR)
    get_filename_component(_Slang_PREFIX "${Slang_INCLUDE_DIR}" DIRECTORY)
endif()

set(_Slang_RELEASE_LIBRARY_HINTS
    "${_Slang_PREFIX}/lib"
    "${Slang_ROOT}/lib"
    "${Slang_ROOT}/bin/${Slang_BUILD_CONFIG}/release")
set(_Slang_DEBUG_LIBRARY_HINTS
    "${_Slang_PREFIX}/debug/lib"
    "${Slang_ROOT}/debug/lib"
    "${Slang_ROOT}/bin/${Slang_BUILD_CONFIG}/debug")

find_library(Slang_LIBRARY_RELEASE NAMES slang-compiler slang
    HINTS ${_Slang_RELEASE_LIBRARY_HINTS}
    DOC "Path to the release Slang compiler library")
find_library(Slang_LIBRARY_DEBUG NAMES slang-compiler slang
    HINTS ${_Slang_DEBUG_LIBRARY_HINTS}
    DOC "Path to the debug Slang compiler library")

if(Slang_LIBRARY_RELEASE AND Slang_LIBRARY_DEBUG)
    set(Slang_LIBRARY
        optimized "${Slang_LIBRARY_RELEASE}"
        debug "${Slang_LIBRARY_DEBUG}")
elseif(Slang_LIBRARY_RELEASE)
    set(Slang_LIBRARY "${Slang_LIBRARY_RELEASE}")
elseif(Slang_LIBRARY_DEBUG)
    set(Slang_LIBRARY "${Slang_LIBRARY_DEBUG}")
endif()

find_program(Slang_COMPILER NAMES slangc
    HINTS
        "${_Slang_PREFIX}/tools/shader-slang"
        "${_Slang_PREFIX}/bin"
        "${Slang_ROOT}/bin/${Slang_BUILD_CONFIG}/release"
        "${Slang_ROOT}/bin/${Slang_BUILD_CONFIG}/debug"
    DOC "Path to the slangc compiler")

if(WIN32)
    find_file(Slang_DLL_RELEASE NAMES slang-compiler.dll slang.dll
        HINTS
            "${_Slang_PREFIX}/bin"
            "${Slang_ROOT}/bin/${Slang_BUILD_CONFIG}/release"
        DOC "Path to the release Slang compiler DLL")
    find_file(Slang_DLL_DEBUG NAMES slang-compiler.dll slang.dll
        HINTS
            "${_Slang_PREFIX}/debug/bin"
            "${Slang_ROOT}/bin/${Slang_BUILD_CONFIG}/debug"
        DOC "Path to the debug Slang compiler DLL")
    find_file(Slang_GLSLANG_DLL_RELEASE NAMES slang-glslang.dll
        HINTS
            "${_Slang_PREFIX}/bin"
            "${Slang_ROOT}/bin/${Slang_BUILD_CONFIG}/release"
        DOC "Path to the release Slang glslang plugin")
    find_file(Slang_GLSLANG_DLL_DEBUG NAMES slang-glslang.dll
        HINTS
            "${_Slang_PREFIX}/debug/bin"
            "${Slang_ROOT}/bin/${Slang_BUILD_CONFIG}/debug"
        DOC "Path to the debug Slang glslang plugin")
endif()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Slang DEFAULT_MSG
    Slang_INCLUDE_DIR Slang_COM_PTR_HEADER Slang_LIBRARY)

if(Slang_FOUND)
    set(Slang_INCLUDE_DIRS "${Slang_INCLUDE_DIR}")
    set(Slang_LIBRARIES "${Slang_LIBRARY}")

    add_library(Slang::Slang UNKNOWN IMPORTED)
    set_target_properties(Slang::Slang PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${Slang_INCLUDE_DIR}")

    if(Slang_LIBRARY_RELEASE)
        set_property(TARGET Slang::Slang PROPERTY
            IMPORTED_LOCATION_RELEASE "${Slang_LIBRARY_RELEASE}")
        set_property(TARGET Slang::Slang PROPERTY
            MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release)
        set_property(TARGET Slang::Slang PROPERTY
            MAP_IMPORTED_CONFIG_MINSIZEREL Release)
    endif()
    if(Slang_LIBRARY_DEBUG)
        set_property(TARGET Slang::Slang PROPERTY
            IMPORTED_LOCATION_DEBUG "${Slang_LIBRARY_DEBUG}")
    endif()
    if(NOT Slang_LIBRARY_RELEASE OR NOT Slang_LIBRARY_DEBUG)
        set_property(TARGET Slang::Slang PROPERTY
            IMPORTED_LOCATION "${Slang_LIBRARY}")
    endif()
endif()

mark_as_advanced(
    Slang_COMPILER
    Slang_COM_PTR_HEADER
    Slang_DLL_DEBUG
    Slang_DLL_RELEASE
    Slang_GLSLANG_DLL_DEBUG
    Slang_GLSLANG_DLL_RELEASE
    Slang_INCLUDE_DIR
    Slang_LIBRARY
    Slang_LIBRARY_DEBUG
    Slang_LIBRARY_RELEASE)
