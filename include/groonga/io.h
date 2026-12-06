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

#ifdef __cplusplus
extern "C" {
#endif

/*
 * IO backend API.
 *
 * This is an experimental API. This may be changed without backward
 * compatibility.
 *
 * An IO backend provides the storage of database files instead of the
 * local file system. For example, it's useful to embed Groonga
 * database files into another storage system.
 *
 * An IO backend is used per database. Set it by
 * grn_ctx_set_io_backend() before grn_db_create() or grn_db_open().
 *
 * Limitations:
 *
 * * WAL isn't available for a database that uses an IO backend.
 * * Some files such as logs and plugins still use the local file
 *   system.
 * * The temporary file for building an index offline is created in
 *   the temporary directory of the local file system.
 */

/**
 * \brief An opaque object to define an IO backend.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef struct _grn_io_backend grn_io_backend;

/**
 * \brief Flags for \ref grn_io_backend_open_func.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef uint32_t grn_io_backend_open_flags;

/**
 * \brief Open the file only for reading. If this isn't specified, the
 *        file is opened for reading and writing.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
#define GRN_IO_BACKEND_OPEN_FLAG_READ_ONLY (0x01)
/**
 * \brief Create the file if it doesn't exist.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
#define GRN_IO_BACKEND_OPEN_FLAG_CREATE (0x02)
/**
 * \brief Fail if the file already exists. This is used with \ref
 *        GRN_IO_BACKEND_OPEN_FLAG_CREATE.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
#define GRN_IO_BACKEND_OPEN_FLAG_EXCLUSIVE (0x04)

/*
 * Common rules for all callbacks:
 *
 * * `user_data` is the value passed to grn_io_backend_open().
 * * A callback that returns grn_rc must return GRN_SUCCESS on
 *   success. On failure, it should report the details to `ctx` by
 *   setting `ctx->rc` and `ctx->errbuf`, and returns the error code.
 *   grn_io_backend_path_try_remove_func is an exception. It must not
 *   report the details to `ctx`.
 * * Callbacks may be called from multiple threads at the same time.
 */

/**
 * \brief Open a file.
 *
 * \param ctx The context object.
 * \param path The path of the file.
 * \param flags The flags. See \ref grn_io_backend_open_flags.
 * \param file The output of the opened file. It must not be `NULL` on
 *             success. It's passed to other callbacks as `file`.
 * \param user_data The user data.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc
 *         on error.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_open_func)(grn_ctx *ctx,
                                           const char *path,
                                           grn_io_backend_open_flags flags,
                                           void **file,
                                           void *user_data);
/**
 * \brief Close a file opened by \ref grn_io_backend_open_func.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_close_func)(grn_ctx *ctx,
                                            void *file,
                                            void *user_data);
/**
 * \brief Read `size` bytes at `offset` to `buffer`. It's an error
 *        that the file doesn't have `size` bytes at `offset`.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_read_func)(grn_ctx *ctx,
                                           void *file,
                                           void *buffer,
                                           size_t size,
                                           uint64_t offset,
                                           void *user_data);
/**
 * \brief Write `size` bytes in `buffer` at `offset`. The file is
 *        extended if it's needed.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_write_func)(grn_ctx *ctx,
                                            void *file,
                                            const void *buffer,
                                            size_t size,
                                            uint64_t offset,
                                            void *user_data);
/**
 * \brief Get the size of a file.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_get_size_func)(grn_ctx *ctx,
                                               void *file,
                                               uint64_t *size,
                                               void *user_data);
/**
 * \brief Map `length` bytes at `offset` of a file to memory.
 *
 * The file is extended if it's shorter than `offset + length`. The
 * extended region is zero cleared.
 *
 * The backend must remember the offset of the mapping if it needs
 * the offset in \ref grn_io_backend_sync_func or \ref
 * grn_io_backend_unmap_func because they don't receive the offset.
 *
 * Groonga doesn't call this for a temporary object that doesn't have
 * any file. Groonga allocates memory for it by itself.
 *
 * \return The mapped address on success, `NULL` on error.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef void *(*grn_io_backend_map_func)(
  grn_ctx *ctx, void *file, uint64_t offset, size_t length, void *user_data);
/**
 * \brief Unmap a mapping created by \ref grn_io_backend_map_func.
 *
 * This must not fail. It must release the mapping.
 *
 * If \ref grn_io_backend_set_write_back_on_sync is `true`, Groonga
 * calls \ref grn_io_backend_sync_func before this to write back
 * changes in the mapping. If the sync fails, Groonga doesn't call
 * this and keeps the mapping to retry later.
 *
 * If \ref grn_io_backend_set_write_back_on_sync is `false`, changes
 * in the mapping must be kept in the file after this like `munmap()`.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef void (*grn_io_backend_unmap_func)(
  grn_ctx *ctx, void *file, void *start, size_t length, void *user_data);
/**
 * \brief Write back changes in a mapping to the file.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_sync_func)(
  grn_ctx *ctx, void *file, void *start, size_t length, void *user_data);
/**
 * \brief Write back all changes in a file to the storage.
 *
 * This is optional. See \ref grn_io_backend_set_write_back_on_sync
 * for how Groonga uses this.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_sync_file_func)(grn_ctx *ctx,
                                                void *file,
                                                void *user_data);
/**
 * \brief Write the lock in the header of a file. Groonga calls this
 *        on each lock/unlock with the current value of the lock.
 *
 * Groonga uses the lock in a file to detect a crash while the file is
 * locked. If the lock is written, Groonga can detect it. A locked
 * file after a crash needs `lock_clear`.
 *
 * You can do nothing in this. For example, you can do nothing when
 * changes in a mapping are visible in the file immediately like
 * `mmap()` with `MAP_SHARED`. You can also do nothing when you don't
 * want to write on each lock/unlock for performance. In this case, the
 * lock in the file is updated only when the mapping is written back.
 * So Groonga may not detect a crash and a file may stay locked after
 * a crash.
 *
 * \param ctx The context object.
 * \param file The file.
 * \param lock The current value of the lock.
 * \param size The size of the lock.
 * \param offset The offset of the lock in the file.
 * \param user_data The user data.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc
 *         on error.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_sync_lock_func)(grn_ctx *ctx,
                                                void *file,
                                                const void *lock,
                                                size_t size,
                                                uint64_t offset,
                                                void *user_data);
/**
 * \brief Check whether a path exists. This must not report an error.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef bool (*grn_io_backend_path_exist_func)(grn_ctx *ctx,
                                               const char *path,
                                               void *user_data);
/**
 * \brief Get the size of a path.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_path_get_size_func)(grn_ctx *ctx,
                                                    const char *path,
                                                    uint64_t *size,
                                                    void *user_data);
/**
 * \brief Remove a path.
 *
 * An opened file may be removed. The opened file must be still
 * available until it's closed like POSIX.
 *
 * This must not report an error to `ctx` because some callers just
 * try to remove a path. This just returns \ref grn_rc. The caller
 * reports an error if needed.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc
 *         on error. For example, \ref GRN_NO_SUCH_FILE_OR_DIRECTORY
 *         is returned when `path` doesn't exist.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_path_try_remove_func)(grn_ctx *ctx,
                                                      const char *path,
                                                      void *user_data);
/**
 * \brief Rename a path. If `new_path` exists, it's replaced.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_path_rename_func)(grn_ctx *ctx,
                                                  const char *old_path,
                                                  const char *new_path,
                                                  void *user_data);
/**
 * \brief Warm a path. Groonga calls this for each file of an object
 *        by `object_warm`. For example, you can read the content of
 *        the path to your cache.
 *
 * You can do nothing in this. For example, you can do nothing when
 * all files are always in memory.
 *
 * \param ctx The context object.
 * \param path The path to be warmed.
 * \param user_data The user data.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc
 *         on error.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
typedef grn_rc (*grn_io_backend_path_warm_func)(grn_ctx *ctx,
                                                const char *path,
                                                void *user_data);

/**
 * \brief Create a new IO backend.
 *
 * You must set all callbacks except \ref
 * grn_io_backend_sync_file_func before you pass it to \ref
 * grn_ctx_set_io_backend. You must not change callbacks after that.
 *
 * \param ctx The context object.
 * \param user_data The user data passed to all callbacks. You must
 *                  keep it available until you close the IO backend.
 *
 * \return A newly created IO backend on success, `NULL` on error.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API grn_io_backend *
grn_io_backend_open(grn_ctx *ctx, void *user_data);
/**
 * \brief Close an IO backend.
 *
 * You must close all databases that use the IO backend before you
 * close it.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API grn_rc
grn_io_backend_close(grn_ctx *ctx, grn_io_backend *backend);
/**
 * \brief Get the user data passed to \ref grn_io_backend_open.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API void *
grn_io_backend_get_user_data(grn_ctx *ctx, grn_io_backend *backend);

/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_open_func(grn_ctx *ctx,
                             grn_io_backend *backend,
                             grn_io_backend_open_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_close_func(grn_ctx *ctx,
                              grn_io_backend *backend,
                              grn_io_backend_close_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_read_func(grn_ctx *ctx,
                             grn_io_backend *backend,
                             grn_io_backend_read_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_write_func(grn_ctx *ctx,
                              grn_io_backend *backend,
                              grn_io_backend_write_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_get_size_func(grn_ctx *ctx,
                                 grn_io_backend *backend,
                                 grn_io_backend_get_size_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_map_func(grn_ctx *ctx,
                            grn_io_backend *backend,
                            grn_io_backend_map_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_unmap_func(grn_ctx *ctx,
                              grn_io_backend *backend,
                              grn_io_backend_unmap_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_sync_func(grn_ctx *ctx,
                             grn_io_backend *backend,
                             grn_io_backend_sync_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_sync_file_func(grn_ctx *ctx,
                                  grn_io_backend *backend,
                                  grn_io_backend_sync_file_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_sync_lock_func(grn_ctx *ctx,
                                  grn_io_backend *backend,
                                  grn_io_backend_sync_lock_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_path_exist_func(grn_ctx *ctx,
                                   grn_io_backend *backend,
                                   grn_io_backend_path_exist_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_path_get_size_func(grn_ctx *ctx,
                                      grn_io_backend *backend,
                                      grn_io_backend_path_get_size_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_path_try_remove_func(
  grn_ctx *ctx,
  grn_io_backend *backend,
  grn_io_backend_path_try_remove_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_path_rename_func(grn_ctx *ctx,
                                    grn_io_backend *backend,
                                    grn_io_backend_path_rename_func func);
/** \warning This is experimental. \since 16.1.9 */
GRN_API grn_rc
grn_io_backend_set_path_warm_func(grn_ctx *ctx,
                                  grn_io_backend *backend,
                                  grn_io_backend_path_warm_func func);

/**
 * \brief Set whether changes in a mapping are kept only in the
 *        mapping until they're written back by \ref
 *        grn_io_backend_sync_func.
 *
 * The default is `false`.
 *
 * If this is `true`:
 *
 * * Groonga calls \ref grn_io_backend_sync_func before \ref
 *   grn_io_backend_unmap_func.
 * * On flush, Groonga calls \ref grn_io_backend_sync_func for all
 *   mappings and then calls \ref grn_io_backend_sync_file_func if
 *   it's set.
 *
 * If this is `false`, changes in a mapping must be visible in the
 * file immediately like `mmap()` with `MAP_SHARED`. On flush, Groonga
 * calls only \ref grn_io_backend_sync_file_func if it's set.
 * Otherwise, Groonga calls \ref grn_io_backend_sync_func for
 * mappings.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API grn_rc
grn_io_backend_set_write_back_on_sync(grn_ctx *ctx,
                                      grn_io_backend *backend,
                                      bool write_back_on_sync);

/**
 * \brief Use the IO backend for databases created or opened by
 *        \ref grn_db_create or \ref grn_db_open with this context.
 *
 * A database remembers the IO backend when it's created or opened.
 * All files of the database use the IO backend until the database is
 * closed. Other contexts that use the database by \ref grn_ctx_use
 * also use the IO backend. So you can use databases that use
 * different IO backends in the same process.
 *
 * While the context uses a database, all files use the IO backend
 * of the database. Files that don't belong to the database such as
 * a persistent cache also use it. While the context doesn't use any
 * database, all files use `backend`.
 *
 * You must keep `backend` until all databases that use it are
 * closed.
 *
 * \param ctx The context object.
 * \param backend The IO backend to use. `NULL` means the local file
 *                system.
 *
 * \return \ref GRN_SUCCESS on success, the appropriate \ref grn_rc
 *         on error. \ref GRN_INVALID_ARGUMENT is returned when a
 *         required callback isn't set.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API grn_rc
grn_ctx_set_io_backend(grn_ctx *ctx, grn_io_backend *backend);
/**
 * \brief Get the IO backend set by \ref grn_ctx_set_io_backend.
 *
 * \return The IO backend. `NULL` means the local file system.
 *
 * \warning This is experimental.
 *
 * \since 16.1.9
 */
GRN_API grn_io_backend *
grn_ctx_get_io_backend(grn_ctx *ctx);

#ifdef __cplusplus
}
#endif
