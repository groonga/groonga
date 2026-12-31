/*
  Copyright (C) 2016-2017  Brazil
  Copyright (C) 2019-2022  Sutou Kouhei <kou@clear-code.com>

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

#include "grn_str.h"

void
grn_raw_string_lstrip(grn_ctx *ctx,
                      grn_raw_string *string)
{
  const char *end;
  int space_len;

  end = string->value + string->length;
  while (string->value < end) {
    space_len = grn_isspace(string->value, ctx->encoding);
    if (space_len == 0) {
      break;
    }
    string->value += space_len;
    string->length -= (size_t)space_len;
  }
}

bool
grn_raw_string_have_sub_string(grn_ctx *ctx,
                               grn_raw_string *string,
                               grn_raw_string *sub_string)
{
  if (sub_string->length == 0) {
    return false;
  }

  if (sub_string->length > string->length) {
    return false;
  }

  /* A byte sequence match is always a character sequence match in UTF-8
   * and single byte encodings. It's not always true in EUC-JP and
   * Shift_JIS because the second byte of a character may be the same as
   * the first byte of another character. We need to check whether a match
   * starts at a character boundary for them. */
  bool need_char_boundary_check = false;
  switch (ctx->encoding) {
  case GRN_ENC_EUC_JP:
  case GRN_ENC_SJIS:
    need_char_boundary_check = true;
    break;
  default:
    break;
  }

  /* We find candidates by a byte in sub_string with memchr(). The first
   * byte of a multibyte character is shared by many characters. For
   * example, most Japanese characters in UTF-8 start with 0xE3. We use
   * the last byte for this case to reduce candidates. */
  size_t key_offset = 0;
  if ((unsigned char)(sub_string->value[0]) >= 0x80) {
    key_offset = sub_string->length - 1;
  }
  const char key = sub_string->value[key_offset];

  const char *string_end = string->value + string->length;
  const char *last_candidate = string_end - sub_string->length;
  const char *char_boundary = string->value;
  const char *current = string->value;
  while (current <= last_candidate) {
    const char *key_position = memchr(current + key_offset,
                                      key,
                                      (size_t)(last_candidate - current) + 1);
    if (!key_position) {
      return false;
    }
    const char *candidate = key_position - key_offset;
    if (memcmp(candidate, sub_string->value, sub_string->length) == 0) {
      if (!need_char_boundary_check) {
        return true;
      }
      while (char_boundary < candidate) {
        int char_length = grn_charlen(ctx, char_boundary, string_end);
        if (char_length == 0) {
          return false;
        }
        char_boundary += char_length;
      }
      if (char_boundary == candidate) {
        return true;
      }
    }
    current = candidate + 1;
  }

  return false;
}

bool
grn_raw_string_have_sub_string_cstring(grn_ctx *ctx,
                                       grn_raw_string *string,
                                       const char *sub_cstring)
{
  grn_raw_string sub_string;
  if (sub_cstring) {
    sub_string.value = sub_cstring;
    sub_string.length = strlen(sub_cstring);
  } else {
    sub_string.value = NULL;
    sub_string.length = 0;
  }

  return grn_raw_string_have_sub_string(ctx, string, &sub_string);
}

grn_raw_string
grn_raw_string_substring(grn_ctx *ctx,
                         const grn_raw_string *string,
                         size_t start,
                         int64_t length)
{
  grn_raw_string substring;
  substring.value = string->value + start;
  if (length < 0) {
    int64_t substring_length = (int64_t)(string->length - start) + length + 1;
    if (substring_length < 0) {
      substring.length = 0;
    } else {
      substring.length = (size_t)substring_length;
    }
  } else {
    substring.length = (size_t)length;
  }
  return substring;
}
