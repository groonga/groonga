# Copyright (C) 2012-2018  Brazil
# Copyright (C) 2018-2026  Sutou Kouhei <kou@clear-code.com>
#
# This library is free software; you can redistribute it and/or
# modify it under the terms of the GNU Lesser General Public
# License as published by the Free Software Foundation; either
# version 2.1 of the License, or (at your option) any later version.
#
# This library is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.
#
# You should have received a copy of the GNU Lesser General Public
# License along with this library; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA

# * Ubuntu 22.04: 3.22
cmake_minimum_required(VERSION 3.22)

message(STATUS "CMake: ${CMAKE_VERSION}")

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/base_version" GRN_VERSION)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/version.sh")
  file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.sh" GRN_VERSION_FULL)
else()
  if(NOT EXISTS "${CMAKE_CURRENT_BINARY_DIR}/version.sh")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git" AND EXISTS "/bin/sh")
      execute_process(COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/version-gen.sh"
                      WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    endif()
  endif()
  if(EXISTS "${CMAKE_CURRENT_BINARY_DIR}/version.sh")
    file(READ "${CMAKE_CURRENT_BINARY_DIR}/version.sh" GRN_VERSION_FULL)
  else()
    set(GRN_VERSION_FULL "${GRN_VERSION}")
  endif()
endif()
string(REGEX REPLACE "(^.*=|\n)" "" GRN_VERSION_FULL "${GRN_VERSION_FULL}")
string(REGEX REPLACE "^([^.]+)\\.([^.]+)\\.([^.-]+)$" "\\1" GRN_VERSION_MAJOR
                     "${GRN_VERSION}")
string(REGEX REPLACE "^([^.]+)\\.([^.]+)\\.([^.-]+)$" "\\2" GRN_VERSION_MINOR
                     "${GRN_VERSION}")
string(REGEX REPLACE "^([^.]+)\\.([^.]+)\\.([^.-]+)$" "\\3" GRN_VERSION_MICRO
                     "${GRN_VERSION}")
string(REGEX REPLACE "\\." "," GRN_VERSION_RC "${GRN_VERSION}")
string(REGEX REPLACE "-.*$" "" GRN_VERSION_RC "${GRN_VERSION_RC}")

# https://cmake.org/cmake/help/latest/policy/CMP0054.html
#
# Only interpret if() arguments as variables or keywords when unquoted.
if(POLICY CMP0054)
  cmake_policy(SET CMP0054 NEW)
endif()

# https://cmake.org/cmake/help/latest/policy/CMP0077.html
#
# option() honors normal variables.
cmake_policy(SET CMP0077 NEW)

# https://cmake.org/cmake/help/latest/policy/CMP0135.html
#
# When using the URL download method with the ExternalProject_Add()
# command, CMake 3.23 and below sets the timestamps of the extracted
# contents to the same as the timestamps in the archive. When the URL
# changes, the new archive is downloaded and extracted, but the
# timestamps of the extracted contents might not be newer than the
# previous contents. Anything that depends on the extracted contents
# might not be rebuilt, even though the contents may change.
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

# https://cmake.org/cmake/help/latest/policy/CMP0141.html
#
# MSVC debug information format flags are selected by an abstraction.
#
# This must be done BEFORE project().
if(POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  # For ccache
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT
      "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()

project(
  groonga
  VERSION "${GRN_VERSION}"
  DESCRIPTION "An Embeddable Fulltext Search Engine"
  LANGUAGES C CXX)
set(GRN_PROJECT_NAME "${PROJECT_NAME}")
set(GRN_PROJECT_LABEL "Groonga")

message(STATUS "CMAKE_SYSTEM_PROCESSOR: ${CMAKE_SYSTEM_PROCESSOR}")

if(NOT DEFINED CMAKE_C_STANDARD)
  set(CMAKE_C_STANDARD 99)
endif()
set(CMAKE_C_STANDARD_REQUIRED TRUE)
if(NOT DEFINED CMAKE_CXX_STANDARD OR CMAKE_CXX_STANDARD LESS 17)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

if("${CMAKE_SOURCE_DIR}" STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}")
  set(GRN_BUNDLED FALSE)
else()
  set(GRN_BUNDLED TRUE)
endif()

if(NOT GRN_BUNDLED)
  find_program(CCACHE ccache)
  if(CCACHE)
    if(NOT CMAKE_C_COMPILER_LAUNCHER)
      message(STATUS "Use ccache for compiling C: ${CCACHE}")
      set(CMAKE_C_COMPILER_LAUNCHER ${CCACHE})
    endif()
    if(NOT CMAKE_CXX_COMPILER_LAUNCHER)
      message(STATUS "Use ccache for compiling C++: ${CCACHE}")
      set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE})
    endif()
  endif()
endif()

if(MSVC)
  if(MSVC_VERSION LESS 1800)
    set(GRN_OLD_MSVC_MESSAGE "Groonga supports only MSVC 2013 or later")
    if(GRN_BUNDLED)
      message(STATUS ${GRN_OLD_MSVC_MESSAGE})
      return()
    else()
      message(FATAL_ERROR ${GRN_OLD_MSVC_MESSAGE})
    endif()
  endif()
endif()

