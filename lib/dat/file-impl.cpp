/*
  Copyright (C) 2011-2016  Brazil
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

#include "file-impl.hpp"

#include <utility>

namespace grn::dat {

  namespace {
    void
    throw_error(grn_ctx *ctx)
    {
      if (ctx->rc == GRN_NO_MEMORY_AVAILABLE) {
        GRN_DAT_THROW(MEMORY_ERROR, "grn_io_mapped_file failed");
      } else {
        GRN_DAT_THROW(IO_ERROR, "grn_io_mapped_file failed");
      }
    }
  } // namespace

  FileImpl::FileImpl() : file_(nullptr), ptr_(nullptr), size_(0) {}

  FileImpl::~FileImpl()
  {
    // The owner must close the file by close() with the grn_ctx that
    // is used by the owner. This is just a fallback for a missing
    // close() to avoid leaking the file. A missing close() is a bug.
    if (file_) {
      GRN_LOG(&grn_gctx,
              GRN_LOG_ERROR,
              "[dat][file] must be closed explicitly: <%p>:<%" GRN_FMT_INT64U
              ">",
              ptr_,
              size_);
      grn_io_mapped_file_close(&grn_gctx, file_);
    }
  }

  void
  FileImpl::create(grn_ctx *ctx, const char *path, UInt64 size)
  {
    GRN_DAT_THROW_IF(PARAM_ERROR, size == 0);

    grn_io_mapped_file *file = grn_io_mapped_file_create(ctx, path, size);
    if (!file) {
      throw_error(ctx);
    }
    set_file(ctx, file);
  }

  void
  FileImpl::open(grn_ctx *ctx, const char *path)
  {
    GRN_DAT_THROW_IF(PARAM_ERROR, path == nullptr);
    GRN_DAT_THROW_IF(PARAM_ERROR, path[0] == '\0');

    grn_io_mapped_file *file = grn_io_mapped_file_open(ctx, path);
    if (!file) {
      throw_error(ctx);
    }
    set_file(ctx, file);
  }

  void
  FileImpl::close(grn_ctx *ctx)
  {
    set_file(ctx, nullptr);
  }

  void
  FileImpl::swap(FileImpl *rhs)
  {
    std::swap(file_, rhs->file_);
    std::swap(ptr_, rhs->ptr_);
    std::swap(size_, rhs->size_);
  }

  void
  FileImpl::flush(grn_ctx *ctx)
  {
    if (!file_) {
      return;
    }

    if (grn_io_mapped_file_flush(ctx, file_) != GRN_SUCCESS) {
      throw_error(ctx);
    }
  }

  void
  FileImpl::set_file(grn_ctx *ctx, grn_io_mapped_file *file)
  {
    if (file_) {
      grn_io_mapped_file_close(ctx, file_);
    }
    file_ = file;
    if (file_) {
      ptr_ = grn_io_mapped_file_get_address(ctx, file_);
      size_ = grn_io_mapped_file_get_size(ctx, file_);
    } else {
      ptr_ = nullptr;
      size_ = 0;
    }
  }

} // namespace grn::dat
