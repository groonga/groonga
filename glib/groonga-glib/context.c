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

#include <string.h>

#include <groonga-glib/context-internal.h>
#include <groonga-glib/database-internal.h>
#include <groonga-glib/error-internal.h>

/**
 * SECTION: context
 * @title: GGrnContext
 * @include: groonga-glib/groonga-glib.h
 *
 * #GGrnContext is a class to operate Groonga.
 */

struct _GGrnContext {
  GObject parent_instance;
  grn_ctx *ctx;
};

G_DEFINE_TYPE(GGrnContext, ggrn_context, G_TYPE_OBJECT)

static void
ggrn_context_finalize(GObject *object)
{
  GGrnContext *context = GGRN_CONTEXT(object);
  if (context->ctx) {
    grn_ctx_close(context->ctx);
    context->ctx = NULL;
  }
  G_OBJECT_CLASS(ggrn_context_parent_class)->finalize(object);
}

static void
ggrn_context_init(GGrnContext *object)
{
}

static void
ggrn_context_class_init(GGrnContextClass *klass)
{
  GObjectClass *gobject_class = G_OBJECT_CLASS(klass);
  gobject_class->finalize = ggrn_context_finalize;
}

/**
 * ggrn_context_new:
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * You must call ggrn_init() before you call this.
 *
 * Returns: (nullable): A newly created #GGrnContext on success,
 *   %NULL on error.
 *
 * Since: 16.1.9
 */
GGrnContext *
ggrn_context_new(GError **error)
{
  GGrnContext *context = g_object_new(GGRN_TYPE_CONTEXT, NULL);
  context->ctx = grn_ctx_open(0);
  if (!context->ctx) {
    g_set_error(error,
                GGRN_ERROR,
                GRN_NO_MEMORY_AVAILABLE,
                "[context][new] failed to open a context");
    g_object_unref(context);
    return NULL;
  }
  return context;
}

/**
 * ggrn_context_execute_command:
 * @context: A #GGrnContext.
 * @command: The command to be executed such as `status`.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * Executes a command in the command line format.
 *
 * Returns: (nullable) (transfer full): The output of the command on
 *   success, %NULL on error. It should be freed with g_free() when no
 *   longer needed.
 *
 * Since: 16.1.9
 */
gchar *
ggrn_context_execute_command(GGrnContext *context,
                             const gchar *command,
                             GError **error)
{
  grn_ctx *ctx = context->ctx;
  grn_ctx_send(ctx, command, (unsigned int)strlen(command), 0);
  /* We need to check ctx->rc before grn_ctx_recv() because
     grn_ctx_recv() clears ctx->rc. */
  gboolean success = ggrn_error_check(ctx, error, "[context][execute-command]");
  GString *output = g_string_new(NULL);
  while (TRUE) {
    char *chunk;
    unsigned int chunk_size;
    int flags;
    grn_ctx_recv(ctx, &chunk, &chunk_size, &flags);
    g_string_append_len(output, chunk, chunk_size);
    if (!(flags & GRN_CTX_MORE)) {
      break;
    }
  }
  if (!success) {
    g_string_free(output, TRUE);
    return NULL;
  }
  return g_string_free(output, FALSE);
}

/**
 * ggrn_context_set_database:
 * @context: A #GGrnContext.
 * @database: (nullable): The database to be used. If this is %NULL,
 *   @context doesn't use any database.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * Uses @database in @context. You can use a database in multiple
 * contexts by this. This is the same as `grn_ctx_use()`.
 *
 * Returns: %TRUE on success, %FALSE on error.
 *
 * Since: 16.1.9
 */
gboolean
ggrn_context_set_database(GGrnContext *context,
                          GGrnDatabase *database,
                          GError **error)
{
  const gchar *tag = "[context][set-database]";
  grn_obj *db = NULL;
  if (database) {
    db = ggrn_database_get_raw(database);
    if (!db) {
      g_set_error(error,
                  GGRN_ERROR,
                  GRN_INVALID_ARGUMENT,
                  "%s the database is closed",
                  tag);
      return FALSE;
    }
  }
  grn_ctx *ctx = context->ctx;
  grn_ctx_use(ctx, db);
  return ggrn_error_check(ctx, error, tag);
}

grn_ctx *
ggrn_context_get_raw(GGrnContext *context)
{
  return context->ctx;
}