if(CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
  set(GRN_C_COMPILER_GNU_LIKE TRUE)
else()
  set(GRN_C_COMPILER_GNU_LIKE FALSE)
endif()

include(CheckIncludeFile)
include(CheckIncludeFileCXX)
include(CheckFunctionExists)
include(CheckLibraryExists)
include(CheckSymbolExists)
include(CheckStructHasMember)
include(CheckCCompilerFlag)
include(CheckCXXCompilerFlag)
include(CheckCSourceCompiles)
include(CheckCXXSourceCompiles)
include(${CMAKE_CURRENT_SOURCE_DIR}/build/cmake_modules/ReadFileList.cmake)

include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

find_package(PkgConfig)

if(DEFINED GRN_EMBED)
  set(GRN_EMBED_DEFAULT ${GRN_EMBED})
elseif(WASI)
  # WASI doesn't support dynamic linking. So we must link all plugins
  # statically.
  set(GRN_EMBED_DEFAULT ON)
else()
  set(GRN_EMBED_DEFAULT OFF)
endif()
set(GRN_EMBED
    ${GRN_EMBED_DEFAULT}
    CACHE BOOL "Build as a static library to embed into an application")

# Register a plugin linked to libgroonga statically. "name" is a plugin
# name such as "functions/vector".
function(grn_add_embedded_plugin target name)
  set_property(
    TARGET grn_dependencies
    APPEND
    PROPERTY GRN_EMBEDDED_PLUGIN_TARGETS ${target})
  set_property(
    TARGET grn_dependencies
    APPEND
    PROPERTY GRN_EMBEDDED_PLUGIN_NAMES ${name})
endfunction()

# A plugin can't link to libgroonga for WASI because it's an
# executable. grn_plugin_dependencies has only the usage requirements
# of libgroonga.
if(WASI)
  set(GRN_PLUGIN_LIBGROONGA grn_plugin_dependencies)
else()
  set(GRN_PLUGIN_LIBGROONGA libgroonga)
endif()

set(GRN_INCLUDE_DIR "${CMAKE_INSTALL_INCLUDEDIR}/groonga")
set(GRN_INSTALL_CMAKE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/Groonga")
if(NOT DEFINED GRN_DATA_DIR)
  set(GRN_DATA_DIR "${CMAKE_INSTALL_DATADIR}/${GRN_PROJECT_NAME}")
endif()
set(GRN_CONFIG_DIR "${CMAKE_INSTALL_SYSCONFDIR}/${GRN_PROJECT_NAME}")
set(GRN_FULL_CONFIG_DIR "${CMAKE_INSTALL_FULL_SYSCONFDIR}/${GRN_PROJECT_NAME}")
set(GRN_CONFIG_PATH "${GRN_FULL_CONFIG_DIR}/${GRN_PROJECT_NAME}.conf")

set(GRN_LOG_PATH
    "${CMAKE_INSTALL_FULL_LOCALSTATEDIR}/log/${GRN_PROJECT_NAME}/${GRN_PROJECT_NAME}.log"
    CACHE FILEPATH "log file path")
set(GRN_DEFAULT_ENCODING
    "utf8"
    CACHE STRING "Groonga's default encoding")
set(GRN_DEFAULT_MATCH_ESCALATION_THRESHOLD
    0
    CACHE STRING "Groonga's default match escalation threshold")
set(GRN_DEFAULT_DOCUMENT_ROOT_BASE
    "html/admin"
    CACHE PATH "Groonga's default document root base path")
set(GRN_DEFAULT_RELATIVE_DOCUMENT_ROOT
    "${CMAKE_INSTALL_DATADIR}/${GRN_PROJECT_NAME}/${GRN_DEFAULT_DOCUMENT_ROOT_BASE}"
    CACHE PATH "Groonga's default relative document root")
set(GRN_DEFAULT_DOCUMENT_ROOT
    "${CMAKE_INSTALL_PREFIX}/${GRN_DATA_DIR}/${GRN_DEFAULT_DOCUMENT_ROOT_BASE}"
    CACHE PATH "Groonga's default document root")
set(GRN_DEFAULT_DB_KEY
    "auto"
    CACHE STRING "Groonga's default DB key management algorithm")
set(GRN_STACK_SIZE
    1024
    CACHE
      STRING
      "DANGER!!! Groonga's stack size. Normarlly, you should not change this variable."
)
set(GRN_LOCK_TIMEOUT
    900000
    CACHE STRING "timeout to acquire a lock.")
set(GRN_LOCK_WAIT_TIME_NANOSECOND
    1000000
    CACHE STRING "wait time in nanosecond to acquire a lock.")
set(GRN_RELATIVE_PLUGINS_DIR
    "${CMAKE_INSTALL_LIBDIR}/${GRN_PROJECT_NAME}/plugins")
set(GRN_PLUGINS_DIR "${CMAKE_INSTALL_PREFIX}/${GRN_RELATIVE_PLUGINS_DIR}")
set(GRN_PLUGIN_SUFFIX "${CMAKE_SHARED_MODULE_SUFFIX}")
set(GRN_RELATIVE_GGML_BACKENDS_DIR
    "${CMAKE_INSTALL_LIBDIR}/${GRN_PROJECT_NAME}/ggml")
set(GRN_GGML_BACKENDS_DIR
    "${CMAKE_INSTALL_PREFIX}/${GRN_RELATIVE_GGML_BACKENDS_DIR}")
set(GRN_DLL_FILENAME "libgroonga${CMAKE_SHARED_LIBRARY_SUFFIX}")
set(GRN_QUERY_EXPANDER_TSV_RELATIVE_SYNONYMS_FILE
    "${GRN_CONFIG_DIR}/synonyms.tsv")
set(GRN_QUERY_EXPANDER_TSV_SYNONYMS_FILE "${GRN_FULL_CONFIG_DIR}/synonyms.tsv")
set(GRN_RELATIVE_RUBY_SCRIPTS_DIR
    "${CMAKE_INSTALL_LIBDIR}/${GRN_PROJECT_NAME}/scripts/ruby")
set(GRN_RUBY_SCRIPTS_DIR
    "${CMAKE_INSTALL_PREFIX}/${GRN_RELATIVE_RUBY_SCRIPTS_DIR}")
set(GRN_RELATIVE_LANGUAGE_MODELS_DIR
    "${CMAKE_INSTALL_DATADIR}/${GRN_PROJECT_NAME}/language_models")
set(GRN_LANGUAGE_MODELS_DIR
    "${CMAKE_INSTALL_PREFIX}/${GRN_RELATIVE_LANGUAGE_MODELS_DIR}")

if(GRN_C_COMPILER_GNU_LIKE)
  set(GRN_C_COMPILE_FLAGS "${GRN_C_COMPILE_FLAGS} $<$<CONFIG:Debug>:-g3 -O0>")
  set(GRN_CXX_COMPILE_FLAGS
      "${GRN_CXX_COMPILE_FLAGS} $<$<CONFIG:Debug>:-g3 -O0>")
  set(GRN_C_COMPILE_FLAGS
      "${GRN_C_COMPILE_FLAGS} $<$<CONFIG:RelWithDebInfo>:-g3>")
  set(GRN_CXX_COMPILE_FLAGS
      "${GRN_CXX_COMPILE_FLAGS} $<$<CONFIG:RelWithDebInfo>:-g3>")
endif()

# /Ob1 is used with RelWithDebInfo by default but it's slower than /Ob2 which is
# the default with Release. We need performance with debug information.
if(MSVC)
  set(GRN_C_COMPILE_FLAGS
      "${GRN_C_COMPILE_FLAGS} $<$<CONFIG:RelWithDebInfo>:/Ob2>")
  set(GRN_CXX_COMPILE_FLAGS
      "${GRN_CXX_COMPILE_FLAGS} $<$<CONFIG:RelWithDebInfo>:/Ob2>")
endif()

macro(check_cflag flag)
  string(REGEX REPLACE "[-=]" "_" temporary_variable_name ${flag})
  string(TOUPPER "${temporary_variable_name}" temporary_variable_name)
  set(temporary_variable_name "CFLAG${temporary_variable_name}")
  check_c_compiler_flag(${flag} ${temporary_variable_name})
  if(${temporary_variable_name})
    set(GRN_C_COMPILE_FLAGS "${GRN_C_COMPILE_FLAGS} ${flag}")
  endif()
endmacro()

macro(check_cxxflag flag)
  string(REGEX REPLACE "[-=]" "_" temporary_variable_name ${flag})
  string(TOUPPER "${temporary_variable_name}" temporary_variable_name)
  set(temporary_variable_name "CXXFLAG${temporary_variable_name}")
  check_cxx_compiler_flag(${flag} ${temporary_variable_name})
  if(${temporary_variable_name})
    set(GRN_CXX_COMPILE_FLAGS "${GRN_CXX_COMPILE_FLAGS} ${flag}")
  endif()
endmacro()

macro(check_build_flag flag)
  check_cflag(${flag})
  check_cxxflag(${flag})
endmacro()

set(GRN_C_FLAGS_AVX "")
set(GRN_C_FLAGS_AVX2 "")
set(GRN_C_FLAGS_AVX512 "")
set(GRN_C_FLAGS_NEON64 "")
if(MSVC)
  if(CMAKE_SYSTEM_PROCESSOR STREQUAL "AMD64")
    set(GRN_SYSTEM_PROCESSOR "x86_64")
    set(GRN_C_FLAGS_AVX "/arch:AVX")
    set(GRN_C_FLAGS_AVX2 "/arch:AVX2")
    set(GRN_C_FLAGS_AVX512 "/arch:AVX512")
  elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "ARM64")
    set(GRN_SYSTEM_PROCESSOR "arm64")
    set(GRN_C_FLAGS_NEON64 "/arch:armv8.0")
  else()
    set(GRN_SYSTEM_PROCESSOR "unknown")
  endif()
else()
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
    set(GRN_SYSTEM_PROCESSOR "x86_64")
    check_c_compiler_flag("-mavx" GRN_HAVE_AVX_FLAG)
    if(GRN_HAVE_AVX_FLAG)
      set(GRN_C_FLAGS_AVX "-mavx")
    endif()
    check_c_compiler_flag("-mavx2" GRN_HAVE_AVX2_FLAG)
    if(GRN_HAVE_AVX2_FLAG)
      set(GRN_C_FLAGS_AVX2 "-mavx2")
    endif()
    check_c_compiler_flag("-mavx512cd" GRN_HAVE_AVX512CD_FLAG)
    check_c_compiler_flag("-mavx512dq" GRN_HAVE_AVX512DQ_FLAG)
    check_c_compiler_flag("-mavx512f" GRN_HAVE_AVX512F_FLAG)
    check_c_compiler_flag("-mavx512fp16" GRN_HAVE_AVX512FP16_FLAG)
    check_c_compiler_flag("-mavx512vnni" GRN_HAVE_AVX512VNNI_FLAG)
    check_c_compiler_flag("-mavx512vpopcntdq" GRN_HAVE_AVX512VPOPCNTDQ_FLAG)
    if(GRN_HAVE_AVX512CD_FLAG
       AND GRN_HAVE_AVX512DQ_FLAG
       AND GRN_HAVE_AVX512F_FLAG
       AND GRN_HAVE_AVX512FP16_FLAG
       AND GRN_HAVE_AVX512VNNI_FLAG
       AND GRN_HAVE_AVX512VPOPCNTDQ_FLAG)
      set(GRN_C_FLAGS_AVX512)
      string(APPEND GRN_C_FLAGS_AVX512 " -mavx512f")
      string(APPEND GRN_C_FLAGS_AVX512 " -mavx512fp16")
      string(APPEND GRN_C_FLAGS_AVX512 " -mavx512cd")
      string(APPEND GRN_C_FLAGS_AVX512 " -mavx512dq")
      string(APPEND GRN_C_FLAGS_AVX512 " -mavx512vnni")
      string(APPEND GRN_C_FLAGS_AVX512 " -mavx512vpopcntdq")
    endif()
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
    set(GRN_SYSTEM_PROCESSOR "arm64")
    check_c_compiler_flag("-march=armv8-a" GRN_HAVE_ARCH_ARMV8_A_FLAG)
    if(GRN_HAVE_ARCH_ARMV8_A_FLAG)
      set(GRN_C_FLAGS_NEON64 "-march=armv8-a")
    endif()
  else()
    set(GRN_SYSTEM_PROCESSOR "unknown")
  endif()
endif()

set(GRN_WITH_SIMD OFF)
if(GRN_C_FLAGS_AVX)
  message(STATUS "AVX flags: ${GRN_C_FLAGS_AVX}")
  set(GRN_WITH_SIMD_AVX ON)
  set(GRN_WITH_SIMD ON)
else()
  set(GRN_WITH_SIMD_AVX OFF)
endif()
if(GRN_C_FLAGS_AVX2)
  message(STATUS "AVX2 flags: ${GRN_C_FLAGS_AVX2}")
  set(GRN_WITH_SIMD_AVX2 ON)
  set(GRN_WITH_SIMD ON)
else()
  set(GRN_WITH_SIMD_AVX2 OFF)
endif()
if(GRN_C_FLAGS_AVX512)
  message(STATUS "AVX512 flags: ${GRN_C_FLAGS_AVX512}")
  set(GRN_WITH_SIMD_AVX512 ON)
  set(GRN_WITH_SIMD ON)
else()
  set(GRN_WITH_SIMD_AVX512 OFF)
endif()
if(GRN_C_FLAGS_NEON64)
  message(STATUS "NEON64 flags: ${GRN_C_FLAGS_NEON64}")
  set(GRN_WITH_SIMD_NEON64 ON)
  set(GRN_WITH_SIMD ON)
else()
  set(GRN_WITH_SIMD_NEON64 OFF)
endif()

if(GRN_C_COMPILER_GNU_LIKE)
  check_build_flag("-Wall")
  check_build_flag("-Wno-unused-but-set-variable")
  check_build_flag("-Wno-unused-parameter")
  check_cflag("-Wno-pointer-sign")
  check_build_flag("-Wfloat-equal")
  check_build_flag("-Wformat")
  check_build_flag("-Wno-format-truncation")
  check_build_flag("-Wstrict-aliasing=2")
  check_build_flag("-fno-strict-aliasing")
  check_build_flag("-Wno-disabled-optimization")
  check_build_flag("-Wpointer-arith")
  check_cflag("-Wbad-function-cast")
  check_build_flag("-Wwrite-strings")
  check_build_flag("-Wsign-compare")
  check_build_flag("-Wtype-limits")
  check_build_flag("-Wmissing-field-initializers")
  check_cflag("-Wno-declaration-after-statement")
  check_cxxflag("-fexceptions")
  check_cxxflag("-fimplicit-templates")
  check_cxxflag("-Wnon-virtual-dtor")
  check_build_flag("-Wsuggest-override")
  check_build_flag("-Wno-implicit-fallthrough")
  check_cflag("-Wno-frame-larger-than")
elseif(MSVC)
  # Enable warnings

  # unary minus operator applied to unsigned type, result still unsigned
  # https://docs.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-2-c4146
  string(APPEND GRN_C_COMPILE_FLAGS " /w24146")
  string(APPEND GRN_CXX_COMPILE_FLAGS " /w24146")

  # Disable warnings

  # 'operator': result of 32-bit shift implicitly converted to 64 bits (was 64-bit shift intended?)
  # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-3-c4334
  string(APPEND GRN_C_COMPILE_FLAGS " /wd4334")
  string(APPEND GRN_CXX_COMPILE_FLAGS " /wd4334")
endif()

option(GRN_WARN_CONVERSION "Enable -Wconversion" OFF)
if(GRN_WARN_CONVERSION)
  if(GRN_C_COMPILER_GNU_LIKE)
    check_build_flag("-Wconversion")
  elseif(MSVC)
    string(APPEND GRN_C_COMPILE_FLAGS " /W3")
    string(APPEND GRN_CXX_COMPILE_FLAGS " /W3")
    # 'argument' : conversion from 'type1' to 'type2', possible loss of data
    # https://docs.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-2-c4244
    string(APPEND GRN_C_COMPILE_FLAGS " /w24244")
    string(APPEND GRN_CXX_COMPILE_FLAGS " /w24244")
    # 'var' : conversion from 'size_t' to 'type', possible loss of data
    # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-3-c4267
    string(APPEND GRN_C_COMPILE_FLAGS " /w34267")
    string(APPEND GRN_CXX_COMPILE_FLAGS " /w34267")
  endif()
else()
  if(MSVC)
    # 'argument' : conversion from 'type1' to 'type2', possible loss of data
    # https://docs.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-2-c4244
    string(APPEND GRN_C_COMPILE_FLAGS " /wd4244")
    string(APPEND GRN_CXX_COMPILE_FLAGS " /wd4244")
    # 'var' : conversion from 'size_t' to 'type', possible loss of data
    # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-3-c4267
    string(APPEND GRN_C_COMPILE_FLAGS " /wd4267")
    string(APPEND GRN_CXX_COMPILE_FLAGS " /wd4267")
  endif()
endif()

if(WASI)
  # wasi-sdk 33 or later provides two C++ standard libraries: with C++
  # exceptions and without C++ exceptions. These flags are needed to
  # use the former. They must be used for both compiling and linking.
  set(GRN_WASI_EXCEPTION_FLAGS
      "-fwasm-exceptions -mllvm -wasm-use-legacy-eh=false")
  string(APPEND GRN_C_COMPILE_FLAGS " ${GRN_WASI_EXCEPTION_FLAGS}")
  string(APPEND GRN_CXX_COMPILE_FLAGS " ${GRN_WASI_EXCEPTION_FLAGS}")
  string(APPEND CMAKE_EXE_LINKER_FLAGS " -fwasm-exceptions -lunwind")
  # libgroonga.wasm exports only the C API. See GRN_API in lib/grn.h.
  set(CMAKE_C_VISIBILITY_PRESET hidden)
  set(CMAKE_CXX_VISIBILITY_PRESET hidden)
endif()

option(GRN_ALLOW_WARNING "allow warning." ON)
if(NOT GRN_ALLOW_WARNING)
  if(GRN_C_COMPILER_GNU_LIKE)
    set(GRN_C_COMPILE_FLAGS "${GRN_C_COMPILE_FLAGS} -Werror")
    set(GRN_CXX_COMPILE_FLAGS "${GRN_CXX_COMPILE_FLAGS} -Werror")
  elseif(MSVC)
    set(GRN_C_COMPILE_FLAGS "${GRN_C_COMPILE_FLAGS} /WX")
    set(GRN_CXX_COMPILE_FLAGS "${GRN_CXX_COMPILE_FLAGS} /WX")
  endif()
endif()

set(GRN_WITH_BFLOAT16
    "auto"
    CACHE STRING "Support bfloat16.")
# This uses volatile to ensure that conversion functions such as
# __truncsfbf2() and __extendbfsf2() are linked.
set(GRN_BFLOAT16_CHECK_SOURCE
    [=[
int
main(int argc, char **argv)
{
  volatile float value = argc;
  __bf16 value_bfloat16 = value;
  volatile float value_float = value_bfloat16;
  return value_float != value;
}
]=])
check_c_source_compiles("${GRN_BFLOAT16_CHECK_SOURCE}" GRN_C_HAVE_BFLOAT16)
check_cxx_source_compiles("${GRN_BFLOAT16_CHECK_SOURCE}" GRN_CXX_HAVE_BFLOAT16)
if(GRN_C_HAVE_BFLOAT16 AND GRN_CXX_HAVE_BFLOAT16)
  set(GRN_HAVE_BFLOAT16 TRUE)
else()
  set(GRN_HAVE_BFLOAT16 FALSE)
endif()
if(GRN_WITH_BFLOAT16 STREQUAL "yes")
  if(NOT GRN_HAVE_BFLOAT16)
    message(FATAL_ERROR "Compiler doesn't support bfloat16")
  endif()
elseif(GRN_WITH_BFLOAT16 STREQUAL "no")
  set(GRN_HAVE_BFLOAT16 FALSE)
endif()

option(GRN_WITH_WINDOWS_BACK_TRACE "enable back trace on Windows." ON)

add_library(grn_dependencies INTERFACE)

if(GRN_C_COMPILER_GNU_LIKE)
  set(_GNU_SOURCE TRUE)
endif()

if(CMAKE_C_BYTE_ORDER STREQUAL "BIG_ENDIAN")
  set(WORDS_BIGENDIAN TRUE)
endif()

macro(ac_check_headers header)
  string(REGEX REPLACE "[/.]" "_" output_variable_name ${header})
  string(TOUPPER "${output_variable_name}" output_variable_name)
  set(output_variable_name "HAVE_${output_variable_name}")
  check_include_file(${header} ${output_variable_name})
endmacro()

macro(ac_check_funcs function)
  string(TOUPPER "${function}" output_variable_name)
  set(output_variable_name "HAVE_${output_variable_name}")
  check_function_exists(${function} ${output_variable_name})
endmacro()

macro(ac_check_symbols symbol files)
  string(TOUPPER "${symbol}" output_variable_name)
  set(output_variable_name "HAVE_${output_variable_name}")
  check_symbol_exists(${symbol} ${files} ${output_variable_name})
endmacro()

macro(ac_check_lib library function)
  string(REGEX REPLACE "[/.]" "_" output_variable_base_name ${library})
  string(TOUPPER "${output_variable_base_name}" output_variable_base_name)
  set(output_variable_name "HAVE_LIB${output_variable_base_name}")
  set(location "${ARG2}")
  check_library_exists(${library} ${function} "${location}"
                       ${output_variable_name})
  if(${output_variable_name})
    target_link_libraries(grn_dependencies INTERFACE "${library}")
  endif()
endmacro()

include(build/ac_macros/check_headers.m4)
include(build/ac_macros/check_functions.m4)

ac_check_symbols(fpclassify math.h)
ac_check_lib(m fpclassify)

ac_check_lib(execinfo backtrace)
if(HAVE_LIBEXECINFO)
  set(HAVE_BACKTRACE TRUE)
else()
  ac_check_funcs(backtrace)
endif()
ac_check_lib(rt clock_gettime)
if(HAVE_LIBRT)
  set(HAVE_CLOCK_GETTIME TRUE)
endif()
if(NOT (CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "x86_64"
        OR CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^i[0-9]86$"))
  ac_check_lib(atomic __atomic_store_8)
endif()

check_struct_has_member("struct tm" "tm_gmtoff" "time.h"
                        HAVE_STRUCT_TM_TM_GMTOFF)

if(NOT WASI)
  find_package(Threads REQUIRED)
  if(WIN32)
    set(HAVE_PTHREAD_H FALSE)
  else()
    set(HAVE_PTHREAD_H ${CMAKE_USE_PTHREADS_INIT})
  endif()
endif()

option(GRN_WITH_NFKC "use NFKC based UTF8 normalization." ON)

option(GRN_WITH_MEMORY_DEBUG "use debug memory management" OFF)

option(GRN_WITH_UBSAN "Enable Undefined Behavior Sanitizer (UBSAN) checking"
       OFF)
if(GRN_WITH_UBSAN)
  # `-fno-sanitize=alignment` is needed to suppress alignment-related
  # sanitizer errors.
  # Enabling UBSAN with GCC without this flag produces excessive
  # misalignment errors.
  if(GRN_C_COMPILER_GNU_LIKE)
    set(GRN_UBSAN_FLAGS "-fsanitize=undefined -fno-sanitize=alignment,vptr")
    string(APPEND CMAKE_C_FLAGS " ${GRN_UBSAN_FLAGS}")
    string(APPEND CMAKE_CXX_FLAGS " ${GRN_UBSAN_FLAGS}")
    message(STATUS "UBSAN flags: ${GRN_UBSAN_FLAGS}")
  else()
    message(FATAL_ERROR "UBSAN support is available only for Clang and GCC")
  endif()
endif()

option(GRN_WITH_LTO "Enable link-time optimization" OFF)
if(GRN_WITH_LTO)
  include(CheckIPOSupported)
  check_ipo_supported(RESULT lto_supported OUTPUT lto_error)
  if(lto_supported)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
  else()
    message(FATAL_ERROR "LTO not supported: ${lto_error}")
  endif()
  check_build_flag("-Werror=odr")
endif()

if(WIN32)
  target_link_libraries(grn_dependencies INTERFACE dbghelp.lib)
  target_link_libraries(grn_dependencies INTERFACE psapi.lib)

  set(USE_SELECT TRUE)
else()
  ac_check_headers(sys/epoll.h)
  if(${HAVE_SYS_EPOLL_H})
    ac_check_funcs(epoll_create)
    if(${HAVE_EPOLL_CREATE})
      set(USE_EPOLL TRUE)
    endif()
  endif()

  if(NOT USE_EPOLL)
    ac_check_headers(sys/event.h)
    if(${HAVE_SYS_EVENT_H})
      ac_check_funcs(kevent)
      if(${HAVE_KEVENT})
        set(USE_KQUEUE TRUE)
      endif()
    endif()

    if(NOT USE_KQUEUE)
      ac_check_headers(poll.h)
      if(${HAVE_SYS_POLL_H})
        ac_check_funcs(poll)
        if(${HAVE_POLL})
          set(USE_POLL TRUE)
        endif()
      endif()

      if(NOT USE_POLL)
        ac_check_funcs(select)
        if(${HAVE_SELECT})
          set(USE_SELECT TRUE)
          ac_check_headers(sys/select.h)
        endif()

        if(NOT USE_SELECT)
          message(FATAL_ERROR "All epoll/kqueue/poll/select are missing")
        endif()
      endif()
    endif()
  endif()
endif()

option(GRN_WITH_APACHE_ARROW "use Apache Arrow" OFF)
if(GRN_WITH_APACHE_ARROW)
  find_package(Arrow REQUIRED)
  if(Arrow_VERSION VERSION_GREATER_EQUAL 21.0.0)
    find_package(ArrowCompute REQUIRED)
    target_link_libraries(grn_dependencies
                          INTERFACE ArrowCompute::arrow_compute_shared)
  else()
    target_link_libraries(grn_dependencies INTERFACE Arrow::arrow_shared)
  endif()
endif()

set(GRN_WITH_ZLIB
    "auto"
    CACHE STRING "Support data compression by zlib.")
if(NOT ${GRN_WITH_ZLIB} STREQUAL "no")
  # This is for building in MariaDB.
  if(TARGET zlib)
    target_link_libraries(grn_dependencies INTERFACE zlib)
    set(GRN_WITH_ZLIB TRUE)
  else()
    if(${GRN_WITH_ZLIB} STREQUAL "yes")
      find_package(ZLIB REQUIRED)
    else()
      find_package(ZLIB)
    endif()
    if(ZLIB_FOUND)
      target_link_libraries(grn_dependencies INTERFACE ZLIB::ZLIB)
    endif()
    set(GRN_WITH_ZLIB ${ZLIB_FOUND})
  endif()
endif()

include(FetchContent)
set(GRN_FETCH_CONTENT_COMMON_OPTIONS)
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.28)
  list(APPEND GRN_FETCH_CONTENT_COMMON_OPTIONS EXCLUDE_FROM_ALL TRUE)
endif()
macro(grn_prepare_fetchcontent)
  set(BUILD_SHARED_LIBS OFF)
  set(BUILD_STATIC_LIBS ON)
  set(BUILD_TESTING OFF)
  set(CMAKE_COMPILE_WARNING_AS_ERROR FALSE)
  set(CMAKE_EXPORT_NO_PACKAGE_REGISTRY TRUE)
  set(CMAKE_POSITION_INDEPENDENT_CODE TRUE)
  if(NOT GRN_ALLOW_WARNING)
    if(GRN_C_COMPILER_GNU_LIKE)
      string(APPEND CMAKE_C_FLAGS " -Werror")
      string(APPEND CMAKE_CXX_FLAGS " -Werror")
    elseif(MSVC)
      string(APPEND CMAKE_C_FLAGS " /WX")
      string(APPEND CMAKE_CXX_FLAGS " /WX")
    endif()
  endif()
endmacro()

include(ExternalProject)
set(GRN_EP_COMMON_OPTIONS
    LOG_DOWNLOAD
    TRUE
    LOG_UPDATE
    TRUE
    LOG_PATCH
    TRUE
    LOG_CONFIGURE
    TRUE
    LOG_BUILD
    TRUE
    LOG_INSTALL
    TRUE
    LOG_TEST
    TRUE
    LOG_MERGED_STDOUTERR
    TRUE
    LOG_OUTPUT_ON_FAILURE
    TRUE)

set(GRN_ZSTD_BUNDLED_VERSION "1.5.7")
set(GRN_ZSTD_BUNDLED_SHA256
    "eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3")
set(GRN_WITH_ZSTD
    "auto"
    CACHE STRING "Support data compression by Zstandard.")
if(NOT "${GRN_WITH_ZSTD}" STREQUAL "no")
  if("${GRN_WITH_ZSTD}" STREQUAL "bundled")
    set(Groongazstd_FOUND FALSE)
  else()
    if("${GRN_WITH_ZSTD}" STREQUAL "system")
      find_package(Groongazstd REQUIRED)
    else()
      find_package(Groongazstd)
    endif()
  endif()
  if(Groongazstd_FOUND)
    set(GRN_WITH_ZSTD TRUE)
    message(STATUS "Zstandard: system")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_zstd)
      set(ZSTD_SOURCE_BASE_NAME "zstd-${GRN_ZSTD_BUNDLED_VERSION}.tar.gz")
      set(ZSTD_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${ZSTD_SOURCE_BASE_NAME}")
      if(EXISTS ${ZSTD_SOURCE_LOCAL_PATH})
        set(ZSTD_SOURCE_URL ${ZSTD_SOURCE_LOCAL_PATH})
      else()
        set(ZSTD_SOURCE_URL
            "https://github.com/facebook/zstd/releases/download")
        string(APPEND ZSTD_SOURCE_URL "/v${GRN_ZSTD_BUNDLED_VERSION}")
        string(APPEND ZSTD_SOURCE_URL "/${ZSTD_SOURCE_BASE_NAME}")
      endif()
      fetchcontent_declare(
        zstd
        ${GRN_FETCH_CONTENT_COMMON_OPTIONS} SOURCE_SUBDIR "build/cmake"
        URL ${ZSTD_SOURCE_URL}
        URL_HASH "SHA256=${GRN_ZSTD_BUNDLED_SHA256}")
      grn_prepare_fetchcontent()
      set(ZSTD_BUILD_PROGRAMS OFF)
      set(ZSTD_BUILD_SHARED OFF)
      set(ZSTD_BUILD_STATIC ON)
      set(ZSTD_USE_STATIC_RUNTIME ON)
      fetchcontent_makeavailable(zstd)
      if(CMAKE_VERSION VERSION_LESS 3.28)
        set_property(DIRECTORY "${zstd_SOURCE_DIR}/build/cmake"
                     PROPERTY EXCLUDE_FROM_ALL TRUE)
      endif()
      set(ZSTD_INCLUDE_DIR
          "${zstd_SOURCE_DIR}/lib"
          PARENT_SCOPE)
      add_library(libzstd_headers INTERFACE)
      target_include_directories(
        libzstd_headers SYSTEM
        INTERFACE "$<BUILD_INTERFACE:${zstd_SOURCE_DIR}/lib>")
      target_link_libraries(grn_dependencies INTERFACE libzstd_headers)
      install(FILES "${zstd_SOURCE_DIR}/CHANGELOG" "${zstd_SOURCE_DIR}/COPYING"
                    "${zstd_SOURCE_DIR}/LICENSE" "${zstd_SOURCE_DIR}/README.md"
              DESTINATION "${GRN_DATA_DIR}/zstd")
    endfunction()
    grn_build_zstd()
    set(GRN_ZSTD_TARGET libzstd_static)
    set(GRN_WITH_BUNDLED_ZSTD TRUE)
    set(GRN_WITH_ZSTD TRUE)
    message(STATUS "Zstandard: (bundled)")
  endif()
  target_link_libraries(grn_dependencies INTERFACE ${GRN_ZSTD_TARGET})
else()
  set(GRN_WITH_ZSTD FALSE)
endif()

set(GRN_SIMDJSON_BUNDLED_VERSION "3.13.0")
set(GRN_SIMDJSON_BUNDLED_SHA256
    "07a1bb3587aac18fd6a10a83fe4ab09f1100ab39f0cb73baea1317826b9f9e0d")
set(GRN_WITH_SIMDJSON
    "auto"
    CACHE STRING "Support JSON processing by simdjson.")
if(NOT "${GRN_WITH_SIMDJSON}" STREQUAL "no")
  if("${GRN_WITH_SIMDJSON}" STREQUAL "bundled")
    set(simdjson_FOUND FALSE)
  else()
    if("${GRN_WITH_SIMDJSON}" STREQUAL "system")
      find_package(simdjson REQUIRED)
    else()
      find_package(simdjson)
    endif()
  endif()
  if(simdjson_FOUND)
    set(GRN_WITH_SIMDJSON TRUE)
    target_link_libraries(grn_dependencies INTERFACE simdjson::simdjson)
    message(STATUS "simdjson: (system)")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_simdjson)
      set(SIMDJSON_SOURCE_BASE_NAME
          "simdjson-${GRN_SIMDJSON_BUNDLED_VERSION}.tar.gz")
      set(SIMDJSON_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${SIMDJSON_SOURCE_BASE_NAME}")
      if(EXISTS ${SIMDJSON_SOURCE_LOCAL_PATH})
        set(SIMDJSON_SOURCE_URL ${SIMDJSON_SOURCE_LOCAL_PATH})
      else()
        set(SIMDJSON_SOURCE_URL
            "https://github.com/simdjson/simdjson/archive/refs/tags/")
        string(APPEND SIMDJSON_SOURCE_URL
               "v${GRN_SIMDJSON_BUNDLED_VERSION}.tar.gz")
      endif()
      fetchcontent_declare(
        simdjson
        ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
        URL ${SIMDJSON_SOURCE_URL}
        URL_HASH "SHA256=${GRN_SIMDJSON_BUNDLED_SHA256}")
      grn_prepare_fetchcontent()
      fetchcontent_makeavailable(simdjson)
      if(CMAKE_VERSION VERSION_LESS 3.28)
        set_property(DIRECTORY "${simdjson_SOURCE_DIR}"
                     PROPERTY EXCLUDE_FROM_ALL TRUE)
      endif()
      set(SIMDJSON_INCLUDE_DIR
          "${simdjson_SOURCE_DIR}/lib"
          PARENT_SCOPE)
      add_library(libsimdjson_headers INTERFACE)
      install(
        FILES "${simdjson_SOURCE_DIR}/AUTHORS"
              "${simdjson_SOURCE_DIR}/CONTRIBUTORS"
              "${simdjson_SOURCE_DIR}/LICENSE"
              "${simdjson_SOURCE_DIR}/README.md"
        DESTINATION "${GRN_DATA_DIR}/simdjson")
    endfunction()
    grn_build_simdjson()
    set(GRN_WITH_BUNDLED_SIMDJSON TRUE)
    set(GRN_WITH_SIMDJSON TRUE)
    target_link_libraries(grn_dependencies INTERFACE simdjson::simdjson)
    message(STATUS "simdjson: (bundled)")
  else()
    set(GRN_WITH_SIMDJSON FALSE)
  endif()
else()
  set(GRN_WITH_SIMDJSON FALSE)
endif()

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/bundled_rapidjson_version"
     GRN_BUNDLED_RAPIDJSON_VERSION)
string(STRIP "${GRN_BUNDLED_RAPIDJSON_VERSION}" GRN_BUNDLED_RAPIDJSON_VERSION)
set(GRN_RAPIDJSON_EP_VERSION ${GRN_BUNDLED_RAPIDJSON_VERSION})

set(GRN_WITH_RAPIDJSON
    "auto"
    CACHE STRING "Support JSON processing by RapidJSON.")
if(GRN_WITH_SIMDJSON)
  set(GRN_WITH_RAPIDJSON "no")
endif()
if(NOT "${GRN_WITH_RAPIDJSON}" STREQUAL "no")
  if("${GRN_WITH_RAPIDJSON}" STREQUAL "bundled")
    set(GroongaRapidJSON_FOUND FALSE)
  else()
    if("${GRN_WITH_RAPIDJSON}" STREQUAL "system")
      find_package(GroongaRapidJSON REQUIRED)
    else()
      find_package(GroongaRapidJSON)
    endif()
  endif()
  if(GroongaRapidJSON_FOUND)
    set(GRN_WITH_RAPIDJSON TRUE)
    message(STATUS "RapidJSON: system")
    target_link_libraries(grn_dependencies INTERFACE Groonga::RapidJSON)
  else()
    set(GRN_BUNDLED_RAPIDJSON_DIR
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/rapidjson-${GRN_BUNDLED_RAPIDJSON_VERSION}"
    )
    if(EXISTS ${GRN_BUNDLED_RAPIDJSON_DIR})
      set(RAPIDJSON_SOURCE_URL ${GRN_BUNDLED_RAPIDJSON_DIR})
    else()
      set(RAPIDJSON_SOURCE_URL
          "https://github.com/Tencent/rapidjson/archive/v${GRN_RAPIDJSON_EP_VERSION}.tar.gz"
      )
    endif()
    set(RAPIDJSON_PREFIX "${CMAKE_CURRENT_BINARY_DIR}/rapidjson-ep-install")
    set(RAPIDJSON_CMAKE_ARGS
        -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
        -DCMAKE_INSTALL_LIBDIR=${CMAKE_INSTALL_LIBDIR}
        -DCMAKE_INSTALL_PREFIX=${RAPIDJSON_PREFIX}
        -DRAPIDJSON_BUILD_DOC=OFF
        -DRAPIDJSON_BUILD_EXAMPLES=OFF
        -DRAPIDJSON_BUILD_TESTS=OFF)
    externalproject_add(
      rapidjson-ep
      ${GRN_EP_COMMON_OPTIONS}
      CMAKE_ARGS ${RAPIDJSON_CMAKE_ARGS}
      URL ${RAPIDJSON_SOURCE_URL})
    add_library(Groonga::RapidJSON INTERFACE IMPORTED)
    file(MAKE_DIRECTORY "${RAPIDJSON_PREFIX}/include")
    target_include_directories(
      Groonga::RapidJSON SYSTEM
      INTERFACE "$<BUILD_INTERFACE:${RAPIDJSON_PREFIX}/include>")
    add_dependencies(Groonga::RapidJSON rapidjson-ep)
    set(RAPIDJSON_SOURCE_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/rapidjson-ep-prefix/src/rapidjson-ep")
    install(
      FILES "${RAPIDJSON_SOURCE_DIR}/CHANGELOG.md"
            "${RAPIDJSON_SOURCE_DIR}/license.txt"
            "${RAPIDJSON_SOURCE_DIR}/readme.md"
      DESTINATION "${GRN_DATA_DIR}/rapidjson")
    set(GRN_WITH_RAPIDJSON TRUE)
    message(STATUS "RapidJSON: bundled")
    target_link_libraries(grn_dependencies INTERFACE Groonga::RapidJSON)
  endif()
else()
  set(GRN_WITH_RAPIDJSON FALSE)
endif()

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/bundled_mecab_version"
     GRN_BUNDLED_MECAB_VERSION)
string(STRIP "${GRN_BUNDLED_MECAB_VERSION}" GRN_BUNDLED_MECAB_VERSION)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/bundled_mecab_naist_jdic_version"
     GRN_BUNDLED_MECAB_NAIST_JDIC_VERSION)
