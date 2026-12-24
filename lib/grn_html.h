/*
  Copyright (C) 2022-2026  Sutou Kouhei <kou@clear-code.com>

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

#include "grn_ctx.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  GRN_HTML_STATE_TEXT,
  GRN_HTML_STATE_IN_TAG,
  GRN_HTML_STATE_IN_CHAR_REF,
} grn_html_state;

bool
grn_html_parse_numeric_char_ref(const char *start,
                                const char *end,
                                bool is_hex,
                                uint32_t *code_point);
bool
grn_html_expand_numeric_char_ref(grn_ctx *ctx,
                                 grn_obj *buffer,
                                 uint32_t code_point);
bool
grn_html_expand_named_char_ref(grn_ctx *ctx,
                               grn_obj *buffer,
                               const char *name,
                               size_t length);
bool
grn_html_is_tag_open(const char *next, const char *end);

#ifdef __cplusplus
}
#endif
