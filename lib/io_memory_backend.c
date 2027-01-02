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

/*
 * The in-memory IO backend. The groonga command uses this for the
 * ":memory:" database. This is implemented only with the public IO
 * backend API. So this is also a test for the IO backend API. Each
 * in-memory IO backend has its own files. All files are freed when
 * the IO backend is closed.
 *
 * A file is stored as chunks that are allocated on write. So a sparse
 * file doesn't use memory for its holes.
 *
 * A mapping is a copy of the region. Changes in a mapping are written
 * back to the file by sync. So write_back_on_sync is true.
 */

#include "grn_io.h"

#include <stdlib.h>
#include <string.h>

#define GRN_IO_MEMORY_CHUNK_SIZE ((uint64_t)(64 * 1024))

typedef struct grn_io_memory_file grn_io_memory_file;
struct grn_io_memory_file {
  grn_io_memory_file *next;
  char *path;
  uint8_t **chunks;
  uint64_t n_chunks;
  uint64_t size;
  uint32_t n_opens;
  bool removed;
};

/* This is placed before the returned address of a mapping because
 * sync and unmap don't receive the offset. This is 16 bytes to keep
 * the returned address aligned. */
typedef union {
  uint64_t offset;
  uint8_t padding[16];
} grn_io_memory_map_header;

/* This is the user data of an in-memory IO backend. */
typedef struct {
  grn_critical_section lock;
  grn_io_memory_file *files;
} grn_io_memory_storage;

static grn_io_memory_file *
grn_io_memory_find(grn_io_memory_storage *storage, const char *path)
{
  grn_io_memory_file *file;
  for (file = storage->files; file; file = file->next) {
    if (strcmp(file->path, path) == 0) {
      return file;
    }
  }
  return NULL;
}

static void
grn_io_memory_file_free(grn_io_memory_file *file)
{
  uint64_t i;
  for (i = 0; i < file->n_chunks; i++) {
    free(file->chunks[i]);
  }
  free(file->chunks);
  free(file->path);
  free(file);
}

/* Removes the file from the file list. The file is freed when it's
 * closed if it's opened. */
static void
grn_io_memory_unlink(grn_io_memory_storage *storage, grn_io_memory_file *file)
{
  grn_io_memory_file **previous = &(storage->files);
  while (*previous != file) {
    previous = &((*previous)->next);
  }
  *previous = file->next;
  file->next = NULL;
  if (file->n_opens == 0) {
    grn_io_memory_file_free(file);
  } else {
    file->removed = true;
  }
}

static bool
grn_io_memory_reserve(grn_io_memory_file *file, uint64_t size)
{
  uint64_t n_chunks =
    (size + GRN_IO_MEMORY_CHUNK_SIZE - 1) / GRN_IO_MEMORY_CHUNK_SIZE;
  if (n_chunks > file->n_chunks) {
    uint8_t **chunks = realloc(file->chunks, sizeof(uint8_t *) * n_chunks);
    if (!chunks) {
      return false;
    }
    memset(chunks + file->n_chunks,
           0,
           sizeof(uint8_t *) * (n_chunks - file->n_chunks));
    file->chunks = chunks;
    file->n_chunks = n_chunks;
  }
  if (size > file->size) {
    file->size = size;
  }
  return true;
}

static bool
grn_io_memory_write_range(grn_io_memory_file *file,
                          const void *buffer,
                          size_t size,
                          uint64_t offset)
{
  if (!grn_io_memory_reserve(file, offset + size)) {
    return false;
  }
  const uint8_t *source = buffer;
  while (size > 0) {
    uint64_t nth_chunk = offset / GRN_IO_MEMORY_CHUNK_SIZE;
    uint64_t chunk_offset = offset % GRN_IO_MEMORY_CHUNK_SIZE;
    size_t chunk_size = (size_t)(GRN_IO_MEMORY_CHUNK_SIZE - chunk_offset);
    if (chunk_size > size) {
      chunk_size = size;
    }
    if (!file->chunks[nth_chunk]) {
      file->chunks[nth_chunk] = calloc(1, GRN_IO_MEMORY_CHUNK_SIZE);
      if (!file->chunks[nth_chunk]) {
        return false;
      }
    }
    grn_memcpy(file->chunks[nth_chunk] + chunk_offset, source, chunk_size);
    source += chunk_size;
    offset += chunk_size;
    size -= chunk_size;
  }
  return true;
}

