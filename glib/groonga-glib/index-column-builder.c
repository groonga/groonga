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
#include <groonga-glib/error-internal.h>
#include <groonga-glib/index-column-builder.h>

/**
 * SECTION: index-column-builder
 * @title: GGrnIndexColumnBuilder
 * @include: groonga-glib/groonga-glib.h
 *
 * #GGrnIndexColumnBuilder is a class to build an index column from
 * values given by the caller. See also `grn_index_column_builder`.
 *
 * The builder uses the index column in the database of the
 * #GGrnContext. You must close the builder by
 * ggrn_index_column_builder_close() before you close the database by
 * ggrn_database_close(). You must not change the database of the
 * #GGrnContext by ggrn_context_set_database() while you're using the
 * builder. If the builder is finalized after the database is closed,
 * it touches the closed index column.
 */

struct _GGrnIndexColumnBuilder {
  GObject parent_instance;
  GGrnContext *context;
  grn_obj *index_column;
  grn_index_column_builder *builder;
};

G_DEFINE_TYPE(GGrnIndexColumnBuilder, ggrn_index_column_builder, G_TYPE_OBJECT)

static gboolean
ggrn_index_column_builder_close_raw(GGrnIndexColumnBuilder *builder,
                                    GError **error,
                                    const gchar *tag)
{
  grn_ctx *ctx = ggrn_context_get_raw(builder->context);
  grn_index_column_builder *raw_builder = builder->builder;
  builder->builder = NULL;
  grn_index_column_builder_close(ctx, raw_builder);
  gboolean success = ggrn_error_check(ctx, error, tag);
  grn_obj_unlink(ctx, builder->index_column);
  builder->index_column = NULL;
  return success;
}

static void
ggrn_index_column_builder_finalize(GObject *object)
{
  GGrnIndexColumnBuilder *builder = GGRN_INDEX_COLUMN_BUILDER(object);
  if (builder->builder) {
    ggrn_index_column_builder_close_raw(builder,
                                        NULL,
                                        "[index-column-builder][finalize]");
  }
  if (builder->context) {
    g_object_unref(builder->context);
    builder->context = NULL;
  }
  G_OBJECT_CLASS(ggrn_index_column_builder_parent_class)->finalize(object);
}

static void
ggrn_index_column_builder_init(GGrnIndexColumnBuilder *object)
{
}

static void
ggrn_index_column_builder_class_init(GGrnIndexColumnBuilderClass *klass)
{
  GObjectClass *gobject_class = G_OBJECT_CLASS(klass);
  gobject_class->finalize = ggrn_index_column_builder_finalize;
}

static grn_index_column_builder *
ggrn_index_column_builder_get_raw(GGrnIndexColumnBuilder *builder,
                                  grn_ctx **ctx,
                                  GError **error,
                                  const gchar *tag)
{
  if (!builder->builder) {
    g_set_error(error,
                GGRN_ERROR,
                GGRN_ERROR_INVALID_ARGUMENT,
                "%s: already closed",
                tag);
    return NULL;
  }
  *ctx = ggrn_context_get_raw(builder->context);
  return builder->builder;
}

/**
 * ggrn_index_column_builder_new:
 * @context: A #GGrnContext.
 * @index_column_name: The name of the index column to be built such
 *   as `Terms.index`.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * See `grn_index_column_builder_open()` for details.
 *
 * Returns: (nullable) (transfer full): A newly created
 *   #GGrnIndexColumnBuilder on success, %NULL on error.
 *
 * Since: 16.1.9
 */
GGrnIndexColumnBuilder *
ggrn_index_column_builder_new(GGrnContext *context,
                              const gchar *index_column_name,
                              GError **error)
{
  const gchar *tag = "[index-column-builder][new]";
  grn_ctx *ctx = ggrn_context_get_raw(context);
  grn_obj *index_column =
    grn_ctx_get(ctx, index_column_name, (int)strlen(index_column_name));
  if (!index_column) {
    g_set_error(error,
                GGRN_ERROR,
                GGRN_ERROR_INVALID_ARGUMENT,
                "%s: index column doesn't exist: <%s>",
                tag,
                index_column_name);
    return NULL;
  }
  grn_index_column_builder *raw_builder =
    grn_index_column_builder_open(ctx, index_column);
  if (!raw_builder) {
    ggrn_error_check(ctx, error, tag);
    grn_obj_unlink(ctx, index_column);
    return NULL;
  }
  GGrnIndexColumnBuilder *builder =
    g_object_new(GGRN_TYPE_INDEX_COLUMN_BUILDER, NULL);
  builder->context = g_object_ref(context);
  builder->index_column = index_column;
  builder->builder = raw_builder;
  return builder;
}

/**
 * ggrn_index_column_builder_set_max_section_id:
 * @builder: A #GGrnIndexColumnBuilder.
 * @max_section_id: The max section ID.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * See `grn_index_column_builder_set_max_section_id()` for details.
 *
 * Returns: %TRUE on success, %FALSE on error.
 *
 * Since: 16.1.9
 */
