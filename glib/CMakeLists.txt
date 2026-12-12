# Copyright (C) 2026  Sutou Kouhei <kou@clear-code.com>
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

pkg_check_modules(pkg_gobject REQUIRED IMPORTED_TARGET gobject-2.0)
pkg_check_modules(pkg_gobject_introspection REQUIRED gobject-introspection-1.0)
pkg_get_variable(GRN_G_IR_SCANNER gobject-introspection-1.0 g_ir_scanner)
pkg_get_variable(GRN_G_IR_COMPILER gobject-introspection-1.0 g_ir_compiler)

set(GRN_GLIB_GI_NAMESPACE "Groonga")
set(GRN_GLIB_GI_VERSION "1.0")
set(GRN_GLIB_GI_NAME "${GRN_GLIB_GI_NAMESPACE}-${GRN_GLIB_GI_VERSION}")

# Generate GGrnError from grn_rc.
set(GRN_GLIB_GROONGA_H "${PROJECT_SOURCE_DIR}/include/groonga/groonga.h")
set_property(
  DIRECTORY
  APPEND
  PROPERTY CMAKE_CONFIGURE_DEPENDS "${GRN_GLIB_GROONGA_H}")
file(READ "${GRN_GLIB_GROONGA_H}" GRN_GLIB_GROONGA_H_CONTENT)
if(NOT GRN_GLIB_GROONGA_H_CONTENT MATCHES "typedef enum {([^}]*)} grn_rc;")
  message(FATAL_ERROR "grn_rc isn't found: ${GRN_GLIB_GROONGA_H}")
endif()
string(REGEX MATCHALL "GRN_[A-Z0-9_]+ = -?[0-9]+" GRN_GLIB_RCS
             "${CMAKE_MATCH_1}")
list(FILTER GRN_GLIB_RCS EXCLUDE REGEX "^GRN_SUCCESS ")
list(TRANSFORM GRN_GLIB_RCS REPLACE "^GRN_(.+)$" "  GGRN_ERROR_\\1,\n")
list(JOIN GRN_GLIB_RCS "" GRN_GLIB_ERROR_CODES)
configure_file(groonga-glib/error.h.in
               "${CMAKE_CURRENT_BINARY_DIR}/groonga-glib/error.h" @ONLY)

set(GRN_GLIB_PUBLIC_HEADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/groonga-glib/context.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/groonga-glib/database.h"
    "${CMAKE_CURRENT_BINARY_DIR}/groonga-glib/error.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/groonga-glib/groonga-glib.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/groonga-glib/index-column-builder.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/groonga-glib/init.h")
set(GRN_GLIB_SOURCES
    groonga-glib/context.c groonga-glib/database.c groonga-glib/error.c
    groonga-glib/index-column-builder.c groonga-glib/init.c)
list(TRANSFORM GRN_GLIB_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")

add_library(groonga-glib SHARED ${GRN_GLIB_SOURCES})
target_include_directories(
  groonga-glib
  PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
         "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>"
         "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(groonga-glib PUBLIC PkgConfig::pkg_gobject libgroonga)
set_target_properties(groonga-glib PROPERTIES VERSION "0.0.0" SOVERSION "0")
install(TARGETS groonga-glib LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES ${GRN_GLIB_PUBLIC_HEADERS}
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/groonga-glib")

configure_file(groonga-glib.pc.in "${CMAKE_CURRENT_BINARY_DIR}/groonga-glib.pc"
               @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/groonga-glib.pc"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig")

set(GRN_GLIB_GIR "${CMAKE_CURRENT_BINARY_DIR}/${GRN_GLIB_GI_NAME}.gir")
set(GRN_GLIB_TYPELIB "${CMAKE_CURRENT_BINARY_DIR}/${GRN_GLIB_GI_NAME}.typelib")
add_custom_command(
  OUTPUT "${GRN_GLIB_GIR}"
  COMMAND
    ${GRN_G_IR_SCANNER} --quiet --warn-all --no-libtool
    "--namespace=${GRN_GLIB_GI_NAMESPACE}" "--nsversion=${GRN_GLIB_GI_VERSION}"
    --identifier-prefix=GGrn --symbol-prefix=ggrn --include=GObject-2.0
    --pkg=gobject-2.0 --pkg-export=groonga-glib
    --c-include=groonga-glib/groonga-glib.h --library=groonga-glib
    "--library-path=$<TARGET_FILE_DIR:groonga-glib>"
    "--library-path=$<TARGET_FILE_DIR:libgroonga>"
    "-I${CMAKE_CURRENT_SOURCE_DIR}" "-I${CMAKE_CURRENT_BINARY_DIR}"
    "-I${PROJECT_SOURCE_DIR}/include" "-I${PROJECT_BINARY_DIR}/include"
    "--output=${GRN_GLIB_GIR}" ${GRN_GLIB_PUBLIC_HEADERS} ${GRN_GLIB_SOURCES}
  DEPENDS groonga-glib ${GRN_GLIB_PUBLIC_HEADERS} ${GRN_GLIB_SOURCES}
  VERBATIM)
add_custom_command(
  OUTPUT "${GRN_GLIB_TYPELIB}"
  COMMAND ${GRN_G_IR_COMPILER} "--output=${GRN_GLIB_TYPELIB}" "${GRN_GLIB_GIR}"
  DEPENDS "${GRN_GLIB_GIR}"
  VERBATIM)
add_custom_target(groonga-glib-gir ALL DEPENDS "${GRN_GLIB_TYPELIB}")
install(FILES "${GRN_GLIB_GIR}"
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/gir-1.0")
install(FILES "${GRN_GLIB_TYPELIB}"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/girepository-1.0")
