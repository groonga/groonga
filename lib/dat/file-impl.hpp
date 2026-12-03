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

#pragma once

#include "../grn_io.h"

#include "dat.hpp"

namespace grn::dat {

  class FileImpl {
  public:
    FileImpl();
    ~FileImpl();

    void
    create(grn_ctx *ctx, const char *path, UInt64 size);
    void
    open(grn_ctx *ctx, const char *path);
    void
    close(grn_ctx *ctx);

    void *
    ptr() const
    {
      return ptr_;
    }
    UInt64
    size() const
    {
      return size_;
    }

    void
    swap(FileImpl *rhs);

    void
    flush(grn_ctx *ctx);

  private:
    grn_io_mapped_file *file_;
    void *ptr_;
    UInt64 size_;

    void
    set_file(grn_ctx *ctx, grn_io_mapped_file *file);

    // Disallows copy and assignment.
    FileImpl(const FileImpl &);
    FileImpl &
    operator=(const FileImpl &);
  };

} // namespace grn::dat
