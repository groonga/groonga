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

class TestContext < Test::Unit::TestCase
  include Helper

  def setup
    Dir.mktmpdir("groonga-glib") do |tmp_dir|
      @path = File.join(tmp_dir, "db")
      @context = Groonga::Context.new
      yield
    end
  end

  def execute(context, command)
    JSON.parse(context.execute_command(command))
  end

  def test_execute_command_error
    error = assert_raise(GLib::Error) do
      @context.execute_command("status")
    end
    assert_equal([
                   Groonga::Error::INVALID_ARGUMENT,
                   "[context][execute-command]: " +
                   "invalid argument: " +
                   "invalid command name: status",
                 ],
                 [
                   error.code,
                   error.message,
                 ])
  end

  def test_set_database
    create_database do |database|
      execute(@context, "table_create Users TABLE_HASH_KEY ShortText")
      context = Groonga::Context.new
      context.database = database
      assert_equal(true, execute(context, "object_exist Users"))
      context.database = nil
    end
  end

  def test_set_database_nil
    create_database do
      @context.database = nil
      error = assert_raise(GLib::Error) do
        @context.execute_command("status")
      end
      assert_equal(Groonga::Error::INVALID_ARGUMENT, error.code)
    end
  end

  def test_set_database_closed
    database = Groonga::Database.create(@context, @path)
    database.close(@context)
    error = assert_raise(GLib::Error) do
      @context.database = database
    end
    assert_equal([
                   Groonga::Error::INVALID_ARGUMENT,
                   "[context][set-database] the database is closed",
                 ],
                 [
                   error.code,
                   error.message,
                 ])
  end
end
