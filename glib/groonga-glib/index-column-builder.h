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

#define GGRN_TYPE_INDEX_COLUMN_BUILDER (ggrn_index_column_builder_get_type())
G_DECLARE_FINAL_TYPE(GGrnIndexColumnBuilder,
                     ggrn_index_column_builder,
                     GGRN,
                     INDEX_COLUMN_BUILDER,
                     GObject)

GGrnIndexColumnBuilder *
ggrn_index_column_builder_new(GGrnContext *context,
                              const gchar *index_column_name,
                              GError **error);
gboolean
ggrn_index_column_builder_set_max_section_id(GGrnIndexColumnBuilder *builder,
                                             guint32 max_section_id,
                                             GError **error);
gboolean
ggrn_index_column_builder_append_text(GGrnIndexColumnBuilder *builder,
                                      guint32 record_id,
                                      guint32 section_id,
                                      const gchar *text,
                                      GError **error);
gboolean
ggrn_index_column_builder_append_texts(GGrnIndexColumnBuilder *builder,
                                       guint32 record_id,
                                       guint32 section_id,
                                       const gchar **texts,
                                       gsize n_texts,
                                       GError **error);
gboolean
ggrn_index_column_builder_commit(GGrnIndexColumnBuilder *builder,
                                 GError **error);
gboolean
ggrn_index_column_builder_close(GGrnIndexColumnBuilder *builder,
                                GError **error);

G_END_DECLS
