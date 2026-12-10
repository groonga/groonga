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

#include <groonga-glib/context-internal.h>
#include <groonga-glib/database.h>
#include <groonga-glib/error-internal.h>

/**
 * SECTION: database
 * @title: GGrnDatabase
 * @include: groonga-glib/groonga-glib.h
 *
 * #GGrnDatabase is a class for a Groonga database.
 *
 * A database can be used by multiple #GGrnContext. See also
 * ggrn_context_set_database().
 *
 * A database isn't closed automatically. You must close it by
 * ggrn_database_close() explicitly like Groonga's C API.
 */

struct _GGrnDatabase {
  GObject parent_instance;
  grn_obj *db;
};

G_DEFINE_TYPE(GGrnDatabase, ggrn_database, G_TYPE_OBJECT)

static void
ggrn_database_init(GGrnDatabase *object)
{
}

static void
ggrn_database_class_init(GGrnDatabaseClass *klass)
{
}

static GGrnDatabase *
ggrn_database_new(grn_obj *db)
{
  GGrnDatabase *database = g_object_new(GGRN_TYPE_DATABASE, NULL);
  database->db = db;
  return database;
}

/**
 * ggrn_database_create:
 * @context: A #GGrnContext.
 * @path: (nullable): The path of the database to be created. If this
 *   is %NULL, a temporary database is created.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * Creates a new database. @context uses the created database.
 *
 * Returns: (nullable) (transfer full): A newly created #GGrnDatabase
 *   on success, %NULL on error.
 *
 * Since: 16.1.9
 */
GGrnDatabase *
ggrn_database_create(GGrnContext *context, const gchar *path, GError **error)
{
  grn_ctx *ctx = ggrn_context_get_raw(context);
  grn_obj *db = grn_db_create(ctx, path, NULL);
  if (!ggrn_error_check(ctx, error, "[database][create]")) {
    return NULL;
  }
  return ggrn_database_new(db);
}

/**
 * ggrn_database_open:
 * @context: A #GGrnContext.
 * @path: The path of the database to be opened.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * Opens an existing database. @context uses the opened database.
 *
 * Returns: (nullable) (transfer full): A newly opened #GGrnDatabase
 *   on success, %NULL on error.
 *
 * Since: 16.1.9
 */
GGrnDatabase *
ggrn_database_open(GGrnContext *context, const gchar *path, GError **error)
{
  grn_ctx *ctx = ggrn_context_get_raw(context);
  grn_obj *db = grn_db_open(ctx, path);
  if (!ggrn_error_check(ctx, error, "[database][open]")) {
    return NULL;
  }
  return ggrn_database_new(db);
}

/**
 * ggrn_database_close:
 * @database: A #GGrnDatabase.
 * @context: A #GGrnContext to close @database.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * Closes @database by @context. If @context uses @database, @context
 * doesn't use any database after this.
 *
 * Other #GGrnContext that use @database must stop using it by
 * ggrn_context_set_database() with %NULL before you call this.
 *
 * Returns: %TRUE on success, %FALSE on error.
 *
 * Since: 16.1.9
 */
gboolean
ggrn_database_close(GGrnDatabase *database,
                    GGrnContext *context,
                    GError **error)
{
  if (!database->db) {
    return TRUE;
  }
  grn_ctx *ctx = ggrn_context_get_raw(context);
  grn_obj_close(ctx, database->db);
  database->db = NULL;
  return ggrn_error_check(ctx, error, "[database][close]");
}

grn_obj *
ggrn_database_get_raw(GGrnDatabase *database)
{
  return database->db;
}
