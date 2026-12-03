class TestGroongaWithoutDatabasePath < GroongaTestCase
  def test_table_create_persistent
    table_create_response = nil
    object_exist_response = nil
    groonga(database: false) do |external_process|
      table_create_response =
        external_process.run_command("table_create Users TABLE_HASH_KEY ShortText")
      object_exist_response =
        external_process.run_command("object_exist Users")
    end
    table_create_header, table_create_body = table_create_response
    _object_exist_header, object_exist_body = object_exist_response
    assert_equal([
                   [-22, "path not assigned for persistent table"],
                   false,
                   false,
                 ],
                 [
                   table_create_header.values_at(0, 3),
                   table_create_body,
                   object_exist_body,
                 ])
  end
end