string(STRIP "${GRN_BUNDLED_MECAB_NAIST_JDIC_VERSION}"
             GRN_BUNDLED_MECAB_NAIST_JDIC_VERSION)

set(GRN_WITH_BUNDLED_MECAB FALSE)
set(GRN_WITH_MECAB
    "auto"
    CACHE STRING "use MeCab for morphological analysis")
if(NOT "${GRN_WITH_MECAB}" STREQUAL "no")
  if(WIN32)
    find_path(MECAB_INCLUDE_DIR NAMES mecab.h)
    find_library(MECAB_LIBRARIES NAMES mecab)
  else()
    set(GRN_MECAB_CONFIG
        "mecab-config"
        CACHE FILEPATH "mecab-config path")
    find_program(GRN_MECAB_CONFIG_ABSOLUTE_PATH "${GRN_MECAB_CONFIG}")
    if(EXISTS "${GRN_MECAB_CONFIG_ABSOLUTE_PATH}")
      execute_process(
        COMMAND "${GRN_MECAB_CONFIG_ABSOLUTE_PATH}" --inc-dir
        OUTPUT_VARIABLE MECAB_INCLUDE_DIRS
        OUTPUT_STRIP_TRAILING_WHITESPACE)
      execute_process(
        COMMAND "${GRN_MECAB_CONFIG_ABSOLUTE_PATH}" --libs-only-L
        OUTPUT_VARIABLE MECAB_LIBRARY_DIRS
        OUTPUT_STRIP_TRAILING_WHITESPACE)
      find_library(
        MECAB_LIBRARIES
        NAMES mecab
        PATHS ${MECAB_LIBRARY_DIRS}
        NO_DEFAULT_PATH)
    endif()
  endif()
  if(MECAB_LIBRARIES)
    set(GRN_WITH_MECAB TRUE)
    add_library(libmecab INTERFACE IMPORTED)
    target_include_directories(libmecab SYSTEM INTERFACE ${MECAB_INCLUDE_DIR})
    target_link_libraries(libmecab INTERFACE ${MECAB_LIBRARIES})
    message(STATUS "MeCab: ${MECAB_LIBRARIES}")
  else()
    set(GRN_BUNDLED_MECAB_DIR
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/mecab-${GRN_BUNDLED_MECAB_VERSION}")
    if(EXISTS ${GRN_BUNDLED_MECAB_DIR})
      set(GRN_WITH_MECAB TRUE)
      set(GRN_WITH_BUNDLED_MECAB TRUE)
      message(STATUS "MeCab: (bundled)")
    else()
      if("${GRN_WITH_MECAB}" STREQUAL "yes")
        if(WIN32)
          message(
            FATAL_ERROR
              "No MeCab found: "
              "include directories: <${MECAB_INCLUDE_DIRS}>, "
              "library directories: <${MECAB_LIBRARY_DIRS}>")
        else()
          message(
            FATAL_ERROR
              "No MeCab found: "
              "include directories: <${MECAB_INCLUDE_DIRS}>, "
              "library directories: <${MECAB_LIBRARY_DIRS}>, "
              "mecab-config: <${GRN_MECAB_CONFIG_ABSOLUTE_PATH}>")
        endif()
      endif()
      set(GRN_WITH_MECAB FALSE)
      message(STATUS "No MeCab")
    endif()
  endif()
else()
  set(GRN_WITH_MECAB FALSE)
endif()

set(GRN_WITH_KYTEA
    "auto"
    CACHE STRING "use KyTea for morphological analysis")
if(NOT ${GRN_WITH_KYTEA} STREQUAL "no")
  if(PkgConfig_FOUND)
    pkg_check_modules(pkg_kytea kytea IMPORTED_TARGET)
  endif()
  if(pkg_kytea_FOUND)
    set(GRN_WITH_KYTEA TRUE)
    add_library(kytea ALIAS PkgConfig::pkg_kytea)
  else()
    if(${GRN_WITH_KYTEA} STREQUAL "yes")
      message(FATAL_ERROR "No KyTea found")
    endif()
    set(GRN_WITH_KYTEA FALSE)
  endif()
else()
  set(GRN_WITH_KYTEA FALSE)
endif()

set(GRN_LIBSTEMMER_BUNDLED_VERSION "3.2.1")
set(GRN_LIBSTEMMER_BUNDLED_SHA256
    "15f082325f4a9aa5402eaa4af4a97edcac2b5afe96267dde42797de3fc2949e3")
set(GRN_WITH_LIBSTEMMER
    "auto"
    CACHE STRING "use libstemmer for stemming token filter")
if(NOT "${GRN_WITH_LIBSTEMMER}" STREQUAL "no")
  if("${GRN_WITH_LIBSTEMMER}" STREQUAL "bundled")
    set(Groongalibstemmer_FOUND FALSE)
  else()
    # "yes" is for backward compatibility.
    if("${GRN_WITH_LIBSTEMMER}" STREQUAL "system" OR "${GRN_WITH_LIBSTEMMER}"
                                                     STREQUAL "yes")
      find_package(Groongalibstemmer REQUIRED)
    else()
      find_package(Groongalibstemmer)
    endif()
  endif()
  if(Groongalibstemmer_FOUND)
    set(GRN_WITH_LIBSTEMMER TRUE)
    message(STATUS "libstemmer: system")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_libstemmer)
      set(LIBSTEMMER_SOURCE_BASE_NAME
          "libstemmer_c-${GRN_LIBSTEMMER_BUNDLED_VERSION}.tar.gz")
      set(LIBSTEMMER_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${LIBSTEMMER_SOURCE_BASE_NAME}")
      if(EXISTS ${LIBSTEMMER_SOURCE_LOCAL_PATH})
        set(LIBSTEMMER_SOURCE_URL ${LIBSTEMMER_SOURCE_LOCAL_PATH})
      else()
        set(LIBSTEMMER_SOURCE_URL
            "https://snowballstem.org/dist/${LIBSTEMMER_SOURCE_BASE_NAME}")
      endif()
      fetchcontent_declare(
        libstemmer
        ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
        URL ${LIBSTEMMER_SOURCE_URL}
        URL_HASH "SHA256=${GRN_LIBSTEMMER_BUNDLED_SHA256}")
      fetchcontent_makeavailable(libstemmer)
      # We only need UTF-8 because TokenFilterStem only uses UTF-8.
      file(GLOB LIBSTEMMER_SOURCES
           "${libstemmer_SOURCE_DIR}/src_c/stem_UTF_8_*.c"
           "${libstemmer_SOURCE_DIR}/runtime/*.c")
      list(APPEND LIBSTEMMER_SOURCES
           "${libstemmer_SOURCE_DIR}/libstemmer/libstemmer_utf8.c")
      add_library(grn_libstemmer STATIC ${LIBSTEMMER_SOURCES})
      # We don't export libstemmer's symbols from our modules.
      set_target_properties(
        grn_libstemmer PROPERTIES POSITION_INDEPENDENT_CODE ON
                                  C_VISIBILITY_PRESET hidden)
      target_include_directories(
        grn_libstemmer SYSTEM
        PUBLIC "$<BUILD_INTERFACE:${libstemmer_SOURCE_DIR}/include>")
      add_library(Groonga::libstemmer ALIAS grn_libstemmer)
      install(
        FILES "${libstemmer_SOURCE_DIR}/COPYING" "${libstemmer_SOURCE_DIR}/NEWS"
              "${libstemmer_SOURCE_DIR}/README"
        DESTINATION "${GRN_DATA_DIR}/libstemmer")
    endfunction()
    grn_build_libstemmer()
    set(GRN_WITH_LIBSTEMMER TRUE)
    message(STATUS "libstemmer: (bundled)")
  else()
    set(GRN_WITH_LIBSTEMMER FALSE)
  endif()
else()
  set(GRN_WITH_LIBSTEMMER FALSE)
endif()

set(GRN_WITH_ZEROMQ
    "auto"
    CACHE STRING "use ZeroMQ for suggestion")
if(NOT ${GRN_WITH_ZEROMQ} STREQUAL "no")
  if(PkgConfig_FOUND)
    pkg_check_modules(pkg_libzmq libzmq IMPORTED_TARGET)
  endif()
  if(pkg_libzmq_FOUND)
    set(GRN_WITH_ZEROMQ TRUE)
    add_library(Groonga::zeromq ALIAS PkgConfig::pkg_libzmq)
  else()
    if(${GRN_WITH_ZEROMQ} STREQUAL "yes")
      message(FATAL_ERROR "No ZeroMQ found")
    endif()
    set(GRN_WITH_ZEROMQ FALSE)
  endif()
else()
  set(GRN_WITH_ZEROMQ FALSE)
endif()

set(GRN_WITH_LIBEVENT
    "auto"
    CACHE STRING "use libevent for suggestion")
if(NOT ${GRN_WITH_LIBEVENT} STREQUAL "no")
  if(PkgConfig_FOUND)
    pkg_check_modules(pkg_libevent libevent IMPORTED_TARGET)
  endif()
  if(pkg_libevent_FOUND)
    set(GRN_WITH_LIBEVENT TRUE)
    add_library(Groonga::libevent ALIAS PkgConfig::pkg_libevent)
  else()
    if(${GRN_WITH_LIBEVENT} STREQUAL "yes")
      message(FATAL_ERROR "No libevent found")
    endif()
    set(GRN_WITH_LIBEVENT FALSE)
  endif()
else()
  set(GRN_WITH_LIBEVENT FALSE)
endif()

set(GRN_MESSAGE_PACK_BUNDLED_VERSION "6.1.0")
set(GRN_MESSAGE_PACK_BUNDLED_SHA256
    "674119f1a85b5f2ecc4c7d5c2859edf50c0b05e0c10aa0df85eefa2c8c14b796")
set(GRN_WITH_BUNDLED_MESSAGE_PACK FALSE)
set(GRN_WITH_MESSAGE_PACK
    "auto"
    CACHE STRING "use MessagePack for suggestion, WAL and so on")
option(GRN_BUNDLED_MESSAGE_PACK_SHARED
       "Build bundled MessagePack as a shared library and install it" OFF)
if(NOT ${GRN_WITH_MESSAGE_PACK} STREQUAL "no")
  if("${GRN_WITH_MESSAGE_PACK}" STREQUAL "bundled")
    set(Groongamsgpackc_FOUND FALSE)
  else()
    if("${GRN_WITH_MESSAGE_PACK}" STREQUAL "system")
      find_package(Groongamsgpackc REQUIRED)
    else()
      find_package(Groongamsgpackc)
    endif()
  endif()
  if(Groongamsgpackc_FOUND)
    set(GRN_WITH_MESSAGE_PACK TRUE)
    target_link_libraries(grn_dependencies INTERFACE Groonga::msgpackc)
    if(NOT GRN_EMBED)
      install(FILES "cmake/FindGroongamsgpackc.cmake"
              DESTINATION "${GRN_INSTALL_CMAKE_DIR}")
    endif()
    message(STATUS "MessagePack: (system)")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_message_pack)
      set(MESSAGE_PACK_SOURCE_BASE_NAME
          "msgpack-c-${GRN_MESSAGE_PACK_BUNDLED_VERSION}.tar.gz")
      set(MESSAGE_PACK_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${MESSAGE_PACK_SOURCE_BASE_NAME}")
      if(EXISTS ${MESSAGE_PACK_SOURCE_LOCAL_PATH})
        set(MESSAGE_PACK_SOURCE_URL ${MESSAGE_PACK_SOURCE_LOCAL_PATH})
      else()
        set(MESSAGE_PACK_SOURCE_URL
            "https://github.com/msgpack/msgpack-c/releases/download")
        string(APPEND MESSAGE_PACK_SOURCE_URL
               "/c-${GRN_MESSAGE_PACK_BUNDLED_VERSION}")
        string(APPEND MESSAGE_PACK_SOURCE_URL
               "/${MESSAGE_PACK_SOURCE_BASE_NAME}")
      endif()
      set(FETCH_CONTENT_OPTIONS ${GRN_FETCH_CONTENT_COMMON_OPTIONS})
      if(GRN_BUNDLED_MESSAGE_PACK_SHARED)
        list(FIND FETCH_CONTENT_OPTIONS EXCLUDE_FROM_ALL EXCLUDE_FROM_ALL_INDEX)
        if(NOT EXCLUDE_FROM_ALL_INDEX EQUAL -1)
          # Remove EXCLUDE_FROM_ALL itself.
          list(REMOVE_AT FETCH_CONTENT_OPTIONS ${EXCLUDE_FROM_ALL_INDEX})
          # Remove EXCLUDE_FROM_ALL value (TRUE).
          list(REMOVE_AT FETCH_CONTENT_OPTIONS ${EXCLUDE_FROM_ALL_INDEX})
        endif()
      endif()
      fetchcontent_declare(
        msgpack-c
        ${FETCH_CONTENT_OPTIONS}
        URL ${MESSAGE_PACK_SOURCE_URL}
        URL_HASH "SHA256=${GRN_MESSAGE_PACK_BUNDLED_SHA256}")
      grn_prepare_fetchcontent()
      if(GRN_BUNDLED_MESSAGE_PACK_SHARED)
        set(BUILD_SHARED_LIBS ON)
      endif()
      set(MSGPACK_BUILD_EXAMPLES OFF)
      fetchcontent_makeavailable(msgpack-c)
      if(CMAKE_VERSION VERSION_LESS 3.28 AND NOT
                                             GRN_BUNDLED_MESSAGE_PACK_SHARED)
        set_property(DIRECTORY "${msgpack-c_SOURCE_DIR}"
                     PROPERTY EXCLUDE_FROM_ALL TRUE)
      endif()
      install(
        FILES "${msgpack-c_SOURCE_DIR}/AUTHORS"
              "${msgpack-c_SOURCE_DIR}/COPYING"
              "${msgpack-c_SOURCE_DIR}/ChangeLog"
              "${msgpack-c_SOURCE_DIR}/LICENSE_1_0.txt"
              "${msgpack-c_SOURCE_DIR}/NOTICE"
              "${msgpack-c_SOURCE_DIR}/README.md"
        DESTINATION "${GRN_DATA_DIR}/msgpack-c")
    endfunction()
    grn_build_message_pack()
    set(GRN_WITH_BUNDLED_MESSAGE_PACK TRUE)
    set(GRN_WITH_MESSAGE_PACK TRUE)
    target_link_libraries(grn_dependencies INTERFACE msgpack-c)
    add_library(Groonga::msgpackc ALIAS msgpack-c)
    message(STATUS "MessagePack: (bundled)")
  else()
    set(GRN_WITH_MESSAGE_PACK FALSE)
  endif()
else()
  set(GRN_WITH_MESSAGE_PACK FALSE)
endif()

set(GRN_OPENZL_BUNDLED_VERSION "0.3.0")
set(GRN_OPENZL_BUNDLED_SHA256
    "6e105e5c49187ebf63e0bf62fb3ecb22b628248c0bf55bd40ace434721f394f5")
set(GRN_WITH_OPENZL
    "auto"
    CACHE STRING "Support data compression by OpenZL.")
if(NOT "${GRN_WITH_OPENZL}" STREQUAL "no")
  if("${GRN_WITH_OPENZL}" STREQUAL "bundled")
    set(openzl_FOUND FALSE)
  else()
    if("${GRN_WITH_OPENZL}" STREQUAL "system")
      find_package(openzl REQUIRED)
    else()
      find_package(openzl)
    endif()
  endif()
  if(openzl_FOUND)
    set(GRN_WITH_OPENZL TRUE)
    target_link_libraries(grn_dependencies INTERFACE OpenZL::openzl)
    message(STATUS "OpenZL: system")
  elseif(
    NOT FETCHCONTENT_FULLY_DISCONNECTED
    AND CMAKE_VERSION VERSION_GREATER_EQUAL "3.24"
    AND NOT MSVC
    AND NOT MINGW)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...
    #
    # CMake >= 3.24 is required because OpenZL uses DOWNLOAD_EXTRACT_TIMESTAMP
    # and OVERRIDE_FIND_PACKAGE option internally.
    #
    # MSVC is not supported yet because OpenZL always builds its bundled zstd
    # via add_subdirectory(), which conflicts with Groonga's bundled zstd build.
    #
    # We need to use function to create a variable scope
    function(grn_build_openzl)
      set(OPENZL_SOURCE_BASE_NAME "openzl-${GRN_OPENZL_BUNDLED_VERSION}.tar.gz")
      set(OPENZL_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${OPENZL_SOURCE_BASE_NAME}")
      set(GRN_OPENZL_FETCH_CONTENT_SOURCE)
      if(EXISTS ${OPENZL_SOURCE_LOCAL_PATH})
        list(APPEND GRN_OPENZL_FETCH_CONTENT_SOURCE URL
             ${OPENZL_SOURCE_LOCAL_PATH})
      else()
        list(
          APPEND
          GRN_OPENZL_FETCH_CONTENT_SOURCE
          URL
          "https://github.com/facebook/openzl/archive/refs/tags/v${GRN_OPENZL_BUNDLED_VERSION}.tar.gz"
          URL_HASH
          "SHA256=${GRN_OPENZL_BUNDLED_SHA256}")
      endif()
      fetchcontent_declare(openzl ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
                                  ${GRN_OPENZL_FETCH_CONTENT_SOURCE})
      grn_prepare_fetchcontent()
      # We only need the OpenZL C library. Tools and CLI require xgboost
      # that is downloaded by git at configure time.
      set(OPENZL_BUILD_CLI OFF)
      set(OPENZL_BUILD_CPP OFF)
      set(OPENZL_BUILD_CUSTOM_PARSERS OFF)
      set(OPENZL_BUILD_EXAMPLES OFF)
      set(OPENZL_BUILD_TOOLS OFF)
      set(OPENZL_INSTALL OFF)
      fetchcontent_makeavailable(openzl)
      # openzl target exposes include directories of its bundled
      # dependencies such as lz4 and zstd. They shadow headers used by
      # Groonga such as xxhash.h. So we use only OpenZL's include
      # directories and link openzl without its usage requirements.
      add_library(grn_openzl INTERFACE)
      target_include_directories(
        grn_openzl INTERFACE "${openzl_SOURCE_DIR}/include"
                             "${openzl_BINARY_DIR}/include")
      target_link_libraries(grn_openzl INTERFACE $<LINK_ONLY:openzl>)
      if(GRN_C_COMPILER_GNU_LIKE)
        if(CMAKE_C_COMPILER_ID STREQUAL GNU)
          set(GRN_OPENZL_SUPPRESS_WARNINGS -Wno-conversion
                                           -Wno-format-nonliteral)
          target_compile_options(
            openzl
            PRIVATE $<$<COMPILE_LANGUAGE:C>:${GRN_OPENZL_SUPPRESS_WARNINGS}>
                    $<$<COMPILE_LANGUAGE:CXX>:${GRN_OPENZL_SUPPRESS_WARNINGS}>)
        endif()
        target_compile_options(
          openzl
          PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wno-declaration-after-statement>
                  $<$<COMPILE_LANGUAGE:C>:-Wno-frame-larger-than>
                  $<$<COMPILE_LANGUAGE:C>:-Wno-write-strings>)
        target_compile_options(
          lz4_static PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wno-frame-larger-than>)
      endif()
      if(CMAKE_VERSION VERSION_LESS 3.28)
        set_property(DIRECTORY "${openzl_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL
                                                               TRUE)
      endif()
      install(
        FILES "${openzl_SOURCE_DIR}/CHANGELOG" "${openzl_SOURCE_DIR}/LICENSE"
              "${openzl_SOURCE_DIR}/README.md"
        DESTINATION "${GRN_DATA_DIR}/openzl")
    endfunction()
    grn_build_openzl()
    target_link_libraries(grn_dependencies INTERFACE grn_openzl)
    set(GRN_WITH_BUNDLED_OPENZL TRUE)
    set(GRN_WITH_OPENZL TRUE)
    message(STATUS "OpenZL: (bundled)")
  else()
    set(GRN_WITH_OPENZL FALSE)
  endif()
else()
  set(GRN_WITH_OPENZL FALSE)
endif()

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/bundled_xxhash_version"
     GRN_BUNDLED_XXHASH_VERSION)
string(STRIP "${GRN_BUNDLED_XXHASH_VERSION}" GRN_BUNDLED_XXHASH_VERSION)
set(GRN_XXHASH_REQUIRED_VERSION "0.8.0")

set(GRN_WITH_BUNDLED_XXHASH FALSE)
set(GRN_WITH_XXHASH
    "auto"
    CACHE STRING "Support drilldown by hashed key with xxHash.")
if(NOT "${GRN_WITH_XXHASH}" STREQUAL "no")
  if("${GRN_WITH_XXHASH}" STREQUAL "bundled")
    set(GroongaxxHash_FOUND FALSE)
  else()
    if("${GRN_WITH_XXHASH}" STREQUAL "system")
      find_package(GroongaxxHash ${GRN_XXHASH_REQUIRED_VERSION} REQUIRED)
    else()
      find_package(GroongaxxHash ${GRN_XXHASH_REQUIRED_VERSION})
    endif()
  endif()
  if(GroongaxxHash_FOUND)
    set(GRN_WITH_XXHASH TRUE)
    target_link_libraries(grn_dependencies INTERFACE Groonga::xxhash)
  else()
    set(GRN_BUNDLED_XXHASH_DIR
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/xxHash-${GRN_BUNDLED_XXHASH_VERSION}"
    )
    if(EXISTS ${GRN_BUNDLED_XXHASH_DIR})
      set(GRN_WITH_BUNDLED_XXHASH TRUE)
      set(GRN_WITH_XXHASH TRUE)
      add_library(xxhash INTERFACE)
      target_include_directories(
        xxhash SYSTEM BEFORE
        INTERFACE "$<BUILD_INTERFACE:${GRN_BUNDLED_XXHASH_DIR}>")
      target_compile_definitions(xxhash INTERFACE XXH_INLINE_ALL)
      target_link_libraries(grn_dependencies INTERFACE xxhash)
      message(STATUS "xxHash: (bundled)")
      install(FILES "${GRN_BUNDLED_XXHASH_DIR}/LICENSE"
                    "${GRN_BUNDLED_XXHASH_DIR}/README.md"
              DESTINATION "${GRN_DATA_DIR}/xxhash")
    else()
      if(${GRN_WITH_XXHASH} STREQUAL "yes")
        message(FATAL_ERROR "No xxHash found")
      endif()
      set(GRN_WITH_XXHASH FALSE)
      message(STATUS "No xxHash")
    endif()
  endif()
else()
  set(GRN_WITH_XXHASH FALSE)
endif()

set(GRN_WITH_LIBEDIT
    "auto"
    CACHE STRING "Support command line editing in groonga command by libedit.")
if(NOT "${GRN_WITH_LIBEDIT}" STREQUAL "no")
  if("${GRN_WITH_LIBEDIT}" STREQUAL "system")
    find_package(Groongalibedit REQUIRED)
  else()
    find_package(Groongalibedit)
  endif()
  if(Groongalibedit_FOUND)
    set(GRN_WITH_LIBEDIT TRUE)
    message(STATUS "libedit: system")
  else()
    set(GRN_WITH_LIBEDIT FALSE)
  endif()
else()
  set(GRN_WITH_LIBEDIT FALSE)
endif()

# We need to find LZ4 after xxHash because bundled LZ4 includes its xxhash.h.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/bundled_lz4_version"
     GRN_BUNDLED_LZ4_VERSION)
