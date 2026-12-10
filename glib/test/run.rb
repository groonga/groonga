#!/usr/bin/env ruby
#
# Copyright (C) 2026  Sutou Kouhei <kou@clear-code.com>
#
# This library is free software; you can redistribute it and/or
# modify it under the terms of the GNU Lesser General Public
# License as published by the Free Software Foundation; either
# version 2.1 of the License, or (at your option) any later version.
#
# This library is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.
#
# You should have received a copy of the GNU Lesser General Public
# License along with this library; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA

require "pathname"

test_dir = Pathname(__dir__).expand_path
source_dir = test_dir.parent.parent
build_dir = Pathname(ENV["BUILD_DIR"] || source_dir).expand_path

glib_build_dir = build_dir / "glib"
current_library_paths = (ENV["LD_LIBRARY_PATH"] || "").split(":")
unless current_library_paths.first == glib_build_dir.to_s
  # The dynamic linker reads LD_LIBRARY_PATH only at start up. So we
  # need to re-execute this script.
  ENV["LD_LIBRARY_PATH"] =
    [glib_build_dir.to_s, *current_library_paths].join(":")
  exec(RbConfig.ruby, __FILE__, *ARGV)
end

require "gobject-introspection"
require "json"
require "test-unit"
require "tmpdir"

GObjectIntrospection::Repository.prepend_search_path(glib_build_dir.to_s)
module Groonga
  class Loader < GObjectIntrospection::Loader
  end
  Loader.load("Groonga", self)
end

require_relative "helper"

Groonga.init
success = Test::Unit::AutoRunner.run(true, test_dir.to_s)
# All Groonga::Context must be freed before Groonga.fin.
GC.start
Groonga.fin
exit(success)
