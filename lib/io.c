/*
  Copyright (C) 2009-2018  Brazil
  Copyright (C) 2018-2025  Sutou Kouhei <kou@clear-code.com>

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

#include "grn.h"

#include <stdlib.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>

#include "grn_ctx.h"
#include "grn_io.h"
#include "grn_plugin.h"
#include "grn_hash.h"
#include "grn_ctx_impl.h"
#include "grn_mmap_emulation.h"
#include "grn_util.h"

#ifdef _WIN32
#  include <io.h>
#  include <share.h>
#endif /* _WIN32 */

#define GRN_IO_IDSTR           "GROONGA:IO:00001"
#define GRN_IO_IDSTR_LEN       (sizeof(GRN_IO_IDSTR) - 1)

#define GRN_IO_VERSION_DEFAULT 1

#define GRN_IO_FILE_SIZE_V1    1073741824UL

#ifdef _WIN32
#  define GRN_IO_FILE_SIZE_V0 134217728L
#else /* _WIN32 */
#  define GRN_IO_FILE_SIZE_V0 GRN_IO_FILE_SIZE_V1
#endif /* _WIN32 */

#ifndef _WIN32
#  ifdef HAVE_FUTIMENS
#    define grn_futimens(fd, time_values, time_specs)                          \
      futimens((fd), (time_specs))
#    define grn_futimens_name "futimens"
#  elif defined(HAVE_FUTIMES) /* HAVE_FUTIMENS */
#    define grn_futimens(fd, time_values, time_specs)                          \
      futimes((fd), (time_values))
#    define grn_futimens_name "futimes"
#  else /* HAVE_FUTIMENS */
#    error Support for either the futimens() or futimens() function is required
#  endif /* HAVE_FUTIMENS */
#endif   /* _WIN32 */

typedef struct _grn_io_fileinfo {
  char *path;
  /* The IO backend that opens this file. NULL means the local file
   * system. */
  grn_io_backend *backend;
  /* The file opened by backend. */
  void *backend_file;
#ifdef _WIN32
  HANDLE fh;
  /* The file mapping object for the version 0 format. */
  HANDLE fmo;
  grn_critical_section cs;
#else  /* _WIN32 */
  int fd;
  dev_t dev;
  ino_t inode;
#endif /* _WIN32 */
} fileinfo;

#define IO_HEADER_SIZE 64

static uint32_t grn_io_version_default = GRN_IO_VERSION_DEFAULT;

/* File operations for grn_io. A table combines some implementations.
 * For example, grn_io_file_operations_mmap uses the "posix"
 * implementation for fd-based operations and the "mmap"
 * implementation for mapping.
 *
 * Path operations are in a separate table because they don't depend
 * on how files are opened and mapped.
 *
 * An implementation function is named as
 * grn_io_file_${FIELD}_${IMPLEMENTATION} for a file operations field
 * and grn_io_path_${FIELD}_${IMPLEMENTATION} for a path operations
 * field. For example, grn_io_file_open_posix() is the "open" field of
 * the "posix" implementation and grn_io_path_exist_local() is the
 * "exist" field of the "local" implementation.
 *
 * A wrapper that calls a field of the current table is named as
 * grn_io_file_${FIELD} or grn_io_path_${FIELD}. A file operations
 * wrapper gets the table by grn_io_file_get_operations() with the
 * file. GRN_IO_FILE_MAP() is a macro because it passes the caller
 * location. Wrappers for optional fields such as discard, sync_file
 * and sync_lock check whether they're available.
 *
 * Implementations:
 *
 * * windows: Windows API
 * * posix: fd-based operations
 * * mmap: mmap()-based mapping
 * * emulation: mmap() emulation by pread()/pwrite()
 * * local: Path operations for the local file system */
typedef struct {
  void (*init)(fileinfo *fis, uint32_t n_fis);
  grn_rc (*open)(grn_ctx *ctx, fileinfo *fi, const char *path, int flags);
  bool (*is_opened)(fileinfo *fi);
  grn_rc (*close)(grn_ctx *ctx, fileinfo *fi);
  grn_rc (*read)(
    grn_ctx *ctx, fileinfo *fi, void *buf, size_t count, off_t offset);
  grn_rc (*write)(
    grn_ctx *ctx, fileinfo *fi, void *buf, size_t count, off_t offset);
  grn_rc (*get_size)(grn_ctx *ctx, fileinfo *fi, uint64_t *size);
  /* fi is NULL for an anonymous mapping. */
  void *(*map)(grn_ctx *ctx,
               grn_io *io,
               fileinfo *fi,
               int64_t offset,
               size_t length,
               const char *file,
               int line,
               const char *func);
  int (*unmap)(
    grn_ctx *ctx, grn_io *io, fileinfo *fi, void *start, size_t length);
  /* Discards the mapping without writing back. This is for the case
   * that unmap() failed and there is no chance to retry. This is
   * optional. */
  void (*discard)(grn_ctx *ctx, fileinfo *fi, void *start, size_t length);
  int (*sync)(grn_ctx *ctx, fileinfo *fi, void *start, size_t length);
  /* Writes back all changes in the file to the storage. This is
   * optional.
   *
   * If write_back_on_sync is false, grn_io_flush() uses this instead
   * of sync() for each mapping. Changes in mappings are already in
   * the file. For example, they are in the page cache with mmap().
   *
   * If write_back_on_sync is true, grn_io_flush() uses this after
   * sync() for each mapping. sync() writes back changes in mappings
   * to the file and this writes them to the storage. */
  int (*sync_file)(grn_ctx *ctx, fileinfo *fi);
  /* Writes back the lock in the header. This is needed when
   * write_back_on_sync is true. Reports an error to ctx and returns
   * it on error. This is optional. */
  grn_rc (*sync_lock)(grn_ctx *ctx, grn_io *io);
  /* Whether changes in a mapping are kept in memory until sync() or
   * unmap() write them back to the file. If this is true:
   *
   * * grn_io_flush() calls sync() for a mapping that is referenced by
   *   someone too.
   * * grn_io_flush() calls sync() for each mapping before
   *   sync_file(). */
  bool write_back_on_sync;
} grn_io_file_operations;

static const grn_io_file_operations *
grn_io_get_file_operations(void);
static void
grn_io_file_operations_init_from_env(void);

/* Operations for a path. They don't need an opened file. All of them
 * except exist() and try_remove() report an error with the given tag
 * by themselves on error.
 *
 * data is for the implementation. The local implementation doesn't
 * use it. So it's NULL for the local implementation. The IO backend
 * implementation uses grn_io_backend * as data. */
typedef struct {
  bool (*exist)(grn_ctx *ctx, const char *path, void *data);
  grn_rc (*get_size)(grn_ctx *ctx,
                     const char *path,
                     uint64_t *size,
                     const char *tag,
                     void *data);
  grn_rc (*remove)(grn_ctx *ctx, const char *path, const char *tag, void *data);
  /* This is the same as remove() but this doesn't report an error.
   * This just returns grn_rc. This is for callers that just want to
   * log a failure. */
  grn_rc (*try_remove)(grn_ctx *ctx, const char *path, void *data);
  grn_rc (*rename)(grn_ctx *ctx,
                   const char *old_path,
                   const char *new_path,
                   const char *tag,
                   void *data);
  /* Loads the content of the file into memory such as the page
   * cache. */
  grn_rc (*warm)(grn_ctx *ctx, const char *path, const char *tag, void *data);
} grn_io_path_operations;

/* Returns the path operations for backend. NULL backend means the
 * local file system. */
static const grn_io_path_operations *
grn_io_get_path_operations(grn_io_backend *backend);

/* The file operations for an IO backend. Its functions use
 * fi->backend. */
static const grn_io_file_operations grn_io_file_operations_backend;
static bool
grn_io_backend_write_back_on_sync(grn_io_backend *backend);
static bool
grn_io_backend_have_sync_file(grn_io_backend *backend);

/* Returns the file operations for the file. A file opened by an IO
 * backend uses the IO backend. Others use the local file operations.
 * fi is NULL for an anonymous mapping and for a temporary io. */
static inline const grn_io_file_operations *
grn_io_file_get_operations(fileinfo *fi)
{
  if (fi && fi->backend) {
    return &grn_io_file_operations_backend;
  } else {
    return grn_io_get_file_operations();
  }
}

/* Returns the IO backend used by io. NULL means the local file
 * system. All files of an io use the same IO backend. */
static inline grn_io_backend *
grn_io_get_backend(grn_io *io)
{
  if (!io || !io->fis) {
    return NULL;
  }
  return io->fis[0].backend;
}

bool
grn_io_is_backend_used(grn_io *io)
{
  return grn_io_get_backend(io) != NULL;
}

/* backend is the IO backend that opens the files. NULL means the
 * local file system. All files of an io use the same IO backend.
 *
 * This doesn't use grn_io_file_get_operations() because fis aren't
 * initialized yet. */
static inline void
grn_io_file_init(fileinfo *fis, uint32_t n_fis, grn_io_backend *backend)
{
  grn_io_get_file_operations()->init(fis, n_fis);
  for (; n_fis--; fis++) {
    fis->backend = backend;
    fis->backend_file = NULL;
  }
}

static inline grn_rc
grn_io_file_open(grn_ctx *ctx, fileinfo *fi, const char *path, int flags)
{
  return grn_io_file_get_operations(fi)->open(ctx, fi, path, flags);
}

static inline bool
grn_io_file_is_opened(fileinfo *fi)
{
  return grn_io_file_get_operations(fi)->is_opened(fi);
}

static inline grn_rc
grn_io_file_close(grn_ctx *ctx, fileinfo *fi)
{
  return grn_io_file_get_operations(fi)->close(ctx, fi);
}

static inline grn_rc
grn_io_file_read(
  grn_ctx *ctx, fileinfo *fi, void *buf, size_t count, off_t offset)
{
  return grn_io_file_get_operations(fi)->read(ctx, fi, buf, count, offset);
}

static inline grn_rc
grn_io_file_write(
  grn_ctx *ctx, fileinfo *fi, void *buf, size_t count, off_t offset)
{
  return grn_io_file_get_operations(fi)->write(ctx, fi, buf, count, offset);
}

static inline grn_rc
grn_io_file_get_size(grn_ctx *ctx, fileinfo *fi, uint64_t *size)
{
  return grn_io_file_get_operations(fi)->get_size(ctx, fi, size);
}

/* Public grn_io_path_*() functions resolve the IO backend by
 * grn_ctx_resolve_io_backend(). Functions for files of an io use the
 * IO backend of the io instead because files of an io must use the
 * same IO backend even when the IO backend of ctx is changed later. */
bool
grn_io_path_exist(grn_ctx *ctx, const char *path)
{
  grn_io_backend *backend = grn_ctx_resolve_io_backend(ctx);
  return grn_io_get_path_operations(backend)->exist(ctx, path, backend);
}

grn_rc
grn_io_path_get_size(grn_ctx *ctx,
                     const char *path,
                     uint64_t *size,
                     const char *tag)
{
  grn_io_backend *backend = grn_ctx_resolve_io_backend(ctx);
  return grn_io_get_path_operations(backend)->get_size(ctx,
                                                       path,
                                                       size,
                                                       tag,
                                                       backend);
}

grn_rc
grn_io_path_remove(grn_ctx *ctx, const char *path, const char *tag)
{
  grn_io_backend *backend = grn_ctx_resolve_io_backend(ctx);
  return grn_io_get_path_operations(backend)->remove(ctx, path, tag, backend);
}

grn_rc
grn_io_path_try_remove(grn_ctx *ctx, const char *path)
{
  grn_io_backend *backend = grn_ctx_resolve_io_backend(ctx);
  return grn_io_get_path_operations(backend)->try_remove(ctx, path, backend);
}

static inline grn_rc
grn_io_path_rename(grn_ctx *ctx,
                   const char *old_path,
                   const char *new_path,
                   const char *tag)
{
  grn_io_backend *backend = grn_ctx_resolve_io_backend(ctx);
  return grn_io_get_path_operations(backend)->rename(ctx,
                                                     old_path,
                                                     new_path,
                                                     tag,
                                                     backend);
}

grn_rc
grn_io_path_create(grn_ctx *ctx, const char *path, const char *tag)
{
  fileinfo fi;
  grn_io_file_init(&fi, 1, grn_ctx_resolve_io_backend(ctx));
  grn_rc rc = grn_io_file_open(ctx, &fi, path, O_RDWR | O_CREAT);
  if (rc != GRN_SUCCESS) {
    char errbuf[GRN_CTX_MSGSIZE];
    grn_strcpy(errbuf, GRN_CTX_MSGSIZE, ctx->errbuf);
    ERR(rc, "%s failed to create path: <%s>: %s", tag, path, errbuf);
    return ctx->rc;
  }
  return grn_io_file_close(ctx, &fi);
}

#define GRN_IO_FILE_MAP(ctx, io, fi, offset, length)                           \
  (grn_io_file_get_operations(fi)->map((ctx),                                  \
                                       (io),                                   \
                                       (fi),                                   \
                                       (offset),                               \
                                       (length),                               \
                                       __FILE__,                               \
                                       __LINE__,                               \
                                       __FUNCTION__))
static inline int
grn_io_file_unmap(
  grn_ctx *ctx, grn_io *io, fileinfo *fi, void *start, size_t length)
{
  return grn_io_file_get_operations(fi)->unmap(ctx, io, fi, start, length);
}

static inline int
grn_io_file_sync(grn_ctx *ctx, fileinfo *fi, void *start, size_t length)
{
  return grn_io_file_get_operations(fi)->sync(ctx, fi, start, length);
}

static inline void
grn_io_file_discard(grn_ctx *ctx, fileinfo *fi, void *start, size_t length)
{
  const grn_io_file_operations *operations = grn_io_file_get_operations(fi);
  if (operations->discard) {
    operations->discard(ctx, fi, start, length);
  }
}

/* See write_back_on_sync in grn_io_file_operations. */
static inline bool
grn_io_file_write_back_on_sync(fileinfo *fi)
{
  if (fi && fi->backend) {
    return grn_io_backend_write_back_on_sync(fi->backend);
  } else {
    return grn_io_file_get_operations(fi)->write_back_on_sync;
  }
}

static inline bool
grn_io_file_have_sync_file(fileinfo *fi)
{
  if (fi && fi->backend) {
    return grn_io_backend_have_sync_file(fi->backend);
  } else {
    return grn_io_file_get_operations(fi)->sync_file != NULL;
  }
}

/* Returns -1 on error. */
static inline int
grn_io_file_sync_file(grn_ctx *ctx, fileinfo *fi)
{
  const grn_io_file_operations *operations = grn_io_file_get_operations(fi);
  if (!operations->sync_file) {
    return 0;
  }
  return operations->sync_file(ctx, fi);
}

static inline grn_rc
grn_io_file_sync_lock(grn_ctx *ctx, grn_io *io)
{
  const grn_io_file_operations *operations =
    grn_io_file_get_operations(io->fis);
  if (!operations->sync_lock) {
    return GRN_SUCCESS;
  }
  return operations->sync_lock(ctx, io);
}

void
grn_io_init_from_env(void)
{
  {
    char version_env[GRN_ENV_BUFFER_SIZE];

    grn_getenv("GRN_IO_VERSION", version_env, GRN_ENV_BUFFER_SIZE);
    if (version_env[0]) {
      grn_io_version_default = (uint32_t)atoi(version_env);
    }
  }

  grn_io_file_operations_init_from_env();
}

static inline uint32_t
grn_io_compute_base(uint32_t header_size)
{
  uint32_t total_header_size;
  total_header_size = IO_HEADER_SIZE + header_size;
  return (total_header_size + (uint32_t)grn_pagesize - 1) &
         (uint32_t)(~(grn_pagesize - 1));
}

static inline uint32_t
grn_io_compute_base_segment(uint32_t base, uint32_t segment_size)
{
  return (base + segment_size - 1) / segment_size;
}

static uint32_t
grn_io_compute_max_n_files(uint32_t segment_size,
                           uint32_t max_segment,
                           unsigned int base_segument,
                           uint32_t file_size)
{
  uint64_t last_segment_end;
  last_segment_end = ((uint64_t)segment_size) * (max_segment + base_segument);
  return (uint32_t)((last_segment_end + file_size - 1) / file_size);
}

static inline uint32_t
grn_io_compute_file_size(uint32_t version)
{
  if (version == 0) {
    return GRN_IO_FILE_SIZE_V0;
  } else {
    return GRN_IO_FILE_SIZE_V1;
  }
}

static inline uint32_t
grn_io_max_segment(grn_io *io)
{
  if (io->header->segment_tail) {
    return io->header->segment_tail;
  } else {
    return io->header->max_segment;
  }
}

static uint32_t
grn_io_max_n_files(grn_io *io)
{
  uint32_t file_size = grn_io_compute_file_size(io->header->version);
  return grn_io_compute_max_n_files(io->header->segment_size,
                                    grn_io_max_segment(io),
                                    io->base_seg,
                                    file_size);
}

static inline uint32_t
grn_io_compute_nth_file_info(grn_io *io, uint32_t nth_segment)
{
  uint32_t segment_size;
  uint32_t file_size;
  uint32_t n_segments_per_file;
  uint32_t resolved_nth_segment;

  segment_size = io->header->segment_size;
  file_size = grn_io_compute_file_size(io->header->version);
  n_segments_per_file = file_size / segment_size;
  resolved_nth_segment = nth_segment + io->base_seg;
  return resolved_nth_segment / n_segments_per_file;
}

/* Returns the file info that has the given segment. Returns NULL for
 * a temporary grn_io because it doesn't have any file. */
