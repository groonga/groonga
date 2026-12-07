/*
  Copyright (C) 2019  Brazil
  Copyright (C) 2019-2025  Sutou Kouhei <kou@clear-code.com>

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

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \brief Compute differences between expected index content and
 *        actual index content.
 *
 * See \ref grn_index_column_diff_full() for details. This uses the
 * default options.
 *
 * \param ctx The context object.
 * \param index_column The target index column.
 * \param diff The result. This is an output parameter.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc on
 *         error.
 */
GRN_API grn_rc
grn_index_column_diff(grn_ctx *ctx, grn_obj *index_column, grn_obj **diff);

/**
 * \brief Options for \ref grn_index_column_diff().
 *
 * \since 14.1.3
 */
typedef struct grn_index_column_diff_options grn_index_column_diff_options;

/**
 * \brief Create a new options.
 *
 * \param ctx The context object.
 *
 * \return The newly created options on success, `NULL` on error.
 *
 *         See `ctx->rc` for error details.
 *
 * \since 14.1.3
 */
GRN_API grn_index_column_diff_options *
grn_index_column_diff_options_open(grn_ctx *ctx);

/**
 * \brief Free the options.
 *
 * \param ctx The context object.
 * \param options The options to be freed.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc on
 *         error.
 *
 * \since 14.1.3
 */
GRN_API grn_rc
grn_index_column_diff_options_close(grn_ctx *ctx,
                                    grn_index_column_diff_options *options);

/**
 * \brief Get the log level that is used for progress logs.
 *
 * \param ctx The context object.
 * \param options The target options.
 *
 * \return The log level to be used for progress logs. If `options` is
 *         `NULL`, the default log level is returned.
 *
 * \since 14.1.3
 */
GRN_API grn_log_level
grn_index_column_diff_options_get_progress_log_level(
  grn_ctx *ctx, grn_index_column_diff_options *options);

/**
 * \brief Set the log level that is used for progress logs.
 *
 * \param ctx The context object.
 * \param options The target options. Must not `NULL`.
 * \param level The log level for progress logs.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc on
 *         error.
 *
 * \since 14.1.3
 */
GRN_API grn_rc
grn_index_column_diff_options_set_progress_log_level(
  grn_ctx *ctx, grn_index_column_diff_options *options, grn_log_level level);

/**
 * \brief Compute differences between expected index content and
 *        actual index content with options.
 *
 * You can use this to check whether the target index column is broken
 * or not.
 *
 * Expected index content is computed from the sources. So you can't
 * update the sources while this is executing. If you update the
 * sources, the result of this may be incorrect.
 *
 * \param ctx The context object.
 * \param index_column The target index column.
 * \param options The target options.
 * \param diff The result. This is an output parameter.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc on
 *         error.
 *
 * \since 14.1.3
 */
GRN_API grn_rc
grn_index_column_diff_full(grn_ctx *ctx,
                           grn_obj *index_column,
                           grn_index_column_diff_options *options,
                           grn_obj **diff);

GRN_API bool
grn_index_column_is_usable(grn_ctx *ctx,
                           grn_obj *index_column,
                           grn_operator op);

/**
 * \brief A builder to build an index column from values given by
 *        the caller.
 *
 * This is useful when values aren't stored in Groonga. For example,
 * you can build an index column for values in another storage system.
 * The index column doesn't need any source.
 *
 * This uses the offline index construction. It's faster than adding
 * values one by one.
 *
 * Usage:
 *
 * 1. Create a builder by \ref grn_index_column_builder_open.
 * 2. Set the max section ID by \ref
 *    grn_index_column_builder_set_max_section_id if it's needed.
 * 3. Append values by \ref grn_index_column_builder_append.
 * 4. Finish the build by \ref grn_index_column_builder_commit.
 * 5. Close the builder by \ref grn_index_column_builder_close.
 *
 * You must use the same context that is passed to \ref
 * grn_index_column_builder_open for all functions for the builder.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef struct grn_index_column_builder grn_index_column_builder;

/**
 * \brief Create a new builder for an index column.
 *
 * The index column must be empty. The index column is invisible
 * until the builder is closed.
 *
 * The lexicon of the index column must be a hash table, a patricia
 * trie or a double array trie. An index column that has
 * `WITH_POSITION` must have a tokenizer or a lexicon whose key is a
 * text type.
 *
 * \param ctx The context object.
 * \param index_column The index column to be built.
 *
 * \return A newly created builder on success, `NULL` on error. See
 *         `ctx->rc` for error details.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API grn_index_column_builder *
grn_index_column_builder_open(grn_ctx *ctx, grn_obj *index_column);

/**
 * \brief Close a builder.
 *
 * If the builder isn't committed, values appended so far aren't
 * added to the index column. Note that terms in them may be already
 * added to the lexicon.
 *
 * \param ctx The context object.
 * \param builder The builder to be closed.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc on
 *         error.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API grn_rc
grn_index_column_builder_close(grn_ctx *ctx, grn_index_column_builder *builder);

/**
 * \brief Set the max section ID.
 *
 * Section IDs passed to \ref grn_index_column_builder_append must be
 * between 1 and the max section ID. If you append vectors that use a
 * section per element (see \ref grn_index_column_builder_append),
 * the max section ID must be larger than or equal to the max number
 * of elements.
 *
 * If the index column doesn't have `WITH_SECTION`, the max section ID
 * must be 1.
 *
 * The default is the number of sources of the index column. If the
 * index column doesn't have any source, the default is 1.
 *
 * You must call this before the first \ref
 * grn_index_column_builder_append.
 *
 * \param ctx The context object.
 * \param builder The builder.
 * \param max_section_id The max section ID. It must be 1 or larger.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc on
 *         error.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API grn_rc
grn_index_column_builder_set_max_section_id(grn_ctx *ctx,
                                            grn_index_column_builder *builder,
                                            uint32_t max_section_id);

/**
 * \brief Append a value.
 *
 * Values must be appended in ascending order of record ID. Values for
 * the same record must be appended in ascending order of section ID.
 * You can append multiple values for the same record and section.
 *
 * If the index column has `WITH_SECTION` and a tokenizer, each
 * element of a vector (\ref GRN_VECTOR) uses its own section: 1, 2,
 * 3, ... In this case, the vector must be the only value of the
 * record and `section_id` must be 1.
 *
 * If this fails because of an invalid argument such as an invalid
 * order, nothing is changed. You can append the next value. If this
 * fails while it's appending the value, the builder may have a part
 * of the value. You can't append more values or commit the builder
 * after that. You need to close the builder.
 *
 * \param ctx The context object.
 * \param builder The builder.
 * \param record_id The ID of the record that has the value. It must
 *                  be an ID of the source table of the index
 *                  column. The source table is the table specified
 *                  when the index column is created. It's not the
 *                  lexicon.
 * \param section_id The section ID of the value. It's 1 origin.
 * \param value The value to be indexed. It must be a bulk, a uniform
 *              vector or a vector.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc on
 *         error.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API grn_rc
grn_index_column_builder_append(grn_ctx *ctx,
                                grn_index_column_builder *builder,
                                grn_id record_id,
                                uint32_t section_id,
                                grn_obj *value);

/**
 * \brief Finish building the index column with the appended values.
 *
 * You can't append more values after this.
 *
 * If this fails, the index column may have only a part of the
 * appended values. You need to truncate the index column and build it
 * again.
 *
 * \param ctx The context object.
 * \param builder The builder.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc on
 *         error.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API grn_rc
grn_index_column_builder_commit(grn_ctx *ctx,
                                grn_index_column_builder *builder);

#ifdef __cplusplus
}
#endif
