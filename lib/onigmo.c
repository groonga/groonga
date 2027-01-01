/*
  Copyright(C) 2018 Kouhei Sutou <kou@clear-code.com>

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

#include "grn_ctx.h"
#include "grn_ctx_impl.h"
#include "grn_onigmo.h"

#include <string.h>

#ifdef GRN_SUPPORT_REGEXP
bool
grn_onigmo_is_valid_encoding(grn_ctx *ctx)
{
  switch (ctx->encoding) {
  case GRN_ENC_EUC_JP:
  case GRN_ENC_UTF8:
  case GRN_ENC_SJIS:
  case GRN_ENC_LATIN1:
  case GRN_ENC_KOI8R:
    return true;
  default:
    return false;
  }
}

OnigRegex
grn_onigmo_new(grn_ctx *ctx,
               const char *pattern,
               size_t pattern_length,
               OnigOptionType option,
               const OnigSyntaxType *syntax,
               const char *context)
{
  OnigEncoding onig_encoding;
  OnigRegex onig_regex;
  int onig_result;
  OnigErrorInfo onig_error_info;

  switch (ctx->encoding) {
  case GRN_ENC_EUC_JP:
    onig_encoding = ONIG_ENCODING_EUC_JP;
    break;
  case GRN_ENC_UTF8:
    onig_encoding = ONIG_ENCODING_UTF8;
    break;
  case GRN_ENC_SJIS:
    onig_encoding = ONIG_ENCODING_CP932;
    break;
  case GRN_ENC_LATIN1:
    onig_encoding = ONIG_ENCODING_ISO_8859_1;
    break;
  case GRN_ENC_KOI8R:
    onig_encoding = ONIG_ENCODING_KOI8_R;
    break;
  default:
    ERR(GRN_INVALID_ARGUMENT,
        "%s[regexp][new] invalid encoding: <%.*s>: <%s>",
        context,
        (int)pattern_length,
        pattern,
        grn_encoding_to_string(ctx->encoding));
    return NULL;
  }

  onig_result = onig_new(&onig_regex,
                         pattern,
                         pattern + pattern_length,
                         option,
                         onig_encoding,
                         syntax,
                         &onig_error_info);
  if (onig_result != ONIG_NORMAL) {
    char message[ONIG_MAX_ERROR_MESSAGE_LEN];
    onig_error_code_to_str(message, onig_result, &onig_error_info);
    ERR(GRN_INVALID_ARGUMENT,
        "%s[regexp][new] "
        "failed to create regular expression object: <%.*s>: %s",
        context,
        (int)pattern_length,
        pattern,
        message);
    return NULL;
  }

  return onig_regex;
}

/* grn_operator_exec_regexp() compiles the same patterns for each
 * record. So we cache compiled regular expressions per grn_ctx. An
 * expression may use multiple patterns such as `a @~ "x" || b @~ "y"`.
 * So we cache some patterns. We replace the oldest entry when the cache
 * is full. */
#  define GRN_ONIGMO_CACHE_N_ENTRIES 8

typedef struct {
  grn_encoding encoding;
  grn_obj pattern;
  OnigRegex regex;
} grn_onigmo_cache_entry;

typedef struct {
  grn_onigmo_cache_entry entries[GRN_ONIGMO_CACHE_N_ENTRIES];
  uint32_t next;
} grn_onigmo_cache;

static grn_onigmo_cache *
grn_onigmo_cache_ensure(grn_ctx *ctx)
{
  grn_onigmo_cache *cache = ctx->impl->onigmo_cache;
  if (cache) {
    return cache;
  }
  cache = GRN_MALLOC(sizeof(grn_onigmo_cache));
  if (!cache) {
    return NULL;
  }
  for (uint32_t i = 0; i < GRN_ONIGMO_CACHE_N_ENTRIES; i++) {
    grn_onigmo_cache_entry *entry = &(cache->entries[i]);
    entry->regex = NULL;
    GRN_TEXT_INIT(&(entry->pattern), 0);
  }
  cache->next = 0;
  ctx->impl->onigmo_cache = cache;
  return cache;
}

OnigRegex
grn_onigmo_cache_get(grn_ctx *ctx,
                     const char *pattern,
                     size_t pattern_length,
                     const char *context)
{
  grn_onigmo_cache *cache = grn_onigmo_cache_ensure(ctx);
  if (!cache) {
    return NULL;
  }

  for (uint32_t i = 0; i < GRN_ONIGMO_CACHE_N_ENTRIES; i++) {
    grn_onigmo_cache_entry *entry = &(cache->entries[i]);
    if (entry->regex && entry->encoding == ctx->encoding &&
        GRN_TEXT_LEN(&(entry->pattern)) == pattern_length &&
        (pattern_length == 0 ||
         memcmp(GRN_TEXT_VALUE(&(entry->pattern)), pattern, pattern_length) ==
           0)) {
      return entry->regex;
    }
  }

  OnigRegex regex = grn_onigmo_new(ctx,
                                   pattern,
                                   pattern_length,
                                   GRN_ONIGMO_OPTION_DEFAULT,
                                   GRN_ONIGMO_SYNTAX_DEFAULT,
                                   context);
  if (!regex) {
    return NULL;
  }

  grn_onigmo_cache_entry *entry = &(cache->entries[cache->next]);
  if (entry->regex) {
    onig_free(entry->regex);
    entry->regex = NULL;
  }
  GRN_BULK_REWIND(&(entry->pattern));
  if (grn_bulk_write(ctx, &(entry->pattern), pattern, pattern_length) !=
      GRN_SUCCESS) {
    onig_free(regex);
    return NULL;
  }
  entry->encoding = ctx->encoding;
  entry->regex = regex;
  cache->next = (cache->next + 1) % GRN_ONIGMO_CACHE_N_ENTRIES;
  return regex;
}

void
grn_onigmo_cache_fin(grn_ctx *ctx)
{
  grn_onigmo_cache *cache = ctx->impl->onigmo_cache;
  if (!cache) {
    return;
  }
  for (uint32_t i = 0; i < GRN_ONIGMO_CACHE_N_ENTRIES; i++) {
    grn_onigmo_cache_entry *entry = &(cache->entries[i]);
    if (entry->regex) {
      onig_free(entry->regex);
    }
    GRN_OBJ_FIN(ctx, &(entry->pattern));
  }
  GRN_FREE(cache);
  ctx->impl->onigmo_cache = NULL;
}

#endif /* GRN_SUPPORT_REGEXP */
