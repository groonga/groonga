/*
  Copyright (C) 2026  Sutou Kouhei <kou@clear-code.com>

  This library is free software; you can redistribute it and/or
  modify it under the terms of the GNU Lesser General Public
  License as published by the Free Software Foundation; either
  version 2.1 of the License, or (at your option) any later version.

  This library is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
  Lesser General Public License for more details.

  You should have received a copy of the GNU Lesser General Public
  License along with this library; if not, write to the Free Software
  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*/

#pragma once

#include <groonga-glib/context.h>

G_BEGIN_DECLS

#define GGRN_TYPE_DATABASE (ggrn_database_get_type())
G_DECLARE_FINAL_TYPE(GGrnDatabase, ggrn_database, GGRN, DATABASE, GObject)

GGrnDatabase *
ggrn_database_create(GGrnContext *context, const gchar *path, GError **error);
GGrnDatabase *
ggrn_database_open(GGrnContext *context, const gchar *path, GError **error);
gboolean
ggrn_database_close(GGrnDatabase *database,
                    GGrnContext *context,
                    GError **error);

/* This is a method of GGrnContext. This is declared here because
 * context.h can't include database.h. */
gboolean
ggrn_context_set_database(GGrnContext *context,
                          GGrnDatabase *database,
                          GError **error);

G_END_DECLS