static inline fileinfo *
grn_io_get_segment_file_info(grn_io *io, uint32_t segno)
{
  if (!io->fis) {
    return NULL;
  }
  return &(io->fis[grn_io_compute_nth_file_info(io, segno)]);
}

/* maps of a temporary grn_io may be large (e.g. 4MiB for the chunk of
 * an index) but only a few elements may be used. We use anonymous mmap
 * instead of GRN_CALLOC() for a large one. Anonymous mmap provides
 * zero-filled pages on demand.
 *
 * calloc() in glibc doesn't clear a large region allocated by mmap()
 * because it's already zero-filled. But glibc increases the threshold
 * for mmap() when such a region is freed. So the next calloc() may
 * allocate it from the heap and clear all of it by memset(). It's slow
 * for small temporary indexes that are created and truncated many
 * times. */
#define GRN_IO_TMP_MAPS_MMAP_THRESHOLD (64 * 1024)

static inline grn_io_mapinfo *
grn_io_tmp_maps_alloc(grn_ctx *ctx, uint32_t max_segment)
{
  size_t size = sizeof(grn_io_mapinfo) * max_segment;
  if (size < GRN_IO_TMP_MAPS_MMAP_THRESHOLD) {
    return GRN_CALLOC(size);
  } else {
    return (grn_io_mapinfo *)GRN_IO_FILE_MAP(ctx, NULL, NULL, 0, size);
  }
}

static inline void
grn_io_tmp_maps_free(grn_ctx *ctx, grn_io_mapinfo *maps, uint32_t max_segment)
{
  size_t size = sizeof(grn_io_mapinfo) * max_segment;
  if (size < GRN_IO_TMP_MAPS_MMAP_THRESHOLD) {
    GRN_FREE(maps);
  } else {
    grn_io_file_unmap(ctx, NULL, NULL, maps, size);
  }
}

static grn_io *
grn_io_create_tmp(grn_ctx *ctx,
                  uint32_t header_size,
                  uint32_t segment_size,
                  uint32_t max_segment,
                  grn_io_mode mode,
                  uint32_t flags)
{
  grn_io *io;
  uint32_t b;
  struct _grn_io_header *header;
  b = grn_io_compute_base(header_size);
  header = (struct _grn_io_header *)GRN_IO_FILE_MAP(ctx, NULL, NULL, 0, b);
  if (header) {
    header->version = grn_io_version_default;
    header->header_size = header_size;
    header->segment_size = segment_size;
    header->max_segment = max_segment;
    header->n_arrays = 0;
    header->flags = flags;
    header->lock = 0;
    grn_memcpy(header->idstr, GRN_IO_IDSTR, 16);
    if ((io = GRN_CALLOC(sizeof(grn_io)))) {
      grn_io_mapinfo *maps = grn_io_tmp_maps_alloc(ctx, max_segment);
      if (maps) {
        io->header = header;
        io->user_header = (((byte *)header) + IO_HEADER_SIZE);
        io->maps = maps;
        io->base = b;
        io->base_seg = 0;
        io->mode = mode;
        io->header->curr_size = b;
        io->fis = NULL;
        io->ainfo = NULL;
        io->max_map_seg = 0;
        io->nmaps = 0;
        io->count = 0;
        io->flags = GRN_IO_TEMPORARY;
        io->lock = &header->lock;
        io->path[0] = '\0';
        return io;
      }
      GRN_FREE(io);
    }
    grn_io_file_unmap(ctx, NULL, NULL, header, b);
  }
  return NULL;
}

static void
grn_io_register(grn_ctx *ctx, grn_io *io)
{
  if (io->fis && (io->flags & (GRN_IO_EXPIRE_GTICK | GRN_IO_EXPIRE_SEGMENT))) {
    bool succeeded = false;
    CRITICAL_SECTION_ENTER(grn_glock);
    if (grn_gctx.impl && grn_gctx.impl->ios &&
        grn_hash_add(&grn_gctx,
                     grn_gctx.impl->ios,
                     io->path,
                     (unsigned int)strlen(io->path),
                     (void **)&io,
                     NULL)) {
      succeeded = true;
    }
    CRITICAL_SECTION_LEAVE(grn_glock);
    if (!succeeded) {
      GRN_LOG(ctx, GRN_LOG_WARNING, "grn_io_register(%s) failed", io->path);
    }
  }
}

static void
grn_io_unregister(grn_ctx *ctx, grn_io *io)
{
  if (io->fis && (io->flags & (GRN_IO_EXPIRE_GTICK | GRN_IO_EXPIRE_SEGMENT))) {
    bool succeeded = false;
    CRITICAL_SECTION_ENTER(grn_glock);
    if (grn_gctx.impl && grn_gctx.impl->ios) {
      grn_hash_delete(&grn_gctx,
                      grn_gctx.impl->ios,
                      io->path,
                      (unsigned int)strlen(io->path),
                      NULL);
      succeeded = true;
    }
    CRITICAL_SECTION_LEAVE(grn_glock);
    if (!succeeded) {
      GRN_LOG(ctx, GRN_LOG_WARNING, "grn_io_unregister(%s) failed", io->path);
    }
  }
}

grn_io *
grn_io_create(grn_ctx *ctx,
              const char *path,
              uint32_t header_size,
              uint32_t segment_size,
              uint32_t max_segment,
              grn_io_mode mode,
              uint32_t flags)
{
  grn_io *io;
  fileinfo *fis;
  size_t path_length;
  uint32_t b, max_nfiles;
  uint32_t bs;
  struct _grn_io_header *header;
  uint32_t version = grn_io_version_default;
  uint32_t file_size;

  if (!path) {
    return grn_io_create_tmp(ctx,
                             header_size,
                             segment_size,
                             max_segment,
                             mode,
                             flags);
  }
  path_length = strlen(path);
  if (path_length == 0) {
    ERR(GRN_INVALID_ARGUMENT, "[io][create] path is missing");
    return NULL;
  }
  if (path_length > (PATH_MAX - 4)) {
    int truncate_length = 10;
    ERR(GRN_INVALID_ARGUMENT,
        "[io][create] path is too long: "
        "<%" GRN_FMT_SIZE ">(max: %" GRN_FMT_SIZE "): <%.*s...>",
        path_length,
        (size_t)(PATH_MAX - 4),
        truncate_length,
        path);
    return NULL;
  }
  grn_io_backend *backend = grn_ctx_resolve_io_backend(ctx);
  b = grn_io_compute_base(header_size);
  bs = grn_io_compute_base_segment(b, segment_size);
  file_size = grn_io_compute_file_size(version);
  max_nfiles =
    grn_io_compute_max_n_files(segment_size, max_segment, bs, file_size);
  if ((fis = GRN_MALLOCN(fileinfo, max_nfiles))) {
    grn_io_file_init(fis, max_nfiles, backend);
    if (!grn_io_file_open(ctx, fis, path, O_RDWR | O_CREAT | O_EXCL)) {
      header = (struct _grn_io_header *)GRN_IO_FILE_MAP(ctx, NULL, fis, 0, b);
      if (header) {
        header->version = version;
        header->header_size = header_size;
        header->segment_size = segment_size;
        header->max_segment = max_segment;
        header->n_arrays = 0;
        header->flags = flags;
        header->lock = 0;
        grn_memcpy(header->idstr, GRN_IO_IDSTR, 16);
        if (grn_io_file_sync(ctx, &(fis[0]), header, b) == 0 &&
            (io = GRN_CALLOC(sizeof(grn_io)))) {
          grn_io_mapinfo *maps = NULL;
          if ((maps = GRN_CALLOC(sizeof(grn_io_mapinfo) * max_segment))) {
            grn_strncpy(io->path, PATH_MAX, path, path_length + 1);
            io->header = header;
            io->user_header = (((byte *)header) + IO_HEADER_SIZE);
            io->maps = maps;
            io->base = b;
            io->base_seg = bs;
            io->mode = mode;
            io->header->curr_size = b;
            io->fis = fis;
            io->ainfo = NULL;
            io->max_map_seg = 0;
            io->nmaps = 0;
            io->count = 0;
            io->flags = flags;
            io->lock = &header->lock;
            grn_io_register(ctx, io);
            return io;
          }
          GRN_FREE(io);
        }
        grn_io_file_unmap(ctx, NULL, fis, header, b);
      }
      grn_io_file_close(ctx, fis);
      grn_rc rc = grn_io_path_remove(ctx, path, "[io][create][error]");
      if (rc == GRN_SUCCESS) {
        GRN_LOG(ctx,
                GRN_LOG_INFO,
                "[io][create][error] removed path: <%s>",
                path);
      }
    }
    GRN_FREE(fis);
  }
  return NULL;
}

static grn_rc
array_init_(
  grn_ctx *ctx, grn_io *io, uint32_t n_arrays, size_t hsize, size_t msize)
{
  uint32_t i;
  uint32_t ws;
  byte *hp, *mp;
  grn_io_array_spec *array_specs = (grn_io_array_spec *)io->user_header;
  hp = io->user_header;
  if (!(mp = GRN_CALLOC(msize))) {
    return GRN_NO_MEMORY_AVAILABLE;
  }
  io->ainfo = (grn_io_array_info *)mp;
  hp += sizeof(grn_io_array_spec) * n_arrays;
  mp += sizeof(grn_io_array_info) * n_arrays;
  for (ws = 0; (uint32_t)(1 << ws) < io->header->segment_size; ws++)
    ;
  for (i = 0; i < n_arrays; i++) {
    uint32_t we = ws - array_specs[i].w_of_element;
    io->ainfo[i].w_of_elm_in_a_segment = we;
    io->ainfo[i].elm_mask_in_a_segment = (1U << we) - 1U;
    io->ainfo[i].max_n_segments = array_specs[i].max_n_segments;
    io->ainfo[i].element_size = 1 << array_specs[i].w_of_element;
    io->ainfo[i].segments = (uint32_t *)hp;
    io->ainfo[i].addrs = (void **)mp;
    hp += sizeof(uint32_t) * array_specs[i].max_n_segments;
    mp += sizeof(void *) * array_specs[i].max_n_segments;
  }
  io->user_header += hsize;
  return GRN_SUCCESS;
}

static grn_rc
array_init(grn_ctx *ctx, grn_io *io, uint32_t n_arrays)
{
  if (n_arrays) {
    uint32_t i;
    grn_io_array_spec *array_specs = (grn_io_array_spec *)io->user_header;
    size_t hsize = sizeof(grn_io_array_spec) * n_arrays;
    size_t msize = sizeof(grn_io_array_info) * n_arrays;
    for (i = 0; i < n_arrays; i++) {
      hsize += sizeof(uint32_t) * array_specs[i].max_n_segments;
      msize += sizeof(void *) * array_specs[i].max_n_segments;
    }
    return array_init_(ctx, io, n_arrays, hsize, msize);
  }
  return GRN_SUCCESS;
}

grn_io *
grn_io_create_with_array(grn_ctx *ctx,
                         const char *path,
                         uint32_t header_size,
                         uint32_t segment_size,
                         grn_io_mode mode,
                         uint32_t n_arrays,
                         grn_io_array_spec *array_specs)
{
  if (n_arrays) {
    uint32_t i;
    grn_io *io;
    byte *hp;
    uint32_t nsegs = 0;
    size_t hsize = sizeof(grn_io_array_spec) * n_arrays;
    size_t msize = sizeof(grn_io_array_info) * n_arrays;
    for (i = 0; i < n_arrays; i++) {
      nsegs += array_specs[i].max_n_segments;
      hsize += sizeof(uint32_t) * array_specs[i].max_n_segments;
      msize += sizeof(void *) * array_specs[i].max_n_segments;
    }
    if ((io = grn_io_create(ctx,
                            path,
                            (uint32_t)(header_size + hsize),
                            segment_size,
                            nsegs,
                            mode,
                            GRN_IO_EXPIRE_GTICK))) {
      grn_rc rc;
      hp = io->user_header;
      grn_memcpy(hp, array_specs, sizeof(grn_io_array_spec) * n_arrays);
      io->header->n_arrays = n_arrays;
      io->header->segment_tail = 1;
      rc = array_init_(ctx, io, n_arrays, hsize, msize);
      if (rc == GRN_SUCCESS) {
        return io;
      }
      ERR(GRN_NO_MEMORY_AVAILABLE, "grn_io_create_with_array failed");
      grn_io_close(ctx, io);
    }
  }
  return NULL;
}

static inline uint32_t
segment_alloc(grn_ctx *ctx, grn_io *io)
{
  uint32_t n, s;
  grn_io_array_info *ai;
  if (io->header->segment_tail) {
    if (io->header->segment_tail > io->header->max_segment) {
      s = 0;
    } else {
      s = io->header->segment_tail++;
    }
  } else {
    char *used = GRN_CALLOC(io->header->max_segment + 1);
    if (!used) {
      return 0;
    }
    for (n = io->header->n_arrays, ai = io->ainfo; n; n--, ai++) {
      for (s = 0; s < ai->max_n_segments; s++) {
        used[ai->segments[s]] = 1;
      }
    }
    for (s = 1;; s++) {
      if (s > io->header->max_segment) {
        io->header->segment_tail = s;
        s = 0;
        break;
      }
      if (!used[s]) {
        io->header->segment_tail = s + 1;
        break;
      }
    }
    GRN_FREE(used);
  }
  return s;
}

void
grn_io_segment_alloc(grn_ctx *ctx,
                     grn_io *io,
                     grn_io_array_info *ai,
                     uint32_t lseg,
                     int *flags,
                     void **p)
{
  uint32_t *sp = &ai->segments[lseg];
  if (!*sp) {
    if ((*flags & GRN_TABLE_ADD)) {
      if ((*sp = segment_alloc(ctx, io))) {
        *flags |= GRN_TABLE_ADDED;
      }
    }
  }
  if (*sp) {
    uint32_t pseg = *sp - 1;
    *p = grn_io_seg_ref(ctx, io, pseg);
    if (*p) {
      grn_io_seg_unref(ctx, io, pseg);
    };
  }
}

static grn_rc
grn_io_read_header(grn_ctx *ctx,
                   fileinfo *fi,
                   const char *path,
                   struct _grn_io_header *header,
                   const char *tag)
{
  uint64_t size;
  grn_rc rc = grn_io_file_get_size(ctx, fi, &size);
  if (rc != GRN_SUCCESS) {
    ERR(rc, "%s failed to get file size: <%s>", tag, path);
    return ctx->rc;
  }
  if (size < sizeof(struct _grn_io_header)) {
    ERR(GRN_INCOMPATIBLE_FILE_FORMAT,
        "%s file size is too small: "
        "<%" GRN_FMT_INT64U ">(required: >= %" GRN_FMT_SIZE "): <%s>",
        tag,
        size,
        sizeof(struct _grn_io_header),
        path);
    return ctx->rc;
  }
  rc = grn_io_file_read(ctx, fi, header, sizeof(struct _grn_io_header), 0);
  if (rc != GRN_SUCCESS) {
    ERR(rc, "%s failed to read header data: <%s>", tag, path);
    return ctx->rc;
  }
  if (memcmp(header->idstr, GRN_IO_IDSTR, GRN_IO_IDSTR_LEN) != 0) {
    ERR(GRN_INCOMPATIBLE_FILE_FORMAT,
        "%s failed to open: format ID is different: <%s>: <%.*s>",
        tag,
        path,
        (int)GRN_IO_IDSTR_LEN,
        GRN_IO_IDSTR);
    return ctx->rc;
  }
  return GRN_SUCCESS;
}

uint32_t
grn_io_detect_type(grn_ctx *ctx, const char *path)
{
  const char *tag = "[io][detect-type]";
  /* We check this explicitly to report the same error on all
   * platforms. An error on open depends on file operations. */
  if (!grn_io_path_exist(ctx, path)) {
    ERR(GRN_NO_SUCH_FILE_OR_DIRECTORY,
        "%s path doesn't exist: <%s>",
        tag,
        path);
    return 0;
  }
  fileinfo fi;
  grn_io_file_init(&fi, 1, grn_ctx_resolve_io_backend(ctx));
  grn_rc rc = grn_io_file_open(ctx, &fi, path, O_RDONLY);
  if (rc != GRN_SUCCESS) {
    ERR(rc, "%s failed to open path: <%s>", tag, path);
    return 0;
  }
  struct _grn_io_header header;
  rc = grn_io_read_header(ctx, &fi, path, &header, tag);
  grn_io_file_close(ctx, &fi);
  if (rc != GRN_SUCCESS) {
    return 0;
  }
  return header.type;
}