gboolean
ggrn_index_column_builder_set_max_section_id(GGrnIndexColumnBuilder *builder,
                                             guint32 max_section_id,
                                             GError **error)
{
  const gchar *tag = "[index-column-builder][set-max-section-id]";
  grn_ctx *ctx;
  grn_index_column_builder *raw_builder =
    ggrn_index_column_builder_get_raw(builder, &ctx, error, tag);
  if (!raw_builder) {
    return FALSE;
  }
  grn_index_column_builder_set_max_section_id(ctx, raw_builder, max_section_id);
  return ggrn_error_check(ctx, error, tag);
}

/**
 * ggrn_index_column_builder_append_text:
 * @builder: A #GGrnIndexColumnBuilder.
 * @record_id: The ID of the record that has the text.
 * @section_id: The section ID of the text.
 * @text: The text to be indexed.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * See `grn_index_column_builder_append()` for details.
 *
 * Returns: %TRUE on success, %FALSE on error.
 *
 * Since: 16.1.9
 */
gboolean
ggrn_index_column_builder_append_text(GGrnIndexColumnBuilder *builder,
                                      guint32 record_id,
                                      guint32 section_id,
                                      const gchar *text,
                                      GError **error)
{
  const gchar *tag = "[index-column-builder][append-text]";
  grn_ctx *ctx;
  grn_index_column_builder *raw_builder =
    ggrn_index_column_builder_get_raw(builder, &ctx, error, tag);
  if (!raw_builder) {
    return FALSE;
  }
  grn_obj value;
  GRN_TEXT_INIT(&value, GRN_OBJ_DO_SHALLOW_COPY);
  GRN_TEXT_SET(ctx, &value, text, strlen(text));
  grn_index_column_builder_append(ctx,
                                  raw_builder,
                                  record_id,
                                  section_id,
                                  &value);
  gboolean success = ggrn_error_check(ctx, error, tag);
  GRN_OBJ_FIN(ctx, &value);
  return success;
}

/**
 * ggrn_index_column_builder_append_texts:
 * @builder: A #GGrnIndexColumnBuilder.
 * @record_id: The ID of the record that has the texts.
 * @section_id: The section ID of the texts.
 * @texts: (array length=n_texts): The texts to be indexed.
 * @n_texts: The number of texts.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * Appends the texts as a vector (`GRN_VECTOR`). See
 * `grn_index_column_builder_append()` for details.
 *
 * Returns: %TRUE on success, %FALSE on error.
 *
 * Since: 16.1.9
 */
gboolean
ggrn_index_column_builder_append_texts(GGrnIndexColumnBuilder *builder,
                                       guint32 record_id,
                                       guint32 section_id,
                                       const gchar **texts,
                                       gsize n_texts,
                                       GError **error)
{
  const gchar *tag = "[index-column-builder][append-texts]";
  grn_ctx *ctx;
  grn_index_column_builder *raw_builder =
    ggrn_index_column_builder_get_raw(builder, &ctx, error, tag);
  if (!raw_builder) {
    return FALSE;
  }
  grn_obj value;
  GRN_TEXT_INIT(&value, GRN_OBJ_VECTOR);
  for (gsize i = 0; i < n_texts; i++) {
    grn_vector_add_element(ctx,
                           &value,
                           texts[i],
                           (uint32_t)strlen(texts[i]),
                           0,
                           GRN_DB_TEXT);
  }
  grn_index_column_builder_append(ctx,
                                  raw_builder,
                                  record_id,
                                  section_id,
                                  &value);
  gboolean success = ggrn_error_check(ctx, error, tag);
  GRN_OBJ_FIN(ctx, &value);
  return success;
}

/**
 * ggrn_index_column_builder_commit:
 * @builder: A #GGrnIndexColumnBuilder.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * See `grn_index_column_builder_commit()` for details.
 *
 * Returns: %TRUE on success, %FALSE on error.
 *
 * Since: 16.1.9
 */
gboolean
ggrn_index_column_builder_commit(GGrnIndexColumnBuilder *builder,
                                 GError **error)
{
  const gchar *tag = "[index-column-builder][commit]";
  grn_ctx *ctx;
  grn_index_column_builder *raw_builder =
    ggrn_index_column_builder_get_raw(builder, &ctx, error, tag);
  if (!raw_builder) {
    return FALSE;
  }
  grn_index_column_builder_commit(ctx, raw_builder);
  return ggrn_error_check(ctx, error, tag);
}

/**
 * ggrn_index_column_builder_close:
 * @builder: A #GGrnIndexColumnBuilder.
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * Closes the builder. The index column is visible after this. You
 * can't use @builder after this.
 *
 * This is called automatically when @builder is finalized. You can
 * use this to close the builder explicitly.
 *
 * See `grn_index_column_builder_close()` for details.
 *
 * Returns: %TRUE on success, %FALSE on error.
 *
 * Since: 16.1.9
 */
gboolean
ggrn_index_column_builder_close(GGrnIndexColumnBuilder *builder, GError **error)
{
  const gchar *tag = "[index-column-builder][close]";
  grn_ctx *ctx;
  grn_index_column_builder *raw_builder =
    ggrn_index_column_builder_get_raw(builder, &ctx, error, tag);
  if (!raw_builder) {
    return FALSE;
  }
  return ggrn_index_column_builder_close_raw(builder, error, tag);
}
