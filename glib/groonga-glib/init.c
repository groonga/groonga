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
#include <groonga-glib/init.h>

/**
 * SECTION: initialization
 * @title: Initialization
 * @include: groonga-glib/groonga-glib.h
 *
 * You must call ggrn_init() before you use groonga-glib. You should
 * call ggrn_fin() when you no longer use groonga-glib.
 */

/**
 * ggrn_init:
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * Initializes Groonga. This is the same as `grn_init()`. You must
 * call this before you use groonga-glib.
 *
 * Returns: %TRUE on success, %FALSE on error.
 *
 * Since: 16.1.9
 */
gboolean
ggrn_init(GError **error)
{
  grn_rc rc = grn_init();
  if (rc != GRN_SUCCESS) {
    g_set_error(error,
                GGRN_ERROR,
                rc,
                "[init] failed to initialize Groonga: %s",
                grn_rc_to_string(rc));
    return FALSE;
  }
  return TRUE;
}

/**
 * ggrn_fin:
 * @error: (nullable): Return location for a #GError or %NULL.
 *
 * Finalizes Groonga. This is the same as `grn_fin()`. All
 * #GGrnContext must be freed before you call this.
 *
 * Returns: %TRUE on success, %FALSE on error.
 *
 * Since: 16.1.9
 */
gboolean
ggrn_fin(GError **error)
{
  grn_rc rc = grn_fin();
  if (rc != GRN_SUCCESS) {
    g_set_error(error,
                GGRN_ERROR,
                rc,
                "[fin] failed to finalize Groonga: %s",
                grn_rc_to_string(rc));
    return FALSE;
  }
  return TRUE;
}