grn_io *
grn_io_open(grn_ctx *ctx, const char *path, grn_io_mode mode)
{
  size_t max_path_len = PATH_MAX - 4;
  size_t path_length;
  fileinfo fi;
  uint32_t flags = 0;
  uint32_t b;
  uint32_t header_size = 0, segment_size = 0, max_segment = 0, bs;
  if (!path || !*path) {
    ERR(GRN_INVALID_ARGUMENT, "[io][open] path is missing");
    return NULL;
  }
  path_length = strlen(path);
  if (path_length > max_path_len) {
    int truncate_length = 10;
    ERR(GRN_INVALID_ARGUMENT,
        "[io][open] path is too long: "
        "<%" GRN_FMT_SIZE ">(max: %" GRN_FMT_SIZE "): <%.*s...>",
        path_length,
        max_path_len,
        truncate_length,
        path);
    return NULL;
  }
  /* We check this explicitly to report the same error on all
   * platforms. An error on open depends on file operations. */
  if (!grn_io_path_exist(ctx, path)) {
    ERR(GRN_NO_SUCH_FILE_OR_DIRECTORY,
        "[io][open] path doesn't exist: <%s>",
        path);
    return NULL;
  }
  grn_io_backend *backend = grn_ctx_resolve_io_backend(ctx);
  grn_io_file_init(&fi, 1, backend);
  grn_rc rc = grn_io_file_open(ctx, &fi, path, O_RDWR);
  if (rc != GRN_SUCCESS) {
    ERR(rc, "[io][open] failed to open fileinfo: <%s>", path);
    return NULL;
  }
  {
    struct _grn_io_header h;
    if (grn_io_read_header(ctx, &fi, path, &h, "[io][open]") != GRN_SUCCESS) {
      grn_io_file_close(ctx, &fi);
      return NULL;
    }
    header_size = h.header_size;
    segment_size = h.segment_size;
    max_segment = h.max_segment;
    flags = h.flags;
    if (segment_size == 0) {
      grn_io_file_close(ctx, &fi);
      ERR(GRN_INCOMPATIBLE_FILE_FORMAT,
          "[io][open] failed to open: segment size is 0: <%s>",
          path);
      return NULL;
    }
  }
  b = grn_io_compute_base(header_size);
  bs = grn_io_compute_base_segment(b, segment_size);

  struct _grn_io_header *header;
  header = GRN_IO_FILE_MAP(ctx, NULL, &fi, 0, b);
  if (!header) {
    grn_io_file_close(ctx, &fi);
    ERR(GRN_NO_MEMORY_AVAILABLE, "[io][open] failed to map: <%s>", path);
    return NULL;
  }

  uint32_t file_size = grn_io_compute_file_size(header->version);
  uint32_t max_nfiles =
    grn_io_compute_max_n_files(segment_size, max_segment, bs, file_size);
  fileinfo *fis = GRN_MALLOCN(fileinfo, max_nfiles);
  if (!fis) {
    grn_io_file_unmap(ctx, NULL, &fi, header, b);
    grn_io_file_close(ctx, &fi);
    ERR(GRN_NO_MEMORY_AVAILABLE,
        "[io][open] failed to allocate fileinfo: <%s>",
        path);
    return NULL;
  }

  grn_io_file_init(fis, max_nfiles, backend);
  grn_memcpy(fis, &fi, sizeof(fileinfo));
  grn_io *io = GRN_CALLOC(sizeof(grn_io));
  if (!io) {
    GRN_FREE(fis);
    grn_io_file_unmap(ctx, NULL, &fi, header, b);
    grn_io_file_close(ctx, &fi);
    ERR(GRN_NO_MEMORY_AVAILABLE,
        "[io][open] failed to allocate grn_io: <%s>",
        path);
    return NULL;
  }

  grn_io_mapinfo *maps = GRN_CALLOC(sizeof(grn_io_mapinfo) * max_segment);
  if (!maps) {
    GRN_FREE(io);
    GRN_FREE(fis);
    grn_io_file_unmap(ctx, NULL, &fi, header, b);
    grn_io_file_close(ctx, &fi);
    ERR(GRN_NO_MEMORY_AVAILABLE,
        "[io][open] failed to allocate grn_io_mapinfo: <%s>",
        path);
    return NULL;
  }

  grn_strncpy(io->path, PATH_MAX, path, path_length + 1);
  io->header = header;
  io->user_header = (((byte *)header) + IO_HEADER_SIZE);
  io->maps = maps;
  io->base = b;
  io->base_seg = bs;
  io->mode = mode;
  io->fis = fis;
  io->ainfo = NULL;
  io->max_map_seg = 0;
  io->nmaps = 0;
  io->count = 0;
  io->flags = header->flags;
  io->lock = &header->lock;
  rc = array_init(ctx, io, io->header->n_arrays);
  if (rc != GRN_SUCCESS) {
    GRN_FREE(io->maps);
    GRN_FREE(io);
    GRN_FREE(fis);
    grn_io_file_unmap(ctx, NULL, &fi, header, b);
    grn_io_file_close(ctx, &fi);
    ERR(rc, "[io][open] failed to initialize array: <%s>", path);
    return NULL;
  }

  grn_io_register(ctx, io);
  return io;
}

grn_rc
grn_io_close(grn_ctx *ctx, grn_io *io)
{
  /* This continues closing on failure to release resources. This
   * returns the first error. */
  grn_rc rc = GRN_SUCCESS;
  uint32_t max_nfiles;

  max_nfiles = grn_io_max_n_files(io);
  grn_io_unregister(ctx, io);
  if (io->ainfo) {
    GRN_FREE(io->ainfo);
  }
  if (io->maps) {
    uint32_t i;
    uint32_t max_segment;
    uint32_t segment_size;
    uint32_t n_maps;

    max_segment = grn_io_max_segment(io);
    segment_size = io->header->segment_size;
    /* We don't need to check segments after all mapped segments are
     * found. It's important for a temporary grn_io. maps of a
     * temporary grn_io may be anonymous mmap and we don't want to
     * touch pages that aren't used. */
    n_maps = io->nmaps;
    for (i = 0; i < max_segment && n_maps > 0; i++) {
      grn_io_mapinfo *mi;
      mi = &(io->maps[i]);
      if (mi->map) {
        /* if (atomic_read(mi->nref)) { return STILL_IN_USE ; } */
        fileinfo *fi = grn_io_get_segment_file_info(io, i);
        if (grn_io_file_unmap(ctx, io, fi, mi->map, segment_size) != 0) {
          if (rc == GRN_SUCCESS) {
            rc = ctx->rc == GRN_SUCCESS ? GRN_INPUT_OUTPUT_ERROR : ctx->rc;
          }
          grn_io_file_discard(ctx, fi, mi->map, segment_size);
        }
        n_maps--;
      }
    }
    if (io->flags & GRN_IO_TEMPORARY) {
      grn_io_tmp_maps_free(ctx, io->maps, io->header->max_segment);
    } else {
      GRN_FREE(io->maps);
    }
  }
  if (grn_io_file_unmap(ctx, io, io->fis, io->header, io->base) != 0) {
    if (rc == GRN_SUCCESS) {
      rc = ctx->rc == GRN_SUCCESS ? GRN_INPUT_OUTPUT_ERROR : ctx->rc;
    }
    grn_io_file_discard(ctx, io->fis, io->header, io->base);
  }
  if (io->fis) {
    uint32_t i;
    for (i = 0; i < max_nfiles; i++) {
      fileinfo *fi = &(io->fis[i]);
      grn_rc close_rc = grn_io_file_close(ctx, fi);
      if (rc == GRN_SUCCESS) {
        rc = close_rc;
      }
    }
    GRN_FREE(io->fis);
  }
  GRN_FREE(io);
  return rc;
}

uint32_t
grn_io_base_seg(grn_io *io)
{
  return io->base_seg;
}

const char *
grn_io_path(grn_io *io)
{
  return io->path;
}

void *
grn_io_header(grn_io *io)
{
  return io->user_header;
}

grn_rc
grn_io_set_type(grn_io *io, uint32_t type)
{
  if (!io || !io->header) {
    return GRN_INVALID_ARGUMENT;
  }
  io->header->type = type;
  return GRN_SUCCESS;
}

uint32_t
grn_io_get_type(grn_io *io)
{
  if (!io || !io->header) {
    return GRN_VOID;
  }
  return io->header->type;
}

static inline void
gen_pathname(const char *path, char *buffer, uint32_t fno)
{
  size_t len = strlen(path);
  grn_memcpy(buffer, path, len);
  if (fno) {
    buffer[len] = '.';
    grn_itoh(fno, buffer + len + 1, 3);
    buffer[len + 4] = '\0';
  } else {
    buffer[len] = '\0';
  }
}

static uint32_t
grn_io_n_files(grn_ctx *ctx, grn_io *io)
{
  unsigned long file_size;
  file_size = grn_io_compute_file_size(io->header->version);
  return (uint32_t)((io->header->curr_size + file_size - 1) / file_size);
}

grn_rc
grn_io_size(grn_ctx *ctx, grn_io *io, uint64_t *size)
{
  uint32_t fno;
  uint64_t tsize = 0;
  char buffer[PATH_MAX];
  uint32_t n_files;

  grn_io_backend *backend = grn_io_get_backend(io);
  const grn_io_path_operations *path_operations =
    grn_io_get_path_operations(backend);
  n_files = grn_io_n_files(ctx, io);
  for (fno = 0; fno < n_files; fno++) {
    uint64_t file_size;
    gen_pathname(io->path, buffer, fno);
    if (path_operations->get_size(ctx,
                                  buffer,
                                  &file_size,
                                  "[io][size]",
                                  backend) == GRN_SUCCESS) {
      tsize += file_size;
    }
  }
  *size = tsize;
  return GRN_SUCCESS;
}

grn_rc
grn_io_remove_raw(grn_ctx *ctx, const char *path)
{
  const char *tag = "[io][remove]";
  grn_rc rc = GRN_SUCCESS;
  uint32_t fno;
  char buffer[PATH_MAX];

  if (grn_io_path_remove(ctx, path, tag) != GRN_SUCCESS) {
    return ctx->rc;
  }
  GRN_LOG(ctx, GRN_LOG_INFO, "[io][remove] removed path: <%s>", path);

  for (fno = 1;; fno++) {
    gen_pathname(path, buffer, fno);
    if (!grn_io_path_exist(ctx, buffer)) {
      break;
    }
    if (grn_io_path_remove(ctx, buffer, tag) == GRN_SUCCESS) {
      GRN_LOG(ctx,
              GRN_LOG_INFO,
              "[io][remove] removed numbered path: <%d>: <%s>",
              fno,
              buffer);
    } else {
      rc = ctx->rc;
    }
  }
  return rc;
}

grn_rc
grn_io_remove(grn_ctx *ctx, const char *path)
{
  if (!grn_io_path_exist(ctx, path)) {
    ERR(GRN_NO_SUCH_FILE_OR_DIRECTORY,
        "[io][remove] path doesn't exist: <%s>",
        path);
    return ctx->rc;
  }

  return grn_io_remove_raw(ctx, path);
}

grn_rc
grn_io_remove_if_exist(grn_ctx *ctx, const char *path)
{
  if (grn_io_path_exist(ctx, path)) {
    return grn_io_remove_raw(ctx, path);
  }
  return GRN_SUCCESS;
}

grn_rc
grn_io_rename(grn_ctx *ctx, const char *old_name, const char *new_name)
{
  const char *tag = "[io][rename]";
  if (!grn_io_path_exist(ctx, old_name)) {
    ERR(GRN_NO_SUCH_FILE_OR_DIRECTORY,
        "%s path to be renamed doesn't exist: <%s>",
        tag,
        old_name);
    return ctx->rc;
  } else if (grn_io_path_rename(ctx, old_name, new_name, tag) != GRN_SUCCESS) {
    return ctx->rc;
  } else {
    grn_rc rc = GRN_SUCCESS;
    uint32_t fno;
    char old_buffer[PATH_MAX];
    char new_buffer[PATH_MAX];
    for (fno = 1;; fno++) {
      gen_pathname(old_name, old_buffer, fno);
      if (!grn_io_path_exist(ctx, old_buffer)) {
        break;
      }
      gen_pathname(new_name, new_buffer, fno);
      if (grn_io_path_rename(ctx, old_buffer, new_buffer, tag) != GRN_SUCCESS) {
        rc = ctx->rc;
      }
    }
    return rc;
  }
}

typedef struct {
  grn_io_ja_ehead head;
  char body[256];
} ja_element;

grn_rc
grn_io_read_ja(grn_io *io,
               grn_ctx *ctx,
               grn_io_ja_einfo *einfo,
               uint32_t epos,
               uint32_t key,
               uint32_t segment,
               uint32_t offset,
               void **value,
               uint32_t *value_len)
{
  size_t rest = 0;
  size_t size = *value_len + sizeof(grn_io_ja_ehead);
  uint32_t segment_size = io->header->segment_size;
  uint32_t file_size = grn_io_compute_file_size(io->header->version);
  uint32_t n_segments_per_file = file_size / segment_size;
  uint32_t bseg = segment + io->base_seg;
  uint32_t fno = bseg / n_segments_per_file;
  fileinfo *fi = &io->fis[fno];
  off_t base = fno ? 0 : (off_t)(io->base - segment_size * io->base_seg);
  off_t pos = segment_size * (bseg % n_segments_per_file) + offset + base;
  ja_element *v = GRN_CALLOC(size);
  if (!v) {
    *value = NULL;
    *value_len = 0;
    return GRN_NO_MEMORY_AVAILABLE;
  }
  if (pos + (off_t)size > (off_t)file_size) {
    rest = (size_t)(pos + (off_t)size - file_size);
    size = (size_t)(file_size - pos);
  }
  if (!grn_io_file_is_opened(fi)) {
    char path[PATH_MAX];
    gen_pathname(io->path, path, fno);
    if (grn_io_file_open(ctx, fi, path, O_RDWR | O_CREAT)) {
      *value = NULL;
      *value_len = 0;
      GRN_FREE(v);
      return ctx->rc;
    }
  }
  if (grn_io_file_read(ctx, fi, v, size, pos)) {
    *value = NULL;
    *value_len = 0;
    GRN_FREE(v);
    return ctx->rc;
  }
  if (einfo->pos != epos) {
    GRN_LOG(ctx,
            GRN_LOG_WARNING,
            "einfo pos changed %x => %x",
            einfo->pos,
            epos);
    *value = NULL;
    *value_len = 0;
    GRN_FREE(v);
    return GRN_FILE_CORRUPT;
  }
  if (einfo->size != *value_len) {
    GRN_LOG(ctx,
            GRN_LOG_WARNING,
            "einfo size changed %d => %d",
            einfo->size,
            *value_len);
    *value = NULL;
    *value_len = 0;
    GRN_FREE(v);
    return GRN_FILE_CORRUPT;
  }
  if (v->head.key != key) {
    GRN_LOG(ctx, GRN_LOG_ERROR, "ehead key unmatch %x => %x", key, v->head.key);
    *value = NULL;
    *value_len = 0;
    GRN_FREE(v);
    return GRN_INVALID_FORMAT;
  }
  if (v->head.size != *value_len) {
    GRN_LOG(ctx,
            GRN_LOG_ERROR,
            "ehead size unmatch %d => %d",
            *value_len,
            v->head.size);
    *value = NULL;
    *value_len = 0;
    GRN_FREE(v);
    return GRN_INVALID_FORMAT;
  }
  if (rest) {
    byte *vr = (byte *)v + size;
    do {
      fi = &io->fis[++fno];
      if (!grn_io_file_is_opened(fi)) {
        char path[PATH_MAX];
        gen_pathname(io->path, path, fno);
        if (grn_io_file_open(ctx, fi, path, O_RDWR | O_CREAT)) {
          *value = NULL;
          *value_len = 0;
          GRN_FREE(v);
          return ctx->rc;
        }
      }
      size = rest > file_size ? file_size : rest;
      if (grn_io_file_read(ctx, fi, vr, size, 0)) {
        *value = NULL;
        *value_len = 0;
        GRN_FREE(v);
        return ctx->rc;
      }
      vr += size;
      rest -= size;
    } while (rest);
  }
  *value = v->body;
  return GRN_SUCCESS;
}

grn_rc
grn_io_write_ja(grn_io *io,
                grn_ctx *ctx,
                uint32_t key,
                uint32_t segment,
                uint32_t offset,
                void *value,
                uint32_t value_len)
{
  grn_rc rc;
  size_t rest = 0;
  size_t size = value_len + sizeof(grn_io_ja_ehead);
  uint32_t segment_size = io->header->segment_size;
  uint32_t file_size = grn_io_compute_file_size(io->header->version);
  uint32_t n_segments_per_file = file_size / segment_size;
  uint32_t bseg = segment + io->base_seg;
  uint32_t fno = bseg / n_segments_per_file;
  fileinfo *fi = &io->fis[fno];
  off_t base = fno ? 0 : (off_t)(io->base) - segment_size * io->base_seg;
  off_t pos = segment_size * (bseg % n_segments_per_file) + offset + base;
  if (pos + (off_t)size > (off_t)file_size) {
    rest = (size_t)(pos + (off_t)size - file_size);
    size = (size_t)(file_size - pos);
  }
  if (!grn_io_file_is_opened(fi)) {
    char path[PATH_MAX];
    gen_pathname(io->path, path, fno);
    if ((rc = grn_io_file_open(ctx, fi, path, O_RDWR | O_CREAT))) {
      return rc;
    }
  }
  if (value_len <= 256) {
    ja_element je;
    je.head.size = value_len;
    je.head.key = key;
    grn_memcpy(je.body, value, value_len);
    rc = grn_io_file_write(ctx, fi, &je, size, pos);
  } else {
    grn_io_ja_ehead eh;
    eh.size = value_len;
    eh.key = key;
    if ((rc = grn_io_file_write(ctx, fi, &eh, sizeof(grn_io_ja_ehead), pos))) {
      return rc;
    }
    pos += (off_t)sizeof(grn_io_ja_ehead);
    rc = grn_io_file_write(ctx, fi, value, size - sizeof(grn_io_ja_ehead), pos);
  }
  if (rc) {
    return rc;
  }
  if (rest) {
    byte *vr = (byte *)value + size - sizeof(grn_io_ja_ehead);
    do {
      fi = &io->fis[++fno];
      if (!grn_io_file_is_opened(fi)) {
        char path[PATH_MAX];
        gen_pathname(io->path, path, fno);
        if ((rc = grn_io_file_open(ctx, fi, path, O_RDWR | O_CREAT))) {
          return rc;
        }
      }
      size = rest > file_size ? file_size : rest;
      if ((rc = grn_io_file_write(ctx, fi, vr, size, 0))) {
        return rc;
      }
      vr += size;
      rest -= size;
    } while (rest);
  }
  return rc;
}

