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

#include <glib-object.h>

G_BEGIN_DECLS

#define GGRN_TYPE_CONTEXT (ggrn_context_get_type())
G_DECLARE_FINAL_TYPE(GGrnContext, ggrn_context, GGRN, CONTEXT, GObject)

GGrnContext *
ggrn_context_new(GError **error);
gchar *
ggrn_context_execute_command(GGrnContext *context,
                             const gchar *command,
                             GError **error);

G_END_DECLS
