set(NSL_SWITCH_PORTLIBS_PREFIX "" CACHE PATH "Additional Switch-only dependency prefix")
set(NSL_LOCAL_PREFIX "")
if(NSL_SWITCH_PORTLIBS_PREFIX)
    get_filename_component(NSL_LOCAL_PREFIX "${NSL_SWITCH_PORTLIBS_PREFIX}" ABSOLUTE)
endif()
# FindPackage/PkgConfig cache resolved libraries as well as the executable.
# Changing prefixes in a configured tree could silently retain old archives.
if(DEFINED NSL_CONFIGURED_PORTLIBS_PREFIX AND
   NOT "${NSL_CONFIGURED_PORTLIBS_PREFIX}" STREQUAL "${NSL_LOCAL_PREFIX}")
    message(FATAL_ERROR "Switch portlibs prefix changed; configure a fresh build directory")
endif()
if(NOT DEFINED NSL_CONFIGURED_PORTLIBS_PREFIX AND NSL_LOCAL_PREFIX AND DEFINED PROTOBUF_C_FOUND)
    message(FATAL_ERROR "Configure local Switch portlibs in a fresh build directory")
endif()
set(NSL_CONFIGURED_PORTLIBS_PREFIX "${NSL_LOCAL_PREFIX}" CACHE INTERNAL "Configured Switch dependency prefix")
if(NSL_LOCAL_PREFIX)
    if(NOT IS_DIRECTORY "${NSL_LOCAL_PREFIX}/include" OR
       NOT IS_DIRECTORY "${NSL_LOCAL_PREFIX}/lib/pkgconfig")
        message(FATAL_ERROR "NSL_SWITCH_PORTLIBS_PREFIX must contain target include and lib/pkgconfig directories")
    endif()
    find_program(NSL_HOST_PKG_CONFIG NAMES pkg-config pkgconf NO_CMAKE_FIND_ROOT_PATH REQUIRED)
    list(PREPEND CMAKE_PREFIX_PATH "${NSL_LOCAL_PREFIX}")
    # ihslib's protobuf target links the pkg-config library name, not the
    # imported target. Make its local archive visible to the target linker.
    link_directories("${NSL_LOCAL_PREFIX}/lib")
    set(NSL_TARGET_PC_DIRS "${NSL_LOCAL_PREFIX}/lib/pkgconfig:${DEVKITPRO}/portlibs/switch/lib/pkgconfig")
    # Shell single-quote escaping for paths in a persistent, build-local wrapper.
    string(REPLACE "'" "'\"'\"'" NSL_TARGET_PC_DIRS "${NSL_TARGET_PC_DIRS}")
    string(REPLACE "'" "'\"'\"'" NSL_HOST_PKG_CONFIG_QUOTED "${NSL_HOST_PKG_CONFIG}")
    configure_file("${CMAKE_CURRENT_LIST_DIR}/switch-pkg-config.sh.in"
        "${CMAKE_BINARY_DIR}/nsl-target-pkg-config" @ONLY
        FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    set(PKG_CONFIG_EXECUTABLE "${CMAKE_BINARY_DIR}/nsl-target-pkg-config" CACHE FILEPATH "Target pkg-config wrapper" FORCE)
    message(STATUS "Switch local portlibs: ${NSL_LOCAL_PREFIX}")
endif()
