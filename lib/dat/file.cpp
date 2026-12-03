/* Copyright(C) 2011-2015 Brazil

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

#include "file.hpp"
#include "file-impl.hpp"

#include <new>

namespace grn {
namespace dat {

File::File() : impl_(NULL) {}

File::~File() {
  delete impl_;
}

void File::create(grn_ctx *ctx, const char *path, UInt64 size) {
  File new_file;
  new_file.impl_ = new (std::nothrow) FileImpl;
  GRN_DAT_THROW_IF(MEMORY_ERROR, new_file.impl_ == NULL);
  new_file.impl_->create(ctx, path, size);
  new_file.swap(this);
  new_file.close(ctx);
}

void File::open(grn_ctx *ctx, const char *path) {
  File new_file;
  new_file.impl_ = new (std::nothrow) FileImpl;
  GRN_DAT_THROW_IF(MEMORY_ERROR, new_file.impl_ == NULL);
  new_file.impl_->open(ctx, path);
  new_file.swap(this);
  new_file.close(ctx);
}

void File::close(grn_ctx *ctx) {
  if (impl_ != NULL) {
    impl_->close(ctx);
    delete impl_;
    impl_ = NULL;
  }
}

void *File::ptr() const {
  return (impl_ != NULL) ? impl_->ptr() : NULL;
}

UInt64 File::size() const {
  return (impl_ != NULL) ? impl_->size() : 0;
}

void File::swap(File *rhs) {
  FileImpl * const temp = impl_;
  impl_ = rhs->impl_;
  rhs->impl_ = temp;
}

void File::flush(grn_ctx *ctx) {
  if (impl_) {
    impl_->flush(ctx);
  }
}

}  // namespace dat
}  // namespace grn
