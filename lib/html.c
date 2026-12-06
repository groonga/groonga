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

#include "grn_html.h"
#include "grn_str.h"

/* Parses the digits of a numeric character reference ("&#D...;" or
 * "&#xH...;") in [start, end). A value larger than U+10FFFF saturates to
 * 0x110000 instead of wrapping around, so grn_text_code_point() replaces it
 * with U+FFFD. For example, "&#4294967361;" (0x100000041) must not become
 * "A" (0x41).
 * See also:
 * https://html.spec.whatwg.org/multipage/parsing.html#numeric-character-reference-end-state
 */
bool
grn_html_parse_numeric_char_ref(const char *start,
                                const char *end,
                                bool is_hex,
                                uint32_t *code_point)
{
  uint32_t value = 0;
  const char *current;
  for (current = start; current < end; current++) {
    uint32_t digit;
    if ('0' <= *current && *current <= '9') {
      digit = (uint32_t)(*current - '0');
    } else if (is_hex && 'a' <= *current && *current <= 'f') {
      digit = (uint32_t)(*current - 'a') + 10;
    } else if (is_hex && 'A' <= *current && *current <= 'F') {
      digit = (uint32_t)(*current - 'A') + 10;
    } else {
      return false;
    }
    if (value <= 0x10FFFF) {
      value = value * (is_hex ? 16 : 10) + digit;
    }
  }
  *code_point = (value > 0x10FFFF) ? 0x110000 : value;
  return true;
}

bool
grn_html_expand_numeric_char_ref(grn_ctx *ctx,
                                 grn_obj *buffer,
                                 uint32_t code_point)
{
  /* Special code points.
   * See also:
   * https://html.spec.whatwg.org/multipage/parsing.html#numeric-character-reference-end-state
   */
  switch (code_point) {
  case 0x80:
    code_point = 0x20AC;
    break;
  case 0x82:
    code_point = 0x201A;
    break;
  case 0x83:
    code_point = 0x0192;
    break;
  case 0x84:
    code_point = 0x201E;
    break;
  case 0x85:
    code_point = 0x2026;
    break;
  case 0x86:
    code_point = 0x2020;
    break;
  case 0x87:
    code_point = 0x2021;
    break;
  case 0x88:
    code_point = 0x02C6;
    break;
  case 0x89:
    code_point = 0x2030;
    break;
  case 0x8A:
    code_point = 0x0160;
    break;
  case 0x8B:
    code_point = 0x2039;
    break;
  case 0x8C:
    code_point = 0x0152;
    break;
  case 0x8E:
    code_point = 0x017D;
    break;
  case 0x91:
    code_point = 0x2018;
    break;
  case 0x92:
    code_point = 0x2019;
    break;
  case 0x93:
    code_point = 0x201C;
    break;
  case 0x94:
    code_point = 0x201D;
    break;
  case 0x95:
    code_point = 0x2022;
    break;
  case 0x96:
    code_point = 0x2013;
    break;
  case 0x97:
    code_point = 0x2014;
    break;
  case 0x98:
    code_point = 0x02DC;
    break;
  case 0x99:
    code_point = 0x2122;
    break;
  case 0x9A:
    code_point = 0x0161;
    break;
  case 0x9B:
    code_point = 0x203A;
    break;
  case 0x9C:
    code_point = 0x0153;
    break;
  case 0x9E:
    code_point = 0x017E;
    break;
  case 0x9F:
    code_point = 0x0178;
    break;
  default:
    break;
  }
  grn_text_code_point(ctx, buffer, code_point);
  return true;
}

/* Returns whether "<" followed by `next` starts markup such as a start
 * tag, an end tag or a comment. "<" starts markup only when it is followed
 * by an ASCII letter, "/", "!" or "?". Otherwise, "<" is just text as in
 * "1 < 2".
 * See also:
 * https://html.spec.whatwg.org/multipage/parsing.html#tag-open-state
 */
bool
grn_html_is_tag_open(const char *next, const char *end)
{
  if (next >= end) {
    return false;
  }
  return ('a' <= *next && *next <= 'z') || ('A' <= *next && *next <= 'Z') ||
         *next == '/' || *next == '!' || *next == '?';
}

#include "normalizer_html_expand_named_char_ref.c"