grn_rc
grn_io_write_ja_ehead(grn_io *io,
                      grn_ctx *ctx,
                      uint32_t key,
                      uint32_t segment,
                      uint32_t offset,
                      uint32_t value_len)
{
  grn_rc rc;
  uint32_t segment_size = io->header->segment_size;
  uint32_t file_size = grn_io_compute_file_size(io->header->version);
  uint32_t n_segments_per_file = file_size / segment_size;
  uint32_t bseg = segment + io->base_seg;
  uint32_t fno = bseg / n_segments_per_file;
  fileinfo *fi = &io->fis[fno];
  off_t base = fno ? 0 : (off_t)(io->base) - segment_size + io->base_seg;
  off_t pos = segment_size * (bseg % n_segments_per_file) + offset + base;
  if (!grn_io_file_is_opened(fi)) {
    char path[PATH_MAX];
    gen_pathname(io->path, path, fno);
    if ((rc = grn_io_file_open(ctx, fi, path, O_RDWR | O_CREAT))) {
      return rc;
    }
  }
  {
    grn_io_ja_ehead eh;
    eh.size = value_len;
    eh.key = key;
    return grn_io_file_write(ctx, fi, &eh, sizeof(grn_io_ja_ehead), pos);
  }
}

void *
grn_io_win_map(grn_ctx *ctx,
               grn_io *io,
               grn_io_win *iw,
               uint32_t segment,
               uint32_t offset,
               uint32_t size,
               grn_io_rw_mode mode)
{
  uint32_t nseg, segment_size = io->header->segment_size;
  if (offset >= segment_size) {
    segment += offset / segment_size;
    offset = offset % segment_size;
  }
  nseg = (offset + size + segment_size - 1) / segment_size;
  if (!size || !ctx || segment + nseg > io->header->max_segment) {
    return NULL;
  }
  switch (mode) {
  case GRN_IO_RDONLY:
  case GRN_IO_WRONLY:
  case GRN_IO_RDWR:
    break;
  default:
    return NULL;
  }
  iw->ctx = ctx;
  iw->diff = 0;
  iw->io = io;
  iw->mode = (uint8_t)mode;
  iw->tiny_p = 0;
  iw->segment = segment;
  iw->offset = offset;
  iw->nseg = nseg;
  /* This is set only on success. A caller may use this as the size of
   * the mapped value without checking the returned address. */
  iw->size = 0;
  if (nseg == 1) {
    byte *addr = grn_io_seg_ref(ctx, io, segment);
    if (!addr) {
      return NULL;
    }
    iw->cached = 1;
    iw->addr = addr + offset;
  } else {
    if (!(iw->addr = GRN_CALLOC(size))) {
      return NULL;
    }
    iw->cached = 0;
    switch (mode) {
    case GRN_IO_RDONLY:
    case GRN_IO_RDWR:
      {
        byte *p, *q = NULL;
        uint32_t s, r;
        for (p = iw->addr, r = size; r; p += s, r -= s, segment++, offset = 0) {
          q = grn_io_seg_ref(ctx, io, segment);
          if (!q) {
            GRN_FREE(iw->addr);
            iw->addr = NULL;
            return NULL;
          }
          s = (offset + r > segment_size) ? segment_size - offset : r;
          grn_memcpy(p, q + offset, s);
          grn_io_seg_unref(ctx, io, segment);
        }
      }
      break;
    case GRN_IO_WRONLY:
      break;
    }
  }
  iw->size = size;
  return iw->addr;
}

grn_rc
grn_io_win_unmap(grn_ctx *ctx, grn_io_win *iw)
{
  if (!iw || !iw->io || !iw->ctx) {
    return GRN_INVALID_ARGUMENT;
  }
  if (iw->cached) {
    if (!iw->tiny_p) {
      grn_io_seg_unref(ctx, iw->io, iw->segment);
    }
    return GRN_SUCCESS;
  }
  {
    grn_io *io = iw->io;
    grn_ctx *ctx = iw->ctx;
    switch (iw->mode) {
    case GRN_IO_RDONLY:
      if (!iw->addr) {
        return GRN_INVALID_ARGUMENT;
      }
      GRN_FREE(iw->addr);
      return GRN_SUCCESS;
    case GRN_IO_RDWR:
    case GRN_IO_WRONLY:
      {
        byte *p, *q = NULL;
        uint32_t segment_size = io->header->segment_size;
        uint32_t s, r, offset = iw->offset, segment = iw->segment;
        for (p = iw->addr, r = iw->size; r;
             p += s, r -= s, segment++, offset = 0) {
          q = grn_io_seg_ref(ctx, io, segment);
          if (!q) {
            GRN_FREE(iw->addr);
            return GRN_NO_MEMORY_AVAILABLE;
          }
          s = (offset + r > segment_size) ? segment_size - offset : r;
          grn_memcpy(q + offset, p, s);
          grn_io_seg_unref(ctx, io, segment);
        }
      }
      GRN_FREE(iw->addr);
      return GRN_SUCCESS;
    default:
      return GRN_INVALID_ARGUMENT;
    }
  }
}

#define DO_MAP(io, fi, pos, size, segno, res)                                  \
  do {                                                                         \
    (res) = GRN_IO_FILE_MAP(ctx, (io), (fi), (pos), (size));                   \
    if ((res)) {                                                               \
      uint32_t nmaps;                                                          \
      if (io->max_map_seg < segno) {                                           \
        io->max_map_seg = segno;                                               \
      }                                                                        \
      GRN_ATOMIC_ADD_EX(&io->nmaps, 1, nmaps);                                 \
      {                                                                        \
        uint64_t tail = io->base + (uint64_t)(size) * ((segno) + 1);           \
        if (tail > io->header->curr_size) {                                    \
          io->header->curr_size = tail;                                        \
        }                                                                      \
      }                                                                        \
    }                                                                          \
  } while (0)

void
grn_io_seg_map_(grn_ctx *ctx, grn_io *io, uint32_t segno, grn_io_mapinfo *info)
{
  uint32_t segment_size = io->header->segment_size;
  if ((io->flags & GRN_IO_TEMPORARY)) {
    DO_MAP(io, NULL, 0, segment_size, segno, info->map);
  } else {
    uint32_t file_size = grn_io_compute_file_size(io->header->version);
    uint32_t n_segments_per_file = file_size / segment_size;
    uint32_t bseg = segno + io->base_seg;
    uint32_t fno = bseg / n_segments_per_file;
    off_t base = fno ? 0 : (off_t)(io->base) - segment_size * io->base_seg;
    off_t pos = segment_size * (bseg % n_segments_per_file) + base;
    fileinfo *fi = &io->fis[fno];
    if (!grn_io_file_is_opened(fi)) {
      char path[PATH_MAX];
      gen_pathname(io->path, path, fno);
      grn_io_backend *backend = grn_io_get_backend(io);
      const grn_io_path_operations *path_operations =
        grn_io_get_path_operations(backend);
      bool path_exist = path_operations->exist(ctx, path, backend);
      if (!grn_io_file_open(ctx, fi, path, O_RDWR | O_CREAT)) {
        DO_MAP(io, fi, pos, segment_size, segno, info->map);
        if (!info->map && !path_exist) {
          grn_io_file_close(ctx, fi);
          if (path_operations->remove(ctx, path, "[io][map][error]", backend) ==
              GRN_SUCCESS) {
            GRN_LOG(ctx,
                    GRN_LOG_INFO,
                    "[io][map][error] memory mapping is failed and then "
                    "removed created map file: <%s>",
                    path);
          }
        }
      }
    } else {
      DO_MAP(io, fi, pos, segment_size, segno, info->map);
    }
  }
}

grn_rc
grn_io_seg_expire(grn_ctx *ctx, grn_io *io, uint32_t segno, uint32_t nretry)
{
  uint32_t retry, *pnref;
  grn_io_mapinfo *info;
  if (!io->maps || segno >= io->header->max_segment) {
    return GRN_INVALID_ARGUMENT;
  }
  info = &io->maps[segno];
  if (!info->map) {
    return GRN_INVALID_ARGUMENT;
  }
  pnref = &info->nref;
  for (retry = 0;; retry++) {
    uint32_t nref;
    GRN_ATOMIC_ADD_EX(pnref, 1, nref);
    if (nref) {
      GRN_ATOMIC_ADD_EX(pnref, -1, nref);
      if (retry >= GRN_IO_MAX_RETRY) {
        GRN_LOG(ctx,
                GRN_LOG_CRIT,
                "deadlock detected! in grn_io_seg_expire(%p, %u, %u)",
                io,
                segno,
                nref);
        return GRN_RESOURCE_DEADLOCK_AVOIDED;
      }
    } else {
      GRN_ATOMIC_ADD_EX(pnref, GRN_IO_MAX_REF, nref);
      uint32_t reset_max_ref_by_overflow = GRN_IO_MAX_REF - 1;
      if (nref > 1) {
        GRN_ATOMIC_ADD_EX(pnref, reset_max_ref_by_overflow, nref);
        GRN_FUTEX_WAKE(pnref);
        if (retry >= GRN_IO_MAX_RETRY) {
          GRN_LOG(ctx,
                  GRN_LOG_CRIT,
                  "deadlock detected!! in grn_io_seg_expire(%p, %u, %u)",
                  io,
                  segno,
                  nref);
          return GRN_RESOURCE_DEADLOCK_AVOIDED;
        }
      } else {
        uint32_t nmaps;
        fileinfo *fi = grn_io_get_segment_file_info(io, segno);
        if (grn_io_file_unmap(ctx,
                              io,
                              fi,
                              info->map,
                              io->header->segment_size) != 0) {
          /* Keep the mapping. It's written back later. */
          GRN_ATOMIC_ADD_EX(pnref, reset_max_ref_by_overflow, nref);
          GRN_FUTEX_WAKE(pnref);
          return GRN_INPUT_OUTPUT_ERROR;
        }
        info->map = NULL;
        GRN_ATOMIC_ADD_EX(pnref, reset_max_ref_by_overflow, nref);
        GRN_ATOMIC_ADD_EX(&io->nmaps, -1, nmaps);
        GRN_FUTEX_WAKE(pnref);
        return GRN_SUCCESS;
      }
    }
    if (retry >= nretry) {
      return GRN_RESOURCE_DEADLOCK_AVOIDED;
    }
    GRN_FUTEX_WAIT(pnref);
  }
}

uint32_t
grn_io_expire_segments(grn_ctx *ctx, grn_io *io, bool keep_used)
{
  /* A temporary grn_io doesn't have any file. Its segments can't be
   * read again. */
  if (!io->fis || !io->maps) {
    return 0;
  }
  uint32_t n_arrays = io->header->n_arrays;
  if (io->ainfo) {
    uint32_t i;
    for (i = 0; i < n_arrays; i++) {
      grn_io_array_info *ainfo = &(io->ainfo[i]);
      memset(ainfo->addrs, 0, sizeof(void *) * ainfo->max_n_segments);
    }
  }
  uint32_t n_segments = io->max_map_seg + 1;
  if (n_segments > io->header->max_segment) {
    n_segments = io->header->max_segment;
  }
  uint32_t n = 0;
  uint32_t segno;
  for (segno = 0; segno < n_segments; segno++) {
    grn_io_mapinfo *info = &(io->maps[segno]);
    if (!info->map || info->nref != 0) {
      continue;
    }
    if (keep_used && info->count == grn_gtick) {
      /* grn_io_seg_ref() set this. It's also called for the next
       * grn_io_array_at() because addresses are cleared above. */
      info->count = grn_gtick - 1;
      continue;
    }
    fileinfo *fi = grn_io_get_segment_file_info(io, segno);
    if (grn_io_file_unmap(ctx, io, fi, info->map, io->header->segment_size) !=
        0) {
      /* Keep the mapping. It's written back later. */
      continue;
    }
    info->map = NULL;
    uint32_t nmaps;
    GRN_ATOMIC_ADD_EX(&io->nmaps, -1, nmaps);
    n++;
  }
  if (n > 0) {
    GRN_LOG(ctx,
            GRN_LOG_DEBUG,
            "[io][expire][segments] expired: <%s>: %u",
            io->path,
            n);
  }
  return n;
}

uint32_t
grn_io_expire(grn_ctx *ctx, grn_io *io, uint32_t count_thresh, uint32_t limit)
{
  uint32_t m, n = 0, ln = io->nmaps;
  switch ((io->flags & (GRN_IO_EXPIRE_GTICK | GRN_IO_EXPIRE_SEGMENT))) {
  case GRN_IO_EXPIRE_GTICK:
    {
      uint32_t nref, nmaps, *pnref = &io->nref;
      GRN_ATOMIC_ADD_EX(pnref, 1, nref);
      if (!nref && grn_gtick - io->count > count_thresh) {
        {
          uint32_t i = io->header->n_arrays;
          while (i--) {
            memset(io->ainfo[i].addrs,
                   0,
                   sizeof(void *) * io->ainfo[i].max_n_segments);
          }
        }
        {
          uint32_t segno;
          for (segno = 0; segno <= io->max_map_seg; segno++) {
            grn_io_mapinfo *info = &(io->maps[segno]);
            if (info->map) {
              fileinfo *fi = grn_io_get_segment_file_info(io, segno);
              if (grn_io_file_unmap(ctx,
                                    io,
                                    fi,
                                    info->map,
                                    io->header->segment_size) != 0) {
                /* Keep the mapping. It's written back later. */
                continue;
              }
              info->map = NULL;
              info->nref = 0;
              info->count = grn_gtick;
              GRN_ATOMIC_ADD_EX(&io->nmaps, -1, nmaps);
              n++;
            }
          }
        }
      }
      GRN_ATOMIC_ADD_EX(pnref, -1, nref);
    }
    break;
  case GRN_IO_EXPIRE_SEGMENT:
    for (m = io->max_map_seg + 1; n < limit && m > 0; m--) {
      if (!grn_io_seg_expire(ctx, io, m - 1, 0)) {
        n++;
      }
    }
    break;
  case (GRN_IO_EXPIRE_GTICK | GRN_IO_EXPIRE_SEGMENT):
    {
      grn_io_mapinfo *info = io->maps;
      for (m = io->max_map_seg + 1; n < limit && m > 0; info++, m--) {
        if (info->map && (grn_gtick - info->count) > count_thresh) {
          uint32_t nmaps, nref, *pnref = &info->nref;
          GRN_ATOMIC_ADD_EX(pnref, 1, nref);
          if (!nref && info->map && (grn_gtick - info->count) > count_thresh) {
            /* If grn_io_file_unmap() fails, keep the mapping. It's written
             * back later. */
            uint32_t segno = (uint32_t)(info - io->maps);
            if (grn_io_file_unmap(ctx,
                                  io,
                                  grn_io_get_segment_file_info(io, segno),
                                  info->map,
                                  io->header->segment_size) == 0) {
              GRN_ATOMIC_ADD_EX(&io->nmaps, -1, nmaps);
              info->map = NULL;
              info->count = grn_gtick;
              n++;
            }
          }
          GRN_ATOMIC_ADD_EX(pnref, -1, nref);
        }
      }
    }
    break;
  }
  if (n) {
    GRN_LOG(ctx,
            GRN_LOG_DEBUG,
            "<%p:%x> expired i=%p max=%d (%d/%d)",
            ctx,
            grn_gtick,
            io,
            io->max_map_seg,
            n,
            ln);
  }
  return n;
}

void *
grn_io_anon_map(grn_ctx *ctx, grn_io_mapinfo *mi, size_t length)
{
  return (mi->map = GRN_IO_FILE_MAP(ctx, NULL, NULL, 0, length));
}

void
grn_io_anon_unmap(grn_ctx *ctx, grn_io_mapinfo *mi, size_t length)
{
  grn_io_file_unmap(ctx, NULL, NULL, mi->map, length);
}

grn_rc
grn_io_lock(grn_ctx *ctx, grn_io *io, int timeout)
{
  static int _ncalls = 0, _ncolls = 0;
  uint32_t count, count_log_border = 1000;
  uint32_t rc_check_interval = 1000;
  _ncalls++;
  if (!io) {
    return GRN_INVALID_ARGUMENT;
  }
  for (count = 0;; count++) {
    uint32_t lock;
    GRN_ATOMIC_ADD_EX(io->lock, 1, lock);
    if (lock) {
      GRN_ATOMIC_ADD_EX(io->lock, -1, lock);
      if (count == count_log_border) {
        GRN_LOG(ctx,
                GRN_LOG_NOTICE,
                "io(%s) collisions(%d/%d): lock failed %d times",
                io->path,
                _ncolls,
                _ncalls,
                count_log_border);
      }
      if (!timeout || (timeout > 0 && (uint32_t)timeout == count)) {
        GRN_LOG(ctx,
                GRN_LOG_WARNING,
                "[DB Locked] time out(%d): io(%s) collisions(%d/%d)",
                timeout,
                io->path,
                _ncolls,
                _ncalls);
        break;
      }
      if (!(++_ncolls % 1000000) && (_ncolls > _ncalls)) {
        if (_ncolls < 0 || _ncalls < 0) {
          _ncolls = 0;
          _ncalls = 0;
        } else {
          GRN_LOG(ctx,
                  GRN_LOG_NOTICE,
                  "io(%s) collisions(%d/%d)",
                  io->path,
                  _ncolls,
                  _ncalls);
        }
      }
      if ((count % rc_check_interval) == 0) {
        if (ctx->rc != GRN_SUCCESS) {
          return ctx->rc;
        }
      }
      grn_nanosleep(GRN_LOCK_WAIT_TIME_NANOSECOND);
      continue;
    }
    if (grn_io_file_sync_lock(ctx, io) != GRN_SUCCESS) {
      GRN_ATOMIC_ADD_EX(io->lock, -1, lock);
      return ctx->rc;
    }
    return GRN_SUCCESS;
  }
  ERR(GRN_RESOURCE_DEADLOCK_AVOIDED, "grn_io_lock failed");
  return ctx->rc;
}

