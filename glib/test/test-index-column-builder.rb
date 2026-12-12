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

class TestIndexColumnBuilder < Test::Unit::TestCase
  include Helper

  def setup
    Dir.mktmpdir("groonga-glib") do |tmp_dir|
      @path = File.join(tmp_dir, "db")
      @context = Groonga::Context.new
      create_database do
        setup_schema
        yield
      end
    end
  end

  def setup_schema
    execute("table_create Docs TABLE_NO_KEY")
    execute("column_create Docs title COLUMN_SCALAR ShortText")
    execute("column_create Docs body COLUMN_SCALAR Text")
    execute("column_create Docs tags COLUMN_VECTOR ShortText")
    @docs = [
      {
        "title" => "Groonga",
        "body" => "Groonga is a full text search engine. Groonga is fast.",
        "tags" => ["search", "engine"],
      },
      {
        "title" => "Mroonga",
        "body" => "Mroonga is a MySQL storage engine that uses Groonga.",
        "tags" => ["mysql", "search"],
      },
      {
        "title" => "PGroonga",
        "body" => "PGroonga is a PostgreSQL extension that uses Groonga.",
        "tags" => ["postgresql", "search", "fast"],
      },
    ]
    execute("load --table Docs --values '#{JSON.generate(@docs)}'")
    execute("table_create Terms TABLE_PAT_KEY ShortText " +
            "--default_tokenizer TokenNgram " +
            "--normalizer NormalizerNFKC150")
  end

  def execute(command)
    JSON.parse(@context.execute_command(command))
  end

  def open_builder(name)
    builder = Groonga::IndexColumnBuilder.new(@context, name)
    begin
      yield(builder)
    ensure
      builder.close
    end
  end

  def build(name, flags, max_section_id: nil)
    execute("column_create Terms #{name} #{flags} Docs")
    open_builder("Terms.#{name}") do |builder|
      builder.max_section_id = max_section_id if max_section_id
      yield(builder)
      builder.commit
    end
  end

  def search(index_column, query)
    execute("select Docs " +
            "--match_columns #{index_column} " +
            "--query #{query} " +
            "--output_columns _id,_score " +
            "--sort_keys _id")
  end

  def assert_search(queries)
    expected = queries.collect do |query|
      [query, search("Terms.expected", query)]
    end
    actual = queries.collect do |query|
      [query, search("Terms.actual", query)]
    end
    assert_equal(expected, actual)
  end

  def test_text
    execute("column_create Terms expected COLUMN_INDEX|WITH_POSITION " +
            "Docs body")
    build("actual", "COLUMN_INDEX|WITH_POSITION") do |builder|
      @docs.each.with_index(1) do |doc, id|
        builder.append_text(id, 1, doc["body"])
      end
    end
    assert_search(["Groonga", "engine", "\"uses Groonga\"", "fast"])
  end

  def test_sections
    execute("column_create Terms expected " +
            "COLUMN_INDEX|WITH_SECTION|WITH_POSITION Docs title,body")
    build("actual",
          "COLUMN_INDEX|WITH_SECTION|WITH_POSITION",
          max_section_id: 2) do |builder|
      @docs.each.with_index(1) do |doc, id|
        builder.append_text(id, 1, doc["title"])
        builder.append_text(id, 2, doc["body"])
      end
    end
    assert_search(["Groonga", "Mroonga", "engine"])
  end

  def test_texts
    execute("column_create Terms expected " +
            "COLUMN_INDEX|WITH_SECTION|WITH_POSITION Docs tags")
    build("actual",
          "COLUMN_INDEX|WITH_SECTION|WITH_POSITION",
          max_section_id: 3) do |builder|
      @docs.each.with_index(1) do |doc, id|
        builder.append_texts(id, 1, doc["tags"])
      end
    end
    assert_search(["search", "fast", "mysql"])
  end

  def test_empty
    build("actual", "COLUMN_INDEX") do |builder|
    end
    assert_equal([[[0], [["_id", "UInt32"], ["_score", "Int32"]]]],
                 search("Terms.actual", "Groonga"))
  end

  def test_invalid_order
    execute("column_create Terms actual COLUMN_INDEX Docs")
    error = open_builder("Terms.actual") do |builder|
      builder.append_text(2, 1, "Groonga")
      assert_raise(GLib::Error) do
        builder.append_text(1, 1, "Groonga")
      end
    end
    assert_equal([
                   Groonga::Error::INVALID_ARGUMENT,
                   "[index-column-builder][append-text]: " +
                   "invalid argument: " +
                   "[index-column][builder][append] " +
                   "IDs must be ascending: <1>:<1> after <2>:<1>",
                 ],
                 [error.code, error.message])
  end

  def test_set_max_section_id_after_append
    execute("column_create Terms actual COLUMN_INDEX|WITH_SECTION Docs")
    error = open_builder("Terms.actual") do |builder|
      builder.append_text(1, 1, "Groonga")
      assert_raise(GLib::Error) do
        builder.max_section_id = 2
      end
    end
    assert_equal([
                   Groonga::Error::INVALID_ARGUMENT,
                   "[index-column-builder][set-max-section-id]: " +
                   "invalid argument: " +
                   "[index-column][builder][set-max-section-id] " +
                   "max section ID must be set before the first append",
                 ],
                 [error.code, error.message])
  end

  def test_set_max_section_id_without_section
    execute("column_create Terms actual COLUMN_INDEX Docs")
    error = open_builder("Terms.actual") do |builder|
      assert_raise(GLib::Error) do
        builder.max_section_id = 2
      end
    end
    assert_equal([
                   Groonga::Error::INVALID_ARGUMENT,
                   "[index-column-builder][set-max-section-id]: " +
                   "invalid argument: " +
                   "[index-column][builder][set-max-section-id] " +
                   "max section ID must be 1 for an index column " +
                   "without WITH_SECTION: <2>",
                 ],
                 [error.code, error.message])
  end

  def test_not_empty
    execute("column_create Terms index COLUMN_INDEX Docs body")
    error = assert_raise(GLib::Error) do
      Groonga::IndexColumnBuilder.new(@context, "Terms.index")
    end
    assert_equal([
                   Groonga::Error::INVALID_ARGUMENT,
                   "[index-column-builder][new]: " +
                   "invalid argument: " +
                   "[index-column][builder][open]<Terms.index> " +
                   "index column must be empty",
                 ],
                 [error.code, error.message])
  end

  def test_closed
    execute("column_create Terms actual COLUMN_INDEX Docs")
    builder = Groonga::IndexColumnBuilder.new(@context, "Terms.actual")
    builder.close
    error = assert_raise(GLib::Error) do
      builder.commit
    end
    assert_equal([
                   Groonga::Error::INVALID_ARGUMENT,
                   "[index-column-builder][commit]: already closed",
                 ],
                 [error.code, error.message])
  end
end