/* The caller must check the range. */
static void
grn_io_memory_read_range(grn_io_memory_file *file,
                         void *buffer,
                         size_t size,
                         uint64_t offset)
{
  uint8_t *destination = buffer;
  while (size > 0) {
    uint64_t nth_chunk = offset / GRN_IO_MEMORY_CHUNK_SIZE;
    uint64_t chunk_offset = offset % GRN_IO_MEMORY_CHUNK_SIZE;
    size_t chunk_size = (size_t)(GRN_IO_MEMORY_CHUNK_SIZE - chunk_offset);
    if (chunk_size > size) {
      chunk_size = size;
    }
    if (nth_chunk < file->n_chunks && file->chunks[nth_chunk]) {
      grn_memcpy(destination,
                 file->chunks[nth_chunk] + chunk_offset,
                 chunk_size);
    } else {
      memset(destination, 0, chunk_size);
    }
    destination += chunk_size;
    offset += chunk_size;
    size -= chunk_size;
  }
}

static grn_rc
grn_io_memory_open(grn_ctx *ctx,
                   const char *path,
                   grn_io_backend_open_flags flags,
                   void **file,
                   void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  grn_rc rc = GRN_SUCCESS;
  CRITICAL_SECTION_ENTER(storage->lock);
  grn_io_memory_file *memory_file = grn_io_memory_find(storage, path);
  if (memory_file) {
    if ((flags & GRN_IO_BACKEND_OPEN_FLAG_CREATE) &&
        (flags & GRN_IO_BACKEND_OPEN_FLAG_EXCLUSIVE)) {
      ERR(GRN_FILE_EXISTS, "[io][memory][open] already exists: <%s>", path);
      rc = ctx->rc;
      goto exit;
    }
  } else {
    if (!(flags & GRN_IO_BACKEND_OPEN_FLAG_CREATE)) {
      ERR(GRN_NO_SUCH_FILE_OR_DIRECTORY,
          "[io][memory][open] doesn't exist: <%s>",
          path);
      rc = ctx->rc;
      goto exit;
    }
    memory_file = calloc(1, sizeof(grn_io_memory_file));
    if (memory_file) {
      memory_file->path = grn_strdup_raw(path);
    }
    if (!memory_file || !memory_file->path) {
      free(memory_file);
      ERR(GRN_NO_MEMORY_AVAILABLE,
          "[io][memory][open] failed to allocate: <%s>",
          path);
      rc = ctx->rc;
      goto exit;
    }
    memory_file->next = storage->files;
    storage->files = memory_file;
  }
  memory_file->n_opens++;
  *file = memory_file;
exit:
  CRITICAL_SECTION_LEAVE(storage->lock);
  return rc;
}

static grn_rc
grn_io_memory_close(grn_ctx *ctx, void *file, void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  grn_io_memory_file *memory_file = file;
  CRITICAL_SECTION_ENTER(storage->lock);
  memory_file->n_opens--;
  if (memory_file->removed && memory_file->n_opens == 0) {
    grn_io_memory_file_free(memory_file);
  }
  CRITICAL_SECTION_LEAVE(storage->lock);
  return GRN_SUCCESS;
}

static grn_rc
grn_io_memory_read(grn_ctx *ctx,
                   void *file,
                   void *buffer,
                   size_t size,
                   uint64_t offset,
                   void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  grn_io_memory_file *memory_file = file;
  grn_rc rc = GRN_SUCCESS;
  CRITICAL_SECTION_ENTER(storage->lock);
  if (offset + size > memory_file->size) {
    ERR(GRN_INPUT_OUTPUT_ERROR,
        "[io][memory][read] out of range: <%s>: "
        "<%" GRN_FMT_INT64U "+%" GRN_FMT_SIZE ">/<%" GRN_FMT_INT64U ">",
        memory_file->path,
        offset,
        size,
        memory_file->size);
    rc = ctx->rc;
  } else {
    grn_io_memory_read_range(memory_file, buffer, size, offset);
  }
  CRITICAL_SECTION_LEAVE(storage->lock);
  return rc;
}