void
grn_io_unlock(grn_ctx *ctx, grn_io *io)
{
  if (io) {
    uint32_t lock;
    GRN_ATOMIC_ADD_EX(io->lock, -1, lock);
    grn_io_file_sync_lock(ctx, io);
  }
}

void
grn_io_clear_lock(grn_io *io)
{
  if (io) {
    *io->lock = 0;
  }
}

uint32_t
grn_io_is_locked(grn_io *io)
{
  return io ? *io->lock : 0;
}

grn_rc
grn_io_flush(grn_ctx *ctx, grn_io *io)
{
  grn_rc rc = GRN_SUCCESS;

  if (io->path[0] == '\0') {
    return GRN_SUCCESS;
  }

  bool write_back_on_sync = grn_io_file_write_back_on_sync(&(io->fis[0]));
  bool have_sync_file = grn_io_file_have_sync_file(&(io->fis[0]));
  if (!have_sync_file || write_back_on_sync) {
    struct _grn_io_header *header = io->header;
    uint32_t aligned_header_size = grn_io_compute_base(header->header_size);

    if (grn_io_file_sync(ctx, &(io->fis[0]), header, aligned_header_size) !=
        0) {
      return ctx->rc;
    }

    if (io->maps) {
      uint32_t i;
      uint32_t max_mapped_segment;
      uint32_t segment_size;

      max_mapped_segment = grn_io_max_segment(io);
      segment_size = header->segment_size;
      for (i = 0; i < max_mapped_segment; i++) {
        grn_io_mapinfo *info = &(io->maps[i]);
        uint32_t nth_file_info;
        uint32_t *pnref;
        uint32_t nref;
        int msync_result;

        if (!info) {
          continue;
        }

        pnref = &info->nref;
        GRN_ATOMIC_ADD_EX(pnref, 1, nref);
        if (nref != 0 && !write_back_on_sync) {
          GRN_ATOMIC_ADD_EX(pnref, -1, nref);
          continue;
        }

        if (!info->map) {
          GRN_ATOMIC_ADD_EX(pnref, -1, nref);
          GRN_FUTEX_WAKE(pnref);
          continue;
        }

        nth_file_info = grn_io_compute_nth_file_info(io, i);
        msync_result = grn_io_file_sync(ctx,
                                        &(io->fis[nth_file_info]),
                                        info->map,
                                        segment_size);
        GRN_ATOMIC_ADD_EX(pnref, -1, nref);
        GRN_FUTEX_WAKE(pnref);

        if (msync_result != 0) {
          rc = ctx->rc;
          break;
        }
      }
    }
    if (rc != GRN_SUCCESS) {
      return rc;
    }
  }

  if (have_sync_file) {
    uint32_t n_files = grn_io_n_files(ctx, io);
    uint32_t i;
    for (i = 0; i < n_files; i++) {
      fileinfo *fi = &(io->fis[i]);
      if (!grn_io_file_is_opened(fi)) {
        continue;
      }
      if (grn_io_file_sync_file(ctx, fi) != 0) {
        rc = ctx->rc;
        break;
      }
    }
  }

  return rc;
}

struct _grn_io_mapped_file {
  fileinfo fi;
  void *address;
  uint64_t size;
};

static grn_io_mapped_file *
grn_io_mapped_file_alloc(grn_ctx *ctx, const char *path, const char *tag)
{
  grn_io_mapped_file *file = GRN_MALLOC(sizeof(grn_io_mapped_file));
  if (!file) {
    char errbuf[GRN_CTX_MSGSIZE];
    grn_strcpy(errbuf, GRN_CTX_MSGSIZE, ctx->errbuf);
    ERR(ctx->rc, "%s failed to allocate: %s", tag, errbuf);
    return NULL;
  }
  /* An anonymous mapping (path == NULL) uses the local file system. */
  grn_io_backend *backend = path ? grn_ctx_resolve_io_backend(ctx) : NULL;
  grn_io_file_init(&(file->fi), 1, backend);
  file->address = NULL;
  file->size = 0;
  return file;
}

/* fi is NULL for an anonymous mapping. */
static grn_rc
grn_io_mapped_file_map(grn_ctx *ctx,
                       grn_io_mapped_file *file,
                       fileinfo *fi,
                       uint64_t size,
                       const char *tag)
{
  if (size > SIZE_MAX) {
    ERR(GRN_INVALID_ARGUMENT,
        "%s too large to map: <%s>: <%" GRN_FMT_INT64U ">",
        tag,
        fi ? fi->path : "(anonymous)",
        size);
    return ctx->rc;
  }
  file->address = GRN_IO_FILE_MAP(ctx, NULL, fi, 0, (size_t)size);
  if (!file->address) {
    char errbuf[GRN_CTX_MSGSIZE];
    grn_strcpy(errbuf, GRN_CTX_MSGSIZE, ctx->errbuf);
    ERR(ctx->rc == GRN_SUCCESS ? GRN_NO_MEMORY_AVAILABLE : ctx->rc,
        "%s failed to map: <%s>: <%" GRN_FMT_INT64U ">: %s",
        tag,
        fi ? fi->path : "(anonymous)",
        size,
        errbuf);
    return ctx->rc;
  }
  file->size = size;
  return GRN_SUCCESS;
}

grn_io_mapped_file *
grn_io_mapped_file_create(grn_ctx *ctx, const char *path, uint64_t size)
{
  const char *tag = "[io][mapped-file][create]";
  if (size == 0) {
    ERR(GRN_INVALID_ARGUMENT,
        "%s size must not be zero: <%s>",
        tag,
        path ? path : "(anonymous)");
    return NULL;
  }

  grn_io_mapped_file *file = grn_io_mapped_file_alloc(ctx, path, tag);
  if (!file) {
    return NULL;
  }

  grn_rc rc = GRN_SUCCESS;
  fileinfo *fi = NULL;
  if (path && path[0] != '\0') {
    /* The content must be zero cleared. We don't truncate an existing
     * file by O_TRUNC because the Windows implementation doesn't
     * support O_CREAT | O_TRUNC. */
    if (grn_io_path_exist(ctx, path)) {
      rc = grn_io_path_remove(ctx, path, tag);
      if (rc != GRN_SUCCESS) {
        goto exit;
      }
    }
    rc = grn_io_file_open(ctx, &(file->fi), path, O_RDWR | O_CREAT | O_EXCL);
    if (rc != GRN_SUCCESS) {
      char errbuf[GRN_CTX_MSGSIZE];
      grn_strcpy(errbuf, GRN_CTX_MSGSIZE, ctx->errbuf);
      ERR(rc, "%s failed to open: <%s>: %s", tag, path, errbuf);
      goto exit;
    }
    fi = &(file->fi);
  }

  rc = grn_io_mapped_file_map(ctx, file, fi, size, tag);

exit:
  if (rc != GRN_SUCCESS) {
    grn_io_mapped_file_close(ctx, file);
    return NULL;
  }
  return file;
}

grn_io_mapped_file *
grn_io_mapped_file_open(grn_ctx *ctx, const char *path)
{
  const char *tag = "[io][mapped-file][open]";
  if (!path || path[0] == '\0') {
    ERR(GRN_INVALID_ARGUMENT, "%s path is missing", tag);
    return NULL;
  }

  grn_io_mapped_file *file = grn_io_mapped_file_alloc(ctx, path, tag);
  if (!file) {
    return NULL;
  }

  grn_rc rc = grn_io_file_open(ctx, &(file->fi), path, O_RDWR);
  if (rc != GRN_SUCCESS) {
    char errbuf[GRN_CTX_MSGSIZE];
    grn_strcpy(errbuf, GRN_CTX_MSGSIZE, ctx->errbuf);
    ERR(rc, "%s failed to open: <%s>: %s", tag, path, errbuf);
    goto exit;
  }

  uint64_t size;
  rc = grn_io_file_get_size(ctx, &(file->fi), &size);
  if (rc != GRN_SUCCESS) {
    char errbuf[GRN_CTX_MSGSIZE];
    grn_strcpy(errbuf, GRN_CTX_MSGSIZE, ctx->errbuf);
    ERR(rc, "%s failed to get size: <%s>: %s", tag, path, errbuf);
    goto exit;
  }
  if (size == 0) {
    rc = GRN_FILE_CORRUPT;
    ERR(rc, "%s empty file: <%s>", tag, path);
    goto exit;
  }

  rc = grn_io_mapped_file_map(ctx, file, &(file->fi), size, tag);

exit:
  if (rc != GRN_SUCCESS) {
    grn_io_mapped_file_close(ctx, file);
    return NULL;
  }
  return file;
}

grn_rc
grn_io_mapped_file_close(grn_ctx *ctx, grn_io_mapped_file *file)
{
  if (!file) {
    return GRN_SUCCESS;
  }

  grn_rc rc = GRN_SUCCESS;
  fileinfo *fi = NULL;
  if (grn_io_file_is_opened(&(file->fi))) {
    fi = &(file->fi);
  }
  if (file->address) {
    if (grn_io_file_unmap(ctx, NULL, fi, file->address, file->size) != 0) {
      rc = ctx->rc;
      /* We can't retry. */
      grn_io_file_discard(ctx, fi, file->address, file->size);
    }
  }
  if (fi) {
    if (grn_io_file_close(ctx, fi) != GRN_SUCCESS && rc == GRN_SUCCESS) {
      rc = ctx->rc;
    }
  }
  GRN_FREE(file);
  return rc;
}

void *
grn_io_mapped_file_get_address(grn_ctx *ctx, grn_io_mapped_file *file)
{
  return file->address;
}

uint64_t
grn_io_mapped_file_get_size(grn_ctx *ctx, grn_io_mapped_file *file)
{
  return file->size;
}

grn_rc
grn_io_mapped_file_flush(grn_ctx *ctx, grn_io_mapped_file *file)
{
  fileinfo *fi = &(file->fi);
  if (!grn_io_file_is_opened(fi)) {
    return GRN_SUCCESS;
  }

  /* This is the same as grn_io_flush(). See grn_io_flush() for
   * details. */
  bool have_sync_file = grn_io_file_have_sync_file(fi);
  if (!have_sync_file || grn_io_file_write_back_on_sync(fi)) {
    if (grn_io_file_sync(ctx, fi, file->address, (size_t)(file->size)) != 0) {
      return ctx->rc;
    }
  }
  if (have_sync_file) {
    if (grn_io_file_sync_file(ctx, fi) != 0) {
      return ctx->rc;
    }
  }
  return GRN_SUCCESS;
}

bool
grn_io_is_corrupt(grn_ctx *ctx, grn_io *io)
{
  uint32_t i;
  uint32_t n_files;

  if (!io) {
    return false;
  }

  grn_io_backend *backend = grn_io_get_backend(io);
  const grn_io_path_operations *path_operations =
    grn_io_get_path_operations(backend);
  n_files = grn_io_n_files(ctx, io);
  for (i = 0; i < n_files; i++) {
    char path[PATH_MAX];
    gen_pathname(io->path, path, i);
    if (!path_operations->exist(ctx, path, backend)) {
      ERR(GRN_NO_SUCH_FILE_OR_DIRECTORY,
          "[io][corrupt] used path doesn't exist: <%s>",
          path);
      return true;
    }
  }

  return false;
}

size_t
grn_io_get_disk_usage(grn_ctx *ctx, grn_io *io)
{
  size_t usage = 0;
  uint32_t i;
  uint32_t n_files;

  if (!io) {
    return usage;
  }

  grn_io_backend *backend = grn_io_get_backend(io);
  const grn_io_path_operations *path_operations =
    grn_io_get_path_operations(backend);
  n_files = grn_io_n_files(ctx, io);
  for (i = 0; i < n_files; i++) {
    char path[PATH_MAX];
    gen_pathname(io->path, path, i);
    if (!path_operations->exist(ctx, path, backend)) {
      continue;
    }
    uint64_t size;
    if (path_operations->get_size(ctx,
                                  path,
                                  &size,
                                  "[io][disk-usage]",
                                  backend) != GRN_SUCCESS) {
      continue;
    }
    usage += (size_t)size;
  }

  return usage;
}

/** mmap abstraction **/

static size_t mmap_size = 0;

size_t
grn_get_memory_map_size(void)
{
  return mmap_size;
}

#ifdef _WIN32

inline static grn_rc
grn_io_file_open_windows_v1(grn_ctx *ctx,
                            fileinfo *fi,
                            const char *path,
                            int flags)
{
  CRITICAL_SECTION_INIT(fi->cs);
  return GRN_SUCCESS;
}

static inline void *
grn_io_file_map_windows_v1(grn_ctx *ctx,
                           fileinfo *fi,
                           int64_t offset,
                           size_t length)
{
  void *res;
  if (!fi) {
    /* TODO: Try to support VirtualAlloc() as anonymous mmap in POSIX.
     * If VirtualAlloc() provides better performance rather than malloc(),
     * we'll use it.
     */
    return GRN_CALLOC(length);
  }
  /* CRITICAL_SECTION_ENTER(fi->cs); */
  /* try to create fmo */
  uint64_t tail = (uint64_t)offset + (uint64_t)length;
  HANDLE fmo = CreateFileMapping(fi->fh,
                                 NULL,
                                 PAGE_READWRITE,
                                 (DWORD)(tail >> 32),
                                 (DWORD)(tail & 0xFFFFFFFF),
                                 NULL);
  if (!fmo) {
    SERR("CreateFileMapping(%" GRN_FMT_INT64D " + %" GRN_FMT_SIZE ") failed "
         "<%" GRN_FMT_SIZE ">",
         offset,
         length,
         mmap_size);
    return NULL;
  }
  res = MapViewOfFile(fmo,
                      FILE_MAP_WRITE,
                      (DWORD)((uint64_t)offset >> 32),
                      (DWORD)((uint64_t)offset & 0xFFFFFFFF),
                      (SIZE_T)length);
  if (!res) {
    SERR("MapViewOfFile(%" GRN_FMT_INT64D ",%" GRN_FMT_SIZE
         ") failed <%" GRN_FMT_SIZE ">",
         offset,
         length,
         mmap_size);
    CloseHandle(fmo);
    return NULL;
  }
  /* A mapped view keeps an internal reference to the file mapping
   * object. The file mapping object isn't closed until the view is
   * unmapped. So we can close the handle here. We don't need to keep
   * the handle for each mapping. */
  if (!CloseHandle(fmo)) {
    SERR("CloseHandle(%p,%" GRN_FMT_SIZE ") failed <%" GRN_FMT_SIZE ">",
         res,
         length,
         mmap_size);
  }
  /* CRITICAL_SECTION_LEAVE(fi->cs); */
  mmap_size += length;
  return res;
}

static inline int
grn_io_file_unmap_windows_v1(grn_ctx *ctx,
                             fileinfo *fi,
                             void *start,
                             size_t length)
{
  int r = 0;

  if (!fi) {
    GRN_FREE(start);
    return r;
  }

  if (!FlushViewOfFile(start, length)) {
    SERR("FlushViewOfFile(<%p>, <%" GRN_FMT_SIZE ">) failed on unmap",
         start,
         length);
    r = -1;
  }
  if (UnmapViewOfFile(start)) {
    mmap_size -= length;
  } else {
    SERR("UnmapViewOfFile(%p,%" GRN_FMT_SIZE ") failed <%" GRN_FMT_SIZE ">",
         start,
         length,
         mmap_size);
    r = -1;
  }

  return r;
}

static inline grn_rc
grn_io_file_open_windows_v0(grn_ctx *ctx,
                            fileinfo *fi,
                            const char *path,
                            int flags)
{
  /* signature may be wrong.. */
  fi->fmo = OpenFileMapping(FILE_MAP_ALL_ACCESS, FALSE, NULL);
  /* open failed */
  if (fi->fmo == NULL) {
    // flock
    /* retry to open */
    fi->fmo = OpenFileMapping(FILE_MAP_ALL_ACCESS, FALSE, NULL);
    /* failed again */
    if (fi->fmo == NULL) {
      /* try to create fmo */
      fi->fmo = CreateFileMapping(fi->fh,
                                  NULL,
                                  PAGE_READWRITE,
                                  0,
                                  GRN_IO_FILE_SIZE_V0,
                                  NULL);
    }
    // funlock
  }
  if (fi->fmo != NULL) {
    if (GetLastError() != ERROR_ALREADY_EXISTS) {
      CRITICAL_SECTION_INIT(fi->cs);
      return GRN_SUCCESS;
    } else {
      GRN_LOG(ctx,
              GRN_LOG_ERROR,
              "fmo object already exists! handle=%p",
              fi->fh);
      CloseHandle(fi->fmo);
    }
  } else {
    GRN_LOG(ctx,
            GRN_LOG_ALERT,
            "failed to get FileMappingObject #%lu",
            GetLastError());
  }
  CloseHandle(fi->fh);
  SERR("OpenFileMapping");
  if (ctx->rc != GRN_SUCCESS && fi->path) {
    free(fi->path);
    fi->path = NULL;
  }
  return ctx->rc;
}

