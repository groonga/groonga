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
class TestDatabase < Test::Unit::TestCase
  include Helper

  def setup
    Dir.mktmpdir("groonga-glib") do |tmp_dir|
      @path = File.join(tmp_dir, "db")
      @context = Groonga::Context.new
      yield
    end
  end

  def execute(command)
    JSON.parse(@context.execute_command(command))
  end

  def test_create
    create_database do
      execute("table_create Users TABLE_HASH_KEY ShortText")
      assert_equal(true, execute("object_exist Users"))
    end
  end

  def test_create_temporary
    create_database(nil) do
      assert_equal(Hash, execute("status").class)
    end
  end

  def test_open
    create_database do
      execute("table_create Users TABLE_HASH_KEY ShortText")
    end
    open_database do
      assert_equal(true, execute("object_exist Users"))
    end
  end

  def test_open_nonexistent
    error = assert_raise(GLib::Error) do
      Groonga::Database.open(@context, @path)
    end
    assert_equal(Groonga::Error::NO_SUCH_FILE_OR_DIRECTORY, error.code)
  end

  def test_close
    database = Groonga::Database.create(@context, @path)
    database.close(@context)
    error = assert_raise(GLib::Error) do
      @context.execute_command("status")
    end
    assert_equal(Groonga::Error::INVALID_ARGUMENT, error.code)
  end
end
