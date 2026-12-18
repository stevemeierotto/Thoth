# Recreate one CTest runner's isolated root before each execution.
#   cmake -DBUILD_DIR=<build> -DISOLATION_PARENT=<build>/test_isolation
#         -DISOLATION_ROOT=<build>/test_isolation/<test> [-DSEED_DOCS_FROM=<dir>]
#         -P test_isolation_reset.cmake
#
# Every check fails closed: nothing is deleted unless ISOLATION_ROOT is a
# direct, non-symlink child of the real <build>/test_isolation directory.

function(_reject reason)
    message(FATAL_ERROR "test isolation reset refused: ${reason}")
endfunction()

foreach(_var BUILD_DIR ISOLATION_PARENT ISOLATION_ROOT)
    if(NOT DEFINED ${_var} OR "${${_var}}" STREQUAL "")
        _reject("${_var} is required")
    endif()
    if(NOT IS_ABSOLUTE "${${_var}}")
        _reject("${_var} is not absolute: ${${_var}}")
    endif()
    if("${${_var}}/" MATCHES "/\\.\\.?/" OR "${${_var}}" MATCHES "//")
        _reject("${_var} contains traversal or empty components: ${${_var}}")
    endif()
endforeach()

if(NOT IS_DIRECTORY "${BUILD_DIR}" OR NOT EXISTS "${BUILD_DIR}/CMakeCache.txt")
    _reject("BUILD_DIR is not a configured CMake build directory: ${BUILD_DIR}")
endif()
get_filename_component(_build_real "${BUILD_DIR}" REALPATH)
if(NOT IS_DIRECTORY "${_build_real}")
    _reject("cannot resolve BUILD_DIR: ${BUILD_DIR}")
endif()
set(_expected_parent "${_build_real}/test_isolation")

if(NOT ISOLATION_PARENT STREQUAL "${BUILD_DIR}/test_isolation")
    _reject("ISOLATION_PARENT is not <BUILD_DIR>/test_isolation: ${ISOLATION_PARENT}")
endif()

get_filename_component(_name "${ISOLATION_ROOT}" NAME)
if(NOT _name MATCHES "^[A-Za-z0-9][A-Za-z0-9._-]*$")
    _reject("invalid isolation directory name: '${_name}'")
endif()
if(NOT ISOLATION_ROOT STREQUAL "${ISOLATION_PARENT}/${_name}")
    _reject("ISOLATION_ROOT is not a direct child of ISOLATION_PARENT: ${ISOLATION_ROOT}")
endif()

function(_check_parent)
    if(IS_SYMLINK "${ISOLATION_PARENT}")
        _reject("isolation parent is a symlink: ${ISOLATION_PARENT}")
    endif()
    if(NOT IS_DIRECTORY "${ISOLATION_PARENT}")
        _reject("isolation parent is not a directory: ${ISOLATION_PARENT}")
    endif()
    get_filename_component(_parent_real "${ISOLATION_PARENT}" REALPATH)
    if(NOT _parent_real STREQUAL _expected_parent)
        _reject("isolation parent resolves to ${_parent_real}, expected ${_expected_parent}")
    endif()
endfunction()

if(EXISTS "${ISOLATION_PARENT}" OR IS_SYMLINK "${ISOLATION_PARENT}")
    _check_parent()
else()
    file(MAKE_DIRECTORY "${ISOLATION_PARENT}")
    _check_parent()
endif()

if(IS_SYMLINK "${ISOLATION_ROOT}")
    _reject("isolation root is a symlink: ${ISOLATION_ROOT}")
endif()
if(EXISTS "${ISOLATION_ROOT}")
    if(NOT IS_DIRECTORY "${ISOLATION_ROOT}")
        _reject("isolation root is not a directory: ${ISOLATION_ROOT}")
    endif()
    get_filename_component(_root_real "${ISOLATION_ROOT}" REALPATH)
    if(NOT _root_real STREQUAL "${_expected_parent}/${_name}")
        _reject("isolation root resolves to ${_root_real}, expected ${_expected_parent}/${_name}")
    endif()
    file(REMOVE_RECURSE "${ISOLATION_ROOT}")
endif()

file(MAKE_DIRECTORY "${ISOLATION_ROOT}/agent_workspace" "${ISOLATION_ROOT}/logs")

if(SEED_DOCS_FROM)
    if(NOT IS_DIRECTORY "${SEED_DOCS_FROM}")
        _reject("SEED_DOCS_FROM is not a directory: ${SEED_DOCS_FROM}")
    endif()
    file(COPY "${SEED_DOCS_FROM}/" DESTINATION "${ISOLATION_ROOT}/agent_workspace/docs")
endif()