static inline void *
grn_io_file_map_windows_v0(grn_ctx *ctx,
                           fileinfo *fi,
                           int64_t offset,
                           size_t length)
{
  void *res;
  if (!fi) {
    return GRN_CALLOC(length);
  }
  /* file must be exceeded to GRN_IO_FILE_SIZE_V0 when FileMappingObject
  created. and, after fmo created, it's not allowed to expand the size of file.
  DWORD tail = (DWORD)(offset + length);
  DWORD filesize = GetFileSize(fi->fh, NULL);
  if (filesize < tail) {
    if (SetFilePointer(fi->fh, tail, NULL, FILE_BEGIN) != tail) {
      grn_log("SetFilePointer failed");
      return NULL;
    }
    if (!SetEndOfFile(fi->fh)) {
      grn_log("SetEndOfFile failed");
      return NULL;
    }
    filesize = tail;
  }
  */
  /* TODO: Add support for 32bit over offset by using dwFileOffsetHigh. */
  res =
    MapViewOfFile(fi->fmo, FILE_MAP_WRITE, 0, (DWORD)offset, (SIZE_T)length);
  if (!res) {
    MERR("MapViewOfFile failed: <%" GRN_FMT_SIZE ">: %s",
         mmap_size,
         grn_error_get_current_system_message());
    return NULL;
  }
  mmap_size += length;
  return res;
}

static inline int
grn_io_file_unmap_windows_v0(grn_ctx *ctx,
                             fileinfo *fi,
                             void *start,
                             size_t length)
{
  int r = 0;

  if (!fi) {
    GRN_FREE(start);
    return 0;
  }

  if (!FlushViewOfFile(start, length)) {
    SERR("FlushViewOfFile(<%p>, <%" GRN_FMT_SIZE ">) failed on unmap",
         start,
         length);
    r = -1;
  }
  if (UnmapViewOfFile(start)) {
    mmap_size -= length;
    return r;
  } else {
    SERR("UnmapViewOfFile(%p,%" GRN_FMT_SIZE ") failed <%" GRN_FMT_SIZE ">",
         start,
         length,
         mmap_size);
    return -1;
  }
}

static inline bool
grn_io_file_open_windows_common(grn_ctx *ctx,
                                fileinfo *fi,
                                const char *path,
                                int flags)
{
  bool success = true;

  fi->path = grn_strdup_raw(path);

  /* may be wrong if flags is just only O_RDWR */
  if ((flags & O_CREAT)) {
    bool exist = false;
    DWORD dwCreationDisposition;
    const char *flags_description;

    {
      struct stat stat_buffer;
      if (stat(path, &stat_buffer) == 0) {
        exist = true;
      }
    }

    if (flags & O_EXCL) {
      dwCreationDisposition = CREATE_NEW;
      flags_description = "O_RDWR|O_CREAT|O_EXCL";
    } else {
      dwCreationDisposition = OPEN_ALWAYS;
      flags_description = "O_RDWR|O_CREAT";
    }
    fi->fh = CreateFile(path,
                        GRN_IO_FILE_CREATE_MODE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL,
                        dwCreationDisposition,
                        FILE_ATTRIBUTE_NORMAL,
                        NULL);
    if (fi->fh == INVALID_HANDLE_VALUE) {
      SERR("CreateFile(<%s>, <%s>) failed", path, flags_description);
      success = false;
      if (!exist) {
        struct stat stat_buffer;
        if (stat(path, &stat_buffer) == 0) {
          GRN_LOG(ctx,
                  GRN_LOG_INFO,
                  "[io][open] "
                  "delete a newly created file because of open error: <%s>",
                  path);
          DeleteFile(path);
        }
      }
      goto exit;
    }

    switch (dwCreationDisposition) {
    case CREATE_NEW:
      GRN_LOG(ctx, GRN_LOG_INFO, "[io][open] create new file: <%s>", path);
      break;
    case OPEN_ALWAYS:
      if (GetLastError() == ERROR_ALREADY_EXISTS) {
        GRN_LOG(ctx,
                GRN_LOG_INFO,
                "[io][open] open existing file because it exists: <%s>",
                path);
      } else {
        GRN_LOG(ctx,
                GRN_LOG_INFO,
                "[io][open] create new file because it doesn't exist: <%s>",
                path);
      }
      break;
    default:
      break;
    }

    {
      FILE_SET_SPARSE_BUFFER buffer;
      buffer.SetSparse = TRUE;
      DWORD returned_bytes;
      if (!DeviceIoControl(fi->fh,
                           FSCTL_SET_SPARSE,
                           &buffer,
                           sizeof(FILE_SET_SPARSE_BUFFER),
                           NULL,
                           0,
                           &returned_bytes,
                           NULL)) {
        GRN_LOG(ctx,
                GRN_LOG_INFO,
                "Tried to make file sparse but failed: "
                "DeviceIoControl(FSCTL_SET_SPARSE): "
                "<%s>: <%s>",
                path,
                grn_error_get_current_system_message());
      }
    }

    goto exit;
  }

  if ((flags & O_TRUNC)) {
    CloseHandle(fi->fh);
    /* unable to assign OPEN_ALWAYS and TRUNCATE_EXISTING at once */
    fi->fh = CreateFile(path,
                        GRN_IO_FILE_CREATE_MODE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL,
                        TRUNCATE_EXISTING,
                        FILE_ATTRIBUTE_NORMAL,
                        NULL);
    if (fi->fh == INVALID_HANDLE_VALUE) {
      SERR("CreateFile(<%s>, <O_RDWR|O_TRUNC>) failed", path);
      success = false;
      goto exit;
    }
    GRN_LOG(ctx, GRN_LOG_INFO, "[io][open] truncated: <%s>", path);
    goto exit;
  }
  /* O_RDWR only */
  fi->fh = CreateFile(path,
                      GRN_IO_FILE_CREATE_MODE,
                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                      NULL,
                      OPEN_EXISTING,
                      FILE_ATTRIBUTE_NORMAL,
                      NULL);
  if (fi->fh == INVALID_HANDLE_VALUE) {
    SERR("CreateFile(<%s>, <O_RDWR>) failed", path);
    success = false;
    goto exit;
  }
  GRN_LOG(ctx, GRN_LOG_INFO, "[io][open] open existing file: <%s>", path);

exit:
  if (!success && fi->path) {
    free(fi->path);
    fi->path = NULL;
  }
  return success;
}

static inline grn_rc
grn_io_file_open_windows(grn_ctx *ctx,
                         fileinfo *fi,
                         const char *path,
                         int flags)
{
  struct _grn_io_header io_header;
  LARGE_INTEGER file_size;
  int version = grn_io_version_default;

  if (!grn_io_file_open_windows_common(ctx, fi, path, flags)) {
    if (fi->fh != INVALID_HANDLE_VALUE) {
      CloseHandle(fi->fh);
      fi->fh = INVALID_HANDLE_VALUE;
    }
    return ctx->rc;
  }

  if (GetFileSizeEx(fi->fh, &file_size) && file_size.QuadPart > 0) {
    DWORD header_size;
    DWORD read_bytes;
    header_size = sizeof(struct _grn_io_header);
    ReadFile(fi->fh, &io_header, header_size, &read_bytes, NULL);
    /* We must not trust the version of a non grn_io file. The version
     * 0 format extends the file by CreateFileMapping(). The caller
     * reports an error for a non grn_io file. */
    if (read_bytes == header_size &&
        memcmp(io_header.idstr, GRN_IO_IDSTR, GRN_IO_IDSTR_LEN) == 0) {
      version = io_header.version;
    }
    SetFilePointer(fi->fh, 0, NULL, FILE_BEGIN);
  }

  if (version == 0) {
    return grn_io_file_open_windows_v0(ctx, fi, path, flags);
  } else {
    return grn_io_file_open_windows_v1(ctx, fi, path, flags);
  }
}

static inline int
grn_io_file_guess_version_windows(grn_ctx *ctx, grn_io *io, fileinfo *fi)
{
  if (io) {
    return io->header->version;
  }

  if (fi) {
    if (fi->fmo) {
      return 0;
    } else {
      return 1;
    }
  }

  return grn_io_version_default;
}

static inline void *
grn_io_file_map_windows(grn_ctx *ctx,
                        grn_io *io,
                        fileinfo *fi,
                        int64_t offset,
                        size_t length,
                        const char *file,
                        int line,
                        const char *func)
{
  if (grn_fail_malloc_should_fail(length, file, line, func)) {
    MERR("[alloc][fail][mmap] <%u>: <%" GRN_FMT_SIZE ">: <%s>: "
         "<%p:%" GRN_FMT_INT64D ":%" GRN_FMT_SIZE ">: "
         "%s:%d: %s",
         grn_alloc_count(),
         mmap_size,
         io ? (io->path[0] ? io->path : "(memory)") : "(null)",
         fi ? fi->fh : NULL,
         offset,
         length,
         file,
         line,
         func);
    return NULL;
  } else {
    int version;

    version = grn_io_file_guess_version_windows(ctx, io, fi);

    if (version == 0) {
      return grn_io_file_map_windows_v0(ctx, fi, offset, length);
    } else {
      return grn_io_file_map_windows_v1(ctx, fi, offset, length);
    }
  }
}

static inline int
grn_io_file_unmap_windows(
  grn_ctx *ctx, grn_io *io, fileinfo *fi, void *start, size_t length)
{
  int version;

  version = grn_io_file_guess_version_windows(ctx, io, fi);

  if (version == 0) {
    return grn_io_file_unmap_windows_v0(ctx, fi, start, length);
  } else {
    return grn_io_file_unmap_windows_v1(ctx, fi, start, length);
  }
}

static inline grn_rc
grn_io_file_close_windows(grn_ctx *ctx, fileinfo *fi)
{
  if (fi->fmo != NULL) {
    CloseHandle(fi->fmo);
    fi->fmo = NULL;
  }
  if (fi->fh != INVALID_HANDLE_VALUE) {
    if (grn_logger_pass(ctx, GRN_LOG_DEBUG)) {
      GRN_LOG(ctx, GRN_LOG_DEBUG, "[io][close] <%s>", fi->path);
    }
    CloseHandle(fi->fh);
    CRITICAL_SECTION_FIN(fi->cs);
    fi->fh = INVALID_HANDLE_VALUE;
  }
  if (fi->path) {
    free(fi->path);
    fi->path = NULL;
  }
  return GRN_SUCCESS;
}

static inline void
grn_io_file_init_windows(fileinfo *fis, uint32_t nfis)
{
  for (; nfis--; fis++) {
    fis->path = NULL;
    fis->fh = INVALID_HANDLE_VALUE;
    fis->fmo = NULL;
  }
}

static inline bool
grn_io_file_is_opened_windows(fileinfo *fi)
{
  return fi->fh != INVALID_HANDLE_VALUE;
}

static inline int
grn_io_file_sync_windows(grn_ctx *ctx, fileinfo *fi, void *start, size_t length)
{
  BOOL succeeded;
  SYSTEMTIME system_time;
  FILETIME file_time;

  succeeded = FlushViewOfFile(start, length);
  if (!succeeded) {
    SERR("FlushViewOfFile(<%p>, <%" GRN_FMT_SIZE ">) failed on sync",
         start,
         length);
    return -1;
  }

  if (fi->fh == INVALID_HANDLE_VALUE) {
    return 0;
  }

  GetSystemTime(&system_time);
  succeeded = SystemTimeToFileTime(&system_time, &file_time);
  if (!succeeded) {
    SERR("SystemTimeToFileTime(<%04u-%02u-%02uT%02u:%02u:%02u.%03u>) failed",
         system_time.wYear,
         system_time.wMonth,
         system_time.wDay,
         system_time.wHour,
         system_time.wMinute,
         system_time.wSecond,
         system_time.wMilliseconds);
    return -1;
  }

  succeeded = SetFileTime(fi->fh, NULL, NULL, &file_time);
  if (!succeeded) {
    SERR("SetFileTime(<%p>, <%p>, <%" GRN_FMT_SIZE ">) failed",
         fi->fh,
         start,
         length);
    return -1;
  }

  return 0;
}

static inline grn_rc
grn_io_file_read_windows(
  grn_ctx *ctx, fileinfo *fi, void *buf, size_t count, off_t offset)
{
  /* We must not return ctx->rc on success. ctx may already have an
   * error that isn't related to this read. */
  grn_rc rc = GRN_SUCCESS;
  DWORD r, len;
  CRITICAL_SECTION_ENTER(fi->cs);
  r = SetFilePointer(fi->fh, offset, NULL, FILE_BEGIN);
  if (r == INVALID_SET_FILE_POINTER) {
    SERR("SetFilePointer");
    rc = ctx->rc;
  } else {
    if (!ReadFile(fi->fh, buf, (DWORD)count, &len, NULL)) {
      SERR("ReadFile");
      rc = ctx->rc;
    } else if (len != count) {
      /* todo : should retry ? */
      ERR(GRN_INPUT_OUTPUT_ERROR,
          "ReadFile %" GRN_FMT_SIZE " != %lu",
          count,
          len);
      rc = ctx->rc;
    }
  }
  CRITICAL_SECTION_LEAVE(fi->cs);
  return rc;
}

static inline grn_rc
grn_io_file_write_windows(
  grn_ctx *ctx, fileinfo *fi, void *buf, size_t count, off_t offset)
{
  DWORD r, len;
  CRITICAL_SECTION_ENTER(fi->cs);
  r = SetFilePointer(fi->fh, offset, NULL, FILE_BEGIN);
  if (r == INVALID_SET_FILE_POINTER) {
    SERR("SetFilePointer");
  } else {
    if (!WriteFile(fi->fh, buf, (DWORD)count, &len, NULL)) {
      SERR("WriteFile");
    } else if (len != count) {
      /* todo : should retry ? */
      ERR(GRN_INPUT_OUTPUT_ERROR,
          "WriteFile %" GRN_FMT_SIZE " != %lu",
          count,
          len);
    }
  }
  CRITICAL_SECTION_LEAVE(fi->cs);
  return ctx->rc;
}

static inline grn_rc
grn_io_file_get_size_windows(grn_ctx *ctx, fileinfo *fi, uint64_t *size)
{
  LARGE_INTEGER file_size;
  if (!GetFileSizeEx(fi->fh, &file_size)) {
    SERR("GetFileSizeEx(<%s>) failed", fi->path);
    return ctx->rc;
  }
  *size = (uint64_t)(file_size.QuadPart);
  return GRN_SUCCESS;
}

#else /* _WIN32 */

inline static grn_rc
grn_io_file_open_posix(grn_ctx *ctx, fileinfo *fi, const char *path, int flags)
{
  struct stat st;
  fi->path = grn_strdup_raw(path);
  grn_open(fi->fd, path, flags);
  if (fi->fd == -1) {
    ERRNO_ERR("failed to open file info path: <%s>", path);
    free(fi->path);
    fi->path = NULL;
    return ctx->rc;
  }
  if (fstat(fi->fd, &st) == -1) {
    ERRNO_ERR("failed to stat file info path: <%s>", path);
    grn_close(fi->fd);
    free(fi->path);
    fi->path = NULL;
    return ctx->rc;
  }
  fi->dev = st.st_dev;
  fi->inode = st.st_ino;
  GRN_LOG(ctx, GRN_LOG_DUMP, "[io][open] <%s>", path);
  return GRN_SUCCESS;
}

static inline void
grn_io_file_init_posix(fileinfo *fis, uint32_t nfis)
{
  for (; nfis--; fis++) {
    fis->path = NULL;
    fis->fd = -1;
  }
}

static inline bool
grn_io_file_is_opened_posix(fileinfo *fi)
{
  return fi->fd != -1;
}

static inline grn_rc
grn_io_file_close_posix(grn_ctx *ctx, fileinfo *fi)
{
  grn_rc rc = GRN_SUCCESS;
  if (fi->fd != -1) {
    if (grn_close(fi->fd) == -1) {
      ERRNO_ERR("close");
      rc = ctx->rc;
    } else if (fi->path) {
      GRN_LOG(ctx, GRN_LOG_DUMP, "[io][close] <%s>", fi->path);
    }
    /* We can't retry close() on failure. The file descriptor may be
     * already released and reused by other thread. For example, it's
     * always released on Linux. */
    fi->fd = -1;
  }
  if (fi->path) {
    free(fi->path);
    fi->path = NULL;
  }
  return rc;
}

/* WASI doesn't have mmap(). wasi-libc provides an emulation but it
 * doesn't write back changes to the file: munmap() just frees the
 * buffer and msync() doesn't exist. We use mmap() for persistent
 * data. So we need to write back changes. This is our own emulation
 * that reads the file content on mmap() and writes back the buffer
 * to the file on msync() and munmap(). The file descriptor and the
 * offset are kept in a header that is placed before the returned
 * address because munmap() may be called without fileinfo.
 *
 * This is also available on other POSIX platforms by
 * GRN_IO_MMAP_EMULATION_ENABLE=yes. It's for testing this emulation
 * without WASI runtime. The emulation doesn't share changes between
 * processes. So it must not be used with multiple processes. */
typedef struct {
  int fd;
  int64_t offset;
} grn_io_file_map_header_emulation;

static inline int
grn_io_file_write_back_emulation(grn_ctx *ctx, void *start, size_t length)
{
  grn_io_file_map_header_emulation *header =
    ((grn_io_file_map_header_emulation *)start) - 1;
  if (header->fd == -1) {
    return 0;
  }
  if (grn_mmap_emulation_pwrite(header->fd, start, length, header->offset) ==
      -1) {
    ERRNO_ERR("[io][mmap][emulation] pwrite(%d,%" GRN_FMT_SIZE
              ",%" GRN_FMT_INT64D ") failed",
              header->fd,
              length,
              header->offset);
    return -1;
  }
  return 0;
}

/* The mmap() emulation keeps the header in memory until it's flushed
 * or unmapped. So the lock marker in the header doesn't reach the
 * file on crash and crash detection by grn_io_is_locked() doesn't
 * work. This writes only the lock marker to the file. */
