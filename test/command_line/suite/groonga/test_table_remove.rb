class TestGroongaTableRemove < GroongaTestCase
  def test_double_array_trie_left_old_trie_file
    groonga("table_create", "Users", "TABLE_DAT_KEY", "ShortText")
    groonga do |external_process|
      4.times do
        external_process.input.puts("load --table Users")
        external_process.input.puts("[")
        external_process.input.puts("{\"_key\": \"x\"}")
        external_process.input.puts("]")
        external_process.input.puts("truncate Users")
      end
      external_process.input.puts("load --table Users")
      external_process.input.puts("[")
      external_process.input.puts("{\"_key\": \"x\"}")
      external_process.input.puts("]")
    end
    trie_path_prefix = "#{@database_path}.0000100."
    # Old trie files are removed when a new trie file is opened.
    assert_equal([
                   "#{trie_path_prefix}004",
                   "#{trie_path_prefix}005",
                 ],
                 Dir.glob("#{trie_path_prefix}*").sort)
    # Simulate an old trie file that couldn't be removed. We use the
    # 2nd trie file not the 1st trie file because grn_io_remove()
    # removes PATH.001, PATH.002, ... until it finds a missing path.
    FileUtils.touch("#{trie_path_prefix}002")

    groonga("table_remove", "Users")
    assert_equal([], Dir.glob("#{@database_path}.0000100*"))
  end
end