static grn_rc
grn_io_memory_write(grn_ctx *ctx,
                    void *file,
                    const void *buffer,
                    size_t size,
                    uint64_t offset,
                    void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  grn_io_memory_file *memory_file = file;
  grn_rc rc = GRN_SUCCESS;
  CRITICAL_SECTION_ENTER(storage->lock);
  if (!grn_io_memory_write_range(memory_file, buffer, size, offset)) {
    ERR(GRN_NO_MEMORY_AVAILABLE,
        "[io][memory][write] failed to allocate: <%s>",
        memory_file->path);
    rc = ctx->rc;
  }
  CRITICAL_SECTION_LEAVE(storage->lock);
  return rc;
}

static grn_rc
grn_io_memory_get_size(grn_ctx *ctx,
                       void *file,
                       uint64_t *size,
                       void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  grn_io_memory_file *memory_file = file;
  CRITICAL_SECTION_ENTER(storage->lock);
  *size = memory_file->size;
  CRITICAL_SECTION_LEAVE(storage->lock);
  return GRN_SUCCESS;
}

static void *
grn_io_memory_map(
  grn_ctx *ctx, void *file, uint64_t offset, size_t length, void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  grn_io_memory_file *memory_file = file;
  void *address = NULL;
  CRITICAL_SECTION_ENTER(storage->lock);
  grn_io_memory_map_header *header =
    malloc(sizeof(grn_io_memory_map_header) + length);
  if (!header || !grn_io_memory_reserve(memory_file, offset + length)) {
    free(header);
    ERR(GRN_NO_MEMORY_AVAILABLE,
        "[io][memory][map] failed to allocate: <%s>: "
        "<%" GRN_FMT_INT64U "+%" GRN_FMT_SIZE ">",
        memory_file->path,
        offset,
        length);
    goto exit;
  }
  header->offset = offset;
  address = header + 1;
  grn_io_memory_read_range(memory_file, address, length, offset);
exit:
  CRITICAL_SECTION_LEAVE(storage->lock);
  return address;
}

static void
grn_io_memory_unmap(
  grn_ctx *ctx, void *file, void *start, size_t length, void *user_data)
{
  free(((grn_io_memory_map_header *)start) - 1);
}

static grn_rc
grn_io_memory_sync(
  grn_ctx *ctx, void *file, void *start, size_t length, void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  grn_io_memory_file *memory_file = file;
  grn_io_memory_map_header *header = ((grn_io_memory_map_header *)start) - 1;
  grn_rc rc = GRN_SUCCESS;
  CRITICAL_SECTION_ENTER(storage->lock);
  if (!grn_io_memory_write_range(memory_file, start, length, header->offset)) {
    ERR(GRN_NO_MEMORY_AVAILABLE,
        "[io][memory][sync] failed to allocate: <%s>",
        memory_file->path);
    rc = ctx->rc;
  }
  CRITICAL_SECTION_LEAVE(storage->lock);
  return rc;
}

/* This writes the lock to the file like the mmap() emulation. So a
 * lock is kept in the file even when the mapping isn't written back
 * yet. */
static grn_rc
grn_io_memory_sync_lock(grn_ctx *ctx,
                        void *file,
                        const void *lock,
                        size_t size,
                        uint64_t offset,
                        void *user_data)
{
  return grn_io_memory_write(ctx, file, lock, size, offset, user_data);
}

static bool
grn_io_memory_path_exist(grn_ctx *ctx, const char *path, void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  CRITICAL_SECTION_ENTER(storage->lock);
  bool exist = (grn_io_memory_find(storage, path) != NULL);
  CRITICAL_SECTION_LEAVE(storage->lock);
  return exist;
}

static grn_rc
grn_io_memory_path_get_size(grn_ctx *ctx,
                            const char *path,
                            uint64_t *size,
                            void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  grn_rc rc = GRN_SUCCESS;
  CRITICAL_SECTION_ENTER(storage->lock);
  grn_io_memory_file *memory_file = grn_io_memory_find(storage, path);
  if (memory_file) {
    *size = memory_file->size;
  } else {
    ERR(GRN_NO_SUCH_FILE_OR_DIRECTORY,
        "[io][memory][path][get-size] doesn't exist: <%s>",
        path);
    rc = ctx->rc;
  }
  CRITICAL_SECTION_LEAVE(storage->lock);
  return rc;
}

static grn_rc
grn_io_memory_path_try_remove(grn_ctx *ctx, const char *path, void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  grn_rc rc = GRN_SUCCESS;
  CRITICAL_SECTION_ENTER(storage->lock);
  grn_io_memory_file *memory_file = grn_io_memory_find(storage, path);
  if (memory_file) {
    grn_io_memory_unlink(storage, memory_file);
  } else {
    rc = GRN_NO_SUCH_FILE_OR_DIRECTORY;
  }
  CRITICAL_SECTION_LEAVE(storage->lock);
  return rc;
}