static inline grn_rc
grn_io_file_sync_lock_emulation(grn_ctx *ctx, grn_io *io)
{
  grn_io_file_map_header_emulation *header =
    ((grn_io_file_map_header_emulation *)io->header) - 1;
  if (header->fd == -1) {
    return GRN_SUCCESS;
  }
  int64_t offset =
    header->offset + ((const char *)io->lock - (const char *)io->header);
  if (grn_mmap_emulation_pwrite(header->fd,
                                io->lock,
                                sizeof(*io->lock),
                                offset) == -1) {
    ERRNO_ERR("[io][sync-lock] failed to write lock marker: <%s>", io->path);
    return ctx->rc;
  }
  return GRN_SUCCESS;
}

static inline void
grn_io_file_free_emulation(grn_ctx *ctx, void *start, size_t length)
{
  GRN_FREE(((grn_io_file_map_header_emulation *)start) - 1);
  mmap_size -= length;
}

static void
grn_io_file_discard_emulation(grn_ctx *ctx,
                              fileinfo *fi,
                              void *start,
                              size_t length)
{
  grn_io_file_free_emulation(ctx, start, length);
}

static inline void *
grn_io_file_map_emulation(grn_ctx *ctx,
                          grn_io *io,
                          fileinfo *fi,
                          int64_t offset,
                          size_t length,
                          const char *file,
                          int line,
                          const char *func)
{
  if (grn_fail_malloc_should_fail(length, file, line, func)) {
    MERR("[alloc][fail][mmap] <%u>: <%" GRN_FMT_SIZE ">: <%s>: "
         "<%d:%" GRN_FMT_INT64D ":%" GRN_FMT_SIZE ">: "
         "%s:%d: %s",
         grn_alloc_count(),
         mmap_size,
         io ? (io->path[0] ? io->path : "(memory)") : "(null)",
         fi ? fi->fd : 0,
         offset,
         length,
         file,
         line,
         func);
    return NULL;
  } else {
    int fd = -1;
    int64_t file_size = 0;
    if (fi) {
      struct stat s;
      int64_t tail = offset + (int64_t)length;
      fd = fi->fd;
      if (fstat(fd, &s) == -1) {
        ERRNO_ERR("[io][mmap][emulation] fstat(%d) failed", fd);
        return NULL;
      }
      if (s.st_size < tail && ftruncate(fd, tail) == -1) {
        ERRNO_ERR("[io][mmap][emulation] ftruncate(%d,%" GRN_FMT_INT64D
                  ") failed",
                  fd,
                  tail);
        return NULL;
      }
      file_size = (int64_t)(s.st_size);
    }
    /* Anonymous mapping or a region after EOF that is just extended
     * by ftruncate() above. The content is all zero. So we don't
     * need to read it. We use calloc() instead of malloc() and
     * memset() for this case. calloc() may not need to clear a large
     * region because it may be allocated by mmap() and it's already
     * zero cleared. If we use memset(), all pages of the region are
     * touched and allocated. It's slow for a large region. */
    bool is_zero = (fd == -1 || offset >= file_size);
    size_t size = sizeof(grn_io_file_map_header_emulation) + length;
    grn_io_file_map_header_emulation *header =
      is_zero ? GRN_CALLOC(size) : GRN_MALLOC(size);
    if (!header) {
      return NULL;
    }
    header->fd = fd;
    header->offset = offset;
    void *res = header + 1;
    if (!is_zero) {
      ssize_t r = grn_mmap_emulation_pread(fd, res, length, offset);
      if (r == -1) {
        ERRNO_ERR("[io][mmap][emulation] pread(%d,%" GRN_FMT_SIZE
                  ",%" GRN_FMT_INT64D ") failed",
                  fd,
                  length,
                  offset);
        GRN_FREE(header);
        return NULL;
      }
      if ((size_t)r != length) {
        /* The file is extended to cover this region above. So EOF
         * here means that the file is truncated by someone. */
        ERR(GRN_INPUT_OUTPUT_ERROR,
            "[io][mmap][emulation] pread(%d,%" GRN_FMT_SIZE ",%" GRN_FMT_INT64D
            ") reached EOF: %" GRN_FMT_SSIZE " < %" GRN_FMT_SIZE,
            fd,
            length,
            offset,
            r,
            length);
        GRN_FREE(header);
        return NULL;
      }
    }
    mmap_size += length;
    return res;
  }
}

static inline int
grn_io_file_sync_emulation(grn_ctx *ctx,
                           fileinfo *fi,
                           void *start,
                           size_t length)
{
  /* pwrite() updates the modification time of the file. So we don't
   * need to update it explicitly like the mmap() version. */
  return grn_io_file_write_back_emulation(ctx, start, length);
}

/* grn_io_file_sync_emulation() just writes changes to the file. They
 * may be only in the page cache. This writes them to the storage. */
static inline int
grn_io_file_sync_file_emulation(grn_ctx *ctx, fileinfo *fi)
{
#  if defined(__linux__) || defined(__wasi__)
  int r = fdatasync(fi->fd);
#  else
  int r = fsync(fi->fd);
#  endif
  if (r == -1) {
    ERRNO_ERR("[io][mmap][emulation] failed to sync file: <%s>", fi->path);
    return r;
  }
  return 0;
}

static inline int
grn_io_file_unmap_emulation(
  grn_ctx *ctx, grn_io *io, fileinfo *fi, void *start, size_t length)
{
  if (grn_io_file_write_back_emulation(ctx, start, length) != 0) {
    /* The buffer is the only copy of the modified content. Keep it so
     * that the caller can retry the write back later. The caller must
     * keep the mapping. */
    return -1;
  }
  grn_io_file_free_emulation(ctx, start, length);
  return 0;
}

#  ifndef __wasi__
#    if defined(MAP_ANON) && !defined(MAP_ANONYMOUS)
#      define MAP_ANONYMOUS MAP_ANON
#    endif

#    include <sys/mman.h>

inline static void *
grn_io_file_map_mmap(grn_ctx *ctx,
                     grn_io *io,
                     fileinfo *fi,
                     int64_t offset,
                     size_t length,
                     const char *file,
                     int line,
                     const char *func)
{
  if (grn_fail_malloc_should_fail(length, file, line, func)) {
    MERR("[alloc][fail][mmap] <%u>: <%" GRN_FMT_SIZE ">: <%s>: "
         "<%d:%" GRN_FMT_INT64D ":%" GRN_FMT_SIZE ">: "
         "%s:%d: %s",
         grn_alloc_count(),
         mmap_size,
         io ? (io->path[0] ? io->path : "(memory)") : "(null)",
         fi ? fi->fd : 0,
         offset,
         length,
         file,
         line,
         func);
    return NULL;
  } else {
    void *res;
    int fd, flags;
    if (fi) {
      struct stat s;
      int64_t tail = offset + (int64_t)length;
      fd = fi->fd;
      if ((fstat(fd, &s) == -1) ||
          (s.st_size < tail && ftruncate(fd, tail) == -1)) {
        ERRNO_ERR("fstat");
        return NULL;
      }
      flags = MAP_SHARED;
    } else {
      fd = -1;
      flags = MAP_PRIVATE | MAP_ANONYMOUS;
#    ifdef MAP_ALIGNED_SUPER
      flags |= MAP_ALIGNED_SUPER;
#    endif
    }
    res = mmap(NULL, length, PROT_READ | PROT_WRITE, flags, fd, offset);
    if (MAP_FAILED == res) {
      MERR("mmap(%" GRN_FMT_SIZE ",%d,%" GRN_FMT_INT64D ")=%s <%" GRN_FMT_SIZE
           ">",
           length,
           fd,
           offset,
           strerror(errno),
           mmap_size);
      return NULL;
    }
#    ifdef MADV_NOHUGEPAGE
    if (!fi) {
      /* Anonymous mappings are used for temporary objects such as a
       * result set. They are created and removed for each search.
       * If transparent huge pages are enabled with "always", the
       * first access to each 2MiB region in them zero-fills a huge
       * page. It's too expensive for a small result set.
       *
       * This is just an advice. So we ignore an error. */
      (void)madvise(res, length, MADV_NOHUGEPAGE);
    }
#    endif
    mmap_size += length;
    return res;
  }
}

static inline int
grn_io_file_touch_mmap(grn_ctx *ctx, fileinfo *fi)
{
  int r = 0;
  if (fi->fd > 0) {
    struct timeval time_values[2];
    struct timespec time_specs[2];
    gettimeofday(&(time_values[0]), NULL);
    time_values[1] = time_values[0];
    time_specs[0].tv_sec = time_values[0].tv_sec;
    time_specs[0].tv_nsec = time_values[0].tv_usec * 1000;
    time_specs[1] = time_specs[0];
    r = grn_futimens(fi->fd, time_values, time_specs);
    if (r == -1) {
      ERRNO_ERR("%s failed: <%d>", grn_futimens_name, fi->fd);
    }
  }

  return r;
}

static inline int
grn_io_file_sync_mmap(grn_ctx *ctx, fileinfo *fi, void *start, size_t length)
{
  int r = msync(start, length, MS_SYNC);
  if (r == -1) {
    ERRNO_ERR("msync");
    return r;
  }

  return grn_io_file_touch_mmap(ctx, fi);
}

/* On Linux, changes through shared file mappings are in the page
 * cache. So one fdatasync() for each file writes back all changed
 * segments in the file. It's much faster than msync() for each
 * segment because msync(MS_SYNC) for each segment may flush
 * file system journal for each segment. msync(MS_SYNC) is
 * implemented by fdatasync() for the range on Linux:
 * https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git/tree/mm/msync.c
 */
#    ifdef __linux__
#      define GRN_IO_FILE_SYNC_FILE_MMAP
static inline int
grn_io_file_sync_file_mmap(grn_ctx *ctx, fileinfo *fi)
{
  int r = fdatasync(fi->fd);
  if (r == -1) {
    ERRNO_ERR("fdatasync failed: <%s>", fi->path);
    return r;
  }

  return grn_io_file_touch_mmap(ctx, fi);
}
#    endif

static inline int
grn_io_file_unmap_mmap(
  grn_ctx *ctx, grn_io *io, fileinfo *fi, void *start, size_t length)
{
  int res;
  res = munmap(start, length);
  if (res == 0) {
    mmap_size -= length;
  } else {
    ERRNO_ERR("munmap(%p,%" GRN_FMT_LLU ") failed <%" GRN_FMT_LLU ">",
              start,
              (unsigned long long int)length,
              (unsigned long long int)mmap_size);
  }
  return res;
}
#  endif /* !__wasi__ */

static inline grn_rc
grn_io_file_read_posix(
  grn_ctx *ctx, fileinfo *fi, void *buf, size_t count, off_t offset)
{
  ssize_t r = pread(fi->fd, buf, count, offset);
  if (r == -1) {
    ERRNO_ERR("pread");
    return ctx->rc;
  }
  if ((size_t)r != count) {
    /* todo : should retry ? */
    ERR(GRN_INPUT_OUTPUT_ERROR,
        "pread returned %" GRN_FMT_SSIZE " != %" GRN_FMT_SIZE,
        r,
        count);
    return ctx->rc;
  }
  return GRN_SUCCESS;
}

static inline grn_rc
grn_io_file_write_posix(
  grn_ctx *ctx, fileinfo *fi, void *buf, size_t count, off_t offset)
{
  ssize_t r = pwrite(fi->fd, buf, count, offset);
  if (r == -1) {
    ERRNO_ERR("pwrite");
    return ctx->rc;
  }
  if ((size_t)r != count) {
    /* todo : should retry ? */
    ERR(GRN_INPUT_OUTPUT_ERROR,
        "pwrite returned %" GRN_FMT_SSIZE " != %" GRN_FMT_SIZE,
        r,
        count);
    return ctx->rc;
  }
  return GRN_SUCCESS;
}

static inline grn_rc
grn_io_file_get_size_posix(grn_ctx *ctx, fileinfo *fi, uint64_t *size)
{
  struct stat st;
  if (fstat(fi->fd, &st) == -1) {
    ERRNO_ERR("fstat(<%s>) failed", fi->path);
    return ctx->rc;
  }
  *size = (uint64_t)(st.st_size);
  return GRN_SUCCESS;
}

#endif /* _WIN32 */

/* Path operations for the local file system. They are shared by all
 * platforms. */
static bool
grn_io_path_exist_local(grn_ctx *ctx, const char *path, void *data)
{
  struct stat s;
  return stat(path, &s) == 0;
}

static grn_rc
grn_io_path_get_size_local(
  grn_ctx *ctx, const char *path, uint64_t *size, const char *tag, void *data)
{
  struct stat s;
  if (stat(path, &s) != 0) {
    ERRNO_ERR("%s failed to get size: <%s>", tag, path);
    return ctx->rc;
  }
  *size = (uint64_t)(s.st_size);
  return GRN_SUCCESS;
}

static grn_rc
grn_io_path_try_remove_local(grn_ctx *ctx, const char *path, void *data)
{
  if (grn_unlink(path) == 0) {
    return GRN_SUCCESS;
  } else {
    return grn_errno_to_rc(errno);
  }
}

static grn_rc
grn_io_path_remove_local(grn_ctx *ctx,
                         const char *path,
                         const char *tag,
                         void *data)
{
  if (grn_unlink(path) != 0) {
    ERRNO_ERR("%s failed to remove path: <%s>", tag, path);
    return ctx->rc;
  }
  return GRN_SUCCESS;
}

static grn_rc
grn_io_path_rename_local(grn_ctx *ctx,
                         const char *old_path,
                         const char *new_path,
                         const char *tag,
                         void *data)
{
  if (rename(old_path, new_path) != 0) {
    ERRNO_ERR("%s failed to rename path: <%s> -> <%s>",
              tag,
              old_path,
              new_path);
    return ctx->rc;
  }
  return GRN_SUCCESS;
}

static grn_rc
grn_io_path_warm_local(grn_ctx *ctx,
                       const char *path,
                       const char *tag,
                       void *data)
{
  FILE *input = grn_fopen(path, "rb");
  if (!input) {
    ERRNO_ERR("%s failed to open a file: <%s>", tag, path);
    return ctx->rc;
  }

  char buffer[4096];
  while (fread(buffer, 1, sizeof(buffer), input) != 0) {
    /* Do nothing */
  }
  fclose(input);
  return GRN_SUCCESS;
}

static const grn_io_path_operations grn_io_path_operations_local = {
  .exist = grn_io_path_exist_local,
  .get_size = grn_io_path_get_size_local,
  .remove = grn_io_path_remove_local,
  .try_remove = grn_io_path_try_remove_local,
  .rename = grn_io_path_rename_local,
  .warm = grn_io_path_warm_local,
};

#ifdef _WIN32
static const grn_io_file_operations grn_io_file_operations_windows = {
  .init = grn_io_file_init_windows,
  .open = grn_io_file_open_windows,
  .is_opened = grn_io_file_is_opened_windows,
  .close = grn_io_file_close_windows,
  .read = grn_io_file_read_windows,
  .write = grn_io_file_write_windows,
  .get_size = grn_io_file_get_size_windows,
  .map = grn_io_file_map_windows,
  .unmap = grn_io_file_unmap_windows,
  .discard = NULL,
  .sync = grn_io_file_sync_windows,
  .sync_file = NULL,
  .sync_lock = NULL,
  .write_back_on_sync = false,
};
#else /* _WIN32 */
static const grn_io_file_operations grn_io_file_operations_emulation = {
  .init = grn_io_file_init_posix,
  .open = grn_io_file_open_posix,
  .is_opened = grn_io_file_is_opened_posix,
  .close = grn_io_file_close_posix,
  .read = grn_io_file_read_posix,
  .write = grn_io_file_write_posix,
  .get_size = grn_io_file_get_size_posix,
  .map = grn_io_file_map_emulation,
  .unmap = grn_io_file_unmap_emulation,
  .discard = grn_io_file_discard_emulation,
  .sync = grn_io_file_sync_emulation,
  .sync_file = grn_io_file_sync_file_emulation,
  .sync_lock = grn_io_file_sync_lock_emulation,
  /* The mmap() emulation writes back the content only on sync() and
   * unmap(). So grn_io_flush() must write back the content of all
   * mappings including referenced mappings before sync_file().
   * Otherwise, the changes aren't persisted but grn_io_flush()
   * returns GRN_SUCCESS.
   *
   * Someone may be changing the referenced mapping while we're
   * writing it back with multiple threads. In this case, the file may
   * have partially changed content. But it's the same as the kernel
   * writes back dirty pages of mmap() at any time. The latest content
   * is written back by the next sync() or unmap(). */
  .write_back_on_sync = true,
};

#  ifndef __wasi__
static const grn_io_file_operations grn_io_file_operations_mmap = {
  .init = grn_io_file_init_posix,
  .open = grn_io_file_open_posix,
  .is_opened = grn_io_file_is_opened_posix,
  .close = grn_io_file_close_posix,
  .read = grn_io_file_read_posix,
  .write = grn_io_file_write_posix,
  .get_size = grn_io_file_get_size_posix,
  .map = grn_io_file_map_mmap,
  .unmap = grn_io_file_unmap_mmap,
  .discard = NULL,
  .sync = grn_io_file_sync_mmap,
#    ifdef GRN_IO_FILE_SYNC_FILE_MMAP
  .sync_file = grn_io_file_sync_file_mmap,
#    else
  .sync_file = NULL,
#    endif
  .sync_lock = NULL,
  .write_back_on_sync = false,
};
#  endif /* !__wasi__ */
#endif   /* _WIN32 */

