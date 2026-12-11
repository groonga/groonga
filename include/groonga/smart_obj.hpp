/*
  Copyright(C) 2021  Sutou Kouhei <kou@clear-code.com>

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

#include <memory>

namespace grn {
  struct SharedObjDeleter {
    grn_ctx *ctx = nullptr;

    void operator()(grn_obj *obj) const {
      grn_obj_unref(ctx, obj);
    }
  };

  class SharedObj : public std::unique_ptr<grn_obj, SharedObjDeleter> {
  public:
    SharedObj(grn_ctx *ctx, grn_obj *obj) :
      std::unique_ptr<grn_obj, SharedObjDeleter>(obj, SharedObjDeleter{ctx}) {
    }

    SharedObj(grn_ctx *ctx, const char *name, int name_size) :
      SharedObj(ctx, grn_ctx_get(ctx, name, name_size)) {
    }

    SharedObj(grn_ctx *ctx, grn_id id) :
      SharedObj(ctx, grn_ctx_at(ctx, id)) {
    }
  };

  struct UniqueObjDeleter {
    grn_ctx *ctx = nullptr;

    void operator()(grn_obj *obj) const {
      grn_obj_close(ctx, obj);
    }
  };

  class UniqueObj : public std::unique_ptr<grn_obj, UniqueObjDeleter> {
  public:
    UniqueObj(grn_ctx *ctx, grn_obj *obj) :
      std::unique_ptr<grn_obj, UniqueObjDeleter>(obj, UniqueObjDeleter{ctx}) {
    }
  };
}