static grn_rc
grn_io_memory_path_rename(grn_ctx *ctx,
                          const char *old_path,
                          const char *new_path,
                          void *user_data)
{
  grn_io_memory_storage *storage = user_data;
  grn_rc rc = GRN_SUCCESS;
  CRITICAL_SECTION_ENTER(storage->lock);
  grn_io_memory_file *memory_file = grn_io_memory_find(storage, old_path);
  if (!memory_file) {
    ERR(GRN_NO_SUCH_FILE_OR_DIRECTORY,
        "[io][memory][path][rename] doesn't exist: <%s> -> <%s>",
        old_path,
        new_path);
    rc = ctx->rc;
    goto exit;
  }
  char *path = grn_strdup_raw(new_path);
  if (!path) {
    ERR(GRN_NO_MEMORY_AVAILABLE,
        "[io][memory][path][rename] failed to allocate: <%s> -> <%s>",
        old_path,
        new_path);
    rc = ctx->rc;
    goto exit;
  }
  grn_io_memory_file *existing_file = grn_io_memory_find(storage, new_path);
  if (existing_file && existing_file != memory_file) {
    grn_io_memory_unlink(storage, existing_file);
  }
  free(memory_file->path);
  memory_file->path = path;
exit:
  CRITICAL_SECTION_LEAVE(storage->lock);
  return rc;
}

/* All files are always in memory. So this does nothing. */
static grn_rc
grn_io_memory_path_warm(grn_ctx *ctx, const char *path, void *user_data)
{
  return GRN_SUCCESS;
}

grn_io_backend *
grn_io_memory_backend_open(grn_ctx *ctx)
{
  grn_io_memory_storage *storage = calloc(1, sizeof(grn_io_memory_storage));
  if (!storage) {
    ERR(GRN_NO_MEMORY_AVAILABLE,
        "[io][memory][backend][open] failed to allocate storage");
    return NULL;
  }
  grn_io_backend *backend = grn_io_backend_open(ctx, storage);
  if (!backend) {
    free(storage);
    return NULL;
  }
  CRITICAL_SECTION_INIT(storage->lock);
  grn_io_backend_set_open_func(ctx, backend, grn_io_memory_open);
  grn_io_backend_set_close_func(ctx, backend, grn_io_memory_close);
  grn_io_backend_set_read_func(ctx, backend, grn_io_memory_read);
  grn_io_backend_set_write_func(ctx, backend, grn_io_memory_write);
  grn_io_backend_set_get_size_func(ctx, backend, grn_io_memory_get_size);
  grn_io_backend_set_map_func(ctx, backend, grn_io_memory_map);
  grn_io_backend_set_unmap_func(ctx, backend, grn_io_memory_unmap);
  grn_io_backend_set_sync_func(ctx, backend, grn_io_memory_sync);
  grn_io_backend_set_sync_lock_func(ctx, backend, grn_io_memory_sync_lock);
  grn_io_backend_set_path_exist_func(ctx, backend, grn_io_memory_path_exist);
  grn_io_backend_set_path_get_size_func(ctx,
                                        backend,
                                        grn_io_memory_path_get_size);
  grn_io_backend_set_path_try_remove_func(ctx,
                                          backend,
                                          grn_io_memory_path_try_remove);
  grn_io_backend_set_path_rename_func(ctx, backend, grn_io_memory_path_rename);
  grn_io_backend_set_path_warm_func(ctx, backend, grn_io_memory_path_warm);
  grn_io_backend_set_write_back_on_sync(ctx, backend, true);
  return backend;
}

/* All databases that use backend must be closed before this. */
grn_rc
grn_io_memory_backend_close(grn_ctx *ctx, grn_io_backend *backend)
{
  if (!backend) {
    return GRN_SUCCESS;
  }
  grn_io_memory_storage *storage = grn_io_backend_get_user_data(ctx, backend);
  grn_rc rc = grn_io_backend_close(ctx, backend);
  while (storage->files) {
    grn_io_memory_file *memory_file = storage->files;
    storage->files = memory_file->next;
    grn_io_memory_file_free(memory_file);
  }
  CRITICAL_SECTION_FIN(storage->lock);
  free(storage);
  return rc;
}