string(STRIP "${GRN_BUNDLED_LZ4_VERSION}" GRN_BUNDLED_LZ4_VERSION)

set(GRN_WITH_BUNDLED_LZ4 FALSE)
set(GRN_WITH_LZ4
    "auto"
    CACHE STRING "Support data compression by LZ4.")
if(NOT "${GRN_WITH_LZ4}" STREQUAL "no")
  if("${GRN_WITH_LZ4}" STREQUAL "bundled")
    set(Groongalz4_FOUND FALSE)
  else()
    if("${GRN_WITH_LZ4}" STREQUAL "system")
      find_package(Groongalz4 REQUIRED)
    else()
      find_package(Groongalz4)
    endif()
  endif()
  if(Groongalz4_FOUND)
    set(GRN_WITH_LZ4 TRUE)
    target_link_libraries(grn_dependencies INTERFACE ${GRN_LZ4_TARGET})
  else()
    set(GRN_BUNDLED_LZ4_DIR
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/lz4-${GRN_BUNDLED_LZ4_VERSION}")
    if(EXISTS ${GRN_BUNDLED_LZ4_DIR})
      set(GRN_WITH_BUNDLED_LZ4 TRUE)
      set(GRN_WITH_LZ4 TRUE)
      add_subdirectory(vendor/lz4)
      set(GRN_LZ4_TARGET liblz4)
      target_link_libraries(grn_dependencies INTERFACE ${GRN_LZ4_TARGET})
      message(STATUS "LZ4: (bundled)")
    else()
      if("${GRN_WITH_LZ4}" STREQUAL "yes")
        message(FATAL_ERROR "No LZ4 found")
      endif()
      set(GRN_WITH_LZ4 FALSE)
      message(STATUS "No LZ4")
    endif()
  endif()
else()
  set(GRN_WITH_LZ4 FALSE)
endif()

set(GRN_CROARING_EP_VERSION "1.1.2")
set(GRN_WITH_ROARING_BITMAPS
    "no"
    CACHE STRING "Support posting compression by roaring bitmaps.")
if(NOT "${GRN_WITH_ROARING_BITMAPS}" STREQUAL "no")
  if("${GRN_WITH_ROARING_BITMAPS}" STREQUAL "bundled")
    set(roaring_FOUND FALSE)
  else()
    if("${GRN_WITH_ROARING_BITMAPS}" STREQUAL "system")
      find_package(roaring REQUIRED)
    else()
      find_package(roaring)
    endif()
  endif()
  if(roaring_FOUND)
    set(GRN_WITH_ROARING_BITMAPS TRUE)
    target_link_libraries(grn_dependencies INTERFACE roaring::roaring)
    message(STATUS "Roaring bitmaps: system")
  else()
    set(CROARING_PREFIX "${CMAKE_CURRENT_BINARY_DIR}/croaring-ep-install")
    set(CROARING_STATIC_LIBRARY "${CROARING_PREFIX}/${CMAKE_INSTALL_LIBDIR}")
    string(APPEND CROARING_STATIC_LIBRARY "/${CMAKE_STATIC_LIBRARY_PREFIX}")
    string(APPEND CROARING_STATIC_LIBRARY "roaring")
    string(APPEND CROARING_STATIC_LIBRARY "${CMAKE_STATIC_LIBRARY_SUFFIX}")
    set(CROARING_CMAKE_ARGS
        -DBUILD_SHARED_LIBS=OFF
        -DBUILD_TESTING=OFF
        -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
        -DCMAKE_INSTALL_LIBDIR=${CMAKE_INSTALL_LIBDIR}
        -DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>
        -DENABLE_ROARING_TESTS=OFF)
    set(CROARING_SOURCE_BASE_NAME "CRoaring-${GRN_CROARING_EP_VERSION}.tar.gz")
    set(CROARING_SOURCE_LOCAL_PATH
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${CROARING_SOURCE_BASE_NAME}")
    if(EXISTS ${CROARING_SOURCE_LOCAL_PATH})
      set(CROARING_SOURCE_URL ${CROARING_SOURCE_LOCAL_PATH})
    else()
      set(CROARING_SOURCE_URL
          "https://github.com/RoaringBitmap/CRoaring/archive/refs/tags/")
      string(APPEND CROARING_SOURCE_URL "/v${GRN_CROARING_EP_VERSION}.tar.gz")
    endif()
    externalproject_add(
      croaring-ep
      ${GRN_EP_COMMON_OPTIONS}
      BUILD_BYPRODUCTS ${CROARING_STATIC_LIBRARY}
      CMAKE_ARGS ${CROARING_CMAKE_ARGS}
      INSTALL_DIR ${CROARING_PREFIX}
      URL ${CROARING_SOURCE_URL})
    file(MAKE_DIRECTORY "${CROARING_PREFIX}/include")
    add_library(roaring STATIC IMPORTED)
    set_target_properties(
      roaring
      PROPERTIES IMPORTED_LOCATION ${CROARING_STATIC_LIBRARY}
                 INTERFACE_INCLUDE_DIRECTORIES "${CROARING_PREFIX}/include")
    add_dependencies(roaring croaring-ep)
    set(CROARING_SOURCE_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/croaring-ep-prefix/src/croaring-ep")
    install(
      FILES "${CROARING_SOURCE_DIR}/AUTHORS" "${CROARING_SOURCE_DIR}/LICENSE"
            "${CROARING_SOURCE_DIR}/README.md"
      DESTINATION "${GRN_DATA_DIR}/croaring")
    set(GRN_WITH_CROARING TRUE)
    target_link_libraries(grn_dependencies INTERFACE roaring)
    message(STATUS "Roaring bitmaps: ${CROARING_STATIC_LIBRARY} (bundled)")
  endif()
else()
  set(GRN_WITH_ROARING_BITMAPS FALSE)
endif()

set(GRN_BLOSC_REQUIRED_VERSION "2.10.0")
set(GRN_BLOSC_BUNDLED_VERSION "2.13.2")
set(GRN_BLOSC_BUNDLED_SHA256
    "f2adcd9615f138d1bb16dc27feadab1bb1eab01d77e5e2323d14ad4ca8c3ca21")
set(GRN_WITH_BLOSC
    "no"
    CACHE STRING "Support column compression by Blosc.")
if(NOT "${GRN_WITH_BLOSC}" STREQUAL "no")
  if("${GRN_WITH_BLOSC}" STREQUAL "bundled")
    set(Blosc2_FOUND FALSE)
  else()
    find_package(Blosc2)
    if(Blosc2_FOUND AND Blosc2_VERSION VERSION_LESS GRN_BLOSC_REQUIRED_VERSION)
      set(Blosc2_FOUND FALSE)
    endif()
    if(NOT Blosc2_FOUND AND "${GRN_WITH_BLOSC}" STREQUAL "system")
      message(FATAL_ERROR "Blosc >= ${GRN_BLOSC_REQUIRED_VERSION} not found")
    endif()
  endif()
  if(Blosc2_FOUND)
    set(GRN_WITH_BLOSC TRUE)
    target_link_libraries(grn_dependencies INTERFACE Blosc2::blosc2_shared)
    message(STATUS "Blosc: system")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_blosc)
      set(BLOSC_SOURCE_BASE_NAME "c-blosc2-${GRN_BLOSC_BUNDLED_VERSION}.tar.gz")
      set(BLOSC_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${BLOSC_SOURCE_BASE_NAME}")
      if(EXISTS ${BLOSC_SOURCE_LOCAL_PATH})
        set(BLOSC_SOURCE_URL ${BLOSC_SOURCE_LOCAL_PATH})
      else()
        set(BLOSC_SOURCE_URL
            "https://github.com/Blosc/c-blosc2/archive/refs/tags")
        string(APPEND BLOSC_SOURCE_URL "/v${GRN_BLOSC_BUNDLED_VERSION}.tar.gz")
      endif()
      fetchcontent_declare(
        blosc
        ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
        URL ${BLOSC_SOURCE_URL}
        URL_HASH "SHA256=${GRN_BLOSC_BUNDLED_SHA256}")
      grn_prepare_fetchcontent()
      set(BUILD_BENCHMARKS OFF)
      set(BUILD_EXAMPLES OFF)
      set(BUILD_FUZZERS OFF)
      set(BUILD_TESTS OFF)
      set(PREFER_EXTERNAL_LZ4 ON)
      if(GRN_WITH_LZ4)
        set(LZ4_INCLUDE_DIR
            "$<TARGET_PROPERTY:${GRN_LZ4_TARGET},INTERFACE_INCLUDE_DIRECTORIES>"
        )
        if(GRN_WITH_BUNDLED_LZ4)
          if(MSVC)
            if(CMAKE_VERSION VERSION_LESS "3.27")
              message(
                FATAL_ERROR
                  "CMake 3.27 or later is required for bundled LZ4 and bundled Blosc"
              )
            endif()
            # Because we use shared library for now. We may want to use
            # static library for LZ4 like Zstandard.
            set(LZ4_LIBRARY "$<TARGET_IMPORT_FILE:${GRN_LZ4_TARGET}>")
          else()
            set(LZ4_LIBRARY "$<TARGET_FILE:${GRN_LZ4_TARGET}>")
          endif()
        else()
          set(LZ4_LIBRARY
              "$<TARGET_PROPERTY:${GRN_LZ4_TARGET},INTERFACE_LINK_LIBRARIES>")
        endif()
      endif()
      set(PREFER_EXTERNAL_ZLIB ON)
      set(PREFER_EXTERNAL_ZSTD ON)
      if(GRN_WITH_ZSTD)
        if(GRN_WITH_BUNDLED_ZSTD)
          set(ZSTD_LIBRARY "$<TARGET_FILE:${GRN_ZSTD_TARGET}>")
        else()
          set(ZSTD_INCLUDE_DIR
              "$<TARGET_PROPERTY:${GRN_ZSTD_TARGET},INTERFACE_INCLUDE_DIRECTORIES>"
          )
          set(ZSTD_LIBRARY
              "$<TARGET_PROPERTY:${GRN_ZSTD_TARGET},INTERFACE_LINK_LIBRARIES>")
        endif()
      endif()
      fetchcontent_makeavailable(blosc)
      if(CMAKE_VERSION VERSION_LESS 3.28)
        set_property(DIRECTORY ${blosc_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL
                                                            TRUE)
      endif()
      target_include_directories(
        blosc2_static SYSTEM
        INTERFACE "$<BUILD_INTERFACE:${blosc_SOURCE_DIR}/include>")
      install(
        FILES "${blosc_SOURCE_DIR}/LICENSE.txt"
              "${blosc_SOURCE_DIR}/LICENSES/BITSHUFFLE.txt"
              "${blosc_SOURCE_DIR}/LICENSES/FASTLZ.txt"
              "${blosc_SOURCE_DIR}/README.rst"
        DESTINATION "${GRN_DATA_DIR}/c-blosc2")
    endfunction()
    grn_build_blosc()
    set(GRN_WITH_BLOSC TRUE)
    target_link_libraries(grn_dependencies INTERFACE blosc2_static)
    message(STATUS "Blosc: bundled")
  else()
    set(GRN_WITH_BLOSC FALSE)
  endif()
else()
  set(GRN_WITH_BLOSC FALSE)
endif()

set(GRN_XSIMD_BUNDLED_VERSION "14.0.0")
set(GRN_XSIMD_BUNDLED_SHA256
    "17de0236954955c10c09d6938d4c5f3a3b92d31be5dadd1d5d09fc1b15490dce")
set(GRN_WITH_XSIMD
    "auto"
    CACHE STRING "Support SIMD by xsimd.")
if(NOT GRN_WITH_SIMD)
  set(GRN_WITH_XSIMD "no")
endif()
if(NOT "${GRN_WITH_XSIMD}" STREQUAL "no")
  if("${GRN_WITH_XSIMD}" STREQUAL "bundled")
    set(xsimd_FOUND FALSE)
  else()
    if("${GRN_WITH_XSIMD}" STREQUAL "system")
      find_package(xsimd REQUIRED)
    else()
      find_package(xsimd)
    endif()
  endif()
  if(xsimd_FOUND)
    set(GRN_WITH_XSIMD TRUE)
    target_link_libraries(grn_dependencies INTERFACE xsimd)
    message(STATUS "xsimd: system")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_xsimd)
      set(XSIMD_SOURCE_BASE_NAME "xsimd-${GRN_XSIMD_BUNDLED_VERSION}.tar.gz")
      set(XSIMD_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${XSIMD_SOURCE_BASE_NAME}")
      if(EXISTS ${XSIMD_SOURCE_LOCAL_PATH})
        set(XSIMD_SOURCE_URL ${XSIMD_SOURCE_LOCAL_PATH})
      else()
        set(XSIMD_SOURCE_URL
            "https://github.com/xtensor-stack/xsimd/archive/refs/tags")
        string(APPEND XSIMD_SOURCE_URL "/${GRN_XSIMD_BUNDLED_VERSION}.tar.gz")
      endif()
      fetchcontent_declare(
        xsimd
        ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
        URL ${XSIMD_SOURCE_URL}
        URL_HASH "SHA256=${GRN_XSIMD_BUNDLED_SHA256}")
      grn_prepare_fetchcontent()
      set(BUILD_BENCHMARKS OFF)
      set(BUILD_EXAMPLES OFF)
      set(BUILD_TESTS OFF)
      fetchcontent_makeavailable(xsimd)
      if(CMAKE_VERSION VERSION_LESS 3.28)
        set_property(DIRECTORY ${xsimd_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL
                                                            TRUE)
      endif()
      target_include_directories(
        xsimd SYSTEM INTERFACE "$<BUILD_INTERFACE:${xsimd_SOURCE_DIR}/include>")
      install(FILES "${xsimd_SOURCE_DIR}/LICENSE"
                    "${xsimd_SOURCE_DIR}/README.md"
              DESTINATION "${GRN_DATA_DIR}/xsimd")
    endfunction()
    grn_build_xsimd()
    set(GRN_WITH_XSIMD TRUE)
    target_link_libraries(grn_dependencies INTERFACE xsimd)
    message(STATUS "xsimd: bundled")
  else()
    set(GRN_WITH_XSIMD FALSE)
  endif()
else()
  set(GRN_WITH_XSIMD FALSE)
endif()

set(GRN_SIMSIMD_BUNDLED_VERSION "3.8.0")
set(GRN_SIMSIMD_BUNDLED_SHA256
    "e1213104f63ecf107bd2a15d63d29bb2241d8571b11702dd07dd0812c1b600bf")
option(GRN_WITH_SIMSIMD "Use SimSIMD for similarity distance functions." OFF)
if(GRN_WITH_SIMSIMD)
  # We need to use function to create a variable scope
  function(grn_build_simsimd)
    set(SIMSIMD_SOURCE_BASE_NAME
        "simsimd-${GRN_SIMSIMD_BUNDLED_VERSION}.tar.gz")
    set(SIMSIMD_SOURCE_LOCAL_PATH
        "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${SIMSIMD_SOURCE_BASE_NAME}")
    if(EXISTS ${SIMSIMD_SOURCE_LOCAL_PATH})
      set(SIMSIMD_SOURCE_URL ${SIMSIMD_SOURCE_LOCAL_PATH})
    else()
      set(SIMSIMD_SOURCE_URL
          "https://github.com/ashvardanian/SimSIMD/archive/refs/tags")
      string(APPEND SIMSIMD_SOURCE_URL
             "/v${GRN_SIMSIMD_BUNDLED_VERSION}.tar.gz")
    endif()
    fetchcontent_declare(
      simsimd
      ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
      URL ${SIMSIMD_SOURCE_URL}
      URL_HASH "SHA256=${GRN_SIMSIMD_BUNDLED_SHA256}")
    grn_prepare_fetchcontent()
    fetchcontent_makeavailable(simsimd)
    if(CMAKE_VERSION VERSION_LESS 3.28)
      set_property(DIRECTORY ${simsimd_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL
                                                            TRUE)
    endif()
    install(FILES "${simsimd_SOURCE_DIR}/LICENSE"
                  "${simsimd_SOURCE_DIR}/README.md"
            DESTINATION "${GRN_DATA_DIR}/simsimd")
  endfunction()
  grn_build_simsimd()
  target_link_libraries(grn_dependencies INTERFACE simsimd)
  message(STATUS "SimSIMD: bundled")
endif()

if(NOT (GRN_WITH_XSIMD OR GRN_WITH_SIMSIMD))
  set(GRN_WITH_SIMD OFF)
  set(GRN_WITH_SIMD_AVX OFF)
  set(GRN_WITH_SIMD_AVX2 OFF)
  set(GRN_WITH_SIMD_AVX512 OFF)
  set(GRN_WITH_SIMD_NEON64 OFF)
endif()

set(GRN_H3_BUNDLED_VERSION "4.1.0")
set(GRN_H3_BUNDLED_SHA256
    "ec99f1f5974846bde64f4513cf8d2ea1b8d172d2218ab41803bf6a63532272bc")
set(GRN_WITH_H3
    "auto"
    CACHE STRING "Use H3 for geospatial index.")
set(GRN_WITH_H3_BUNDLED FALSE)
if(NOT "${GRN_WITH_H3}" STREQUAL "no")
  if("${GRN_WITH_H3}" STREQUAL "bundled")
    set(h3_FOUND FALSE)
  else()
    if("${GRN_WITH_H3}" STREQUAL "system")
      find_package(h3 REQUIRED)
    else()
      find_package(h3)
    endif()
  endif()
  if(h3_FOUND)
    set(GRN_WITH_H3 TRUE)
    target_link_libraries(grn_dependencies INTERFACE h3::h3)
    message(STATUS "H3: system")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_h3)
      set(H3_SOURCE_BASE_NAME "h3-${GRN_H3_BUNDLED_VERSION}.tar.gz")
      set(H3_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${H3_SOURCE_BASE_NAME}")
      if(EXISTS ${H3_SOURCE_LOCAL_PATH})
        set(H3_SOURCE_URL ${H3_SOURCE_LOCAL_PATH})
      else()
        set(H3_SOURCE_URL "https://github.com/uber/h3/archive/refs/tags")
        string(APPEND H3_SOURCE_URL "/v${GRN_H3_BUNDLED_VERSION}.tar.gz")
      endif()
      fetchcontent_declare(
        h3
        ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
        URL ${H3_SOURCE_URL}
        URL_HASH "SHA256=${GRN_H3_BUNDLED_SHA256}")
      grn_prepare_fetchcontent()
      if(MSVC)
        # 'operation' : different 'modifier' qualifiers
        # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-1-c4090
        string(APPEND CMAKE_C_FLAGS " /wd4090")
        string(APPEND CMAKE_CXX_FLAGS " /wd4090")
        # 'argument' : conversion from 'type1' to 'type2', possible loss of data
        # https://docs.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-2-c4244
        string(APPEND CMAKE_C_FLAGS " /wd4244")
        string(APPEND CMAKE_CXX_FLAGS " /wd4244")
        # 'operator' : signed integral constant overflow
        # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-2-c4307
        string(APPEND CMAKE_C_FLAGS " /wd4307")
        string(APPEND CMAKE_CXX_FLAGS " /wd4307")
      elseif(GRN_C_COMPILER_GNU_LIKE)
        string(APPEND CMAKE_C_FLAGS_DEBUG " -Wno-declaration-after-statement")
        string(APPEND CMAKE_C_FLAGS_RELWITHDEBINFO
               " -Wno-declaration-after-statement")
      endif()
      set(BUILD_BENCHMARKS OFF)
      set(BUILD_FILTERS OFF)
      set(BUILD_FUZZERS OFF)
      set(BUILD_GENERATORS OFF)
      set(BUILD_SHARED_LIBS OFF)
      set(ENABLE_DOCS OFF)
      set(ENABLE_FORMAT OFF)
      set(ENABLE_LINTING OFF)
      fetchcontent_makeavailable(h3)
      if(CMAKE_VERSION VERSION_LESS 3.28)
        set_property(DIRECTORY ${h3_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL TRUE)
      endif()
      install(FILES "${h3_SOURCE_DIR}/CHANGELOG.md" "${h3_SOURCE_DIR}/LICENSE"
                    "${h3_SOURCE_DIR}/NOTICE" "${h3_SOURCE_DIR}/README.md"
              DESTINATION "${GRN_DATA_DIR}/h3")
    endfunction()
    grn_build_h3()
    target_link_libraries(grn_dependencies INTERFACE h3)
    set(GRN_WITH_H3_BUNDLED TRUE)
    message(STATUS "H3: bundled")
  else()
    set(GRN_WITH_H3 FALSE)
  endif()
else()
  set(GRN_WITH_H3 FALSE)
endif()

set(GRN_LLAMA_CPP_BUNDLED_VERSION "b8263")
set(GRN_LLAMA_CPP_BUNDLED_SHA256
    "53ae7042f70c577a6fbd32a3a44a5ecd0ff043fa29da83b76706dbb36c58dbdf")
set(GRN_WITH_LLAMA_CPP
    "auto"
    CACHE STRING "Use llama.cpp for LLM.")
set(GRN_WITH_LLAMA_CPP_BUNDLED FALSE)
if(NOT "${GRN_WITH_LLAMA_CPP}" STREQUAL "no")
  if("${GRN_WITH_LLAMA_CPP}" STREQUAL "bundled")
    set(llama_FOUND FALSE)
  else()
    if("${GRN_WITH_LLAMA_CPP}" STREQUAL "system")
      find_package(llama REQUIRED)
    else()
      find_package(llama)
    endif()
  endif()
  if(llama_FOUND)
    set(GRN_WITH_LLAMA_CPP TRUE)
    target_link_libraries(grn_dependencies INTERFACE llama)
    message(STATUS "llama.cpp: system")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_llama_cpp)
      set(LLAMA_CPP_SOURCE_BASE_NAME
          "llama.cpp-${GRN_LLAMA_CPP_BUNDLED_VERSION}.tar.gz")
      set(LLAMA_CPP_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${LLAMA_CPP_SOURCE_BASE_NAME}")
      if(EXISTS ${LLAMA_CPP_SOURCE_LOCAL_PATH})
        set(LLAMA_CPP_SOURCE_URL ${LLAMA_CPP_SOURCE_LOCAL_PATH})
      else()
        set(LLAMA_CPP_SOURCE_URL
            "https://github.com/ggerganov/llama.cpp/archive/refs/tags")
        string(APPEND LLAMA_CPP_SOURCE_URL
               "/${GRN_LLAMA_CPP_BUNDLED_VERSION}.tar.gz")
      endif()
      fetchcontent_declare(
        llama_cpp
        ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
        URL ${LLAMA_CPP_SOURCE_URL}
        URL_HASH "SHA256=${GRN_LLAMA_CPP_BUNDLED_SHA256}")
      grn_prepare_fetchcontent()
      if(MSVC)
        # 'identifier' : macro redefinition
        # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-1-c4005
        string(APPEND CMAKE_C_FLAGS " /wd4005")
        string(APPEND CMAKE_CXX_FLAGS " /wd4005")
        # 'identifier': unreferenced local variable
        # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-3-c4101
        string(APPEND CMAKE_C_FLAGS " /wd4101")
        string(APPEND CMAKE_CXX_FLAGS " /wd4101")
        # 'argument' : conversion from 'type1' to 'type2', possible loss of data
        # https://docs.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-2-c4244
        string(APPEND CMAKE_C_FLAGS " /wd4244")
        string(APPEND CMAKE_CXX_FLAGS " /wd4244")
        # 'var' : conversion from 'size_t' to 'type', possible loss of data
        # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-3-c4267
        string(APPEND CMAKE_C_FLAGS " /wd4267")
        string(APPEND CMAKE_CXX_FLAGS " /wd4267")
        # 'conversion': truncation from 'type1' to 'type2'
        # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-1-c4305
        string(APPEND CMAKE_C_FLAGS " /wd4305")
        string(APPEND CMAKE_CXX_FLAGS " /wd4305")
        # 'operation' : unsafe mix of type 'type' and type 'type' in operation
        # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-1-c4805
        string(APPEND CMAKE_C_FLAGS " /wd4805")
        string(APPEND CMAKE_CXX_FLAGS " /wd4805")
        # deprecated symbols
        # https://learn.microsoft.com/en-us/cpp/error-messages/compiler-warnings/compiler-warning-level-3-c4996
        string(APPEND CMAKE_C_FLAGS " /wd4996")
        string(APPEND CMAKE_CXX_FLAGS " /wd4996")
      elseif(GRN_C_COMPILER_GNU_LIKE)
        if(CMAKE_C_COMPILER_ID STREQUAL GNU)
          # TODO: Remove this suppression if upstream PR is merged.
          # https://github.com/ggml-org/llama.cpp/pull/16573
          string(APPEND CMAKE_C_FLAGS_DEBUG " -Wno-discarded-qualifiers")
          string(APPEND CMAKE_C_FLAGS_RELWITHDEBINFO
                 " -Wno-discarded-qualifiers")
        elseif(CMAKE_C_COMPILER_ID STREQUAL Clang)
          # This is for old Clang...?
          #
          # https://github.com/ggml-org/llama.cpp/issues/15374 will not
          # be fixed.
          string(APPEND CMAKE_CXX_FLAGS_DEBUG " -Wno-absolute-value")
          string(APPEND CMAKE_CXX_FLAGS_RELWITHDEBINFO " -Wno-absolute-value")
          string(APPEND CMAKE_C_FLAGS_DEBUG
                 " -Wno-incompatible-pointer-types-discards-qualifiers")
          string(APPEND CMAKE_C_FLAGS_RELWITHDEBINFO
                 " -Wno-incompatible-pointer-types-discards-qualifiers")
        endif()
        string(APPEND CMAKE_C_FLAGS_DEBUG " -Wno-declaration-after-statement")
        string(APPEND CMAKE_C_FLAGS_RELWITHDEBINFO
               " -Wno-declaration-after-statement")
        string(APPEND CMAKE_CXX_FLAGS_DEBUG " -Wno-frame-larger-than")
        string(APPEND CMAKE_CXX_FLAGS_RELWITHDEBINFO " -Wno-frame-larger-than")
        # TODO: Remove this suppression if upstream PR is merged.
        # https://github.com/ggml-org/llama.cpp/pull/16614
        string(APPEND CMAKE_CXX_FLAGS_DEBUG " -Wno-missing-braces")
        string(APPEND CMAKE_CXX_FLAGS_RELWITHDEBINFO " -Wno-missing-braces")
        string(APPEND CMAKE_CXX_FLAGS_DEBUG " -Wno-non-virtual-dtor")
        string(APPEND CMAKE_CXX_FLAGS_RELWITHDEBINFO " -Wno-non-virtual-dtor")
        string(APPEND CMAKE_C_FLAGS_DEBUG " -Wno-unused-function")
        string(APPEND CMAKE_C_FLAGS_RELWITHDEBINFO " -Wno-unused-function")
        string(APPEND CMAKE_CXX_FLAGS_DEBUG " -Wno-unused-function")
        string(APPEND CMAKE_CXX_FLAGS_RELWITHDEBINFO " -Wno-unused-function")
      endif()
      set(BUILD_SHARED_LIBS ON)
      set(BUILD_STATIC_LIBS OFF)
      set(GGML_BACKEND_DL ON)
      string(SUBSTRING "${GRN_LLAMA_CPP_BUNDLED_VERSION}" 1 -1
                       GGML_BUILD_NUMBER)
      set(GGML_CPU_ALL_VARIANTS ON)
      if(WIN32 AND GRN_SYSTEM_PROCESSOR STREQUAL "arm64")
        # GGML_CPU_ALL_VARIANTS doesn't support Windows ARM64 yet
        #
        # https://github.com/ggml-org/llama.cpp/blob/master/.github/workflows/release.yml#L288
        set(GGML_CPU_ALL_VARIANTS OFF)
      elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        if(GRN_SYSTEM_PROCESSOR STREQUAL "x86_64")
          # GCC 11.5 or later is needed for "-mavxvnni" and so on
          if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS "11.5")
            set(GGML_CPU_ALL_VARIANTS OFF)
          endif()
          # binutils 2.36 or later is needed for "vpdpbusd"
          enable_language(ASM)
          if(CMAKE_ASM_COMPILER_ID STREQUAL "GNU")
            execute_process(
              COMMAND
                ${CMAKE_COMMAND} -E env
                # Force to use English
                LC_MESSAGES=C ${CMAKE_ASM_COMPILER}
                # Force to use C
                -xc
                # Only compile
                -c
                # Empty input
                /dev/null
                # Pass --version to assembler
                -Wa,--version
              OUTPUT_VARIABLE ASM_VERSION_FULL)
            string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" ASM_VERSION
                         "${ASM_VERSION_FULL}")
            message(STATUS "GNU Assembler version: ${ASM_VERSION}")
            if(ASM_VERSION VERSION_LESS "2.36")
              set(GGML_CPU_ALL_VARIANTS OFF)
            endif()
          endif()
        elseif(GRN_SYSTEM_PROCESSOR STREQUAL "arm64")
          # GCC 14 or later is needed for "-march=...+sme".
          #
          # https://gcc.gnu.org/onlinedocs/gcc-14.3.0/gcc/AArch64-Options.html#g_t-march-and--mcpu-Feature-Modifiers
          if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS "14")
            set(GGML_CPU_ALL_VARIANTS OFF)
          endif()
        else()
          set(GGML_CPU_ALL_VARIANTS OFF)
        endif()
      endif()
      if(NOT GGML_CPU_ALL_VARIANTS)
        # We need to disable GGML_NATIVE without GGML_CPU_ALL_VARIANTS.
        set(GGML_NATIVE OFF)
      endif()
      set(GGML_LLAMAFILE ON)
      set(LLAMA_ALL_WARNINGS OFF)
      fetchcontent_makeavailable(llama_cpp)
      if(CMAKE_VERSION VERSION_LESS 3.28)
        set_property(DIRECTORY ${llama_cpp_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL
                                                                TRUE)
      endif()
      # We need additional library for std::filesystem with old GCC/Clang.
      # We can remove this workaround when we drop support for AlmaLinux 8.
      if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION
                                                  VERSION_LESS "9")
        target_link_libraries(ggml PRIVATE "stdc++fs")
      elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
             AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS "8")
        target_link_libraries(ggml PRIVATE "c++fs")
      endif()
      set_target_properties(llama PROPERTIES OUTPUT_NAME "groonga-llama")
      set_target_properties(ggml-base PROPERTIES OUTPUT_NAME
                                                 "groonga-ggml-base")
      set_target_properties(ggml PROPERTIES OUTPUT_NAME "groonga-ggml")
      # If llama.cpp set version, we can remove this.
      set_target_properties(llama PROPERTIES VERSION "0.0.0" SOVERSION "0")
      set_target_properties(ggml-base PROPERTIES VERSION "0.0.0" SOVERSION "0")
      set_target_properties(ggml PROPERTIES VERSION "0.0.0" SOVERSION "0")
      install(
        FILES "${llama_cpp_SOURCE_DIR}/AUTHORS"
              "${llama_cpp_SOURCE_DIR}/LICENSE"
              "${llama_cpp_SOURCE_DIR}/README.md"
        DESTINATION "${GRN_DATA_DIR}/llama.cpp")
      install(TARGETS llama ggml-base ggml PUBLIC_HEADER EXCLUDE_FROM_ALL)
      get_property(
        GGML_TARGETS
        DIRECTORY ${llama_cpp_SOURCE_DIR}/ggml/src
        PROPERTY BUILDSYSTEM_TARGETS)
      foreach(GGML_TARGET ${GGML_TARGETS})
        if(GGML_TARGET STREQUAL "ggml")
          continue()
        endif()
        if(GGML_TARGET STREQUAL "ggml-base")
          continue()
        endif()
        if(GGML_TARGET MATCHES "-feats$")
          continue()
        endif()
        install(TARGETS ${GGML_TARGET}
                LIBRARY DESTINATION "${GRN_RELATIVE_GGML_BACKENDS_DIR}")
      endforeach()
    endfunction()
    grn_build_llama_cpp()
    target_link_libraries(grn_dependencies INTERFACE llama)
    add_library(Groonga::ggml-base ALIAS ggml-base)
    add_library(Groonga::ggml ALIAS ggml)
    add_library(Groonga::llama ALIAS llama)
    set(GRN_WITH_LLAMA_CPP_BUNDLED TRUE)
    message(STATUS "llama.cpp: bundled")
  else()
    set(GRN_WITH_LLAMA_CPP FALSE)
  endif()
else()
  set(GRN_WITH_LLAMA_CPP FALSE)
endif()

set(GRN_USEARCH_BUNDLED_VERSION "2.16.6")
set(GRN_WITH_USEARCH
    "no"
    CACHE STRING "Use USearch for ANN Search.")
set(GRN_WITH_USEARCH_BUNDLED FALSE)
if(NOT "${GRN_WITH_USEARCH}" STREQUAL "no")
  if("${GRN_WITH_USEARCH}" STREQUAL "bundled")
    set(usearch_FOUND FALSE)
  else()
    if("${GRN_WITH_USEARCH}" STREQUAL "system")
      find_package(usearch REQUIRED)
    else()
      find_package(usearch)
    endif()
  endif()
  if(usearch_FOUND)
    set(GRN_WITH_USEARCH TRUE)
    target_link_libraries(grn_dependencies INTERFACE usearch::usearch)
    message(STATUS "usearch: system")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_usearch)
      set(USEARCH_SOURCE_BASE_NAME
          "usearch-${GRN_USEARCH_BUNDLED_VERSION}.tar.gz")
      set(USEARCH_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${USEARCH_SOURCE_BASE_NAME}")
      if(EXISTS ${USEARCH_SOURCE_LOCAL_PATH})
        fetchcontent_declare(
          usearch
          ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
          URL ${USEARCH_SOURCE_LOCAL_PATH})
      else()
        set(USEARCH_SUBMODULES "fp16")
        fetchcontent_declare(
          usearch
          GIT_REPOSITORY "https://github.com/unum-cloud/usearch.git"
          GIT_TAG "v${GRN_USEARCH_BUNDLED_VERSION}"
          GIT_SUBMODULES ${USEARCH_SUBMODULES})
      endif()
      grn_prepare_fetchcontent()
      fetchcontent_makeavailable(usearch)
      if(CMAKE_VERSION VERSION_LESS 3.28)
        set_property(DIRECTORY ${usearch_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL
                                                              TRUE)
      endif()
      install(FILES "${usearch_SOURCE_DIR}/LICENSE"
                    "${usearch_SOURCE_DIR}/README.md"
              DESTINATION "${GRN_DATA_DIR}/usearch")
    endfunction()
    grn_build_usearch()
    target_link_libraries(grn_dependencies INTERFACE usearch)
    set(GRN_WITH_USEARCH_BUNDLED TRUE)
    message(STATUS "usearch: bundled")
  else()
    set(GRN_WITH_USEARCH FALSE)
  endif()
else()
  set(GRN_WITH_USEARCH FALSE)
endif()

set(GRN_FAISS_BUNDLED_VERSION "1.12.0")
set(GRN_FAISS_BUNDLED_SHA256
    "561376d1a44771bf1230fabeef9c81643468009b45a585382cf38d3a7a94990a")
set(GRN_WITH_FAISS
    "auto"
    CACHE STRING "Use Faiss for ANN search.")
set(GRN_WITH_FAISS_BUNDLED FALSE)
if(NOT "${GRN_WITH_FAISS}" STREQUAL "no")
  if("${GRN_WITH_FAISS}" STREQUAL "bundled")
    set(faiss_FOUND FALSE)
  else()
    if(UNIX AND NOT APPLE)
      find_package(OpenMP)
    endif()
    if("${GRN_WITH_FAISS}" STREQUAL "system")
      find_package(faiss REQUIRED)
    else()
      find_package(faiss)
    endif()
  endif()
  if(faiss_FOUND)
    set(GRN_WITH_FAISS TRUE)
    message(STATUS "faiss: system")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    find_package(OpenMP)
    find_package(BLAS)
    find_package(LAPACK)
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.24
       AND NOT WIN32
       AND OpenMP_FOUND
       AND BLAS_FOUND
       AND LAPACK_FOUND)
      # We need to use function to create a variable scope
      function(grn_build_faiss)
        list(APPEND CMAKE_MESSAGE_INDENT "Faiss: ")
        set(GRN_FAISS_SOURCE_BASE_NAME
            "faiss-${GRN_FAISS_BUNDLED_VERSION}.tar.gz")
        set(GRN_FAISS_SOURCE_LOCAL_PATH
            "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${GRN_FAISS_SOURCE_BASE_NAME}")
        set(GRN_FAISS_FETCH_CONTENT_SOURCE)
        if(EXISTS ${GRN_FAISS_SOURCE_LOCAL_PATH})
          list(APPEND GRN_FAISS_FETCH_CONTENT_SOURCE URL
               ${GRN_FAISS_SOURCE_LOCAL_PATH} URL_HASH
               "SHA256=${GRN_FAISS_BUNDLED_SHA256}")
        else()
          list(APPEND GRN_FAISS_FETCH_CONTENT_SOURCE GIT_REPOSITORY
               "https://github.com/facebookresearch/faiss.git" GIT_TAG
               "v${GRN_FAISS_BUNDLED_VERSION}")
        endif()
        fetchcontent_declare(faiss ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
                                   ${GRN_FAISS_FETCH_CONTENT_SOURCE})
        grn_prepare_fetchcontent()
        if(GRN_C_COMPILER_GNU_LIKE)
          string(APPEND CMAKE_CXX_FLAGS_DEBUG " -Wno-ignored-attributes")
          string(APPEND CMAKE_CXX_FLAGS_RELWITHDEBINFO
                 " -Wno-ignored-attributes")
          # We can remove -Wno-psabi with 1.12.1 or later.
          string(APPEND CMAKE_CXX_FLAGS_DEBUG " -Wno-psabi")
          string(APPEND CMAKE_CXX_FLAGS_RELWITHDEBINFO " -Wno-psabi")
          if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            string(APPEND CMAKE_CXX_FLAGS_DEBUG " -Wno-switch-unreachable")
            string(APPEND CMAKE_CXX_FLAGS_RELWITHDEBINFO
                   " -Wno-switch-unreachable")
          endif()
        endif()
        set(FAISS_ENABLE_EXTRAS OFF)
        set(FAISS_ENABLE_GPU OFF)
        set(FAISS_ENABLE_PYTHON OFF)
        fetchcontent_makeavailable(faiss)
        if(CMAKE_VERSION VERSION_LESS 3.28)
          set_property(DIRECTORY ${faiss_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL
                                                              TRUE)
        endif()
        install(FILES "${faiss_SOURCE_DIR}/LICENSE"
                      "${faiss_SOURCE_DIR}/README.md"
                DESTINATION "${GRN_DATA_DIR}/faiss")
        list(POP_BACK CMAKE_MESSAGE_INDENT)
      endfunction()
      grn_build_faiss()
      set(GRN_WITH_FAISS TRUE)
      set(GRN_WITH_FAISS_BUNDLED TRUE)
      message(STATUS "Faiss: bundled")
    else()
      if("${GRN_WITH_FAISS}" STREQUAL "bundled")
        message(
          FATAL_ERROR
            "CMake >= 3.24, not Windows, OpenMP, BLAS and LAPACK are required for bundled Faiss"
        )
      endif()
      set(GRN_WITH_FAISS FALSE)
    endif()
  else()
    set(GRN_WITH_FAISS FALSE)
  endif()
else()
  set(GRN_WITH_FAISS FALSE)
endif()

if(WIN32)
  set(GRN_WITH_CURL_DEFAULT "no")
else()
  set(GRN_WITH_CURL_DEFAULT "auto")
endif()
set(GRN_WITH_CURL
    ${GRN_WITH_CURL_DEFAULT}
    CACHE STRING "Use curl as HTTP client backend.")
if(NOT "${GRN_WITH_CURL}" STREQUAL "no")
  if("${GRN_WITH_CURL}" STREQUAL "system")
    find_package(CURL REQUIRED)
  else()
    find_package(CURL)
  endif()
  if(CURL_FOUND)
    set(GRN_WITH_CURL TRUE)
    target_link_libraries(grn_dependencies INTERFACE CURL::libcurl)
    message(STATUS "curl: system")
  else()
    set(GRN_WITH_CURL FALSE)
  endif()
else()
  set(GRN_WITH_CURL FALSE)
endif()

set(GRN_BASE64_BUNDLED_VERSION "0.6.1")
set(GRN_BASE64_BUNDLED_SHA256
    "6d1c8284d9d946e21972a56925d9283cd16d679019627c40eb7708c0b73c6550")
set(GRN_WITH_BASE64
    "auto"
    CACHE STRING "Use aklomp/akbase64 for ShortBinary/Binary/LargeBinary.")
set(GRN_WITH_BASE64_BUNDLED FALSE)
if(NOT "${GRN_WITH_BASE64}" STREQUAL "no")
  if("${GRN_WITH_BASE64}" STREQUAL "bundled")
    set(base64_FOUND FALSE)
  else()
    if("${GRN_WITH_BASE64}" STREQUAL "system")
      find_package(base64 REQUIRED)
    else()
      find_package(base64)
    endif()
  endif()
  if(base64_FOUND)
    set(GRN_WITH_BASE64 TRUE)
    target_link_libraries(grn_dependencies INTERFACE aklomp::base64)
    message(STATUS "base64: system")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_base64)
      set(BASE64_SOURCE_BASE_NAME "base64-${GRN_BASE64_BUNDLED_VERSION}.tar.gz")
      set(BASE64_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${BASE64_SOURCE_BASE_NAME}")
      if(EXISTS ${BASE64_SOURCE_LOCAL_PATH})
        set(BASE64_SOURCE_URL ${BASE64_SOURCE_LOCAL_PATH})
      else()
        set(BASE64_SOURCE_URL
            "https://github.com/aklomp/akbase64/archive/refs/tags")
        string(APPEND BASE64_SOURCE_URL
               "/v${GRN_BASE64_BUNDLED_VERSION}.tar.gz")
      endif()
      fetchcontent_declare(
        base64
        ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
        URL ${BASE64_SOURCE_URL}
        URL_HASH "SHA256=${GRN_BASE64_BUNDLED_SHA256}")
      grn_prepare_fetchcontent()
      if(GRN_C_COMPILER_GNU_LIKE)
        string(APPEND CMAKE_C_FLAGS_DEBUG " -Wno-declaration-after-statement")
        string(APPEND CMAKE_C_FLAGS_RELWITHDEBINFO
               " -Wno-declaration-after-statement")
      endif()
      set(BASE64_WERROR OFF)
      fetchcontent_makeavailable(base64)
      if(CMAKE_VERSION VERSION_LESS 3.28)
        set_property(DIRECTORY ${base64_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL
                                                             TRUE)
      endif()
      install(FILES "${base64_SOURCE_DIR}/LICENSE"
                    "${base64_SOURCE_DIR}/README.md"
              DESTINATION "${GRN_DATA_DIR}/base64")
    endfunction()
    grn_build_base64()
    target_link_libraries(grn_dependencies INTERFACE base64)
    set(GRN_WITH_BASE64_BUNDLED TRUE)
    message(STATUS "base64: bundled")
  else()
    set(GRN_WITH_BASE64 FALSE)
  endif()
else()
  set(GRN_WITH_BASE64 FALSE)
endif()

set(GRN_JSONCONS_BUNDLED_VERSION "1.7.0")
set(GRN_JSONCONS_BUNDLED_SHA256
    "5a2aad4e791a1c93b0b0b326973459753a96a4c48d06d3035cd0ea0d262198d4")
set(GRN_WITH_JSONCONS
    "auto"
    CACHE STRING "Support JSONPath by JSONCONS.")
set(GRN_WITH_JSONCONS_BUNDLED FALSE)
if(NOT "${GRN_WITH_JSONCONS}" STREQUAL "no")
  if("${GRN_WITH_JSONCONS}" STREQUAL "bundled")
    set(jsoncons_FOUND FALSE)
  else()
    if("${GRN_WITH_JSONCONS}" STREQUAL "system")
      find_package(jsoncons REQUIRED)
    else()
      find_package(jsoncons)
    endif()
  endif()
  if(jsoncons_FOUND)
    set(GRN_WITH_JSONCONS TRUE)
    if(TARGET jsoncons::jsoncons)
      target_link_libraries(grn_dependencies INTERFACE jsoncons::jsoncons)
    else()
      # jsoncons < 1.4.0
      target_link_libraries(grn_dependencies INTERFACE jsoncons)
    endif()
    message(STATUS "JSONCONS: system")
  elseif(NOT FETCHCONTENT_FULLY_DISCONNECTED)
    # FETCHCONTENT_FULLY_DISCONNECTED isn't for disabling network
    # access but deb uses it...

    # We need to use function to create a variable scope
    function(grn_build_jsoncons)
      set(JSONCONS_SOURCE_BASE_NAME
          "jsoncons-${GRN_JSONCONS_BUNDLED_VERSION}.tar.gz")
      set(JSONCONS_SOURCE_LOCAL_PATH
          "${CMAKE_CURRENT_SOURCE_DIR}/vendor/${JSONCONS_SOURCE_BASE_NAME}")
      if(EXISTS ${JSONCONS_SOURCE_LOCAL_PATH})
        set(JSONCONS_SOURCE_URL ${JSONCONS_SOURCE_LOCAL_PATH})
      else()
        set(JSONCONS_SOURCE_URL
            "https://github.com/danielaparker/jsoncons/archive/refs/tags")
        string(APPEND JSONCONS_SOURCE_URL
               "/v${GRN_JSONCONS_BUNDLED_VERSION}.tar.gz")
      endif()
      fetchcontent_declare(
        jsoncons
        ${GRN_FETCH_CONTENT_COMMON_OPTIONS}
        URL ${JSONCONS_SOURCE_URL}
        URL_HASH "SHA256=${GRN_JSONCONS_BUNDLED_SHA256}")
      grn_prepare_fetchcontent()
      set(JSONCONS_BUILD_TESTS OFF)
      set(JSONCONS_WERROR OFF)
      fetchcontent_makeavailable(jsoncons)
      get_target_property(jsoncons_include_directories jsoncons
                          INTERFACE_INCLUDE_DIRECTORIES)
      set_target_properties(jsoncons PROPERTIES INTERFACE_INCLUDE_DIRECTORIES
                                                "")
      target_include_directories(jsoncons SYSTEM
                                 INTERFACE ${jsoncons_include_directories})
      if(CMAKE_VERSION VERSION_LESS 3.28)
        set_property(DIRECTORY ${jsoncons_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL
                                                               TRUE)
      endif()
      install(FILES "${jsoncons_SOURCE_DIR}/LICENSE"
                    "${jsoncons_SOURCE_DIR}/README.md"
              DESTINATION "${GRN_DATA_DIR}/jsoncons")
    endfunction()
    grn_build_jsoncons()
    target_link_libraries(grn_dependencies INTERFACE jsoncons)
    set(GRN_WITH_JSONCONS_BUNDLED TRUE)
    message(STATUS "JSONCONS: bundled")
  else()
    set(GRN_WITH_JSONCONS FALSE)
  endif()
else()
  set(GRN_WITH_JSONCONS FALSE)
endif()

find_program(
  RUBY
  NAMES "ruby"
        "ruby3.0"
        "ruby30"
        "ruby2.7"
        "ruby27"
        "ruby2.6"
        "ruby26"
        "ruby2.5"
        "ruby25"
        "ruby2.4"
        "ruby24"
        "ruby2.3"
        "ruby23"
        "ruby2.2"
        "ruby22"
        "ruby2.1"
        "ruby21")

option(GRN_WITH_MRUBY "use mruby" OFF)

# For mruby-file-stat
if(NOT WIN32)
  ac_check_headers(sys/sysmacros.h)
endif()

set(GRN_WITH_ONIGMO ON)
option(GRN_WITH_BUNDLED_ONIGMO "use bundled Onigmo" ON)
if(NOT GRN_WITH_BUNDLED_ONIGMO)
  pkg_check_modules(pkg_onigmo onigmo REQUIRED IMPORTED_TARGET)
  add_library(onigmo ALIAS PkgConfig::pkg_onigmo)
endif()

option(GRN_USE_LEMON "Use Lemon to re-generate grn_ecmascript.[ch]" OFF)

add_subdirectory(vendor)
if(GRN_WITH_MRUBY)
  target_link_libraries(grn_dependencies INTERFACE mruby)
endif()
target_link_libraries(grn_dependencies INTERFACE onigmo)
if(GRN_EMBED)
  add_subdirectory(plugins)
endif()
add_subdirectory(lib)
if(WASI)
  # GRN_EMBED is ON for WASI but we still install the groonga command
  # in JavaScript and the data such as synonyms.tsv.
  add_subdirectory(src)
  add_subdirectory(data)
elseif(NOT GRN_EMBED)
  add_subdirectory(src)
  add_subdirectory(plugins)
  add_subdirectory(include)
  add_subdirectory(data)
endif()
option(GRN_WITH_GLIB "build groonga-glib: GLib API for Groonga" OFF)
if(GRN_WITH_GLIB AND NOT GRN_EMBED)
  add_subdirectory(glib)
endif()

option(GRN_WITH_DOC "build document" OFF)
if(GRN_WITH_DOC)
  add_subdirectory(doc)
endif()

configure_file(config.h.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/config.h)

set(GROONGA "${CMAKE_CURRENT_BINARY_DIR}/src/groonga")
set(GROONGA_SUGGEST_CREATE_DATASET
    "${CMAKE_CURRENT_BINARY_DIR}/src/suggest/groonga-suggest-create-dataset")
configure_file(config.sh.in "${CMAKE_CURRENT_BINARY_DIR}/config.sh" @ONLY)

set(prefix "${CMAKE_INSTALL_PREFIX}")
set(exec_prefix "\${prefix}")
set(bindir "\${exec_prefix}/${CMAKE_INSTALL_BINDIR}")
set(sbindir "\${exec_prefix}/${CMAKE_INSTALL_SBINDIR}")
set(libdir "\${prefix}/${CMAKE_INSTALL_LIBDIR}")
set(includedir "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
set(datarootdir "\${prefix}/${CMAKE_INSTALL_DATAROOTDIR}")
set(datadir "\${datarootdir}")
set(expanded_pluginsdir "${GRN_PLUGINS_DIR}")
set(GRN_EXPANDED_DEFAULT_DOCUMENT_ROOT "${GRN_DEFAULT_DOCUMENT_ROOT}")
set(EXEEXT "${CMAKE_EXECUTABLE_SUFFIX}")
configure_file(groonga.pc.in "${CMAKE_CURRENT_BINARY_DIR}/groonga.pc" @ONLY)

if(NOT GRN_EMBED)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/groonga.pc"
          DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig/")
endif()

install(FILES "COPYING" "README.md" DESTINATION "${GRN_DATA_DIR}")

add_subdirectory(vendor/plugins)

option(GRN_FOR_RHEL "install RHEL related files" OFF)
if(GRN_FOR_RHEL)
  install(FILES data/tmpfiles.d/groonga.conf
          DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/tmpfiles.d/)
  install(FILES data/logrotate.d/rhel/groonga-server-gqtp
                data/logrotate.d/rhel/groonga-server-http
          DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/logrotate.d/)
  install(FILES data/systemd/rhel/sysconfig/groonga-server-gqtp
                data/systemd/rhel/sysconfig/groonga-server-http
          DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/sysconfig/)
  install(FILES data/systemd/rhel/groonga-server-gqtp.service
                data/systemd/rhel/groonga-server-http.service
          DESTINATION ${CMAKE_INSTALL_PREFIX}/lib/systemd/system/)
endif()

option(GRN_WITH_MUNIN_PLUGINS "install Munin plugins" OFF)
if(GRN_WITH_MUNIN_PLUGINS)
  install(
    PROGRAMS data/munin/groonga_cpu_load_
             data/munin/groonga_cpu_time_
             data/munin/groonga_delta_
             data/munin/groonga_status_
             data/munin/groonga_memory_
             data/munin/groonga_n_records_
             data/munin/groonga_query_performance_
             data/munin/groonga_disk_
             data/munin/groonga_throughput_
    DESTINATION ${CMAKE_INSTALL_DATADIR}/${GRN_PROJECT_NAME}/munin/plugins)
endif()

option(GRN_WITH_BENCHMARKS "build benchmarks" OFF)
if(GRN_WITH_BENCHMARKS)
  add_subdirectory(benchmark)
endif()

option(GRN_WITH_EXAMPLES "install examples" OFF)
if(GRN_WITH_EXAMPLES)
  install(
    DIRECTORY examples/dictionary
    DESTINATION ${CMAKE_INSTALL_DATADIR}/${GRN_PROJECT_NAME}/examples
    USE_SOURCE_PERMISSIONS FILES_MATCHING
    PATTERN "*"
    PATTERN "Makefile.*" EXCLUDE)
endif()

option(GRN_WITH_TOOLS "install tools" OFF)
if(GRN_WITH_TOOLS)
  install(
    DIRECTORY tools
    DESTINATION ${CMAKE_INSTALL_DATADIR}/${GRN_PROJECT_NAME}
    USE_SOURCE_PERMISSIONS FILES_MATCHING
    PATTERN "*.rb"
    PATTERN "*.sh")
endif()

configure_file(include/groonga/version.h.in
               ${CMAKE_CURRENT_BINARY_DIR}/include/groonga/version.h)
configure_file(include/groonga/build_option_cmake.h.in
               ${CMAKE_CURRENT_BINARY_DIR}/include/groonga/build_option.h)
