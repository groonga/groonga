class TestGroongaIndexColumn < GroongaTestCase
  def test_expire_all_mapped_chunk_segments
    groonga("table_create", "Memos", "TABLE_NO_KEY")
    groonga("column_create", "Memos", "content", "COLUMN_SCALAR", "Text")
    groonga("table_create", "Terms", "TABLE_HASH_KEY", "ShortText",
            "--default_tokenizer", "TokenDelimit")
    groonga("column_create", "Terms", "index", "COLUMN_INDEX",
            "Memos", "content")
    # Expire mapped chunk segments on each index update.
    env = {"GRN_II_REDUCE_EXPIRE_THRESHOLD" => "0"}
    groonga(command_line: ["--log-level", "debug"],
            env: env) do |external_process|
      random = Random.new(29)
      external_process.input.puts("load --table Memos")
      external_process.input.puts("[")
      # Use 2 chunk segments.
      2000.times do
        words = Array.new(50) {"word#{random.rand(1000)}"}
        external_process.input.puts("{\"content\": \"#{words.join(" ")}\"},")
      end
      external_process.input.puts("]")
    end
    # The format of %p depends on the platform. For example, it
    # doesn't have "0x" on Windows.
    expired_logs = @log_path.read.scan(/expired i=\S+ max=(\d+) \((\d+)\/(\d+)\)/)
    max_mapped_segment_ids_and_n_expired_and_n_maps =
      expired_logs.collect do |values|
        values.collect {|value| Integer(value, 10)}
      end
    assert_equal([
                   [0, 1, 1],
                   [1, 2, 2],
                 ],
                 max_mapped_segment_ids_and_n_expired_and_n_maps.uniq)
  end
end
