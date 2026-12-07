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

#include <groonga-glib/error-internal.h>

/**
 * SECTION: error
 * @title: Error
 * @include: groonga-glib/groonga-glib.h
 *
 * Errors in groonga-glib use the #GGRN_ERROR domain.
 */

GQuark
ggrn_error_quark(void)
{
  return g_quark_from_static_string("ggrn-error-quark");
}

gboolean
ggrn_error_check(grn_ctx *ctx, GError **error, const gchar *tag)
{
  if (ctx->rc == GRN_SUCCESS) {
    return TRUE;
  }
  g_set_error(error,
              GGRN_ERROR,
              ctx->rc,
              "%s: %s: %s",
              tag,
              grn_rc_to_string(ctx->rc),
              ctx->errbuf);
  return FALSE;
}