struct _grn_io_backend {
  void *user_data;
  grn_io_backend_open_func open;
  grn_io_backend_close_func close;
  grn_io_backend_read_func read;
  grn_io_backend_write_func write;
  grn_io_backend_get_size_func get_size;
  grn_io_backend_map_func map;
  grn_io_backend_unmap_func unmap;
  grn_io_backend_sync_func sync;
  grn_io_backend_sync_file_func sync_file;
  grn_io_backend_sync_lock_func sync_lock;
  bool write_back_on_sync;
  grn_io_backend_path_exist_func path_exist;
  grn_io_backend_path_get_size_func path_get_size;
  grn_io_backend_path_try_remove_func path_try_remove;
  grn_io_backend_path_rename_func path_rename;
  grn_io_backend_path_warm_func path_warm;
};

/* Reports an error if the callback didn't report it. */
static grn_rc
grn_io_backend_ensure_error(grn_ctx *ctx,
                            grn_rc rc,
                            const char *tag,
                            const char *path)
{
  if (rc == GRN_SUCCESS) {
    return rc;
  }
  if (ctx->rc == GRN_SUCCESS) {
    ERR(rc, "%s failed: <%s>", tag, path ? path : "(unknown)");
  }
  return rc;
}

static bool
grn_io_backend_write_back_on_sync(grn_io_backend *backend)
{
  return backend->write_back_on_sync;
}

static bool
grn_io_backend_have_sync_file(grn_io_backend *backend)
{
  return backend->sync_file != NULL;
}

static grn_rc
grn_io_file_open_backend(grn_ctx *ctx,
                         fileinfo *fi,
                         const char *path,
                         int flags)
{
  grn_io_backend *backend = fi->backend;
  grn_io_backend_open_flags backend_flags = 0;
  if ((flags & (O_WRONLY | O_RDWR)) == 0) {
    backend_flags |= GRN_IO_BACKEND_OPEN_FLAG_READ_ONLY;
  }
  if (flags & O_CREAT) {
    backend_flags |= GRN_IO_BACKEND_OPEN_FLAG_CREATE;
  }
  if (flags & O_EXCL) {
    backend_flags |= GRN_IO_BACKEND_OPEN_FLAG_EXCLUSIVE;
  }
  void *file = NULL;
  grn_rc rc =
    backend->open(ctx, path, backend_flags, &file, backend->user_data);
  if (rc == GRN_SUCCESS && !file) {
    ERR(GRN_UNKNOWN_ERROR,
        "[io][backend][open] no file is returned: <%s>",
        path);
    return ctx->rc;
  }
  if (rc != GRN_SUCCESS) {
    return grn_io_backend_ensure_error(ctx, rc, "[io][backend][open]", path);
  }
  fi->path = grn_strdup_raw(path);
  fi->backend_file = file;
  /* This is the same message as other file operations. */
  GRN_LOG(ctx, GRN_LOG_DUMP, "[io][open] <%s>", path);
  return GRN_SUCCESS;
}

static bool
grn_io_file_is_opened_backend(fileinfo *fi)
{
  return fi->backend_file != NULL;
}

static grn_rc
grn_io_file_close_backend(grn_ctx *ctx, fileinfo *fi)
{
  grn_rc rc = GRN_SUCCESS;
  if (fi->backend_file) {
    grn_io_backend *backend = fi->backend;
    rc = backend->close(ctx, fi->backend_file, backend->user_data);
    rc = grn_io_backend_ensure_error(ctx, rc, "[io][backend][close]", fi->path);
    fi->backend_file = NULL;
    if (fi->path) {
      GRN_LOG(ctx, GRN_LOG_DUMP, "[io][close] <%s>", fi->path);
    }
  }
  if (fi->path) {
    free(fi->path);
    fi->path = NULL;
  }
  return rc;
}

static grn_rc
grn_io_file_read_backend(
  grn_ctx *ctx, fileinfo *fi, void *buf, size_t count, off_t offset)
{
  grn_io_backend *backend = fi->backend;
  grn_rc rc = backend->read(ctx,
                            fi->backend_file,
                            buf,
                            count,
                            (uint64_t)offset,
                            backend->user_data);
  return grn_io_backend_ensure_error(ctx, rc, "[io][backend][read]", fi->path);
}

static grn_rc
grn_io_file_write_backend(
  grn_ctx *ctx, fileinfo *fi, void *buf, size_t count, off_t offset)
{
  grn_io_backend *backend = fi->backend;
  grn_rc rc = backend->write(ctx,
                             fi->backend_file,
                             buf,
                             count,
                             (uint64_t)offset,
                             backend->user_data);
  return grn_io_backend_ensure_error(ctx, rc, "[io][backend][write]", fi->path);
}

static grn_rc
grn_io_file_get_size_backend(grn_ctx *ctx, fileinfo *fi, uint64_t *size)
{
  grn_io_backend *backend = fi->backend;
  grn_rc rc =
    backend->get_size(ctx, fi->backend_file, size, backend->user_data);
  return grn_io_backend_ensure_error(ctx,
                                     rc,
                                     "[io][backend][get-size]",
                                     fi->path);
}

static void *
grn_io_file_map_backend(grn_ctx *ctx,
                        grn_io *io,
                        fileinfo *fi,
                        int64_t offset,
                        size_t length,
                        const char *file,
                        int line,
                        const char *func)
{
  if (grn_fail_malloc_should_fail(length, file, line, func)) {
    MERR("[alloc][fail][mmap] <%u>: <%" GRN_FMT_SIZE ">: <%s>: "
         "<%" GRN_FMT_INT64D ":%" GRN_FMT_SIZE ">: "
         "%s:%d: %s",
         grn_alloc_count(),
         mmap_size,
         fi->path,
         offset,
         length,
         file,
         line,
         func);
    return NULL;
  }
  grn_io_backend *backend = fi->backend;
  void *address = backend->map(ctx,
                               fi->backend_file,
                               (uint64_t)offset,
                               length,
                               backend->user_data);
  if (!address) {
    if (ctx->rc == GRN_SUCCESS) {
      MERR("[io][backend][map] failed: <%s>: "
           "<%" GRN_FMT_INT64D ":%" GRN_FMT_SIZE ">",
           fi->path,
           offset,
           length);
    }
    return NULL;
  }
  mmap_size += length;
  return address;
}

static int
grn_io_file_unmap_backend(
  grn_ctx *ctx, grn_io *io, fileinfo *fi, void *start, size_t length)
{
  grn_io_backend *backend = fi->backend;
  if (backend->write_back_on_sync) {
    grn_rc rc =
      backend->sync(ctx, fi->backend_file, start, length, backend->user_data);
    if (rc != GRN_SUCCESS) {
      /* The caller keeps the mapping and retries later. */
      grn_io_backend_ensure_error(ctx, rc, "[io][backend][unmap]", fi->path);
      return -1;
    }
  }
  backend->unmap(ctx, fi->backend_file, start, length, backend->user_data);
  mmap_size -= length;
  return 0;
}

static void
grn_io_file_discard_backend(grn_ctx *ctx,
                            fileinfo *fi,
                            void *start,
                            size_t length)
{
  grn_io_backend *backend = fi->backend;
  backend->unmap(ctx, fi->backend_file, start, length, backend->user_data);
  mmap_size -= length;
}

static int
grn_io_file_sync_backend(grn_ctx *ctx, fileinfo *fi, void *start, size_t length)
{
  grn_io_backend *backend = fi->backend;
  grn_rc rc =
    backend->sync(ctx, fi->backend_file, start, length, backend->user_data);
  if (rc != GRN_SUCCESS) {
    grn_io_backend_ensure_error(ctx, rc, "[io][backend][sync]", fi->path);
    return -1;
  }
  return 0;
}

static int
grn_io_file_sync_file_backend(grn_ctx *ctx, fileinfo *fi)
{
  grn_io_backend *backend = fi->backend;
  if (!backend->sync_file) {
    return 0;
  }
  grn_rc rc = backend->sync_file(ctx, fi->backend_file, backend->user_data);
  if (rc != GRN_SUCCESS) {
    grn_io_backend_ensure_error(ctx, rc, "[io][backend][sync-file]", fi->path);
    return -1;
  }
  return 0;
}

/* The header is mapped at the beginning of the first file. */
static grn_rc
grn_io_file_sync_lock_backend(grn_ctx *ctx, grn_io *io)
{
  fileinfo *fi = &(io->fis[0]);
  grn_io_backend *backend = fi->backend;
  uint64_t offset =
    (uint64_t)((const char *)io->lock - (const char *)io->header);
  grn_rc rc = backend->sync_lock(ctx,
                                 fi->backend_file,
                                 io->lock,
                                 sizeof(*io->lock),
                                 offset,
                                 backend->user_data);
  return grn_io_backend_ensure_error(ctx,
                                     rc,
                                     "[io][backend][sync-lock]",
                                     fi->path);
}

static bool
grn_io_path_exist_backend(grn_ctx *ctx, const char *path, void *data)
{
  grn_io_backend *backend = data;
  return backend->path_exist(ctx, path, backend->user_data);
}

static grn_rc
grn_io_path_get_size_backend(
  grn_ctx *ctx, const char *path, uint64_t *size, const char *tag, void *data)
{
  grn_io_backend *backend = data;
  grn_rc rc = backend->path_get_size(ctx, path, size, backend->user_data);
  return grn_io_backend_ensure_error(ctx, rc, tag, path);
}

static grn_rc
grn_io_path_try_remove_backend(grn_ctx *ctx, const char *path, void *data)
{
  grn_io_backend *backend = data;
  return backend->path_try_remove(ctx, path, backend->user_data);
}

static grn_rc
grn_io_path_remove_backend(grn_ctx *ctx,
                           const char *path,
                           const char *tag,
                           void *data)
{
  grn_rc rc = grn_io_path_try_remove_backend(ctx, path, data);
  if (rc != GRN_SUCCESS) {
    ERR(rc, "%s failed to remove path: <%s>", tag, path);
    return ctx->rc;
  }
  return GRN_SUCCESS;
}

static grn_rc
grn_io_path_rename_backend(grn_ctx *ctx,
                           const char *old_path,
                           const char *new_path,
                           const char *tag,
                           void *data)
{
  grn_io_backend *backend = data;
  grn_rc rc = backend->path_rename(ctx, old_path, new_path, backend->user_data);
  return grn_io_backend_ensure_error(ctx, rc, tag, old_path);
}

static grn_rc
grn_io_path_warm_backend(grn_ctx *ctx,
                         const char *path,
                         const char *tag,
                         void *data)
{
  grn_io_backend *backend = data;
  grn_rc rc = backend->path_warm(ctx, path, backend->user_data);
  return grn_io_backend_ensure_error(ctx, rc, tag, path);
}

/* This is used only for files opened by an IO backend. See
 * grn_io_file_get_operations(). init isn't used because it's called
 * before fi->backend is set. See grn_io_file_init(). */
static const grn_io_file_operations grn_io_file_operations_backend = {
  .init = NULL,
  .open = grn_io_file_open_backend,
  .is_opened = grn_io_file_is_opened_backend,
  .close = grn_io_file_close_backend,
  .read = grn_io_file_read_backend,
  .write = grn_io_file_write_backend,
  .get_size = grn_io_file_get_size_backend,
  .map = grn_io_file_map_backend,
  .unmap = grn_io_file_unmap_backend,
  .discard = grn_io_file_discard_backend,
  .sync = grn_io_file_sync_backend,
  .sync_file = grn_io_file_sync_file_backend,
  .sync_lock = grn_io_file_sync_lock_backend,
  /* See grn_io_file_write_back_on_sync(). */
  .write_back_on_sync = false,
};

static const grn_io_path_operations grn_io_path_operations_backend = {
  .exist = grn_io_path_exist_backend,
  .get_size = grn_io_path_get_size_backend,
  .remove = grn_io_path_remove_backend,
  .try_remove = grn_io_path_try_remove_backend,
  .rename = grn_io_path_rename_backend,
  .warm = grn_io_path_warm_backend,
};

static const grn_io_path_operations *
grn_io_get_path_operations(grn_io_backend *backend)
{
  if (backend) {
    return &grn_io_path_operations_backend;
  } else {
    return &grn_io_path_operations_local;
  }
}

/* The local file operations. This is changed only in grn_init() by
 * grn_io_init_from_env(). So we don't need to care about thread
 * safety. */
static const grn_io_file_operations *grn_io_file_operations_current =
#if defined(_WIN32)
  &grn_io_file_operations_windows;
#elif defined(__wasi__)
  &grn_io_file_operations_emulation;
#else
  &grn_io_file_operations_mmap;
#endif

static void
grn_io_file_operations_init_from_env(void)
{
#if !defined(_WIN32) && !defined(__wasi__)
  char env[GRN_ENV_BUFFER_SIZE];
  grn_getenv("GRN_IO_MMAP_EMULATION_ENABLE", env, GRN_ENV_BUFFER_SIZE);
  if (strcmp(env, "yes") == 0) {
    grn_io_file_operations_current = &grn_io_file_operations_emulation;
  }
#endif
}

static const grn_io_file_operations *
grn_io_get_file_operations(void)
{
  return grn_io_file_operations_current;
}

grn_io_backend *
grn_io_backend_open(grn_ctx *ctx, void *user_data)
{
  grn_io_backend *backend = GRN_CALLOC(sizeof(grn_io_backend));
  if (!backend) {
    char errbuf[GRN_CTX_MSGSIZE];
    grn_strcpy(errbuf, GRN_CTX_MSGSIZE, ctx->errbuf);
    ERR(ctx->rc, "[io][backend][open] failed to allocate: %s", errbuf);
    return NULL;
  }
  backend->user_data = user_data;
  return backend;
}

grn_rc
grn_io_backend_close(grn_ctx *ctx, grn_io_backend *backend)
{
  if (!backend) {
    return GRN_SUCCESS;
  }
  GRN_FREE(backend);
  return GRN_SUCCESS;
}

#define GRN_IO_BACKEND_DEFINE_SETTER(name, type)                               \
  grn_rc grn_io_backend_set_##name(grn_ctx *ctx,                               \
                                   grn_io_backend *backend,                    \
                                   type value)                                 \
  {                                                                            \
    if (!backend) {                                                            \
      ERR(GRN_INVALID_ARGUMENT,                                                \
          "[io][backend][set][" #name "] backend is NULL");                    \
      return ctx->rc;                                                          \
    }                                                                          \
    backend->name = value;                                                     \
    return GRN_SUCCESS;                                                        \
  }

#define GRN_IO_BACKEND_DEFINE_FUNC_SETTER(name)                                \
  grn_rc grn_io_backend_set_##name##_func(grn_ctx *ctx,                        \
                                          grn_io_backend *backend,             \
                                          grn_io_backend_##name##_func func)   \
  {                                                                            \
    if (!backend) {                                                            \
      ERR(GRN_INVALID_ARGUMENT,                                                \
          "[io][backend][set][" #name "] backend is NULL");                    \
      return ctx->rc;                                                          \
    }                                                                          \
    backend->name = func;                                                      \
    return GRN_SUCCESS;                                                        \
  }

GRN_IO_BACKEND_DEFINE_FUNC_SETTER(open)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(close)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(read)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(write)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(get_size)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(map)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(unmap)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(sync)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(sync_file)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(sync_lock)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(path_exist)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(path_get_size)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(path_try_remove)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(path_rename)
GRN_IO_BACKEND_DEFINE_FUNC_SETTER(path_warm)
GRN_IO_BACKEND_DEFINE_SETTER(write_back_on_sync, bool)

#undef GRN_IO_BACKEND_DEFINE_FUNC_SETTER
#undef GRN_IO_BACKEND_DEFINE_SETTER

grn_rc
grn_io_backend_validate(grn_ctx *ctx, grn_io_backend *backend, const char *tag)
{
  if (!backend) {
    ERR(GRN_INVALID_ARGUMENT, "%s IO backend is NULL", tag);
    return ctx->rc;
  }
#define CHECK_REQUIRED(name)                                                   \
  do {                                                                         \
    if (!backend->name) {                                                      \
      ERR(GRN_INVALID_ARGUMENT, "%s " #name " func is missing", tag);          \
      return ctx->rc;                                                          \
    }                                                                          \
  } while (false)
  CHECK_REQUIRED(open);
  CHECK_REQUIRED(close);
  CHECK_REQUIRED(read);
  CHECK_REQUIRED(write);
  CHECK_REQUIRED(get_size);
  CHECK_REQUIRED(map);
  CHECK_REQUIRED(unmap);
  CHECK_REQUIRED(sync);
  CHECK_REQUIRED(sync_lock);
  CHECK_REQUIRED(path_exist);
  CHECK_REQUIRED(path_get_size);
  CHECK_REQUIRED(path_try_remove);
  CHECK_REQUIRED(path_rename);
  CHECK_REQUIRED(path_warm);
#undef CHECK_REQUIRED
  return GRN_SUCCESS;
}

void *
grn_io_backend_get_user_data(grn_ctx *ctx, grn_io_backend *backend)
{
  return backend->user_data;
}

bool
grn_io_warm_path(grn_ctx *ctx, grn_io *io, const char *path)
{
  GRN_LOG(ctx, GRN_LOG_DUMP, "[io][warm] <%s>", path);
  grn_io_backend *backend = grn_io_get_backend(io);
  grn_rc rc =
    grn_io_get_path_operations(backend)->warm(ctx, path, "[io][warm]", backend);
  return rc == GRN_SUCCESS;
}

grn_rc
grn_io_warm(grn_ctx *ctx, grn_io *io)
{
  if (io->path[0] == '\0') {
    return GRN_SUCCESS;
  }

  char buffer[PATH_MAX];
  uint32_t i;
  uint32_t n_files = grn_io_n_files(ctx, io);
  for (i = 0; i < n_files; i++) {
    gen_pathname(io->path, buffer, i);
    if (!grn_io_warm_path(ctx, io, buffer)) {
      break;
    }
  }
  return ctx->rc;
}
